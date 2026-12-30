// Gestures: the table (ids, codes, labels, clip letters, which rows stay),
// the timelines with made-up clips (ends, seams, to and fro, padding, blends,
// rounds, fractions, the get-ups, a missing clip, very large frames), and with
// the game data (argument 1) every row on all 16 forms' three models with the
// four weapon classes: finite pictures, the hip over its place, the body on
// the floor, loops that close, the same height on the towns' model, and a
// Fight Pose that is another picture than the stand in the towns.
#include "gesture_pose.hpp"
#include "gesture_table.hpp"
#include "presence_data.hpp"

#include "dw4/engine/scene_graph.hpp"
#include "dw4/igb_document.hpp"
#include "dw4/resources.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace dw4::game;
using dw4::engine::Mat4;
using dw4::engine::Vec3f;
constexpr std::array kClasses{'D', 'S', 'A', 'G'};
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
bool near(float a, float b, float tolerance = 1e-4f) { return std::abs(a - b) <= tolerance; }

// ---- The table

void table() {
    const auto rows = gesture_table();
    check(rows.size() == 17, "twelve public, three booster and two staff gestures");
    std::set<std::string> codes;
    int id = 0;
    for (const auto& row : rows) {
        const auto name = "row " + std::to_string(row.id);
        if (id == 12) id = 127;
        check(row.id == ++id, "stable ids, in order");
        check(row.extra() == (id >= 128), name + " has the right permission class");
        check(row.staff_only == (id >= 131) && row.available(GestureAccess::staff) &&
              row.available(GestureAccess::booster) == !row.staff_only, name + " grants the right roles");
        const int frames = maid_gesture_frames(id);
        check((frames == 0) == row.stays, name + " has the same end rule on Kuzuhamon");
        for (int f = 0; f < (frames ? frames : 420); ++f) {
            const auto part = maid_gesture_moment({.id = id, .frame = double(f)});
            const auto valid = [](const GestureKey& k) {
                const int last = maid_last_key(k.clip);
                return last > 0 && k.key >= 0 && k.key <= last;
            };
            check(!part.over && valid(part.now) && (!part.from || valid(*part.from)), name + " valid extra-form clip key");
        }
        check(maid_gesture_moment({.id = id, .frame = frames ? double(frames) : 420., .up = frames ? -1. : 300.}).over,
              name + " ends or stands up on Kuzuhamon");
        check(find_gesture(int(row.id)) == &row, name + " is found by its id");
        check(row.lobby == (row.id >= 9 && row.id <= 12), "only 9 to 12 are for the lobby");
        check(row.cues.empty(), name + " has no sounds yet");
        std::vector<const GestureShape*> shapes{&row.rookie, &row.digivolution};
        if (!row.other_classes.empty()) shapes.push_back(&row.other);
        for (const auto* shape : shapes) {
            const std::string code = shape->code;
            check(!shape->parts.empty() && *shape->label && !code.empty(), name + " is complete");
            check(std::all_of(code.begin(), code.end(), [](char c) { return c >= 'a' && c <= 'z'; }), code + " has only the letters a to z");
            check(find_gesture(code) == &row, code + " finds its row");
            std::string loud = code;
            for (char& c : loud) c = char(c - 'a' + 'A');
            check(find_gesture(loud) == &row, loud + " finds its row");
            loud[0] = char(loud[0] - 'A' + 'a');
            check(find_gesture(loud) == &row, loud + " finds its row");
            // Until the player stops it: an endless last part, endless rounds
            // or a held last picture; nothing else is without an end.
            const bool endless = shape->parts.back().times == 0 || shape->rounds == 0;
            check(row.stays == (endless || !shape->get_up.empty()), name + " stays exactly when it has no end");
            for (std::size_t i = 0; i < shape->parts.size(); ++i) {
                const auto& part = shape->parts[i];
                check(part.speed > 0 && part.times >= 0 && part.blend >= 0 && part.seam >= 0, name + ": usable numbers");
                check(part.times > 0 || (i + 1 == shape->parts.size() && shape->rounds == 1), name + ": only a last part is endless");
            }
            for (const auto& part : shape->get_up) check(part.speed > 0 && part.times > 0, name + ": the get-up ends");
        }
        if (codes.insert(row.rookie.code).second && std::string(row.rookie.code) != row.digivolution.code)
            check(codes.insert(row.digivolution.code).second, "a code belongs to one row");
    }
    check(codes.size() == 18, "eighteen codes, none twice");
    for (const int unknown : {0, 13, 127, 133, 255, 256 + 1, -1}) check(!find_gesture(unknown), "id " + std::to_string(unknown) + " is unknown");
    for (const char* unknown : {"", "waves", "wav", "wave ", "help"}) check(!find_gesture(std::string_view(unknown)), "an unknown word finds nothing");

    for (const char* word : {"breakdance", "Breakdance", "somersault", "SOMERSAULT"}) {
        const auto* row = find_gesture(std::string_view(word));
        check(row && row->id == 6, std::string(word) + " is gesture 6");
    }
    const auto& row6 = *find_gesture(6);
    for (int species = 0; species < 16; ++species) {
        check(gesture_rookie(species) == (species < 4), "species 0 to 3 are the rookies");
        check(gesture_label(6, species) == (species < 4 ? "Breakdance" : "Somersault"), "gesture 6 is named after the form");
        for (const char c : kClasses)
            check(&gesture_shape(row6, species, c) == (species < 4 ? &row6.rookie : &row6.digivolution), "gesture 6 plays the form's shape");
        check(gesture_label(2, species) == "Wave", "the others have one name");
    }
    // Fight Pose has another shape for some forms with some weapons, under the same name.
    const auto& row12 = *find_gesture(12);
    check(row12.other_classes.size() == forms().size(), "Fight Pose: a word for every form");
    for (const auto classes : row12.other_classes) check(classes.find_first_not_of("DSAG") == std::string_view::npos, "Fight Pose: weapon classes");
    for (const auto& row : rows) {
        for (int species = -1; species <= 16; ++species)
            for (const char c : kClasses) {
                const auto& shape = gesture_shape(row, species, c);
                const auto& usual = gesture_rookie(species) ? row.rookie : row.digivolution;
                check(&shape == &usual || (row.id == 12 && &shape == &row.other), "only Fight Pose depends on the weapon's class");
                check(std::string_view(shape.label) == usual.label && std::string_view(shape.code) == usual.code, "one name with every weapon");
            }
    }
    check(&gesture_shape(row12, 0, 'A') == &row12.other && &gesture_shape(row12, 0, 'D') == &row12.rookie, "Agumon: the guard with fists");
    check(&gesture_shape(row12, 16, 'A') == &row12.digivolution && &gesture_shape(row12, -1, 'A') == &row12.digivolution, "an unknown form: the usual shape");
    check(gesture_label(0, 0).empty() && gesture_label(13, 0).empty(), "an unknown id has no name");
    std::string list;
    for (const auto& row : rows) {
        list += (list.empty() ? "" : ", ") + std::string(row.rookie.code);
        if (row.id == 6) list += ", " + std::string(row.digivolution.code);
    }
    check(gesture_codes() == list, "the chat's list has every code once: " + gesture_codes());

    // The clips' letters.
    GesturePart part{.clip = "dcngD01", .letter = GestureClip::fist_gun_a};
    check(gesture_clip(part, 'D') == "dcngD01" && gesture_clip(part, 'S') == "dcngD01", "swords and axes play the D version");
    check(gesture_clip(part, 'A') == "dcngA01" && gesture_clip(part, 'G') == "dcngA01", "fists and guns play the A version");
    part = {.clip = "waitD", .letter = GestureClip::by_weapon};
    for (const char c : kClasses) check(gesture_clip(part, c) == std::string("wait") + c, "the weapon's own stance");
    part = {.clip = "hatcD02"};
    for (const char c : kClasses) check(gesture_clip(part, c) == "hatcD02", "a clip that keeps its name");
    for (const char c : kClasses) check(gesture_weapon_class(std::string("wait") + c) == c, "the class of an idle clip");
    for (const char* other : {"", "wait", "waitX", "waits", "waitA1", "dcngA", "runS"}) check(gesture_weapon_class(other) == 'D', "any other clip: D");
}

// ---- Timelines (made-up clips: "ten" has the keys 0 to 10, "twenty" 0 to 20, "one" 0 and 1)

int made_up(std::string_view clip) { return clip == "ten" ? 10 : clip == "twenty" ? 20 : clip == "one" ? 1 : 0; }

GestureShape shape_of(std::span<const GesturePart> parts, int rounds = 1, std::span<const GesturePart> get_up = {}) {
    GestureShape shape;
    shape.parts = parts;
    shape.rounds = rounds;
    shape.get_up = get_up;
    return shape;
}
GestureMoment at(const GestureShape& shape, double frame) { return gesture_moment(shape, 'D', frame, made_up); }
bool shows(const GestureKey& key, std::string_view clip, float value) { return key.clip == clip && near(key.key, value); }
bool full(const GestureMoment& moment) { return !moment.from && moment.weight == 1; }

void ends() {
    // Played once: the first and the last key, two frames a key.
    const std::array once{GesturePart{.clip = "ten"}};
    auto shape = shape_of(once);
    check(gesture_frames(shape, 'D', made_up) == 21, "ten keys are 21 pictures");
    for (int f = 0; f <= 20; ++f) {
        const auto m = at(shape, f);
        check(shows(m.now, "ten", float(f) * 0.5f) && full(m) && !m.over, "frame " + std::to_string(f) + " shows its key");
    }
    check(shows(at(shape, 7.25).now, "ten", 3.625f), "a fraction of a frame is a fraction of a key");
    check(shows(at(shape, -5).now, "ten", 0) && shows(at(shape, std::nan("")).now, "ten", 0), "before the start: the first picture");
    check(!at(shape, 20.5).over && at(shape, 21).over && at(shape, 5000).over, "over once past the last frame");
    check(shows(at(shape, 21).now, "ten", 10) && shows(at(shape, 5000).now, "ten", 10), "over: the last picture");

    // Backwards, slower, and keys past the clip's end.
    const std::array back{GesturePart{.clip = "ten", .first = kGestureClipEnd, .last = 0}};
    shape = shape_of(back);
    check(shows(at(shape, 0).now, "ten", 10) && shows(at(shape, 4).now, "ten", 8) && shows(at(shape, 20).now, "ten", 0), "backwards from the end");
    const std::array slow{GesturePart{.clip = "ten", .first = 2, .last = 5, .speed = 0.35f}};
    shape = shape_of(slow);
    check(gesture_frames(shape, 'D', made_up) == 18, "three keys at 0.35: 17 steps");
    check(shows(at(shape, 0).now, "ten", 2) && shows(at(shape, 17).now, "ten", 5), "a slow part shows both its ends");
    const std::array beyond{GesturePart{.clip = "ten", .first = 8, .last = 40}};
    shape = shape_of(beyond);
    check(gesture_frames(shape, 'D', made_up) == 5 && shows(at(shape, 4).now, "ten", 10), "no key past the clip's end");
}

void repeats() {
    // 3 to 12, three times: the end key is the next start.
    const std::array turns{GesturePart{.clip = "twenty", .first = 3, .last = 12, .times = 3}};
    auto shape = shape_of(turns);
    check(gesture_frames(shape, 'D', made_up) == 54, "three times 18 pictures");
    check(shows(at(shape, 17).now, "twenty", 11.5f) && shows(at(shape, 18).now, "twenty", 3) && shows(at(shape, 53).now, "twenty", 11.5f),
          "the end key is left out at every seam and at the end");
    for (int f = 0; f < 54; ++f) check(full(at(shape, f)), "no seam blend unless the part asks for one");

    // With a seam of 3: the time before runs on while the next one fades in.
    const std::array seams{GesturePart{.clip = "twenty", .first = 3, .last = 12, .times = 3, .seam = 3}};
    shape = shape_of(seams);
    check(gesture_frames(shape, 'D', made_up) == 54, "a seam takes no time");
    check(full(at(shape, 0)) && full(at(shape, 1)) && full(at(shape, 17)), "the first time has no seam");
    for (const int start : {18, 36}) {
        auto m = at(shape, start);
        check(m.from && shows(m.now, "twenty", 3) && shows(*m.from, "twenty", 12) && near(m.weight, 1.0f / 3), "the seam's first picture");
        m = at(shape, start + 1);
        check(m.from && shows(m.now, "twenty", 3.5f) && shows(*m.from, "twenty", 12.5f) && near(m.weight, 2.0f / 3), "the seam's second picture");
        check(full(at(shape, start + 2)) && shows(at(shape, start + 2).now, "twenty", 4), "the seam's last picture is a whole one");
        // Between the pictures the weight goes on evenly.
        m = at(shape, start - 0.5);
        check(m.from && near(m.from->key, 11.75f) && near(m.weight, 0.5f / 3), "half a frame before the seam");
        m = at(shape, start + 1.5);
        check(m.from && near(m.weight, 2.5f / 3), "half a frame before its end");
    }
    check(full(at(shape, 53)) && full(at(shape, 53.5)), "no seam at the part's end");

    // To and fro: no picture twice at the turns.
    const std::array sway{GesturePart{.clip = "ten", .first = 2, .last = 5, .times = 2, .to_and_fro = true}};
    shape = shape_of(sway);
    check(gesture_frames(shape, 'D', made_up) == 24, "to and fro twice: 24 pictures");
    constexpr std::array keys{2.0f, 2.5f, 3.0f, 3.5f, 4.0f, 4.5f, 5.0f, 4.5f, 4.0f, 3.5f, 3.0f, 2.5f};
    for (int f = 0; f < 24; ++f) check(shows(at(shape, f).now, "ten", keys[std::size_t(f % 12)]) && full(at(shape, f)), "to and fro without a double end");
    check(shows(at(shape, 6.5).now, "ten", 4.75f) && shows(at(shape, 5.5).now, "ten", 4.75f), "a fraction on both sides of the turn");
    const std::array fro{GesturePart{.clip = "ten", .first = 5, .last = 2, .to_and_fro = true}};
    shape = shape_of(fro);
    check(gesture_frames(shape, 'D', made_up) == 12 && shows(at(shape, 6).now, "ten", 2) && shows(at(shape, 11).now, "ten", 4.5f),
          "to and fro from the upper key");
}

void blends() {
    // A short part waits until its fade is done and a whole picture showed.
    const std::array parts{
        GesturePart{.clip = "one", .blend = 8},
        GesturePart{.clip = "ten", .blend = 4},
        GesturePart{.clip = "twenty", .first = 4, .last = 8},
    };
    auto shape = shape_of(parts);
    check(gesture_frames(shape, 'D', made_up) == 10 + 21 + 9, "a part lasts at least its blend and two frames");
    auto m = at(shape, 0);
    check(!m.from && near(m.weight, 1.0f / 8) && shows(m.now, "one", 0), "the first part fades in from the present pose");
    m = at(shape, 6);
    check(!m.from && near(m.weight, 7.0f / 8) && shows(m.now, "one", 1), "its last fading picture");
    check(full(at(shape, 7)) && full(at(shape, 9)) && shows(at(shape, 9).now, "one", 1), "a whole picture, held");
    m = at(shape, 10);
    check(m.from && shows(*m.from, "one", 1) && shows(m.now, "ten", 0) && near(m.weight, 1.0f / 4), "the next part fades in from the last picture");
    m = at(shape, 12);
    check(m.from && shows(*m.from, "one", 1) && shows(m.now, "ten", 1) && near(m.weight, 3.0f / 4), "its last fading picture");
    check(full(at(shape, 13)) && shows(at(shape, 13).now, "ten", 1.5f), "the fade's end");
    m = at(shape, 9.5);
    check(m.from && shows(*m.from, "one", 1) && near(m.weight, 0.5f / 4), "between the parts the fade has begun");
    check(full(at(shape, 31)) && shows(at(shape, 31).now, "twenty", 4), "a part without a blend cuts");
    check(at(shape, 40).over && !at(shape, 39).over, "over after the last part");

    // Rounds: the first part comes again from the last one's last picture.
    shape = shape_of(parts, 2);
    check(gesture_frames(shape, 'D', made_up) == 80, "two rounds");
    m = at(shape, 40);
    check(m.from && shows(*m.from, "twenty", 8) && shows(m.now, "one", 0) && near(m.weight, 1.0f / 8), "the second round fades in from the first one's end");
    check(!at(shape, 79).over && at(shape, 80).over && shows(at(shape, 80).now, "twenty", 8), "over after the second");
    shape = shape_of(parts, 0);
    check(gesture_frames(shape, 'D', made_up) == 0, "endless rounds have no length");
    for (const double f : {40.0, 47.5, 51.25, 79.0}) {
        const auto a = at(shape, f), b = at(shape, f + 40 * 1000.0);
        check(a.now.clip == b.now.clip && near(a.now.key, b.now.key, 1e-3f) && near(a.weight, b.weight, 1e-3f) && a.from.has_value() == b.from.has_value() && !b.over,
              "endless rounds repeat");
    }

    // An endless part: one key after its last one it begins again.
    const std::array endless{GesturePart{.clip = "one", .blend = 2}, GesturePart{.clip = "ten", .times = 0}};
    shape = shape_of(endless);
    check(gesture_frames(shape, 'D', made_up) == 0, "an endless part has no length");
    check(shows(at(shape, 4).now, "ten", 0) && shows(at(shape, 24).now, "ten", 10) && shows(at(shape, 26).now, "ten", 0), "a whole clip loops at its own length");
    check(!at(shape, 1e7).over, "never over");
    const std::array endless_seam{GesturePart{.clip = "ten", .times = 0, .seam = 4}};
    shape = shape_of(endless_seam);
    m = at(shape, 20);
    check(m.from && shows(m.now, "ten", 0) && shows(*m.from, "ten", 10) && near(m.weight, 1.0f / 4), "with a seam it loops its usable keys");
    check(shows(at(shape, 19).now, "ten", 9.5f) && full(at(shape, 23)), "... one time after the other");
}

void get_ups() {
    // A finite gesture with a get-up holds its last picture.
    const std::array fall{GesturePart{.clip = "twenty", .blend = 6}};
    const std::array rise{GesturePart{.clip = "twenty", .first = kGestureClipEnd, .last = 0, .blend = 4}};
    auto shape = shape_of(fall, 1, rise);
    check(gesture_frames(shape, 'D', made_up) == 0, "it stays");
    for (const double f : {40.0, 41.0, 1e6}) check(!at(shape, f).over && full(at(shape, f)) && shows(at(shape, f).now, "twenty", 20), "it holds its last picture");
    check(gesture_up_frames(shape, 'D', made_up) == 41, "the whole way back");
    const auto up = [&shape](double frame, double since) { return gesture_up_moment(shape, 'D', frame, since, made_up); };
    auto m = up(500, 0);
    check(m.from && shows(*m.from, "twenty", 20) && shows(m.now, "twenty", 20) && near(m.weight, 1.0f / 4), "up from the picture it lay in");
    check(!up(500, 40).over && up(500, 41).over && shows(up(500, 41).now, "twenty", 0), "up again: over");
    // Stopped while it still falls: back from there.
    m = up(20, 0);
    check(m.from && shows(*m.from, "twenty", 10) && shows(m.now, "twenty", 10), "it turns round at the key it had reached");
    check(shows(up(20, 10).now, "twenty", 5) && !up(20, 20).over && up(20, 21).over, "... and is up sooner");
    check(up(0, 6).over, "one that had not begun to fall is up as soon as its fade is done");
    // Without one: over at once, for the plain blend back.
    shape = shape_of(fall);
    check(up(3, 0).over && gesture_up_frames(shape, 'D', made_up) == 0, "no get-up: over at once");

    // The table's own two.
    const GestureClipKeys keys = [](std::string_view clip) {
        return clip == "ldmgD04" ? 20 : clip == "ldmgD05" ? 29 : clip == "ldmgD06" ? 14 : clip == "deadD" || clip == "deadA" ? 35 : 0;
    };
    const auto& help = find_gesture(8)->rookie;
    check(gesture_frames(help, 'D', keys) == 0 && gesture_up_frames(help, 'D', keys) == 29, "Help! stays; its get-up takes 29 frames");
    for (const double f : {10.0, 40.0, 41.0, 300.0}) {
        const auto stopped = gesture_moment(help, 'D', f, keys);
        m = gesture_up_moment(help, 'D', f, 0, keys);
        check(m.from && m.from->clip == stopped.now.clip && m.from->key == stopped.now.key && shows(m.now, "ldmgD06", 0) && near(m.weight, 1.0f / 3),
              "Help!: up from the picture of that moment");
        check(!gesture_up_moment(help, 'D', f, 28, keys).over && gesture_up_moment(help, 'D', f, 29, keys).over, "Help!: up after 29 frames");
    }
    const auto& dead = find_gesture(11)->digivolution;
    check(gesture_frames(dead, 'A', keys) == 0 && shows(gesture_moment(dead, 'A', 900, keys).now, "deadA", 35), "Play Dead lies until it is stopped");
    const int length = gesture_up_frames(dead, 'G', keys);
    check(length == 45, "Play Dead's get-up is the fall backwards, faster");
    check(shows(gesture_up_moment(dead, 'G', 900, 0, keys).now, "deadA", 35) && shows(gesture_up_moment(dead, 'G', 900, length - 1, keys).now, "deadA", 0) &&
              gesture_up_moment(dead, 'G', 900, length, keys).over,
          "Play Dead: from the last key to the first");
    check(gesture_up_moment(dead, 'D', 15, length - 1, keys).over, "Play Dead stopped early is up early");
}

void odd_input() {
    // A clip the form lacks: one still key, no endless loop, no division by 0.
    const std::array lost{GesturePart{.clip = "lost", .times = 5, .blend = 3, .seam = 2},
                          GesturePart{.clip = "lost", .first = kGestureClipEnd, .last = 0, .to_and_fro = true},
                          GesturePart{.clip = "ten", .blend = 2}};
    auto shape = shape_of(lost);
    const int length = gesture_frames(shape, 'D', made_up);
    check(length > 21 && length < 100, "a missing clip is short");
    for (double f = 0; f < length + 3; f += 0.25) {
        const auto m = at(shape, f);
        check(std::isfinite(m.now.key) && std::isfinite(m.weight) && m.weight > 0 && m.weight <= 1 && (m.now.clip != "lost" || m.now.key == 0), "a missing clip gives usable numbers");
    }
    check(at(shape, length).over, "a missing clip does not keep a gesture");
    for (const auto& row : gesture_table())
        for (const auto* one : {&row.rookie, &row.digivolution}) {
            const auto m = gesture_moment(*one, 'S', 12345.5, {});
            check(std::isfinite(m.now.key) && m.over == !row.stays, "no key counts at all");
        }
    check(at(GestureShape{}, 0).over && gesture_frames(GestureShape{}, 'D', made_up) == 0, "a shape without parts is over");

    // Any frame costs the same.
    const auto began = std::chrono::steady_clock::now();
    const double inf = std::numeric_limits<double>::infinity();
    for (const auto& row : gesture_table())
        for (const auto* one : {&row.rookie, &row.digivolution})
            for (const double f : {1e6, 1e9, 1e12, 1e15, 1e300, inf}) {
                auto m = gesture_moment(*one, 'D', f, made_up);
                check(std::isfinite(m.now.key) && m.weight >= 0 && m.weight <= 1 && m.over == !row.stays, "very late frames");
                m = gesture_up_moment(*one, 'D', f, f, made_up);
                check(std::isfinite(m.now.key) && m.over, "very late get-ups");
            }
    const auto took = std::chrono::steady_clock::now() - began;
    check(took < std::chrono::seconds(2), "a late frame takes no longer than an early one");
}

// ---- With the game data

dw4::engine::ObjectView find_info(const dw4::IgbDocument& document, std::string_view type, std::string_view name) {
    if (!document.info_list_reference) return {};
    for (const auto& element : document.object_list(*document.info_list_reference)) {
        if (!element) continue;
        dw4::engine::ObjectView info(&document, *element);
        if (info.type() == type && info.name() == name) return info;
    }
    return {};
}

int bone(const dw4::engine::Skeleton& skeleton, std::string_view name) {
    const auto found = std::find(skeleton.names.begin(), skeleton.names.end(), name);
    return found == skeleton.names.end() ? -1 : int(found - skeleton.names.begin());
}
Vec3f place(const dw4::engine::ActorPose& pose, int bone) {
    const auto& world = pose.bone_world.at(std::size_t(bone));
    return {world(3, 0), world(3, 1), world(3, 2)};
}
float distance(const Vec3f& a, const Vec3f& b) { return dw4::engine::length({a.x - b.x, a.y - b.y, a.z - b.z}); }
// The farthest any bone is from its place in the other pose.
float apart(const dw4::engine::ActorPose& a, const dw4::engine::ActorPose& b) {
    float most = 0;
    for (std::size_t i = 0; i < a.bone_world.size(); ++i) most = std::max(most, distance(place(a, int(i)), place(b, int(i))));
    return most;
}
bool finite(const GesturePicture& picture) {
    for (const auto* matrices : {&picture.locals, &picture.pose.bone_world})
        for (const auto& matrix : *matrices)
            for (const float value : matrix.m)
                if (!std::isfinite(value)) return false;
    return true;
}

// One of a form's three models, as the game has it: the p_ package's (fields
// alone and in pairs, the lobby), the towns' m_ and the q_ of three and four
// players. All call their model p_<form>.
struct Model {
    std::string path;
    std::shared_ptr<const dw4::IgbDocument> document;
    std::unique_ptr<dw4::engine::AnimationDatabase> database;
    std::unique_ptr<dw4::engine::SceneCache> cache;
    dw4::engine::Node* root = nullptr;

    const dw4::engine::Skeleton& skeleton() const { return database->skeleton(); }
    std::vector<Mat4> idle(char weapon_class, int key = 0) {
        dw4::engine::MotionState motion;
        motion.clip = std::string("wait") + weapon_class;
        motion.clock.base = std::int64_t(key * (1e9 / 30.0)) + (key ? 1 << 17 : 0);
        std::vector<Mat4> locals;
        check(dw4::engine::motion_locals(*database, motion, 0, locals), path + " has the clip " + motion.clip);
        return locals;
    }
    // The lowest and the highest vertex of the body in a pose of this model.
    std::pair<float, float> heights(const dw4::engine::ActorPose& pose) {
        std::vector<dw4::engine::DrawItem> items;
        dw4::engine::TraversalContext context;
        context.cache = cache.get();
        context.output = &items;
        context.actor_pose = [&pose](const dw4::engine::Node&, bool) { return &pose; };
        dw4::engine::traverse(root, context, Mat4{}, dw4::engine::RenderState{}, 0);
        float low = std::numeric_limits<float>::max(), high = std::numeric_limits<float>::lowest();
        for (const auto& item : items) {
            if (!item.geometry || !item.palette || !item.geometry->weight_count) continue;
            std::vector<Mat4> bones;
            for (const auto& entry : *item.palette) bones.push_back(entry * item.model);
            const auto& mesh = *item.geometry;
            for (std::size_t v = 0; v < mesh.positions.size(); ++v) {
                float y = 0;
                for (std::size_t k = v * mesh.weight_count; k < (v + 1) * mesh.weight_count; ++k)
                    if (mesh.weights.at(k) != 0)
                        y += mesh.weights[k] * dw4::engine::transform_point(mesh.positions[v], bones.at(mesh.blend_indices.at(k))).y;
                low = std::min(low, y);
                high = std::max(high, y);
            }
        }
        check(low <= high, path + " has a body");
        return {low, high};
    }
};

std::optional<Model> load(const dw4::MountedResources& resources, const std::string& package, const char* name) {
    Model model;
    model.path = "_common/" + package + ".igb";
    if (!resources.catalog().find(model.path)) return std::nullopt;
    model.document = std::make_shared<const dw4::IgbDocument>(dw4::read_igb_document(resources.read(model.path)));
    const auto action = find_info(*model.document, "beAction2Info", name);
    check(bool(action), model.path + " has the model " + name);
    model.database = std::make_unique<dw4::engine::AnimationDatabase>(action.ref(8));
    model.cache = std::make_unique<dw4::engine::SceneCache>();
    const auto records = action.list(6);
    check(!records.empty() && records.front(), model.path + " has its records");
    model.root = model.cache->node(records.front().ref(11));
    check(model.root && model.skeleton().valid, model.path + " has a node and a skeleton");
    model.root->runtime_matrix = Mat4{};
    return model;
}

struct Worst {
    float value = 0;
    std::string where;
    void add(float v, const std::string& at) {
        if (v > value || (where.empty() && v >= value)) {
            value = v;
            where = at;
        }
    }
};

// A row's pictures on one model with one weapon class.
struct Run {
    GestureForm& form;
    const GestureRow& row;
    const GestureShape& shape;
    Model& model;
    char weapon_class;
    float height; // of the body
    std::string name;
    std::vector<Mat4> present;
    dw4::engine::ActorPose idle;

    Run(GestureForm& f, const GestureRow& r, Model& m, char c, float h, const std::string& form_name)
        : form(f), row(r), shape(gesture_shape(r, f.species(), c)), model(m), weapon_class(c), height(h),
          name(form_name + " " + gesture_shape(r, f.species(), c).label + " (" + c + ", " + m.path + ")"), present(m.idle(c)) {
        dw4::engine::pose_from_locals(model.skeleton(), present, idle);
    }
    GestureClipKeys keys() const {
        return [this](std::string_view clip) { return form.keys(clip); };
    }
    int frames() const { return gesture_frames(shape, weapon_class, keys()); }
    // Pictures of the first part's fade.
    int opening() const { return shape.parts.front().blend; }
    GesturePicture picture(double frame, double up = -1, float weight = 1) const {
        GesturePicture out;
        check(gesture_picture(form, {row.id, weapon_class, frame, up, weight}, model.skeleton(), present, out),
              name + ": a picture at frame " + std::to_string(frame));
        check(out.locals.size() == present.size() && out.pose.skeleton == &model.skeleton() && !out.pose.bind_pose && finite(out),
              name + ": usable numbers at frame " + std::to_string(frame));
        return out;
    }
    float sway(const GesturePicture& picture) const {
        const int hip = bone(model.skeleton(), "JointRoot");
        const auto a = place(picture.pose, hip), b = place(idle, hip);
        return std::hypot(a.x - b.x, a.z - b.z) / height;
    }
};

// Every picture: finite, the hip where it is held, the body on the floor, the
// end; no weight leaves the figure as it is; the get-up. (Every frame only on
// the p_ model and for the floor, with one weapon class: the rest is the same
// clips again.)
void pictures(const Run& run, bool own, bool measured, Worst& off_floor) {
    const int frames = run.frames();
    check((frames == 0) == run.row.stays, run.name + ": stays or has a length");
    const int shown = frames ? frames : 260; // (a staying one: past its first loop)
    const double step = run.weapon_class == 'D' && (own || run.shape.floor) ? 1 : 6.5;
    const auto idle_heights = measured && run.shape.floor ? run.model.heights(run.idle) : std::pair<float, float>{};
    for (double f = 0; f < shown; f += step) {
        const auto picture = run.picture(f);
        check(!picture.over, run.name + ": not over at frame " + std::to_string(f));
        if (run.row.hip_held)
            check(run.sway(picture) <= 0.05f, run.name + ": the hip is " + std::to_string(run.sway(picture)) + " body heights off at frame " + std::to_string(f));
        if (measured && run.shape.floor) {
            // (While it fades in, it comes from the idle's own lowest point:
            // some feet stand a little under the floor.)
            const float low = run.model.heights(picture.pose).first / run.height, start = idle_heights.first / run.height;
            const bool opening = f < run.opening() - 1;
            const float under = opening ? std::min(start, 0.0f) : 0.0f, over = opening ? std::max(start, 0.0f) : 0.0f;
            const float off = std::max(low - over, under - low);
            off_floor.add(off, run.name + " frame " + std::to_string(f));
            check(off <= 0.02f, run.name + ": the lowest point is at " + std::to_string(low) + " body heights at frame " + std::to_string(f));
        }
    }
    if (frames) check(run.picture(frames).over && run.picture(frames + 1e6).over, run.name + ": over at its end");
    else check(!run.picture(1e7).over, run.name + ": stays");

    for (const double f : {0.0, 20.0, 57.5}) {
        const auto none = run.picture(f, -1, 0);
        bool same = true;
        for (std::size_t b = 0; b < run.present.size(); ++b) same = same && none.locals[b].m == run.present[b].m;
        check(same, run.name + ": without weight the present pose");
        const auto half = run.picture(f, -1, 0.5f);
        if (run.row.hip_held) check(run.sway(half) <= 0.05f, run.name + ": the hip is held while the gesture fades out");
    }

    if (run.shape.get_up.empty()) {
        if (run.row.stays) check(run.picture(100, 0).over, run.name + ": no get-up, over at once");
        return;
    }
    const int up_frames = gesture_up_frames(run.shape, run.weapon_class, run.keys());
    check(up_frames > 10 && up_frames < 120, run.name + ": a get-up of a sensible length");
    for (const double stop : {3.0, 15.0, 40.0, 150.0}) {
        const auto stopped = run.picture(stop);
        const auto first = run.picture(stop, 0);
        check(apart(stopped.pose, first.pose) <= 0.6f * run.height, run.name + ": the get-up goes on from the picture at frame " + std::to_string(stop));
        for (double up = 0; up < up_frames; up += step) {
            const auto picture = run.picture(stop, up);
            if (run.row.hip_held) check(run.sway(picture) <= 0.05f, run.name + ": the hip is held while it gets up");
        }
        check(run.picture(stop, up_frames).over, run.name + ": up again");
    }
}

// An endless gesture is the same picture one loop later, also after a long
// time, and goes over the seam without a jump.
void loops(const Run& run) {
    if (!run.row.stays || (run.shape.rounds != 0 && run.shape.parts.back().times != 0)) return;
    double loop = 0;
    if (run.shape.rounds == 0) {
        auto round = run.shape;
        round.rounds = 1;
        loop = gesture_frames(round, run.weapon_class, run.keys());
    } else {
        const auto& part = run.shape.parts.back();
        const auto clip = gesture_clip(part, run.weapon_class);
        if (part.to_and_fro) {
            auto once = part;
            once.times = 1;
            GestureShape there_and_back;
            there_and_back.parts = {&once, 1};
            loop = gesture_frames(there_and_back, run.weapon_class, run.keys());
        } else if (part.seam > 0) {
            loop = 2 * run.form.keys(clip); // its usable keys
        } else {
            // (The figure's own database: the clip's length is the same in all three packages.)
            const auto* own = run.model.database->clip(clip);
            check(own != nullptr, run.name + ": " + clip);
            loop = double(own->channels.duration()) * 60;
        }
    }
    check(loop > 20, run.name + ": a loop");
    for (const double f : {120.0, 133.5}) {
        const auto one = run.picture(f);
        check(apart(one.pose, run.picture(f + loop).pose) <= 0.003f * run.height, run.name + ": the same picture one loop later");
        check(apart(one.pose, run.picture(f + 500 * loop).pose) <= 0.01f * run.height, run.name + ": ... and after five hundred");
    }
    if (run.shape.rounds == 0) return; // (a dance has quick steps)
    auto before = run.picture(120);
    for (double f = 121; f <= 121 + loop; ++f) {
        const auto next = run.picture(f);
        const float moved = apart(before.pose, next.pose) / run.height;
        check(moved <= 0.2f, run.name + ": a jump of " + std::to_string(moved) + " body heights at frame " + std::to_string(f));
        before = next;
    }
}

// The towns' model has another rest height of the hip: the pictures must not.
void same_height(const Run& own, const Run& town) {
    const int frames = own.frames() ? own.frames() : 200;
    const auto& a = own.model.skeleton();
    const auto& b = town.model.skeleton();
    for (double f = own.opening(); f < frames; f += 7) {
        const auto one = own.picture(f), other = town.picture(f);
        const auto hip = place(one.pose, bone(a, "JointRoot")), town_hip = place(other.pose, bone(b, "JointRoot"));
        check(std::abs(hip.y - town_hip.y) <= 0.002f * own.height, town.name + ": the hip is as high as on the p_ model at frame " + std::to_string(f));
        for (const char* shoulder : {"LArm01", "RArm01"}) {
            const int i = bone(a, shoulder), j = bone(b, shoulder);
            check(i >= 0 && j >= 0, town.name + " has the bone " + shoulder);
            const auto p = place(one.pose, i), q = place(other.pose, j);
            const Vec3f from_hip{p.x - hip.x, p.y - hip.y, p.z - hip.z}, from_town_hip{q.x - town_hip.x, q.y - town_hip.y, q.z - town_hip.z};
            check(distance(from_hip, from_town_hip) <= 0.002f * own.height, town.name + ": " + shoulder + " as on the p_ model at frame " + std::to_string(f));
        }
    }
}

// Fight Pose has to be seen in the towns, the only place for it: each of its
// pictures is another one than the stand there, at whatever moment of that. The
// table has the guard exactly where the form's battle stance is that stand.
struct Nearest {
    float value = std::numeric_limits<float>::max();
    std::string where;
};
void fight_pose(GestureForm& form, Model& town, float height, const std::string& name, Nearest& nearest, int& guards) {
    const auto& row = *find_gesture(12);
    for (const char c : kClasses) {
        const Run run(form, row, town, c, height, name);
        const std::string wait = std::string("wait") + c;
        std::vector<dw4::engine::ActorPose> stand(std::size_t(form.keys(wait)) + 1); // (as many keys in both packages)
        for (std::size_t k = 0; k < stand.size(); ++k) dw4::engine::pose_from_locals(town.skeleton(), town.idle(c, int(k)), stand[k]);
        const auto off = [&](const dw4::engine::ActorPose& pose) {
            float least = std::numeric_limits<float>::max();
            for (const auto& moment : stand) least = std::min(least, apart(pose, moment) / height);
            return least;
        };
        // The battle stance of the p_ package on the towns' figure.
        float stance = 0;
        std::vector<Mat4> clip;
        for (int k = 0; k <= form.keys(wait); k += 3) {
            check(form.locals(wait, float(k), clip), name + " has " + wait);
            auto figure = run.present;
            for (std::size_t b = 0; b < figure.size(); ++b)
                if (const int from = bone(form.skeleton(), town.skeleton().names[b]); from >= 0) figure[b] = clip[std::size_t(from)];
            dw4::engine::ActorPose pose;
            dw4::engine::pose_from_locals(town.skeleton(), figure, pose);
            stance = std::max(stance, off(pose));
        }
        const bool guard = &run.shape == &row.other;
        guards += guard;
        check(guard == (stance < 0.1f), run.name + ": the battle stance is " + std::to_string(stance) + " body heights from the towns' stand, the guard " +
                                            (guard ? "is" : "is not") + " in its place");
        for (double f = run.opening(); f < 260; f += 4) {
            const float least = off(run.picture(f).pose);
            if (least < nearest.value) nearest = {least, run.name + " frame " + std::to_string(int(f))};
            check(least >= 0.15f, run.name + ": only " + std::to_string(least) + " body heights from the towns' stand at frame " + std::to_string(f));
        }
    }
}

// The approved lengths in seconds (a round of Dance); 0: it stays.
double expected_seconds(const GestureRow& row, int species) {
    switch (row.id) {
    case 1: return 2.7;
    case 2: return 2.5;
    case 3: return 1.5;
    case 4: return 1.6;
    case 5: return 1.3;
    case 6: return gesture_rookie(species) ? 2.8 : 1.2;
    case 7: return 1.5;
    case 128: return 50.0 / 30; // enjoy
    case 129: return (70.0 - 30) / 30; // entr starts at key 30
    case 131: return 119.0 / 60;
    default: return 0;
    }
}

void lengths(const GestureForm& form, const std::string& name) {
    const GestureClipKeys keys = [&form](std::string_view clip) { return form.keys(clip); };
    std::string line = "  " + name + ":";
    for (const auto& row : gesture_table()) {
        const double expected = expected_seconds(row, form.species());
        for (const char c : kClasses) {
            auto shape = gesture_shape(row, form.species(), c);
            if (shape.rounds == 0) shape.rounds = 1;
            const int frames = gesture_frames(shape, c, keys);
            const double seconds = frames / 60.0;
            if (row.id == 132) {
                // The wind-up, turn and guard have fixed key ranges. Both
                // punches in the middle use their full, form-specific clips.
                const int two = form.keys("vatcA2"), three = form.keys("vatcA3");
                check(two > 0 && three > 0 && frames == 80 + std::max(4, 2 * two + 1) + std::max(5, 2 * three + 1),
                      name + " Thunder Strike uses the complete second and third punches");
            } else if (row.id == 130) {
                // Big Finish uses one round of each component. Their actual lengths vary by form and weapon.
                int total = 0;
                for (const int id : {5, 4, 1}) {
                    auto part = gesture_shape(*find_gesture(id), form.species(), c);
                    part.rounds = 1;
                    total += gesture_frames(part, c, keys);
                }
                check(frames == total && total > 0, name + " Big Finish (" + c + "): one Shadow Box, Spin and Victory");
            } else {
                check(std::abs(seconds - expected) <= 0.1, name + " " + shape.label + " (" + c + "): " + std::to_string(seconds) + " s");
            }
            if (c != 'D') continue;
            char text[64];
            if (frames > 0) std::snprintf(text, sizeof text, " %s %.2f s,", shape.label, seconds);
            else if (const int up = gesture_up_frames(shape, c, keys)) std::snprintf(text, sizeof text, " %s stays (up %.2f s),", shape.label, up / 60.0);
            else std::snprintf(text, sizeof text, " %s stays,", shape.label);
            line += text;
        }
    }
    line.pop_back();
    std::cout << line << '\n';
}

// The floor curves: nothing until all are there, and a picture is the same with
// and without them.
void floor_curves(GestureForm& form, Model& model, float height, const std::string& name) {
    const auto& row = *find_gesture(4);
    const Run run(form, row, model, 'D', height, name);
    check(!form.floor("hatcD02", 5), name + ": no curve before it is prepared");
    std::vector<GesturePicture> before;
    for (const double f : {3.0, 12.25, 30.0, 40.75, 80.5}) before.push_back(run.picture(f));
    int calls = 0;
    while (!form.prepare_floor(4)) check(++calls < 1000, name + ": the curves come to an end");
    check(calls > 1, name + ": a few poses a call");
    check(form.prepare_floor(1) && form.prepare_floor(0), name + ": ready stays ready");
    check(form.floor("hatcD02", 5) && form.floor("hatcD02", 5.25f) && !form.floor("sleepD", 5) && !form.floor("lost", 0), name + ": only the clips of the floor rows");
    std::size_t i = 0;
    for (const double f : {3.0, 12.25, 30.0, 40.75, 80.5})
        check(apart(before[i++].pose, run.picture(f).pose) <= 0.02f * height, name + ": the same picture with the curves");
}

// What gives no picture leaves the output alone.
void refusals(GestureForm& form, Model& model) {
    const auto present = model.idle('D');
    GesturePicture out;
    out.over = true;
    out.locals.resize(3);
    const auto refused = [&](GestureForm& f, const GestureSpot& spot, std::span<const Mat4> locals, const std::string& what) {
        check(!gesture_picture(f, spot, model.skeleton(), locals, out) && out.over && out.locals.size() == 3 && !out.pose.skeleton, what);
    };
    for (const int id : {0, 13, 200, -1}) refused(form, {.id = id}, present, "an unknown gesture gives no picture");
    refused(form, {.id = 2}, std::span(present).first(present.size() - 1), "locals of another skeleton give no picture");
    refused(form, {.id = 2}, {}, "no locals give no picture");
    auto broken = present;
    broken.back()(3, 0) = std::numeric_limits<float>::quiet_NaN();
    refused(form, {.id = 2, .weight = 0.5f}, broken, "a broken present pose gives no picture");
    GestureForm nothing(0, nullptr);
    check(!nothing.valid() && nothing.keys("waitD") == 0 && nothing.prepare_floor(1) && !nothing.floor("hatcD02", 5), "a form without a package");
    refused(nothing, {.id = 2}, present, "a form without a package gives no picture");
    std::vector<Mat4> locals;
    check(!form.locals("lost", 0, locals) && form.keys("lost") == 0, "a clip the form lacks");
}

void forms_pictures(const std::string& data) {
    const auto resources = dw4::MountedResources::open(data);
    std::cout << "measured lengths (weapon class D; Dance: one round):\n";
    Worst off_floor;
    Nearest nearest;
    int guards = 0;
    for (const auto& info : forms()) {
        const std::string name = info.name, short_name = std::string(info.model).substr(2);
        auto own = load(resources, info.model, info.model);
        check(own.has_value(), "the package of " + name);
        GestureForm form(info.species, own->document);
        check(form.valid() && form.species() == info.species && form.skeleton().names == own->skeleton().names, name + "'s clips");
        check(!form.has_scene() && !form.keys("enjoy"), name + " starts without a scene");
        form.attach_scene(std::make_shared<const dw4::IgbDocument>(dw4::read_igb_document(resources.read("_common/s_" + short_name + ".igb"))));
        // The 101 and 141 game frames in the scene are 50.5 and 70.5 sample intervals at 30 Hz.
        check(form.keys("enjoy") == 50 && form.keys("entr") == 70, name + " has both complete scene clips");
        lengths(form, name);

        dw4::engine::ActorPose stand;
        dw4::engine::pose_from_locals(own->skeleton(), own->idle('D'), stand);
        const float height = own->heights(stand).second;
        check(height > 1, name + " has a height");

        // The turn on the hand closes on the rookies; the digivolutions have
        // another motion under that name.
        std::vector<Mat4> locals;
        dw4::engine::ActorPose from, to;
        check(form.locals("hatcA02", 11, locals), name + " has hatcA02");
        dw4::engine::pose_from_locals(form.skeleton(), locals, from);
        check(form.locals("hatcA02", 17, locals), name + " has hatcA02");
        dw4::engine::pose_from_locals(form.skeleton(), locals, to);
        const float open = apart(from, to) / height;
        check(gesture_rookie(info.species) ? open <= 0.02f : open > 0.2f, name + ": hatcA02 from key 11 to 17 is " + std::to_string(open) + " body heights open");

        if (info.species == 0) refusals(form, *own);
        floor_curves(form, *own, height, name);

        std::array<std::optional<Model>, 3> models{std::move(own), load(resources, "m_" + short_name, info.model), load(resources, "q_" + short_name, info.model)};
        for (std::size_t i = 1; i < models.size(); ++i)
            if (!models[i]) std::cout << "  (" << (i == 1 ? "m_" : "q_") << short_name << ".igb is missing: skipped)\n";
        if (models[1]) fight_pose(form, *models[1], height, name, nearest, guards);
        for (const auto& row : gesture_table())
            for (const char c : kClasses)
                for (std::size_t i = 0; i < models.size(); ++i) {
                    if (!models[i]) continue;
                    const Run run(form, row, *models[i], c, height, name);
                    // (The q_ models have simpler bodies, without some ear, tail
                    // and wing bones: the curve of the p_ body fits them only
                    // roughly, so their floor is not measured.)
                    pictures(run, i == 0, i < 2, off_floor);
                    if (i == 0) loops(run);
                    if (i == 1) same_height(Run(form, row, *models[0], c, height, name), run);
                }
    }
    std::cout << "Fight Pose: " << guards << " of 64 are the guard; the nearest to the towns' stand is " << nearest.value << " body heights off (" << nearest.where << ")\n";
    std::cout << "farthest from the floor: " << off_floor.value << " body heights (" << off_floor.where << ")\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        table();
        ends();
        repeats();
        blends();
        get_ups();
        odd_input();
        if (argc > 1 && argv[1] && *argv[1]) forms_pictures(argv[1]);
        else std::cout << "(no game data: the forms' pictures are skipped)\n";
        std::cout << checks << " gesture pose checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Gesture pose test failure: " << error.what() << '\n';
        return 1;
    }
}
