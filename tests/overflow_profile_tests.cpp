// Data Overflow's meta file (docs/SURVIVAL.md 8, 14.1 T7 "overflow_profile",
// round O1b lane F): the format (read, write, unknown lines kept, versions),
// the .bak and the corruption cases (cut, garbage, empty, a damaged file with
// and without a backup, a failed write), the migration from no file, the
// Plug Lab, the loadout rules, Sim Bits and the Data Records, the form
// unlocks, the run request's options and the path rule. No game data.
#include "../src/game/overflow_profile.hpp"
#include "../src/game/overflow_run.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {
namespace ov = dw4::game::overflow;
namespace fs = std::filesystem;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void set_env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value ? value : "");
#else
    if (value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}
bool complete_file(const fs::path& path) {
    const std::string text = read(path);
    return dw4::game::overflow::complete_profile(std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
}
void write(const fs::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

// A folder of its own below the temporary folder (removed at the end).
struct Folder {
    fs::path root;
    Folder() {
        root = fs::temp_directory_path() / ("dw4_overflow_profile_tests_" + std::to_string(std::rand()) + "_" +
                                            std::to_string(reinterpret_cast<std::uintptr_t>(this) & 0xFFFF));
        fs::remove_all(root);
        fs::create_directories(root);
    }
    ~Folder() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

// The example of SURVIVAL.md 8.5 (with lane E's gear keys in the loadout).
const char* kExample = "DW4OVERFLOW 1\n"
                       "seen_intro 1\n"
                       "sim_bits 3420\n"
                       "earned_total 18950\n"
                       "plug p_agumon str 4 def 2 mhp 3\n"
                       "loadout p_agumon armor brave_core chip drain_ram\n"
                       "form p_agumon runs 14 clears_normal 1 best_time 21:12.4 best_level 41 best_defeats 3511\n"
                       "form p_vmon runs 3 best_time 11:42.3 best_level 27 best_defeats 1290\n"
                       "record gate_keeper 1\n"
                       "record blossom_data 1\n"
                       "recorded_tech p_agumon\n"
                       "total defeats 21877\n"
                       "total runs 17\n"
                       "total casts 6120\n"
                       "total crates 133\n"
                       "end\n";

ov::OverflowProfile example() {
    bool complete = false;
    auto profile = ov::OverflowProfile::parse(kExample, &complete);
    check(profile && complete, "the 8.5 example parses as a complete profile");
    return *profile;
}

void format() {
    const auto p = example();
    check(p.version == 1 && p.seen_intro && p.sim_bits == 3420 && p.earned_total == 18950, "the example's head");
    check(p.plug_steps("p_agumon", 2) == 4 && p.plug_steps("p_agumon", 3) == 2 && p.plug_steps("p_agumon", 0) == 3 &&
              p.plug_steps("p_agumon", 1) == 0 && p.plug_steps("p_vmon", 2) == 0,
          "plug steps by UPCNT index");
    check(p.loadout("p_agumon") == ov::Loadout{"brave_core", "drain_ram"} && p.loadout("p_vmon") == ov::Loadout{}, "loadouts");
    const auto* agumon = p.form("p_agumon");
    check(agumon && agumon->runs == 14 && agumon->clears[0] == 1 && agumon->best_level == 41 && agumon->best_defeats == 3511 &&
              std::abs(agumon->best_seconds - 1272.4) < 1e-6,
          "Agumon's line");
    check(p.form("p_vmon") && p.form("p_vmon")->clears[0] == 0 && !p.form("p_girumon"), "Veemon's line, no Guilmon");
    check(p.record("gate_keeper") && p.record("blossom_data") && !p.record("first_clear"), "records");
    check(p.total("defeats") == 21877 && p.total("runs") == 17 && p.total("casts") == 6120 && p.total("crates") == 133 && p.total("nothing") == 0,
          "totals");
    // The line this version does not know is kept and written back.
    check(p.unknown.size() == 1 && p.unknown[0] == "recorded_tech p_agumon", "the unknown line is kept");
    const auto text = p.serialize();
    check(text.find("\nrecorded_tech p_agumon\n") != std::string::npos && text.ends_with("\nend\n"), "... and written back before end");
    // Round trip: what is written reads back the same and writes the same.
    bool complete = false;
    const auto again = ov::OverflowProfile::parse(text, &complete);
    check(again && complete && *again == p && again->serialize() == text, "the round trip is exact");
    // CRLF line ends and a BOM (an editor) read the same.
    std::string crlf;
    for (const char c : text) {
        if (c == '\n') crlf += '\r';
        crlf += c;
    }
    const auto from_crlf = ov::OverflowProfile::parse("\xEF\xBB\xBF" + crlf, &complete);
    check(from_crlf && complete && *from_crlf == p, "CRLF and a BOM");
    // A later version: read as far as this one knows; its lines and keys stay.
    const auto later = ov::OverflowProfile::parse("DW4OVERFLOW 7\nsim_bits 5\nform p_vmon runs 2 best_time 1:00.0 best_level 3 best_defeats 4 "
                                                  "best_score 99\nsigil p_vmon 3 2\nplug p_vmon str 1 luck 4\nend\n",
                                                  &complete);
    check(later && complete && later->version == 7 && later->sim_bits == 5 && later->plug_steps("p_vmon", 2) == 1, "a later version reads");
    check(later->form("p_vmon")->extra.size() == 1 && later->form("p_vmon")->extra[0].first == "best_score" &&
              later->serialize().find("best_score 99") != std::string::npos && later->serialize().find("\nsigil p_vmon 3 2\n") != std::string::npos,
          "a later version's form key and line are kept");
    check(later->serialize().starts_with("DW4OVERFLOW 1\n"), "this version writes its own header");
    // A later version's known lines in a shape this one cannot read are that
    // version's: kept as they were, and the file is still complete (not damage).
    const auto later_shape = ov::OverflowProfile::parse("DW4OVERFLOW 2\nsim_bits 7\nrecord blossom_data 20261101 hard\n"
                                                        "total defeats 500 since_v2\nloadout p_agumon armor brave_core chip - slot2 x\nend\n",
                                                        &complete);
    check(later_shape && complete && later_shape->sim_bits == 7 && !later_shape->record("blossom_data") && later_shape->loadouts.empty(),
          "a later version's other shapes: complete, not read");
    check(later_shape->serialize().find("\nkeep 2 record blossom_data 20261101 hard\n") != std::string::npos &&
              later_shape->serialize().find("\nkeep 2 total defeats 500 since_v2\n") != std::string::npos &&
              later_shape->serialize().find("\nkeep 2 loadout p_agumon armor brave_core chip - slot2 x\n") != std::string::npos,
          "... but kept for the write, under the marker of their version");
    // The integration review (player lens): this version writes its own
    // header, so the bare line would read as damage at the next start and the
    // .bak (still the later file) would win on every start. Load -> save ->
    // load: the second load is complete, keeps the line and writes the same.
    {
        const std::string first = later_shape->serialize();
        check(first.starts_with("DW4OVERFLOW 1\n"), "this version's header over a later version's lines");
        const auto second = ov::OverflowProfile::parse(first, &complete);
        check(second && complete, "a later version's known line, written back by this version: complete at the next load");
        check(second->sim_bits == 7 && second->unknown.size() == 3 && second->serialize() == first, "... and the same at every further write");
        // A line near the length limit keeps its marker on top.
        const std::string longer = "record blossom_data 20261101 " + std::string(470, 'x');
        const auto near_limit = ov::OverflowProfile::parse("DW4OVERFLOW 3\n" + longer + "\nend\n", &complete);
        check(near_limit && complete && near_limit->unknown.size() == 1, "a long later line is kept");
        const auto near_back = ov::OverflowProfile::parse(near_limit->serialize(), &complete);
        check(near_back && complete && near_back->unknown == near_limit->unknown, "... with its marker, and reads back complete");
    }
    // Times.
    check(ov::time_text(0) == "0:00.0" && ov::time_text(1272.44) == "21:12.4" && ov::time_text(3600) == "60:00.0", "time text");
    check(ov::parse_time("21:12.4") && std::abs(*ov::parse_time("21:12.4") - 1272.4) < 1e-9 && ov::parse_time("1:05") == 65.0 &&
              !ov::parse_time("1:75.0") && !ov::parse_time(":12.0") && !ov::parse_time("1:12.45") && !ov::parse_time("x"),
          "time parse");
    // The economy line (round DO balance): a file without it is economy 1 (main's)
    // and is written back as 1 (the recount's marker, option B: the review found
    // every write saying 2); a new profile says 2; a later economy's number stays.
    check(p.economy == 1 && text.find("\neconomy 1\n") != std::string::npos && again->economy == 1, "economy: none read as 1, written as 1");
    check(ov::OverflowProfile{}.economy == ov::kEconomyVersion && ov::OverflowProfile{}.serialize().find("\neconomy 2\n") != std::string::npos,
          "a new profile is economy 2");
    {
        const auto two = ov::OverflowProfile::parse("DW4OVERFLOW 1\nsim_bits 9\neconomy 2\nnew_thing 1\nend\n", &complete);
        check(two && complete && two->economy == 2 && two->sim_bits == 9 && two->unknown.size() == 1 && two->unknown[0] == "new_thing 1" &&
                  two->serialize().find("\nnew_thing 1\n") != std::string::npos,
              "an economy 2 file reads and keeps its unknown lines");
        const auto three = ov::OverflowProfile::parse("DW4OVERFLOW 1\nsim_bits 9\neconomy 3\nend\n", &complete);
        check(three && complete && three->economy == 3 && three->serialize().find("\neconomy 3\n") != std::string::npos,
              "a later build's economy 3 is written back as 3, not lowered");
        const auto bad = ov::OverflowProfile::parse("DW4OVERFLOW 1\nearned_total 5\neconomy x\nend\n", &complete);
        check(bad && !complete && bad->economy == 1, "a bad economy line is damage");
        // int-022 review: an old file that earned nothing (0.2.1 writes it at the first talk: only the intro seen) is
        // this economy's: its first economy 2 earnings never bring the recount's question.
        auto intro = ov::OverflowProfile::parse("DW4OVERFLOW 1\nseen_intro 1\nsim_bits 0\nearned_total 0\nend\n", &complete);
        check(intro && complete && intro->economy == ov::kEconomyVersion && !ov::recount_offered(*intro) &&
                  intro->serialize().find("\neconomy 2\n") != std::string::npos,
              "an old file with nothing earned reads as economy 2");
        ov::RunReport run;
        run.form = "p_agumon";
        run.seconds = 300;
        run.bits = 200;
        run.outcome = "defeated";
        ov::add_run(*intro, run, 20261125);
        check(intro->earned_total > 0 && !ov::recount_offered(*intro), "and its first run's pay is not asked about");
        const auto bare = ov::OverflowProfile::parse("DW4OVERFLOW 1\nseen_intro 1\nend\n", &complete);
        check(bare && complete && bare->economy == ov::kEconomyVersion, "without the bits lines too");
        const auto bits_only = ov::OverflowProfile::parse("DW4OVERFLOW 1\nsim_bits 40\nend\n", &complete);
        const auto steps_only = ov::OverflowProfile::parse("DW4OVERFLOW 1\nplug p_agumon str 2\nend\n", &complete);
        check(bits_only && bits_only->economy == 1 && steps_only && steps_only->economy == 1,
              "a balance or Plug Lab steps without the earned total stay economy 1");
        const auto marked = ov::OverflowProfile::parse("DW4OVERFLOW 1\nearned_total 0\neconomy 1\nend\n", &complete);
        check(marked && marked->economy == 1, "a file's own economy line stays as it is");
    }
    // A new profile writes the minimum and reads back.
    const ov::OverflowProfile fresh;
    const auto fresh_back = ov::OverflowProfile::parse(fresh.serialize(), &complete);
    check(fresh_back && complete && *fresh_back == fresh && !fresh.seen_intro && fresh.sim_bits == 0, "a new profile");
}

void damaged_text() {
    bool complete = true;
    // No header: no profile at all.
    check(!ov::OverflowProfile::parse("", &complete) && !complete, "empty text");
    check(!ov::OverflowProfile::parse("DW4PROFILE 1\nend\n"), "another file's header");
    check(!ov::OverflowProfile::parse(std::string("\0\0\0\0garbage", 11)), "binary garbage");
    check(!ov::OverflowProfile::parse("DW4OVERFLOW x\nend\n") && !ov::OverflowProfile::parse("DW4OVERFLOW 0\nend\n"), "a bad version");
    // A cut file: what it holds, but not complete.
    const std::string text = example().serialize();
    for (const std::size_t cut : {text.size() - 1, text.size() - 4, text.size() / 2, std::size_t(14)}) {
        const auto cut_profile = ov::OverflowProfile::parse(text.substr(0, cut), &complete);
        check(cut_profile && !complete, "a file cut at " + std::to_string(cut) + " is not complete");
    }
    check(!ov::complete_profile(std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size() - 1)), "complete_profile: cut");
    check(ov::complete_profile(std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size())), "complete_profile: whole");
    // Text after end: not what was written.
    check(ov::OverflowProfile::parse(text + "sim_bits 9\n", &complete) && !complete, "text after end");
    // Damaged lines in a complete file are dropped, values are clamped.
    const auto odd = ov::OverflowProfile::parse("DW4OVERFLOW 1\nsim_bits -50\nearned_total 12abc\nplug p_agumon str 99 def -3\n"
                                                "form p_agumon runs 2 best_time 99:99.9 best_level 5\nform p_vmon runs 1 best_level 4\n"
                                                "record first_clear 0\nrecord ten_minutes 20261106\ntotal defeats x\n"
                                                "loadout p_agumon armor brave_core\nsim\xFF\xFE bits 7\nseen_intro\n"
                                                "Weird Line\nend\n",
                                                &complete);
    check(odd && !complete, "a file with damaged lines is damaged (8.5: the .bak wins, it never becomes the .bak)");
    check(odd->sim_bits == 0 && odd->earned_total == 0, "negative bits clamp, a bad number is dropped");
    check(odd->plug_steps("p_agumon", 2) == 10 && odd->plug_steps("p_agumon", 3) == 0, "plug steps clamp to 0-10");
    check(!odd->form("p_agumon") && odd->form("p_vmon") && odd->form("p_vmon")->best_level == 4, "a form line with a bad time is dropped");
    check(!odd->record("first_clear") && odd->record("ten_minutes") && odd->records.at("ten_minutes") == 20261106, "records need a date");
    check(odd->total("defeats") == 0 && odd->loadouts.empty() && !odd->seen_intro, "bad totals, loadouts and flags are dropped");
    check(odd->unknown.empty(), "damaged or odd lines are not kept as unknown lines");
    // One bad value in an otherwise whole file is enough.
    for (const char* line : {"sim_bits 5x000\n", "plug p_agumon str x\n", "record gate_keeper\n", "Sim_Bits 5\n", "total runs 1 2\n"}) {
        const auto one = ov::OverflowProfile::parse(std::string("DW4OVERFLOW 1\nseen_intro 1\n") + line + "end\n", &complete);
        check(one && !complete && one->seen_intro, std::string("one damaged line: ") + line);
    }
    // A later stat on a plug line, an unknown line: not damage.
    check(ov::OverflowProfile::parse("DW4OVERFLOW 1\nplug p_agumon str 1 luck 3\nnew_thing 1\nend\n", &complete) && complete,
          "a later key or line is no damage");
}

void store() {
    Folder folder;
    const fs::path file = folder.root / "saves" / "overflow.dat";
    auto bak = file;
    bak += ".bak";
    auto damaged = file;
    damaged += ".damaged";
    // Migration from no file: a new profile, nothing written until a write.
    ov::MetaStore s;
    s.open(file);
    check(s.source() == ov::LoadSource::none && s.load_note().empty() && s.profile() == ov::OverflowProfile{}, "no file: a new profile");
    check(!fs::exists(file), "opening writes nothing");
    // The first meeting writes (8.5), the folder is made.
    check(s.mark_intro_seen() && fs::exists(file) && !fs::exists(bak), "the first meeting writes the file (no .bak yet)");
    check(!s.mark_intro_seen(), "seen once");
    {
        ov::MetaStore again;
        again.open(file);
        check(again.source() == ov::LoadSource::file && again.profile().seen_intro, "the written file reads back");
    }
    // A run's results write; the previous file becomes the .bak.
    ov::RunReport report;
    report.form = "p_agumon";
    report.seconds = 615.0;
    report.level = 18;
    report.defeats = 900;
    report.bits = 640;
    report.outcome = "defeated";
    const auto reward = s.record_run(report, 20261106);
    check(reward.sim_bits == 640 && s.profile().sim_bits == 640 && fs::exists(bak), "a run writes, the old file becomes the .bak");
    check(reward.new_records == std::vector<std::string>{"ten_minutes"}, "Ten Minutes is new");
    check(s.last_report() && s.last_report()->defeats == 900 && s.last_reward().sim_bits == 640, "the last run is kept for the results");
    check(complete_file(bak), "the .bak is complete");
    const std::string good = read(file);
    // A Plug Lab purchase and a loadout change write.
    check(s.buy_plug("p_agumon", 2) == ov::BuyResult::bought && s.profile().sim_bits == 540, "a purchase writes");
    check(s.set_loadout("p_agumon", {"brave_core", "wisdom_chip"}) && s.profile().loadout("p_agumon").armor == "brave_core", "a loadout writes");
    check(!s.set_loadout("p_agumon", {"brave_core", "wisdom_chip"}), "the same loadout: no write");
    check(!s.set_loadout("p_agumon", {"cipher_core", ""}), "an unopened core is refused");
    {
        ov::MetaStore again;
        again.open(file);
        check(again.profile() == s.profile(), "every write reads back");
    }
    // T8: a write (a Plug Lab purchase in the lobby, the results' write) is
    // synchronous: temporary file, flush, read back, rename, the .bak. Its
    // time is printed; it must stay far below a second.
    {
        const auto original = s.profile();
        auto timed = original;
        timed.sim_bits += 100'000;
        s.replace(timed);
        const auto start = std::chrono::steady_clock::now();
        int writes = 0;
        for (int stat : {4, 5, 6, 4, 5, 6, 4, 5, 6, 4})
            if (s.buy_plug("p_vmon", stat) == ov::BuyResult::bought) ++writes;
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / std::max(1, writes);
        std::cout << "overflow_profile_tests: T8 a write takes " << ms << " ms (" << writes << " purchases)\n";
        check(writes == 10 && ms < 250, "T8: a purchase's write stays far below a second");
        s.replace(original);
    }
    const std::string latest = read(file);

    // Corruption 1: the file is cut (a crash in another program, a full disk): the .bak.
    write(file, latest.substr(0, latest.size() / 2));
    {
        ov::MetaStore again;
        again.open(file);
        check(again.source() == ov::LoadSource::backup && !again.load_note().empty(), "a cut file: the .bak is read");
        check(again.profile().seen_intro, "... with the backup's data");
        check(fs::exists(damaged) && read(damaged) == latest.substr(0, latest.size() / 2), "... and the damaged file is kept");
        const std::string backup_before = read(bak);
        check(again.mark_intro_seen() == false, "(nothing to do)");
        check(again.buy_plug("p_agumon", 3) == ov::BuyResult::bought, "a write after a restore");
        check(read(bak) == backup_before, "a damaged file never replaces the good .bak");
        check(complete_file(file), "the new file is complete");
    }
    // Corruption 2: garbage bytes over the file.
    write(file, std::string("\x00\x01\x02 garbage \xFF", 14));
    {
        ov::MetaStore again;
        again.open(file);
        check(again.source() == ov::LoadSource::backup, "garbage: the .bak");
    }
    // Corruption 3: an empty file.
    write(file, "");
    {
        ov::MetaStore again;
        again.open(file);
        check(again.source() == ov::LoadSource::backup, "an empty file: the .bak");
    }
    // Corruption 4: the file is gone, the .bak is there.
    fs::remove(file);
    {
        ov::MetaStore again;
        again.open(file);
        check(again.source() == ov::LoadSource::backup && again.load_note().find("missing") != std::string::npos, "no file: the .bak");
    }
    // Corruption 4b: one value damaged in a file that still ends with "end"
    // (a bit flip, an editor): the .bak wins, the file is kept as .damaged,
    // and the next write does not make it the .bak.
    {
        ov::MetaStore good_store;
        good_store.open(file); // the .bak (corruption 4)
        check(good_store.save(), "a whole file again");
        const std::string whole = read(file);
        const std::string backup_before = read(bak);
        std::string flipped = whole;
        const auto at = flipped.find("sim_bits ");
        flipped.replace(at, flipped.find('\n', at) - at, "sim_bits 5x000");
        write(file, flipped);
        ov::MetaStore again;
        again.open(file);
        check(again.source() == ov::LoadSource::backup && again.profile().sim_bits > 0, "a damaged value: the .bak is read");
        check(read(damaged) == flipped, "... the damaged file is kept");
        check(again.buy_plug("p_agumon", 4) == ov::BuyResult::bought && read(bak) == backup_before, "... and never becomes the .bak");
    }
    // Corruption 5: both damaged: a cut file keeps what it holds.
    write(file, latest.substr(0, latest.find("\nform ")));
    write(bak, "DW4OVERF");
    {
        ov::MetaStore again;
        again.open(file);
        check(again.source() == ov::LoadSource::salvaged && again.profile().seen_intro && again.profile().sim_bits == 540,
              "both damaged: the cut file's lines are kept");
        // Its next write is complete again.
        check(again.mark_intro_seen() == false && again.save(), "a save after salvage");
        ov::MetaStore third;
        third.open(file);
        check(third.source() == ov::LoadSource::file && third.profile().sim_bits == 540, "the salvaged profile is whole again");
    }
    // Corruption 6: both unreadable: a new profile, the damaged file kept.
    write(file, "garbage");
    write(bak, "garbage");
    {
        ov::MetaStore again;
        again.open(file);
        check(again.source() == ov::LoadSource::fresh && again.profile() == ov::OverflowProfile{} && read(damaged) == "garbage",
              "nothing readable: a new profile, the file kept as .damaged");
    }
    // A failed write (the target is a folder): the change stays in memory, the error is told.
    {
        const fs::path blocked = folder.root / "blocked.dat";
        fs::create_directories(blocked);
        ov::MetaStore again;
        again.open(blocked);
        check(!again.mark_intro_seen() && again.profile().seen_intro && !again.last_error().empty(), "a failed write keeps the change and says why");
    }
    // A test run's store (no path): memory only.
    {
        ov::MetaStore memory;
        memory.open({});
        check(memory.mark_intro_seen() && memory.profile().seen_intro && memory.path().empty(), "a memory-only store");
    }
    (void)good;
}

void plug_lab() {
    ov::OverflowProfile p;
    p.sim_bits = 5500;
    const auto rows = ov::plug_lab_rows(p, "p_agumon");
    check(rows[0].upcnt == 2 && std::string(rows[0].name) == "Strength" && rows[1].upcnt == 3 && rows[2].upcnt == 0 && rows[6].upcnt == 6,
          "the rows: Strength, Def., MaxHP, ..., Speed");
    check(rows[0].steps == 0 && rows[0].points == 0 && rows[0].next_price == 100, "a new row");
    // Step n costs 100 x n: ten steps cost 5,500.
    for (int n = 1; n <= 10; ++n) check(ov::buy_plug(p, "p_agumon", 2) == ov::BuyResult::bought, "step " + std::to_string(n));
    check(p.sim_bits == 0 && p.plug_steps("p_agumon", 2) == 10, "ten steps cost 5,500");
    check(ov::buy_plug(p, "p_agumon", 2) == ov::BuyResult::maxed, "the 11th step: maxed");
    check(ov::buy_plug(p, "p_agumon", 3) == ov::BuyResult::not_enough && p.plug_steps("p_agumon", 3) == 0, "no bits: nothing bought");
    check(ov::buy_plug(p, "p_agumon", 7) == ov::BuyResult::bad_stat && ov::buy_plug(p, "p_nobody", 2) == ov::BuyResult::bad_stat, "bad stat / form");
    const auto rows2 = ov::plug_lab_rows(p, "p_agumon");
    check(rows2[0].steps == 10 && rows2[0].points == 50 && rows2[0].next_price == 0, "a full row");
    // Plug Lab points per form, by UPCNT index (the run's RunConfig::plug_lab).
    const auto points = ov::plug_lab_points(p, "p_agumon");
    check(points[2] == 50 && points[0] == 0 && points[7] == 0, "points by UPCNT index");
    check(ov::plug_lab_points(p, "p_vmon") == std::array<int, 11>{}, "per form");
    check(std::string(ov::buy_result_text(ov::BuyResult::not_enough)) == "Not enough Sim Bits.", "texts");
    // Round DO balance (8.2): a stat step is 5 % of the form's own value
    // (rounded down), Strength 4 % of the damage dealt.
    check(ov::kPlugLabStatPercent == 5 && ov::kPlugLabDamagePercent == 4, "5 % a stat step, 4 % damage a Strength step");
    check(ov::plug_lab_bonus(10, 874) == 437 && ov::plug_lab_bonus(3, 258) == 38 && ov::plug_lab_bonus(0, 874) == 0 && ov::plug_lab_bonus(0, 0) == 0 &&
              ov::plug_lab_bonus(5, 0) == 0 && ov::plug_lab_bonus(1, 19) == 0,
          "plug_lab_bonus: own x steps x 5 / 100, rounded down");
    check(ov::plug_lab_damage(0) == 1.0 && std::abs(ov::plug_lab_damage(10) - 1.4) < 1e-12 && std::abs(ov::plug_lab_damage(5) - 1.2) < 1e-12,
          "plug_lab_damage: 1 + 4 % a step (full x 1.4)");
    check(rows[0].percent == 0 && rows[0].next_percent == 4 && rows[2].percent == 0 && rows[2].next_percent == 5, "a new row's effect: 0 now, the next step's");
    check(rows2[0].percent == 40 && rows2[0].next_percent == 40, "a full Strength row: +40 % damage");
    ov::OverflowProfile q;
    q.sim_bits = 600;
    for (int n = 1; n <= 3; ++n) check(ov::buy_plug(q, "p_dorumon", 0) == ov::BuyResult::bought, "MaxHP step " + std::to_string(n));
    const auto rows3 = ov::plug_lab_rows(q, "p_dorumon");
    check(rows3[2].upcnt == 0 && rows3[2].steps == 3 && rows3[2].percent == 15 && rows3[2].next_percent == 20 && rows3[2].next_price == 400,
          "three MaxHP steps: +15 % now, +20 % for 400");
    // The prices stay: a stat 5,500, a form 38,500.
    int stat = 0;
    for (int step = 0; step < ov::kPlugLabSteps; ++step) stat += ov::plug_lab_price(step);
    check(stat == 5500 && 7 * stat == 38500, "a stat 5,500, a form 38,500");
}

void defeat_bits() {
    // 4.7 (round DO balance): 1 % of the defeats leave 4-9 bits; no level band (revision 1: 5-14).
    std::uint64_t random = ov::bits_seed(1);
    int drops = 0, low = 1 << 30, high = 0;
    for (int i = 0; i < 200000; ++i) {
        const int bits = ov::defeat_bits(random);
        if (!bits) continue;
        ++drops;
        low = std::min(low, bits);
        high = std::max(high, bits);
    }
    check(drops >= 1800 && drops <= 2200, "about 1 % of the defeats leave bits (" + std::to_string(drops) + " of 200,000)");
    check(low == ov::kDefeatBitsLow && high == ov::kDefeatBitsHigh - 1 && low == 4 && high == 9, "the amount 4-9");
    // The BIT Board's +10 % (BITRITSU 10) on the whole income, in hundredths (the review of
    // round DO balance: int(a x 110 / 100) of 4-9 is a, the board paid nothing).
    {
        std::uint64_t plain = ov::bits_seed(3), board = ov::bits_seed(3);
        ov::BitTally none, ten;
        for (int i = 0; i < 20000; ++i) {
            none.add(ov::BitTally::drops, ov::defeat_bits(plain), 0);
            ten.add(ov::BitTally::drops, ov::defeat_bits(board), 10);
        }
        for (int m = 0; m < 25; ++m) {
            none.add(ov::BitTally::time, ov::kMinuteBits, 0);
            ten.add(ov::BitTally::time, ov::kMinuteBits, 10);
        }
        for (int stage = 1; stage <= 3; ++stage) {
            none.add(ov::BitTally::guardians, ov::guardian_bits(stage), 0);
            ten.add(ov::BitTally::guardians, ov::guardian_bits(stage), 10);
        }
        check(none.total() == none.raw_total() && none.part(ov::BitTally::time) == 1000 && none.part(ov::BitTally::guardians) == 450,
              "BITRITSU 0: the plain sums (25 minutes 1,000, three Guardians 450)");
        check(ten.raw == none.raw && ten.part(ov::BitTally::time) == 1100 && ten.part(ov::BitTally::guardians) == 495 &&
                  ten.part(ov::BitTally::drops) == none.part(ov::BitTally::drops) * 110 / 100 && ten.total() == none.total() * 110 / 100,
              "BITRITSU 10: + 10 % on the minutes, the Guardians and the drops (" + std::to_string(none.total()) + " -> " +
                  std::to_string(ten.total()) + ")");
        check(none.part(ov::BitTally::drops) > 1000, "the drops are counted (" + std::to_string(none.part(ov::BitTally::drops)) + ")");
        ov::BitTally small;
        for (int i = 0; i < 10; ++i) small.add(ov::BitTally::drops, 4, 10);
        check(small.total() == 44, "ten drops of 4 with the board: 44, not 40");
        small.add(ov::BitTally::time, 0, 10);
        small.add(ov::BitTally::time, -5, 10);
        check(small.total() == 44 && small.raw_total() == 40, "nothing for 0 or less");
    }
    std::uint64_t a = ov::bits_seed(7), b = ov::bits_seed(7), c = ov::bits_seed(8);
    bool differs = false;
    for (int i = 0; i < 5000; ++i) {
        const int x = ov::defeat_bits(a);
        check(x == ov::defeat_bits(b), "deterministic: one seed, one sequence");
        differs = differs || x != ov::defeat_bits(c);
    }
    check(differs && ov::bits_seed(1) != ov::bits_seed(2), "another seed, another sequence");
    // The minutes and the Guardians.
    check(ov::minute_bits(0) == 0 && ov::minute_bits(59.9) == 0 && ov::minute_bits(60) == 40 && ov::minute_bits(300) == 200 &&
              ov::minute_bits(1501.5) == 1000 && ov::minute_bits(3600) == 2400 && ov::minute_bits(-5) == 0,
          "40 Sim Bits a full run minute (25:01.5: 1,000)");
    check(ov::guardian_bits(1) == 100 && ov::guardian_bits(2) == 150 && ov::guardian_bits(3) == 200 && ov::guardian_bits(0) == 0 &&
              ov::guardian_bits(4) == 0,
          "the Guardians by stage: 100 / 150 / 200, the finale nothing");
}

// The economy's pace (round DO balance, docs/ROUND_DO_BALANCE_NOTES.md): the
// model E = minute bits + the expected drops + the Guardians + the clear.
void economy_pacing() {
    const double per_defeat = double(ov::kDefeatBitsPercent) / 100.0 * double(ov::kDefeatBitsLow + ov::kDefeatBitsHigh - 1) / 2.0;
    check(std::abs(per_defeat - 0.065) < 1e-9, "0.065 bits a defeat");
    const auto model = [&](double seconds, int defeats, int guardians, bool clear) {
        double bits = double(ov::minute_bits(seconds)) + per_defeat * double(defeats);
        for (int stage = 1; stage <= guardians; ++stage) bits += ov::guardian_bits(stage);
        return bits + (clear ? double(ov::kClearBits) : 0.0);
    };
    const double time_up = model(1501.5, 5000, 3, false), clear = model(1380, 4900, 3, true);
    std::cout << "  economy: TIME UP " << time_up << ", clear " << clear << ", 3:00 " << model(180, 330, 0, false) << ", most "
              << model(1501.5, 7000, 3, true) << '\n';
    check(time_up >= 1700 && time_up <= 2200, "a TIME UP run pays 1,700-2,200");
    check(clear >= 2000 && clear <= 2700, "a clear pays 2,000-2,700");
    int stat = 0;
    for (int step = 0; step < ov::kPlugLabSteps; ++step) stat += ov::plug_lab_price(step);
    check(stat == 5500 && 7 * stat == 38500, "the Plug Lab: a stat 5,500, a form 38,500");
    check(stat / time_up >= 2.3 && stat / time_up <= 3.6, "a stat is 2.3-3.6 TIME UP runs");
    check(7 * stat / time_up >= 16 && 7 * stat / time_up <= 25, "a form is 16-25 TIME UP runs");
    check(model(180, 330, 0, false) >= 120, "3:00 pays the first step (100) and more");
    check(model(1501.5, 7000, 3, true) <= 2800, "no Normal run over 2,800");
}

void records_and_bits() {
    // Sim Bits (4.9): bits x the tier's factor, +kClearBits (500) x the factor on a clear.
    check(ov::kClearBits == 500, "the clear's 500");
    ov::RunReport r;
    r.bits = 1000;
    check(ov::run_sim_bits(r) == 1000, "Normal: x 1");
    r.tier = 1;
    check(ov::run_sim_bits(r) == 1500, "Hard: x 1.5");
    r.tier = 2;
    r.outcome = "cleared";
    check(ov::run_sim_bits(r) == 3000, "Very Hard clear: (1000 + 500) x 2");
    r.bits = -5;
    r.tier = 0;
    check(ov::run_sim_bits(r) == 500, "no negative bits");
    // The same run on every tier (E7 of round DO balance): exactly x 1.5 and x 2, the clear's 500 with it.
    for (const auto& [bits, cleared] : std::vector<std::pair<std::int64_t, bool>>{{1937, false}, {1937, true}, {2615, true}, {271, false}}) {
        ov::RunReport run;
        run.bits = bits;
        run.outcome = cleared ? "cleared" : "time_up";
        const std::int64_t base = bits + (cleared ? ov::kClearBits : 0);
        run.tier = 0;
        check(ov::run_sim_bits(run) == base, "Normal: the run's bits");
        run.tier = 1;
        check(ov::run_sim_bits(run) == std::llround(double(base) * 1.5), "Hard: exactly x 1.5");
        run.tier = 2;
        check(ov::run_sim_bits(run) == 2 * base, "Very Hard: exactly x 2");
    }
    // A file of the old economy (no economy line, full Plug Lab rows): loads as it is
    // and keeps its balance and steps after a run (option A, no recount).
    {
        bool whole = false;
        auto old = ov::OverflowProfile::parse("DW4OVERFLOW 1\nseen_intro 1\nsim_bits 561\nearned_total 22561\nlast p_dorumon normal\n"
                                              "plug p_dorumon mhp 10 mmp 10 str 10 def 10\nloadout p_dorumon armor armor_board chip pwr_medal\n"
                                              "form p_dorumon runs 2 best_time 25:01.5 best_level 40 best_defeats 6342\nrecord banker 20261107\n"
                                              "total runs 2\nend\n",
                                              &whole);
        check(old && whole && old->economy == 1 && old->sim_bits == 561 && old->earned_total == 22561, "an old economy's file loads as it is");
        ov::RunReport run;
        run.form = "p_dorumon";
        run.seconds = 1501.5;
        run.bits = 1925;
        run.outcome = "time_up";
        const auto reward = ov::add_run(*old, run, 20261117);
        check(reward.sim_bits == 1925 && old->sim_bits == 561 + 1925 && old->earned_total == 22561 + 1925, "a run adds to its balance");
        for (const int stat : {0, 1, 2, 3}) check(old->plug_steps("p_dorumon", stat) == 10, "its Plug Lab steps stay");
        check(old->plug_steps("p_dorumon", 5) == 0 && old->serialize().find("\neconomy 1\n") != std::string::npos,
              "and it stays economy 1 (the recount's marker)");
    }
    // The recount (option B, the player's answer in Gekomon's talk): a file like the
    // user's (25:28 played, 6,373 defeats, Guardians of stages 1-3, no clear).
    {
        const char* file = "DW4OVERFLOW 1\nseen_intro 1\nsim_bits 561\nearned_total 22561\nlast p_dorumon normal\n"
                           "plug p_dorumon mhp 10 mmp 10 str 10 def 10\nloadout p_dorumon armor armor_board chip pwr_medal\n"
                           "form p_dorumon runs 2 best_time 25:01.5 best_level 40 best_defeats 6342\nrecord banker 20261107\n"
                           "total defeat_e_anomalo 1\ntotal defeat_e_blosso 1\ntotal defeat_e_diabolo 1\ntotal defeats 6373\n"
                           "total guardians 3\ntotal runs 2\ntotal seconds 1528\nend\n";
        bool whole = false;
        const auto old = ov::OverflowProfile::parse(file, &whole);
        check(old && whole && ov::recount_offered(*old) && ov::plug_steps_total(*old) == 40, "an economy 1 file with steps is asked");
        // 25 full minutes 1,000 + 6,373 x 0.065 = 414 + 100 + 150 + 200.
        check(ov::recount_bits(*old) == 1000 + 414 + 450, "its recount: " + std::to_string(ov::recount_bits(*old)));
        auto yes = *old, no = *old;
        ov::answer_recount(yes, true);
        check(yes.plugs.empty() && yes.sim_bits == 1864 && yes.earned_total == 1864 && yes.economy == ov::kEconomyVersion &&
                  yes.record("banker") && yes.total("defeats") == 6373 && yes.form("p_dorumon")->best_level == 40 &&
                  yes.loadout("p_dorumon") == ov::Loadout{"armor_board", "pwr_medal"} && !ov::recount_offered(yes),
              "Recount: the steps to 0, the balance 1,864; records, totals, bests and the loadout stay; asked once");
        ov::answer_recount(no, false);
        check(no.plug_steps("p_dorumon", 0) == 10 && no.sim_bits == 561 && no.economy == ov::kEconomyVersion && !ov::recount_offered(no),
              "Keep: everything stays, asked once");
        check(!ov::recount_offered(ov::OverflowProfile{}), "a new profile is never asked");
        ov::OverflowProfile clears;
        clears.economy = 1;
        clears.earned_total = 5;
        clears.totals["clears"] = 2;
        clears.totals["defeat_e_ldknight"] = 2;
        check(ov::recount_bits(clears) == 1000, "a clear pays 500, LordKnightmon nothing of its own");
        // MetaStore: the recount keeps the economy 1 file as <file>.economy1 (once).
        const fs::path dir = fs::temp_directory_path() / "dw4_overflow_recount_test";
        fs::remove_all(dir);
        fs::create_directories(dir);
        { std::ofstream(dir / "overflow.dat", std::ios::binary) << file; }
        ov::MetaStore store;
        store.open(dir / "overflow.dat");
        check(store.answer_recount(true) && store.profile().sim_bits == 1864 && store.profile().plugs.empty(), "the store recounts and saves");
        check(read(dir / "overflow.dat.economy1") == file, "the old file is kept as overflow.dat.economy1");
        ov::MetaStore again_store;
        again_store.open(dir / "overflow.dat");
        check(again_store.profile().economy == 2 && again_store.profile().sim_bits == 1864 && !again_store.answer_recount(true),
              "it reads back as economy 2 and is not asked again");
        fs::remove_all(dir);
    }

    ov::OverflowProfile p;
    // A run that meets nothing.
    ov::RunReport a;
    a.form = "p_vmon";
    a.seconds = 120;
    a.level = 6;
    a.defeats = 150;
    a.bits = 90;
    a.outcome = "defeated";
    auto reward = ov::add_run(p, a, 20261106);
    check(reward.sim_bits == 90 && reward.new_records.empty() && p.sim_bits == 90 && p.earned_total == 90, "a short run");
    check(p.form("p_vmon")->runs == 1 && p.form("p_vmon")->best_level == 6 && p.total("runs") == 1 && p.total("defeats") == 150, "its stats");
    // A cleared Normal run with two Guardians, techniques and an awakening.
    ov::RunReport b;
    b.form = "p_agumon";
    b.seconds = 1500;
    b.level = 41;
    b.defeats = 900;
    b.bits = 4600;
    b.outcome = "cleared";
    b.guardians = {"e_blosso", "e_skulgrey", "e_ldknight", "e_goburi"};
    b.awakened = true;
    b.casts = 520;
    b.tech_defeats = {310, 0, 12, 0};
    reward = ov::add_run(p, b, 20261107);
    const std::vector<std::string> expected = {"gate_keeper", "blossom_data", "skull_data", "ten_minutes", "fifteen_minutes", "first_clear",
                                               "run_level_25", "thousand", "fire_adept", "caster", "first_awakening", "banker"};
    check(reward.new_records == expected, "the cleared run's records in table order");
    check(reward.sim_bits == 5100 && p.earned_total == 5190, "the clear bonus");
    check(p.form("p_agumon")->clears[0] == 1 && p.total("guardians") == 3 && p.total("defeat_e_blosso") == 1 && p.total("defeat_e_goburi") == 0,
          "clears and Guardians (a regular family is no Guardian)");
    check(p.records.at("gate_keeper") == 20261107, "the record's date");
    // What the records opened: the start set first, then the records' gear.
    const auto open = ov::gear_open(p);
    check(open == std::vector<std::string>{"cipher_core", "drain_ram", "assault_ram", "atlas_board", "exp_board", "achilles_board",
                                           "pwr_medal_fire", "mana_board", "beast_board", "bit_board"},
          "gear_open from the records");
    const auto opened = ov::opened_gear(p);
    check(opened.size() == ov::start_gear().size() + 1 && opened[0] == "brave_core" && opened[ov::start_gear().size()] == "drain_ram",
          "opened_gear: the start set, then the records' gear the run can equip (O1b: the Drain Ram)");
    for (const auto& gear : open) check(ov::gear_built(gear) == (gear == "drain_ram"), "built in O1b: " + gear);
    // What a record opens is built (the results name it; the records page
    // marks the rest "coming later"): in O1b only Blossom Data's Drain Ram.
    for (const auto& record : ov::record_table())
        check(ov::record_built(record) == (std::string_view(record.key) == "blossom_data"), std::string("record_built: ") + record.key);
    // A record a later version adds is checked against the totals the file has.
    ov::OverflowProfile old;
    old.totals["crates"] = 140;
    old.totals["defeats"] = 5000;
    const auto added = ov::check_records(old, 20261108);
    check(added == std::vector<std::string>{"thousand", "crate_breaker"}, "records from the file's totals");
    // Every record has a text and every gear key a slot.
    for (const auto& record : ov::record_table())
        check(std::string(record.title).size() > 0 && std::string(record.condition).ends_with(".") && ov::find_record(record.key) == &record,
              std::string("record ") + record.key);
    for (const auto& record : ov::record_table())
        for (const auto& gear : ov::record_gear(record.key))
            check(ov::gear_is_core(gear) + ov::gear_is_board(gear) + ov::gear_is_chip(gear) == 1, "gear " + gear);
    for (const char* gear : ov::start_gear()) check(ov::gear_is_core(gear) + ov::gear_is_board(gear) + ov::gear_is_chip(gear) == 1, gear);
}

void loadouts() {
    ov::OverflowProfile p;
    check(ov::loadout_allowed(p, {}), "no loadout");
    check(ov::loadout_allowed(p, {"brave_core", "wisdom_chip"}) && ov::loadout_allowed(p, {"fire_board", "pwr_medal"}), "start gear");
    check(!ov::loadout_allowed(p, {"wisdom_chip", ""}) && !ov::loadout_allowed(p, {"", "brave_core"}), "the wrong slots");
    check(!ov::loadout_allowed(p, {"", "drain_ram"}) && !ov::loadout_allowed(p, {"cipher_core", ""}), "unopened gear");
    p.records["blossom_data"] = 1;
    check(ov::loadout_allowed(p, {"armor_board", "drain_ram"}) && ov::loadout_allowed(p, {"", "drain_ram"}), "the Drain Ram from Blossom Data");
    // Opened by a record but without a row in lane E's gear_table yet (O2): not offered.
    p.records["shogun_data"] = 1;
    p.records["scorpio_data"] = 1;
    p.records["gate_keeper"] = 1;
    check(!ov::loadout_allowed(p, {"brave_core", "defence_rom"}) && !ov::loadout_allowed(p, {"cipher_core", ""}) &&
              !ov::loadout_allowed(p, {"resist_board", ""}),
          "record gear the run cannot equip yet");
    // The rule of 8.3 itself: a core-pocket chip needs a Core.
    check(ov::gear_core_pocket_only("defence_rom") && ov::gear_core_pocket_only("resist_rom_ice") && !ov::gear_core_pocket_only("wisdom_chip") &&
              !ov::gear_core_pocket_only("drain_ram") && !ov::gear_core_pocket_only("brave_core"),
          "the core-pocket chips (abChip WU 0, BLUEAB 1)");
    check(!ov::loadout_allowed(p, {"armor_board", "defence_rom"}) && !ov::loadout_allowed(p, {"", "resist_rom_ice"}),
          "a core-pocket chip without a Core (8.3)");
}

void forms() {
    ov::OverflowProfile p;
    check(ov::overflow_forms().size() == 16 && std::string(ov::overflow_forms()[0]) == "p_agumon" && std::string(ov::overflow_forms()[15]) == "p_bwargrey",
          "the face sheet's order");
    for (const char* rookie : {"p_agumon", "p_vmon", "p_girumon", "p_dorumon"}) check(ov::form_unlocked(p, rookie) && ov::rookie_form(rookie), rookie);
    for (std::size_t i = 4; i < 16; ++i) {
        const std::string model = ov::overflow_forms()[i];
        check(!ov::form_unlocked(p, model), model + " is locked at first");
        check(ov::form_unlock_text(model).ends_with("."), model + " has a condition text");
    }
    check(!ov::form_unlocked(p, "p_nobody"), "an unknown form");
    // The story save's forms (read only): bit n = shinka row n (WarGreymon 6).
    check(ov::form_unlocked(p, "p_wargrey", 1u << 6) && !ov::form_unlocked(p, "p_hekabut", 1u << 6), "a form the story reached");
    // The mode's own conditions (5.3).
    p.forms["p_agumon"].best_seconds = 601;
    check(ov::form_unlocked(p, "p_hekabut") && ov::form_unlocked(p, "p_wargrey") && !ov::form_unlocked(p, "p_weregaru"), "survive 10:00");
    p.forms["p_dorumon"].clears[0] = 1;
    check(ov::form_unlocked(p, "p_alpha") && !ov::form_unlocked(p, "p_susanoo"), "Dorumon's clear");
    for (const char* rookie : {"p_agumon", "p_vmon", "p_girumon"}) p.forms[rookie].clears[0] = 1;
    check(ov::form_unlocked(p, "p_susanoo") && ov::form_unlocked(p, "p_impdrapm") && ov::form_unlocked(p, "p_dukecrim"), "all four Rookies cleared");
    check(!ov::form_unlocked(p, "p_impdrafm"), "no Hard clear yet");
    p.forms["p_vmon"].clears[1] = 1;
    check(ov::form_unlocked(p, "p_impdrafm"), "a Hard clear");
    p.forms["p_vmon"].best_defeats = 1500;
    p.forms["p_girumon"].best_level = 40;
    check(ov::form_unlocked(p, "p_beelzeb") && ov::form_unlocked(p, "p_metalgaru"), "defeats in one run, run level 40");
    // The story's forms from a story engine (only read).
    {
        dw4::engine::Engine story{dw4::MountedResources{}};
        auto* sys = story.get<dw4::engine::GameSystem>();
        check(sys != nullptr, "a story engine");
        sys->players[0].base_isuse.clear();
        sys->players[0].base_isuse[0] = 1;
        sys->players[0].base_isuse[13] = 1; // MetalGarurumon
        sys->players[0].base_isuse[9] = 0;
        sys->players[1].base_isuse[10] = 1; // another player's: not the story character's
        const auto forms = ov::story_forms(story);
        check(forms == ((1u << 0) | (1u << 13)), "player 1's reached forms");
        ov::OverflowProfile empty;
        check(ov::form_unlocked(empty, "p_metalgaru", forms) && !ov::form_unlocked(empty, "p_bwargrey", forms) &&
                  !ov::form_unlocked(empty, "p_alpha", forms),
              "the story's forms open their faces");
        check(sys->players[0].base_isuse.size() == 3, "nothing written");
    }
}

void request_and_path() {
    ov::OverflowProfile p;
    p.sim_bits = 1000;
    ov::buy_plug(p, "p_agumon", 2);
    ov::buy_plug(p, "p_agumon", 0);
    p.loadouts["p_agumon"] = {"brave_core", "wisdom_chip"};
    p.records["blossom_data"] = 1;
    ov::RunRequest request;
    request.form = "p_agumon";
    ov::apply_meta(p, request);
    check(request.options.at("armor") == "brave_core" && request.options.at("chip") == "wisdom_chip", "the loadout's keys");
    check(request.options.at("plug_lab") == "5,0,5,0,0,0,0,0,0,0,0", "the Plug Lab points by UPCNT index");
    check(request.options.at("gear_open") == "drain_ram", "the records' gear");
    check(ov::parse_plug_lab(request.options.at("plug_lab"))[0] == 5 && ov::parse_plug_lab(request.options.at("plug_lab"))[2] == 5,
          "plug_lab parses back");
    check(ov::parse_plug_lab("1,2,3") == std::array<int, 11>{} && ov::parse_plug_lab("x") == std::array<int, 11>{} && ov::parse_plug_lab("") == std::array<int, 11>{},
          "a malformed plug_lab is none");
    // A test run's own options win.
    ov::RunRequest own;
    own.form = "p_agumon";
    own.options["chip"] = "speed_chip";
    own.options["plug_lab"] = "0,0,0,0,0,0,0,0,0,0,0";
    ov::apply_meta(p, own);
    check(own.options.at("chip") == "speed_chip" && own.options.at("armor") == "brave_core" && own.options.at("plug_lab") == "0,0,0,0,0,0,0,0,0,0,0",
          "the request's own options win");
    // Lane E's test key loadout=ARMOR,CHIP is the request's own loadout.
    ov::RunRequest keyed;
    keyed.form = "p_agumon";
    keyed.options["loadout"] = "-,-";
    ov::apply_meta(p, keyed);
    check(!keyed.options.contains("armor") && !keyed.options.contains("chip") && keyed.options.contains("plug_lab"),
          "loadout= keeps the profile's loadout out");
    // A form without meta: nothing added.
    ov::RunRequest plain;
    plain.form = "p_vmon";
    ov::OverflowProfile empty;
    ov::apply_meta(empty, plain);
    check(plain.options.empty(), "no meta, no options");
    // A loadout that is not allowed (an edited file) is not used.
    p.loadouts["p_vmon"] = {"cipher_core", ""};
    ov::RunRequest edited;
    edited.form = "p_vmon";
    ov::apply_meta(p, edited);
    check(!edited.options.count("armor"), "an unopened armour from an edited file is not used");
    // A practice run (the review of round DO balance: --overflow-run without --smoke-test took
    // every balance key and tier=veryhard's x 2 into the player's file): only a run the lobby
    // could start counts.
    {
        auto lobby = [](std::string form, std::map<std::string, std::string, std::less<>> options) {
            ov::RunRequest r;
            r.form = std::move(form);
            r.options = std::move(options);
            return r;
        };
        check(ov::practice_key(p, lobby("p_agumon", {{"tier", "normal"}, {"armor", "brave_core"}, {"chip", "wisdom_chip"}})).empty(),
              "the lobby's request counts (its opened loadout)");
        check(ov::practice_key(p, lobby("p_dorumon", {{"tier", "normal"}, {"armor", ""}, {"chip", ""}})).empty() &&
                  ov::practice_key(empty, lobby("p_vmon", {})).empty(),
              "an empty loadout, no options (the F1 dev start) count");
        check(ov::practice_key(p, lobby("p_agumon", {{"tier", "veryhard"}})) == "tier", "tier=veryhard is practice (no tiers before O4)");
        check(ov::practice_key(p, lobby("p_agumon", {{"plug_lab", "50,50,50,50,50,50,50,0,0,0,0"}})) == "plug_lab", "plug_lab= is practice");
        check(ov::practice_key(p, lobby("p_agumon", {{"finale_hp", "1"}})) == "finale_hp", "a balance key is practice");
        check(ov::practice_key(p, lobby("p_vmon", {{"armor", "cipher_core"}})) == "loadout", "an unopened armour is practice");
        check(ov::practice_key(p, lobby("p_metalgaru", {})) == "form", "a form the profile has not opened is practice");
        auto bot = lobby("p_agumon", {});
        bot.bot = "kite";
        check(ov::practice_key(p, bot) == "bot", "a bot run is practice");
        // MetaStore::record_run(practice): the reward as it would be, nothing kept or written.
        const fs::path dir = fs::temp_directory_path() / "dw4_overflow_practice_test";
        fs::remove_all(dir);
        fs::create_directories(dir);
        ov::MetaStore store;
        store.open(dir / "overflow.dat");
        store.mark_intro_seen();
        const std::string before = read(dir / "overflow.dat");
        ov::RunReport run;
        run.form = "p_agumon";
        run.seconds = 1500;
        run.bits = 1800;
        run.outcome = "cleared";
        run.tier = 2;
        const auto reward = store.record_run(run, 20261118, true);
        check(reward.sim_bits == 4600 && store.profile().sim_bits == 0 && store.profile().total("runs") == 0 && read(dir / "overflow.dat") == before,
              "a practice run: the reward shown (" + std::to_string(reward.sim_bits) + "), the profile and the file unchanged");
        run.tier = 0;
        const auto counted = store.record_run(run, 20261118);
        check(counted.sim_bits == 2300 && store.profile().sim_bits == 2300 && read(dir / "overflow.dat") != before, "a lobby's run counts");
        fs::remove_all(dir);
    }
    // The path rule.
    set_env("DW4_OVERFLOW_PROFILE", nullptr);
    check(ov::profile_path("C:/game", false) == fs::path("C:/game") / "saves" / "overflow.dat", "the program's saves folder");
    check(ov::profile_path("C:/game", true).empty(), "a test run writes nothing");
    set_env("DW4_OVERFLOW_PROFILE", "D:/tmp/test_overflow.dat");
    check(ov::profile_path("C:/game", true) == fs::path("D:/tmp/test_overflow.dat") && ov::profile_path("C:/game", false) == fs::path("D:/tmp/test_overflow.dat"),
          "DW4_OVERFLOW_PROFILE wins");
    set_env("DW4_OVERFLOW_PROFILE", nullptr);
    const auto day = ov::today();
    check(day > 20200101 && day < 21000101, "today");
}

// Lane D's LobbyMeta as overflow_lobby.hpp has it (feat-o1b-screens
// 545ab233), for fill_lobby_meta.
struct FormRecord {
    int runs = 0;
    double best_seconds = 0;
    int best_level = 0;
    int clears = 0;
};
struct LobbyMeta {
    bool seen_intro = false;
    int sim_bits = 0;
    int earned_total = 0;
    std::map<std::string, FormRecord, std::less<>> forms;
    std::map<std::string, std::array<int, 7>, std::less<>> plugs;
    std::array<int, 7> plug_percent{};
    std::vector<std::string> armors{"", "brave_core", "armor_board", "fire_board", "ice_board", "bolt_board", "dark_board"};
    std::vector<std::string> chips{"", "wisdom_chip", "spirit_chip", "speed_chip", "pwr_medal"};
    std::map<std::string, std::pair<std::string, std::string>, std::less<>> loadouts; // per form: {armour, chip} last chosen (8.3)
    std::vector<std::string> records;
    std::vector<std::string> locked_forms;
};

// ... and the parts of D's OverflowLobby and LobbyAction the glue uses.
struct StandLobby {
    LobbyMeta meta_;
    LobbyMeta& meta() { return meta_; }
    std::function<void()> on_intro_seen;
};
struct StandAction {
    enum class Kind { none, start_run, intro_seen, buy_plug, closed } kind = Kind::none;
    ov::RunRequest request;
    std::string form;
    int stat = 0;
};

void lobby() {
    ov::OverflowProfile p;
    LobbyMeta fresh;
    ov::fill_lobby_meta(p, fresh);
    const LobbyMeta stand_in;
    check(fresh.armors == stand_in.armors && fresh.chips == stand_in.chips, "a new profile: D's stand-in lists");
    check(fresh.locked_forms.size() == 12 && fresh.records.empty() && fresh.forms.empty() && fresh.plugs.empty(), "a new profile: 12 locked faces");
    p.seen_intro = true;
    p.sim_bits = 3000;
    p.earned_total = 7000;
    p.plugs["p_vmon"] = {1, 2, 3, 4, 5, 6, 7}; // by UPCNT index: MHP 1, MMP 2, STR 3, DEF 4, WIS 5, SPI 6, SPD 7
    p.forms["p_vmon"].runs = 4;
    p.forms["p_vmon"].best_seconds = 700;
    p.forms["p_vmon"].clears = {1, 1, 0};
    p.records["gate_keeper"] = 1;
    p.records["shogun_data"] = 1;
    p.records["blossom_data"] = 1;
    p.loadouts["p_vmon"] = {"brave_core", "drain_ram"};
    p.loadouts["p_agumon"] = {"cipher_core", ""}; // not opened (an edited file): not offered
    LobbyMeta meta;
    meta.loadouts["p_dorumon"] = {"x", "y"}; // a stale entry goes
    ov::fill_lobby_meta(p, meta);
    check(meta.loadouts.size() == 1 && meta.loadouts.at("p_vmon") == std::pair<std::string, std::string>{"brave_core", "drain_ram"},
          "the select starts at the form's last loadout (8.3, 8.5)");
    check(meta.seen_intro && meta.sim_bits == 3000 && meta.earned_total == 7000, "the head");
    check(meta.plugs.at("p_vmon") == std::array<int, 7>{3, 4, 1, 2, 5, 6, 7}, "the Plug Lab rows: Strength, Def., MaxHP, MaxMP, Wisdom, Spirit, Speed");
    check(meta.plug_percent == std::array<int, 7>{4, 5, 5, 5, 5, 5, 5}, "a step's effect by row: Strength 4 % damage, the others 5 % of the stat");
    check(meta.forms.at("p_vmon").runs == 4 && meta.forms.at("p_vmon").clears == 2 && meta.forms.at("p_vmon").best_seconds == 700, "a form");
    check(meta.records == std::vector<std::string>{"gate_keeper", "blossom_data", "shogun_data"}, "done records");
    check(meta.armors == stand_in.armors && meta.chips.size() == stand_in.chips.size() + 1 && meta.chips.back() == "drain_ram" && meta.chips[0].empty(),
          "the records' gear the run can equip in the lists (the Drain Ram), not the rest");
    check(std::find(meta.locked_forms.begin(), meta.locked_forms.end(), "p_weregaru") == meta.locked_forms.end() &&
              std::find(meta.locked_forms.begin(), meta.locked_forms.end(), "p_hekabut") != meta.locked_forms.end(),
          "Veemon's 10:00 opens WereGarurumon");
    // The process-wide store: the screen's buy row and a started run (memory only).
    ov::meta().open({});
    auto profile = ov::meta().profile();
    profile.sim_bits = 1000;
    ov::meta().replace(profile);
    check(ov::buy_plug_row("p_agumon", 0) == ov::BuyResult::bought && ov::meta().profile().plug_steps("p_agumon", 2) == 1, "row 0 is Strength");
    check(ov::buy_plug_row("p_agumon", 2) == ov::BuyResult::bought && ov::meta().profile().plug_steps("p_agumon", 0) == 1, "row 2 is MaxHP");
    check(ov::buy_plug_row("p_agumon", 7) == ov::BuyResult::bad_stat, "no row 7");
    ov::RunRequest start;
    start.form = "p_girumon";
    start.options["armor"] = "fire_board";
    start.options["chip"] = "pwr_medal";
    start.options["tier"] = "normal";
    ov::remember_start(start);
    check(ov::meta().profile().loadout("p_girumon") == ov::Loadout{"fire_board", "pwr_medal"} && ov::meta().profile().last_form == "p_girumon",
          "a started run keeps its loadout and choice");
    start.options["chip"] = "drain_ram";
    ov::remember_start(start);
    check(ov::meta().profile().loadout("p_girumon").chip == "pwr_medal", "an unopened chip is not kept");

    // The merge's glue on stand-ins of D's OverflowLobby and LobbyAction (a file this time).
    Folder folder;
    const fs::path file = folder.root / "overflow.dat";
    ov::meta().open(file);
    StandLobby lobby;
    ov::connect_lobby(lobby);
    check(!lobby.meta().seen_intro && lobby.meta().sim_bits == 0 && lobby.on_intro_seen, "connected");
    lobby.on_intro_seen();
    check(lobby.meta().seen_intro && ov::meta().profile().seen_intro && fs::exists(file), "the first meeting is written");
    auto with_bits = ov::meta().profile();
    with_bits.sim_bits = 250;
    ov::meta().replace(with_bits);
    StandAction buy;
    buy.kind = StandAction::Kind::buy_plug;
    buy.form = "p_dorumon";
    buy.stat = 1; // Def.
    check(ov::lobby_action(lobby, buy) == ov::BuyResult::bought && lobby.meta().sim_bits == 150 && lobby.meta().plugs.at("p_dorumon")[1] == 1,
          "buy_plug: the row bought, the lobby's meta filled again");
    check(ov::lobby_action(lobby, buy) == ov::BuyResult::not_enough && lobby.meta().sim_bits == 150, "not enough for step 2 (200)");
    StandAction run;
    run.kind = StandAction::Kind::start_run;
    run.request.form = "p_dorumon";
    run.request.options["armor"] = "ice_board";
    run.request.options["chip"] = "speed_chip";
    ov::lobby_action(lobby, run);
    ov::MetaStore back;
    back.open(file);
    check(back.profile().loadout("p_dorumon") == ov::Loadout{"ice_board", "speed_chip"} && back.profile().plug_steps("p_dorumon", 3) == 1 &&
              back.profile().last_form == "p_dorumon",
          "start_run: the loadout and choice are in the file");
    ov::meta().open({});
}

} // namespace

// The file is there but locked (another program, a second instance): the
// session reads what it can and never writes; the file and its .bak stay.
// The review's case (scratchpad p6): a later version's file with a known
// line in its own shape; three sessions of this version, each one run. Every
// run's Sim Bits stay (no "damaged", no restore from the .bak).
void later_file_sessions() {
    Folder folder;
    const fs::path file = folder.root / "overflow.dat";
    auto damaged = file;
    damaged += ".damaged";
    write(file, "DW4OVERFLOW 2\nseen_intro 1\nsim_bits 5000\nrecord gate_keeper 20261101 hard\nend\n");
    for (int session = 1; session <= 3; ++session) {
        ov::MetaStore s;
        s.open(file);
        check(s.source() == ov::LoadSource::file && s.load_note().empty(), "session " + std::to_string(session) + ": the file reads as it is");
        check(s.profile().sim_bits == 5000 + 52 * (session - 1), "session " + std::to_string(session) + ": the earlier runs' Sim Bits are there");
        ov::RunReport report;
        report.form = "p_agumon";
        report.seconds = 30.0;
        report.bits = 52;
        report.outcome = "retired";
        s.record_run(report, 20261107);
        check(s.last_error().empty() && s.profile().sim_bits == 5000 + 52 * session, "session " + std::to_string(session) + ": the run is written");
    }
    check(!fs::exists(damaged), "no session took the file for damaged");
    check(read(file).find("\nkeep 2 record gate_keeper 20261101 hard\n") != std::string::npos, "the later version's line is still there");
}

void locked_file() {
#ifdef _WIN32
    Folder folder;
    const fs::path file = folder.root / "overflow.dat";
    auto bak = file;
    bak += ".bak";
    {
        ov::MetaStore first;
        first.open(file);
        auto p = first.profile();
        p.sim_bits = 50000;
        p.seen_intro = true;
        check(first.replace(p), "the profile written");
        p.sim_bits = 60000;
        check(first.replace(p), "and again (a .bak)");
    }
    const std::string before = read(file), backup_before = read(bak);
    HANDLE lock = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    check(lock != INVALID_HANDLE_VALUE, "the file is locked (no sharing)");
    {
        ov::MetaStore s;
        s.open(file);
        check(s.read_only() && !s.load_note().empty(), "a locked file: read only, and the log says so");
        check(s.source() == ov::LoadSource::backup && s.profile().sim_bits == 50000, "... the .bak's data meanwhile");
        check(s.buy_plug("p_agumon", 2) == ov::BuyResult::bought && !s.last_error().empty(), "a purchase stays in memory, the error is told");
        check(s.save_problem().find("in use") != std::string::npos, "the screens' line");
        check(!s.retry_locked() && s.read_only(), "a session with an unsaved change stays read only (a load would drop it)");
    }
    {
        // Locked at the start, let go before the dialog opens: read again.
        ov::MetaStore s;
        s.open(file);
        check(s.read_only() && !s.retry_locked(), "still locked: still read only");
        CloseHandle(lock);
        check(s.retry_locked() && !s.read_only() && s.source() == ov::LoadSource::file && s.profile().sim_bits == 60000 && s.save_problem().empty(),
              "unlocked: the file is read again, the session saves");
        lock = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        check(lock != INVALID_HANDLE_VALUE, "locked again");
    }
    CloseHandle(lock);
    check(read(file) == before && read(bak) == backup_before, "the locked file and its .bak are untouched");
    // Both locked: a new profile in memory, still never written.
    lock = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE lock_bak = CreateFileW(bak.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    {
        ov::MetaStore s;
        s.open(file);
        check(s.read_only() && s.profile().sim_bits == 0, "both locked: read only, a profile in memory");
        check(!s.mark_intro_seen() && !s.last_error().empty() && !s.save_problem().empty(), "... a write is refused and said");
        ov::RunReport report;
        report.bits = 900;
        s.record_run(report, 20261106);
        check(s.profile().sim_bits == 900, "... the run counts in memory");
    }
    CloseHandle(lock);
    CloseHandle(lock_bak);
    check(read(file) == before && read(bak) == backup_before, "both untouched");
    // The .bak locked while the file is damaged: a write would replace both.
    write(file, "garbage");
    lock_bak = CreateFileW(bak.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    {
        ov::MetaStore s;
        s.open(file);
        check(s.read_only() && !s.save(), "a damaged file and a locked .bak: read only");
    }
    CloseHandle(lock_bak);
    check(read(file) == "garbage" && read(bak) == backup_before, "the .bak is untouched");
    {
        ov::MetaStore s;
        s.open(file);
        check(!s.read_only() && s.source() == ov::LoadSource::backup && s.profile().sim_bits == 50000, "unlocked: the .bak as usual");
    }
    // A folder in the file's place is not a locked file (a failed write, as before).
    ov::MetaStore folder_store;
    folder_store.open(folder.root);
    check(!folder_store.read_only(), "a folder is no locked file");
#endif
}

int main() {
    try {
        format();
        damaged_text();
        store();
        later_file_sessions();
        locked_file();
        plug_lab();
        defeat_bits();
        economy_pacing();
        records_and_bits();
        loadouts();
        forms();
        request_and_path();
        lobby();
    } catch (const std::exception& error) {
        std::cerr << "overflow_profile_tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "overflow_profile_tests: " << checks << " checks passed\n";
    return 0;
}
