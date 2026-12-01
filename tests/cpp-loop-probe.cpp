// Measure one complete stack-ABI call on the microcoded CPU6.
#include "cpu6.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr unsigned origin = 0x2000;
constexpr unsigned fixture = 0x4000;
using Block = std::array<std::uint8_t, 4096>;

void reach(centurion::Cpu6& cpu, unsigned address)
{
    const auto limit = cpu.microsteps() + 10'000'000;
    while ((!cpu.at_instruction_boundary() || cpu.pc() != address) && cpu.microsteps() < limit)
        cpu.run(1);
    if (!cpu.at_instruction_boundary() || cpu.pc() != address)
        throw std::runtime_error("Missing instruction boundary at " + std::to_string(address));
}

std::array<unsigned, 4> saved(const centurion::Cpu6& cpu)
{
    return {cpu.reg(2), cpu.reg(3), cpu.reg(4), cpu.reg(5)}; // X, Y, Z, S
}
}

int main(int argc, char** argv)
try {
    if (argc != 7)
        throw std::invalid_argument("Expected firmware spec image call entry return (decimal addresses)");
    const auto firmware = centurion::Firmware::load(argv[1], argv[2]);
    std::ifstream input(argv[3], std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open image");
    const std::vector<std::uint8_t> image {std::istreambuf_iterator<char>(input), {}};
    const auto call = std::stoul(argv[4]), entry = std::stoul(argv[5]), done = std::stoul(argv[6]);

    Block before, after;
    for (unsigned index = 0; std::cin.peek() != std::char_traits<char>::eof(); ++index) {
        if (!std::cin.read(reinterpret_cast<char*>(before.data()), before.size()) ||
            !std::cin.read(reinterpret_cast<char*>(after.data()), after.size()))
            throw std::invalid_argument("Truncated memory fixture");
        centurion::Backplane bus(firmware);
        centurion::Cpu6 cpu(bus, firmware);
        if (!cpu.uses_compiled_microcode()) throw std::runtime_error("CPU6 firmware differs from the native dispatch");
        cpu.reset();
        for (unsigned i = 0; !cpu.at_instruction_boundary() && i < 10'000; ++i)
            cpu.run(1);
        bus.load_ram(origin, image);
        bus.load_ram(fixture, before);
        cpu.set_pc(origin);
        reach(cpu, call);
        const auto registers = saved(cpu);
        if (registers[0] != 0x85e2 || registers[1] != 0x793d || registers[2] != 0x4ab6)
            throw std::runtime_error("Caller did not load register sentinels");
        const auto start = cpu.microsteps();
        reach(cpu, entry);
        const auto entered = cpu.microsteps();
        reach(cpu, done);
        if (saved(cpu) != registers || cpu.parity_fault())
            throw std::runtime_error("ABI or RAM parity mismatch in case " + std::to_string(index));
        if (!std::ranges::equal(after, bus.ram().subspan(fixture, after.size())))
            throw std::runtime_error("Memory mismatch in case " + std::to_string(index));
        std::cout << cpu.microsteps() - start << ' ' << cpu.microsteps() - entered
                  << ' ' << cpu.reg(1) << '\n';
    }
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
