// The online CPU gate: the CRT's FMA3 choice computed from CPUID words, step
// for step as __acrt_initialize_fma3 (docs/SEAMLESS.md 6.12), and on this
// machine the same value the static CRT holds (diagnostics now); the gate
// itself is the math self-test (dw4::sim, docs/ANDROID.md) behind the
// protocol bump's gate (kSimMathAwaitsProtocolBump). Android's refusal of
// LAN play with another machine (the loopback rule and the LAN hello's game
// tag); online play and the cloud backup refused only without an HTTPS
// transport (online/http.hpp https_transport(), det51-transport).
#include "online/cpu_gate.hpp"
#include "online/http.hpp"
#include "online/server_config.hpp"

#include "dw4/engine/sim_selftest.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::game::online;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

constexpr std::uint32_t kFma = 1u << 12, kOsxsave = 1u << 27, kAvx = 1u << 28, kAvx2 = 1u << 5;

void computed_values() {
    CpuFeatureWords modern{kFma | kOsxsave | kAvx, 0x7, 0x10, kAvx2};
    check(crt_fma3_value(modern) == 3, "FMA3 + AVX2 with the OS's YMM state: 3");
    auto no_avx2 = modern;
    no_avx2.leaf7_ebx = 0;
    check(crt_fma3_value(no_avx2) == 1, "FMA3 without AVX2 (Piledriver): 1, the mixed set");
    auto old_leaf = modern;
    old_leaf.max_leaf = 6;
    check(crt_fma3_value(old_leaf) == 1, "no leaf 7: 1");
    auto no_fma = modern;
    no_fma.leaf1_ecx &= ~kFma;
    check(crt_fma3_value(no_fma) == 0, "no FMA: 0");
    auto no_avx = modern;
    no_avx.leaf1_ecx &= ~kAvx;
    check(crt_fma3_value(no_avx) == 0, "no AVX: 0");
    auto no_osxsave = modern;
    no_osxsave.leaf1_ecx &= ~kOsxsave;
    check(crt_fma3_value(no_osxsave) == 0, "no OSXSAVE: 0");
    auto no_ymm = modern;
    no_ymm.xcr0 = 0x3; // the OS saves only x87 / XMM
    check(crt_fma3_value(no_ymm) == 0, "the OS does not save YMM: 0");
    auto other_bits = modern;
    other_bits.leaf1_ecx |= 0x00f00000;
    other_bits.leaf7_ebx |= 0xffff0000;
    other_bits.xcr0 |= 0xe0;
    check(crt_fma3_value(other_bits) == 3, "other feature bits do not matter");
}

void this_machine() {
    const int computed = crt_fma3_value(read_cpu_features());
    const int crt = crt_math_path();
    std::cout << "this machine: computed " << computed << ", the CRT's choice " << crt << '\n';
    check(computed == crt, "the replication gives the CRT's own value on this machine");
    // The gate is the self-test now, whatever the CRT chose.
    const char* failure = dw4::engine::sim_self_test_failure();
    std::cout << "the math self-test: " << (failure ? failure : "passed") << '\n';
    if (!https_transport()) {
        check(online_cpu_refusal() == std::string(kNoTransportRefusal), "no transport: refused");
    } else if (kSimMathAwaitsProtocolBump && !server_endpoint().development) {
        // (A build of this branch never meets main's builds or the live server.)
        check(online_cpu_refusal() == std::string(kProtocolBumpRefusal), "online refused until the protocol bump");
    } else {
        check((failure == nullptr) == !online_cpu_refusal().has_value(), "the gate wants the self-test");
        if (failure) check(online_cpu_refusal()->rfind(kSelfTestRefusal, 0) == 0, "refusal text");
    }
}

// The online rule, checked on every platform through its arguments: a build
// without an HTTPS transport refused; then the protocol bump's gate (a
// development build's loopback server only), then the self-test; neither the
// CRT's path nor the platform counts.
void online_rules() {
    for (const bool development : {false, true})
        for (const char* failure : {static_cast<const char*>(nullptr), "sin"})
            check(online_refusal_for(false, development, failure) == std::string(kNoTransportRefusal), "no transport: online refused");
    if (kSimMathAwaitsProtocolBump) {
        check(online_refusal_for(true, false, nullptr) == std::string(kProtocolBumpRefusal), "until the bump: no ordinary server");
        check(online_refusal_for(true, false, "sin") == std::string(kProtocolBumpRefusal), "the bump's refusal first");
    } else {
        check(!online_refusal_for(true, false, nullptr).has_value(), "after the bump: any server");
    }
    check(!online_refusal_for(true, true, nullptr).has_value(), "a development server with a passed self-test");
    check(online_refusal_for(true, true, "sin") == std::string(kSelfTestRefusal) + "sin).", "a failed self-test: its text");
    for (const char* text : {kNoTransportRefusal, kNoTransportCloudRefusal, kProtocolBumpRefusal})
        check(std::string(text).find("later update") == std::string::npos, "no promise of a later update in the online texts");
}

// The LAN side: Android only on the device itself (main's platform rule, with
// the LAN hello's own tag); the protocol bump's gate on top: loopback peers
// always, others only in a DW4_ONLINE_DEV build.
void lan_rules() {
    check(lan_refusal_for(true, false) == std::string(kAndroidLanRefusal), "Android: a LAN peer on another machine is refused");
    check(!lan_refusal_for(true, true).has_value(), "Android: a LAN peer on the device itself passes (test runs)");
    check(!lan_refusal_for(false, false).has_value() && !lan_refusal_for(false, true).has_value(), "the PC's platform rule: LAN as before");
    check(!lan_refusal(true).has_value(), "a LAN peer on this machine passes");
#ifdef __ANDROID__
    check(lan_refusal(false) == std::string(kAndroidLanRefusal), "Android: another machine refused by the platform rule");
#elif defined(DW4_ONLINE_DEV)
    check(!lan_refusal(false).has_value(), "a development build may meet another machine");
#else
    check(lan_refusal(false) == std::string(kProtocolBumpRefusal) || !kSimMathAwaitsProtocolBump,
          "another machine is refused until the protocol bump");
#endif
    check(ipv4_loopback(0x7f000001u) && ipv4_loopback(0x7f0a0b0cu), "127.0.0.1 and 127.10.11.12 are loopback");
    check(!ipv4_loopback(0xc0a80105u) && !ipv4_loopback(0x0a000001u) && !ipv4_loopback(0u), "192.168.1.5, 10.0.0.1 and 0.0.0.0 are not");
    // The LAN hello's game tag: a loopback tunnel (adb reverse / forward) to
    // the other platform is refused by the host, whichever side hosts.
    check(std::string(lan_game_for(false)) == "GDJEB2", "the PC's tag stays the one of every earlier release");
    check(std::string(lan_game_for(true)) != lan_game_for(false), "Android sends its own tag");
    check(std::string(kLanGameHere) == lan_game_for(kAndroidBuild), "this platform's tag");
    check(!lan_game_problem_for(false, lan_game_for(false)).has_value() && !lan_game_problem_for(true, lan_game_for(true)).has_value(),
          "a host takes a guest of its own platform");
    check(lan_game_problem_for(false, lan_game_for(true)) == std::string(kPcLanAndroidRefusal), "a PC host refuses an Android guest");
    check(lan_game_problem_for(true, lan_game_for(false)) == std::string(kAndroidLanRefusal), "an Android host refuses a PC guest");
    check(lan_game_problem_for(false, "GZLE01") == std::string("Another game.") && lan_game_problem_for(true, "") == std::string("Another game."),
          "another tag: \"Another game.\" as before");
    check(lan_game_problem("GDJEB2/x") == lan_game_problem_for(kAndroidBuild, "GDJEB2/x"), "lan_game_problem is this platform's rule");
}

// The cloud backup: never offered where HttpWorker has no transport, on
// every platform alike (Android's app has one since det51-transport).
void cloud_rules() {
    check(!cloud_refusal_for(true).has_value(), "with a transport: the cloud backup as before");
    check(cloud_refusal_for(false) == std::string(kNoTransportCloudRefusal), "a build without a transport: refused");
    check(cloud_refusal() == cloud_refusal_for(https_transport()), "cloud_refusal is this build's rule");
#ifdef _WIN32
    check(kHttpsTransport && https_transport() && !cloud_refusal().has_value(), "Windows has the WinHTTP transport and the cloud backup");
#endif
}
} // namespace

int main() {
    try {
        computed_values();
        this_machine();
        online_rules();
        lan_rules();
        cloud_rules();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
