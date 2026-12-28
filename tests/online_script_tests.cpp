// The online test driver's script language (src/game/online_script.hpp): steps,
// "until" groups joined by "or", "fail" conditions, log lines, unknown names;
// and that every script of the folders given as arguments loads (its actions
// and conditions are known to the driver): tests/online_scripts, the folder
// of the online server's test scenarios.
#include "online_script.hpp"

#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using dw4::game::OnlineScript;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

std::filesystem::path write_script(const std::string& name, const std::string& text) {
    const auto path = std::filesystem::temp_directory_path() / ("dw4_online_script_" + name + ".script");
    std::ofstream(path) << text;
    return path;
}

void parse_steps() {
    const auto path = write_script("steps", "# a comment line\n"
                                            "campaign until stage=stagml11,control\n"
                                            "\n"
                                            "idle until epoch>=1700000000.5   # trailing comment\n"
                                            "wander 440 20 40 until present=2,apart>200 or sealed>=600,present<=1 fail stagechange,asked\n"
                                            "log a said no until or fail\n"
                                            "mat matz02 yes 2 until onmat:matz02>=2\n"
                                            "hold B+X+START 240 fail stagechange\n"
                                            "errand talk:n_digilfm#1 until flag:409=1 # a model's #N is no comment\n"
                                            "chat /w bob  hi until or fail \n"
                                            "party invite kim\n"
                                            "idle until follow=offer fail follow=none,frames>=9\n"
                                            "party cancelfollow\n"
                                            "fight 440 20 60 ranged until frames>=600 fail dead\n");
    OnlineScript script;
    std::string error;
    check(script.load(path, error), "the script loads: " + error);
    const auto& steps = script.steps();
    check(steps.size() == 12, "twelve steps (comments and empty lines skipped)");
    check(steps[11].action == "fight" && steps[11].args.size() == 4 && steps[11].args[3] == "ranged",
          "the ranged fight keeps the target and the optional shooting mode");
    check(steps[0].action == "campaign" && steps[0].line == 2, "line numbers count every line");
    check(steps[0].until.size() == 1 && steps[0].until[0].size() == 2, "one group of two conditions");
    check(steps[0].until[0][0].key == "stage" && steps[0].until[0][0].op == "=" && steps[0].until[0][0].text == "stagml11", "stage=NAME");
    check(steps[0].until[0][1].key == "control" && steps[0].until[0][1].op.empty(), "a condition without a value");
    check(steps[1].until[0][0].op == ">=" && steps[1].until[0][0].value == 1700000000.5, "epoch>=S with a fraction");
    const auto& w = steps[2];
    check(w.args.size() == 3 && w.args[0] == "440" && w.args[2] == "40", "action arguments before until");
    check(w.until.size() == 2, "two groups joined by or");
    check(w.until[0][1].key == "apart" && w.until[0][1].op == ">" && w.until[0][1].value == 200, "apart>D");
    check(w.until[1][1].key == "present" && w.until[1][1].op == "<=" && w.until[1][1].value == 1, "present<=N");
    check(w.fail.size() == 2 && w.fail[0].key == "stagechange" && w.fail[1].key == "asked", "fail conditions after until");
    check(steps[3].action == "log" && steps[3].args.size() == 1 && steps[3].args[0] == "a said no until or fail" && steps[3].until.empty(),
          "a log line keeps its text, keywords included");
    check(steps[4].args.size() == 3 && steps[4].until[0][0].key == "onmat:matz02" && steps[4].until[0][0].value == 2, "onmat:NAME>=N");
    check(steps[5].until.empty() && steps[5].fail.size() == 1, "fail without until");
    check(steps[6].action == "errand" && steps[6].args.size() == 1 && steps[6].args[0] == "talk:n_digilfm#1",
          "'#' inside a word is part of it (a model's index)");
    check(steps[6].until.size() == 1 && steps[6].until[0].size() == 1 && steps[6].until[0][0].key == "flag:409", "a comment after a blank");
    check(steps[7].action == "chat" && steps[7].args.size() == 1 && steps[7].args[0] == "/w bob  hi until or fail" && steps[7].until.empty(),
          "a chat line keeps its text as typed, keywords included");
    check(steps[8].action == "party" && steps[8].args == std::vector<std::string>{"invite", "kim"}, "party OP NAME (release 0.2.6)");
    check(steps[9].until[0][0].key == "follow" && steps[9].until[0][0].text == "offer" && steps[9].fail.size() == 2 &&
              steps[10].args == std::vector<std::string>{"cancelfollow"},
          "follow=NAME and the follow steps (protocol 58)");
}

void unknown_names() {
    OnlineScript a, b, c;
    std::string error;
    check(!a.load(write_script("bad_action", "idle\njump until frames>=2\n"), error) && error.find("unknown action jump") != std::string::npos,
          "an unknown action fails the load: " + error);
    check(!a.active(), "a failed load leaves no steps");
    error.clear();
    check(!b.load(write_script("bad_condition", "idle until frame>=2\n"), error) && error.find("unknown condition frame") != std::string::npos,
          "an unknown condition fails the load: " + error);
    error.clear();
    check(!c.load(write_script("empty", "# nothing\n\n"), error) && error.find("no steps") != std::string::npos, "an empty script fails");
    check(OnlineScript::known_condition("onme:matz00") && !OnlineScript::known_condition("onmat:"), "mat conditions need a mat name");
    check(OnlineScript::known_condition("roomflag:505") && !OnlineScript::known_condition("roomflag:") &&
              !OnlineScript::known_condition("roomflag:5x"),
          "a room story flag condition needs a flag number");
    check(OnlineScript::known_condition("members"), "the members condition (round I1b: INSTANCE_INFO's members)");
    check(OnlineScript::known_condition("window") && OnlineScript::known_condition("menu"),
          "the shared window's condition beside the own window's (a hub stage's START opens the shared one)");
    check(OnlineScript::known_action("loot") && OnlineScript::known_condition("found") && OnlineScript::known_condition("xdata"),
          "0.3.0: picking up drops, the conditions for finds and X-Data");
    // Round 60: "shot NAME" (a file name of A-Z a-z 0-9 _) and the ghosts condition.
    OnlineScript d, e, f;
    error.clear();
    check(d.load(write_script("shot", "shot a_lobby_1\nidle until ghosts>=2 or ghosts<=0\n"), error) && d.steps().size() == 2 &&
              d.steps()[0].args == std::vector<std::string>{"a_lobby_1"},
          "a shot step and the ghosts condition load: " + error);
    error.clear();
    check(!e.load(write_script("shot_unnamed", "shot\n"), error) && error.find("shot needs a name") != std::string::npos, "a shot needs a name");
    error.clear();
    check(!f.load(write_script("shot_path", "shot ../x\n"), error), "a shot name is no path");
    // Round I1b: the loading screen's wall-clock wait and the mat hook.
    OnlineScript g;
    error.clear();
    check(g.load(write_script("go_waits", "idle until goback=1 fail stage=dng204b1\nidle until waited>=22\ntesthook mat matz02 until frames>=30\ngoback\n"),
                 error) &&
              g.steps().size() == 4 && g.steps()[2].args == std::vector<std::string>{"mat", "matz02"},
          "waited and testhook mat load: " + error);
    // f1 ROW CHOICE (FA2): the menu's two rows with their choices, nothing else.
    OnlineScript h, i, j;
    error.clear();
    check(h.load(write_script("f1", "f1 loading original\nf1 loading fast\nf1 preset original\nf1 preset modernized\n"), error) &&
              h.steps().size() == 4 && h.steps()[3].args == std::vector<std::string>{"preset", "modernized"},
          "the F1 steps load: " + error);
    error.clear();
    check(!i.load(write_script("f1_row", "f1 volume 5\n"), error) && error.find("f1 takes") != std::string::npos, "an unknown F1 row fails");
    error.clear();
    check(!j.load(write_script("f1_choice", "f1 loading modernized\n"), error), "a row takes its own choices only");
}

// type LINE (CH4): the text as typed, and its keys: the chat key at the
// step's first update, one character (UTF-8: lead and continuation bytes
// together) every kTypeEvery updates, Enter, the end one update later.
void type_keys() {
    const auto path = write_script("type", "type hi /w b \xc3\xa9!\n");
    OnlineScript script;
    std::string error;
    check(script.load(path, error), "a type step loads: " + error);
    check(script.steps().size() == 1 && script.steps()[0].action == "type" && script.steps()[0].args ==
              std::vector<std::string>{"hi /w b \xc3\xa9!"},
          "type keeps the rest of the line");
    const std::string line = "a\xc3\xa9!";
    constexpr int e = OnlineScript::kTypeEvery;
    std::string typed;
    int opens = 0, enters = 0, enter_at = 0;
    for (int f = 0; f <= OnlineScript::type_frames(line) + 2 * e; ++f) {
        const auto key = OnlineScript::type_key(line, f);
        opens += key.open ? 1 : 0;
        if (key.enter) ++enters, enter_at = f;
        typed += key.text;
        check(int(key.open) + int(key.enter) + int(!key.text.empty()) <= 1, "one key an update");
    }
    check(opens == 1 && OnlineScript::type_key(line, 1).open, "the chat key once, at the first update");
    check(typed == line, "every character once, in order (a two-byte one whole)");
    check(OnlineScript::type_key(line, 1 + e).text == "a" && OnlineScript::type_key(line, 1 + 2 * e).text == "\xc3\xa9", "a character every kTypeEvery");
    check(enters == 1 && enter_at == 1 + 4 * e && OnlineScript::type_frames(line) == enter_at, "Enter after the last; the step ends one update later");
    check(OnlineScript::type_frames("") == 1 + e && OnlineScript::type_key("", 1 + e).enter, "an empty line: the key and Enter");
}

// A walk that gets nowhere: a turn to one side, then to the other, further each time; a walk that moves takes none.
void walk_detour() {
    using dw4::game::WalkDetour;
    WalkDetour walk;
    int frame = 0;
    for (; frame < 1000; ++frame) check(walk.update(float(frame) * 0.2f, 0, frame) == 0, "a player that moves walks straight on");
    // Held up at one place, a few units to and fro.
    const auto held = [&](float x, float z, float want, int length) {
        int waited = 0;
        while (walk.update(x + float(frame % 3), z, frame) == 0) check(++waited <= WalkDetour::kStuckFrames + 1, "held up for four seconds, then the turn"), ++frame;
        check(waited >= WalkDetour::kStuckFrames - 1, "not before four seconds: " + std::to_string(waited));
        int turned = 1;
        for (++frame; walk.update(x, z, frame) != 0; ++frame, ++turned) check(walk.update(x, z, frame) == want, "one direction for the whole detour");
        check(walk.ended(), "the detour's end plans the route anew");
        check(turned == length, "the detour's length: " + std::to_string(turned));
        ++frame;
    };
    held(-392, -185, 90, 45);
    held(-392, -185, -90, 75);
    held(-390, -180, 135, 105);
    held(300, 0, 90, 45);
    // A fight or a talk in between is no standstill.
    WalkDetour busy;
    for (int i = 0; i < 2000; ++i)
        if (i % 200 < 100) check(busy.update(5, 5, i) == 0, "a stay with other things to do in between is none");
}

// A detour leaves out the ways that come near an exit.
void detour_and_exits() {
    std::vector<dw4::engine::MatCtrlManager::MatBox> mats(2);
    mats[0].name = "matz01", mats[0].min = {375, 50, 125}, mats[0].max = {390, 60, 145};
    mats[1].name = "matz02", mats[1].min = {-10, 0, -10}, mats[1].max = {10, 0, 10};
    using dw4::game::walk_meets_exit;
    check(walk_meets_exit(mats, 345, 135, 375, 135), "straight onto the exit");
    check(walk_meets_exit(mats, 340, 118, 400, 118), "past its edge");
    check(!walk_meets_exit(mats, 345, 135, 315, 135), "away from it");
    check(!walk_meets_exit(mats, 340, 100, 400, 100), "past it with room");
    check(walk_meets_exit(mats, -30, 0, 30, 0), "over a whole mat");
    check(!walk_meets_exit({}, 0, 0, 1, 1), "a stage without exits");
}

// setflag (depart and shop alike) changes the engine only through what it hands to the host: update() itself leaves the
// engine as it was, a write the host holds back for a while is not lost, and none is handed over twice.
void writes_are_the_hosts() {
    dw4::engine::Engine engine{dw4::MountedResources{}};
    OnlineScript script;
    std::string error;
    check(script.load(write_script("writes", "setflag 77 3\nsetflag 78\nidle until frames>=3\nlog done\n"), error), "the script loads: " + error);
    dw4::game::OnlineScriptFacts facts;
    std::vector<std::function<void(dw4::engine::Engine&)>> held;
    const auto flag = [&](int n) {
        const auto found = engine.flags().find(n);
        return found == engine.flags().end() ? -1 : int(found->second);
    };
    for (; !script.finished() && facts.frame < 20; ++facts.frame)
        if (auto out = script.update(engine, facts); out.write) held.push_back(std::move(out.write));
    check(script.finished(), "the script ends");
    check(held.size() == 2, "one write for each setflag: " + std::to_string(held.size()));
    check(flag(77) == -1 && flag(78) == -1, "update() changes nothing in the engine");
    held[0](engine);
    check(flag(77) == 3 && flag(78) == -1, "setflag N V");
    held[1](engine);
    check(flag(77) == 3 && flag(78) == 1, "setflag N: 1");
}

// The scripts of a folder: right in it, or one folder for each scenario with
// its scenario.json and expected.txt.
void folder_scripts(const std::filesystem::path& root) {
    int scripts = 0;
    const auto load = [&](const std::filesystem::path& file) {
        if (file.extension() != ".script") return;
        OnlineScript script;
        std::string error;
        const bool loaded = script.load(file, error);  // (before the text below is put together)
        check(loaded, "script " + file.string() + ": " + error);
        ++scripts;
    };
    for (const auto& entry : std::filesystem::directory_iterator(root)) {
        load(entry.path());
        if (!entry.is_directory()) continue;
        check(std::filesystem::exists(entry.path() / "scenario.json"), entry.path().string() + " has a scenario.json");
        check(std::filesystem::exists(entry.path() / "expected.txt"), entry.path().string() + " has an expected.txt");
        for (const auto& file : std::filesystem::directory_iterator(entry.path())) load(file.path());
    }
    check(scripts >= 20, "the scripts of " + root.string() + " were found (" + std::to_string(scripts) + ")");
    std::cout << scripts << " scripts of " << root.string() << '\n';
}
} // namespace

int main(int argc, char** argv) {
    try {
        parse_steps();
        unknown_names();
        type_keys();
        walk_detour();
        detour_and_exits();
        writes_are_the_hosts();
        for (int i = 1; i < argc; ++i) folder_scripts(argv[i]);
    } catch (const std::exception& e) {
        std::cerr << "FAIL after " << checks << " checks: " << e.what() << '\n';
        return 1;
    }
    std::cout << "online script tests: " << checks << " checks passed\n";
    return 0;
}
