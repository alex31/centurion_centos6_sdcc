// C++ port of CenRE. Copyright (c) 2023 Meisaka Yukara.
// Distributed under the CenRE License in LICENSE.txt.
#pragma once
#include "cpu6.hpp"

// GCC 15 miscounts instrumented musttail edges. Use bounded dispatch in both PGO passes.
#if __has_cpp_attribute(gnu::musttail) && !defined(CPU6_PGO)
#define CPU6_TAIL_CALL [[gnu::musttail]]
#endif

namespace centurion
{
struct CompiledCore {
    using Handler = void (*)(Cpu6&, std::uint64_t);
    static bool matches(const std::array<MicroWord, 2048>& words) noexcept;
    static void run(Cpu6& cpu, std::uint64_t cycles);
    template <unsigned Address> static void execute(Cpu6& cpu, std::uint64_t remaining);
    static const std::array<Handler, 2048> handlers;
};
}
