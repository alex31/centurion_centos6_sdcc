// C++ port of CenRE. Copyright (c) 2023 Meisaka Yukara.
// Distributed under the CenRE License in LICENSE.txt.
#include "finch.hpp"

#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace centurion
{

struct Finch::Pipeline {
    Pipeline(Finch& live, bool threaded);
    void calculate();
    ~Pipeline();
    void submit(const FinchState& start, const FinchImage* disk, bool dma_finished);
    void collect();

    enum Phase { idle, running, ready, stop };
    static constexpr unsigned window = 4096;
    // Publish a job and its result under the same mutex used to sleep on the predicates.
    // The CPU owns the shadow between collect() and submit(); the worker owns it in between.
    Finch shadow;
    bool input {};
    unsigned predicted {};
    std::mutex gate;
    std::condition_variable job_available, job_finished;
    Phase phase {idle};
    std::thread worker;

    // CPU-thread fields. The live controller stays at start until the grant is committed.
    FinchState end_state {};
    std::uint64_t start {}, end {}, serial_until {};
    bool pending {}, granted {}, partial {};
    std::uint64_t windows {}, committed_ticks {}, replayed_ticks {};

};

Finch::Finch(Backplane& bus, Cpu6& cpu, const Firmware& firmware)
    : cpu_(cpu), bus_(bus)
{
    const auto* clock = std::getenv("CENTURION_FINCH_CLOCK");
    const std::string_view selected_clock = clock ? clock : "legacy";
    if (selected_clock != "legacy" && selected_clock != "3600")
        throw std::invalid_argument("CENTURION_FINCH_CLOCK must be 3600 or legacy");
    nominal_spindle_ = selected_clock == "3600";
    load_microcode(firmware);
    bus.attach(*this, 0x3f800, 2);
    cpu.attach_dma(*this);
    clock_slot_ = bus.clock_every_microstep(*this);
}

Finch::Finch(Shadow, const Finch& live)
    : compiled_poll_(live.compiled_poll_), cpu_(live.cpu_), rom_(live.rom_), timing_rom_(live.timing_rom_),
      bus_(live.bus_), forecast_only_(true), nominal_spindle_(live.nominal_spindle_)
{
}

bool Finch::safe_to_predict() const noexcept
{
    const auto& op = rom_[sequencer_.pc];
    // Stop before any edge that could request a DMA grant, change its control latch,
    // or write to the real disk. MMIO and DMA completion are handled on the CPU side.
    if (dma_active_ || dma_cycle_ || op.start_dma || op.destination == 12)
        return false;
    return !(disk_ && selected_unit_ == 1 && (rotation_ & 7) == 6 &&
             !(drive_control_1_ & 0x40) && (drive_control_2_ & 0x10));
}

Finch::Pipeline::Pipeline(Finch& live, bool threaded) : shadow(Shadow {}, live)
{
    if (threaded) {
        worker = std::thread([this] {
            std::unique_lock lock(gate);
            for (;;) {
                job_available.wait(lock, [this] { return phase == running || phase == stop; });
                if (phase == stop)
                    return;
                lock.unlock();
                calculate();
                lock.lock();
                phase = ready;
                job_finished.notify_one();
            }
        });
    }
}

void Finch::Pipeline::calculate()
{
    shadow.suppressed_output_ = false;
    predicted = 0;
    while (predicted < window && shadow.safe_to_predict()) {
        shadow.advance_tick(input);
        ++predicted;
    }
    // Never publish a lookahead state that attempted an external write or DMA request,
    // even if the microcode engine gains a new way to reach one of those operations.
    if (shadow.suppressed_output_)
        predicted = 0;
}

void Finch::Pipeline::collect()
{
    if (!pending)
        return;
    if (worker.joinable()) {
        std::unique_lock lock(gate);
        job_finished.wait(lock, [this] { return phase == ready; });
    }
    pending = false;
}

Finch::Pipeline::~Pipeline()
{
    if (!worker.joinable())
        return;
    collect();
    {
        std::lock_guard lock(gate);
        phase = stop;
    }
    job_available.notify_one();
    worker.join();
}

void Finch::Pipeline::submit(const FinchState& state, const FinchImage* disk, bool dma_finished)
{
    static_cast<FinchState&>(shadow) = state;
    shadow.disk_ = disk;
    input = dma_finished;
    ++windows;
    pending = true;
    if (!worker.joinable()) {
        calculate();
        return;
    }
    {
        std::lock_guard lock(gate);
        phase = running;
    }
    job_available.notify_one();
}

void Finch::enable_worker()
{
    const auto* mode = std::getenv("CENTURION_FINCH_MODE");
    const std::string_view selected = mode ? mode : "dual";
    if (selected == "serial")
        return;
    if (selected != "dual" && selected != "inline")
        throw std::invalid_argument("CENTURION_FINCH_MODE must be dual, inline or serial");
    pipeline_ = std::make_unique<Pipeline>(*this, selected == "dual");
    cpu_.parallel_finch_ = this;
}

Finch::~Finch()
{
    if (pipeline_) {
        synchronize();
        if (std::getenv("CENTURION_FINCH_STATS"))
            std::fprintf(stderr, "Finch clocks %llu, windows %llu, committed %llu, replayed %llu\n",
                         static_cast<unsigned long long>(cpu_.microsteps()),
                         static_cast<unsigned long long>(pipeline_->windows),
                         static_cast<unsigned long long>(pipeline_->committed_ticks),
                         static_cast<unsigned long long>(pipeline_->replayed_ticks));
        cpu_.parallel_finch_ = nullptr;
    }
}

void Finch::synchronize()
{
    if (!pipeline_)
        return;
    auto& p = *pipeline_;
    if (!p.granted && !p.pending)
        return;
    p.collect();
    if (p.granted) {
        const auto elapsed = cpu_.microsteps() - p.start;
        if (cpu_.microsteps() == p.end) {
            p.committed_ticks += elapsed;
            static_cast<FinchState&>(*this) = p.end_state;
        } else {
            p.replayed_ticks += elapsed;
            for (std::uint64_t i = 0; i < elapsed; ++i)
                advance_tick(cpu_.dma_finished());
        }
        p.granted = false;
        bus_.enable_fast_clock(clock_slot_, true);
    }
    p.serial_until = cpu_.microsteps() + 64;
}

void Finch::run_cpu(std::uint64_t cycles)
{
    auto& p = *pipeline_;
    while (cycles) {
        const auto now = cpu_.microsteps();
        if (!p.granted) {
            if (now < p.serial_until || dma_requested) {
                const auto boundary = now < p.serial_until ? p.serial_until - now : 64;
                const auto n = std::min(cycles, boundary);
                cpu_.run_core(n);
                cycles -= n;
                continue;
            }
            if (!p.pending) {
                if (!safe_to_predict()) {
                    p.serial_until = now + 64;
                    continue;
                }
                p.submit(*this, disk_, cpu_.dma_finished());
            }
            p.collect();
            const auto count = p.predicted;
            if (!count) {
                p.serial_until = now + 64;
                continue;
            }
            p.end_state = static_cast<const FinchState&>(p.shadow);
            p.start = now;
            p.end = now + count;
            p.granted = true;
            p.partial = count < Pipeline::window;
            bus_.enable_fast_clock(clock_slot_, false);
            if (!p.partial)
                p.submit(p.end_state, disk_, cpu_.dma_finished());
        }
        const auto n = std::min(cycles, p.end - now);
        cpu_.run_core(n);
        cycles -= n;
        // An input arriving inside run_core can already have reconciled and revoked this grant.
        if (p.granted && cpu_.microsteps() == p.end) {
            p.committed_ticks += p.end - p.start;
            static_cast<FinchState&>(*this) = p.end_state;
            p.granted = false;
            bus_.enable_fast_clock(clock_slot_, true);
            if (p.partial)
                p.serial_until = p.end + 64;
        }
    }
}

}
