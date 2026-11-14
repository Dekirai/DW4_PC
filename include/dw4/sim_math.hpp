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
// - Square roots, fabs, floor, fmod, fma and the four operations are
//   correctly rounded (or exact) in IEEE 754 and need no wrapper; the
//   simulation's targets are built without contraction into fused
//   multiply-adds (CMakeLists.txt checks the flags) and std::fma marks the
//   fused operations the original made.
// - A floating-point value converted to an integer out of range goes
//   through to_i32 / to_i64: x86 gives the "integer indefinite" (INT_MIN),
//   AArch64 saturates and makes 0 of a NaN, C++ calls it undefined. The rule
//   is the Gekko's fctiwz: truncation toward zero, saturated, NaN gives
//   INT_MIN.
// - canonical() is the NaN rule for hashing: a fingerprint or a canonical
//   snapshot never hashes a NaN's payload or sign.
// The start-up self-test of all of it: dw4/engine/sim_selftest.hpp.
#include "dw4/msl_math.hpp"

#include <cmath>
#include <cstdint>
#include <limits>

namespace dw4::sim {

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

} // namespace dw4::sim
