// The 3D weapon preview (weapon_preview.hpp).
// Without game data: where the panel stands beside every window in 4:3 and in
// widescreen, how the game's window stretches, how a name breaks, how one or
// two weapons share the room (every corner of every turn stays in it).
// With the game data (argument 1; argument 2 runs one part alone):
// - shop: the real buy list, scrolled and paged as fast as the pad allows (the
//   stock of a level 50 Agumon), then line by line with every weapon of the
//   table in stock. What the panel shows is held against what the list itself
//   prints beside the cursor and against the weapon table and package that name
//   leads to, never against the weapon of SubWindowManager::weapon_row(), which
//   the preview reads (only whether that answer is settled).
// - caption: the name's size, colour and lines at every width, a long
//   translated name, another display language while the list is open.
// - alone: all 74 weapon packages, through many moments of their turn and of
//   their own motion, inside the panel in 16:9 and 4:3: nothing is cut at the
//   edge of the model's picture, nothing covers the frame or the name.
// - held: every form with every weapon it can hold, the same, from several
//   opening moments of the idle motion; both of them stand there each time.
// - damaged: packages with bad references, a ring of nodes, corners that are no
//   numbers, a cut file and random damage: the picture goes on, the name
//   stands there, and a package is tried once.
// - late: the Device Folder, the equip list, the bank, the sell list and the
//   Appraiser with packages that take up to 120 ms: never another row's weapon.
// - windows: a folder of 36 models each loaded once, the item menu, from the
//   sockets to their list and back, off, another choice while the game's time
//   stands still, leaving and a stage change while the worker reads, the
//   texture packs' wait.
#include "weapon_preview.hpp"

#include "presence_data.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/i18n/game_text.hpp"
#include "dw4/igb_document.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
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
using Place = PanelPlace;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
bool near(float a, float b, float tolerance = 1e-3f) { return std::abs(a - b) <= tolerance; }

void set_env(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str()); // (an empty value removes it)
#else
    if (value.empty()) unsetenv(name);
    else setenv(name, value.c_str(), 1);
#endif
}

// The game's own frames beside each place, measured on their meshes over all
// their animation pictures.
struct Frame {
    const char* what;
    PanelRect box;
};
const std::vector<Frame>& frames_of(Place place) {
    static const Frame help{"the button help", {128, 156, 312, 216}}, title{"the title", {-108, 180, 123, 216}},
        text{"the description", {-90, -240, 320, -125}}, list{"the list", {-148, -99, 87, 155}}, page{"its page number", {14, -125, 87, -99}},
        menu{"the item menu with its cursor", {88, 82.7f, 218, 153}}, partners{"the partners", {-148, 50, 90, 155}},
        sockets{"the sockets", {-134, 72, 138, 179}}, pockets{"the chip pockets", {-120, -42, 126, 85}}, names{"the names", {-148, -99, 89, 155}},
        prices{"the prices", {89, -99, 238, 145}}, price_page{"their page number", {165, -125, 238, -99}};
    static const std::vector<Frame> beside_prices{help, title, text, names, prices, price_page}, beside_list{help, title, text, list, page},
        below_menu{help, title, text, list, page, menu, partners},
        // (The equip list stands there too, and nothing moves on the way.)
        beside_sockets{help, title, text, sockets, pockets, list, page};
    switch (place) {
    case Place::prices: return beside_prices;
    case Place::list: return beside_list;
    case Place::menu: return below_menu;
    default: return beside_sockets;
    }
}
constexpr Place kPlaces[] = {Place::prices, Place::list, Place::menu, Place::sockets};
int lines_in(float width) { return width < 90 ? 0 : width < 150 ? 2 : 1; }

void panel() {
    for (const float half : {320.0f, 360.0f, 384.0f, 426.7f, 560.0f})
        for (const Place place : kPlaces) {
            const auto r = weapon_panel(half, place);
            const std::string where = "place " + std::to_string(int(place)) + " at half width " + std::to_string(int(half));
            for (const auto& frame : frames_of(place))
                check(r.right <= frame.box.left || r.left >= frame.box.right || r.top <= frame.box.bottom || r.bottom >= frame.box.top,
                      where + " covers " + frame.what);
            check(r.left >= -half && r.right <= half - 8 && r.top <= 240 && r.bottom >= -240, where + ": inside the picture");
            const auto a = panel_areas(r);
            check(a.name_lines == lines_in(r.width()), where + ": the name's lines");
            check(a.pad >= 3 && a.room.left - a.pad >= r.left + 4 && a.room.right + a.pad <= r.right - 4 && a.room.top + a.pad <= r.top - 4,
                  where + ": the model's room keeps off the frame line");
            check(a.room.bottom - a.pad >= a.name.top && a.name.bottom >= r.bottom + 4 && a.name.height() >= 19.0f * float(a.name_lines),
                  where + ": and stands above the name");
        }
    const auto size = [](float half, Place place, float width, float height, int lines) {
        const auto r = weapon_panel(half, place);
        check(near(r.width(), width, 0.5f) && near(r.height(), height, 0.5f) && panel_areas(r).name_lines == lines,
              "the panel is " + std::to_string(r.width()) + " x " + std::to_string(r.height()));
    };
    size(320, Place::prices, 70, 270, 0);
    size(360, Place::prices, 110, 270, 2);
    size(384, Place::prices, 134, 270, 2);
    size(426.7f, Place::prices, 170, 270, 1);
    size(560, Place::prices, 170, 270, 1);
    for (const float half : {320.0f, 426.7f, 560.0f}) { // (free in 4:3 already: the same everywhere)
        size(half, Place::list, 221, 270, 1);
        size(half, Place::menu, 221, 207, 1);
        size(half, Place::sockets, 170, 270, 1);
    }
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
    for (const auto& [width, height] : {std::pair{150.0f, 220.0f}, std::pair{56.0f, 212.0f}, std::pair{56.0f, 256.0f}, std::pair{201.0f, 225.0f},
                                         std::pair{201.0f, 162.0f}, std::pair{114.0f, 206.0f}}) {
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
// Where a point of an item (already in its world) stands in the picture, in the
// 2D layers' units.
Vec3f on_screen(const DrawItem& item, const Vec3f& p) {
    const auto viewport = item.state.viewport.value_or(std::array<int, 4>{0, 0, 640, 480});
    const Mat4 to_clip = item.state.view.value_or(Mat4{}) * item.state.projection.value();
    const float w = p.x * to_clip(0, 3) + p.y * to_clip(1, 3) + p.z * to_clip(2, 3) + to_clip(3, 3);
    const Vec3f q = transform_point(p, to_clip);
    if (!(w > 0)) throw std::runtime_error("a corner behind the camera");
    return {float(viewport[0]) + (q.x / w + 1) * 0.5f * float(viewport[2]) - 320, 240 - float(viewport[1]) - (1 - q.y / w) * 0.5f * float(viewport[3]), 0};
}
// An item as it is drawn (skinned like the shader).
void add_drawn(const DrawItem& item, Covered& covered) {
    const auto& g = *item.geometry;
    const auto& viewport = item.state.viewport.value();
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
        const Vec3f at = on_screen(item, transform_point(p, item.model));
        r = {std::min(r.left, at.x), std::min(r.bottom, at.y), std::max(r.right, at.x), std::max(r.top, at.y)};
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

struct Rig {
    std::unique_ptr<Engine> engine;
    std::unique_ptr<WeaponPreview> preview = std::make_unique<WeaponPreview>();
    std::vector<DrawItem> items;
    FrameCamera camera;
    Vec4f clear{};
    ShadowFrame shadow;
    const std::vector<DrawItem>* picture{};
    WeaponLook look = WeaponLook::alone;
    double longest{};
    std::string longest_at;
    // The open list's pictures: with the row's weapon and name, with the name
    // alone (the model still loads), without both (the panel opens), that
    // repeat the row before (the answer is not settled), of another weapon than
    // the list prints or, held, without the Digimon that can hold it; with that
    // Digimon.
    std::size_t right{}, name_alone{}, blank{}, repeated{}, wrong{}, with_digimon{}, released{};
    std::string wrong_at;
    // The last settled picture: the name its row printed and that weapon's model.
    Cells kept_name;
    std::string kept_model;
    bool figure_there{};             // the Digimon stood in the panel shows() looked at last
    int socket = -1;                 // the socket the script's cursor stands on (no list is open)
    std::optional<int> cursor_was;
    std::size_t at_once{}, a_step_late{}; // after a moved cursor: which line the panel shows
    std::map<std::string, std::vector<std::vector<Vec3f>>> shapes; // by package: its geometries' corners
    std::map<Cells, std::string> model_by_name;                    // the weapon table: NAME to MODEL
    std::set<Cells> agumon_holds;                                  // and the names whose SOUBI lists the player's Agumon
    std::filesystem::path folder = std::filesystem::temp_directory_path() / "dw4_weapon_preview_tests";

    ~Rig() {
        engine.reset();
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    }

    SubWindowManager& windows() { return *engine->get<SubWindowManager>(); }
    const DatabaseManager& tables() { return *engine->get<DatabaseManager>(); }

    std::optional<SubWindowManager::WeaponRow> answer() { return std::as_const(windows()).weapon_row(*engine, engine->view_slot()); }

    // ---- what the list itself prints
    // (Without the marks before a name: the sword, the equipped mark and its blank.)
    Cells cells_of(const GeometryData& line) {
        std::set<std::pair<float, float>> marks;
        for (const char32_t c : {U' ', U'\u3000', U'\u2208', U'\u2286', U'\u8D6B'})
            if (const auto glyph = font().glyphs.find(c); glyph != font().glyphs.end()) marks.emplace(glyph->second.u0, glyph->second.v1);
        Cells cells;
        for (std::size_t q = 0; q + 7 < line.texcoords.size(); q += 8)
            if (const std::pair cell{line.texcoords[q], line.texcoords[q + 1]}; !marks.contains(cell)) cells.push_back(cell);
        return cells;
    }
    const FontImage& font() { return *engine->get<TextCtlManager>()->font("MINIMUM"); }
    void read_table() {
        const int species = engine->get<GameSystem>()->players[0].stats.species;
        check(form_by_species(species) && form_by_species(species)->model == std::string_view("p_agumon"), "the player is an Agumon");
        for (int record = 0; record < 276; ++record) {
            Cells cells;
            for (const char16_t c : decode_game_text(tables().text("weapon", record, "NAME")))
                if (const auto glyph = font().glyphs.find(c); c != u' ' && c != u'\u2208' && glyph != font().glyphs.end())
                    cells.emplace_back(glyph->second.u0, glyph->second.v1);
            const auto model = tables().text("weapon", record, "MODEL");
            const bool holds = std::uint32_t(tables().number("weapon", record, "SOUBI").value_or(0)) & (1u << species);
            const auto [known, fresh] = model_by_name.emplace(cells, model);
            check(!cells.empty() && (fresh || (known->second == model && agumon_holds.contains(cells) == holds)),
                  "weapon " + std::to_string(record) + " has a name of its own");
            if (holds) agumon_holds.insert(cells);
        }
    }
    // A text line in the engine's own picture, null when it is not drawn.
    const DrawItem* line_item(const std::string& layer, int line) {
        char name[16];
        std::snprintf(name, sizeof name, "font%03d", line);
        for (const auto& item : items) {
            const auto found = item.geometry ? engine->get<TextCtlManager>()->line_of(item.geometry) : std::nullopt;
            if (found && found->layer == layer && found->name == name) return &item;
        }
        return nullptr;
    }
    std::optional<int> cursor() {
        for (const auto& menu : engine->get<SelectCtrlManager>()->open_selects())
            if (menu.name == "i_stcursor01" && menu.vertical) return menu.cursor;
        return std::nullopt;
    }
    // The name on a line of the list, else (no list) at the script's socket.
    Cells printed(std::optional<int> line) {
        const DrawItem* item = line ? line_item("STWINFONT14", *line) : nullptr;
        if (!line_item("STWINFONT14", 0) && socket >= 0) item = line_item("STWINFONT11", socket);
        return item ? cells_of(*item->geometry) : Cells{};
    }
    Cells printed() { return printed(cursor()); }
    // The cursor's place in the whole list of a shop, by its printed page number.
    int place_in_list() {
        const auto* item = line_item("STWINFONT30", 0);
        const auto view = item ? engine->get<TextCtlManager>()->line_of(item->geometry) : std::nullopt;
        const auto line = cursor();
        if (!line || !view || !view->text || view->text->empty()) return -1;
        return 12 * (view->text->front() - u'1') + *line;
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
    // Whether the panel shows the weapon of this printed name and nothing else.
    bool shows(const Panel& panel, const Cells& row, const std::string& model) {
        if (panel.name && cells_of(*panel.name->geometry) != row) return false;
        if (panel.model.empty()) return true;
        // Held, the Digimon stands there exactly when it can hold the weapon.
        const bool with_figure = look == WeaponLook::held && agumon_holds.contains(row);
        std::size_t weapon = 0, figure = 0;
        figure_there = false;
        if (model.empty() || preview->shown() != model) return false;
        for (const auto* item : panel.model) {
            const bool of_weapon = drawn_from(*item, model);
            const bool of_figure = !of_weapon && with_figure && drawn_from(*item, "p_agumon");
            weapon += of_weapon;
            figure += of_figure;
            if (!of_weapon && !of_figure) return false;
        }
        figure_there = figure > 0;
        return weapon > 0 && (!with_figure || figure > 0);
    }
    void count_wrong(const std::string& why) {
        if (wrong++ == 0) wrong_at = " (first in step " + std::to_string(engine->frame()) + ": " + why + ", shown " + preview->shown() + ")";
    }
    // This picture's panel against the list beside it.
    void compare() {
        const auto panel = panel_of(items, *picture);
        const auto row = answer();
        const auto before = cursor_was;
        auto line_now = cursor();
        if (!line_now) line_now = before; // (a menu opens: the cursor is gone before the list is)
        cursor_was = line_now;
        if (!row) {
            if (panel.name || !panel.model.empty()) count_wrong("a weapon without a list");
            kept_name.clear();
            kept_model.clear();
            return;
        }
        if (row->place == Place::menu) { // the row the menu was opened on
            if (!shows(panel, kept_name, kept_model)) count_wrong("the item menu, another weapon than its row");
            return;
        }
        if (!row->settled) { // the last settled row again
            ++repeated;
            if ((panel.name || !panel.model.empty()) && !shows(panel, kept_name, kept_model)) count_wrong("not settled, another weapon than before");
            return;
        }
        const auto model = [&](const Cells& cells) {
            const auto found = model_by_name.find(cells);
            return found == model_by_name.end() ? std::string() : found->second;
        };
        // (In some stages the windows ask the cursor before it moves: then the
        // whole window, its description too, follows one step later.)
        auto line = printed(line_now);
        bool good = shows(panel, model(line).empty() ? Cells{} : line, model(line));
        if (before && line_now && before != line_now)
            if (const auto old = printed(before); old != line && !old.empty()) {
                const bool late = shows(panel, model(old).empty() ? Cells{} : old, model(old));
                if (panel.name && good != late) ++(good ? at_once : a_step_late);
                if (!good && late) good = true, line = old;
            }
        if (!good) count_wrong("another weapon than its line");
        kept_name = model(line).empty() ? Cells{} : line;
        kept_model = model(line);
        if (kept_model.empty()) {
            if (panel.name || !panel.model.empty()) count_wrong("a weapon on a line without one");
            return;
        }
        with_digimon += good && !panel.model.empty() && figure_there;
        ++(panel.name && !panel.model.empty() ? right : panel.name ? name_alone : blank);
    }
    void start_counting() {
        right = name_alone = blank = repeated = wrong = with_digimon = released = at_once = a_step_late = 0;
        longest = 0;
        wrong_at.clear();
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
    // A stage with a level 50 Agumon.
    void start(const std::string& data, const std::string& stage) {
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
        engine->request_stage(stage);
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
        check(!answer() && picture == &items, "the shop's menu: no panel");
    }
    void open_buy_list() {
        step(b::a);
        idle(90);
        check(answer() && place_in_list() == 0, "the buy list is open, its cursor on the first line");
    }
    void open_list() {
        open_menu();
        open_buy_list();
    }
    void close_windows() {
        for (int i = 0; i < 8 && windows().window_open(); ++i) {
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
    void put(int record, int value = 0) { windows().shop_stock(6)->front() = ItemDevice{0, record, false, 0, value}; }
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

void shop(Rig& s, WeaponLook look) {
    s.look = look;
    s.preview = std::make_unique<WeaponPreview>();
    s.start_counting();
    s.step();
    check(s.picture == &s.items && s.preview->shown().empty() && s.preview->kept() == 0, "no shop: the list itself, nothing loaded");
    s.open_list();
    s.settle();
    check(!s.printed_model().empty() && s.preview->shown() == s.printed_model() && s.picture->size() > s.items.size(),
          "the panel shows the weapon the first line names");
    // As fast as the pad allows: down through the page, page after page.
    s.start_counting();
    std::set<std::string> weapons;
    std::set<int> rows;
    int turns = 0;
    std::string page;
    for (int i = 0; i < 1500; ++i) {
        s.step(i % 5 < 2 ? (i % 200 < 10 ? b::right : b::down) : 0);
        if (!s.preview->shown().empty()) weapons.insert(s.preview->shown());
        const int at = s.place_in_list();
        rows.insert(at);
        if (const std::string now = std::to_string(at < 0 ? -1 : at / 12); now != page) page = now, ++turns;
    }
    check(s.wrong == 0, std::to_string(s.wrong) + " pictures with another name or model than the line beside the cursor, or without the Digimon" + s.wrong_at);
    check(rows.size() > 12 && weapons.size() > 2, std::to_string(rows.size()) + " lines, " + std::to_string(weapons.size()) + " weapons seen");
    check(s.right + s.name_alone + s.blank + s.repeated == 1500, "the list was open in every picture");
    check((s.with_digimon > 0) == (look == WeaponLook::held), std::to_string(s.with_digimon) + " pictures with the Digimon");
    check(s.blank == 0, std::to_string(s.blank) + " pictures without a name");
    check(!s.at_once || !s.a_step_late, "the panel follows the cursor now at once, now a step late");
    std::cout << (look == WeaponLook::held ? "shop, held: " : "shop, alone: ") << rows.size() << " lines, " << weapons.size()
              << " weapons; of 1500 pictures of the open list " << s.right << " with the line's weapon and name (" << s.with_digimon << " in the Digimon's hands), " << s.name_alone
              << " with the name before its model, " << s.repeated << " that repeat the row before a page turn (" << turns << " pages); longest " << s.longest << " ms (" << s.longest_at << ")\n";
    s.settle();
    check(s.preview->shown() == s.printed_model(), "the last line's weapon stands there");
    check(s.preview->kept() <= WeaponPreview::kMaxWeapons, "the cache keeps its limit");
    // A sold-out line shows nothing.
    auto& stock = *s.windows().shop_stock(6);
    const auto at = std::size_t(s.place_in_list());
    const auto kept = stock.at(at);
    stock[at] = ItemDevice{3, 185};
    s.show(double(s.engine->frame()) * dw4::engine::kFieldSeconds, 426.7f);
    const auto sold = panel_of(s.items, *s.picture);
    check(sold.window && sold.model.empty() && !sold.name && s.preview->shown().empty(), "a sold-out line: the panel stands empty");
    stock[at] = kept;
    // Off: the list itself, whatever stood there.
    WeaponPreview off;
    check(&off.add(*s.engine, s.items, 1, 320, WeaponLook::off) == &s.items && off.kept() == 0, "off: the list itself");
    const std::size_t loaded = s.preview->kept();
    s.close_windows();
    check(!s.answer() && s.picture == &s.items && s.preview->kept() == 0 && s.released >= loaded, "closed: everything goes");
    check(s.wrong == 0, "never another weapon than the list names");
}

// Every weapon of the table, nine pages of it in stock at a time: the list
// prints them, the panel shows what stands beside the cursor.
void whole_table(Rig& s) {
    s.look = WeaponLook::alone;
    s.preview = std::make_unique<WeaponPreview>();
    s.start_counting();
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
        s.close_windows();
    }
    check(s.wrong == 0, std::to_string(s.wrong) + " pictures with another name or model than the line beside the cursor" + s.wrong_at);
    check(names.size() == s.model_by_name.size(), std::to_string(names.size()) + " of " + std::to_string(s.model_by_name.size()) + " names seen");
    std::cout << "shop, the whole table: " << names.size() << " names, " << weapons.size() << " models, each the one of the line beside the cursor ("
              << s.right << " pictures, " << s.name_alone << " with the name before its model)\n";
}

// ------------------------------------------------------------------- sweeps

// What is left of the shop's panel inside its frame line and above the name's
// lines (one in widescreen, none in 4:3), by the game's own measures, not by
// panel_areas: a model that reaches past it covers something. (Its picture
// may end before that: Covered::edge.)
PanelRect free_of(float half_width) {
    const auto r = weapon_panel(half_width, Place::prices);
    return {r.left + 5, r.bottom + (r.width() < 90 ? 5 : 4 + 19.0f), r.right - 5, r.top - 5};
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

void alone(Rig& s) {
    s.look = WeaponLook::alone;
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

void held(Rig& s) {
    s.look = WeaponLook::held;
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
    // The extra form plays with Agumon's weapons and actor, but is no Agumon:
    // its weapon stands alone, the actor's figure is neither loaded nor drawn.
    species = extra_forms::kuzuhamon;
    s.restart();
    int alone = 0;
    for (const auto& [model, record] : records) {
        if (!(std::uint32_t(s.tables().number("weapon", record, "SOUBI").value_or(0)) & 1u)) continue;
        s.put(record);
        const double from = s.now += 500;
        check(s.load(from, 426.7f, model), model + " is there");
        s.show(from + 1.0, 426.7f);
        const auto panel = panel_of(s.items, *s.picture);
        const auto there = [&](const std::string& package) {
            return std::any_of(panel.model.begin(), panel.model.end(), [&](const auto* item) { return s.drawn_from(*item, package); });
        };
        check(there(model), "the extra form's " + model + " is missing");
        check(!there("p_agumon"), "the extra form's " + model + " in Agumon's hands");
        if (++alone == 4) break;
    }
    check(alone == 4, "four of the extra form's weapons");
    species = own;
    for (const auto& [key, covered] : cases)
        sweep.close(std::string(form_by_species(std::get<0>(key))->model) + " with " + std::get<1>(key), std::get<2>(key), covered);
    check(sweep.shown == 2 * 928, std::to_string(sweep.shown / 2) + " forms with weapons");
    std::cout << "held: the longest picture " << s.longest << " ms (" << s.longest_at << ")\n";
    sweep.report("held", 0.80f);
}

// ----------------------------------------------------------------- caption

// A text as it stands in the picture: its tallest glyph, its box, its lines.
struct Text {
    float tallest{}, left = 1e9f, right = -1e9f, bottom = 1e9f, top = -1e9f;
    int lines{};
};
Text text_of(const DrawItem& item) {
    Text text;
    std::set<int> rows;
    const auto& p = item.geometry->positions;
    for (std::size_t q = 0; q + 3 < p.size(); q += 4) {
        float low = 1e9f, high = -1e9f;
        for (std::size_t c = q; c < q + 4; ++c) {
            const Vec3f at = on_screen(item, transform_point(p[c], item.model));
            low = std::min(low, at.y), high = std::max(high, at.y);
            text.left = std::min(text.left, at.x), text.right = std::max(text.right, at.x);
        }
        text.tallest = std::max(text.tallest, high - low);
        text.bottom = std::min(text.bottom, low), text.top = std::max(text.top, high);
        rows.insert(int(std::lround((low + high) * 0.5f / 19.0f * 4))); // (rows are 19 apart)
    }
    if (!rows.empty()) text.lines = 1 + int(std::lround(float(*rows.rbegin() - *rows.begin()) / 4));
    return text;
}
// The laid-out name at the lists' size, by the font itself.
float full_height(Rig& s, const std::u16string& name) {
    const auto line = layout_text(s.font(), name, 0, 0.0f, 1);
    float tallest = 0;
    for (std::size_t q = 0; q + 3 < line.positions.size(); q += 4) {
        float low = 1e9f, high = -1e9f;
        for (std::size_t c = q; c < q + 4; ++c) low = std::min(low, line.positions[c].y), high = std::max(high, line.positions[c].y);
        tallest = std::max(tallest, high - low);
    }
    return tallest * 100;
}
void language(Rig& s, const std::u16string& english, const std::string& shown, const std::string& flags = "") {
    const auto parsed = dw4::i18n::GameTextCatalog::parse("\t" + dw4::i18n::encode_tokens(english) + "\t" + shown + (flags.empty() ? "" : "\t" + flags) + "\n");
    check(parsed.accepted == 1, "the made-up translation is taken");
    s.engine->set_display_text(parsed.catalog);
}

void caption(Rig& s) {
    s.look = WeaponLook::alone;
    s.preview = std::make_unique<WeaponPreview>();
    // Beside the list itself: the row's own size, and its colour for every +N.
    s.close_windows();
    s.open_menu();
    auto& stock = *s.windows().shop_stock(6);
    const auto own = stock;
    stock.clear();
    static constexpr int values[] = {0, 1, 30, 31, 100, 101, 500, 501, 999, 1000, 2000, 5};
    for (int line = 0; line < 12; ++line) stock.emplace_back(ItemDevice{0, 20 + line, false, 0, values[line]});
    s.open_buy_list();
    std::set<std::tuple<float, float, float>> colours;
    for (int line = 0; line < 12; ++line) {
        s.idle(4);
        const auto panel = panel_of(s.items, *s.picture);
        const auto* row = s.line_item("STWINFONT14", s.cursor().value_or(-1));
        check(row && panel.name, "a row and its name");
        check(near(text_of(*row).tallest, text_of(*panel.name).tallest, 0.05f),
              "the name is " + std::to_string(text_of(*panel.name).tallest) + " high, the row " + std::to_string(text_of(*row).tallest));
        const auto &a = row->state.color, &b = panel.name->state.color;
        check(near(a.x, b.x) && near(a.y, b.y) && near(a.z, b.z) && near(a.w, b.w), "the name has its row's colour, +" + std::to_string(values[line]));
        colours.emplace(b.x, b.y, b.z);
        for (int i = 0; i < 16; ++i) s.step(i < 2 ? b::down : 0);
    }
    check(colours.size() == 6, std::to_string(colours.size()) + " colours of names");
    stock = own;
    s.close_windows();
    s.open_list();
    // Every name at every width in full size, in the name's lines.
    s.restart();
    int two = 0;
    for (const float half : {320.0f, 384.0f, 426.7f, 560.0f}) {
        const auto areas = panel_areas(weapon_panel(half, Place::prices));
        for (int record = 0; record < 276; ++record) {
            s.put(record);
            s.show(s.now, half);
            const auto panel = panel_of(s.items, *s.picture);
            check(bool(panel.name) == (areas.name_lines > 0), "beside the 4:3 shop no name, else one");
            if (!panel.name) continue;
            const auto text = text_of(*panel.name);
            auto name = decode_game_text(s.tables().text("weapon", record, "NAME"));
            name.erase(0, name.find_first_not_of(u"\u2208 "));
            check(near(text.tallest, full_height(s, name), 0.05f), "weapon " + std::to_string(record) + " in full size at " + std::to_string(int(half)));
            check(text.lines <= areas.name_lines && text.left >= areas.name.left && text.right <= areas.name.right && text.bottom >= areas.name.bottom - 1 &&
                      text.top <= areas.name.top + 1, "weapon " + std::to_string(record) + ": its name stays in the name's lines");
            two += text.lines == 2;
        }
    }
    // Other languages, changed while the list is open.
    s.put(20);
    s.show(s.now, 384);
    const auto english = decode_game_text(s.tables().text("weapon", 20, "NAME"));
    const auto text = [&](float half) {
        s.show(s.now, half);
        const auto panel = panel_of(s.items, *s.picture);
        check(bool(panel.name), "a translated name");
        return std::pair(text_of(*panel.name), s.cells_of(*panel.name->geometry).size());
    };
    const auto before = text(384);
    language(s, english, "{I_WEAPON}Klinge des Nordwinds");
    const auto broken = text(384), one = text(426.7f);
    check(broken.first.lines == 2 && near(broken.first.tallest, before.first.tallest, 1.5f) && broken.second == 18, "a long name breaks at a space, in full size: " + std::to_string(broken.first.lines) + " lines, " + std::to_string(broken.first.tallest) + " high, before " +
              std::to_string(before.first.tallest) + ", " + std::to_string(broken.second) + " glyphs, " + std::to_string(broken.first.right - broken.first.left) + " wide");
    check(one.first.lines == 1 && one.first.right - one.first.left > 134 && one.first.tallest > 0.8f * broken.first.tallest,
          "and stays in one line in widescreen, a little smaller: " + std::to_string(one.first.tallest) + " high");
    language(s, english, "{I_WEAPON}Mondscheinklingendesnordens");
    const auto shrunk = text(384);
    const auto name_area = panel_areas(weapon_panel(384, Place::prices)).name;
    check(shrunk.first.lines == 1 && shrunk.second == 27 && shrunk.first.tallest < broken.first.tallest && shrunk.first.left >= name_area.left - 0.1f &&
              shrunk.first.right <= name_area.right + 0.1f, "a long word shrinks to the panel");
    language(s, english, "{I_WEAPON}Klinge", "squeeze=0.9");
    const auto narrow = text(426.7f);
    language(s, english, "{I_WEAPON}Klinge");
    const auto wide = text(426.7f);
    check(near(narrow.first.right - narrow.first.left, 0.9f * (wide.first.right - wide.first.left), 0.6f), "the translation's squeeze");
    s.engine->set_display_text(nullptr);
    check(text(384).second == before.second, "back in English");
    std::cout << "caption: 276 names in full size at half widths 384, 426.7 and 560 (" << two << " in two lines), none in 4:3; " << colours.size()
              << " row colours; long, squeezed and changed translations\n";
}

// ----------------------------------------------------------------- windows

// The Digimon's folder: 36 rows with 20 or more models, boards, chips and an
// unidentified weapon between them.
std::vector<ItemDevice> folder_of(Rig& s, bool only_weapons) {
    std::vector<ItemDevice> devices;
    std::set<std::string> models;
    const auto weapon = [&](bool fresh) {
        for (int record = 0; record < 276; ++record) {
            const auto model = s.tables().text("weapon", record, "MODEL");
            if (model.empty() || (fresh && models.contains(model)) || (!fresh && record % 7)) continue;
            models.insert(model);
            devices.push_back(ItemDevice{0, record, false, 0, int(devices.size()) % 3});
            return;
        }
    };
    const auto other = [&](int type, const char* table) {
        for (int record = 1; record < s.tables().rows(table); ++record) {
            Cells cells;
            for (const char16_t c : decode_game_text(s.tables().text(table, record, "NAME")))
                if (const auto glyph = s.font().glyphs.find(c); c != u' ' && c > 0x20 && c < 0x100 && glyph != s.font().glyphs.end())
                    cells.emplace_back(glyph->second.u0, glyph->second.v1);
            if (cells.empty() || s.model_by_name.contains(cells)) continue;
            devices.push_back(ItemDevice{type, record});
            return;
        }
    };
    while (devices.size() < 36) {
        if (only_weapons) { weapon(true); continue; }
        switch (devices.size() % 6) {
        case 1: devices.size() % 12 == 1 ? other(1, "armor1") : other(3, "abChip"); break;
        case 4: devices.push_back(ItemDevice{0, 276}); break;
        default: weapon(true); break;
        }
    }
    return devices;
}
void give_folder(Rig& s, const std::vector<ItemDevice>& devices, const std::vector<int>& sockets) {
    auto& p = s.engine->get<GameSystem>()->players[0];
    p.devices = devices;
    for (auto& d : p.devices) d.flag = false;
    p.power_socket.assign(3, -1);
    p.power_pocket.assign(5, -1);
    p.main_slot.assign(1, -1);
    p.main_pocket.assign(5, -1);
    p.sub_slot.assign(1, -1);
    for (std::size_t i = 0; i < sockets.size(); ++i) {
        p.power_socket[i] = sockets[i];
        if (sockets[i] >= 0) p.devices[std::size_t(sockets[i])].flag = true;
    }
    p.stats.skill.fill(99);
    s.engine->get<GameSystem>()->recalc_player(*s.engine, 0);
}

struct Windows {
    Rig& s;
    void press(std::uint32_t button, int frames) {
        s.step(button);
        s.step(button);
        s.idle(frames - 2);
    }
    void program(const char* name) {
        Packet open;
        open.strings = {name};
        open.ints = {0};
        s.engine->messenger().send(*s.engine, "SUBWND", std::nullopt, -1, "GENERATE", open);
        s.idle(120);
    }
    // START > Folder > Device Folder; START > Equipment > Weapon Slot.
    void device_folder() {
        press(b::start, 120);
        press(b::down, 20);
        press(b::a, 60);
        press(b::a, 90);
        check(s.answer() && s.answer()->place == Place::list && s.preview->open(), "the Device Folder is open, the panel beside it");
    }
    void weapon_slot() {
        press(b::start, 120);
        press(b::a, 60);
        press(b::a, 90);
        s.socket = 0;
        check(s.answer() && s.answer()->place == Place::sockets && s.preview->open(), "the Weapon Slot is open, the panel beside it");
    }
    // Up and down with the held cursor and the held page keys, `pictures` long.
    void scroll(int pictures) {
        using clock = std::chrono::steady_clock;
        auto next = clock::now();
        static constexpr std::uint32_t ways[] = {b::down, b::right, b::down, b::up, b::left, b::up};
        for (int i = 0; i < pictures; ++i) {
            const auto way = ways[(i / 45) % 6];
            // (Held for 45 pictures, or tapped as fast as the pad allows.)
            s.step((i / 270) % 2 ? (i % 5 < 2 ? way : 0) : way);
            next += std::chrono::milliseconds(4); // (four times as fast as a game: the packages come later)
            std::this_thread::sleep_until(next);
        }
        s.settle();
    }
};

// Never another row's weapon, however late its package comes.
void late(Rig& s) {
    Windows w{s};
    const auto devices = folder_of(s, false);
    std::set<std::string> models;
    for (const auto& d : devices)
        if (d.type == 0 && d.record != 276) models.insert(s.tables().text("weapon", d.record, "MODEL"));
    auto& player = s.engine->get<GameSystem>()->players[0];

    struct Station {
        const char* name;
        std::function<void()> open;
    };
    const std::vector<Station> stations{
        {"the Device Folder", [&] { w.device_folder(); }},
        {"the equip list",
         [&] {
             w.weapon_slot();
             w.press(b::a, 40);
             w.press(b::a, 90);
             s.socket = -1;
         }},
        {"the bank",
         [&] {
             player.bank_devices = devices;
             w.program("BANK");
             w.press(b::down, 20);
             w.press(b::a, 60);
             w.press(b::a, 90);
         }},
        {"the sell list",
         [&] {
             w.program("WPU");
             w.press(b::down, 20);
             w.press(b::a, 60);
             w.press(b::a, 90);
         }},
        {"the Appraiser",
         [&] {
             w.program("CNOS");
             w.press(b::a, 90);
         }},
    };
    for (const auto look : {WeaponLook::alone, WeaponLook::held})
        for (const char* delay : {"0", "20", "60", "120"}) {
            if (look == WeaponLook::held && std::string_view(delay) != "20") continue;
            set_env("DW4_WEAPON_PREVIEW_DELAY", delay);
            s.look = look;
            for (const auto& station : stations) {
                give_folder(s, devices, {0, -1, -1});
                s.preview = std::make_unique<WeaponPreview>();
                station.open();
                const auto row = s.answer();
                check(row && row->settled, std::string(station.name) + " is open and answers");
                s.start_counting();
                w.scroll(540);
                const std::string what = std::string(station.name) + " at " + delay + " ms per package" + (look == WeaponLook::held ? ", held" : "");
                check(s.wrong == 0, what + ": " + std::to_string(s.wrong) + " pictures with another row's weapon" + s.wrong_at);
                check(s.right > 0 && s.blank == 0, what + ": " + std::to_string(s.right) + " pictures with a weapon, " + std::to_string(s.blank) + " without its name");
                check(s.preview->loads() <= models.size() + 1, what + ": " + std::to_string(s.preview->loads()) + " loads for " + std::to_string(models.size()) + " packages");
                std::cout << "  " << what << ": " << s.right << " pictures right, " << s.name_alone << " with the name before its model, " << s.repeated
                          << " repeated, longest " << s.longest << " ms\n";
                s.close_windows();
                s.idle(10);
                check(s.preview->kept() == 0 && !s.preview->open() && s.picture == &s.items, what + ": closed, nothing stays");
            }
        }
    set_env("DW4_WEAPON_PREVIEW_DELAY", "");
    player.bank_devices.clear();
    std::cout << "late: five lists with packages up to 120 ms late, never another row's weapon\n";
}

// The choice changes beside the open list while the game's time stands still, as
// under F1 (pause_in_menu): it acts in the next picture, not when the game runs
// again. The list is open and the preview off.
void switched(Rig& s) {
    s.idle(10);
    for (int i = 0; i < 36 && !s.agumon_holds.contains(s.kept_name); ++i) {
        s.step(b::down);
        s.idle(10);
    }
    const auto row = s.answer();
    check(row && row->settled && !s.kept_model.empty() && s.agumon_holds.contains(s.kept_name), "a settled row with a weapon an Agumon holds");
    const double now = double(s.engine->frame()) * dw4::engine::kFieldSeconds;
    const auto full = weapon_panel(426.7f, row->place);
    const auto change = [&](WeaponLook look, const std::string& what) {
        s.look = look;
        s.show(now, 426.7f);
        if (look == WeaponLook::off) {
            check(s.picture == &s.items && !s.preview->open() && s.preview->shown().empty() && s.preview->kept() == 0, what + ": gone in the next picture");
            return;
        }
        for (int i = 0; i < 400; ++i) {
            const auto panel = panel_of(s.items, *s.picture);
            check(panel.window && panel.name && near(box(*panel.window->geometry).height(), full.height()),
                  what + ": the whole panel with the name in picture " + std::to_string(i));
            if (!panel.model.empty() && s.shows(panel, s.kept_name, s.kept_model) && s.figure_there == (look == WeaponLook::held)) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            s.show(now, 426.7f);
        }
        check(false, what + ": the weapon stands there");
    };
    change(WeaponLook::alone, "off to alone");
    change(WeaponLook::held, "alone to held");
    change(WeaponLook::off, "held to off");
    change(WeaponLook::held, "off to held");
    change(WeaponLook::alone, "held to alone");
    change(WeaponLook::off, "alone to off");
    std::cout << "switched: each change of the choice acts in the next picture while the game's time stands still\n";
}

void windows(Rig& s) {
    s.look = WeaponLook::alone;
    Windows w{s};
    // A folder of 36 models up and down: each package once.
    const auto many = folder_of(s, true);
    give_folder(s, many, {0, 1, -1});
    s.preview = std::make_unique<WeaponPreview>();
    w.device_folder();
    s.start_counting();
    w.scroll(1080);
    for (int i = 0; i < 400 && s.preview->loads() < 36; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5)), s.step();
    check(s.preview->loads() == 36 && s.preview->kept() == 36 && s.wrong == 0,
          std::to_string(s.preview->loads()) + " loads, " + std::to_string(s.preview->kept()) + " packages kept for 36 models" + s.wrong_at);
    // Its item menu: the same weapon in the lower panel, in one picture.
    s.settle();
    w.press(b::a, 40);
    check(s.answer() && s.answer()->place == Place::menu && s.preview->open() && s.preview->shown() == s.kept_model && !s.kept_model.empty(),
          "the item menu keeps the weapon: " + (s.answer() ? "place " + std::to_string(int(s.answer()->place)) : std::string("no answer")) + ", shown \"" +
              s.preview->shown() + "\", the row's \"" + s.kept_model + "\"" + s.wrong_at);
    w.press(b::b, 60);
    s.close_windows();
    check(s.wrong == 0, "the item menu" + s.wrong_at);

    // Socket, list, socket: the panel stands all the time and nothing loads twice.
    s.preview = std::make_unique<WeaponPreview>();
    w.weapon_slot();
    s.start_counting();
    const auto stands = [&](std::uint32_t button, int frames, const char* what) {
        for (int i = 0; i < frames; ++i) {
            s.step(i < 2 ? button : 0);
            check(s.preview->open() && panel_of(s.items, *s.picture).window, std::string(what) + ": the panel stands in picture " + std::to_string(i));
        }
    };
    for (int round = 0; round < 3; ++round) {
        stands(b::a, 40, "the socket's menu");
        stands(b::a, 90, "the equip list opens");
        for (int i = 0; i < 400 && s.preview->loads() < 36; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5)), s.step();
        stands(b::down, 20, "the equip list");
        stands(b::right, 45, "the equip list's next page");
        stands(b::b, 120, "back at the socket");
    }
    check(s.preview->loads() == 36, std::to_string(s.preview->loads()) + " loads for the 36 models of three visits");
    check(s.wrong == 0, "between socket and list" + s.wrong_at);
    s.close_windows();
    s.socket = -1;
    s.idle(10);
    check(s.preview->kept() == 0, "left: nothing stays");

    // Off: the engine's own list in every picture.
    s.look = WeaponLook::off;
    s.preview = std::make_unique<WeaponPreview>();
    w.press(b::start, 120);
    w.press(b::down, 20);
    w.press(b::a, 60);
    w.press(b::a, 90);
    for (int i = 0; i < 200; ++i) {
        s.step(i % 5 < 2 ? b::down : 0);
        check(s.picture == &s.items, "off: the list itself");
    }
    check(s.answer().has_value() && s.preview->loads() == 0 && s.preview->kept() == 0, "off: nothing is asked for");
    switched(s);
    s.close_windows();
    s.look = WeaponLook::alone;

    // Left, closed and another stage while the worker still reads: nothing of it comes back.
    set_env("DW4_WEAPON_PREVIEW_DELAY", "500");
    s.preview = std::make_unique<WeaponPreview>();
    for (int round = 0; round < 3; ++round) {
        w.device_folder();
        s.idle(5);
        s.close_windows();
        s.idle(10);
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        s.idle(30);
        check(s.preview->kept() == 0 && !s.preview->open() && s.picture == &s.items, "closed while a package loads: nothing after it");
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(600)); // (the last one is done now, and unwanted)
    s.idle(30);
    check(s.preview->kept() == 0, "a package that comes too late is not kept");
    w.device_folder();
    s.idle(5);
    s.engine->request_stage("dng101b1");
    int frames = 0;
    for (; frames < 6000; ++frames) {
        s.step();
        const auto* self = s.engine->get<ModelCtrlManager>()->player(0);
        if (s.engine->stage_name() == "dng101b1" && !s.engine->loading() && s.engine->stage_active() && self && self->generated) break;
    }
    check(frames < 6000 && !s.preview->open(), "the stage changed with the folder open, no panel after it");
    s.idle(240);
    s.close_windows();
    s.idle(10);
    check(s.preview->kept() == 0 && s.picture == &s.items, "the new stage: nothing of the old one");
    set_env("DW4_WEAPON_PREVIEW_DELAY", "");
    s.preview = std::make_unique<WeaponPreview>();
    s.wrong = 0;
    s.wrong_at.clear();
    w.device_folder();
    s.settle();
    check(!s.preview->shown().empty() && s.wrong == 0, "the folder in the new stage" + s.wrong_at);

    // A texture pack streams: a new model waits for its scan three pictures at most.
    const auto pictures = [&](const std::function<bool(const dw4::IgbDocument*)>& wait) {
        s.preview = std::make_unique<WeaponPreview>();
        s.preview->textures_wait = wait;
        int without = 0;
        for (int i = 0; i < 400 && s.preview->shown().empty(); ++i) {
            const auto held = s.preview->kept();
            s.step();
            if (s.preview->shown().empty() && held > 0 && s.preview->open()) ++without; // (its package is there)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        check(!s.preview->shown().empty() && !s.preview->documents().empty(), "the model stands there in the end, its document is named");
        return without;
    };
    int asked = 0;
    const int never = pictures([&](const dw4::IgbDocument* document) { return ++asked, document != nullptr; });
    const int at_once = pictures([](const dw4::IgbDocument*) { return false; });
    check(never <= at_once + 6, std::to_string(never) + " pictures without the model for a scan that never ends, " + std::to_string(at_once) + " without one");
    check(asked >= WeaponPreview::kTextureWait, "the scan was asked for");
    s.close_windows();
    std::cout << "windows: 36 models each loaded once; the panel stands from socket to list and back; closing and a stage change while the worker reads\n";
}

// ----------------------------------------------------------------- damaged

struct Damaged {
    Rig& s;
    std::filesystem::path folder = s.folder / "damaged/_common";
    int record{};
    std::string model;

    explicit Damaged(Rig& rig) : s(rig) {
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
        // (The package is read beside the pictures: on a busy machine that takes longer than they do.)
        const auto undecided = [&] { return s.preview->shown().empty() && s.preview->failures() == 0; };
        for (int i = 0; i < pictures || (undecided() && i < 5000); ++i) {
            s.show(s.now += 0.02, i % 2 ? 426.7f : 320.0f);
            const auto panel = panel_of(s.items, *s.picture);
            check(panel.window && bool(panel.name) == (i % 2 == 1), "the frame and (beside the 4:3 shop none) the name are there");
            if (s.preview->shown().empty()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return !s.preview->shown().empty();
    }
};

// An object of the package and where a field's bytes lie in the file.
std::size_t offset_of(const dw4::IgbDocument& document, const dw4::IgbObject& object, std::uint16_t slot) { return document.field(object, slot)->offset; }

// Another program (a virus scanner) may hold a file that was just written.
void drop(const std::filesystem::path& file) {
    std::error_code error;
    for (int i = 0; i < 100; ++i) {
        std::filesystem::remove(file, error);
        if (!error) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    std::filesystem::remove(file);
}

void damaged(Rig& s) {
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
    for (const auto look : {WeaponLook::alone, WeaponLook::held}) {
        s.look = look;
        const std::string how = look == WeaponLook::held ? ", held" : ", alone";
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
        if (look == WeaponLook::held) {
            d.write(d.model, whole);
            auto form = d.read("p_agumon");
            const auto figure = dw4::read_igb_document(form);
            for (const auto& object : figure.objects)
                if (figure.is_a(object, "igGroup"))
                    if (const auto list = ObjectView(&figure, object.reference_index).ref(7))
                        if (const auto refs = list.memory(4); refs.size() >= 4) put(form, std::size_t(refs.data() - figure.bytes().data()), 0x00FFFFFF);
            d.write("p_agumon", form);
            check(d.drawn(60) && s.preview->failures() == 1, "a damaged form: tried once, the weapon alone instead");
            drop(d.folder / "p_agumon.igb");
        }
    }
    // The unidentified weapon (its model is not on the disc): the frame alone,
    // nothing is read for it.
    s.restart();
    s.put(276);
    for (int i = 0; i < 30; ++i) {
        s.show(s.now += 0.02, i % 2 ? 426.7f : 320.0f);
        const auto panel = panel_of(s.items, *s.picture);
        check(panel.window && !panel.name && panel.model.empty(), "an unidentified weapon: an empty frame");
    }
    check(s.preview->failures() == 0, "and no try to read it");
    // Random damage: a few bytes anywhere.
    std::mt19937 random(20261222);
    std::size_t parsed = 0, refused = 0;
    drop(d.folder / (d.model + ".igb"));
    for (const std::string package : {"w_axe06", "w_sword02", "w_arm05", "p_agumon"}) {
        const auto good = d.read(package);
        s.look = WeaponLook::held;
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
        drop(d.folder / (package + ".igb"));
    }
    check(parsed > 100 && refused > 0, std::to_string(parsed) + " damaged packages parse, " + std::to_string(refused) + " cannot be drawn");
    std::cout << "damaged: " << parsed << " randomly damaged packages that still parse, " << refused << " of them refused, no picture lost\n";
}

} // namespace

int main(int argc, char** argv) {
    try {
        panel();
        stretch();
        names();
        layouts();
        std::string data = argc > 1 ? argv[1] : "";
        if (const char* env = std::getenv("DW4_TEST_DATA"); data.empty() && env) data = env;
        const std::string part = argc > 2 ? argv[2] : "";
        if (!data.empty()) {
            set_env("DW4_LEVEL", "50"); // (the stock follows player 1's level)
            set_env("DW4_WEAPON_PREVIEW_DELAY", "");
            const auto wanted = [&](const char* name) { return part.empty() || part == name; };
            if (wanted("shop") || wanted("caption") || wanted("alone") || wanted("held") || wanted("damaged")) {
                Rig s;
                s.start(data, "stagml13"); // (the lobby's weapon shop)
                if (wanted("shop")) {
                    shop(s, WeaponLook::alone);
                    shop(s, WeaponLook::held);
                    whole_table(s);
                }
                if (part != "shop") s.open_list();
                if (wanted("caption")) caption(s);
                if (wanted("alone")) alone(s);
                if (wanted("held")) held(s);
                if (wanted("damaged")) damaged(s);
            }
            if (wanted("late") || wanted("windows")) {
                Rig s;
                s.start(data, "stagml12");
                if (wanted("late")) late(s);
                if (wanted("windows")) windows(s);
            }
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
