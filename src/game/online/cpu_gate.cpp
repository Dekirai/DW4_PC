#include "cpu_gate.hpp"

#include "dw4/engine/sim_selftest.hpp"
#include "http.hpp"

#include <cmath>

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#include <immintrin.h>
#include <intrin.h>
#define DW4_HAVE_CPUID 1
#endif

#ifdef DW4_CRT_STATIC
// The static UCRT's dispatch word (fma3_available.obj). Read only.
extern "C" int __use_fma3_lib;
#endif

namespace dw4::game::online {

int crt_fma3_value(const CpuFeatureWords& words) noexcept {
    // fma3_available.obj: and ecx, 18001000h / cmp ecx, 18001000h.
    constexpr std::uint32_t kFmaOsxsaveAvx = (1u << 12) | (1u << 27) | (1u << 28);
    if ((words.leaf1_ecx & kFmaOsxsaveAvx) != kFmaOsxsaveAvx) return 0;
    // xgetbv(0): and al, 6 / cmp al, 6 (XMM and YMM state saved by the OS).
    if ((words.xcr0 & 6) != 6) return 0;
    // cpuid(0) max leaf < 7: jl -> 1.
    if (words.max_leaf < 7) return 1;
    // cpuid(7, 0): test bl, 20h (AVX2) -> 3, else 1.
    return (words.leaf7_ebx & (1u << 5)) ? 3 : 1;
}

CpuFeatureWords read_cpu_features() noexcept {
    CpuFeatureWords words;
#ifdef DW4_HAVE_CPUID
    int regs[4]{};
    __cpuid(regs, 0);
    words.max_leaf = std::uint32_t(regs[0]);
    __cpuid(regs, 1);
    words.leaf1_ecx = std::uint32_t(regs[2]);
    if (words.leaf1_ecx & (1u << 27)) words.xcr0 = _xgetbv(0);
    if (words.max_leaf >= 7) {
        __cpuidex(regs, 7, 0);
        words.leaf7_ebx = std::uint32_t(regs[1]);
    }
#endif
    return words;
}

int crt_math_path() noexcept {
#ifdef _MSC_VER
    if (_get_FMA3_enable() == 0) return 0;
#endif
#ifdef DW4_CRT_STATIC
    return __use_fma3_lib;
#else
    return crt_fma3_value(read_cpu_features());
#endif
}

std::string self_test_refusal(const char* what, bool android, const char* self_test_failure) {
    return std::string(what) + " is not possible on this " + (android ? "device" : "computer") +
           ": its math does not give the game's exact results, so a session with other players would part (math self-test: " +
           (self_test_failure ? self_test_failure : "?") + "). Offline play is not affected.";
}

std::optional<std::string> online_refusal_for(bool https_transport, bool android, const char* self_test_failure) {
    // (Nothing that needs the server works without a transport: online/http.hpp.)
    if (!https_transport) return std::string(android ? kAndroidRefusal : kNoTransportRefusal);
    // The simulation no longer calls the host's math routines (dw4::sim): the
    // self-test is the condition, on every platform, not crt_math_path() == 3.
    if (self_test_failure) return self_test_refusal("Online play", android, self_test_failure);
    return std::nullopt;
}

std::optional<std::string> online_cpu_refusal() {
    // (The self-test runs once at start-up, game_main.cpp; this reads its result.)
    return online_refusal_for(kHttpsTransport, kAndroidBuild, dw4::engine::sim_self_test_failure());
}

std::optional<std::string> lan_refusal_for(bool android, const char* self_test_failure) {
    if (self_test_failure) return self_test_refusal("LAN play", android, self_test_failure);
    return std::nullopt;
}

std::optional<std::string> lan_refusal() { return lan_refusal_for(kAndroidBuild, dw4::engine::sim_self_test_failure()); }

std::optional<std::string> lan_game_problem(const std::string& guest_game) {
    if (guest_game == kLanGame) return std::nullopt;
    return std::string("Another game.");
}

std::optional<std::string> lan_hello_problem(std::uint32_t guest_protocol, std::uint32_t host_protocol, const std::string& guest_game,
                                             std::uint64_t guest_hash, std::uint64_t host_hash) {
    const std::string versions = " (LAN version " + std::to_string(guest_protocol) + ", the host's " + std::to_string(host_protocol) + ").";
    if (guest_protocol < host_protocol) return "Your game is older than the host's: update it to play together" + versions;
    if (guest_protocol > host_protocol) return "The host's game is older than yours: the host needs an update to play together" + versions;
    if (auto problem = lan_game_problem(guest_game)) return problem;
    if (guest_hash != host_hash) return std::string("Different game data.");
    return std::nullopt;
}

std::string lan_rejection_text(const std::string& host_text) {
    // (A host of LAN protocol 44 or newer names the versions itself.)
    if (host_text == kOldHostRejection) return "The host's game is older than yours: the host needs an update to play together.";
    return host_text;
}

std::optional<std::string> lan_refused_note(std::uint32_t guest_protocol, std::uint32_t host_protocol) {
    const std::string versions = " (LAN version " + std::to_string(guest_protocol) + ", yours " + std::to_string(host_protocol) + ").";
    if (guest_protocol < host_protocol) return "A player with an older game could not join: it needs an update" + versions;
    if (guest_protocol > host_protocol) return "A player with a newer game could not join: update this game to play together" + versions;
    return std::nullopt;
}

std::optional<std::string> cloud_refusal_for(bool android, bool https_transport) {
    if (android) return std::string(kAndroidCloudRefusal);
    if (!https_transport) return std::string(kNoTransportCloudRefusal);
    return std::nullopt;
}

std::optional<std::string> cloud_refusal() { return cloud_refusal_for(kAndroidBuild, kHttpsTransport); }

} // namespace dw4::game::online
