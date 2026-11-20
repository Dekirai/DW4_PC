// The MSL math library (dw4/msl_math.hpp) against the original's results,
// dw4::sim's rules and the start-up self-test (docs/ANDROID.md,
// "Determinism across platforms").
//
//   dw4_msl_math_tests                 the checks (ctest)
//   dw4_msl_math_tests --vectors F...  every "name x [y] result" line of the
//                                      files (tools/msl_golden.py's output:
//                                      the DOL's own instructions) against
//                                      the transcription, and every "fmaf a
//                                      b c result" line (float bits, exact
//                                      rational arithmetic) against
//                                      dw4::sim::fma; prints the count and
//                                      how many the host's fmaf misses
//   dw4_msl_math_tests --sweep        per routine: the hash of the MSL
//                                      results over a fixed sweep of
//                                      arguments, and how many of them the
//                                      host's libm computes differently
//                                      (the same hashes on every platform;
//                                      the counts are the host's gap)
#include "dw4/engine/collision.hpp"
#include "dw4/engine/gekko_math.hpp"
#include "dw4/engine/actor.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/sim_selftest.hpp"
#include "dw4/msl_math.hpp"
#include "dw4/sim_format.hpp"
#include "dw4/sim_math.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
std::uint64_t b(double x) { return std::bit_cast<std::uint64_t>(x); }
double d(std::uint64_t v) { return std::bit_cast<double>(v); }

constexpr const char* kNames[] = {"sin", "cos", "tan", "asin", "acos", "atan", "atan2", "exp", "log", "log10", "pow"};
bool two_arguments(const std::string& name) { return name == "atan2" || name == "pow"; }

double msl_call(const std::string& name, double x, double y) {
    if (name == "sin") return dw4::msl::sin(x);
    if (name == "cos") return dw4::msl::cos(x);
    if (name == "tan") return dw4::msl::tan(x);
    if (name == "asin") return dw4::msl::asin(x);
    if (name == "acos") return dw4::msl::acos(x);
    if (name == "atan") return dw4::msl::atan(x);
    if (name == "atan2") return dw4::msl::atan2(x, y);
    if (name == "exp") return dw4::msl::exp(x);
    if (name == "log") return dw4::msl::log(x);
    if (name == "log10") return dw4::msl::log10(x);
    if (name == "pow") return dw4::msl::pow(x, y);
    throw std::runtime_error("unknown routine " + name);
}

double host_call(const std::string& name, double x, double y) {
    if (name == "sin") return std::sin(x);
    if (name == "cos") return std::cos(x);
    if (name == "tan") return std::tan(x);
    if (name == "asin") return std::asin(x);
    if (name == "acos") return std::acos(x);
    if (name == "atan") return std::atan(x);
    if (name == "atan2") return std::atan2(x, y);
    if (name == "exp") return std::exp(x);
    if (name == "log") return std::log(x);
    if (name == "log10") return std::log10(x);
    return std::pow(x, y);
}

// Results of the DOL's own instructions (tools/msl_golden.py, seed 7, one
// argument of each range the routine's branches split, and the 0.5 / 2 / 1
// cases of pow).
struct Golden {
    const char* name;
    std::uint64_t x, y, expected;
};
constexpr Golden kGolden[] = {
    {"sin", 0xbfd20a1e4d77a284ull, 0, 0xbfd1cd35b2fb868bull},
    {"sin", 0xbff1311b06ace67cull, 0, 0xbfec239bda0174e0ull},
    {"sin", 0xc04134ae32cbf38dull, 0, 0xbfc29da0e060ec92ull},
    {"sin", 0xc0fb0706a0634b47ull, 0, 0xbfea6fc61fbb8daaull},
    {"cos", 0xbfd20a1e4d77a284ull, 0, 0x3feebcb972bf20afull},
    {"cos", 0xbff1311b06ace67cull, 0, 0x3fde79c3d7d0b97eull},
    {"cos", 0xc04134ae32cbf38dull, 0, 0xbfefa8e68b2ecac6ull},
    {"cos", 0xc0fb0706a0634b47ull, 0, 0x3fe207da66eb5d97ull},
    {"tan", 0xbfd20a1e4d77a284ull, 0, 0xbfd2886fb6dc65a2ull},
    {"tan", 0xbff1311b06ace67cull, 0, 0xbffd8becba9a1743ull},
    {"tan", 0xc04134ae32cbf38dull, 0, 0x3fc2d0d7a27b336full},
    {"tan", 0xc0fb0706a0634b47ull, 0, 0xbff775906a85f811ull},
    {"asin", 0xbfc68ca5e0d58b24ull, 0, 0xbfc6aaee875b9ed4ull},
    {"asin", 0xbfd1311b06ace67cull, 0, 0xbfd167d4b8df141bull},
    {"asin", 0x3fef1b685cfd2736ull, 0, 0x3ff5581588dc167aull},
    {"asin", 0xbfef411a6bd5eeceull, 0, 0xbff5abff382ab104ull},
    {"acos", 0xbfc68ca5e0d58b24ull, 0, 0x3ffbf759252fa0f3ull},
    {"acos", 0xbfd1311b06ace67cull, 0, 0x3ffd7bf0827bf21full},
    {"acos", 0x3fef1b685cfd2736ull, 0, 0x3fce4f2e5b40b4f7ull},
    {"acos", 0xbfef411a6bd5eeceull, 0, 0x400766fd46376f0eull},
    {"atan", 0xbfc44b62172696d4ull, 0, 0xbfc4207e71a601a1ull},
    {"atan", 0xbfd6596fef13f86eull, 0, 0xbfd580877ed39f94ull},
    {"atan", 0xc004a59dd68e5776ull, 0, 0xbff337dfaf756256ull},
    {"atan", 0xc120e464243e0f0cull, 0, 0xbff921f96f4eb275ull},
    {"atan2", 0xc0419de197a6d4b4ull, 0xc05175216d48484cull, 0xc00564f9b495710dull},
    {"atan2", 0x403e2fd853350878ull, 0xc05560d0c69df60eull, 0x40066afbf8d005c5ull},
    {"atan2", 0x401cb4a26d69baa0ull, 0xc03adcba3a6e2820ull, 0x40070b5528d218b9ull},
    {"atan2", 0xc056199d1f907938ull, 0x3ff7cb5a45e11800ull, 0xbff8dd14eb709dc7ull},
    {"exp", 0xbfbb0f2d743373c4ull, 0, 0x3fecca4b828a6431ull},
    {"exp", 0xbfd2e93754249722ull, 0, 0x3fe7d03fc70d8ed2ull},
    {"exp", 0xc039cf054c31ed54ull, 0, 0x3d9b35384457a76bull},
    {"exp", 0xc07837727b3a3f5aull, 0, 0x1d000fb1d5826348ull},
    {"log", 0x3fef8b41cbafebd2ull, 0, 0xbf8d654ce2a61695ull},
    {"log", 0x3fd767727ca98cc2ull, 0, 0xbff018765e8c378bull},
    {"log", 0x40f10e05a8d57581ull, 0, 0x40264ef2d207e7f6ull},
    {"log", 0x1d74b43fe33257daull, 0, 0xc077e5c083c10c07ull},
    {"log10", 0x3fef8b41cbafebd2ull, 0, 0xbf7988648fc7ad05ull},
    {"log10", 0x3fd767727ca98cc2ull, 0, 0xbfdbf5f9eeb16373ull},
    {"log10", 0x40f10e05a8d57581ull, 0, 0x4013607783cf51f6ull},
    {"log10", 0x1d74b43fe33257daull, 0, 0xc064c1cfd7567f72ull},
    {"pow", 0x4024000000000000ull, 0xc000e97c68a0285bull, 0x3f7f80ca5f938518ull},
    {"pow", 0x3ff822c83be57f0cull, 0x400351d220c5c7fcull, 0x4005972a7510110full},
    {"pow", 0x3fe37a18daed7a30ull, 0x402cb4a26d69baa0ull, 0x3f4a5646ced85ea0ull},
    {"pow", 0xc00d414f1bd3eff2ull, 0xc031000000000000ull, 0xbdf25f7ab577e31aull},
};

void golden() {
    for (const auto& g : kGolden) {
        const double r = msl_call(g.name, d(g.x), d(g.y));
        char text[160];
        std::snprintf(text, sizeof text, "MSL %s(%016llx, %016llx) = %016llx, the DOL gives %016llx", g.name, (unsigned long long)g.x,
                      (unsigned long long)g.y, (unsigned long long)b(r), (unsigned long long)g.expected);
        check(b(r) == g.expected, text);
    }
    // Special values the routines branch on.
    check(dw4::msl::pow(9.0, 0.5) == 3.0 && dw4::msl::pow(3.0, 2.0) == 9.0 && dw4::msl::pow(5.0, 1.0) == 5.0 &&
              dw4::msl::pow(-2.0, 3.0) == -8.0 && dw4::msl::pow(7.0, 0.0) == 1.0,
          "pow: sqrt, square, identity, odd integer, zero exponent");
    check(dw4::msl::exp(0.0) == 1.0 && dw4::msl::log(1.0) == 0.0 && dw4::msl::log10(1000.0) == 3.0 && dw4::msl::tan(0.0) == 0.0,
          "exp(0), log(1), log10(1000), tan(0)");
    check(std::isinf(dw4::msl::exp(800.0)) && dw4::msl::exp(-800.0) == 0.0, "exp overflow / underflow");
    // |y| > 2^31 with x < 0 and y an odd integer: the DOL's over- and
    // underflow are unsigned (fdlibm 5.3; tests/msl_edge_vectors.txt).
    check(b(dw4::msl::pow(-2.0, 0x1p33 + 1)) == 0x7ff0000000000000ull && b(dw4::msl::pow(-2.0, 1e10 + 1)) == 0x7ff0000000000000ull,
          "pow(-2, 2^33 + 1) = +inf as the DOL");
    check(b(dw4::msl::pow(-0.5, 0x1p33 + 1)) == 0 && b(dw4::msl::pow(-0.5, 1e10 + 1)) == 0, "pow(-0.5, 2^33 + 1) = +0 as the DOL");
    check(std::isinf(dw4::msl::log(0.0)) && dw4::msl::log(0.0) < 0, "log(0) = -inf");
}

void sim_rules() {
    // Float versions: through double, the result rounded once to float.
    for (const float x : {0.1f, -0.7853982f, 1.5f, 3.1f, 100.25f}) {
        check(dw4::sim::sin(x) == float(dw4::msl::sin(double(x))) && dw4::sim::cos(x) == float(dw4::msl::cos(double(x))) &&
                  dw4::sim::tan(x) == float(dw4::msl::tan(double(x))),
              "sim float sin / cos / tan through double");
        check(dw4::sim::atan2(x, 2.0f) == float(dw4::msl::atan2(double(x), 2.0)), "sim float atan2 through double");
    }
    check(dw4::sim::pow(10.0f, -1.5f) == float(dw4::msl::pow(10.0, -1.5)), "sim float pow through double");
    // NaN: canonical (the Gekko's default NaN).
    check(b(dw4::sim::log(-1.0)) == 0x7ff8000000000000ull, "log(-1) canonical NaN");
    check(b(dw4::sim::acos(2.0)) == 0x7ff8000000000000ull, "acos(2) canonical NaN");
    check(b(dw4::sim::sin(d(0xfff0000000000000ull))) == 0x7ff8000000000000ull, "sin(-inf) canonical NaN");
    check(std::bit_cast<std::uint32_t>(dw4::sim::canonical(std::bit_cast<float>(0xffc00000u))) == 0x7fc00000u, "x86's default NaN made canonical");
    check(b(dw4::sim::canonical(d(0xfff8000000000000ull))) == 0x7ff8000000000000ull, "x86's default double NaN made canonical");
    check(dw4::sim::canonical(-0.0) == 0.0 && std::signbit(dw4::sim::canonical(-0.0)), "canonical keeps -0");
    // fctiwz conversions.
    check(dw4::sim::to_i32(2147483648.0) == 2147483647 && dw4::sim::to_i32(-2147483649.0) == -2147483647 - 1, "to_i32 saturates");
    check(dw4::sim::to_i32(d(0x7ff8000000000000ull)) == -2147483647 - 1, "to_i32(NaN) = INT_MIN");
    check(dw4::sim::to_i32(-1.999) == -1 && dw4::sim::to_i32(1.999) == 1, "to_i32 truncates");
    check(dw4::sim::to_i64(1e30) == 9223372036854775807ll && dw4::sim::to_i64(-1e30) == -9223372036854775807ll - 1, "to_i64 saturates");
}

// The conversions outside the Lua bridge (docs/ANDROID.md, "Determinism
// across platforms"): the same results as the plain casts inside the
// range, fctiwz's rule (saturated, NaN INT_MIN) outside it.
void conversion_sites() {
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    // 16-bit PCM (axmix Output::saturate): lrint and clamp as before for every
    // in-range float (a sweep of quarter steps around the limits), saturated
    // beyond the long of either platform.
    int differences = 0;
    for (float v = -40000.0f; v <= 40000.0f; v += 0.25f) {
        const long old = std::clamp(std::lrint(v), -32768L, 32767L);
        if (dw4::sim::to_pcm16(v) != old) ++differences;
    }
    check(differences == 0, "to_pcm16 = clamp(lrint) inside the long's range (" + std::to_string(differences) + " differ)");
    check(dw4::sim::to_pcm16(0.5f) == 0 && dw4::sim::to_pcm16(1.5f) == 2 && dw4::sim::to_pcm16(-2.5f) == -2, "to_pcm16 rounds ties to even");
    check(dw4::sim::to_pcm16(3.0e9f) == 32767 && dw4::sim::to_pcm16(-3.0e9f) == -32768, "to_pcm16 beyond 2^31 saturates (MSVC's 32-bit long gave -32768 for both)");
    check(dw4::sim::to_pcm16(inf) == 32767 && dw4::sim::to_pcm16(-inf) == -32768 && dw4::sim::to_pcm16(nan) == -32768, "to_pcm16 of inf and NaN");
    // A Lua number's text (lua_host text_of).
    check(dw4::sim::number_text(3.0) == "3" && dw4::sim::number_text(-2.0) == "-2" && dw4::sim::number_text(0.0) == "0", "number_text integers");
    check(dw4::sim::number_text(1.5) == "1.500000" && dw4::sim::number_text(-0.25) == "-0.250000", "number_text as %f");
    check(dw4::sim::number_text(4611686018427387904.0) == "4611686018427387904", "number_text 2^62 as an integer");
    check(dw4::sim::number_text(9223372036854775808.0) == "9223372036854775808.000000", "number_text 2^63 as %f (no long long)");
    check(dw4::sim::number_text(1e20) == "100000000000000000000.000000", "number_text 1e20 as %f");
    check(dw4::sim::number_text(double(inf)) == "inf" && dw4::sim::number_text(-double(inf)) == "-inf" && dw4::sim::number_text(double(nan)) == "nan",
          "number_text of inf and NaN");
    // The collision grid's cells (CollisionWorld::cells).
    using dw4::engine::CollisionWorld;
    check(CollisionWorld::grid_cell(25.0f, 20.0f) == 1 && CollisionWorld::grid_cell(-0.5f, 20.0f) == -1 && CollisionWorld::grid_cell(-20.0f, 20.0f) == -1,
          "grid_cell floors");
    check(CollisionWorld::grid_cell(1e30f, 20.0f) == 2147483647 && CollisionWorld::grid_cell(-1e30f, 20.0f) == -2147483647 - 1,
          "grid_cell beyond the int range saturates");
    check(CollisionWorld::grid_cell(nan, 20.0f) == -2147483647 - 1 && CollisionWorld::grid_cell(inf, 20.0f) == 2147483647, "grid_cell of NaN and inf");
    // The 30.8 clocks (scaled_clock, frames_to_time): saturated, NaN INT64_MIN.
    check(dw4::engine::scaled_clock(std::int64_t(1000) << 18, 2.0f) == std::uint64_t(2000) << 18, "scaled_clock in range");
    check(dw4::engine::scaled_clock(std::int64_t(1000) << 18, nan) == std::uint64_t(0x8000000000000000ull) << 18, "scaled_clock(NaN) as x86 gave it");
    check(dw4::engine::scaled_clock(std::int64_t(1000) << 18, 1e30f) == std::uint64_t(0x7fffffffffffffffull) << 18, "scaled_clock saturates");
    const float sixty = 1000000000.0f * 60.0f;
    check(dw4::engine::frames_to_time(60.0f) == static_cast<std::int64_t>(sixty / 60.0f) && dw4::engine::frames_to_time(1e30f) == 9223372036854775807ll,
          "frames_to_time as before in range, saturated beyond");
}

void self_test() {
    check(dw4::engine::sim_contraction_probe() == 0.0, "a * b + c is rounded in two steps (no contraction)");
    const char* failure = dw4::engine::sim_self_test_failure();
    check(failure == nullptr, std::string("start-up self-test: ") + (failure ? failure : ""));
}

// A fixed sweep of arguments (splitmix64, exact operations only: the same
// arguments on every platform), per routine the ranges its branches split
// and the game's.
struct Sweep {
    std::uint64_t state;
    std::uint64_t next() {
        std::uint64_t z = (state += 0x9e3779b97f4a7c15ull);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return z ^ (z >> 31);
    }
    double uniform(double lo, double hi) { return lo + (hi - lo) * double(next() >> 11) * 0x1p-53; }
};

// dw4::sim::fma: the float fused multiply-add rounded once without the
// host's fmaf (Bionic's x86_64 fmaf rounds these ties twice).
void fma_rules() {
    struct V {
        std::uint32_t a, b, c, r;
    };
    // (From the same exact arithmetic as tests/fmaf_vectors.txt.)
    constexpr V kTies[] = {
        {0x43800001u, 0x437ffffeu, 0x53800001u, 0x53800001u}, // the self-test's: (256 + 2^-15)(256 - 2^-15) + 2^40 + 2^17
        {0x46800008u, 0x0d7ffff0u, 0x208364f5u, 0x208364f5u}, // just below half an ulp of c
        {0x42800004u, 0xc57ffff8u, 0xd4e96083u, 0xd4e96083u}, // negative
        {0x3f800000u, 0x00000001u, 0x00000000u, 0x00000001u}, // the smallest subnormal
        {0x7f7fffffu, 0x40000000u, 0xff7fffffu, 0x7f7fffffu}, // FLT_MAX * 2 - FLT_MAX: exact
    };
    for (const auto& v : kTies) {
        const float r = dw4::sim::fma(std::bit_cast<float>(v.a), std::bit_cast<float>(v.b), std::bit_cast<float>(v.c));
        char text[120];
        std::snprintf(text, sizeof text, "sim::fma(%08x, %08x, %08x) = %08x, exactly %08x", unsigned(v.a), unsigned(v.b), unsigned(v.c),
                      unsigned(std::bit_cast<std::uint32_t>(r)), unsigned(v.r));
        check(std::bit_cast<std::uint32_t>(r) == v.r, text);
        check(std::bit_cast<std::uint32_t>(dw4::sim::detail::fma_float(std::bit_cast<float>(v.a), std::bit_cast<float>(v.b),
                                                                       std::bit_cast<float>(v.c))) == v.r,
              std::string("the software path: ") + text);
        check(std::bit_cast<std::uint32_t>(dw4::engine::gekko::madds(std::bit_cast<float>(v.a), std::bit_cast<float>(v.b),
                                                                     std::bit_cast<float>(v.c))) == v.r,
              std::string("gekko::madds: ") + text);
    }
    constexpr float inf = std::numeric_limits<float>::infinity();
    check(std::isnan(dw4::sim::fma(0.0f, inf, 1.0f)), "0 * inf + 1 is NaN");
    check(dw4::sim::fma(inf, 2.0f, 1.0f) == inf, "inf * 2 + 1");
    check(std::signbit(dw4::sim::fma(-0.0f, 1.0f, -0.0f)) && !std::signbit(dw4::sim::fma(-0.0f, 1.0f, 0.0f)), "signed zeros");
    check(dw4::sim::fma(1.5, 2.0, 0.25) == 3.25, "the double fma");
#ifdef _MSC_VER
    // UCRT's fmaf is correctly rounded (with and without FMA3; checked against
    // exact arithmetic): the same bits over game-like and tie-making operands.
    Sweep rng{20261114};
    long long differs = 0;
    for (int i = 0; i < 2000000; ++i) {
        float a, b, c;
        if (i & 1) { // c with an odd last bit, a * b near half its ulp
            const int e = int(rng.next() % 200) - 100;
            c = std::bit_cast<float>(std::bit_cast<std::uint32_t>(std::ldexp(1.0f + float(rng.next() & 0x7fffff) * 0x1p-23f, e)) | 1u);
            const int k = int(rng.next() % 41) - 20, j = int(rng.next() % 23) + 1;
            a = std::ldexp(1.0f + std::ldexp(1.0f, -j), k);
            b = std::ldexp(1.0f - std::ldexp(1.0f, -j), e - 25 - k);
            if (rng.next() & 1) b = -b;
            if (rng.next() & 1) c = -c;
        } else {
            a = std::ldexp(float(int(rng.next() % 2000001) - 1000000) * 1e-6f, int(rng.next() % 40) - 20);
            b = std::ldexp(float(int(rng.next() % 2000001) - 1000000) * 1e-6f, int(rng.next() % 40) - 20);
            c = std::ldexp(float(int(rng.next() % 2000001) - 1000000) * 1e-6f, int(rng.next() % 40) - 20);
        }
        volatile float va = a, vb = b, vc = c;
        const auto host = std::bit_cast<std::uint32_t>(std::fma(float(va), float(vb), float(vc)));
        if (std::bit_cast<std::uint32_t>(dw4::sim::fma(a, b, c)) != host) ++differs;
        if (std::bit_cast<std::uint32_t>(dw4::sim::detail::fma_float(a, b, c)) != host) ++differs;
    }
    check(differs == 0, "sim::fma and its software path = UCRT's fmaf over 2,000,000 operands (" + std::to_string(differs) + " differ)");
#endif
}

// dw4::sim::format_number: printf's e / E / f / g / G with the same text on
// every platform (Lua's string.format).
void format_rules() {
    using dw4::sim::format_number;
    struct F {
        const char* spec;
        char conversion;
        double value;
        const char* text;
    };
    const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
    const F cases[] = {
        {"%.14", 'g', 923259740348605.0, "9.232597403486e+14"}, // (Bionic's printf: "9.2325974034860e+14")
        {"%", 'g', 0.0001, "0.0001"},
        {"%", 'g', 100000.0, "100000"},
        {"%", 'g', 1000000.0, "1e+06"},
        {"%", 'g', 0.5, "0.5"},
        {"%.0", 'g', 2.5, "2"},
        {"%", 'G', 1e-10, "1E-10"},
        {"%5.1", 'f', -2.25, " -2.2"},
        {"%.0", 'f', 0.5, "0"},
        {"%.0", 'f', 1.5, "2"},
        {"%+.3", 'e', 12345.678, "+1.235e+04"},
        {"%08.2", 'f', -3.14159, "-0003.14"},
        {"%-8", 'g', 1.5, "1.5     "},
        {"% ", 'f', 1.0, " 1.000000"},
        {"%", 'f', 1.0 / 3.0, "0.333333"},
        {"%", 'g', -0.0, "-0"},
        {"%", 'g', nan, "nan"},
        {"%", 'g', -nan, "nan"}, // (canonical: x86's default NaN prints the same)
        {"%", 'f', inf, "inf"},
        {"%", 'E', -inf, "-INF"},
        {"%06", 'f', inf, "   inf"},
    };
    for (const auto& c : cases) {
        const std::string got = format_number(c.spec, c.conversion, c.value);
        check(got == c.text, std::string("format ") + c.spec + c.conversion + ": \"" + got + "\", wanted \"" + c.text + "\"");
    }
#ifdef _MSC_VER
    // UCRT's printf follows the C standard here: the same text for finite
    // values over a sweep of values and conversions.
    Sweep rng{77};
    const char* specs[] = {"%", "%.0", "%.1", "%.3", "%.6", "%.14", "%.16", "%.17", "%10.4", "%-12.5", "%+", "% .2", "%012.3", "%+09.1"};
    long long differs = 0, total = 0;
    for (int i = 0; i < 40000; ++i) {
        double v;
        switch (i % 4) {
        case 0: v = std::ldexp(double(rng.next() >> 11) * 0x1p-53, int(rng.next() % 120) - 60); break;
        case 1: v = double(std::int64_t(rng.next() % 2000000000000000ull) - 1000000000000000ll); break; // integers (exact ties)
        case 2: v = double(std::int64_t(rng.next() % 2000001) - 1000000) / 128.0; break;              // 1/128 steps (V<%f>'s ties)
        default:
            v = std::bit_cast<double>(rng.next());
            if (!std::isfinite(v)) v = 1.0;
            break;
        }
        if (rng.next() & 1) v = -v;
        for (const char* spec : specs)
            for (const char conversion : {'e', 'E', 'f', 'g', 'G'}) {
                if (conversion == 'f' && std::fabs(v) > 1e60) continue;
                char buffer[512];
                std::snprintf(buffer, sizeof buffer, (std::string(spec) + conversion).c_str(), v);
                ++total;
                const std::string got = format_number(spec, conversion, v);
                if (got != buffer && ++differs <= 5)
                    std::printf("format %s%c of %a: \"%s\" against printf's \"%s\"\n", spec, conversion, v, got.c_str(), buffer);
            }
    }
    check(differs == 0, "format_number = UCRT's printf over " + std::to_string(total) + " conversions (" + std::to_string(differs) + " differ)");
#endif
}

// dw4::sim::vector_text / parse_vector_text: the engine's "V<x,y,z>" (the Lua
// host's position strings and their reading), never the host's printf /
// sscanf.
void vector_rules() {
    using dw4::sim::parse_vector_text;
    using dw4::sim::vector_text;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    check(vector_text(1.5f, -0.0078125f, 0.0f) == "V<1.500000,-0.007812,0.000000>", "vector_text: %f's digits and tie");
    check(vector_text(nan, -nan, 2.0f) == "V<nan,nan,2.000000>", "vector_text: one NaN text on every platform");
    const auto read = [](const char* text) {
        float v[3] = {7, 7, 7};
        parse_vector_text(text, v[0], v[1], v[2]);
        return std::array<float, 3>{v[0], v[1], v[2]};
    };
    check(read("<1.5,-2,3e2>") == std::array<float, 3>{1.5f, -2.0f, 300.0f}, "parse: plain");
    check(read(" < +1.5 , 2 ,\t3 > ") == std::array<float, 3>{1.5f, 2.0f, 3.0f}, "parse: white space and '+'");
    check(read("<1,x,3>") == std::array<float, 3>{1.0f, 7.0f, 7.0f}, "parse: stops at the first bad number");
    check(read("1,2,3") == std::array<float, 3>{7.0f, 7.0f, 7.0f}, "parse: no '<'");
    const auto nan_read = read("<nan,-nan(ind),1>");
    check(nan_read[0] != nan_read[0] && nan_read[1] != nan_read[1] && nan_read[2] == 1.0f, "parse: both NaN texts");
#ifdef _MSC_VER
    // The same floats as UCRT's sscanf over the texts vector_text makes and a few hand-written forms.
    Sweep rng{91};
    long long differs = 0;
    const char* forms[] = {"<%s,%s,%s>", " < %s , %s , %s > ", "<+%s,%s,%s>", "<%s ,%s, %s>"};
    for (int i = 0; i < 30000; ++i) {
        float c[3];
        for (float& f : c) {
            switch (rng.next() % 3) {
            case 0: f = float(std::int64_t(rng.next() % 2000001) - 1000000) / 128.0f; break;
            case 1: f = float(std::ldexp(double(rng.next() >> 11) * 0x1p-53, int(rng.next() % 40) - 20)); break;
            default: f = std::bit_cast<float>(std::uint32_t(rng.next()));
            }
            if (!std::isfinite(f)) f = 0.25f;
        }
        std::string text = vector_text(c[0], c[1], c[2]).substr(1);
        if (i % 5 == 4) {
            // (Shorter digit strings in other forms: %.9g of each, which strtof rounds back.)
            char a[32], b[32], d[32], buffer[160];
            std::snprintf(a, sizeof a, "%.9g", double(c[0]));
            std::snprintf(b, sizeof b, "%.5g", double(c[1]));
            std::snprintf(d, sizeof d, "%.12e", double(c[2]));
            std::snprintf(buffer, sizeof buffer, forms[rng.next() % 4], a, b, d);
            text = buffer;
        }
        float want[3] = {7, 7, 7};
        std::sscanf(text.c_str(), " < %f , %f , %f > ", &want[0], &want[1], &want[2]);
        const auto got = read(text.c_str());
        for (int k = 0; k < 3; ++k)
            if (std::bit_cast<std::uint32_t>(got[std::size_t(k)]) != std::bit_cast<std::uint32_t>(want[k]) && ++differs <= 5)
                std::printf("parse_vector_text(\"%s\") [%d]: %a against sscanf's %a\n", text.c_str(), k, double(got[std::size_t(k)]), double(want[k]));
    }
    check(differs == 0, "parse_vector_text = UCRT's sscanf over 30,000 texts (" + std::to_string(differs) + " differ)");
#endif
}

void arguments(const std::string& name, Sweep& s, int i, double& x, double& y) {
    const int k = i & 3;
    y = 0;
    if (name == "sin" || name == "cos" || name == "tan") {
        const double r[4] = {0.8, 4.0, 40.0, 2e5};
        x = s.uniform(-r[k], r[k]);
    } else if (name == "asin" || name == "acos") {
        x = k == 0 ? s.uniform(-0.5, 0.5) : k == 1 ? s.uniform(-1, 1) : k == 2 ? s.uniform(0.97, 1.0) : -s.uniform(0.97, 1.0);
    } else if (name == "atan") {
        const double r[4] = {0.45, 1.3, 3.0, 1e6};
        x = s.uniform(-r[k], r[k]);
    } else if (name == "atan2") {
        x = s.uniform(-100, 100);
        y = s.uniform(-100, 100);
    } else if (name == "exp") {
        const double r[4] = {0.3, 1.1, 30.0, 700.0};
        x = s.uniform(-r[k], r[k]);
    } else if (name == "log" || name == "log10") {
        if (k == 3) {
            const double mantissa = s.uniform(1, 2); // (sequenced: argument order is the compiler's)
            x = std::ldexp(mantissa, int(s.next() % 1981) - 990);
        } else {
            x = k == 0 ? s.uniform(0.5, 2.0) : k == 1 ? s.uniform(0, 1) : s.uniform(1, 1e6);
        }
    } else { // pow
        if (k == 0) x = 10.0, y = s.uniform(-6, 6); // the game's dB levels
        else if (k == 1) x = s.uniform(0, 10), y = s.uniform(-8, 8);
        else if (k == 2) x = s.uniform(0.5, 2), y = s.uniform(-200, 200);
        else x = -s.uniform(0, 10), y = std::floor(s.uniform(-20, 21));
    }
}

// The MSL results of the sweep hashed (FNV-1a 64 over the bits), per routine.
std::uint64_t sweep(const std::string& name, int count, int* host_differs) {
    Sweep s{0x5eed0000ull + std::uint64_t(name.size())};
    std::uint64_t h = 0xcbf29ce484222325ull;
    int differs = 0;
    for (int i = 0; i < count; ++i) {
        double x, y;
        arguments(name, s, i, x, y);
        const double r = msl_call(name, x, y);
        const std::uint64_t v = b(r);
        for (int k = 0; k < 8; ++k) h = (h ^ ((v >> (8 * k)) & 0xff)) * 0x100000001b3ull;
        if (host_differs) {
            const double host = host_call(name, x, y);
            if (b(host) != v && !(host != host && r != r)) ++differs;
        }
    }
    if (host_differs) *host_differs = differs;
    return h;
}

// The sweep's hashes (100000 arguments per routine) as the PC computes them
// (MSVC); every platform must give the same.
struct SweepHash {
    const char* name;
    std::uint64_t hash;
};
constexpr int kSweepCount = 100000;
constexpr SweepHash kSweepHashes[] = {
    {"sin", 0xde857e65ec5d0f54ull},
    {"cos", 0x8341c65602c712b2ull},
    {"tan", 0xbb46bd434600fcf9ull},
    {"asin", 0xa85ed2aea0546578ull},
    {"acos", 0x8b67ca7d38548d9cull},
    {"atan", 0xe672fdab39b49f78ull},
    {"atan2", 0x251544f92d1f9be0ull},
    {"exp", 0xbaa2e3bb4276fcbcull},
    {"log", 0xd942e7b7dafb9ecfull},
    {"log10", 0x04155747175babdfull},
    {"pow", 0x85e32fdb5c21a9dcull},
};

void sweeps() {
    for (const auto& s : kSweepHashes) {
        char text[120];
        const auto h = sweep(s.name, kSweepCount, nullptr);
        std::snprintf(text, sizeof text, "sweep %s: %016llx, recorded %016llx", s.name, (unsigned long long)h, (unsigned long long)s.hash);
        check(h == s.hash, text);
    }
}

int vectors(int argc, char** argv) {
    long long lines = 0, failures = 0, host_fmaf_misses = 0;
    for (int a = 2; a < argc; ++a) {
        std::ifstream in(argv[a]);
        if (!in) throw std::runtime_error(std::string("cannot read ") + argv[a]);
        std::string line;
        while (std::getline(in, line)) {
            std::istringstream fields(line);
            std::string name, xs, ys, rs;
            if (!(fields >> name >> xs) || name[0] == '#') continue;
            if (name == "fmaf") {
                std::string bs, cs;
                fields >> bs >> cs >> rs;
                const auto fl = [](const std::string& t) { return std::bit_cast<float>(std::uint32_t(std::stoul(t, nullptr, 16))); };
                const float fa = fl(xs), fb = fl(bs), fc = fl(cs);
                const auto want = std::uint32_t(std::stoul(rs, nullptr, 16));
                const auto got = std::bit_cast<std::uint32_t>(dw4::sim::fma(fa, fb, fc));
                const auto soft = std::bit_cast<std::uint32_t>(dw4::sim::detail::fma_float(fa, fb, fc));
                ++lines;
                if (got != want && ++failures <= 20) std::printf("MISMATCH %s\n  got %08x\n", line.c_str(), unsigned(got));
                if (soft != want && ++failures <= 20) std::printf("MISMATCH (software path) %s\n  got %08x\n", line.c_str(), unsigned(soft));
                volatile float va = fa, vb = fb, vc = fc; // (the host's fmaf, counted only)
                if (std::bit_cast<std::uint32_t>(std::fma(float(va), float(vb), float(vc))) != want) ++host_fmaf_misses;
                continue;
            }
            if (two_arguments(name)) fields >> ys;
            fields >> rs;
            const double x = d(std::stoull(xs, nullptr, 16)), y = ys.empty() ? 0.0 : d(std::stoull(ys, nullptr, 16));
            const std::uint64_t want = std::stoull(rs, nullptr, 16);
            const double r = msl_call(name, x, y);
            ++lines;
            if (b(r) != want && !(r != r && d(want) != d(want))) {
                if (++failures <= 20) std::printf("MISMATCH %s\n  got %016llx\n", line.c_str(), (unsigned long long)b(r));
            }
        }
    }
    std::printf("%lld vectors, %lld mismatches (the host's fmaf misses %lld of the fmaf lines)\n", lines, failures, host_fmaf_misses);
    return failures ? 1 : 0;
}

int print_sweeps() {
    std::printf("sweep of %d arguments per routine: the MSL results' hash, and how many the host's libm computes differently\n", kSweepCount);
    for (const char* name : kNames) {
        int differs = 0;
        const auto h = sweep(name, kSweepCount, &differs);
        std::printf("  %-6s %016llx  host differs %d\n", name, (unsigned long long)h, differs);
    }
    const char* failure = dw4::engine::sim_self_test_failure();
    std::printf("self-test: %s\n", failure ? failure : "passed");
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc > 1 && std::strcmp(argv[1], "--vectors") == 0) return vectors(argc, argv);
        if (argc > 1 && std::strcmp(argv[1], "--sweep") == 0) return print_sweeps();
        golden();
        sim_rules();
        fma_rules();
        format_rules();
        vector_rules();
        conversion_sites();
        self_test();
        sweeps();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
