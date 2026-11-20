#include "dw4/engine/sim_selftest.hpp"

#include "dw4/engine/gekko_math.hpp"
#include "dw4/sim_math.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

// Built like the rest of the simulation (no contraction): the probe below is
// the proof that this target's flags hold.
namespace dw4::engine {

namespace {
std::uint64_t bits(double x) { return std::bit_cast<std::uint64_t>(x); }
std::uint32_t bits(float x) { return std::bit_cast<std::uint32_t>(x); }
double d(std::uint64_t b) { return std::bit_cast<double>(b); }
float f(std::uint32_t b) { return std::bit_cast<float>(b); }

// Results of the DOL's own instructions (tools/msl_golden.py, seed 7): one
// argument from each of the routine's ranges.
struct Golden {
    const char* name;
    std::uint64_t x, y, expected;
};
constexpr Golden kGolden[] = {
    {"sin", 0xbff1311b06ace67cull, 0, 0xbfec239bda0174e0ull},
    {"sin", 0xc0fb0706a0634b47ull, 0, 0xbfea6fc61fbb8daaull},
    {"cos", 0xc04134ae32cbf38dull, 0, 0xbfefa8e68b2ecac6ull},
    {"tan", 0xbff1311b06ace67cull, 0, 0xbffd8becba9a1743ull},
    {"tan", 0xc04134ae32cbf38dull, 0, 0x3fc2d0d7a27b336full},
    {"asin", 0x3fef1b685cfd2736ull, 0, 0x3ff5581588dc167aull},
    {"acos", 0xbfef411a6bd5eeceull, 0, 0x400766fd46376f0eull},
    {"atan", 0xc004a59dd68e5776ull, 0, 0xbff337dfaf756256ull},
    {"atan2", 0x403e2fd853350878ull, 0xc05560d0c69df60eull, 0x40066afbf8d005c5ull},
    {"exp", 0xbfd2e93754249722ull, 0, 0x3fe7d03fc70d8ed2ull},
    {"exp", 0xc07837727b3a3f5aull, 0, 0x1d000fb1d5826348ull},
    {"log", 0x40f10e05a8d57581ull, 0, 0x40264ef2d207e7f6ull},
    {"log10", 0x3fd767727ca98cc2ull, 0, 0xbfdbf5f9eeb16373ull},
    {"pow", 0x4024000000000000ull, 0xc000e97c68a0285bull, 0x3f7f80ca5f938518ull},
    {"pow", 0xc00d414f1bd3eff2ull, 0xc031000000000000ull, 0xbdf25f7ab577e31aull},
};

double run(const Golden& g) {
    const double x = d(g.x), y = d(g.y);
    if (!std::strcmp(g.name, "sin")) return sim::sin(x);
    if (!std::strcmp(g.name, "cos")) return sim::cos(x);
    if (!std::strcmp(g.name, "tan")) return sim::tan(x);
    if (!std::strcmp(g.name, "asin")) return sim::asin(x);
    if (!std::strcmp(g.name, "acos")) return sim::acos(x);
    if (!std::strcmp(g.name, "atan")) return sim::atan(x);
    if (!std::strcmp(g.name, "atan2")) return sim::atan2(x, y);
    if (!std::strcmp(g.name, "exp")) return sim::exp(x);
    if (!std::strcmp(g.name, "log")) return sim::log(x);
    if (!std::strcmp(g.name, "log10")) return sim::log10(x);
    return sim::pow(x, y);
}

const char* compute() {
    for (const auto& g : kGolden)
        if (bits(run(g)) != g.expected) return g.name;
    // The float versions go through double (the original's sinf).
    if (bits(sim::sin(f(0x3dcdae5a))) != bits(float(d(0x3FB9AABC3B509D5Aull)))) return "sinf";
    // NaN results are the canonical quiet NaN.
    if (bits(sim::log(-1.0)) != 0x7ff8000000000000ull || bits(sim::pow(-2.0, 0.5)) != 0x7ff8000000000000ull) return "NaN rule";
    if (bits(sim::cos(d(0x7ff0000000000000ull))) != 0x7ff8000000000000ull) return "NaN of cos(inf)";
    if (bits(sim::canonical(f(0xffc00000u))) != 0x7fc00000u) return "canonical float NaN";
    // fctiwz's conversions.
    if (sim::to_i32(3e9) != 2147483647 || sim::to_i32(-3e9) != -2147483647 - 1 || sim::to_i32(d(0x7ff8000000000000ull)) != -2147483647 - 1 ||
        sim::to_i32(-2.9) != -2)
        return "to_i32";
    // The Gekko arithmetic: fmadds rounds a * c + b once (1 + 2^-13 and
    // 1 - 2^-13: the product 1 - 2^-26 rounds to 1 as a float, fused
    // it keeps -2^-26), fmuls the double product rounded to single.
    volatile float fa = f(0x3f800400u), fc = f(0x3f7ff800u), fb = -1.0f;
    if (bits(gekko::madds(fa, fc, fb)) != bits(-0x1p-26f)) return "gekko madds";
    if (gekko::muls(fa, fc) != 1.0f) return "gekko muls";
    if (bits(gekko::frsqrte(1.0)) != 0x3feffe8000000000ull) return "gekko frsqrte";
    if (gekko::sqrt_newton(1234.5f) != std::sqrt(1234.5f)) return "gekko sqrt_newton";
    // No contraction in the simulation's code.
    if (sim_contraction_probe() != 0.0) return "contraction (a * b + c was fused)";
    // The float fused multiply-add on a double tie: (256 + 2^-15)(256 - 2^-15)
    // = 2^16 - 2^-30 onto 2^40 + 2^17 (one float ulp above 2^40) is just
    // below half an ulp; the double sum rounds onto the tie, which a second
    // rounding would take up to 2^40 + 2^18 (Bionic's x86_64 fmaf did).
    volatile float ta = 256.0f + 0x1p-15f, tb = 256.0f - 0x1p-15f, tc = 0x1p40f + 0x1p17f;
    if (bits(sim::fma(float(ta), float(tb), float(tc))) != bits(0x1p40f + 0x1p17f)) return "sim::fma on a double tie";
    // (The software path, every platform's fallback, also where an FMA
    // instruction answers sim::fma.)
    if (bits(sim::detail::fma_float(float(ta), float(tb), float(tc))) != bits(0x1p40f + 0x1p17f)) return "sim::fma's software path on a double tie";
    // And the double std::fma (correctly rounded on every path but the sign
    // of a zero when a * b underflows completely, never in the game's range).
    volatile double a = 1.0 + 0x1p-27, b = 1.0 - 0x1p-27, c = -1.0;
    if (std::fma(a, b, c) != -0x1p-54) return "std::fma";
    return nullptr;
}
} // namespace

double sim_contraction_probe() {
    volatile double a = 1.0 + 0x1p-27, b = 1.0 - 0x1p-27, c = -1.0;
    const double x = a, y = b, z = c;
    return x * y + z;
}

const char* sim_self_test_failure() {
    static const char* const failure = compute();
    return failure;
}

} // namespace dw4::engine
