// The weapon shop's preview (weapon_preview.hpp): where its panel stands in
// 4:3 and in widescreen, how the game's window stretches, how a name breaks,
// how one or two weapons share the room; and with the game data (argument 1)
// the real shop: the panel comes with the buy list, shows the weapon of the
// row under the cursor and never another one (scrolling and turning pages
// without a pause), shows nothing on a sold-out line, leaves the engine's
// picture list alone and lets everything go when the shop closes.
#include "weapon_preview.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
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

// The shop's windows and the button help, measured on their meshes.
constexpr float kPriceRight = 238, kHelpBottom = 156, kMessageTop = -125.5f;

void panel() {
    for (const float half : {320.0f, 384.0f, 426.7f, 560.0f}) {
        const auto r = weapon_panel(half);
        check(r.left > kPriceRight && r.top < kHelpBottom && r.bottom > kMessageTop, "beside the prices, below the help, above the message");
        check(r.right <= half - 8 && r.width() >= 60 && r.width() <= 180, "inside the picture, " + std::to_string(r.width()) + " wide");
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

void layouts() {
    const TurningBody sword{2, 7}, gun{6, 3};
    const auto fits = [](const std::vector<TurningBody>& bodies, float width, float height) {
        const auto l = layout_bodies(bodies, width, height);
        float left = 0, right = 0, top = 0, bottom = 0;
        for (std::size_t i = 0; i < bodies.size(); ++i) {
            const float c = std::cos(l.lean), s = std::sin(l.lean), p = std::sin(kPreviewPitch);
            // (The nearest point of the turn is drawn larger by the lens.)
            const float lens = l.distance / (l.distance - bodies[i].radius);
            const float x = bodies[i].radius * c + bodies[i].half_height * s, y = bodies[i].half_height * c + bodies[i].radius * (s + p);
            left = std::min(left, (l.at[i].x - x) * l.scale * lens);
            right = std::max(right, (l.at[i].x + x) * l.scale * lens);
            bottom = std::min(bottom, (l.at[i].y - y) * l.scale * lens);
            top = std::max(top, (l.at[i].y + y) * l.scale * lens);
        }
        check(l.scale > 0 && left >= -width * 0.52f && right <= width * 0.52f && bottom >= -height * 0.52f && top <= height * 0.52f,
              "inside " + std::to_string(int(width)) + " x " + std::to_string(int(height)));
        check(right - left > width * 0.8f || top - bottom > height * 0.8f, "and it fills it");
        return l;
    };
    for (const auto& [width, height] : {std::pair{150.0f, 220.0f}, std::pair{50.0f, 200.0f}}) {
        for (const auto& body : {sword, gun, TurningBody{1.5f, 5.5f}, TurningBody{7.5f, 10}}) {
            (void)fits({body}, width, height);
            const auto pair = fits({body, body}, width, height);
            check(near(pair.at[0].x, -pair.at[1].x) && near(pair.at[0].y, -pair.at[1].y), "a pair stands around the middle");
        }
    }
    check(fits({sword}, 150, 220).lean > 0 && fits({sword}, 50, 200).lean < fits({sword}, 150, 220).lean, "a slender one leans where there is room");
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
}

struct Shop {
    std::unique_ptr<Engine> engine;
    WeaponPreview preview;
    std::vector<DrawItem> items;
    FrameCamera camera;
    Vec4f clear{};
    ShadowFrame shadow;
    const std::vector<DrawItem>* picture{};
    std::size_t released{}, wrong{}, right{}, empty{};
    double longest{};
    WeaponPreviewLook look = WeaponPreviewLook::alone;

    SubWindowManager& windows() { return *engine->get<SubWindowManager>(); }
    std::string row_model() {
        const auto row = windows().shop_row();
        if (!row || row->row >= int(row->stock->size()) || !(*row->stock)[std::size_t(row->row)]) return {};
        const auto& device = *(*row->stock)[std::size_t(row->row)];
        return device.type == 0 ? engine->get<DatabaseManager>()->text("weapon", device.record, "MODEL") : std::string();
    }
    void step(std::uint32_t buttons = 0) {
        std::array<dw4::PadSample, 4> pads{};
        pads[0].connected = true;
        pads[0].buttons = buttons;
        engine->step(pads);
        if (engine->held()) return;
        engine->render(items, camera, clear, &shadow);
        const std::size_t before = items.size();
        const auto start = std::chrono::steady_clock::now();
        picture = &preview.add(*engine, items, double(engine->frame()) * dw4::engine::kFieldSeconds, 426.7f, look);
        longest = std::max(longest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        check(items.size() == before, "the engine's list stays as it is");
        released += preview.take_released().size();
        if (preview.shown().empty()) ++empty;
        else if (preview.shown() == row_model()) ++right;
        else ++wrong;
    }
    // The lobby's weapon shop stage with a level 50 Agumon.
    void start(const std::string& data) {
        const auto cards = std::filesystem::temp_directory_path() / "dw4_weapon_preview_tests";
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
    }
    void idle(int frames) {
        for (int i = 0; i < frames; ++i) step();
    }
    // The loader gets real time, as between two pictures.
    void settle() {
        for (int i = 0; i < 100 && preview.shown() != row_model(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            step();
        }
    }
};

void shop(const std::string& data, WeaponPreviewLook look) {
    Shop s;
    s.look = look;
    s.start(data);
    check(s.picture == &s.items && s.preview.shown().empty() && s.preview.kept() == 0, "no shop: the list itself, nothing loaded");
    Packet open;
    open.strings = {"WPU"};
    open.ints.push_back(0);
    s.engine->messenger().send(*s.engine, "SUBWND", std::nullopt, -1, "GENERATE", open);
    s.idle(120);
    check(!s.windows().shop_row() && s.picture == &s.items, "the shop's menu: no panel");
    s.step(b::a);
    s.idle(90);
    check(bool(s.windows().shop_row()), "the buy list is open");
    s.settle();
    check(s.preview.shown() == s.row_model() && s.picture != &s.items && s.picture->size() > s.items.size(), "the panel shows the first row's weapon");
    // As fast as the pad allows: down through the page, page after page.
    std::set<std::string> seen;
    std::set<int> rows;
    for (int i = 0; i < 1500; ++i) {
        s.step(i % 5 < 2 ? (i % 200 < 10 ? b::right : b::down) : 0);
        if (const auto row = s.windows().shop_row()) rows.insert(row->row);
        if (!s.preview.shown().empty()) seen.insert(s.preview.shown());
    }
    check(s.wrong == 0, std::to_string(s.wrong) + " pictures with another row's weapon");
    check(rows.size() > 12 && seen.size() > 2, std::to_string(rows.size()) + " rows, " + std::to_string(seen.size()) + " weapons seen");
    s.settle();
    check(s.preview.shown() == s.row_model(), "the last row's weapon stands there");
    check(s.preview.kept() <= WeaponPreview::kMaxWeapons, "the cache keeps its limit");
    // A sold-out line shows nothing.
    const auto row = *s.windows().shop_row();
    const auto kept = (*row.stock)[std::size_t(row.row)];
    auto& stock = *s.windows().shop_stock(6);
    stock[std::size_t(row.row)] = ItemDevice{3, 185};
    s.idle(3);
    check(s.preview.shown().empty() && s.picture != &s.items, "a sold-out line: the panel stands empty");
    stock[std::size_t(row.row)] = kept;
    const std::size_t loaded = s.preview.kept();
    for (int i = 0; i < 6 && s.windows().window_open(); ++i) {
        s.step(b::b);
        s.idle(90);
    }
    check(!s.windows().shop_row() && s.picture == &s.items && s.preview.kept() == 0 && s.released >= loaded, "closed: everything goes");
    check(s.wrong == 0, "never another row's weapon");
    std::cout << (look == WeaponPreviewLook::held ? "held" : "alone") << ": " << rows.size() << " rows, " << seen.size() << " weapons, " << s.right
              << " pictures with the row's weapon, " << s.empty << " without one, " << s.longest << " ms the longest\n";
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
        if (!data.empty()) {
#ifdef _WIN32
            _putenv_s("DW4_LEVEL", "50"); // (the stock follows player 1's level)
#else
            setenv("DW4_LEVEL", "50", 1);
#endif
            shop(data, WeaponPreviewLook::alone);
            shop(data, WeaponPreviewLook::held);
        } else {
            std::cout << "(no game data: the shop is skipped)\n";
        }
        std::cout << checks << " weapon preview checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Weapon preview test failure: " << error.what() << '\n';
        return 1;
    }
}
