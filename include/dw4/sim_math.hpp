#pragma once

// dw4::sim: the math of everything that feeds the simulation state, the
// fingerprints, save states and the audio (docs/ANDROID.md, "Determinism
// across platforms"). Every platform computes the same bits:
//
// - The transcendental functions are the original's MSL routines
//   (dw4/msl_math.hpp), never the host's libm (UCRT, Bionic and the CRT's
//   FMA3 / SSE2 paths differ in the last bit). The float versions go through
//   double as the original's MSL did (sinf(x) = (float)sin((double)x)).
//   A NaN result is the canonical quiet NaN (the Gekko's default NaN): x86
//   makes 0xFFF8... for an invalid operation, AArch64 0x7FF8....
// - Square roots, fabs, floor, fmod and the four operations are correctly
//   rounded (or exact) in IEEE 754 and need no wrapper; the simulation's
//   targets are built without contraction into fused multiply-adds
//   (cmake/sim_flags.cmake checks the flags). The fused operations the
//   original made are sim::fma, never std::fma on floats: Bionic's x86_64
//   fmaf (the emulator's) rounds twice when the double sum of a * b and a
//   much larger c lands exactly on a float tie, so sim::fma computes the
//   float case itself (below). The double std::fma is correctly rounded on
//   every platform (UCRT without FMA3 and Bionic x86_64 return +0 instead
//   of -0 when a * b underflows completely; never in the game's range).
// - A floating-point value converted to an integer out of range goes
//   through to_i32 / to_i64: x86 gives the "integer indefinite" (INT_MIN),
//   AArch64 saturates and makes 0 of a NaN, C++ calls it undefined. The rule
//   is the Gekko's fctiwz: truncation toward zero, saturated, NaN gives
//   INT_MIN.
// - canonical() is the NaN rule for hashing: a fingerprint or a canonical
//   snapshot never hashes a NaN's payload or sign.
// The start-up self-test of all of it: dw4/engine/sim_selftest.hpp.
#include "dw4/msl_math.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#if defined(_MSC_VER) && defined(_M_X64)
#include <immintrin.h>
#include <intrin.h>
#endif

namespace dw4::sim {

// a * b + c rounded once to float (the Gekko's fmadds), the same bits on
// every platform without the host's fmaf. The product of two floats is
// exact in double; s = a * b + c is rounded once and TwoSum gives its
// rounding error exactly. Rounding s to float is then the correct result
// unless s lies exactly half way between two floats while the error is not
// 0 (the double rounding Bionic's x86_64 fmaf gets wrong): then s moves one
// double ulp toward the error first. Ties sit at bit 29 of the double's
// fraction for a normal float result and at the odd multiples of 2^-150
// below 2^-126 (the float's subnormal range). AArch64's fmadd instruction
// is the correctly rounded operation itself (no libm call); so is x86's
// FMA3 vfmadd, which MSVC builds (for any x86-64 CPU) take where the CPU
// has it (the same bits: on the PC the software path made the simulation
// 10-14 % slower than the host libm's build, docs/ANDROID.md "Phase C
// leftovers of the determinism"). The software path is detail::fma_float.
namespace detail {
inline float fma_float(float a, float b, float c) noexcept {
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
    const double ab = double(a) * double(b);
    double s = ab + double(c);
    const std::uint64_t bits = std::bit_cast<std::uint64_t>(s);
    const unsigned exponent = unsigned(bits >> 52) & 0x7ffu;
    if (exponent == 0x7ffu) return float(s); // inf, NaN
    const double bb = s - ab;
    const double error = (ab - (s - bb)) + (double(c) - bb);
    if (error != 0.0) {
        bool tie;
        if (exponent >= 1023u - 126u) {
            tie = (bits & 0x1fffffffull) == 0x10000000ull;
        } else {
            const double t = s * 0x1p150; // exact; |t| < 2^24
            const auto whole = std::int64_t(t);
            tie = double(whole) == t && (whole & 1) != 0;
        }
        if (tie) s = std::bit_cast<double>((error > 0.0) == (s > 0.0) ? bits + 1 : bits - 1);
    }
    return float(s);
}
#if defined(_MSC_VER) && defined(_M_X64)
// FMA3 and the OS saving the AVX state (cpuid 1: ECX bits 12, 27, 28;
// XCR0 bits 1 and 2), asked once at start-up. (A plain flag, not a local
// static: its guard cost every call more than the instruction saved. A
// call before the flag is set takes the software path: the same bits.)
inline bool detect_fma3() noexcept {
    int r[4]{};
    __cpuid(r, 1);
    const bool fma = (r[2] >> 12) & 1, osxsave = (r[2] >> 27) & 1, avx = (r[2] >> 28) & 1;
    return fma && osxsave && avx && (_xgetbv(0) & 6) == 6;
}
inline const bool cpu_fma3 = detect_fma3();
#endif
} // namespace detail
inline float fma(float a, float b, float c) noexcept {
#if defined(__aarch64__)
    return __builtin_fmaf(a, b, c);
#elif defined(_MSC_VER) && defined(_M_X64)
    if (detail::cpu_fma3) return _mm_cvtss_f32(_mm_fmadd_ss(_mm_set_ss(a), _mm_set_ss(b), _mm_set_ss(c)));
    return detail::fma_float(a, b, c);
#else
    return detail::fma_float(a, b, c);
#endif
}
// The original's double fmadd: std::fma (correctly rounded everywhere).
inline double fma(double a, double b, double c) noexcept { return std::fma(a, b, c); }
// Mixed argument types would quietly take the double operation and round
// twice: a call names its type.
template <class A, class B, class C>
void fma(A, B, C) = delete;

inline double canonical(double x) { return x == x ? x : std::numeric_limits<double>::quiet_NaN(); }
inline float canonical(float x) { return x == x ? x : std::numeric_limits<float>::quiet_NaN(); }

inline double sin(double x) { return canonical(msl::sin(x)); }
inline double cos(double x) { return canonical(msl::cos(x)); }
inline double tan(double x) { return canonical(msl::tan(x)); }
inline double asin(double x) { return canonical(msl::asin(x)); }
inline double acos(double x) { return canonical(msl::acos(x)); }
inline double atan(double x) { return canonical(msl::atan(x)); }
inline double atan2(double y, double x) { return canonical(msl::atan2(y, x)); }
inline double exp(double x) { return canonical(msl::exp(x)); }
inline double log(double x) { return canonical(msl::log(x)); }
inline double log10(double x) { return canonical(msl::log10(x)); }
inline double pow(double x, double y) { return canonical(msl::pow(x, y)); }

inline float sin(float x) { return canonical(float(msl::sin(double(x)))); }
inline float cos(float x) { return canonical(float(msl::cos(double(x)))); }
inline float tan(float x) { return canonical(float(msl::tan(double(x)))); }
inline float asin(float x) { return canonical(float(msl::asin(double(x)))); }
inline float acos(float x) { return canonical(float(msl::acos(double(x)))); }
inline float atan(float x) { return canonical(float(msl::atan(double(x)))); }
inline float atan2(float y, float x) { return canonical(float(msl::atan2(double(y), double(x)))); }
inline float exp(float x) { return canonical(float(msl::exp(double(x)))); }
inline float log(float x) { return canonical(float(msl::log(double(x)))); }
inline float log10(float x) { return canonical(float(msl::log10(double(x)))); }
inline float pow(float x, float y) { return canonical(float(msl::pow(double(x), double(y)))); }

// The length of (x, y) with the same result everywhere (the host's hypot
// differs between libraries): for floats the exact squares summed in
// double, correctly rounded square root, rounded to float; for doubles
// sqrt(x * x + y * y) (no protection against overflow, which game
// coordinates never reach). Not the original's: the original has no hypot;
// the test bots use it.
inline float hypot(float x, float y) { return float(std::sqrt(double(x) * double(x) + double(y) * double(y))); }
inline double hypot(double x, double y) { return std::sqrt(x * x + y * y); }

// fctiwz: truncation toward zero, saturated; NaN gives INT32_MIN.
constexpr std::int32_t to_i32(double x) {
    if (!(x == x)) return std::numeric_limits<std::int32_t>::min();
    if (x >= 2147483647.0) return std::numeric_limits<std::int32_t>::max();
    if (x <= -2147483648.0) return std::numeric_limits<std::int32_t>::min();
    return std::int32_t(x);
}
// The same rule for 64 bits.
constexpr std::int64_t to_i64(double x) {
    if (!(x == x)) return std::numeric_limits<std::int64_t>::min();
    if (x >= 9223372036854775807.0) return std::numeric_limits<std::int64_t>::max();
    if (x <= -9223372036854775808.0) return std::numeric_limits<std::int64_t>::min();
    return std::int64_t(x);
}
// A mixed sample as 16-bit PCM: rounded to nearest (ties to even, as lrint
// in the default rounding mode), saturated to -32768..32767; NaN gives
// -32768 (what the PC's lrint gave before: LONG_MIN, then saturated).
// Saturating the float first keeps every sample the same as rounding
// first, and never asks lrint for a value its long cannot hold (32 bits on
// Windows, 64 on Android: an overloaded sample beyond 2^31 went to opposite
// ends).
inline std::int16_t to_pcm16(float x) {
    if (!(x == x)) return -32768;
    return std::int16_t(std::lrint(x < -32768.0f ? -32768.0f : x > 32767.0f ? 32767.0f : x));
}

} // namespace dw4::sim
