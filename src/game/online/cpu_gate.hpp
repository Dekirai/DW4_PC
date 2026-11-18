#pragma once

// The online gate of the machine's math (docs/SEAMLESS.md 6.12,
// docs/ANDROID.md "Determinism across platforms") and Android's refusals.
//
// Today (feat-android-cdet, merged with int-021 on feat-android-det51): the
// simulation computes every transcendental function with the original's MSL
// routines (dw4::sim), never the host's libm, so the CRT's FMA3 choice below
// no longer decides anything: the gate is the start-up self-test
// (dw4::engine::sim_self_test_failure, golden vectors of the MSL routines and
// the Gekko arithmetic, no contraction). This change reaches players only
// with its own protocol bump (51) after the 0.2.0 release (a client that still
// runs the host libm must never meet one that runs MSL); until then the gate
// keeps this branch's builds away from main's (kSimMathAwaitsProtocolBump),
// and Android keeps main's LAN refusals (LAN with another machine, the LAN
// hello's own tag). The bump's stage removes both. Online play and the cloud
// backup need an HTTPS transport (online/http.hpp https_transport(): WinHTTP
// on Windows, the app's javax.net.ssl through JNI on Android, branch
// det51-transport); a build without one (dw4_det) refuses them with
// kNoTransportRefusal / kNoTransportCloudRefusal.
//
// Before: online play needed every member's machine to run the same libm
// routines as the reference machine. The static CRT (/MT, the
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
// Only 3 matched the reference machine, so the gate wanted exactly 3 (and
// the switch still on: nothing may have called _set_FMA3_enable(0)). The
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

// feat-android-cdet: the simulation's math (dw4::sim, the MSL routines) waits
// for its own protocol bump (51), while the protocol numbers (kOnlineProtocol,
// netplay's kProtocol) stay main's. A build of this branch must not meet
// main's builds or the live server before that bump, where a longer session
// would part (r25c's p5 leaves main's course at frame 38,540): online play
// only against a DW4_ONLINE_DEV build's loopback test server, LAN sessions
// only on this machine (loopback) or in a DW4_ONLINE_DEV build (the
// two-machine test kit). The bump sets this false.
inline constexpr bool kSimMathAwaitsProtocolBump = true;

// The online session start's rule (testable on every platform): a build
// without an HTTPS transport (https_transport) refused; until the protocol
// bump only a development build's loopback test server
// (development_server: server_endpoint().development); then the math
// self-test must pass (self_test_failure: its first failed check, or
// nullptr). The CRT's math path no longer counts (dw4::sim), and the platform
// neither (Android runs the same MSL routines and, since det51-transport,
// has its transport).
std::optional<std::string> online_refusal_for(bool https_transport, bool development_server, const char* self_test_failure);
// The refusal text for the online session start, or nothing when this
// machine may play online: online_refusal_for with this build's values.
std::optional<std::string> online_cpu_refusal();

// The LAN session's refusal for a peer (the joined host, or a host's guests:
// loopback when the host listens on loopback only), or nothing.
// lan_refusal_for is main's platform rule: Android only on this device (a test
// run's loopback session), the PC always. lan_refusal adds the protocol bump's
// gate (another machine only in a DW4_ONLINE_DEV build until the bump).
std::optional<std::string> lan_refusal_for(bool android, bool peer_is_loopback);
std::optional<std::string> lan_refusal(bool peer_is_loopback);
// An IPv4 address (host byte order) in 127.0.0.0/8.
constexpr bool ipv4_loopback(std::uint32_t address) { return (address >> 24) == 127; }

// The LAN hello's game tag (netplay.cpp): the PC's "GDJEB2" as always; an
// Android build sends its own until its math is the PC's, so the host refuses
// a member of the other platform by the hello itself, also where lan_refusal
// cannot see the other machine: a tunnel of `adb reverse` / `adb forward`
// ends on the device's loopback (a debuggable build with dw4args).
inline constexpr const char* kLanGame = "GDJEB2";
inline constexpr const char* kLanGameAndroid = "GDJEB2/android";
constexpr const char* lan_game_for(bool android) { return android ? kLanGameAndroid : kLanGame; }
inline constexpr const char* kLanGameHere = lan_game_for(kAndroidBuild);
// The host's problem with a guest's tag (a host on Android or not), or
// nothing: its own tag passes, the other platform's tag gets that platform's
// text, anything else "Another game." as before.
std::optional<std::string> lan_game_problem_for(bool android, const std::string& guest_game);
std::optional<std::string> lan_game_problem(const std::string& guest_game);

// F1 > Saves > Cloud backup's refusal, or nothing: the backup talks to the
// server over HttpWorker, so a build without an HTTPS transport (online/
// http.hpp https_transport(): dw4_det on Android) could never get an answer.
std::optional<std::string> cloud_refusal_for(bool https_transport);
std::optional<std::string> cloud_refusal();

// The texts the gate shows (also used by the tests).
inline constexpr const char* kCpuRefusal = "Online play needs a CPU with FMA3 (Intel 2013 / AMD 2015 or later).";
inline constexpr const char* kProtocolBumpRefusal =
    "Online and LAN play are off in this build: its simulation math waits for its protocol bump.";
inline constexpr const char* kSelfTestRefusal =
    "Online play is not possible on this computer: its math does not compute the game's results exactly (self-test: ";
inline constexpr const char* kNoTransportRefusal = "Online play is not available in this build (it has no HTTPS transport).";
inline constexpr const char* kAndroidLanRefusal = "LAN play with another device on Android comes with a later update.";
inline constexpr const char* kPcLanAndroidRefusal = "LAN play with an Android device comes with a later update.";
inline constexpr const char* kNoTransportCloudRefusal = "Cloud backup is not available in this build.";

} // namespace dw4::game::online
