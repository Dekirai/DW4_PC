// The online achievements of an account with up to four characters (release 0.4.0): every report names its character, what
// one left unsent goes out as its own while another one is played, in-game times go by the number and not by the UNIQUE,
// and the counter of the two special Numemon.
#include "online_achievements_fakes.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>

namespace {
using namespace dw4::test;
constexpr std::int64_t kKim = 9000000001, kLee = 9000000002;

struct Folder {
    std::filesystem::path path = std::filesystem::temp_directory_path() / ("dw4_online_ach_boxes_" + std::to_string(std::rand()));
    std::filesystem::path file() const { return path / "achievements.dat"; }
    std::string pending() const {
        std::ifstream in(path / "achievements.dat.pending", std::ios::binary);
        return {std::istreambuf_iterator<char>(in), {}};
    }
    ~Folder() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

OnlineAchievementConfig playing(const Folder& folder, int box, std::int64_t character) {
    OnlineAchievementConfig config;
    config.room_interval = 0;
    config.owner_hint = true;
    config.box = box;
    config.character = character;
    config.profile_file = folder.file();
    return config;
}

PortEvent kill(int record, const char* model = "e_nume") { return {Kind::enemy_defeated, 0, record, 0, model}; }

// The unlock and counter reports carry the played character; an unsent unlock keeps the one that did it.
void reports_name_their_character() {
    const Folder folder;
    {
        Harness h(playing(folder, 1, kKim));
        const auto step = room_step(0, true);
        h.sync->observe(step, {}, AchievementGate::open, false, 1, 0);
        const auto posts = h.take("/achievements/unlock");
        check(!posts.empty() && body(posts[0])["character"].i64() == kKim, "an unlock's character: " + (posts.empty() ? "" : posts[0].request.body));
        h.sync->flush(1, 0.05); // (no answer)
        check(folder.pending().find(" " + std::to_string(kKim) + "\n") != std::string::npos, "the line keeps it: " + folder.pending());
    }
    Harness h(playing(folder, 2, kLee));
    h.sync->pass(0);
    const auto posts = h.take("/achievements/unlock");
    check(!posts.empty() && body(posts[0])["character"].i64() == kKim, "sent as Kim's while Lee is played");
    // One whose character is gone is final.
    for (const auto& p : posts) h.reply(p.id, 409, R"({"code":"character_replaced"})");
    h.sync->flush(1, 1.0);
    check(h.sync->pending().empty() && folder.pending().empty(), "and dropped when that one is gone");
}

// Two Ultimate visits before the batch goes out. Each boss and the matching
// total stay on the original list, even after changing boxes and restarting.
void ultimate_batches(bool switch_box) {
    const Folder folder;
    const auto kim = playing(folder, 1, kKim);
    const auto lee = playing(folder, 2, kLee);
    {
        Harness h(kim);
        auto step = room_step(1, false);
        step.difficulty = 3;
        step.stage = "stagbs06";
        const PortEvent daemon[] = {{Kind::boss_defeated, -1, 3, 0, "devl3"}};
        for (const bool random : {true, false}) {
            ++step.stage_serial;
            h.sync->observe(step, daemon, AchievementGate::open, random, 1, 1);
        }
        check(h.sync->save(), "the two victories saved");
    }
    if (switch_box) {
        Harness moved(lee);
        check(moved.sync->old_stats().size() == 2 && moved.sync->save(), "the two previous batches are separate");
    }
    Harness h(switch_box ? lee : kim);
    h.sync->pass(0);
    h.sync->pass(61);
    for (const bool random : {false, true}) {
        const auto batch = h.take("/stats");
        check(batch.size() == 1, "one batch for each list");
        const auto payload = body(batch.front());
        check(payload["character"].i64() == kKim && payload["context"]["difficulty"].i64() == 3 &&
                  payload["context"]["randomizer"].flag() == random, "original character and rules");
        check(payload["deltas"]["ultimate_bosses"].i64() == 1 && payload["deltas"]["bosses_defeated"].i64() == 1 &&
                  !payload["deltas"].find("online_random_ultimate"), "each Ultimate boss counts once");
        h.reply(batch.front().id, 200, R"({"totals":{},"unlocked":[]})");
        h.sync->pass(random ? 63 : 62);
    }
    h.sync->pass(130);
    check(h.take("/stats").empty(), "both lists acknowledged");
}

// A normal guest visits a randomizer world, then a normal world before the
// first answer. Both lists can earn the same event. Only one request fits.
void mixed_world_retries() {
    const Folder folder;
    auto config = playing(folder, 1, kKim);
    config.max_in_flight = 1;
    {
        Harness h(config);
        const auto step = room_step(1, false);
        h.sync->observe(step, {}, AchievementGate::open, true, 1, 0);
        auto posts = h.take("/achievements/unlock");
        check(posts.size() == 1 && body(posts[0])["code"].str() == "online_join" && body(posts[0])["context"]["randomizer"].flag() == true,
              "a normal guest earns the host's randomizer list");
        h.sync->observe(step, {}, AchievementGate::open, false, 2, 1);
        check(h.take("/achievements/unlock").empty() && h.sync->pending().size() == 1, "the normal event waits for a slot");
        h.reply(posts[0].id, 503, "");
        h.sync->pass(2);
        posts = h.take("/achievements/unlock");
        check(posts.size() == 1 && body(posts[0])["code"].str() == "online_join" && body(posts[0])["context"]["randomizer"].flag() == false,
              "the normal event goes out on its own list");
        h.reply(posts[0].id, 200, R"({"code":"online_join","ruleset":"standard","newlyUnlocked":true})");
        h.sync->pass(11);
        check(h.take("/achievements/unlock").empty(), "retry delay kept");
        h.sync->set_cheats(false, true);
        h.sync->pass(12);
        posts = h.take("/achievements/unlock");
        check(posts.size() == 1 && body(posts[0])["context"]["randomizer"].flag() == true &&
                  body(posts[0])["context"]["rebalanced"].flag() == true && !h.sync->report_context().randomizer,
              "the retry keeps its list while the rest of the context stays live");
        check(h.sync->save(), "save with the retry still in flight");
    }
    Harness rejoined(playing(folder, 2, kLee));
    rejoined.sync->pass(0);
    const auto posts = rejoined.take("/achievements/unlock");
    check(posts.size() == 1 && body(posts[0])["character"].i64() == kKim && body(posts[0])["context"]["randomizer"].flag() == true &&
              body(posts[0])["evidence"]["stage"].str() == "stag0101",
          "another normal character reconnects and delivers the guest's original randomizer event");
}

// A 0.4.0 line has a character but no list. A newly queued report can also
// belong to a character without a number yet. Neither borrows the next run.
void pending_lists() {
    const Folder folder;
    std::filesystem::create_directories(folder.path);
    std::ofstream(folder.path / "achievements.dat.pending", std::ios::binary)
        << "DW4PENDING 1\nunlock boss_first -1 -1 stag0101 " << kKim << "\n";
    {
        auto config = playing(folder, 1, 0);
        config.max_in_flight = 0;
        Harness h(config);
        h.sync->observe(room_step(1, false), {}, AchievementGate::open, true, 1, 0);
        check(h.sync->pending().size() == 2 && h.sync->save(), "save an old numbered event and an unnumbered randomizer event");
    }
    auto config = playing(folder, 2, kLee);
    config.randomizer = true;
    Harness h(config);
    check(h.sync->report_context().randomizer, "the new character is a randomizer even before the first live tick");
    h.sync->pass(0);
    const auto posts = h.take("/achievements/unlock");
    check(posts.size() == 2 && body(posts[0])["character"].i64() == kKim && body(posts[0])["context"]["randomizer"].flag() == false,
          "0.4.0's numbered event stays standard");
    check(body(posts[1])["character"].is_null() && body(posts[1])["context"]["randomizer"].flag() == true,
          "the unnumbered event stays on its randomizer list");
}

// Counters stay cumulative across worlds. The server sees the live list
// when each batch is sent, independently of any unlock still in flight.
void mixed_world_counters() {
    OnlineAchievementConfig config;
    config.room_interval = 0;
    config.stats_interval = 1;
    Harness h(config);
    h.sync->pass(0);
    const auto step = room_step(0, false);
    h.sync->observe(step, std::vector{kill(1)}, AchievementGate::open, true, 1, 1);
    h.sync->pass(1);
    auto posts = h.take("/stats");
    check(posts.size() == 1 && body(posts[0])["context"]["randomizer"].flag() == true &&
              body(posts[0])["deltas"]["enemies_defeated"].i64() == 1, "guest counters in a randomizer world");
    h.reply(posts[0].id, 200, R"({"totals":{},"unlocked":[]})");
    h.sync->observe(step, std::vector{kill(2)}, AchievementGate::open, false, 2, 2);
    h.sync->pass(2);
    posts = h.take("/stats");
    check(posts.size() == 1 && body(posts[0])["context"]["randomizer"].flag() == false &&
              body(posts[0])["deltas"]["enemies_defeated"].i64() == 1 && h.sync->tracker().profile().stat("kills") == 2,
          "the standard world reports only the new kill against the same account total");
}

// 0.3.2's file: four fields, box 1's; its unsent counters too.
void files_of_030() {
    const Folder folder;
    std::filesystem::create_directories(folder.path);
    std::ofstream(folder.file(), std::ios::binary) << "DW4PROFILE 1\nstat kills 50\nstat sent.enemies_defeated 40\nchar 500 6000 0 1 0 0 0\nend\n";
    std::ofstream(folder.path / "achievements.dat.pending", std::ios::binary) << "DW4PENDING 1\nunlock boss_first -1 -1 stag0101\n";
    {
        Harness h(playing(folder, 2, kLee));
        check(h.sync->pending().size() == 1 && h.sync->old_stats().size() == 1, "an unlock and a batch");
        h.sync->pass(0);
        const auto unlocks = h.take("/achievements/unlock");
        const auto stats = h.take("/stats");
        check(unlocks.size() == 1 && body(unlocks[0])["character"].is_null(), "no number: the server takes box 1's");
        check(stats.size() == 1 && body(stats[0])["character"].is_null() && body(stats[0])["deltas"]["enemies_defeated"].i64() == 10, "its ten kills");
        // Unanswered: both wait in the file, and nothing of them counts as Lee's.
        h.sync->observe(room_step(0, true), std::vector{kill(1)}, AchievementGate::open, false, 1, 1);
        h.sync->flush(1, 0.05);
        check(folder.pending().find("stats 0 enemies_defeated=10\n") != std::string::npos, folder.pending());
    }
    Harness h(playing(folder, 1, kKim));
    check(h.sync->old_stats().size() == 2 && h.sync->old_stats()[1].character == kLee && h.sync->old_stats()[1].deltas.at("enemies_defeated") == 1,
          "Lee's one kill is Lee's");
    h.sync->pass(0);
    auto stats = h.take("/stats");
    check(stats.size() == 1, "one batch at a time");
    h.reply(stats[0].id, 0, "");
    h.sync->pass(1);
    h.sync->pass(5);
    check(h.take("/stats").empty(), "a lost answer waits");
    h.sync->pass(12);
    stats = h.take("/stats");
    check(stats.size() == 1 && body(stats[0])["deltas"]["enemies_defeated"].i64() == 10, "and goes again");
    h.reply(stats[0].id, 200, R"({"totals":{},"unlocked":[]})");
    h.sync->pass(13);
    stats = h.take("/stats");
    check(stats.size() == 1 && body(stats[0])["character"].i64() == kLee, "then the next one's");
    h.reply(stats[0].id, 400, R"({"code":"stats_implausible"})");
    h.sync->pass(14);
    check(h.sync->old_stats().empty() && h.take("/stats").empty(), "a refused batch is dropped");
}

// 0.3.2's unsent counters stay in the ordinary batch when box 1 itself is played on.
void box_one_goes_on() {
    const Folder folder;
    std::filesystem::create_directories(folder.path);
    std::ofstream(folder.file(), std::ios::binary) << "DW4PROFILE 1\nstat kills 50\nstat sent.enemies_defeated 40\nend\n";
    Harness h(playing(folder, 1, kKim));
    check(h.sync->old_stats().empty(), "box 1's");
    h.sync->pass(0);
    h.sync->pass(60);
    const auto stats = h.take("/stats");
    check(stats.size() == 1 && body(stats[0])["character"].i64() == kKim && body(stats[0])["deltas"]["enemies_defeated"].i64() == 10, "ten kills");
}

// Two characters with the same UNIQUE have their own in-game times; the old entry by UNIQUE is box 1's.
void resume_saved_clock() {
    const Folder folder;
    std::filesystem::create_directories(folder.path);
    std::ofstream(folder.file(), std::ios::binary)
        << "DW4PROFILE 1\nonline_char " << kKim << " 6000 1 1 0 0 0\nonline_char " << kLee << " 12 0 0 1 0 0\nend\n";
    auto kim = playing(folder, 1, kKim);
    kim.saved_play_seconds = 1001;
    Harness h(kim);
    const auto& clocks = h.sync->tracker().profile().numbered;
    check(clocks.at(kKim).play_frames == 60000 && clocks.at(kLee).play_frames == 12, "resume from a newer save only on the active box");
    kim.saved_play_seconds = 1;
    Harness newer(kim);
    check(newer.sync->tracker().profile().numbered.at(kKim).play_frames == 6000, "a stale save cannot shorten the local clock");
    auto lee = playing(folder, 2, kLee);
    lee.saved_play_seconds = 1001;
    Harness other(lee);
    const auto& second = other.sync->tracker().profile().numbered.at(kLee);
    check(!second.from_start && second.assisted, "saved play time alone cannot make a run eligible");
}

void in_game_times() {
    const Folder folder;
    std::filesystem::create_directories(folder.path);
    std::ofstream(folder.file(), std::ios::binary) << "DW4PROFILE 1\nchar 500 6000 0 1 0 0 0\nend\n";
    const PortEvent clear[] = {{Kind::story_flag, -1, 406, 1, {}}};
    const auto time_of = [&](Harness& h) -> std::optional<std::int64_t> {
        for (const auto& p : h.sent)
            if (const auto b = body(p); b["code"].str() == "clear_normal") return b["evidence"]["igtMs"].i64();
        for (const auto& p : h.sync->pending())
            if (p.code == "clear_normal") return p.evidence.igt_ms;
        return std::nullopt;
    };
    {
        // Lee begins a new game in box 2 and has Kim's UNIQUE.
        Harness h(playing(folder, 2, kLee));
        auto step = room_step(0, true);
        for (int i = 0; i < 599; ++i) h.sync->observe(step, {}, AchievementGate::open, false, 1, 0);
        h.sent.clear();
        h.sync->observe(step, clear, AchievementGate::open, false, 2, 0);
        check(time_of(h) == std::int64_t(600) * 1001 / 60, "Lee's own 600 fields");
        const auto& profile = h.sync->tracker().profile();
        check(profile.characters.at(500).play_frames == 6000 && profile.numbered.at(kLee).play_frames == 600, "Kim's entry is untouched");
        h.sync->flush(3, 0.0);
    }
    {
        Harness h(playing(folder, 1, kKim));
        auto step = room_step(0, true);
        step.players[0].level = 30;
        h.sync->observe(step, {}, AchievementGate::open, false, 1, 0);
        const auto& profile = h.sync->tracker().profile();
        check(profile.numbered.at(kKim).play_frames == 6001 && profile.numbered.at(kKim).from_start && !profile.characters.contains(500),
              "Kim goes on from the old entry");
        // A partner in the instance is no character of this machine, and a local defeat counts for the number.
        const PortEvent fell[] = {{Kind::player_defeated, 0, 0, 0, {}}};
        h.sync->observe(step, fell, AchievementGate::open, false, 1, 0);
        check(h.sync->tracker().profile().numbered.at(kKim).defeats == 1 && h.sync->tracker().profile().characters.empty(), "a defeat too");
        h.sync->flush(3, 0.0);
    }
    // Box 1's next character begins with the same UNIQUE again.
    Harness h(playing(folder, 1, 77));
    h.sync->observe(room_step(0, true), {}, AchievementGate::open, false, 1, 0);
    check(h.sync->tracker().profile().numbered.at(77).play_frames == 1, "a new one starts at nothing");
}

// 0.3.2 was played in between: it knows no numbers and began an entry by the UNIQUE again, in the middle of the story.
void in_between_032() {
    const auto after = [](const std::string& entry) {
        const Folder folder;
        std::filesystem::create_directories(folder.path);
        std::ofstream(folder.file(), std::ios::binary) << "DW4PROFILE 1\nonline_char " << kKim << " 6000 1 1 0 0 0\n" << entry << "\nend\n";
        Harness h(playing(folder, 1, kKim));
        auto step = room_step(0, true);
        step.players[0].level = 30;
        for (int i = 0; i < 2; ++i) h.sync->observe(step, {}, AchievementGate::open, false, 1, 0);
        return h.sync->tracker().profile();
    };
    auto profile = after("char 500 3000 2 0 0 1 1");
    const auto& kim = profile.numbered.at(kKim);
    check(kim.play_frames == 9002 && kim.defeats == 3 && kim.from_start && !kim.assisted && kim.coop_very_hard && kim.beyond_rookie && profile.characters.empty(),
          "the time and the defeats in between count: " + std::to_string(kim.play_frames));
    check(after("char 500 3000 0 0 1 0 0").numbered.at(kKim).assisted, "so do cheats");
    // One from its start is the character before this one, with the same UNIQUE.
    profile = after("char 500 3000 2 1 0 0 0");
    check(profile.numbered.at(kKim).play_frames == 6002 && profile.characters.at(500).play_frames == 3000, "another character's stays its own");
}

// ... and sent the Numemon without the special ones among them: the server refuses a batch with more special ones than Numemon.
void special_numemon_after_032() {
    const Folder folder;
    std::filesystem::create_directories(folder.path);
    std::ofstream(folder.file(), std::ios::binary) << "DW4PROFILE 1\nstat kills 50\nstat numemon_kills 7\nstat special_numemon_kills 3\n"
                                                      "stat sent.enemies_defeated 40\nstat sent.numemon_defeated 6\nend\n";
    auto config = playing(folder, 1, kKim);
    config.stats_interval = 60;
    Harness h(config);
    h.sync->pass(0);
    h.sync->pass(60);
    const auto stats = h.take("/stats");
    const auto d = body(stats.at(0))["deltas"];
    check(d["enemies_defeated"].i64() == 10 && d["numemon_defeated"].i64() == 1 && d["special_numemon_defeated"].i64() == 1, "at most the batch's Numemon: " + stats[0].request.body);
    h.reply(stats[0].id, 200, R"({"totals":{},"unlocked":[]})");
    h.sync->pass(61);
    h.sync->pass(121);
    check(h.take("/stats").empty(), "the rest is not owed");
}

// When the older game sent all Numemon, its special kills must not be attributed to the next box.
void ordinary_after_032() {
    const Folder folder;
    std::filesystem::create_directories(folder.path);
    std::ofstream(folder.file(), std::ios::binary) << "DW4PROFILE 1\nstat numemon_kills 7\nstat special_numemon_kills 3\n"
                                                      "stat sent.numemon_defeated 7\nstat sent.special_numemon_defeated 1\nend\n";
    auto config = playing(folder, 2, kLee);
    config.stats_interval = 60;
    Harness h(config);
    check(h.sync->old_stats().empty(), "no empty batch for the previous character");
    h.sync->pass(0);
    h.sync->observe(room_step(0, true), std::vector{kill(3)}, AchievementGate::open, false, 1, 1);
    h.sync->pass(60);
    const auto stats = h.take("/stats");
    const auto d = body(stats.at(0))["deltas"];
    check(d["numemon_defeated"].i64() == 1 && !d.find("special_numemon_defeated"), "an ordinary kill stays ordinary after switching boxes");
}

// The enemy records 636 and 637: Numemon like the others, and counted once more beside them, in the same batch.
void special_numemon() {
    const Folder folder;
    auto config = playing(folder, 1, kKim);
    config.stats_interval = 60;
    Harness h(config);
    h.sync->pass(0);
    h.sync->observe(room_step(0, true), std::vector{kill(1), kill(636), kill(637), kill(637), kill(636, "e_goburi")}, AchievementGate::open, false, 1, 1);
    h.sync->observe(room_step(0, true), std::vector{PortEvent{Kind::enemy_defeated, 1, 636, 0, "e_nume"}}, AchievementGate::open, false, 1, 1);
    h.sync->pass(60);
    auto stats = h.take("/stats");
    check(stats.size() == 1, "one batch");
    auto d = body(stats[0])["deltas"];
    check(d["numemon_defeated"].i64() == 4 && d["special_numemon_defeated"].i64() == 3 && d["enemies_defeated"].i64() == 5, stats[0].request.body);
    check(h.sync->tracker().profile().stat("numemon_kills") == 4, "the shown counter is all of them");
    // Over a lost answer both grow together.
    h.reply(stats[0].id, 0, "");
    h.sync->pass(61);
    h.sync->observe(room_step(0, true), std::vector{kill(637), kill(2)}, AchievementGate::open, false, 1, 62);
    h.sync->pass(121);
    stats = h.take("/stats");
    d = body(stats.at(0))["deltas"];
    check(d["numemon_defeated"].i64() == 6 && d["special_numemon_defeated"].i64() == 4, "again: " + stats[0].request.body);
    h.reply(stats[0].id, 200, R"({"totals":{},"unlocked":[]})");
    h.sync->pass(122);
    // Only ordinary ones: no special key at all.
    h.sync->observe(room_step(0, true), std::vector{kill(3)}, AchievementGate::open, false, 1, 123);
    h.sync->pass(182);
    stats = h.take("/stats");
    d = body(stats.at(0))["deltas"];
    check(d["numemon_defeated"].i64() == 1 && !d.find("special_numemon_defeated"), "an ordinary one: " + stats[0].request.body);
}
} // namespace

int main() {
    try {
        reports_name_their_character();
        ultimate_batches(false);
        ultimate_batches(true);
        mixed_world_retries();
        pending_lists();
        mixed_world_counters();
        files_of_030();
        box_one_goes_on();
        resume_saved_clock();
        in_game_times();
        special_numemon();
        in_between_032();
        special_numemon_after_032();
        ordinary_after_032();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
