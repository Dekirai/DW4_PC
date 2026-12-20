#pragma once

// --export-web FOLDER (WEB_PROFILE design 5, docs/SEAMLESS.md 9.1.11): the
// pictures and tables the website's profile shows, from the user's own game
// data, for the operator's server only (never shipped, never in the
// repository). Writes art/forms (16 faces), art/forms_full (the form
// renders), art/icons (the game font's ten item glyphs), art/cards (the
// album's 50 cards and the blank card), data/game_data.json (every database
// table, format 1), data/stat_check.bin / .json (the status values' reference
// records and the engine's results, web_stat_check.hpp), preview.html (a
// local contact sheet) and,
// last, manifest.json with every file's size, SHA-256 and picture size. It
// checks what it writes and writes no manifest when a check fails (a folder
// without a manifest is incomplete; the server loads nothing from it).
#include <cstdint>
#include <filesystem>
#include <string>

namespace dw4::game {

struct WebExportInfo {
    std::uint64_t data_hash{}; // the identity clients send (game_main.cpp data_hash)
    std::string exporter;      // "DW4_PC <version> <commit>"
};

// Returns the process exit code: 0 when every check passed and the manifest
// was written.
int export_web(const std::filesystem::path& data, const std::filesystem::path& folder, const WebExportInfo& info);

} // namespace dw4::game
