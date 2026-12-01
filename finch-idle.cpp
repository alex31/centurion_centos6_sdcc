// C++ port of CenRE. Copyright (c) 2023 Meisaka Yukara.
// Distributed under the CenRE License in LICENSE.txt.
#include "finch.hpp"
#include "machine.hpp"

#include <algorithm>

namespace centurion
{

unsigned Finch::find_idle_period()
{
    const auto polling = [this] {
        return std::ranges::find(poll_addresses, sequencer_.pc) != poll_addresses.end();
    };
    if (!idle_rows_safe_ || !polling() || from_host_ || dma_requested || dma_active_ || dma_cycle_ ||
        data_edge_ != 128)
        return 0;
    if (disk_ && selected_unit_ == 1 &&
        ((drive_control_1_ & 0x40) || (drive_control_2_ & 0x10) || crc_enabled_ || crc_out_))
        return 0;

    // Prove a recurrence for the actual timing PROM, phase and ALU latches.
    // Under the guards above clock_controller cannot observe angular position,
    // touch RAM or the medium, or signal the CPU. Rotation can advance separately.
    const auto alu = alu_;
    const auto seq = sequencer_;
    const auto timing = timing_state_, timeout = timing_timeout_;
    const auto flag = flag_;
    const bool dma_end = cpu_.dma_finished();
    for (unsigned edges = 1; edges <= 64 && polling(); ++edges) {
        clock_controller(dma_end);
        if (timing_state_ == timing && timing_timeout_ == timeout && sequencer_ == seq &&
            flag_ == flag && alu_ == alu)
            return edges;
    }

    alu_ = alu;
    sequencer_ = seq;
    timing_state_ = timing;
    timing_timeout_ = timeout;
    flag_ = flag;
    return 0;
}

void FinchState::skip_rotation(std::uint64_t edges, bool nominal_spindle)
{
    constexpr unsigned turn = FinchImage::track_size * 8;
    // Four edges after an index, phase 0 has reloaded the byte counter and
    // phase 4 has asserted sector start. Every revolution reaches this state.
    const unsigned to_anchor = turn - rotation_ + 4;
    if (edges >= to_anchor) {
        edges = (edges - to_anchor) % turn;
        rotation_ = 4;
        index_ = true;
        sector_byte_ = sector_reload_;
        sector_start_ = 2;
    }
    while (edges && index_) {
        advance_rotation(nominal_spindle);
        --edges;
    }

    // Advance the span before the next index. Phase 0 clocks the byte counter.
    // It may still be below the reload value just after a register change.
    const unsigned span = std::min<std::uint64_t>(edges, turn - rotation_ - 1);
    const unsigned end = rotation_ + span;
    const auto byte_at = [&](unsigned bit) {
        const unsigned clocks = bit / 8 - rotation_ / 8;
        const unsigned until_reload = 0x1000 - sector_byte_;
        if (clocks < until_reload)
            return sector_byte_ + clocks;
        return sector_reload_ + (clocks - until_reload) % (0x1000 - sector_reload_);
    };
    const unsigned samples = (end + 4) / 8 - (rotation_ + 4) / 8;
    if (samples) {
        // Phase 4 either loads 2 or decrements to zero. At most the two
        // most recent samples can still affect the sector-start latch.
        const unsigned last = end - (end + 4) % 8;
        if (byte_at(last) == 0xfff)
            sector_start_ = 2;
        else if (samples == 1)
            sector_start_ -= sector_start_ != 0;
        else
            sector_start_ = byte_at(last - 8) == 0xfff ? 1 : 0;
    }
    sector_byte_ = byte_at(end);
    rotation_ = end;
    // Up to four edges across the final wrap, including the rising index.
    for (edges -= span; edges; --edges)
        advance_rotation(nominal_spindle);
}

void Finch::finish_idle()
{
    // run_cpu bounds a deferred interval to 2^30 CPU clocks.
    const auto elapsed = cpu_.microsteps() - idle_start_;
    stats_.idle += elapsed;
    auto edges = elapsed;
    if (nominal_spindle_) {
        constexpr unsigned cpu_hz = Machine::nominal_clock;
        const auto phase = servo_remainder_ + elapsed * (FinchImage::servo_hz - cpu_hz);
        edges += phase / cpu_hz;
        servo_remainder_ = phase % cpu_hz;
    }
    const auto tail = edges % idle_period_;
    skip_rotation(edges - tail, nominal_spindle_);
    const bool dma_end = cpu_.dma_finished();
    for (unsigned i = 0; i < tail; ++i) {
        advance_rotation(nominal_spindle_);
        clock_controller(dma_end);
    }
    idle_period_ = 0;
    bus_.enable_fast_clock(clock_slot_, true);
}

}
