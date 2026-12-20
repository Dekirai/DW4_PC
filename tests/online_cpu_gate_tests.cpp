// The online CPU gate: the CRT's FMA3 choice computed from CPUID words, step
// for step as __acrt_initialize_fma3 (docs/SEAMLESS.md 6.12), and on this
// machine the same value the static CRT holds (diagnostics now). Since
// protocol 51 the gate is the math self-test (dw4::sim, docs/ANDROID.md) on
// every platform, online and LAN, plus the build's HTTPS transport for what
// needs the server (online play, the cloud backup: online/http.hpp
// https_transport(), WinHTTP on Windows, javax.net.ssl on Android); the LAN
// hello: one tag for every platform, its protocol first, with the side that
// has to update.
#include "online/cpu_gate.hpp"
#include "online/http.hpp"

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
    // The gate is the self-test (and the build's HTTPS transport), whatever the CRT chose.
    const char* failure = dw4::engine::sim_self_test_failure();
    std::cout << "the math self-test: " << (failure ? failure : "passed") << '\n';
    check(online_cpu_refusal() == online_refusal_for(https_transport(), kAndroidBuild, failure), "online_cpu_refusal is this build's rule");
    check(lan_refusal() == lan_refusal_for(kAndroidBuild, failure), "lan_refusal is this build's rule");
    if (!https_transport()) {
        check(online_cpu_refusal() == std::string(kNoTransportRefusal), "no transport: refused");
    } else {
        check((failure == nullptr) == !online_cpu_refusal().has_value(), "with a transport: the gate wants the self-test only");
    }
#ifdef _WIN32
    check(https_transport() && (failure == nullptr) == !online_cpu_refusal().has_value(), "Windows: WinHTTP, the gate wants the self-test only");
#endif
    check((failure == nullptr) == !lan_refusal().has_value(), "LAN: the self-test only, on every platform");
}

// The online rule, checked for every platform through its arguments: no
// HTTPS transport, no online play (the same text on every platform); then
// the self-test, the same on the PC and on Android (the CPU, the CRT's path
// and the protocol bump's development gate count no more).
void online_rules() {
    for (const bool android : {false, true})
        for (const char* failure : {static_cast<const char*>(nullptr), "sin"})
            check(online_refusal_for(false, android, failure) == std::string(kNoTransportRefusal), "no transport: online refused");
    check(!online_refusal_for(true, false, nullptr).has_value(), "the PC with a transport and a passed self-test: online");
    check(!online_refusal_for(true, true, nullptr).has_value(), "Android with a transport and a passed self-test: online, as the PC");
    check(online_refusal_for(true, false, "sin") ==
              std::string("Online play is not possible on this computer: its math does not give the game's exact results, so a session with "
                          "other players would part (math self-test: sin). Offline play is not affected."),
          "a failed self-test on the PC: its text");
    check(online_refusal_for(true, true, "fmadds") == self_test_refusal("Online play", true, "fmadds") &&
              online_refusal_for(true, true, "fmadds")->find("on this device:") != std::string::npos,
          "a failed self-test on Android: the device's text");
    for (const char* text : {kNoTransportRefusal, kNoTransportCloudRefusal})
        check(std::string(text).find("later update") == std::string::npos, "no promise of a later update in the online texts");
}

// The LAN side: only the self-test, on every platform and towards every peer
// (another machine, a loopback tunnel); one hello tag for every platform; the
// hello's LAN protocol first, with the side that has to update named.
void lan_rules() {
    for (const bool android : {false, true}) {
        check(!lan_refusal_for(android, nullptr).has_value(), "a passed self-test: LAN with any machine");
        check(lan_refusal_for(android, "sin") == self_test_refusal("LAN play", android, "sin"), "a failed self-test: refused");
    }
    check(lan_refusal_for(false, "sin")->rfind("LAN play is not possible on this computer: ", 0) == 0 &&
              lan_refusal_for(true, "sin")->rfind("LAN play is not possible on this device: ", 0) == 0,
          "the self-test's LAN text names the machine");
    check(ipv4_loopback(0x7f000001u) && ipv4_loopback(0x7f0a0b0cu), "127.0.0.1 and 127.10.11.12 are loopback");
    check(!ipv4_loopback(0xc0a80105u) && !ipv4_loopback(0x0a000001u) && !ipv4_loopback(0u), "192.168.1.5, 10.0.0.1 and 0.0.0.0 are not");
    // The hello's game tag: one for both platforms again (protocol 51).
    check(std::string(kLanGame) == "GDJEB2", "the tag stays the one of every earlier PC release");
    check(!lan_game_problem("GDJEB2").has_value(), "a host takes the game's tag (a PC or an Android guest)");
    check(lan_game_problem("GDJEB2/android") == std::string("Another game.") && lan_game_problem("GZLE01") == std::string("Another game.") &&
              lan_game_problem("") == std::string("Another game."),
          "another tag: \"Another game.\" as before");
    // The hello: protocol, then the tag, then the data. (LAN protocol 47 since release 0.2.6.)
    constexpr std::uint32_t kHost = 47;
    check(!lan_hello_problem(kHost, kHost, "GDJEB2", 7, 7).has_value(), "the same LAN protocol, tag and data: welcome");
    check(lan_hello_problem(43, kHost, "GDJEB2", 7, 7) ==
              std::string("Your game is older than the host's: update it to play together (LAN version 43, the host's 47)."),
          "a 0.2.1 PC guest (43): told to update");
    check(lan_hello_problem(44, kHost, "GDJEB2", 7, 7) ==
              std::string("Your game is older than the host's: update it to play together (LAN version 44, the host's 47)."),
          "a 0.47.0 guest (44, the original pause Weapon Slot): told to update");
    check(lan_hello_problem(45, kHost, "GDJEB2", 7, 7) ==
              std::string("Your game is older than the host's: update it to play together (LAN version 45, the host's 47)."),
          "a 0.2.4 guest (45, the floor map without its classes): told to update");
    check(lan_hello_problem(46, kHost, "GDJEB2", 7, 7) ==
              std::string("Your game is older than the host's: update it to play together (LAN version 46, the host's 47)."),
          "a 0.2.5 guest (46, the keeper's old appraisal list): told to update");
    check(lan_hello_problem(43, kHost, "GDJEB2/android", 7, 9) == lan_hello_problem(43, kHost, "GDJEB2", 7, 7),
          "an earlier Android build (43, its own tag): the protocol's text first");
    check(lan_hello_problem(48, kHost, "GDJEB2", 7, 7) ==
              std::string("The host's game is older than yours: the host needs an update to play together (LAN version 48, the host's 47)."),
          "a newer guest: the host has to update");
    check(lan_hello_problem(kHost, 44, "GDJEB2", 7, 7) ==
              std::string("The host's game is older than yours: the host needs an update to play together (LAN version 47, the host's 44)."),
          "this build's guest at a 0.47.0 host (44): that host names the versions");
    check(lan_hello_problem(kHost, 45, "GDJEB2", 7, 7) ==
              std::string("The host's game is older than yours: the host needs an update to play together (LAN version 47, the host's 45)."),
          "this build's guest at a 0.2.4 host (45): the same");
    check(lan_hello_problem(kHost, 46, "GDJEB2", 7, 7) ==
              std::string("The host's game is older than yours: the host needs an update to play together (LAN version 47, the host's 46)."),
          "this build's guest at a 0.2.5 host (46): the same");
    check(lan_hello_problem(kHost, kHost, "GDJEB2/android", 7, 7) == std::string("Another game."), "the same protocol, another tag");
    check(lan_hello_problem(kHost, kHost, "GDJEB2", 7, 8) == std::string("Different game data."), "the same protocol and tag, other data");
    // A guest's text for an old host's answer (0.2.1 and before: "Another program version." for any protocol).
    check(lan_rejection_text(kOldHostRejection) == "The host's game is older than yours: the host needs an update to play together.",
          "an old host's rejection: the host has to update");
    check(lan_rejection_text("Different game data.") == "Different game data." &&
              lan_rejection_text(*lan_hello_problem(43, kHost, "GDJEB2", 7, 7)) == *lan_hello_problem(43, kHost, "GDJEB2", 7, 7),
          "every other rejection as the host sent it");
    // The host's own line.
    check(lan_refused_note(43, kHost) == std::string("A player with an older game could not join: it needs an update (LAN version 43, yours 47)."),
          "the host's note for an older guest");
    check(lan_refused_note(44, kHost) == std::string("A player with an older game could not join: it needs an update (LAN version 44, yours 47)."),
          "the host's note for a 0.47.0 guest");
    check(lan_refused_note(45, kHost) == std::string("A player with an older game could not join: it needs an update (LAN version 45, yours 47)."),
          "the host's note for a 0.2.4 guest");
    check(lan_refused_note(46, kHost) == std::string("A player with an older game could not join: it needs an update (LAN version 46, yours 47)."),
          "the host's note for a 0.2.5 guest");
    check(lan_refused_note(48, kHost)->find("update this game") != std::string::npos, "the host's note for a newer guest");
    check(!lan_refused_note(kHost, kHost).has_value(), "no note for the same protocol");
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
