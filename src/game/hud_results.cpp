#include "hud_results.hpp"

#include "hud_next_level.hpp" // the capitals' box in the font's cells
#include "presence_data.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <numbers>
#include <unordered_set>
#include <utility>

namespace dw4::game {
namespace {

using engine::Vec3f;
using engine::Vec4f;

// The panel's colours (R, G, B, A), from the accepted pictures.
constexpr Vec4f kBody{0.055f, 0.040f, 0.090f, 0.78f};   // the inside
constexpr Vec4f kFrame{0.730f, 0.745f, 1.000f, 0.95f};  // the frame around it
constexpr Vec4f kTab{0.330f, 0.310f, 0.715f, 0.94f};    // the title's tab
constexpr Vec4f kHeadLine{0.620f, 0.560f, 0.860f, 0.65f};
constexpr Vec4f kRowLine{0.630f, 0.620f, 0.880f, 0.26f};
constexpr Vec4f kPlain{1.0f, 1.0f, 1.0f, 1.0f};
constexpr Vec4f kPale{0.790f, 0.810f, 0.865f, 1.0f};
constexpr Vec4f kGold{1.000f, 0.840f, 0.270f, 1.0f};
constexpr Vec4f kShadow{0.0f, 0.0f, 0.0f, 0.65f};      // under each word, this far to the lower right
constexpr float kShadowOffset = 0.7f;
constexpr float kHalfTexel = 0.005f;                   // (the font's units: 0.01 a texel of its own picture)

const Vec4f& ink_colour(ResultsInk ink) { return ink == ResultsInk::gold ? kGold : ink == ResultsInk::pale ? kPale : kPlain; }

std::uint32_t packed(const Vec4f& c) {
    const auto byte = [](float v) { return std::uint32_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    return byte(c.x) | byte(c.y) << 8 | byte(c.z) << 16 | byte(c.w) << 24;
}

// The picture's pixels (y down) as the 2D layers' units (y up from the middle).
Vec3f placed(float x, float y) { return {x - 320.0f, 240.0f - y, 0.0f}; }

using Outline = std::vector<std::array<float, 2>>;

// A box with round corners, from the lower end of its left side up and on
// around it (kCorner + 1 points each: upper left, upper right, lower right, lower left).
constexpr int kCorner = 6;
Outline round_box(const HudBox& b, float r) {
    Outline out;
    const std::array<std::array<float, 2>, 4> middle{{{b.left + r, b.top + r}, {b.right - r, b.top + r}, {b.right - r, b.bottom - r}, {b.left + r, b.bottom - r}}};
    for (std::size_t corner = 0; corner < 4; ++corner)
        for (int i = 0; i <= kCorner; ++i) {
            const float a = std::numbers::pi_v<float> * (1.0f + 0.5f * (float(corner) + float(i) / float(kCorner)));
            out.push_back({middle[corner][0] + r * std::cos(a), middle[corner][1] + r * std::sin(a)});
        }
    return out;
}

void finish(engine::GeometryData& g) {
    if (g.positions.empty()) return;
    g.bounds_min = g.bounds_max = g.positions.front();
    for (const auto& p : g.positions) {
        g.bounds_min = {std::min(g.bounds_min.x, p.x), std::min(g.bounds_min.y, p.y), 0};
        g.bounds_max = {std::max(g.bounds_max.x, p.x), std::max(g.bounds_max.y, p.y), 0};
    }
    g.valid = true;
}

void add_polygon(engine::GeometryData& g, const Outline& outline, const Vec4f& colour) {
    const auto first = std::uint32_t(g.positions.size());
    for (const auto& p : outline) {
        g.positions.push_back(placed(p[0], p[1]));
        g.colors.push_back(packed(colour));
    }
    for (std::uint32_t i = 2; i < outline.size(); ++i) g.indices.insert(g.indices.end(), {first, first + i - 1, first + i});
}

void add_box(engine::GeometryData& g, const HudBox& b, const Vec4f& colour) {
    add_polygon(g, {{b.left, b.top}, {b.right, b.top}, {b.right, b.bottom}, {b.left, b.bottom}}, colour);
}

void add_ring(engine::GeometryData& g, const Outline& outer, const Outline& inner, const Vec4f& colour) {
    const auto first = std::uint32_t(g.positions.size()), count = std::uint32_t(outer.size());
    for (std::uint32_t i = 0; i < count; ++i)
        for (const auto& p : {outer[i], inner[i]}) {
            g.positions.push_back(placed(p[0], p[1]));
            g.colors.push_back(packed(colour));
        }
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto a = first + 2 * i, b = first + 2 * ((i + 1) % count);
        g.indices.insert(g.indices.end(), {a, b, a + 1, a + 1, b, b + 1});
    }
}

engine::GeometryData shapes_of(const ResultsLayout& l, const ResultsPanelLook& look) {
    engine::GeometryData g;
    const HudBox in{l.box.left + look.edge, l.box.top + look.edge, l.box.right - look.edge, l.box.bottom - look.edge};
    const Outline outer = round_box(l.box, look.radius), inner = round_box(in, look.radius - look.edge);
    add_polygon(g, inner, kBody);
    // The tab fills the head's left end: its round corner, then the slanted edge.
    const float foot = l.box.top + look.line;
    Outline tab{{in.left, foot}};
    tab.insert(tab.end(), inner.begin(), inner.begin() + kCorner + 1);
    tab.push_back({l.tab_top, in.top});
    tab.push_back({l.tab_foot, foot});
    add_polygon(g, tab, kTab);
    for (std::size_t i = 0; i < l.lines.size(); ++i) add_box(g, l.lines[i], i ? kRowLine : kHeadLine);
    for (const auto& bar : l.bars) {
        const auto c = results_slot_colour(bar.slot);
        add_box(g, bar.box, {c[0], c[1], c[2], 1.0f});
    }
    add_ring(g, outer, inner, kFrame);
    finish(g);
    return g;
}

// The height of the capitals in the font's own units.
float capital_height(const engine::FontImage& font) {
    const auto found = font.glyphs.find(U'L');
    return found == font.glyphs.end() ? 0.0f : found->second.height * (kCapTop - kCapBottom);
}

engine::GeometryData texts_of(const ResultsLayout& l, const engine::FontImage& font) {
    engine::GeometryData g;
    const auto capital = font.glyphs.find(U'L');
    const float unit = capital_height(font);
    if (capital == font.glyphs.end() || unit <= 0) return g;
    const float base = capital->second.y_offset + capital->second.height * kCapBottom;
    const auto add = [&](const engine::GeometryData& line, const ResultsLayout::Word& word, float off, const Vec4f& colour) {
        const float k = word.cap / unit;
        const auto first = std::uint32_t(g.positions.size());
        const auto origin = placed(word.left + off, word.foot + off);
        for (const auto& p : line.positions) g.positions.push_back({origin.x + p.x * k, origin.y + (p.y - base) * k, 0});
        g.texcoords.insert(g.texcoords.end(), line.texcoords.begin(), line.texcoords.end());
        g.colors.resize(g.positions.size(), packed(colour));
        for (const auto i : line.indices) g.indices.push_back(first + i);
    };
    for (const auto& word : l.words) {
        auto line = engine::layout_text(font, word.text, 0, 0.0f, word.x_scale);
        // Half a texel less at each cell's right edge: its last column is
        // empty and the next character begins right behind it, so a smaller
        // picture of the font would show a stroke of it.
        for (std::size_t q = 0; q + 3 < line.positions.size(); q += 4) {
            const float wide = line.positions[q + 1].x - line.positions[q].x;
            const float less = std::min(kHalfTexel * word.x_scale / wide, 0.5f);
            for (const std::size_t right : {q + 1, q + 2}) {
                line.positions[right].x -= wide * less;
                line.texcoords[right * 2] -= (line.texcoords[right * 2] - line.texcoords[q * 2]) * less;
            }
        }
        add(line, word, kShadowOffset, kShadow);
        add(line, word, 0, ink_colour(word.ink));
    }
    finish(g);
    return g;
}

// The HUD's layer without anything of the digits it is taken from: the
// panel's own see-through colours, in its own units, over whatever the layer
// drew before and under everything the later layers draw.
engine::DrawItem hud_layer(const engine::DrawItem& digits) {
    engine::DrawItem item = digits;
    // The layer can survive a restore. Keep no part of the borrowed
    // scene graph, including the digit's model or joint.
    item.node = item.owner = item.attachment = nullptr;
    const float z = digits.geometry && !digits.geometry->positions.empty() ? engine::transform_point(digits.geometry->positions.front(), digits.model).z
                                                                           : digits.model(3, 2);
    item.geometry = nullptr;
    item.palette.reset();
    item.model = engine::translation(0, 0, z);
    auto& s = item.state;
    s.texture = nullptr;
    s.texture_enabled = s.texture_forced = false;
    s.texture_matrix.reset();
    s.texcoord_source = 0;
    s.lighting = false;
    s.lights.clear();
    s.fog = false;
    s.fog_params = nullptr;
    s.cull_enabled = false;
    s.vertex_blend = false;
    s.color = {1, 1, 1, 1};
    s.modulate.reset();
    s.blend_enabled = true;
    s.blend_src = 4;
    s.blend_dst = 5;
    s.alpha_test = false;
    s.depth_test = s.depth_write = false;
    return item;
}

// Where the HUD ends in the list: before the first see-through item of a layer
// behind WN01 (the windows, the fades, the text). WN00 has the quest clock,
// WN01 the players' panels and the boss's bar; hidden ones, as while a script
// says something after the cheer, leave the same place.
std::ptrdiff_t behind_the_hud(const engine::Engine& engine, const std::vector<engine::DrawItem>& items) {
    std::unordered_set<const engine::Node*> later;
    const auto take = [&later](const auto& self, const engine::Node* node) -> void {
        if (!node || !later.insert(node).second) return;
        for (const auto* child : node->children) self(self, child);
    };
    if (const auto* layers = engine.get<engine::LayerManager>()) {
        bool behind = false;
        for (const auto* group : layers->groups()) {
            if (behind) take(take, group);
            else behind = group->name == "WN01";
        }
    }
    const auto found = std::find_if(items.begin(), items.end(),
                                    [&](const engine::DrawItem& item) { return item.state.blend_enabled && item.node && later.contains(item.node); });
    return found - items.begin();
}

#ifdef DW4_ONLINE_DEV
// DW4_RESULTS_PREVIEW=NAME in a development build: invented results, so that
// the panel (one of them, in every stage) and the menus' list and tables (all
// of them) can be looked at without a boss. The names are below.
const std::deque<RunResult>* preview_results() {
    static const char* const name = std::getenv("DW4_RESULTS_PREVIEW");
    if (!name || !*name) return nullptr;
    static const std::deque<RunResult> all = [] {
        const auto row = [](const char* who, int slot, bool own, std::int64_t damage, std::int64_t defeated, std::int64_t best_hit) {
            return RunRow{who, slot, own, damage > 0, damage, defeated, best_hit};
        };
        std::deque<RunResult> out;
        out.push_back({6, "dng101", "Humid Cave", 0, 4, RunStart::from_start, RunMoment::cheer, 292300,
                       {row("Kim", 0, true, 4812, 31, 204), row("Lee", 1, false, 3697, 38, 180), row("Sam", 2, false, 3940, 22, 265),
                        row("Rin", 3, false, 1702, 9, 112)}});
        out.push_back({5, "dngq1", "Barbarian Cave", 0, 1, RunStart::from_start, RunMoment::after_message, 309400, {row("Kim", 0, true, 5830, 27, 246)}});
        out.push_back({4, "dng206", "Virus Lab", 0, 3, RunStart::since_joined, RunMoment::cheer, 190500,
                       {row("Lee", 0, false, 0, 0, 0), row("Kim", 1, false, 0, 0, 0), row("Rin", 2, true, 6120, 1, 388)}});
        out.push_back({3, "dng206", "Demon Shift", 1, 4, RunStart::from_start, RunMoment::cheer, 1534800,
                       {row("Kim", 0, true, 18204, 77, 940), row("Lee", 1, false, 17950, 81, 1012), row("Sam", 2, false, 0, 0, 0),
                        row("Rin", 3, false, 9377, 40, 655)}});
        out.push_back({2, "dng103", "Apokarimon Space", 2, 4, RunStart::not_from_start, RunMoment::cheer, 11045700,
                       {row("Maximiliana-Rosa", 0, true, 88888888, 88888888, 88888888), row("Wolfgang-Amadeus", 1, false, 70654321, 9999, 99999),
                        row("Bartholomew-Johnson4", 2, false, 60123456, 10240, 65535), row("Konstantina-Mary", 3, false, 50999999, 8000, 9999)}});
        out.push_back({1, "dng201", "Cliff Dungeon", 0, 2, RunStart::from_start, RunMoment::cheer, 768900,
                       {row("Kim", 0, true, 7210, 44, 310), row("Lee", 1, true, 7210, 39, 295)}});
        // (Two new best times: over an old one, and a first one; the lists of best_times.cpp hold them.)
        out[0].ranked = out[1].ranked = true;
        out[0].new_best = 292300, out[0].best_before = 304700;
        out[1].new_best = 309000;
        return out;
    }();
    return &all;
}

const RunResult* preview_panel() {
    static constexpr std::array<std::string_view, 6> names{"four", "one", "joined", "split", "widest", "two"};
    const auto* all = preview_results();
    const auto found = std::find(names.begin(), names.end(), std::string_view(all ? std::getenv("DW4_RESULTS_PREVIEW") : ""));
    return found == names.end() ? nullptr : &(*all)[std::size_t(found - names.begin())];
}
#endif

} // namespace

const std::deque<RunResult>& results_shown(const RunTracker* tracker) {
#ifdef DW4_ONLINE_DEV
    if (const auto* invented = preview_results()) return *invented;
#endif
    static const std::deque<RunResult> none;
    return tracker ? tracker->results() : none;
}

const RunResult* result_shown(const RunTracker* tracker, std::uint32_t serial) {
    const auto& all = results_shown(tracker);
    const auto found = std::find_if(all.begin(), all.end(), [&](const RunResult& result) { return result.serial == serial; });
    return found == all.end() ? nullptr : &*found;
}

// ---- When it stands

ResultsScene results_scene(const engine::Engine& engine, const LocalSlots& slots) {
    ResultsScene scene;
    const auto& stage = engine.stage_name();
    if (engine.loading() || !engine.presenting() || !engine.stage_active() || engine.rebooting() || stage.empty() || is_menu_stage(stage)) return scene;
    const auto* sys = engine.get<engine::GameSystem>();
    const auto* models = engine.get<engine::ModelCtrlManager>();
    if (!sys || !models) return scene;
    scene.place = engine.main_lobby() ? ResultsScene::Place::lobby : ResultsScene::Place::field;
    const auto* windows = engine.get<engine::SubWindowManager>();
    scene.window = windows && windows->shared_window_open();
    // Who can move: the figure's own flag (OFCTRL, ONFREEZE: an end script, a
    // step onto an exit; no attack touches either), the pads (a keeper's
    // talk) and the scenes that lead the figures themselves (SQ_DEMOWALK).
    const auto free = [&](const engine::ModelCtrlManager::ModelRam& model, int slot) {
        return model.control_enabled && !model.frozen && !model.seq_name.starts_with("SQ_DEMO") && !engine.own_scene_running(slot);
    };
    int figures = 0, able = 0;
    for (int slot = 0; slot < 4; ++slot) {
        if (!sys->players[std::size_t(slot)].joined) continue;
        const auto* model = models->player(slot);
        if (model && model->seq_name == "SQ_ENJOY") scene.cheer = true;
        if (!slots(slot)) continue;
        if (windows && windows->own_window_open(slot)) scene.window = true;
        if (!model) continue; // (defeated: no figure until somebody revives it)
        ++figures;
        able += free(*model, slot);
    }
    // Everybody here is defeated: the moment is that of the one they watch.
    const int watched = engine.picture_slot();
    if (const auto* model = figures ? nullptr : models->player(watched)) {
        ++figures;
        able += free(*model, watched);
    }
    const auto* cameras = engine.get<engine::CameraManager>();
    scene.control = figures > 0 && able == figures && engine.pad_input_enabled() && !(cameras && cameras->demo_picture(watched));
    const auto* actions = engine.get<engine::ActionManager>();
    for (const auto& ram : models->rams()) {
        if (!ram->generated) continue;
        // (SQ_CLOSE: it goes. Then SQ_ERAS: it stays there undrawn until the stage ends.)
        if (ram->info_name.starts_with("i_bosshp"))
            scene.boss_bar |= !ram->seq_name.starts_with("SQ_CLOSE") && !ram->seq_name.starts_with("SQ_ERAS") && (!actions || !ram->node || actions->drawn(ram->node));
        else if (ram->info_name == "i_questnm1" || (ram->info_name == "i_timenm0" && !engine.timed_run().active())) scene.clock = true;
    }
    return scene;
}

void HudResults::drop() {
    result_.reset();
    open_ = false;
    shapes_.reset();
    texts_.reset();
    font_ = {};
}

void HudResults::offer(const RunResult& result, double now) {
    drop();
    if (result.rows.empty()) return;
    result_ = result;
    offered_ = last_ = now;
    ready_ = held_ = control_since_ = -1;
    control_off_ = moved_ = control_ = false;
}

void HudResults::refresh(const RunResult& result) {
    if (!result_ || result.serial != result_->serial || result.rows.empty()) return;
    result_ = result;
    shapes_.reset(); // (made again with the next picture)
    texts_.reset();
}

void HudResults::update(const engine::Engine& engine, const LocalSlots& slots, double now, bool busy) {
    const auto scene = results_scene(engine, slots);
#ifdef DW4_ONLINE_DEV
    if (const auto* invented = result_ ? nullptr : preview_panel()) {
        // (Once the control has stayed for two seconds, and again after a scene or a talk.)
        static double since = 0;
        if (scene.place == ResultsScene::Place::none || !scene.control || now < since) {
            since = now;
            previewed_ = false;
        } else if (!previewed_ && now - since >= 2) {
            previewed_ = true;
            offer(*invented, now);
        }
    }
#endif
    step(scene, now, busy);
}

void HudResults::step(const ResultsScene& scene, double now, bool busy) {
    if (!result_) return;
    control_ = scene.control;
    if (now < last_) return drop(); // (a test run's clock after a loaded state)
    last_ = now;
    if (scene.place == ResultsScene::Place::none) {
        if (open_) drop();
        return;
    }
    if (open_) stay(scene, now, busy);
    else wait(scene, now, busy);
}

void HudResults::wait(const ResultsScene& scene, double now, bool busy) {
    if (!scene.control) control_off_ = true;
    const bool back = scene.control && (control_off_ || now - offered_ >= kResultsControlSeconds);
    bool ready = false;
    double settle = 0;
    switch (result_->moment) {
    case RunMoment::cheer: ready = scene.cheer || back; break;
    case RunMoment::after_message: ready = back; break;
    case RunMoment::lobby:
        if (scene.place != ResultsScene::Place::lobby) {
            if (moved_) drop(); // (they went elsewhere)
            return;
        }
        ready = scene.control;
        settle = kResultsLobbySeconds;
        break;
    }
    ready = ready && !scene.window;
    if (!ready) ready_ = -1;
    else if (ready_ < 0) ready_ = now;
    if (held_ >= 0 && now - held_ > kResultsWaitSeconds) return drop();
    if (!ready || now - ready_ < settle) return;
    if (busy) {
        if (held_ < 0) held_ = now;
        return;
    }
    open_ = true;
    opened_ = now;
    control_since_ = scene.control ? now : -1;
    bar_gone_ = !scene.boss_bar;
    clock_ = scene.clock;
}

void HudResults::stay(const ResultsScene& scene, double now, bool busy) {
    if (!scene.boss_bar) bar_gone_ = true;
    if (scene.control && control_since_ < 0) control_since_ = now;
    const bool taken = control_since_ >= 0 && !scene.control; // a talk, a scene, an exit
    const bool new_bar = scene.boss_bar && bar_gone_;
    const double until = control_since_ >= 0 ? control_since_ + kResultsSeconds + kResultsFade : opened_ + kResultsSceneSeconds;
    if (scene.window || taken || new_bar || busy || now >= until) drop();
}

float HudResults::alpha(double now) const {
    if (!open_) return 0;
    double seconds = now - opened_;
    if (control_since_ >= 0) seconds = std::min(seconds, control_since_ + kResultsSeconds + kResultsFade - now);
    return float(std::clamp(seconds / kResultsFade, 0.0, 1.0));
}

std::optional<HudBox> HudResults::box(const HudFrame& frame) const {
    if (!open_ || !result_) return std::nullopt;
    const auto layout = results_layout(*result_, clock_, look_, [](std::string_view, bool) { return ResultsText{}; });
    return frame.layer_box(layout.box.left - 320, 240 - layout.box.bottom, layout.box.right - 320, 240 - layout.box.top);
}

bool HudResults::tap(float x, float y, const std::optional<HudBox>& box) {
    if (!open_ || !box || x < box->left || x > box->right || y < box->top || y > box->bottom) return false;
    drop();
    return true;
}

void HudResults::cancel() {
    if (open_ && !control_) drop();
}

void HudResults::new_stage() {
    // (The draw item and its node belong to the stage that goes.)
    anchor_.reset();
    previewed_ = false;
    if (!result_) return;
    if (open_ || result_->moment != RunMoment::lobby) return drop();
    moved_ = true;
    ready_ = -1;
}

void HudResults::reset() {
    drop();
    anchor_.reset();
}

// ---- What stands where

std::string results_time_text(std::string_view dungeon, std::int64_t milliseconds) {
    std::string text = run_time_text(milliseconds);
    if (dungeon == "dngq1") text.resize(std::min(text.size(), text.find('.')));
    return text;
}

std::string results_time_text(const RunResult& result) { return results_time_text(result.dungeon, result.milliseconds); }

std::string results_gain_text(const RunResult& result) {
    return result.new_best > 0 && result.best_before > result.new_best ? "-" + results_time_text(result.dungeon, result.best_before - result.new_best) : "";
}

std::string results_state_text(const RunResult& result) {
    const std::string start = run_start_text(result.start);
    return start.empty() ? difficulty_name(result.difficulty) : start;
}

std::string_view results_note_text(const RunResult& result) {
    const bool unknown = std::any_of(result.rows.begin(), result.rows.end(), [](const RunRow& row) { return !row.counted; });
    return result.start == RunStart::since_joined && result.rows.size() > 1 && unknown ? "You joined later: only your own numbers are complete."
                                                                                       : std::string_view();
}

std::string results_line_text(const RunResult& result) {
    std::string names;
    for (const auto& row : result.rows) names += (names.empty() ? "" : ", ") + row.name;
    return std::string(difficulty_name(result.difficulty)) + " - " + (result.rows.size() > 1 ? names : std::string("alone"));
}

std::string results_line_text(const RunResult& result, const std::function<bool(const std::string&)>& fits) {
    std::string text = results_line_text(result);
    if (fits(text)) return text;
    while (!text.empty()) {
        text.pop_back();
        if (const std::string cut = text + "..."; fits(cut)) return cut;
    }
    return text;
}

std::string_view results_dash_text(const RunResult& result) {
    if (std::all_of(result.rows.begin(), result.rows.end(), [](const RunRow& row) { return row.counted; })) return {};
    const auto note = results_note_text(result);
    return note.empty() ? "-: this game did not see that player's whole run." : note;
}

std::array<float, 3> results_slot_colour(int slot) {
    static constexpr std::array<std::array<float, 3>, 4> colours{{{0.90f, 0.28f, 0.26f}, {0.28f, 0.50f, 0.91f}, {0.93f, 0.78f, 0.24f}, {0.22f, 0.69f, 0.41f}}};
    return slot >= 0 && slot < 4 ? colours[std::size_t(slot)] : std::array<float, 3>{0.79f, 0.81f, 0.865f};
}

float clear_of_results(const HudBox& window, const std::optional<HudBox>& results, float gap) {
    return results && window.overlaps(*results) ? results->bottom + gap : window.top;
}

std::optional<HudPart> results_part(const HudResults& results) {
    const auto box = results.box({{0, 0, 640, 480}, {0, 0, 640, 480}});
    return box ? std::optional(HudPart{box->left, box->top, box->right, box->bottom}) : std::nullopt;
}

ResultsLayout results_layout(const RunResult& result, bool clock, const ResultsPanelLook& look, const ResultsTextOf& text_of) {
    ResultsLayout l;
    const auto rows = result.rows.size();
    const auto note = results_note_text(result);
    const float right = 320 + look.width / 2, left = clock ? look.beside_clock : right - look.width, top = look.top;
    const bool record = result.new_best > 0;
    // (A group's clock may be longer than the own one that set the best time.)
    const bool record_time = record && result.milliseconds / 100 * 100 <= result.new_best;
    l.box = {left, top, right, top + look.head + look.row * float(rows) + (record ? look.record : note.empty() ? 0 : look.note)};

    // One line, squeezed into `room`; from its left or to its right edge.
    const auto put = [&l](ResultsText text, float x, bool to_right, float foot, float cap, float room, ResultsInk ink) {
        if (const float wide = text.width * cap; wide > room) {
            text.x_scale *= room / wide;
            text.width *= room / wide;
        }
        const float wide = text.width * cap;
        l.words.push_back({std::move(text.text), to_right ? x - wide : x, to_right ? x : x + wide, foot, cap, text.x_scale, ink});
        return to_right ? x - wide : x + wide;
    };
    // The head: the time at the right, then the title in its tab and the state share what is left.
    const float head = top + look.head_foot, gap = 0.45f * look.cap_title;
    float free = put(text_of(results_time_text(result), false), right - look.time, true, head, look.cap_title, 90,
                     record_time ? ResultsInk::gold : ResultsInk::plain);
    free = put(text_of("Time", true), free - gap, true, head, look.cap_title, 60, ResultsInk::plain);
    const auto title = text_of(result.title, true), state = text_of(results_state_text(result), true);
    const float room = free - 2 * gap - (left + look.text_left) - look.tab_foot - look.state_gap;
    const float wanted = title.width * look.cap_title + state.width * look.cap_state, share = wanted > room ? room / wanted : 1.0f;
    const float title_end = put(title, left + look.text_left, false, head, look.cap_title, title.width * look.cap_title * share, ResultsInk::plain);
    l.tab_top = title_end + look.tab_top;
    l.tab_foot = title_end + look.tab_foot;
    put(state, l.tab_foot + look.state_gap, false, head, look.cap_state, state.width * look.cap_state * share, ResultsInk::pale);
    l.lines.push_back({left + look.edge, top + look.line - 0.5f, right - look.edge, top + look.line + 0.5f});

    const std::array<float, 3> columns{right - look.damage, right - look.defeated, right - look.best_hit};
    static constexpr std::array<std::string_view, 3> headings{"Damage", "Defeated", "Best hit"};
    for (std::size_t c = 0; c < columns.size(); ++c)
        put(text_of(headings[c], true), columns[c], true, top + look.column_foot, look.cap_column, look.column_room, ResultsInk::pale);

    const auto best = run_best(result);
    const std::array<std::uint8_t, 3> gold{best.damage, best.defeated, best.best_hit};
    for (std::size_t i = 0; i < rows; ++i) {
        const auto& row = result.rows[i];
        const float down = top + look.row * float(i), foot = down + look.row_foot;
        l.bars.push_back({{left + look.bar_left, down + look.bar_top, left + look.bar_left + look.bar_width, down + look.bar_top + look.bar_height}, row.slot});
        const float names_end = columns[0] - look.column_room - 4;
        const float name_end = put(text_of(row.name, false), left + look.name_left, false, foot, look.cap_row, names_end - (left + look.name_left), ResultsInk::plain);
        // (Behind a long name it is squeezed a little; behind a longer one only the menus have it.)
        if (joined_later(result, row)) {
            auto mark = text_of(kResultsJoinedLater, true);
            const float room = names_end - name_end - gap;
            if (mark.width * look.cap_state * 0.7f <= room) put(std::move(mark), name_end + gap, false, foot, look.cap_state, room, ResultsInk::pale);
        }
        const std::array<std::int64_t, 3> numbers{row.damage, row.defeated, row.best_hit};
        for (std::size_t c = 0; c < columns.size(); ++c)
            put(text_of(row.counted ? run_number_text(numbers[c]) : std::string("-"), false), columns[c], true, foot, look.cap_row, look.column_room,
                gold[c] >> i & 1 ? ResultsInk::gold : row.counted ? ResultsInk::plain : ResultsInk::pale);
        if (i + 1 < rows) l.lines.push_back({left + look.bar_left, down + look.row_line, right - look.bar_left, down + look.row_line + 1});
    }
    const float below = top + look.row_foot + look.row * float(rows - 1), edge = right - look.best_hit;
    if (record) {
        const auto gain = results_gain_text(result);
        const float room = gain.empty() ? 0 : look.column_room + gap;
        const float end = put(text_of("New best time", true), left + look.name_left, false, below + look.record_foot, look.cap_record,
                              edge - room - (left + look.name_left), ResultsInk::gold);
        if (!gain.empty()) put(text_of(gain, false), end + 2 * gap, false, below + look.record_foot, look.cap_record, edge - end - 2 * gap, ResultsInk::gold);
    } else if (!note.empty()) {
        put(text_of(note, true), left + look.name_left, false, below + look.note_foot, look.cap_note, right - look.bar_left - (left + look.name_left),
            ResultsInk::pale);
    }
    return l;
}

// ---- Its two meshes

void HudResults::build(const engine::Engine& engine, const engine::FontImage& font) {
    if (shapes_ && font_ == AddressKey(&font) && binding_ == AddressKey(font.binding.get())) return;
    font_ = AddressKey(&font);
    binding_ = AddressKey(font.binding.get());
    const float unit = capital_height(font);
    const auto layout = results_layout(*result_, clock_, look_, [&](std::string_view text, bool translate) {
        std::u16string wide;
        for (const char c : text) wide += static_cast<unsigned char>(c) < 0x80 ? char16_t(c) : u'?';
        ShownName shown = translate ? shown_weapon_name(engine, font, std::move(wide)) : ShownName{std::move(wide)};
        // (A name may have what the game's font lacks.)
        for (auto& c : shown.text)
            if (!font.glyphs.contains(std::uint32_t(c))) c = u'?';
        const float width = unit > 0 ? text_width(font, shown.text) * shown.x_scale / unit : 0.0f;
        return ResultsText{std::move(shown.text), shown.x_scale, width};
    });
    shapes_ = std::make_unique<engine::GeometryData>(shapes_of(layout, look_));
    texts_ = std::make_unique<engine::GeometryData>(texts_of(layout, font));
}

void HudResults::collect(const HudContext& hud, std::vector<HudInsert>& inserts) {
    // The HUD's own layer, once a stage while it is drawn: some bosses' end
    // scripts hide it after the cheer.
    if (!anchor_)
        if (const auto* numbers = hud.engine.get<engine::NumberCtrlManager>())
            for (int slot = 0; slot < 4 && !anchor_; ++slot)
                if (const auto* digits = drawn_item(hud.items, numbers->geometry_node("hpnm", slot))) anchor_ = hud_layer(*digits);
    const auto* font = open_ && anchor_ ? game_font(hud.engine) : nullptr;
    const float fade = alpha(hud.now);
    if (!font || !font->binding || fade <= 0) return;
    build(hud.engine, *font);
    const auto at = behind_the_hud(hud.engine, hud.items);
    const auto insert = [&](const engine::GeometryData& geometry, std::uint64_t instance) -> engine::DrawItem* {
        if (geometry.indices.empty()) return nullptr;
        HudInsert& out = inserts.emplace_back(HudInsert{nullptr, *anchor_, at});
        out.item.geometry = &geometry;
        out.item.state.modulate = Vec4f{1, 1, 1, fade};
        out.item.instance = instance;
        return &out.item;
    };
    insert(*shapes_, 0x524553554C5453ull); // ("RESULTS")
    if (auto* texts = insert(*texts_, 0x524553554C5454ull)) {
        texts->state.texture = font->binding.get();
        texts->state.texture_enabled = true;
    }
}

} // namespace dw4::game
