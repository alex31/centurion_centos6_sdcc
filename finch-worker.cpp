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
    void submit(Finch& live, const FinchState& start);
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
};

Finch::Finch(Backplane& bus, Cpu6& cpu, const Firmware& firmware)
    : cpu_(cpu), bus_(bus)
{
    const auto* clock = std::getenv("CENTURION_FINCH_CLOCK");
    const std::string_view selected_clock = clock ? clock : "3600";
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
    shadow.disk_ = nullptr;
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

void Finch::Pipeline::submit(Finch& live, const FinchState& state)
{
    static_cast<FinchState&>(shadow) = state;
    shadow.disk_ = live.disk_;
    input = live.cpu_.dma_finished();
    ++live.stats_.windows;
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
    const std::string_view selected = mode ? mode : "auto";
    if (selected == "serial")
        return;
    automatic_ = selected == "auto";
    if (!automatic_ && selected != "dual" && selected != "inline")
        throw std::invalid_argument("CENTURION_FINCH_MODE must be auto, dual, inline or serial");
    pipeline_ = std::make_unique<Pipeline>(*this, automatic_ || selected == "dual");
    cpu_.scheduled_finch_ = this;
}

bool Finch::has_worker() const noexcept
{
    return pipeline_ && pipeline_->worker.joinable();
}

void Finch::set_maximum_speed(bool maximum)
{
    if (!automatic_ || maximum == has_worker())
        return;
    synchronize();
    if (maximum)
        pipeline_ = std::make_unique<Pipeline>(*this, true);
    else
        pipeline_.reset();
    next_idle_check_ = cpu_.microsteps();
}

Finch::~Finch()
{
    if (cpu_.scheduled_finch_ == this) {
        synchronize();
        if (std::getenv("CENTURION_FINCH_STATS"))
            std::fprintf(stderr, "Finch clocks %llu, windows %llu, committed %llu, replayed %llu\n",
                         static_cast<unsigned long long>(cpu_.microsteps()),
                         static_cast<unsigned long long>(stats_.windows),
                         static_cast<unsigned long long>(stats_.committed),
                         static_cast<unsigned long long>(stats_.replayed));
        if (automatic_ && std::getenv("CENTURION_FINCH_STATS"))
            std::fprintf(stderr, "Finch deferred idle clocks %llu\n", static_cast<unsigned long long>(stats_.idle));
        cpu_.scheduled_finch_ = nullptr;
    }
}

void Finch::synchronize(bool host_transfer)
{
    if (idle_period_) {
        finish_idle();
        // An observation can change a latch (including the end-of-slice sample).
        // Let the loop settle before proving recurrence or asking the worker.
        next_idle_check_ = cpu_.microsteps() + 64;
        if (pipeline_)
            pipeline_->serial_until = std::max(pipeline_->serial_until, next_idle_check_);
    }
    if (!pipeline_)
        return;
    auto& p = *pipeline_;
    // A window begun between successive status polls or DMA grants is usually
    // thrown away. Keep servicing the bus locally until one quiet window elapses.
    if (automatic_ && host_transfer)
        p.serial_until = cpu_.microsteps() + Pipeline::window;
    if (!p.granted && !p.pending)
        return;
    p.collect();
    if (p.granted) {
        const auto elapsed = cpu_.microsteps() - p.start;
        if (cpu_.microsteps() == p.end) {
            stats_.committed += elapsed;
            static_cast<FinchState&>(*this) = p.end_state;
        } else {
            stats_.replayed += elapsed;
            for (std::uint64_t i = 0; i < elapsed; ++i)
                advance_tick(cpu_.dma_finished());
        }
        p.granted = false;
        bus_.enable_fast_clock(clock_slot_, true);
    }
    p.serial_until = std::max(p.serial_until, cpu_.microsteps() + 64);
}

void Finch::run_cpu(std::uint64_t cycles)
{
    while (cycles) {
        const auto now = cpu_.microsteps();
        if (automatic_ && !idle_period_ && (!pipeline_ || !pipeline_->granted) && now >= next_idle_check_) {
            // Space out failed probes while firmware is outside a stationary polling loop.
            next_idle_check_ = now + 128;
            idle_period_ = find_idle_period();
            if (idle_period_) {
                if (pipeline_)
                    pipeline_->collect();
                idle_start_ = now;
                bus_.enable_fast_clock(clock_slot_, false);
            }
        }
        if (idle_period_) {
            constexpr std::uint64_t limit = 1u << 30;
            // An input inside run_core can wake the Finch. Revisit the policy
            // promptly even for callers that submit a very large CPU budget.
            const auto n = std::min({cycles, limit - (now - idle_start_), std::uint64_t{Pipeline::window}});
            cpu_.run_core(n);
            cycles -= n;
            if (idle_period_ && cpu_.microsteps() - idle_start_ == limit)
                finish_idle();
            continue;
        }
        if (!pipeline_) {
            const auto n = std::min(cycles, next_idle_check_ - now);
            cpu_.run_core(n);
            cycles -= n;
            continue;
        }
        auto& p = *pipeline_;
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
                p.submit(*this, *this);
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
                p.submit(*this, p.end_state);
        }
        const auto n = std::min(cycles, p.end - now);
        cpu_.run_core(n);
        cycles -= n;
        // An input or a change of execution policy inside run_core may revoke the grant.
        auto* active = pipeline_.get();
        if (active && active->granted && cpu_.microsteps() == active->end) {
            stats_.committed += active->end - active->start;
            static_cast<FinchState&>(*this) = active->end_state;
            active->granted = false;
            bus_.enable_fast_clock(clock_slot_, true);
            if (active->partial)
                active->serial_until = active->end + 64;
        }
    }
}

}
