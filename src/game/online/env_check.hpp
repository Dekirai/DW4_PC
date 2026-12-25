#pragma once

// The environment check of the online session start (docs/SEAMLESS.md 6.12):
// every DW4_* environment variable the program reads is classified. A
// simulation variable (cheats, test starts, clocks, injected records, the
// randomizer, mods) would desync silently online or ride along in a new
// instance's snapshot, so the session start refuses while one is set and
// names it. Presentation and harness variables (traces, dumps, windows,
// pictures, the test bots, which only produce pads that travel as input)
// are allowed. The ctest `online_env` greps every "DW4_..." literal in src
// and include and fails for a name that is on neither list (the ctest
// `online` greps every getenv("DW4_..") against the same lists).
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace dw4::game::online {

// Variables that change the simulation (or what an engine is built from):
// the engine's dw4::engine::online_forbidden_env().
std::span<const std::string_view> online_forbidden_env();
// Variables that only change presentation, diagnostics or the host around
// the engine, plus the online client's own development switches: the
// engine's dw4::engine::online_presentation_env() (an entry ending in '*' is
// a prefix).
std::span<const std::string_view> online_allowed_env();
// `name` is on `list` (exactly, or under a prefix entry).
bool env_listed(std::string_view name, std::span<const std::string_view> list);

// The first forbidden variable that is set (non-empty) in this process.
// `lookup` reads one variable (std::getenv in the game, a map in tests).
std::optional<std::string> first_forbidden_env(const char* (*lookup)(const char*));

// The refusal text for that variable.
std::string env_refusal(std::string_view variable);

// Pads out of a script (the test bots) are for the test runs of development
// builds: a build without DW4_ONLINE_DEV keeps such a run offline. The refusal
// text for the option or variable that brought the script; nothing without one
// and in a development build. (LAN play is not meant.)
std::optional<std::string> scripted_pad_refusal(std::string_view option);

} // namespace dw4::game::online
