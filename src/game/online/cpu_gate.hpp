#pragma once

// The online gate of the machine's math (docs/SEAMLESS.md 6.12,
// docs/ANDROID.md "Determinism across platforms").
//
// Today (feat-android-cdet): the simulation computes every transcendental
// function with the original's MSL routines (dw4::sim), never the host's
// libm, so the CRT's FMA3 choice below no longer decides anything: the gate
// is the start-up self-test (dw4::engine::sim_self_test_failure, golden
// vectors of the MSL routines and the Gekko arithmetic, no contraction).
// Android stays refused until phase D. This change goes to main with its
// own protocol bump after the I1b release (a client that still runs the
// host libm must never meet one that runs MSL); until then the gate keeps
// this branch's builds away from main's (kSimMathAwaitsProtocolBump).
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

// The refusal text for the online session start, or nothing when this
// machine may play online: the math self-test must pass (Android: not yet),
// and until the protocol bump (below) only a development build's loopback
// test server is allowed.
std::optional<std::string> online_cpu_refusal();

// feat-android: the simulation's math (dw4::sim, the MSL routines) waits for
// its own protocol bump after the I1b release, while the protocol numbers
// (kOnlineProtocol, netplay's kProtocol) stay main's. A build of this branch
// must not meet main's builds or the live server before that bump, where a
// longer session would part (r25c's p5 leaves main's course at frame
// 38,540): online play only against a DW4_ONLINE_DEV build's loopback test
// server, LAN sessions only on this machine (loopback) or in a
// DW4_ONLINE_DEV build (the two-machine test kit). The bump sets this false.
inline constexpr bool kSimMathAwaitsProtocolBump = true;
inline constexpr const char* kProtocolBumpRefusal =
    "Online and LAN play are off in this build: its simulation math waits for its protocol bump.";
// The LAN session's refusal for a peer (the joined host, a guest that came
// in), or nothing: loopback peers always pass.
std::optional<std::string> lan_refusal(bool peer_is_loopback);
// An IPv4 address (host byte order) in 127.0.0.0/8.
constexpr bool ipv4_loopback(std::uint32_t address) { return (address >> 24) == 127; }

// The texts the gate shows (also used by the tests).
inline constexpr const char* kCpuRefusal = "Online play needs a CPU with FMA3 (Intel 2013 / AMD 2015 or later).";
inline constexpr const char* kSelfTestRefusal =
    "Online play is not possible on this computer: its math does not compute the game's results exactly (self-test: ";
inline constexpr const char* kAndroidRefusal = "Online play is not available on Android yet.";

} // namespace dw4::game::online
