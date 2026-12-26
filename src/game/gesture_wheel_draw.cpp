// The gesture wheel's picture (gesture_wheel.hpp): eight words on an ellipse,
// what the wheel is and how it goes on in the middle. On the background of
// ImGui's windows, like the chat's box: the /notice stays above it. All sizes
// follow the 4:3 picture's height, so it is as large on 16:9.
#include "gesture_wheel.hpp"

#include "button_prompts.hpp"
#include "gesture_ui.hpp"
#include "host_view.hpp"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include <string_view>

namespace dw4::game {
namespace {

// In lines of 480.
constexpr float kText = 14, kTitle = 18, kSmall = 11;
constexpr float kLargestText = 20; // (the menus' size makes the words larger, up to this)
constexpr float kMiddleWidth = 144; // the free width between the outer places, a bright one too

ImU32 colour(std::uint32_t rgba, float alpha = 1.0f) {
    return IM_COL32((rgba >> 24) & 0xFFu, (rgba >> 16) & 0xFFu, (rgba >> 8) & 0xFFu, unsigned(float(rgba & 0xFFu) * alpha + 0.5f));
}
constexpr std::uint32_t kPanel = 0x101A38FFu, kEdge = 0x8CA0D2FFu, kInk = 0xDCE6FFFFu, kBright = 0xFFFFFFFFu, kGold = 0xFFD24BFFu,
                        kDim = 0x8E9ABAFFu;

struct Pen {
    ImDrawList* draw;
    ImFont* font;

    float width(std::string_view text, float px) const {
        return font->CalcTextSizeA(px, FLT_MAX, 0, text.data(), text.data() + text.size()).x;
    }
    // The size at which the text fits the width (`px` when it does already).
    float fit(std::string_view text, float px, float room) const {
        const float w = width(text, px);
        return w > room && w > 0 ? std::max(1.0f, std::floor(px * room / w)) : px;
    }
    void text(std::string_view text, float x, float y, float px, ImU32 ink) const {
        const ImVec2 at{std::round(x), std::round(y)};
        const auto alpha = (ink >> IM_COL32_A_SHIFT) & 255;
        draw->AddText(font, px, {at.x + 1, at.y + 1}, IM_COL32(0, 0, 0, alpha * 3 / 4), text.data(), text.data() + text.size());
        draw->AddText(font, px, at, ink, text.data(), text.data() + text.size());
    }
    void centred(std::string_view line, float x, float y, float px, ImU32 ink) const { text(line, x - width(line, px) * 0.5f, y - px * 0.5f, px, ink); }
};

// "{A} Play   {B} Close" with the pictures of the device the wheel's player
// uses (a further player's own pad, not player 1's): the menus' two buttons
// on a pad, the game's A and B keys on the keyboard. The names without
// pictures.
struct Hint {
    const ButtonPrompts* prompts = nullptr;
    PadFamily family = PadFamily::generic;
    PromptControl play = PromptControl::confirm, close = PromptControl::back;

    explicit Hint(int player) {
        const ButtonPrompts* active = ButtonPrompts::active_prompts();
        if (!active) return;
        family = active->family(player);
        if (active->texture(family)) prompts = active;
        if (family == PadFamily::keyboard) {
            play = PromptControl::a;
            close = PromptControl::b;
        }
    }
    static constexpr const char* kPlay = " Play";
    static constexpr const char* kClose = " Close";
    std::string plain() const { return prompt_plain(std::string("{") + prompt_control_token(play) + "} Play   {" + prompt_control_token(close) + "} Close"); }
    static float icon(float px) { return std::round(px * 1.35f); }
    float width(const Pen& pen, float px) const {
        return prompts ? 2 * icon(px) + pen.width(kPlay, px) + pen.width("   ", px) + pen.width(kClose, px) : pen.width(plain(), px);
    }
    void picture(const Pen& pen, PromptControl control, float x, float y, float size) const {
        const auto uv = prompts->icon_uv(control); // (every family's pictures lie in the same places)
        pen.draw->AddImage(ImTextureRef(ImTextureID(std::uintptr_t(prompts->texture(family)))), {x, y}, {x + size, y + size}, {uv[0], uv[1]},
                           {uv[2], uv[3]});
    }
    void draw(const Pen& pen, float x, float y, float px, ImU32 ink) const {
        if (!prompts) return pen.centred(plain(), x, y, px, ink);
        const float size = icon(px), top = std::round(y - size * 0.5f), line = y - px * 0.5f;
        x = std::round(x - width(pen, px) * 0.5f);
        picture(pen, play, x, top, size);
        x += size;
        pen.text(kPlay, x, line, px, ink);
        x = std::round(x + pen.width(kPlay, px) + pen.width("   ", px));
        picture(pen, close, x, top, size);
        pen.text(kClose, x + size, line, px, ink);
    }
};

} // namespace

void draw_gesture_wheel(const GestureWheel& wheel, const GestureUi& ui, bool name_player, ImFont* font) {
    if (!wheel.open()) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    if (display.x <= 0 || display.y <= 0) return;
    // The 4:3 picture in the middle of the window.
    const float scale = std::min(display.x / 640.0f, display.y / 480.0f);
    const ImVec2 origin{(display.x - 640.0f * scale) * 0.5f, (display.y - 480.0f * scale) * 0.5f};
    const Pen pen{ImGui::GetBackgroundDrawList(), font ? font : ImGui::GetFont()};
    // Text no smaller than the menus', as far as the places have room for it.
    const float larger = std::clamp(ui_px(13.0f) / (kText * scale), 1.0f, kLargestText / kText);
    const float text = std::round(kText * scale * larger), small = std::round(kSmall * scale * larger), title = std::round(kTitle * scale);
    const float edge = std::max(1.0f, scale), round = 6 * scale;
    const auto aimed = wheel.aimed();

    const auto place = [&](std::size_t i, bool bright) {
        const auto point = gesture_place_point(i);
        const ImVec2 at{origin.x + point.x * scale, origin.y + point.y * scale};
        const auto& button = ui.wheel[i];
        const float grow = bright ? 1.08f : 1.0f;
        const float half_w = kGesturePlaceWidth * scale * 0.5f * grow, half_h = kGesturePlaceHeight * scale * 0.5f * grow;
        const ImVec2 low{std::round(at.x - half_w), std::round(at.y - half_h)}, high{std::round(at.x + half_w), std::round(at.y + half_h)};
        const bool empty = button.id == 0 || button.label.empty(), grey = empty || !button.grey.empty();
        pen.draw->AddRectFilled(low, high, bright && !grey ? colour(0x3C62C8FFu, 0.95f) : colour(kPanel, empty ? 0.4f : 0.78f), round);
        pen.draw->AddRect(low, high, bright ? colour(grey ? kDim : kBright) : colour(kEdge, empty ? 0.3f : 0.7f), round, bright ? 2 * edge : edge);
        if (empty) {
            const float dash = 6 * scale;
            pen.draw->AddLine({at.x - dash, at.y}, {at.x + dash, at.y}, colour(kDim, bright ? 0.9f : 0.5f), 2 * edge);
            return;
        }
        const float px = pen.fit(button.label, text, 2 * half_w - 10 * scale);
        pen.centred(button.label, at.x, at.y, px, grey ? colour(kDim, bright ? 1.0f : 0.7f) : colour(button.playing ? kGold : bright ? kBright : kInk));
        if (!bright || button.grey.empty()) return;
        // Why it does nothing now, under it.
        const float reason = pen.fit(button.grey, small, 2 * half_w), w = pen.width(button.grey, reason);
        const float y = high.y + 3 * scale;
        pen.draw->AddRectFilled({at.x - w * 0.5f - 4 * scale, y}, {at.x + w * 0.5f + 4 * scale, y + reason + 3 * scale}, colour(kPanel, 0.85f), 3 * scale);
        pen.centred(button.grey, at.x, y + reason * 0.5f + 1.5f * scale, reason, colour(kGold));
    };
    for (std::size_t i = 0; i < kGesturePlaces; ++i)
        if (aimed != i) place(i, false);
    if (aimed) place(*aimed, true); // (over its neighbours)

    // The middle: whose wheel, what it is, what to do.
    const ImVec2 centre{origin.x + 320.0f * scale, origin.y + 0.44f * 480.0f * scale};
    const float room = kMiddleWidth * scale;
    const std::string player = name_player ? "P" + std::to_string(wheel.player() + 1) : std::string();
    const Hint hint(wheel.player());
    constexpr std::string_view kRelease = "Release to play";
    float line = text;
    if (const float w = wheel.held() ? pen.width(kRelease, line) : hint.width(pen, line); w > room - 16 * scale)
        line = std::max(1.0f, std::floor(line * (room - 16 * scale) / w));
    const float line_width = wheel.held() ? pen.width(kRelease, line) : hint.width(pen, line);
    const float half = std::max(line_width, pen.width(kGesturesTitle, title)) * 0.5f + 8 * scale;
    const float line_height = Hint::icon(line);
    const float top = centre.y - title - 6 * scale - (player.empty() ? 0.0f : text + 4 * scale), foot = centre.y + line_height + 6 * scale;
    pen.draw->AddRectFilled({std::round(centre.x - half), std::round(top)}, {std::round(centre.x + half), std::round(foot)}, colour(kPanel, 0.6f), round);
    if (!player.empty()) pen.centred(player, centre.x, top + 4 * scale + text * 0.5f, text, colour(kBright));
    pen.centred(kGesturesTitle, centre.x, centre.y - 2 * scale - title * 0.5f, title, colour(kGold));
    const float line_y = centre.y + 2 * scale + line_height * 0.5f;
    if (wheel.held()) pen.centred(kRelease, centre.x, line_y, line, colour(kInk));
    else hint.draw(pen, centre.x, line_y, line, colour(kInk));
}

} // namespace dw4::game
