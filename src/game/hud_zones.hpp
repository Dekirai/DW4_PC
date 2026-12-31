#pragma once

// The boxes the overlays take on the game screen in this picture. Each
// overlay reports its own box; whoever looks for free room (the arrows to
// team mates) reads the list. No overlay has to know another, and a later
// one only adds a line here.
//
// Every box is in ImGui units (origin top left). The overlays are drawn in
// an order of their own, so a reader may come before a reporter: boxes()
// takes what was reported in this picture, and for a zone nobody reported
// yet the last picture's box. A box that went away therefore stays one
// picture longer, which nobody sees.
#include "hud_layout.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace dw4::engine {
class Engine;
}

namespace dw4::game {

struct HudBox {
    float left{}, top{}, right{}, bottom{};
    float width() const { return right - left; }
    float height() const { return bottom - top; }
    bool empty() const { return !(right > left && bottom > top); }
    bool overlaps(const HudBox& o) const { return left < o.right && o.left < right && top < o.bottom && o.top < bottom; }
};

enum class HudZone : std::uint8_t {
    status,       // the players' panels, higher while a quick panel or the weapon window is open
    quest,        // the quest stages' timer and name, upper left of the 4:3 picture
    boss,         // a boss's HP bar, top centre
    minimap,      // upper right
    messages,     // notices with a frame (achievements, items, events), upper right
    touch_menu,   // the menu button for touch, under the minimap
    connection,   // the ping box
    state,        // the state notice, upper left
    group,        // go along, party invite and follow lines, top centre
    online_lines, // the online notices, bottom centre
    chat,         // the chat box, left
    notice,       // a server notice's band across the picture
    results,      // the results after a boss (hud_results.hpp), top centre
    panels,       // the second screen's panels as a window over the game (screen2.hpp), wherever the player put it
    warning,      // attack cues for local players
    combat_meter, // local DPS and EXP per minute
    count
};

class HudZones {
public:
    // A new picture (once per ImGui frame, before anything is drawn into it).
    void begin();
    // A box of this picture (a zone may have several); an empty one is none.
    void report(HudZone zone, const HudBox& box);
    // Every box in use (see above).
    std::vector<HudBox> boxes() const;
    // A zone's boxes joined, nullopt while it takes no room.
    std::optional<HudBox> box(HudZone zone) const;

private:
    struct Zone {
        bool reported = false;
        std::vector<HudBox> now, last;
    };
    std::array<Zone, std::size_t(HudZone::count)> zones_{};
};

// The game picture on the window, in ImGui units: `wide` the whole 3D
// picture, `screen` the 4:3 part its 2D layers stand on.
struct HudFrame {
    HudBox wide, screen;
    // A box of the 2D layers' own units (x -320..320, y -240..240, y up).
    HudBox layer_box(float x0, float y0, float x1, float y1) const;
    // Pixels of the original 640 x 480 picture to ImGui units.
    float unit() const { return screen.height() / 480.0f; }
};
// A GL viewport (pixels, origin bottom left) as a box in ImGui units.
HudBox viewport_box(int x, int y, int width, int height, int window_height, float dpi_x, float dpi_y);

// How much of the picture's height the players' panels take from below, with
// a counter over each panel (the second side quest: up to layer y -96), and
// with a quick panel, the weapon window or a keeper's sign open (they reach
// panel y +98, the sign a little less).
inline constexpr float kPanelZone = 0.28f, kCounterPanelZone = 0.31f, kOpenPanelZone = 0.38f;

// A boss's HP bar that stands at x, y of the 2D layers: 480 wide and 24 high,
// with a little air. (Every bar stands at 0, 205 but the first side quest's,
// which stands at 40, 205.)
inline constexpr float kBossBarX = 0, kBossBarY = 205;
HudBox boss_bar_box(const HudFrame& frame, float x = kBossBarX, float y = kBossBarY);

// Whether a keeper's sign stands over this slot's panel ("This is the Weapon
// Shop."): with two or more players each has such a box, in the place of the
// quick panels. (A lone player's sign is the strip beside the panel.)
bool sign_box_stands(const engine::Engine& engine, int slot);

// The game's own HUD: the panels, the quest plates and a boss's HP bar,
// read from the engine after its step. `weapon_window`: the port's weapon
// window is open at one of this machine's panels.
void report_game_zones(HudZones& zones, const engine::Engine& engine, const HudFrame& frame, bool weapon_window,
                       std::optional<StatusLayout> layout = {});

} // namespace dw4::game
