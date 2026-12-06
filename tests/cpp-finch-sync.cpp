#include "machine.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace centurion;

namespace {
void require(bool ok, const char* message, std::uint64_t clock)
{
    if (!ok)
        throw std::runtime_error(std::string(message) + " at clock " + std::to_string(clock));
}

struct Edge {
    Cpu6::MicroState cpu;
    unsigned micro_pc, pc, physical, conditions, level, map;
    bool dma_request, dma_end, parity;
    bool operator==(const Edge&) const = default;
};

class Monitor final : public Device {
public:
    explicit Monitor(Machine& machine)
        : machine(machine)
    {
        machine.bus.clock_every_microstep(*this);
        machine.bus.attach(*this, 0x3f680, 1, Backplane::Irq::Wired);
        machine.finch.observe_dma([this](Finch::DmaByte b) {
            const auto ram = this->machine.bus.ram();
            require(b.address < ram.size() && ram[b.address] == b.value, "DMA data and physical RAM disagree",
                b.clock);
            bytes.push_back(b);
        });
    }
    std::uint8_t read(unsigned) override { return 0; }
    void write(unsigned, std::uint8_t) override { }
    bool signals_irq_changes() const noexcept override { return true; }
    void acknowledge() override { drive_irq(0); }
    void tick(unsigned) override
    {
        auto& cpu = machine.cpu;
        if (stress) {
            // Call back on the edge, including the two sides of a forecast boundary.
            const auto t = cpu.microsteps();
            if (t == 4095 || t == 4096 || t == 4097 || t == 82'023) {
                replies.push_back(machine.finch.read(1));
                replies.push_back(machine.finch.read(0));
            }
            if (t == 13'333) {
                machine.finch.write(0, 0x55);
                auto status = machine.finch.read(1);
                require((status & 2) && machine.finch.read(1) == status, "F800/F801 handshake", t);
                machine.finch.write(1, 0);
                require((machine.finch.read(1) & 11) == 0, "FFC reset", t);
            }
            if (t == 19'777) {
                drive_irq(7);
                require(machine.bus.interrupt_pending(6), "IRQ visible on assertion", t);
            }
            if (t == 19'799)
                drive_irq(0);
            if (t == 25'001)
                cpu.reset();
            if (t == 68'031)
                machine.finch.eject();
            if (t == 71'023)
                machine.finch.mount(
                    FinchImage("replacement", std::vector<std::uint8_t>(FinchImage::platter_size), true));
        }
        edges.push_back({ cpu.micro_state(), cpu.micro_pc(), cpu.pc(), cpu.physical_address(),
            cpu.condition_codes(), cpu.level(), cpu.map(), machine.finch.dma_requested, cpu.dma_finished(),
            cpu.parity_fault() });
    }
    Machine& machine;
    bool stress {};
    std::vector<Edge> edges;
    std::vector<Finch::DmaByte> bytes;
    std::vector<unsigned> replies;
};

std::unique_ptr<Machine> make_machine(const Firmware& firmware, const char* mode)
{
    if (setenv("CENTURION_FINCH_MODE", mode, 1))
        throw std::runtime_error("setenv failed");
    return std::make_unique<Machine>(firmware);
}

bool nominal_spindle()
{
    const char* clock = std::getenv("CENTURION_FINCH_CLOCK");
    return !clock || std::string_view(clock) == "3600";
}

void check_bulk_rotation()
{
    constexpr unsigned turn = FinchImage::track_size * 8;
    constexpr std::array<unsigned, 8> reloads {0, 1, 347, 2047, 4000, 4093, 4094, 4095};
    constexpr std::array<unsigned, 17> positions {0, 1, 3, 4, 7, 8, 9, 10, 11, 12, 16, 2001,
                                                  turn - 9, turn - 5, turn - 4, turn - 2, turn - 1};
    constexpr std::array<unsigned, 14> lengths {0, 1, 3, 4, 7, 8, 12, 16, 47, 48, 8191, turn - 1,
                                                turn + 4, 3 * turn + 7};
    std::uint32_t seed = 41;
    for (bool nominal : {false, true}) {
        for (auto position : positions) {
            for (auto reload : reloads) {
                for (auto length : lengths) {
                    seed = 1664525u * seed + 1013904223u;
                    FinchState direct;
                    direct.rotation_ = position;
                    direct.index_ = position < (nominal ? 8u : 10u) && (seed & 1);
                    direct.sector_reload_ = reload;
                    direct.sector_byte_ = (seed & 2) ? 4095 - (seed % 4) : (seed >> 16) % 4096;
                    direct.sector_start_ = seed % 3;
                    auto bulk = direct;
                    bulk.skip_rotation(length, nominal);
                    for (unsigned i = 0; i < length; ++i)
                        direct.advance_rotation(nominal);
                    require(bulk == direct, "bulk spindle or sector timing differs", position + length);
                }
            }
        }
    }
}

void check_index(const Firmware& firmware)
{
    // Observe every rising edge on the serial board. On the dual board run long
    // windows and verify the pin immediately before and at each observed edge.
    auto serial = make_machine(firmware, "serial");
    auto dual = make_machine(firmware, "auto");
    for (auto* machine : { serial.get(), dual.get() }) {
        machine->finch.mount(FinchImage("rotation", std::vector<std::uint8_t>(FinchImage::platter_size)));
        machine->reset();
    }
    bool previous = false;
    unsigned turns = 0, last = 0, short_periods = 0, long_periods = 0;
    for (unsigned clock = 1; clock <= Machine::nominal_clock; ++clock) {
        serial->cpu.run(1);
        const bool index = serial->finch.state_at_cpu_edge().index_;
        constexpr unsigned bits_per_turn = FinchImage::track_size * 8;
        const auto servo = std::uint64_t(clock) * bits_per_turn * 60 / Machine::nominal_clock;
        require(index == (servo >= bits_per_turn && servo % bits_per_turn < 8), "index pulse width", clock);
        if (index && !previous) {
            const auto period = clock - last;
            require(period == 83'333 || period == 83'334, "index period outside one CPU edge", clock);
            short_periods += period == 83'333;
            long_periods += period == 83'334;
            dual->cpu.run(period - 1);
            require(!dual->finch.state_at_cpu_edge().index_, "early dual-core index", clock - 1);
            dual->cpu.run(1);
            require(dual->finch.state_at_cpu_edge().index_, "late dual-core index", clock);
            ++turns;
            last = clock;
            dual->finch.set_maximum_speed(turns % 2 == 0);
            require(dual->finch.has_worker() == (turns % 2 == 0), "worker mode at index", clock);
        }
        previous = index;
    }
    require(turns == 60 && last == Machine::nominal_clock, "spindle drift over one second", last);
    std::cout << "PASS 60 revolutions in " << last << " CPU clocks: " << short_periods
              << " periods of 83333 and " << long_periods << " of 83334\n";
}

void check_worker_handoffs(const Firmware& firmware)
{
    constexpr std::array<unsigned, 8> runs {1, 64, 65, 4095, 4096, 4097, 8192, 100};
    for (unsigned lifetime = 0; lifetime < 8; ++lifetime) {
        auto reference = make_machine(firmware, "serial");
        const bool threaded = lifetime % 2 == 0;
        auto candidate = make_machine(firmware, threaded ? "dual" : "inline");
        reference->finch.set_maximum_speed(true);
        candidate->finch.set_maximum_speed(false);
        require(!reference->finch.has_worker() && candidate->finch.has_worker() == threaded, "forced execution mode", 0);
        reference->reset();
        candidate->reset();
        std::uint32_t seed = 193 + lifetime;
        for (unsigned i = 0; i < 2048; ++i) {
            seed = 1664525u * seed + 1013904223u;
            const auto count = runs[(seed >> 16) % runs.size()];
            reference->cpu.run(count);
            candidate->cpu.run(count);
            if ((seed >> 28) < 6) {
                require(reference->finch.state_at_cpu_edge() == candidate->finch.state_at_cpu_edge(),
                    "worker handoff lost a result", candidate->cpu.microsteps());
            }
        }
        // Also destroy a controller with a window in flight.
        candidate->cpu.run(4097);
    }
    std::cout << "PASS repeated Finch work submission, collection, cancellation and shutdown\n";
}

void compare(Monitor& a, Monitor& b)
{
    auto& x = a.machine;
    auto& y = b.machine;
    const auto t = x.cpu.microsteps();
    const auto mismatch = std::mismatch(a.edges.begin(), a.edges.end(), b.edges.begin(), b.edges.end());
    require(mismatch.first == a.edges.end() && mismatch.second == b.edges.end(), "CPU or DMA edge differs",
        t - a.edges.size() + (mismatch.first - a.edges.begin()) + 1);
    require(a.bytes == b.bytes && a.replies == b.replies, "DMA byte or MMIO response differs", t);
    require(y.cpu.microsteps() == t && x.cpu.register_ram() == y.cpu.register_ram()
            && x.cpu.page_ram() == y.cpu.page_ram() && std::ranges::equal(x.bus.ram(), y.bus.ram()),
        "CPU memory differs", t);
    auto& fs = x.finch.state_at_cpu_edge();
    require(fs == y.finch.state_at_cpu_edge(), "Finch latches, RAM or ALU differ", t);
    constexpr unsigned track_bits = FinchImage::track_size * 8;
    const auto bit = nominal_spindle() ? t * track_bits * 60 / Machine::nominal_clock : t;
    require(fs.rotation_ == bit % track_bits, "disk phase differs", t);
    a.edges.clear();
    b.edges.clear();
}

// Exercise the normal batched bus with no per-edge Monitor attached.
enum class DmaEvent { StartHawk, ReplaceFinch };

void check_dma_event(const Firmware& firmware, std::span<const std::uint8_t> program, DmaEvent event)
{
    struct Observations {
        std::vector<Finch::DmaByte> bytes;
        bool event_during_dma {};
    } a, b;
    auto serial = make_machine(firmware, "serial");
    auto automatic = make_machine(firmware, "auto");
    const auto prepare = [&](Machine& machine, Observations& log) {
        machine.hawk.mount(0, HawkImage("scratch", std::vector<std::uint8_t>(400 * 12992, 0x55)));
        machine.finch.mount(FinchImage("scratch", std::vector<std::uint8_t>(2 * FinchImage::platter_size)));
        machine.reset();
        while (!machine.cpu.at_instruction_boundary() && machine.cpu.microsteps() < 10'000)
            machine.step();
        machine.bus.load_ram(0x2000, program);
        machine.cpu.set_pc(0x2000);
        machine.finch.observe_dma([&machine, &log, event](Finch::DmaByte byte) {
            log.bytes.push_back(byte);
            if (log.bytes.size() == 128) {
                log.event_during_dma = machine.finch.dma_requested;
                if (event == DmaEvent::StartHawk) {
                    machine.hawk.write(3, 1);
                    machine.hawk.write(8, 1);
                    log.event_during_dma &= machine.hawk.dma_requested;
                } else {
                    machine.finch.eject();
                    machine.finch.mount(FinchImage("protected",
                        std::vector<std::uint8_t>(FinchImage::platter_size, 0x77), true));
                    machine.finch.write(1, 0);
                }
            }
        });
    };
    prepare(*serial, a);
    prepare(*automatic, b);
    for (unsigned slice = 0; slice < 80; ++slice) {
        automatic->finch.set_maximum_speed(slice % 2 == 0);
        serial->run_slice(100'000);
        automatic->run_slice(100'000);
        const auto t = serial->cpu.microsteps();
        require(t == automatic->cpu.microsteps() && serial->cpu.micro_state() == automatic->cpu.micro_state()
                && serial->cpu.register_ram() == automatic->cpu.register_ram()
                && serial->cpu.page_ram() == automatic->cpu.page_ram()
                && serial->cpu.dma_finished() == automatic->cpu.dma_finished()
                && serial->hawk.dma_requested == automatic->hawk.dma_requested
                && std::ranges::equal(serial->bus.ram(), automatic->bus.ram())
                && serial->finch.state_at_cpu_edge() == automatic->finch.state_at_cpu_edge() && a.bytes == b.bytes,
            "concurrent Hawk/Finch or batched bus state differs", t);
    }
    require(a.event_during_dma && b.event_during_dma && !serial->hawk.dma_requested
            && serial->hawk.image(0)->data == automatic->hawk.image(0)->data
            && serial->finch.image()->data == automatic->finch.image()->data,
        "concurrent requests or disk images differ", serial->cpu.microsteps());
    if (event == DmaEvent::ReplaceFinch)
        require(std::ranges::all_of(automatic->finch.image()->data, [](auto b) { return b == 0x77; }),
            "write-protected replacement image changed", automatic->cpu.microsteps());
}

void run(const Firmware& fw, std::span<const std::uint8_t> program, bool stress, bool adaptive = false)
{
    auto reference = make_machine(fw, "serial");
    auto candidate = make_machine(fw, adaptive ? "auto" : "dual");
    for (auto* machine : { reference.get(), candidate.get() }) {
        machine->finch.mount(FinchImage("scratch", std::vector<std::uint8_t>(2 * FinchImage::platter_size)));
        machine->reset();
    }
    Monitor a(*reference), b(*candidate);
    a.stress = b.stress = stress;
    while (!reference->cpu.at_instruction_boundary() && reference->cpu.microsteps() < 10'000) {
        reference->step();
        candidate->step();
    }
    compare(a, b);
    for (auto* machine : { reference.get(), candidate.get() }) {
        machine->bus.load_ram(0x2000, program);
        machine->cpu.set_pc(0x2000);
    }
    const auto target = stress ? 470'000u : 20'000'000u;
    std::uint32_t seed = 2026;
    bool maximum = true;
    unsigned switches_during_dma = 0;
    while (reference->cpu.microsteps() < target) {
        seed = 1664525u * seed + 1013904223u;
        auto chunk = std::min<std::uint64_t>(target - reference->cpu.microsteps(), 1 + seed % 13763);
        const bool disk_slice = adaptive && !stress && reference->cpu.microsteps() < 4'500'000;
        if (disk_slice || (stress && chunk > 5000)) {
            if (disk_slice)
                chunk = 100'000;
            reference->run_slice(chunk);
            candidate->run_slice(chunk);
        } else {
            const auto before = reference->cpu.microsteps();
            for (std::uint64_t i = 0; i < chunk; ++i) {
                reference->step();
                if (!stress && reference->cpu.at_instruction_boundary() && reference->cpu.pc() == 0x201a)
                    break;
            }
            const auto elapsed = reference->cpu.microsteps() - before;
            for (std::uint64_t i = 0; i < elapsed; ++i) {
                if (adaptive && candidate->finch.dma_requested && switches_during_dma < 8) {
                    maximum = !maximum;
                    candidate->finch.set_maximum_speed(maximum);
                    ++switches_during_dma;
                }
                candidate->step();
            }
        }
        if (adaptive) {
            maximum = !maximum;
            candidate->finch.set_maximum_speed(maximum);
            require(candidate->finch.has_worker() == maximum, "worker speed transition", candidate->cpu.microsteps());
        }
        compare(a, b);
        if (!stress && reference->cpu.at_instruction_boundary() && reference->cpu.pc() == 0x201a)
            break;
    }
    const auto finished = reference->cpu.microsteps();
    if (!stress && !nominal_spindle())
        require(finished == 5'237'569, "legacy timing", finished);
    require(reference->finch.image()->data == candidate->finch.image()->data, "disk contents", finished);
    if (!stress) {
        require(reference->cpu.pc() == 0x201a && reference->cpu.reg(1) == 0 && !a.bytes.empty(),
            "disk guest completion", finished);
        if (adaptive)
            require(switches_during_dma != 0, "missing switch during active DMA", finished);
    }
    std::cout << "PASS " << (stress ? "MMIO, reset and disk exchange" : "Finch sector program") << ", "
              << finished << " compared CPU edges, " << a.bytes.size() << " dated DMA bytes\n";
}
}

int main(int argc, char** argv)
try {
    if (argc != 4)
        throw std::invalid_argument("Usage: cpp-finch-sync FIRMWARE SPEC FINCH_PROGRAM");
    const auto firmware = Firmware::load(argv[1], argv[2]);
    std::ifstream input(argv[3], std::ios::binary);
    if (!input)
        throw std::runtime_error("cannot open Finch program");
    const std::vector<std::uint8_t> code { std::istreambuf_iterator<char>(input), {} };
    check_bulk_rotation();
    if (nominal_spindle())
        check_index(firmware);
    run(firmware, code, false);
    run(firmware, code, true);
    run(firmware, code, false, true);
    run(firmware, code, true, true);
    check_dma_event(firmware, code, DmaEvent::StartHawk);
    check_dma_event(firmware, code, DmaEvent::ReplaceFinch);
    check_worker_handoffs(firmware);
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
