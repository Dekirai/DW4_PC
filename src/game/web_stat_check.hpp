#pragma once

// The reference values of the website's status values (WEB_PROFILE design 4.1,
// stage 5): --export-web makes 1,024 deterministic records (a fixed splitmix64
// seed, so two exports of the same data are byte-identical), runs the game's
// own GameSystem::apply_record / recalc_player on a headless Engine with the
// database of dng101b1's usa pack for each, and makes data/stat_check.bin
// (the records, encoded) and data/stat_check.json (what the engine computed).
// The server replays its port of recalc_player over them at start and shows
// status values only when every value matches. Both files derive from the
// game data: never committed, never shipped.
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace dw4::game {

constexpr int kStatCheckRecords = 1024;

// The bytes of data/stat_check.bin and data/stat_check.json (the exporter
// writes and checks them like every other file).
struct StatCheckFiles {
    std::string bin;
    std::string json;
};
// Makes both files from the game data at `data`. Every device record of the
// four tables sits in each role (W1, Board, Core, a power pocket, a main
// pocket) of at least one record; the generator checks that on the records
// it made. Returns nothing (with a line in `problems`) when it cannot.
std::optional<StatCheckFiles> make_stat_check(const std::filesystem::path& data, std::vector<std::string>& problems);

} // namespace dw4::game
