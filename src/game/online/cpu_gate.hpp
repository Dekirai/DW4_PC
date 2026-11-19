#pragma once

// The online and LAN gate of the machine's math (docs/SEAMLESS.md 6.12,
// docs/ANDROID.md "Determinism across platforms") and the refusals of what
// a build cannot reach.
//
// Since protocol 51 (round det51): the simulation computes every
// transcendental function with the original's MSL routines (dw4::sim) and
// the Gekko arithmetic, never the host's libm, on every platform, so a PC
// and an Android device play 1:1 the same game. The gate is the start-up
// self-test (dw4::engine::sim_self_test_failure: golden vectors of the MSL
// routines and the Gekko arithmetic, no contraction): a machine whose self-
// test passes may play online and LAN, whatever its CPU or platform; one
// whose self-test fails is refused with its check's name. A client of
// online protocol 50 or older (0.2.1 and before: the host libm) never meets
// one of 51: the server, the relay and the LAN hello refuse the older one
// with an update text (online_run.hpp kOnlineProtocol, netplay.cpp
// kProtocol).
//
// What still refuses a build is its missing HTTPS transport (online/http.hpp
// kHttpsTransport: WinHTTP on Windows only so far): online play and the
// cloud backup talk to the server over it; LAN play does not need it.
//
// Before protocol 51: online play needed every member's machine to run the
// same libm routines as the reference machine. The static CRT (/MT, the
// Windows 10.0.26100 UCRT) picks its math routines once at start-up
// (__acrt_initialize_fma3 in fma3_available.obj, disassembled in round 52)
// and keeps the choice in __use_fma3_lib:
//
//   0  no FMA3: every routine takes its SSE2 path;
//   1  CPUID.1:ECX FMA (bit 12), OSXSAVE (27) and AVX (28) set and XGETBV(0)
//      has the XMM and YMM state bits (0x6), but no AVX2: the assembler
//      routines (sin, cos, tan, exp, log, fmod and their float versions,
//      powf) take their FMA3 path, the C routines (acos, asin, atan, atan2,
//      their float versions and pow) still their SSE2 path;
//   3  as 1 plus AVX2 (CPUID.(EAX=7,ECX=0):EBX bit 5, leaf 7 present): every
//      routine takes its FMA3 path (the C routines test (value & 3) == 3).
//
// Only 3 matched the reference machine, so that gate wanted exactly 3. The
// functions below stay for the diagnostics (online.log) and their tests.
#include <cstdint>
#include <optional>
#include <string>

namespace dw4::game::online {

// The CPUID / XGETBV words the CRT looks at.
struct CpuFeatureWords {
    std::uint32_t leaf1_ecx{};
    std::uint64_t xcr0{};        // XGETBV(0); only read when OSXSAVE is set
    std::uint32_t max_leaf{};    // CPUID.0:EAX
    std::uint32_t leaf7_ebx{};   // CPUID.(7,0):EBX; only read when max_leaf >= 7
};

// The value __acrt_initialize_fma3 stores in __use_fma3_lib for these words
// (0, 1 or 3), step for step as the CRT computes it.
int crt_fma3_value(const CpuFeatureWords& words) noexcept;

// This machine's words (cpuid / xgetbv).
CpuFeatureWords read_cpu_features() noexcept;

// The CRT's own choice as it runs in this process: __use_fma3_lib when the
// runtime is linked statically (DW4_CRT_STATIC), else the value computed from
// this machine's words; 0 when _get_FMA3_enable() reports the switch off.
int crt_math_path() noexcept;

#ifdef __ANDROID__
inline constexpr bool kAndroidBuild = true;
#else
inline constexpr bool kAndroidBuild = false;
#endif

// The self-test's refusal of `what` ("Online play", "LAN play") on a
// platform's machine (android: "device", else "computer"), naming the
// failed check: "Online play is not possible on this computer: its math does
// not give the game's exact results, so a session with other players would
// part (math self-test: sin). Offline play is not affected."
std::string self_test_refusal(const char* what, bool android, const char* self_test_failure);

// The online session start's rule (testable on every platform through its
// arguments): a build without an HTTPS transport is refused (Android's own
// text while it has none: kAndroidRefusal), then the math self-test must
// pass (self_test_failure: its first failed check, or nullptr). The CPU, the
// CRT's math path and the platform count no more (dw4::sim).
std::optional<std::string> online_refusal_for(bool https_transport, bool android, const char* self_test_failure);
// The refusal text for the online session start, or nothing when this
// machine may play online: online_refusal_for with this build's values and
// the start-up self-test's result.
std::optional<std::string> online_cpu_refusal();

// The LAN session's refusal for this machine, or nothing (NetSession::host /
// join, whatever the peer is: another PC, an Android device, a tunnel of
// `adb reverse` / `adb forward` to loopback): only the math self-test counts.
std::optional<std::string> lan_refusal_for(bool android, const char* self_test_failure);
std::optional<std::string> lan_refusal();
// An IPv4 address (host byte order) in 127.0.0.0/8.
constexpr bool ipv4_loopback(std::uint32_t address) { return (address >> 24) == 127; }

// The LAN hello's game tag (netplay.cpp): "GDJEB2" on every platform again
// since protocol 51 (the same math everywhere). Android builds before it
// sent "GDJEB2/android" with LAN protocol 43; their hello is refused by its
// protocol first (lan_hello_problem).
inline constexpr const char* kLanGame = "GDJEB2";
// The host's problem with a guest's tag, or nothing: the game's own tag
// passes, anything else is "Another game." as before.
std::optional<std::string> lan_game_problem(const std::string& guest_game);

// The LAN host's answer to a guest's hello (netplay.cpp; testable without a
// socket): the guest's LAN protocol against the host's, then its game tag,
// then the game data's hash. Another protocol names who has to update ("Your
// game is older than the host's: update it to play together (LAN version
// 43, the host's 44)." for an older guest; "The host's game is older than
// yours: the host needs an update to play together (...)" for a newer one).
// The guest shows it after "Rejected: ".
std::optional<std::string> lan_hello_problem(std::uint32_t guest_protocol, std::uint32_t host_protocol, const std::string& guest_game,
                                             std::uint64_t guest_hash, std::uint64_t host_hash);
// A guest's text for a host's rejection: a host of LAN protocol 43 or older
// (0.2.1 and before) answers any other protocol with only "Another program
// version." (kOldHostRejection), and a guest newer than it says what that
// means; other texts unchanged.
std::string lan_rejection_text(const std::string& host_text);
// The LAN host's line for its own player after it refused a guest's hello
// for its protocol (nothing for another refusal).
std::optional<std::string> lan_refused_note(std::uint32_t guest_protocol, std::uint32_t host_protocol);

// F1 > Saves > Cloud backup's refusal, or nothing: the backup talks to the
// server over HttpWorker, which has no transport on Android yet (online/
// http.hpp kHttpsTransport), so a login could never answer there; a build
// without a transport on another platform likewise.
std::optional<std::string> cloud_refusal_for(bool android, bool https_transport);
std::optional<std::string> cloud_refusal();

// The texts the gate shows (also used by the tests).
inline constexpr const char* kAndroidRefusal = "Online play on Android comes with a later update.";
inline constexpr const char* kNoTransportRefusal = "Online play is not available in this build.";
inline constexpr const char* kOldHostRejection = "Another program version.";
inline constexpr const char* kAndroidCloudRefusal = "Cloud backup on Android comes with a later update.";
inline constexpr const char* kNoTransportCloudRefusal = "Cloud backup is not available in this build.";

} // namespace dw4::game::online
