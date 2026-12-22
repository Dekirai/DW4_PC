#include "hud_weapon_window.hpp"

#include "hud_next_level.hpp" // the capitals' box in the font's cells

#include "dw4/engine/engine.hpp"
#include "dw4/engine/equipment_needs.hpp"
#include "dw4/i18n/game_text.hpp"

#include <algorithm>
#include <utility>

namespace dw4::game {
namespace {
constexpr char16_t kWeaponPicture = u'\u2208'; // the sword the disc puts before every weapon's NAME
// The font's own pictures for fire, ice, thunder and dark.
constexpr std::array<char16_t, 4> kElementGlyphs = {u'\u2282', u'\u2283', u'\u222A', u'\u2229'};
// Such a picture's ink in its glyph cell: 20 of the 27 rows, two free below
// (the rows our own atlas uses too, stat_art.hpp).
constexpr float kGlyphInk = 20.0f / 27.0f, kGlyphFoot = 2.0f / 27.0f;
constexpr int kPockets = 5;

engine::Vec4f faded(engine::Vec4f colour, float alpha, float brightness = 1.0f) {
    return {colour.x * brightness, colour.y * brightness, colour.z * brightness, colour.w * alpha};
}
engine::Vec4f solid(const engine::Vec3f& colour) { return {colour.x, colour.y, colour.z, 1.0f}; }

// Every part is see-through and all of them lie in one plane: they blend in
// their order and leave no depth behind, so whatever the game draws later
// still covers them. Without the alpha test a faint part does not vanish
// halfway through the fade.
void add(std::vector<engine::DrawItem>& out, engine::DrawItem item) {
    auto& s = item.state;
    // (Digits drawn without blending would stand among the opaque packages,
    // before the scene's see-through ones: there a part keeps its depth.)
    if (s.blend_enabled) s.depth_write = false;
    s.blend_enabled = true;
    s.blend_src = 4;
    s.blend_dst = 5;
    s.alpha_test = false;
    out.push_back(std::move(item));
}

// A triangle pointing down in the unit square panel_rect places.
const engine::GeometryData& triangle() {
    static const auto geometry = [] {
        engine::GeometryData g;
        g.positions = {{0, 1, 0}, {1, 1, 0}, {0.5f, 0, 0}};
        g.indices = {0, 2, 1};
        g.bounds_max = {1, 1, 0};
        g.valid = true;
        return g;
    }();
    return geometry;
}

const WeaponCell* hand_of(const std::array<WeaponCell, 3>& cells) {
    const auto found = std::find_if(cells.begin(), cells.end(), [](const WeaponCell& cell) { return cell.in_hand; });
    return found == cells.end() ? nullptr : &*found;
}

// The cells a window shows, by their place in the row (null: nothing there).
std::array<const WeaponCell*, 3> shown_cells(const std::array<WeaponCell, 3>& cells, bool refused) {
    if (!refused) return {&cells[0], &cells[1], &cells[2]};
    static const WeaponCell none;
    const auto* hand = hand_of(cells);
    return {nullptr, hand ? hand : &none, nullptr};
}
} // namespace

std::array<int, 3> weapon_cell_order(const std::array<int, 3>& devices, const std::array<bool, 3>& usable) {
    std::array<int, 3> order{0, 1, 2};
    std::size_t count = 0;
    const auto ready = [&](int i) { return devices[std::size_t(i)] >= 0 && usable[std::size_t(i)]; };
    // The usable ones: a switch rotates them through their sockets, so the
    // row begins at the same weapon wherever that one is now.
    int first = -1;
    for (int i = 0; i < 3; ++i)
        if (ready(i) && (first < 0 || devices[std::size_t(i)] < devices[std::size_t(first)])) first = i;
    for (int step = 0; first >= 0 && step < 3; ++step)
        if (const int i = (first + step) % 3; ready(i)) order[count++] = i;
    // The unusable ones (one of them may be the hand, which then changes its
    // socket on the first switch): by their device index.
    const std::size_t unusable = count;
    for (int i = 0; i < 3; ++i)
        if (devices[std::size_t(i)] >= 0 && !ready(i)) order[count++] = i;
    std::sort(order.begin() + std::ptrdiff_t(unusable), order.begin() + std::ptrdiff_t(count),
              [&](int a, int b) { return devices[std::size_t(a)] < devices[std::size_t(b)]; });
    for (int i = 0; i < 3; ++i)
        if (devices[std::size_t(i)] < 0) order[count++] = i;
    return order;
}

std::optional<int> weapon_element(std::span<const std::optional<int>> medals, int rank) {
    const auto open = std::size_t(rank >= 1 && rank <= kPockets ? rank : 0);
    for (const auto& medal : medals.first(std::min(medals.size(), open)))
        if (medal) return medal;
    return std::nullopt;
}

std::array<WeaponCell, 3> weapon_cells(const engine::Engine& engine, int slot) {
    std::array<WeaponCell, 3> cells;
    const auto* sys = engine.get<engine::GameSystem>();
    const auto* db = engine.get<engine::DatabaseManager>();
    if (!sys || !db || slot < 0 || slot >= int(sys->players.size())) return cells;
    const auto& player = sys->players[std::size_t(slot)];

    // The shared medals, read once for all three weapons.
    static constexpr std::array<std::string_view, 4> elements = {"fire", "ice", "thunder", "dark"};
    std::array<std::optional<int>, kPockets> medals;
    for (std::size_t i = 0; i < medals.size() && i < player.power_pocket.size(); ++i) {
        const auto* medal = player.device(player.power_pocket[i]);
        if (!medal) continue;
        const auto element = db->text("abChip", medal->record, "ZOKUSEI");
        if (const auto found = std::find(elements.begin(), elements.end(), element); found != elements.end())
            medals[i] = int(found - elements.begin());
    }

    std::array<WeaponCell, 3> sockets;
    std::array<int, 3> devices{-1, -1, -1};
    std::array<bool, 3> usable{};
    for (std::size_t i = 0; i < sockets.size() && i < player.power_socket.size(); ++i) {
        const auto* weapon = player.device(player.power_socket[i]);
        if (!weapon || weapon->type != 0) continue;
        auto& cell = sockets[i];
        cell.device = player.power_socket[i];
        cell.name = db->text("weapon", weapon->record, "NAME");
        cell.model = db->text("weapon", weapon->record, "MODEL");
        const auto needs = engine::equipment_needs(engine, slot, *weapon);
        cell.usable = weapon->flag && needs && needs->met;
        cell.in_hand = i == 0;
        cell.type = weapon_type_icon(cell.model, db->number("weapon", weapon->record, "SKILL").value_or(-1));
        cell.element = weapon_element(medals, weapon->rank);
        cell.rank = std::clamp(weapon->rank, 0, kPockets);
        cell.colour = engine::device_color(*weapon);
        devices[i] = cell.device;
        usable[i] = cell.usable;
    }
    const auto order = weapon_cell_order(devices, usable);
    for (std::size_t i = 0; i < cells.size(); ++i) cells[i] = std::move(sockets[std::size_t(order[i])]);
    return cells;
}

PanelBox weapon_cell_box(const WeaponWindowLook& look, int place) {
    const float gap = (look.right - look.left - 3 * look.cell_width) / 4;
    const float left = look.left + gap + float(place) * (look.cell_width + gap);
    return {left, look.cell_foot, left + look.cell_width, look.cell_foot + look.cell_height};
}

float weapon_window_alpha(double now, double opened, double until) {
    return float(std::clamp(std::min(now - opened, until - now) / kWeaponWindowFade, 0.0, 1.0));
}

void weapon_window_shapes(const engine::DrawItem& anchor, const std::array<WeaponCell, 3>& cells, bool refused, float alpha,
                          const WeaponWindowLook& look, std::vector<engine::DrawItem>& out) {
    std::uint64_t instance = 0x57504E00; // ("WPN": apart from the other parts on this anchor)
    const auto rect = [&](const PanelBox& box, const engine::Vec4f& colour) { add(out, panel_rect(anchor, box, faded(colour, alpha), instance++)); };
    rect({look.left, look.bottom, look.right, look.top}, look.back);
    const auto shown = shown_cells(cells, refused);
    for (int place = 0; place < 3; ++place) {
        const auto* cell = shown[std::size_t(place)];
        if (!cell) continue;
        const auto box = weapon_cell_box(look, place);
        rect(box, cell->device >= 0 ? look.cell : look.empty);
        if (cell->device >= 0) {
            const float x = (box.left + box.right - look.picture) / 2, y = (box.bottom + box.top - look.picture) / 2;
            add(out, panel_picture(anchor, {x, y, x + look.picture, y + look.picture}, cell->type,
                                   faded(solid(cell->colour), alpha, cell->usable ? 1.0f : look.dim), instance++));
        }
        if (!cell->in_hand) continue;
        // The mark: a frame and a triangle, so it is not the brightness alone.
        const float f = look.frame, middle = (box.left + box.right) / 2;
        rect({box.left, box.top - f, box.right, box.top}, look.bright);
        rect({box.left, box.bottom, box.right, box.bottom + f}, look.bright);
        rect({box.left, box.bottom + f, box.left + f, box.top - f}, look.bright);
        rect({box.right - f, box.bottom + f, box.right, box.top - f}, look.bright);
        auto mark = panel_rect(anchor, {middle - look.mark_width / 2, box.top - f - look.mark_height, middle + look.mark_width / 2, box.top - f},
                               faded(look.bright, alpha), instance++);
        mark.geometry = &triangle();
        add(out, std::move(mark));
    }
    const auto* hand = hand_of(cells);
    if (refused || !hand) return;
    const float width = float(kPockets) * look.dot + float(kPockets - 1) * look.dot_gap;
    const float left = look.right - look.text_left - width, foot = look.text_foot + (look.cap_height - look.dot) / 2;
    for (int i = 0; i < kPockets; ++i) {
        const float x = left + float(i) * (look.dot + look.dot_gap);
        rect({x, foot, x + look.dot, foot + look.dot}, i < hand->rank ? look.bright : look.unlit);
    }
}

bool weapon_window_blocked(const engine::Engine& engine, int slot) {
    if (slot < 0 || slot > 3 || !engine.presenting()) return true;
    const auto* sys = engine.get<engine::GameSystem>();
    if (!sys) return true;
    const auto& player = sys->players[std::size_t(slot)];
    if (!player.joined || player.hp <= 0) return true;
    if (const auto* windows = engine.get<engine::SubWindowManager>(); windows && (windows->shared_window_open() || windows->own_window_open(slot)))
        return true;
    if (engine.own_scene_running(slot)) return true;
    // A talk and every scene that holds the player take its control or freeze
    // it (OFCTRL, ONFREEZE): what closes a quick panel, too.
    const auto* models = engine.get<engine::ModelCtrlManager>();
    const auto* model = models ? models->player(slot) : nullptr;
    return !model || model->panel_open || !model->control_enabled || model->frozen;
}

void WeaponWindowHud::observe(const engine::PortEvent& event, const LocalSlots& slots, double now) {
    if (event.kind != engine::PortEvent::Kind::weapon_switched || !slots(event.slot)) return;
    auto& window = windows_[std::size_t(event.slot)];
    // (Another press while it stands: more time, no new fade in.)
    if (!window.open || now >= window.until || now < window.opened) window.opened = now;
    window.open = true;
    window.refused = event.extra == 0;
    window.until = now + (window.refused ? kWeaponRefusedSeconds : kWeaponWindowSeconds);
    window.stale = true;
}

void WeaponWindowHud::update(const engine::Engine& engine, const LocalSlots& slots, double now) {
    for (int slot = 0; slot < 4; ++slot) {
        auto& window = windows_[std::size_t(slot)];
        if (!window.open) continue;
        // (A clock behind the press: a test run's loaded state.)
        if (now >= window.until || now < window.opened || !slots(slot) || weapon_window_blocked(engine, slot)) {
            window.open = false;
            continue;
        }
        if (!window.stale) continue;
        window.stale = false;
        window.cells = weapon_cells(engine, slot);
        window.title.font = nullptr; // (its text is read again with the font)
    }
}

void WeaponWindowHud::read_title(const engine::Engine& engine, const engine::FontImage& font, Window& window) const {
    auto& title = window.title;
    title.font = &font;
    title.binding = font.binding.get();
    title.x_scale = 1;
    title.width = 0;
    const auto* hand = hand_of(window.cells);
    title.text = window.refused ? std::u16string(kNoOtherWeapon.begin(), kNoOtherWeapon.end())
                 : hand         ? engine::decode_game_text(hand->name)
                                : std::u16string();
    // The display language, by the whole English text (TextCtlManager::
    // display_text's rule: a translation the font cannot draw stays English).
    if (const auto* catalog = engine.display_text(); catalog && !title.text.empty())
        if (auto shown = catalog->resolve(title.text); shown && !missing_glyph(font, shown->text)) {
            title.text = std::move(shown->text);
            title.x_scale = shown->squeeze;
        }
    // The cell shows what kind of weapon it is: no sword before the name.
    title.text.erase(0, std::min(title.text.find_first_not_of(std::u16string{kWeaponPicture, u' '}), title.text.size()));
}

void WeaponWindowHud::texts(const engine::DrawItem& anchor, const engine::FontImage& font, Window& window, float alpha,
                            std::vector<engine::DrawItem>& out) {
    std::uint64_t instance = 0x57505400; // ("WPT")
    // The line on top, by its capitals' foot and height (as the Next LV line).
    const auto capital = font.glyphs.find(U'L');
    auto& title = window.title;
    if (capital != font.glyphs.end() && capital->second.height > 0 && !title.text.empty()) {
        const auto& cell = capital->second;
        const float k = look_.cap_height / (cell.height * (kCapTop - kCapBottom));
        const float room = window.refused ? look_.right - look_.left - 2 * look_.text_left : look_.name_width;
        if (title.width <= 0) {
            title.width = text_width(font, title.text) * k * title.x_scale;
            if (title.width > room) {
                title.x_scale *= room / title.width;
                title.width = room;
            }
        }
        // (One cell in the middle: the refused press's line stands over it.)
        const float x = window.refused ? (look_.left + look_.right - title.width) / 2 : look_.left + look_.text_left;
        const auto* hand = hand_of(window.cells);
        const auto colour = window.refused || !hand ? look_.text : solid(hand->colour);
        add(out, panel_text(anchor, title.line.get(font, title.text, title.x_scale), font, x,
                            look_.text_foot - (cell.y_offset + cell.height * kCapBottom) * k, k, faded(colour, alpha), instance++));
    }
    // The elements: the font's own pictures in their own colours.
    const auto shown = shown_cells(window.cells, window.refused);
    for (int place = 0; place < 3; ++place) {
        const auto* cell = shown[std::size_t(place)];
        if (!cell || cell->device < 0 || !cell->element) continue;
        const auto element = std::size_t(std::clamp(*cell->element, 0, 3));
        const char16_t code = kElementGlyphs[element];
        const auto found = font.glyphs.find(std::uint32_t(code));
        if (found == font.glyphs.end() || found->second.height <= 0) continue;
        const auto& glyph = found->second;
        const auto box = weapon_cell_box(look_, place);
        const float k = look_.element / (glyph.height * kGlyphInk);
        add(out, panel_text(anchor, elements_[element].get(font, std::u16string_view(&code, 1)), font,
                            box.right - look_.element_gap - (glyph.x_offset + glyph.width) * k,
                            box.bottom + look_.element_gap - (glyph.y_offset + glyph.height * kGlyphFoot) * k, k,
                            faded({1, 1, 1, 1}, alpha, cell->usable ? 1.0f : look_.dim), instance++));
    }
}

void WeaponWindowHud::collect(const HudContext& hud, std::vector<HudInsert>& inserts) {
    if (!open()) return;
    const auto* numbers = hud.engine.get<engine::NumberCtrlManager>();
    if (!numbers) return;
    const auto* font = game_font(hud.engine);
    for (int slot = 0; slot < 4; ++slot) {
        auto& window = windows_[std::size_t(slot)];
        if (!window.open) continue;
        const float alpha = weapon_window_alpha(hud.now, window.opened, window.until);
        const auto* node = numbers->geometry_node("hpnm", slot);
        const auto* anchor = drawn_item(hud.items, node);
        if (!anchor || alpha <= 0) continue; // (the panel is not drawn: no window either)
        // The second side quest's counter stands where the window opens: as
        // under the game's own quick panel it is covered for that moment, so
        // the window goes after the later of the two.
        if (const auto* digits = numbers->geometry_node("questnm0", slot))
            if (const auto* counter = drawn_item(hud.items, digits); counter && counter > anchor) node = digits;
        items_.clear();
        weapon_window_shapes(*anchor, window.cells, window.refused, alpha, look_, items_);
        if (font && font->binding) {
            if (window.title.font != font || window.title.binding != font->binding.get()) read_title(hud.engine, *font, window);
            texts(*anchor, *font, window, alpha, items_);
        }
        for (auto& item : items_) inserts.push_back({node, std::move(item)});
    }
    items_.clear();
}

bool WeaponWindowHud::open() const {
    return std::any_of(windows_.begin(), windows_.end(), [](const Window& window) { return window.open; });
}

void WeaponWindowHud::reset() {
    for (auto& window : windows_) window = {};
    for (auto& line : elements_) line.clear();
}

} // namespace dw4::game
