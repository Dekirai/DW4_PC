// The MSL math library (dw4/msl_math.hpp) against the original's results,
// dw4::sim's rules and the start-up self-test (docs/ANDROID.md,
// "Determinism across platforms").
//
//   dw4_msl_math_tests                 the checks (ctest)
//   dw4_msl_math_tests --vectors F...  every "name x [y] result" line of the
//                                      files (tools/msl_golden.py's output:
//                                      the DOL's own instructions) against
//                                      the transcription; prints the count
//   dw4_msl_math_tests --sweep         per routine: the hash of the MSL
//                                      results over a fixed sweep of
//                                      arguments, and how many of them the
//                                      host's libm computes differently
//                                      (the same hashes on every platform;
//                                      the counts are the host's gap)
#include "dw4/engine/sim_selftest.hpp"
#include "dw4/msl_math.hpp"
#include "dw4/sim_math.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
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
    long long lines = 0, failures = 0;
    for (int a = 2; a < argc; ++a) {
        std::ifstream in(argv[a]);
        if (!in) throw std::runtime_error(std::string("cannot read ") + argv[a]);
        std::string line;
        while (std::getline(in, line)) {
            std::istringstream fields(line);
            std::string name, xs, ys, rs;
            if (!(fields >> name >> xs) || name[0] == '#') continue;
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
    std::printf("%lld vectors, %lld mismatches\n", lines, failures);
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
        self_test();
        sweeps();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
