// The weapon shop's preview (weapon_preview.hpp).
// Without game data: that a normal run shows no panel yet, where the panel
// stands in 4:3 and in widescreen, how the game's window stretches, how a name
// breaks, how one or two weapons share the room (every corner of every turn
// stays in it).
// With the game data (argument 1; argument 2 runs one part alone):
// - shop: the real buy list, scrolled and paged as fast as the pad allows (the
//   stock of a level 50 Agumon), then line by line with every weapon of the
//   table in stock. What the panel shows is held against what the list itself
//   prints beside the cursor and against the weapon table and package that name
//   leads to, never against SubWindowManager::shop_row(), which the preview
//   reads.
// - alone: all 74 weapon packages, through many moments of their turn and of
//   their own motion, inside the panel in 16:9 and 4:3: nothing is cut at the
//   edge of the model's picture, nothing covers the frame or the name.
// - held: every form with every weapon it can hold, the same, from several
//   opening moments of the idle motion; both of them stand there each time.
// - damaged: packages with bad references, a ring of nodes, corners that are no
//   numbers, a cut file and random damage: the picture goes on, the name
//   stands there, and a package is tried once.
#include "weapon_preview.hpp"

#include "presence_data.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/igb_document.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace dw4::engine;
using namespace dw4::game;
namespace b = dw4::pad_button;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
bool near(float a, float b, float tolerance = 1e-3f) { return std::abs(a - b) <= tolerance; }

// Nobody gets the panel by accident. (The settings' row for it replaces this.)
void normal_run() { check(weapon_preview_look(false) == WeaponPreviewLook::off, "a normal run shows no preview yet"); }

// The shop's windows and the button help, measured on their meshes.
constexpr float kPriceRight = 238, kHelpBottom = 156, kMessageTop = -125.5f;

void panel() {
    for (const float half : {320.0f, 384.0f, 426.7f, 560.0f}) {
        const auto r = weapon_panel(half);
        check(r.left > kPriceRight && r.top < kHelpBottom && r.bottom > kMessageTop, "beside the prices, below the help, above the message");
        check(r.right <= half - 8 && r.width() >= 60 && r.width() <= 180, "inside the picture, " + std::to_string(r.width()) + " wide");
        const auto a = panel_areas(r);
        check(a.pad >= 3 && a.room.left - a.pad >= r.left + 4 && a.room.right + a.pad <= r.right - 4 && a.room.top + a.pad <= r.top - 4,
              "the model's room keeps off the frame line");
        check(a.room.bottom - a.pad >= a.name.top && a.name.bottom >= r.bottom + 4 && a.name.height() >= 19.0f * float(a.name_lines), "and stands above the name");
    }
    check(weapon_panel(426.7f).width() > 2 * weapon_panel(320).width(), "widescreen gives it more room");
}

void stretch() {
    // A window 40 x 30 whose corners are 8 units: the corners keep their size.
    GeometryData window;
    for (const float x : {0.0f, 8.0f, 32.0f, 40.0f})
        for (const float y : {0.0f, 8.0f, 22.0f, 30.0f}) window.positions.push_back({x, y, 10});
    const auto out = stretch_window(window, {100, -50, 300, 90});
    check(near(out.positions[0].x, 100) && near(out.positions[0].y, -50), "the lower left corner");
    check(near(out.positions[5].x, 108) && near(out.positions[5].y, -42), "its inner corner 8 units further");
    check(near(out.positions[10].x, 292) && near(out.positions[10].y, 82) && near(out.positions[15].x, 300) && near(out.positions[15].y, 90),
          "the upper right corner the same");
}

// A line of quads: 'x' a glyph 10 wide, ' ' a space.
GeometryData quads(const std::string& text, std::vector<bool>& spaces) {
    GeometryData line;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const float x = float(i) * 10;
        line.positions.insert(line.positions.end(), {{x, 12, 0}, {x + 10, 12, 0}, {x + 10, 0, 0}, {x, 0, 0}});
        line.texcoords.insert(line.texcoords.end(), 8, 0.5f);
        spaces.push_back(text[i] == ' ');
    }
    return line;
}
PanelRect box(const GeometryData& g) {
    PanelRect r{1e9f, 1e9f, -1e9f, -1e9f};
    for (const auto& p : g.positions) r = {std::min(r.left, p.x), std::min(r.bottom, p.y), std::max(r.right, p.x), std::max(r.top, p.y)};
    return r;
}

void names() {
    const PanelRect wide{0, 0, 200, 20}, narrow{0, 0, 80, 40};
    std::vector<bool> spaces;
    const auto line = quads("xxxxxxx xxxx x", spaces);
    const auto one = wrap_line(line, spaces, wide, 19, 1);
    check(one.positions.size() == 12 * 4 && one.indices.size() == 12 * 6, "every glyph, no quads for the spaces");
    check(near(box(one).width(), 140) && near(box(one).height(), 12) && near(box(one).left, 30), "it fits: one line in its own size, centred");
    const auto two = wrap_line(line, spaces, narrow, 19, 2);
    check(near(box(two).width(), 70) && near(box(two).height(), 12 + 19), "too long: two lines, broken where the longer one is shortest");
    const auto squeezed = wrap_line(line, spaces, {0, 0, 35, 40}, 19, 2);
    check(near(box(squeezed).width(), 35), "still too long: shrunk to the area");
    check(wrap_line(GeometryData{}, {}, wide, 19, 1).positions.empty(), "an empty line");
}

// A body's whole turn in its layout, drawn point by point with the preview's
// own matrices: the edges of its two end circles (or of `body.rim`).
PanelRect drawn_turn(const std::vector<TurningBody>& bodies, const PreviewLayout& l) {
    PanelRect r{1e9f, 1e9f, -1e9f, -1e9f};
    const float down = std::sin(kPreviewPitch), flat = std::cos(kPreviewPitch), lean = std::sin(l.lean), up = std::cos(l.lean);
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        auto circles = bodies[i].rim;
        if (circles.empty()) circles = {{bodies[i].radius, -bodies[i].half_height}, {bodies[i].radius, bodies[i].half_height}};
        for (const auto& [radius, height] : circles)
            for (int k = 0; k < 720; ++k) {
                const float angle = float(k) * 3.14159265f / 360;
                const float a = radius * std::cos(angle), z = radius * std::sin(angle) + l.at[i].z;
                const float x = a * up + height * lean + l.at[i].x, y = height * up - a * lean + l.at[i].y;
                const float lens = l.scale * l.distance / (l.distance - y * down - z * flat);
                r = {std::min(r.left, x * lens + l.shift_x), std::min(r.bottom, (y * flat - z * down) * lens + l.shift_y),
                     std::max(r.right, x * lens + l.shift_x), std::max(r.top, (y * flat - z * down) * lens + l.shift_y)};
            }
    }
    return r;
}

void layouts() {
    const TurningBody sword{2, 7}, gun{6, 3};
    const auto fits = [](const std::vector<TurningBody>& bodies, float width, float height, bool may_lean = true) {
        const auto l = layout_bodies(bodies, width, height, may_lean);
        const auto r = drawn_turn(bodies, l);
        const std::string room = std::to_string(int(width)) + " x " + std::to_string(int(height));
        check(l.scale > 0 && r.left >= width * -0.5f - 0.05f && r.right <= width * 0.5f + 0.05f && r.bottom >= height * -0.5f - 0.05f &&
                  r.top <= height * 0.5f + 0.05f, "the whole turn stays inside " + room);
        check(r.width() > width * 0.995f || r.height() > height * 0.995f, "and fills " + room + " in one direction");
        check(near(r.width(), l.width, 0.1f) && near(r.height(), l.height, 0.1f), "the layout knows its size");
        return l;
    };
    TurningBody hook{3, 6};
    hook.rim = {{0.4f, -6}, {3, 2}, {2, 5}, {0, 6}};
    for (const auto& [width, height] : {std::pair{150.0f, 220.0f}, std::pair{56.0f, 212.0f}}) {
        for (const auto& body : {sword, gun, hook, TurningBody{1.5f, 5.5f}, TurningBody{7.5f, 10}}) {
            (void)fits({body}, width, height);
            const auto pair = fits({body, body}, width, height);
            check(near(pair.at[0].x, -pair.at[1].x) && near(pair.at[0].y, -pair.at[1].y), "a pair stands around the middle");
        }
    }
    check(fits({sword}, 150, 220).lean > 0 && fits({sword}, 50, 200).lean < fits({sword}, 150, 220).lean, "a slender one leans where there is room");
    check(fits({sword}, 150, 220, false).lean == 0, "a figure never leans");
    const auto swords = fits({sword, sword}, 150, 220), guns = fits({gun, gun}, 50, 200);
    check(near(swords.at[0].y, swords.at[1].y) && swords.at[1].x - swords.at[0].x > 4, "swords stand beside each other");
    check(near(guns.at[0].x, guns.at[1].x) && guns.at[0].y - guns.at[1].y > 6, "guns above each other in a narrow panel");
    // Two hammers: thin handles, wide heads. One stands higher, and at no
    // height do the two meet.
    TurningBody hammer{4, 7};
    hammer.slices.fill(0.5f);
    for (std::size_t i = 10; i < 14; ++i) hammer.slices[i] = 4;
    const auto hammers = fits({hammer, hammer}, 150, 200);
    check(hammers.at[0].y > hammers.at[1].y && hammers.scale > 1.1f * fits({{4, 7}, {4, 7}}, 150, 200).scale, "hammers stand a step apart and larger");
    for (float y = -7; y <= 7; y += 0.1f)
        if (const float other = y + hammers.at[1].y - hammers.at[0].y; std::abs(other) <= 7)
            check(hammer.radius_at(y) + hammer.radius_at(other) < hammers.at[1].x - hammers.at[0].x, "the hammers never meet");
    check(near(hook.radius_at(2), 3) && near(hook.radius_at(-2), 1.7f) && near(hook.radius_at(-6), 0.4f), "a body's outline between its circles");
}

// ------------------------------------------------- with the game's own data

// What a model's pictures covered, in the 2D layers' units, and the edges they
// are cut at (their own viewport).
struct Covered {
    PanelRect box{1e9f, 1e9f, -1e9f, -1e9f}, edge{-1e9f, -1e9f, 1e9f, 1e9f};
};
PanelRect common(const PanelRect& a, const PanelRect& b) {
    return {std::max(a.left, b.left), std::max(a.bottom, b.bottom), std::min(a.right, b.right), std::min(a.top, b.top)};
}
// An item as it is drawn (skinned like the shader).
void add_drawn(const DrawItem& item, Covered& covered) {
    const auto& g = *item.geometry;
    const auto& viewport = item.state.viewport.value();
    const Mat4 to_clip = item.state.view.value_or(Mat4{}) * item.state.projection.value();
    const bool skinned = item.palette && !item.palette->empty() && g.weight_count > 0;
    covered.edge = common(covered.edge, {float(viewport[0]) - 320, 240 - float(viewport[1] + viewport[3]), float(viewport[0] + viewport[2]) - 320,
                                         240 - float(viewport[1])});
    auto& r = covered.box;
    for (std::size_t v = 0; v < g.positions.size(); ++v) {
        Vec3f p = g.positions[v];
        if (skinned) {
            Vec3f sum{};
            for (std::size_t k = v * g.weight_count; k < (v + 1) * g.weight_count; ++k)
                if (g.weights[k] != 0) sum = sum + transform_point(p, (*item.palette)[g.blend_indices[k]]) * g.weights[k];
            p = sum;
        }
        p = transform_point(p, item.model);
        const float w = p.x * to_clip(0, 3) + p.y * to_clip(1, 3) + p.z * to_clip(2, 3) + to_clip(3, 3);
        const Vec3f q = transform_point(p, to_clip);
        if (!(w > 0)) throw std::runtime_error("a corner behind the camera");
        const float x = float(viewport[0]) + (q.x / w + 1) * 0.5f * float(viewport[2]) - 320;
        const float y = 240 - float(viewport[1]) - (1 - q.y / w) * 0.5f * float(viewport[3]);
        r = {std::min(r.left, x), std::min(r.bottom, y), std::max(r.right, x), std::max(r.top, y)};
    }
}

// The panel in a picture: what the preview added to the engine's list.
struct Panel {
    const DrawItem* window{};
    std::vector<const DrawItem*> model;
    const DrawItem* name{};
};
Panel panel_of(const std::vector<DrawItem>& items, const std::vector<DrawItem>& picture) {
    Panel panel;
    if (picture.size() <= items.size()) return panel;
    std::size_t at = 0;
    while (at < items.size() && picture[at].geometry == items[at].geometry && picture[at].node == items[at].node) ++at;
    const std::size_t end = at + picture.size() - items.size();
    panel.window = &picture[at++];
    // (The model stands between the two pictures of the depth mask.)
    if (at < end && !picture[at].state.color_write) {
        for (++at; at < end && picture[at].state.color_write; ++at) panel.model.push_back(&picture[at]);
        ++at;
    }
    if (at < end) panel.name = &picture[at++];
    check(at == end, "the frame, the model, the name and nothing else");
    return panel;
}

// A text line as the cells of the font's picture its glyphs show (spaces left
// out): what a player reads, taken from the drawn geometry.
using Cells = std::vector<std::pair<float, float>>;

struct Shop {
    std::unique_ptr<Engine> engine;
    std::unique_ptr<WeaponPreview> preview = std::make_unique<WeaponPreview>();
    std::vector<DrawItem> items;
    FrameCamera camera;
    Vec4f clear{};
    ShadowFrame shadow;
    const std::vector<DrawItem>* picture{};
    WeaponPreviewLook look = WeaponPreviewLook::alone;
    double longest{};
    std::string longest_at;
    // The buy list's pictures: with the row's weapon and name, with the name
    // alone (the model still loads), without both (a page turns, the panel
    // opens), of another weapon than the list prints or, held, without the
    // Digimon that can hold it; with that Digimon.
    std::size_t right{}, name_alone{}, blank{}, wrong{}, with_digimon{}, released{};
    std::map<std::string, std::vector<std::vector<Vec3f>>> shapes; // by package: its geometries' corners
    std::map<Cells, std::string> model_by_name;                    // the weapon table: NAME to MODEL
    std::set<Cells> agumon_holds;                                  // and the names whose SOUBI lists the player's Agumon
    std::filesystem::path folder = std::filesystem::temp_directory_path() / "dw4_weapon_preview_tests";

    ~Shop() {
        engine.reset();
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    }

    SubWindowManager& windows() { return *engine->get<SubWindowManager>(); }
    const DatabaseManager& tables() { return *engine->get<DatabaseManager>(); }

    // ---- what the list itself prints
    Cells cells_of(const GeometryData& line) {
        const auto& space = font().glyphs.at(U' ');
        Cells cells;
        for (std::size_t q = 0; q + 7 < line.texcoords.size(); q += 8)
            if (line.texcoords[q] != space.u0 || line.texcoords[q + 1] != space.v1) cells.emplace_back(line.texcoords[q], line.texcoords[q + 1]);
        return cells;
    }
    const FontImage& font() { return *engine->get<TextCtlManager>()->font("NORMAL"); }
    void read_table() {
        const int species = engine->get<GameSystem>()->players[0].stats.species;
        check(form_by_species(species) && form_by_species(species)->model == std::string_view("p_agumon"), "the player is an Agumon");
        for (int record = 0; record < 276; ++record) {
            Cells cells;
            for (const char16_t c : decode_game_text(tables().text("weapon", record, "NAME")))
                if (const auto glyph = font().glyphs.find(c); c != u' ' && glyph != font().glyphs.end()) cells.emplace_back(glyph->second.u0, glyph->second.v1);
            const auto model = tables().text("weapon", record, "MODEL");
            const bool holds = std::uint32_t(tables().number("weapon", record, "SOUBI").value_or(0)) & (1u << species);
            const auto [known, fresh] = model_by_name.emplace(cells, model);
            check(!cells.empty() && (fresh || (known->second == model && agumon_holds.contains(cells) == holds)),
                  "weapon " + std::to_string(record) + " has a name of its own");
            if (holds) agumon_holds.insert(cells);
        }
    }
    // The name beside the list's cursor in the engine's own picture.
    Cells printed() {
        for (const auto& menu : engine->get<SelectCtrlManager>()->open_selects()) {
            if (menu.name != "i_stcursor01" || !menu.vertical) continue;
            char name[16];
            std::snprintf(name, sizeof name, "font%03d", menu.cursor);
            for (const auto& item : items) {
                const auto line = item.geometry ? engine->get<TextCtlManager>()->line_of(item.geometry) : std::nullopt;
                if (line && line->layer == "STWINFONT14" && line->name == name) return cells_of(*item.geometry);
            }
        }
        return {};
    }
    // The corners of every geometry in a package, read here by itself.
    const std::vector<std::vector<Vec3f>>& shapes_of(const std::string& package) {
        const auto [known, fresh] = shapes.try_emplace(package);
        if (fresh) {
            const auto document = dw4::read_igb_document(engine->resources().read("_common/" + package + ".igb"));
            for (const auto& object : document.objects)
                if (document.is_a(object, "igGeometryAttr")) known->second.push_back(decode_geometry(ObjectView(&document, object.reference_index)).positions);
        }
        return known->second;
    }
    bool drawn_from(const DrawItem& item, const std::string& package) {
        const auto same = [](const Vec3f& a, const Vec3f& b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
        for (const auto& shape : shapes_of(package))
            if (std::equal(shape.begin(), shape.end(), item.geometry->positions.begin(), item.geometry->positions.end(), same)) return true;
        return false;
    }
    // This picture's panel against the list beside it.
    void compare() {
        const auto panel = panel_of(items, *picture);
        const auto row = printed();
        const auto entry = model_by_name.find(row);
        const std::string model = entry == model_by_name.end() ? std::string() : entry->second;
        if (panel.name && cells_of(*panel.name->geometry) != row) ++wrong;
        if (!panel.model.empty()) {
            // Held, the Digimon stands there exactly when it can hold the weapon.
            const bool with_figure = look == WeaponPreviewLook::held && agumon_holds.contains(row);
            std::size_t weapon = 0, figure = 0;
            bool only = !model.empty() && preview->shown() == model;
            for (const auto* item : panel.model) {
                const bool of_weapon = only && drawn_from(*item, model);
                const bool of_figure = only && !of_weapon && with_figure && drawn_from(*item, "p_agumon");
                weapon += of_weapon;
                figure += of_figure;
                only = of_weapon || of_figure;
            }
            if (!only || !weapon || (with_figure && !figure)) ++wrong;
            with_digimon += figure > 0;
        }
        if (model.empty()) return; // (no list, or a line that is no weapon)
        ++(panel.name && !panel.model.empty() ? right : panel.name ? name_alone : blank);
    }

    void step(std::uint32_t buttons = 0) {
        std::array<dw4::PadSample, 4> pads{};
        pads[0].connected = true;
        pads[0].buttons = buttons;
        engine->step(pads);
        if (engine->held()) return;
        engine->render(items, camera, clear, &shadow);
        show(double(engine->frame()) * dw4::engine::kFieldSeconds, 426.7f);
        if (!model_by_name.empty()) compare();
    }
    void show(double seconds, float half_width) {
        const std::size_t before = items.size(), built = preview->built();
        const auto start = std::chrono::steady_clock::now();
        picture = &preview->add(*engine, items, seconds, half_width, look);
        const double cost = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        if (cost > longest) longest = cost, longest_at = preview->shown();
        check(items.size() == before, "the engine's list stays as it is");
        check(preview->built() <= built + 1, "at most one package built or motion measured in a picture");
        released += preview->take_released().size();
    }
    // The lobby's weapon shop stage with a level 50 Agumon.
    void start(const std::string& data) {
        const auto cards = folder / "cards";
        for (const char* card : {"Card A", "Card B"}) std::filesystem::create_directories(cards / card);
        engine = std::make_unique<Engine>(data);
        engine->set_card_root(cards);
        CardSetting none;
        none.mode = CardSetting::Mode::none;
        engine->set_card_setting(0, none);
        engine->set_card_setting(1, none);
        engine->cheats() = Cheats{};
        engine->cheats().fast_loading = true;
        engine->set_port_events(false);
        auto& sys = *engine->get<GameSystem>();
        sys.direct_start = true;
        sys.players[0].digimon = "p_agumon";
        sys.players[0].joined = true;
        for (std::size_t slot = 1; slot < sys.players.size(); ++slot) sys.players[slot].joined = false;
        sys.ninzu = 1;
        engine->request_stage("stagml13");
        const auto* models = engine->get<ModelCtrlManager>();
        int frames = 0;
        for (; frames < 6000; ++frames) {
            step();
            const auto* self = models->player(0);
            if (!engine->loading() && engine->stage_active() && self && self->generated) break;
        }
        check(frames < 6000, "the stage is up");
        idle(240); // (its fade-in)
        read_table();
    }
    void open_menu() {
        Packet open;
        open.strings = {"WPU"};
        open.ints.push_back(0);
        engine->messenger().send(*engine, "SUBWND", std::nullopt, -1, "GENERATE", open);
        idle(120);
        check(!windows().shop_row() && picture == &items, "the shop's menu: no panel");
    }
    void open_buy_list() {
        step(b::a);
        idle(90);
        check(bool(windows().shop_row()), "the buy list is open");
    }
    void open_list() {
        open_menu();
        open_buy_list();
    }
    void close_shop() {
        for (int i = 0; i < 6 && windows().window_open(); ++i) {
            step(b::b);
            idle(90);
        }
    }
    void idle(int frames) {
        for (int i = 0; i < frames; ++i) step();
    }
    std::string printed_model() {
        const auto found = model_by_name.find(printed());
        return found == model_by_name.end() ? std::string() : found->second;
    }
    // The loader gets real time, as between two pictures.
    void settle() {
        for (int i = 0; i < 100 && preview->shown() != printed_model(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            step();
        }
    }

    // ---- any weapon in the list's first row (the engine stands still)
    double now{};
    void restart() { // a preview that knows nothing yet, its panel open
        preview = std::make_unique<WeaponPreview>();
        now = double(engine->frame()) * dw4::engine::kFieldSeconds;
        picture = &items;
        for (int i = 0; i < 10; ++i) show(now += 0.05, 426.7f);
    }
    void put(int record) { (*windows().shop_stock(6))[std::size_t(windows().shop_row()->row)] = ItemDevice{0, record}; }
    // Until the row's model stands there (or, without one, `tries` pictures).
    bool load(double seconds, float half_width, const std::string& model, int tries = 400) {
        for (int i = 0; i < tries; ++i) {
            show(seconds, half_width);
            if (preview->shown() == model) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    }
};

void shop(Shop& s, WeaponPreviewLook look) {
    s.look = look;
    s.preview = std::make_unique<WeaponPreview>();
    s.right = s.name_alone = s.blank = s.wrong = s.released = 0;
    s.longest = 0;
    s.step();
    check(s.picture == &s.items && s.preview->shown().empty() && s.preview->kept() == 0, "no shop: the list itself, nothing loaded");
    s.open_list();
    s.settle();
    check(!s.printed_model().empty() && s.preview->shown() == s.printed_model() && s.picture->size() > s.items.size(),
          "the panel shows the weapon the first line names");
    // As fast as the pad allows: down through the page, page after page.
    s.right = s.name_alone = s.blank = s.with_digimon = 0;
    std::set<std::string> weapons;
    std::set<int> rows;
    int turns = 0;
    std::string page;
    for (int i = 0; i < 1500; ++i) {
        s.step(i % 5 < 2 ? (i % 200 < 10 ? b::right : b::down) : 0);
        if (!s.preview->shown().empty()) weapons.insert(s.preview->shown());
        const auto row = s.windows().shop_row();
        rows.insert(row ? row->row : -1);
        if (const std::string now = std::to_string(row ? row->row / 12 : -1); now != page) page = now, ++turns;
    }
    check(s.wrong == 0, std::to_string(s.wrong) + " pictures with another name or model than the line beside the cursor, or without the Digimon");
    check(rows.size() > 12 && weapons.size() > 2, std::to_string(rows.size()) + " lines, " + std::to_string(weapons.size()) + " weapons seen");
    check(s.right + s.name_alone + s.blank == 1500, "the list was open in every picture");
    check((s.with_digimon > 0) == (look == WeaponPreviewLook::held), std::to_string(s.with_digimon) + " pictures with the Digimon");
    check(s.blank <= std::size_t(2 * turns), std::to_string(s.blank) + " pictures without a name in " + std::to_string(turns) + " page turns");
    std::cout << (look == WeaponPreviewLook::held ? "shop, held: " : "shop, alone: ") << rows.size() << " lines, " << weapons.size()
              << " weapons; of 1500 pictures of the open list " << s.right << " with the line's weapon and name (" << s.with_digimon << " in the Digimon's hands), " << s.name_alone
              << " with the name before its model, " << s.blank << " empty (" << turns << " pages); longest " << s.longest << " ms (" << s.longest_at << ")\n";
    s.settle();
    check(s.preview->shown() == s.printed_model(), "the last line's weapon stands there");
    check(s.preview->kept() <= WeaponPreview::kMaxWeapons, "the cache keeps its limit");
    // A sold-out line shows nothing.
    const auto row = *s.windows().shop_row();
    const auto kept = (*row.stock)[std::size_t(row.row)];
    auto& stock = *s.windows().shop_stock(6);
    stock[std::size_t(row.row)] = ItemDevice{3, 185};
    s.show(double(s.engine->frame()) * dw4::engine::kFieldSeconds, 426.7f);
    const auto sold = panel_of(s.items, *s.picture);
    check(sold.window && sold.model.empty() && !sold.name && s.preview->shown().empty(), "a sold-out line: the panel stands empty");
    stock[std::size_t(row.row)] = kept;
    // Off: the list itself, whatever stood there.
    WeaponPreview off;
    check(&off.add(*s.engine, s.items, 1, 320, WeaponPreviewLook::off) == &s.items && off.kept() == 0, "off: the list itself");
    const std::size_t loaded = s.preview->kept();
    s.close_shop();
    check(!s.windows().shop_row() && s.picture == &s.items && s.preview->kept() == 0 && s.released >= loaded, "closed: everything goes");
    check(s.wrong == 0, "never another weapon than the list names");
}

// Every weapon of the table, nine pages of it in stock at a time: the list
// prints them, the panel shows what stands beside the cursor.
void whole_table(Shop& s) {
    s.look = WeaponPreviewLook::alone;
    s.preview = std::make_unique<WeaponPreview>();
    s.right = s.name_alone = s.blank = s.wrong = 0;
    std::set<Cells> names;
    std::set<std::string> weapons;
    for (int first = 0; first < 276; first += 108) {
        s.open_menu();
        auto& stock = *s.windows().shop_stock(6);
        const auto own = stock;
        stock.clear();
        for (int record = first; record < std::min(first + 108, 276); ++record) stock.emplace_back(ItemDevice{0, record});
        s.open_buy_list();
        for (std::size_t page = 0; page < (stock.size() + 11) / 12; ++page) {
            for (int line = 0; line < 12; ++line) {
                s.settle();
                check(!s.printed_model().empty() && s.preview->shown() == s.printed_model(), "the weapon the line names, " + s.printed_model());
                names.insert(s.printed());
                weapons.insert(s.preview->shown());
                for (int i = 0; i < 12; ++i) s.step(i < 2 ? b::down : 0);
            }
            for (int i = 0; i < 30; ++i) s.step(i < 2 ? b::right : 0);
        }
        stock = own;
        s.close_shop();
    }
    check(s.wrong == 0, std::to_string(s.wrong) + " pictures with another name or model than the line beside the cursor");
    check(names.size() == s.model_by_name.size(), std::to_string(names.size()) + " of " + std::to_string(s.model_by_name.size()) + " names seen");
    std::cout << "shop, the whole table: " << names.size() << " names, " << weapons.size() << " models, each the one of the line beside the cursor ("
              << s.right << " pictures, " << s.name_alone << " with the name before its model)\n";
}

// ------------------------------------------------------------------- sweeps

// What is left of the panel inside its frame line and above the name's lines
// (one in widescreen, two in 4:3), by the game's own measures, not by
// panel_areas: a model that reaches past it covers something. (Its picture
// may end before that: Covered::edge.)
PanelRect free_of(float half_width) {
    const auto r = weapon_panel(half_width);
    return {r.left + 5, r.bottom + 4 + (r.width() < 120 ? 2 * 19.0f : 19.0f), r.right - 5, r.top - 5};
}
struct Sweep {
    std::size_t shown{}, pictures{};
    std::vector<std::string> cut;
    float least_fill = 9;
    std::string least;
    // `covered`: by all of one weapon's pictures in one format.
    void close(const std::string& what, float half_width, const Covered& covered) {
        const auto& box = covered.box;
        const auto free = common(free_of(half_width), covered.edge);
        ++shown;
        const float over = std::max({free.left - box.left, box.right - free.right, free.bottom - box.bottom, box.top - free.top});
        const std::string where = what + (half_width > 330 ? " in 16:9" : " in 4:3");
        if (over > 0) cut.push_back(where + " by " + std::to_string(over));
        const float fill = std::max(box.width() / free.width(), box.height() / free.height());
        if (fill < least_fill) least_fill = fill, least = where;
        if (std::getenv("DW4_TRACE_WEAPON_PREVIEW")) std::printf("%-46s %6.1f x %6.1f\n", where.c_str(), box.width(), box.height());
    }
    void report(const std::string& name, float least_allowed) {
        std::cout << name << ": " << shown << " cases, " << pictures << " pictures, " << cut.size() << " leave the panel; the smallest fills "
                  << int(least_fill * 100) << " % of it in one direction (" << least << ")\n";
        for (std::size_t i = 0; i < cut.size() && i < 12; ++i) std::cout << "  cut: " << cut[i] << "\n";
        check(cut.empty(), std::to_string(cut.size()) + " of " + std::to_string(shown) + " are cut");
        check(least_fill >= least_allowed, least + " fills only " + std::to_string(least_fill));
    }
};
// Seconds since the opening: every direction of the turn evenly, each at
// another place of the motion (whole turns at random in between).
double moment(int i) {
    static std::mt19937 random(4);
    const double turn = 2 * 3.14159265358979 / double(kPreviewTurn);
    return (std::fmod(double(i) * 0.6180339887, 1.0) + double(random() % 60)) * turn;
}

// Weapons whose width keeps them small in 4:3: how high they stand there at
// least, about 2 % below today's size. The first one needs the whole width of
// the room, the others the search for their tilt (86, 91 and 83 without it).
const std::map<std::string, float> kLeastHeight{{"w_axe03", 67.0f}, {"w_dagger04", 114.5f}, {"w_katana04", 124.0f}, {"w_sword04", 87.5f}};

void alone(Shop& s) {
    s.look = WeaponPreviewLook::alone;
    s.longest = 0;
    // Every weapon package of the disc by the name a table row has for it;
    // one that no row names takes the place of another one's file.
    std::map<std::string, int> records;
    for (int record = 0; record < 276; ++record) records.emplace(s.tables().text("weapon", record, "MODEL"), record);
    std::vector<std::string> packages;
    for (const auto& resource : s.engine->resources().catalog().resources) {
        const std::string_view path = resource.logical_path;
        if (path.starts_with("_common/w_") && path.ends_with(".igb") && resource.location) packages.emplace_back(path.substr(8, path.size() - 12));
    }
    check(packages.size() == 74, std::to_string(packages.size()) + " weapon packages");
    Sweep sweep;
    for (const auto& package : packages) {
        std::string model = package;
        if (!records.contains(model)) {
            check(package == "w_sp0203", package + " is the one without a row");
            model = "w_maul01";
            auto bytes = s.engine->resources().read("_common/" + package + ".igb");
            for (auto at = bytes.begin(); (at = std::search(at, bytes.end(), package.begin(), package.end())) != bytes.end();) at = std::copy(model.begin(), model.end(), at);
            std::filesystem::create_directories(s.folder / "mod/_common");
            std::ofstream(s.folder / "mod/_common" / (model + ".igb"), std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
            s.engine->set_resource_overrides({s.folder / "mod"});
        }
        s.restart();
        s.put(records.at(model));
        for (const float half : {426.7f, 320.0f}) {
            check(s.load(s.now, half, model), package + " is there");
            Covered covered;
            for (int i = 0; i < 160; ++i) {
                s.show(s.now + moment(i), half);
                ++sweep.pictures;
                for (const auto* item : panel_of(s.items, *s.picture).model) add_drawn(*item, covered);
            }
            sweep.close(package, half, covered);
            if (const auto least = kLeastHeight.find(package); half < 330 && least != kLeastHeight.end())
                check(covered.box.height() >= least->second, package + " in 4:3 is only " + std::to_string(covered.box.height()) + " high");
        }
        s.engine->set_resource_overrides({});
    }
    std::filesystem::remove_all(s.folder / "mod");
    std::cout << "alone: the longest picture " << s.longest << " ms (" << s.longest_at << ")\n";
    sweep.report("alone", 0.85f);
}

void held(Shop& s) {
    s.look = WeaponPreviewLook::held;
    s.longest = 0;
    auto& species = s.engine->get<GameSystem>()->players[0].stats.species;
    const int own = species;
    std::map<std::string, int> records;
    for (int record = 0; record < 276; ++record) records.emplace(s.tables().text("weapon", record, "MODEL"), record);
    std::map<std::tuple<int, std::string, float>, Covered> cases;
    // (By opening moment first, then by form: a weapon comes back to a form
    // only after others, so each time counts as a new opening.)
    Sweep sweep;
    s.restart();
    for (const double opening : {0.0, 0.55, 1.25, 2.1}) {
        for (int form = 0; form < 16; ++form) {
            species = form;
            const std::string figure(form_by_species(form)->model);
            for (const auto& [model, record] : records) {
                if (!(std::uint32_t(s.tables().number("weapon", record, "SOUBI").value_or(0)) & (1u << form))) continue;
                s.put(record);
                const double from = s.now += 500 + opening;
                check(s.load(from, 426.7f, model), model + " is there");
                for (const float half : {426.7f, 320.0f}) {
                    auto& covered = cases[{form, model, half}];
                    for (int i = 0; i < 12; ++i) {
                        s.show(from + moment(i), half);
                        ++sweep.pictures;
                        const auto panel = panel_of(s.items, *s.picture);
                        const auto there = [&](const std::string& package) {
                            return std::any_of(panel.model.begin(), panel.model.end(), [&](const auto* item) { return s.drawn_from(*item, package); });
                        };
                        check(there(figure), figure + " is missing behind its " + model);
                        check(there(model), figure + " stands there without " + model);
                        for (const auto* item : panel.model) add_drawn(*item, covered);
                    }
                }
            }
        }
    }
    species = own;
    for (const auto& [key, covered] : cases)
        sweep.close(std::string(form_by_species(std::get<0>(key))->model) + " with " + std::get<1>(key), std::get<2>(key), covered);
    check(sweep.shown == 2 * 928, std::to_string(sweep.shown / 2) + " forms with weapons");
    std::cout << "held: the longest picture " << s.longest << " ms (" << s.longest_at << ")\n";
    sweep.report("held", 0.80f);
}

// ----------------------------------------------------------------- damaged

struct Damaged {
    Shop& s;
    std::filesystem::path folder = s.folder / "damaged/_common";
    int record{};
    std::string model;

    explicit Damaged(Shop& shop) : s(shop) {
        std::filesystem::create_directories(folder);
        s.engine->set_resource_overrides({s.folder / "damaged"});
        for (; record < 276 && model != "w_sword02"; ++record) model = s.tables().text("weapon", record, "MODEL");
        --record;
    }
    ~Damaged() {
        s.engine->set_resource_overrides({});
        std::error_code error;
        std::filesystem::remove_all(s.folder / "damaged", error);
    }
    std::vector<std::uint8_t> read(const std::string& package) {
        s.engine->set_resource_overrides({});
        auto bytes = s.engine->resources().read("_common/" + package + ".igb");
        s.engine->set_resource_overrides({s.folder / "damaged"});
        return bytes;
    }
    void write(const std::string& package, const std::vector<std::uint8_t>& bytes) {
        std::ofstream(folder / (package + ".igb"), std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    }
    // The panel over the damaged package: `pictures` drawn, none of them ends
    // anything; true when a model stood there.
    bool drawn(int pictures) {
        s.restart();
        s.put(record);
        for (int i = 0; i < pictures; ++i) {
            s.show(s.now += 0.02, i % 2 ? 426.7f : 320.0f);
            const auto panel = panel_of(s.items, *s.picture);
            check(panel.window && panel.name, "the frame and the name are there");
            if (s.preview->shown().empty()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return !s.preview->shown().empty();
    }
};

// An object of the package and where a field's bytes lie in the file.
std::size_t offset_of(const dw4::IgbDocument& document, const dw4::IgbObject& object, std::uint16_t slot) { return document.field(object, slot)->offset; }

void damaged(Shop& s) {
    Damaged d(s);
    const auto whole = d.read(d.model);
    const auto document = dw4::read_igb_document(whole);
    const auto put = [](std::vector<std::uint8_t>& bytes, std::size_t at, std::uint32_t value) {
        for (std::size_t i = 0; i < 4; ++i) bytes.at(at + i) = std::uint8_t(value >> (8 * i));
    };
    // The first list of nodes: its elements lie in a memory block, which the
    // parser takes as it is.
    std::size_t element = 0;
    std::uint32_t parent = 0;
    for (const auto& object : document.objects) {
        if (!document.is_a(object, "igGroup") || element) continue;
        const ObjectView view(&document, object.reference_index);
        const auto children = view.list(7);
        if (children.empty() || !children[0]) continue;
        element = std::size_t(view.ref(7).memory(4).data() - document.bytes().data());
        parent = object.reference_index;
    }
    check(element > 0, "a node with children");
    for (const auto look : {WeaponPreviewLook::alone, WeaponPreviewLook::held}) {
        s.look = look;
        const std::string how = look == WeaponPreviewLook::held ? ", held" : ", alone";
        d.write(d.model, whole);
        check(d.drawn(60) && s.preview->failures() == 0, "the whole package shows its weapon" + how);
        const auto fails = [&](const std::string& what, const std::vector<std::uint8_t>& bytes) {
            d.write(d.model, bytes);
            check(!d.drawn(60), what + ": no model" + how);
            check(s.preview->failures() == 1, what + ": tried once, not in every picture (" + std::to_string(s.preview->failures()) + ")" + how);
            // The next row's weapon is not touched by it, and coming back does not try again.
            s.put(0);
            check(s.load(s.now += 0.02, 426.7f, s.tables().text("weapon", 0, "MODEL")), what + ": the next weapon stands there" + how);
            s.put(d.record);
            for (int i = 0; i < 5; ++i) s.show(s.now += 0.02, 426.7f);
            check(s.preview->shown().empty() && s.preview->failures() == 1, what + ": still tried once" + how);
        };
        auto bytes = whole;
        put(bytes, element, 0x00FFFFFF);
        fails("a reference to nothing", bytes);
        bytes = whole;
        put(bytes, element, parent);
        fails("a ring of nodes", bytes);
        bytes = whole;
        for (const auto& object : document.objects)
            if (document.is_a(object, "igVertexArray")) {
                const ObjectView view(&document, object.reference_index);
                const auto positions = document.memory(read_u32le(view.memory(2), 0));
                put(bytes, std::size_t(positions.data() - document.bytes().data()), 0x7FC00000);
            }
        fails("a corner that is no number", bytes);
        // The renderer reads a texture's list of smaller pictures without a
        // guard: a broken list that nothing else of the model needs.
        bool spare = false;
        for (const auto& list : document.objects) {
            if (spare || !document.is_a(list, "igObjectList") || !document.field(list, 2)) continue;
            bytes = whole;
            put(bytes, offset_of(document, list, 2), 0x00FFFFFF);
            d.write(d.model, bytes);
            if (!d.drawn(30)) continue;
            spare = true;
            for (const auto& object : document.objects)
                if (document.is_a(object, "igTextureAttr")) put(bytes, offset_of(document, object, 16), list.reference_index);
            fails("a texture whose list of smaller pictures is broken", bytes);
        }
        check(spare, "a list the model does not need");
        fails("a cut file", {whole.begin(), whole.begin() + std::ptrdiff_t(whole.size() / 2)});
        fails("an empty file", {});
        // A damaged form: the weapon stands there alone.
        if (look == WeaponPreviewLook::held) {
            d.write(d.model, whole);
            auto form = d.read("p_agumon");
            const auto figure = dw4::read_igb_document(form);
            for (const auto& object : figure.objects)
                if (figure.is_a(object, "igGroup"))
                    if (const auto list = ObjectView(&figure, object.reference_index).ref(7))
                        if (const auto refs = list.memory(4); refs.size() >= 4) put(form, std::size_t(refs.data() - figure.bytes().data()), 0x00FFFFFF);
            d.write("p_agumon", form);
            check(d.drawn(60) && s.preview->failures() == 1, "a damaged form: tried once, the weapon alone instead");
            std::filesystem::remove(d.folder / "p_agumon.igb");
        }
    }
    // A model the disc does not have (the table's unidentified weapon).
    const int sword = std::exchange(d.record, 276);
    check(!d.drawn(30) && s.preview->failures() == 1, "a missing package: the frame with the name");
    d.record = sword;
    // Random damage: a few bytes anywhere.
    std::mt19937 random(20261222);
    std::size_t parsed = 0, refused = 0;
    std::filesystem::remove(d.folder / (d.model + ".igb"));
    for (const std::string package : {"w_axe06", "w_sword02", "w_arm05", "p_agumon"}) {
        const auto good = d.read(package);
        s.look = WeaponPreviewLook::held;
        for (d.record = 0; s.tables().text("weapon", d.record, "MODEL") != (package[0] == 'w' ? package : d.model);) ++d.record;
        for (int i = 0; i < 100; ++i) {
            auto bytes = good;
            for (int k = 0; k < 6; ++k) bytes[random() % bytes.size()] = std::uint8_t(random());
            try {
                (void)dw4::read_igb_document(bytes);
            } catch (const std::exception&) {
                continue; // (the parser refuses it: the worker's own guard, tested above)
            }
            ++parsed;
            d.write(package, bytes);
            (void)d.drawn(12);
            refused += s.preview->failures() > 0;
        }
        std::filesystem::remove(d.folder / (package + ".igb"));
    }
    check(parsed > 100 && refused > 0, std::to_string(parsed) + " damaged packages parse, " + std::to_string(refused) + " cannot be drawn");
    std::cout << "damaged: " << parsed << " randomly damaged packages that still parse, " << refused << " of them refused, no picture lost\n";
}

} // namespace

int main(int argc, char** argv) {
    try {
        normal_run();
        panel();
        stretch();
        names();
        layouts();
        std::string data = argc > 1 ? argv[1] : "";
        if (const char* env = std::getenv("DW4_TEST_DATA"); data.empty() && env) data = env;
        const std::string part = argc > 2 ? argv[2] : "";
        if (!data.empty()) {
#ifdef _WIN32
            _putenv_s("DW4_LEVEL", "50"); // (the stock follows player 1's level)
#else
            setenv("DW4_LEVEL", "50", 1);
#endif
            Shop s;
            s.start(data);
            if (part.empty() || part == "shop") {
                shop(s, WeaponPreviewLook::alone);
                shop(s, WeaponPreviewLook::held);
                whole_table(s);
            }
            if (part != "shop") s.open_list();
            if (part.empty() || part == "alone") alone(s);
            if (part.empty() || part == "held") held(s);
            if (part.empty() || part == "damaged") damaged(s);
        } else {
            std::cout << "(no game data: the shop, the weapons and the damaged packages are skipped)\n";
        }
        std::cout << checks << " weapon preview checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Weapon preview test failure: " << error.what() << '\n';
        return 1;
    }
}
