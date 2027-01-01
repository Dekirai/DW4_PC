// The online chat on the PC (chat_overlay.hpp).
#include "chat_overlay.hpp"

#include "chat_draw.hpp"
#include "look_draw.hpp"
#include "host_view.hpp"
#include "online/session.hpp"
#include "settings.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <ctime>

namespace dw4::game {
namespace chat = online::chat;

namespace {
ImU32 im_colour(std::uint32_t rgba, float alpha) {
    const float a = float(rgba & 0xFFu) * std::clamp(alpha, 0.0f, 1.0f);
    return IM_COL32((rgba >> 24) & 0xFFu, (rgba >> 16) & 0xFFu, (rgba >> 8) & 0xFFu, unsigned(a + 0.5f));
}

// The box's place and size (the chat design 5.1): the window's left edge
// (on 16:9 it starts in the bar beside the 4:3 picture), its foot at 62 % of
// the height: above the quick panel that opens over player 1's status
// panel, below the quest timer. Rows of 14 / 480 of the height at scale 100.
constexpr float kBoxFoot = 0.62f;
constexpr float kRowOf480 = 14.0f;
// The box's strength while the gesture wheel is open.
constexpr float kDimmed = 0.34f;

// The label's colour (the channel the line goes to).
std::uint32_t label_colour(const std::string& label) {
    if (label == "Instance") return 0x8CC8FFFFu;
    if (label == "Party") return 0x7DE67DFFu;
    if (label == "Notice") return 0xFFD24BFFu;
    if (label == "Global") return chat::kGlobalColour;
    if (label == "Command") return 0xB9B9B9FFu;
    if (label.starts_with("To ") || label == "Whisper" || label == "Reply") return 0xFFA0D2FFu;
    return 0xFFFFFFFFu;
}
} // namespace

// A face is a few primitives in a local square, independent of the system's
// emoji fonts. Use the same shapes in the shortcut strip and the log.
void draw_chat_emote(ImDrawList* draw, chat::Face face, ImVec2 centre, float side, float alpha) {
    if (!draw || alpha <= 0 || side <= 0) return;
    using chat::Face;
    const auto pt = [&](float x, float y) { return ImVec2(centre.x + side * x, centre.y + side * y); };
    const ImU32 dark = im_colour(0x231A32FFu, alpha), pink = im_colour(0xEA3860FFu, alpha), blue = im_colour(0x52C9FFFFu, alpha);
    const float stroke = std::max(1.0f, side * 0.075f);
    const auto dot = [&](float x, float y, float r, ImU32 colour) { draw->AddCircleFilled(pt(x, y), r * side, colour, 12); };
    const auto line = [&](float x, float y, float xx, float yy) { draw->AddLine(pt(x, y), pt(xx, yy), dark, stroke); };
    const auto arc = [&](float x, float y, float radius, bool below) {
        const float pi = 3.14159265f, mid = (below ? 0.5f : 1.5f) * pi;
        draw->PathArcTo(pt(x, y), side * radius, mid - 1.15f, mid + 1.15f, 8);
        draw->PathStroke(dark, stroke);
    };
    dot(0, 0.02f, 0.49f, dark);
    dot(0, -0.02f, 0.45f, im_colour(face == Face::angry ? 0xFF7956FFu : 0xFFCA48FFu, alpha));
    for (float x : {-0.17f, 0.17f}) {
        if (face == Face::love) {
            dot(x - 0.054f, -0.15f, 0.088f, pink);
            dot(x + 0.054f, -0.15f, 0.088f, pink);
            draw->AddTriangleFilled(pt(x - 0.138f, -0.13f), pt(x + 0.138f, -0.13f), pt(x, 0.04f), pink);
        } else if (face == Face::cool) {
            draw->AddRectFilled(pt(x - 0.145f, -0.19f), pt(x + 0.145f, 0.025f), dark, 0.06f * side);
            draw->AddLine(pt(x - 0.09f, -0.05f), pt(x, -0.15f), blue, stroke * 0.55f);
        } else if (face == Face::laugh || (face == Face::wink && x > 0)) {
            arc(x, -0.04f, 0.09f, false);
        } else {
            dot(x, -0.085f, 0.063f, dark);
            if (face == Face::angry) line(x * 1.7f, -0.27f, x * 0.45f, -0.14f);
        }
    }
    if (face == Face::cool) line(-0.4f, -0.18f, 0.4f, -0.18f);
    if (face == Face::sad) dot(0.25f, 0.09f, 0.082f, blue);
    if (face == Face::wow) dot(0, 0.17f, 0.125f, dark);
    else if (face == Face::laugh) {
        draw->PathArcTo(pt(0, 0.08f), side * 0.235f, 0, 3.14159265f, 10);
        draw->PathFillConvex(dark);
        draw->AddLine(pt(-0.08f, 0.24f), pt(0.08f, 0.24f), pink, stroke);
    } else if (face == Face::sad || face == Face::angry) arc(0, 0.325f, 0.18f, false);
    else arc(0, 0.025f, 0.225f, true);
}

namespace {
// Measure and paint exactly the same runs, including their spaces. A colour
// change at a player's name is a boundary between runs too.
float chat_run(const ChatInk& ink, std::u32string_view text, ImDrawList* draw, ImVec2 at, ImU32 colour, bool shadow) {
    const auto alpha = (colour >> IM_COL32_A_SHIFT) & 255;
    float advance = 0;
    while (!text.empty()) {
        if (online::look::cell(text.front())) {
            if (draw) online::look::draw_cell(draw, text.front(), {at.x + advance + ink.px * .5f, at.y + ink.px * .5f}, ink.px, float(alpha) / 255);
            advance += ink.px;
            text.remove_prefix(1);
        } else if (const auto* emote = chat::emote_at(text.front())) {
            if (draw) draw_chat_emote(draw, emote->face, {at.x + advance + ink.px * 0.5f, at.y + ink.px * 0.5f}, ink.px, float(alpha) / 255.0f);
            advance += ink.px;
            text.remove_prefix(1);
        } else {
            const auto count = std::size_t(std::find_if(text.begin(), text.end(), [](char32_t c) { return chat::emote_at(c) || online::look::cell(c); }) - text.begin());
            const std::string run = online::wire::encode_utf8(text.substr(0, count));
            if (draw) {
                if (shadow) draw->AddText(ink.font, ink.px, {at.x + advance + 1, at.y + 1}, IM_COL32(0, 0, 0, alpha * 3 / 4), run.c_str());
                draw->AddText(ink.font, ink.px, {at.x + advance, at.y}, colour, run.c_str());
            }
            advance += ink.font->CalcTextSizeA(ink.px, FLT_MAX, 0, run.c_str()).x;
            text.remove_prefix(count);
        }
    }
    return advance;
}
} // namespace

float ChatInk::width(std::u32string_view text) const { return chat_run(*this, text, nullptr, {}, 0, false); }

void ChatInk::row(ImDrawList* draw, std::u32string_view text, ImVec2 at, ImU32 colour, bool shadow) const {
    chat_run(*this, text, draw, at, colour, shadow);
}

float ChatInk::block(std::u32string_view text, float width_px, ImDrawList* draw, ImVec2 at, ImU32 colour,
                     std::size_t name_chars, std::uint32_t sender_colour) const {
    const auto lines = chat::wrap(text, width_px, [&](std::u32string_view run) { return width(run); });
    if (draw)
        for (const auto& line : lines) {
            auto body = std::u32string_view(line);
            auto cursor = at;
            if (name_chars && sender_colour) {
                const auto prefix = body.substr(0, name_chars);
                const auto alpha = (colour >> IM_COL32_A_SHIFT) & 255;
                row(draw, prefix, at, im_colour(sender_colour, float(alpha) / 255), false);
                cursor.x += width(prefix);
                body.remove_prefix(prefix.size());
                name_chars = 0;
            }
            row(draw, body, cursor, colour);
            at.y += px;
        }
    return float(lines.size()) * px;
}

// ---- The keys.

bool ChatOverlay::event(const SDL_Event& e, online::Session* session, bool available, const Settings& settings, double now,
                        SDL_Window* window) {
    if (!line_.is_open()) {
        if (!available || !session || e.type != SDL_EVENT_KEY_DOWN || e.key.repeat) return false;
        if (e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) return false;
        // (Online the chat key wins over a game binding of the same key.)
        if (e.key.scancode == settings.chat_key) {
            open(false, window);
            return true;
        }
        if (e.key.scancode == SDL_SCANCODE_KP_DIVIDE) {
            open(true, window);
            return true;
        }
        return false;
    }
    if (!session) return false;
    switch (e.type) {
    case SDL_EVENT_TEXT_INPUT: {
        const std::string_view text = e.text.text ? e.text.text : "";
        // (The opening key's own character, should the system still deliver it.)
        if (swallow_ && chat::length(text) == 1) {
            swallow_ = false;
            return true;
        }
        swallow_ = false;
        session->chat_tab_reset();
        (void)line_.insert(text);
        return true;
    }
    case SDL_EVENT_MOUSE_WHEEL:
        scroll_by(e.wheel.y > 0 ? 3 : e.wheel.y < 0 ? -3 : 0);
        return true;
    case SDL_EVENT_KEY_DOWN: break;
    default: return false;
    }
    // (F1 opens the menu, which closes the line; F11 the full screen.)
    if (e.key.key == SDLK_F1 || e.key.key == SDLK_F11) return false;
    if (e.key.scancode != SDL_SCANCODE_TAB) session->chat_tab_reset();
    const bool ctrl = (e.key.mod & SDL_KMOD_CTRL) != 0;
    if (ctrl && !(e.key.mod & (SDL_KMOD_ALT | SDL_KMOD_GUI)) && e.key.scancode >= SDL_SCANCODE_1 && e.key.scancode <= SDL_SCANCODE_8) {
        if (!e.key.repeat) full_until_ = line_.insert_emote(std::size_t(e.key.scancode - SDL_SCANCODE_1)) ? 0 : now + 1.5;
        return true;
    }
    switch (e.key.scancode) {
#ifdef SDL_PLATFORM_ANDROID
    case SDL_SCANCODE_AC_BACK:
#endif
    case SDL_SCANCODE_ESCAPE:
        if (!e.key.repeat) close(window);
        break;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
        if (!e.key.repeat) submit(*session, now, window);
        break;
    case SDL_SCANCODE_BACKSPACE: line_.backspace(); break;
    case SDL_SCANCODE_DELETE: line_.erase(); break;
    case SDL_SCANCODE_LEFT: line_.left(); break;
    case SDL_SCANCODE_RIGHT: line_.right(); break;
    case SDL_SCANCODE_HOME: line_.home(); break;
    case SDL_SCANCODE_END: line_.end(); break;
    case SDL_SCANCODE_UP: line_.up(); break;
    case SDL_SCANCODE_DOWN: line_.down(); break;
    case SDL_SCANCODE_TAB: line_.set(session->chat_tab(line_.text())); break;
    case SDL_SCANCODE_PAGEUP: scroll_by(long(std::max<std::size_t>(page_, 2) - 1)); break;
    case SDL_SCANCODE_PAGEDOWN: scroll_by(-long(std::max<std::size_t>(page_, 2) - 1)); break;
    case SDL_SCANCODE_V:
        if (ctrl)
            if (char* clip = SDL_GetClipboardText()) {
                // (One line: a pasted line break ends the paste.)
                std::string text(clip);
                SDL_free(clip);
                text = text.substr(0, text.find_first_of("\r\n"));
                (void)line_.insert(text);
            }
        break;
    default: break;
    }
    // Every other key is the line's too: typing never reaches the game.
    return true;
}

void ChatOverlay::update(bool available, SDL_Window* window) {
    swallow_ = false;
    if (line_.is_open() && !available) close(window);
}

void ChatOverlay::open(bool command, SDL_Window* window) {
    full_until_ = 0;
    if (command) line_.open_command();
    else line_.open();
    swallow_ = true;
    scroll_ = 0;
    unread_.seen_up_to(last_seq_);
    start_text_input(window, false, false, true);
}

void ChatOverlay::close(SDL_Window* window) {
    line_.close();
    closed_ = true;
    scroll_ = 0;
    // (An F1 field that wants the typing keeps SDL's text input.)
    if (window && !(ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput)) SDL_StopTextInput(window);
}

void ChatOverlay::submit(online::Session& session, double now, SDL_Window* window) {
    switch (session.chat_submit(line_.text(), now)) {
    case chat::Action::none:
    case chat::Action::gesture: // (the host plays it: Session::take_gesture_ask)
        line_.clear();
        close(window);
        break;
    case chat::Action::send:
        line_.sent();
        close(window);
        break;
    case chat::Action::set_channel: line_.clear(); break;
    case chat::Action::local: break; // (the refusal is in the box; the text stays for a fix)
    }
}

void ChatOverlay::scroll_by(long rows) {
    if (rows >= 0) scroll_ += std::size_t(rows);
    else scroll_ = scroll_ > std::size_t(-rows) ? scroll_ - std::size_t(-rows) : 0;
}

// ---- The box.

HudBox ChatOverlay::layout_preview(ImFont* font, const Settings& settings, double now, bool lower) {
    // Keep the live log, scroll position, unread marker and input untouched.
    ChatOverlay preview;
    preview.sample_ = true;
    preview.draw(chat::layout_sample(), {}, font, settings, false, now, lower);
    return preview.box();
}

void ChatOverlay::draw(const chat::Log& log, const std::string& label, ImFont* font, const Settings& settings, bool hide,
                       double now, bool lower) {
    box_ = {};
    if (&log != log_ || log.last_seq() < last_seq_) {
        log_ = &log;
        unread_ = {};
        scroll_ = 0;
    }
    last_seq_ = log.last_seq();
    if (!font) return;
    const bool typing = line_.is_open();
    if (hide && settings.chat_hide_in_scenes && !typing) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    if (display.x <= 0 || display.y <= 0) return;
    const auto& placement = settings.hud_layout(lower).chat;
    const float scale = std::clamp(float(settings.chat_scale * placement.size) / 10000.0f, 0.60f, 2.50f);
    const float row = std::round(std::max(16.0f, display.y * kRowOf480 / 480.0f) * scale);
    const ChatInk ink{font, std::round(row * 0.82f)};
    const float pad = row * 0.35f;
    const float margin = row * 0.5f;
    const float relative = float(placement.size) / 100.0f;
    const float width = std::min(display.x - 2 * margin, std::max({display.x * 0.4f * relative, display.y * 0.6f * relative, row * 18}));
    const float left = hud_edge(placement.x, display.x, width, margin, margin);
    if (width <= 2 * pad) return;
    const float limit = placement.y < 0 ? std::round(display.y * kBoxFoot) : display.y - 2 * margin;
    const float input_height = typing ? row * 2 + pad : 0;
    const auto measure = [&](std::u32string_view run) { return ink.width(run); };
    // (Behind the open gesture wheel the box steps back; never while typing.)
    const float strength = typing ? 1.0f : (dimmed_ ? kDimmed : 1.0f) * (float(placement.opacity) / 100.0f);

    chat::BoxInput in;
    in.mode = sample_ ? chat::BoxMode::on : chat::parse_box_mode(settings.chat_box);
    in.typing = typing;
    in.system_lines = settings.chat_system_lines;
    in.global = settings.chat_global;
    in.other_looks = settings.other_looks;
    in.timestamps = settings.chat_timestamps;
    in.show_seconds = sample_ ? 0 : settings.chat_fade;
    in.scroll = scroll_;
    in.now = now;
    in.lower_chat = lower_chat_;
    // At 200% or in a small window scroll sooner instead of losing the
    // oldest lines beyond the top edge of the screen.
    const auto fit = std::size_t(std::max(1.0f, std::floor((limit - input_height - 2 * pad) / row) - (scroll_ ? 1 : 0)));
    in.rows = std::min(in.rows, fit);
    in.rows_typing = std::min(in.rows_typing, fit);
    const auto view = chat::box_view(log, in, width - 2 * pad, measure);
    scroll_ = view.scroll;
    page_ = typing ? in.rows_typing : in.rows;
    // (Hidden in a scene the box returned above: what came meanwhile and
    // faded is missed, the marker tells once the box is back.)
    unread_.drawn(log, view, now);

    ImDrawList* draw = sample_ ? ImGui::GetForegroundDrawList() : ImGui::GetBackgroundDrawList();
    const float block = input_height + float(view.rows.size() + (scroll_ ? 1 : 0)) * row + 2 * pad;
    const float top = hud_edge(placement.y, display.y, block, margin, limit - block);
    const float foot = placement.y < 0 ? limit : top + block;
    if (view.visible || typing) box_ = {left, view.visible ? top : foot - input_height - pad, left + width, foot};
    if (view.visible) {
        float strongest = 0;
        for (const auto& r : view.rows) strongest = std::max(strongest, r.alpha);
        const float panel = (typing || scroll_ > 0 ? 0.86f : 0.64f * strongest) * strength;
        // (The game's message windows: a dark blue, translucent.)
        draw->AddRectFilled(ImVec2(left, top), ImVec2(left + width, foot), im_colour(0x101A38FFu, panel), row * 0.3f);
        if (typing || scroll_ > 0)
            draw->AddRect(ImVec2(left, top), ImVec2(left + width, foot), im_colour(0x8CA0D2FFu, 0.7f * strength), row * 0.3f, std::max(1.0f, row / 14));
        float y = top + pad;
        for (const auto& r : view.rows) {
            const std::uint32_t colour = chat::line_colour(*r.line);
            const std::uint32_t name = settings.chat_name_colours ? chat::name_colour(*r.line, settings.other_looks) : colour;
            const auto text = std::u32string_view(r.text);
            const auto prefix = text.substr(0, r.name);
            ImVec2 at{left + pad, std::round(y + (row - ink.px) * 0.5f)};
            ink.row(draw, prefix, at, im_colour(name, r.alpha * strength), true);
            at.x += ink.width(prefix);
            ink.row(draw, text.substr(r.name), at, im_colour(colour, r.alpha * strength), true);
            y += row;
        }
        if (scroll_ > 0) {
            const ChatInk hint{font, std::round(ink.px * 0.85f)};
            constexpr auto more = U"More below / PageDown";
            hint.row(draw, more, {left + width - pad - hint.width(more), y}, im_colour(0xB9C9E4FFu, strength));
        }
    }
    if (typing) {
        // Leave the shortcodes editable. The strip previews the graphics
        // without changing the cursor's unit (one typed character).
        const float y = foot - pad - 2 * row;
        draw->AddLine(ImVec2(left + pad, y - pad * 0.5f), ImVec2(left + width - pad, y - pad * 0.5f), im_colour(0x8CA0D2FFu, 0.5f));
        const auto tag = U"(" + online::wire::decode_utf8(label).value_or(U"?") + U") ";
        const float tag_width = std::min(ink.width(tag), (width - 2 * pad) * 0.55f);
        const float x0 = left + pad + tag_width, room = width - 2 * pad - tag_width;
        const float baseline = std::round(y + (row - ink.px) * 0.5f);
        draw->PushClipRect({left + pad, y}, {x0, y + row}, true);
        ink.row(draw, tag, {left + pad, baseline}, im_colour(label_colour(label), 1.0f));
        draw->PopClipRect();
        const auto typed = line_.chars();
        const float caret = ink.width(typed.substr(0, line_.cursor()));
        const float shift = std::max(0.0f, caret - room + row * 0.5f);
        draw->PushClipRect({x0, y}, {left + width - pad, y + row}, true);
        ink.row(draw, typed, {x0 - shift, baseline}, im_colour(0xFFFFFFFFu, 1.0f));
        if (std::fmod(now, 1.0) < 0.6)
            draw->AddRectFilled({x0 - shift + caret, baseline}, {x0 - shift + caret + std::max(1.0f, row / 12), baseline + ink.px},
                                im_colour(0xFFFFFFFFu, 0.9f));
        draw->PopClipRect();

        const ChatInk keys{font, std::round(std::min(ink.px * 0.86f, (width - 2 * pad) / 22))};
        const float middle = y + row * 1.5f, key_y = std::round(middle - keys.px * 0.5f);
        if (now < full_until_) {
            keys.row(draw, U"No room for that emote.", {left + pad, key_y}, im_colour(0xFFD24BFFu, 1.0f));
        } else {
            const ImU32 colour = im_colour(0xB9C9E4FFu, 1.0f);
            keys.row(draw, U"Ctrl +", {left + pad, key_y}, colour);
            const float start = left + pad + keys.width(U"Ctrl + ");
            const float step = (left + width - pad - start) / float(chat::kEmotes.size());
            for (std::size_t i = 0; i < chat::kEmotes.size(); ++i) {
                const float x = start + step * float(i);
                const char32_t digit = U'1' + char32_t(i);
                keys.row(draw, std::u32string_view(&digit, 1), {x, key_y}, colour);
                draw_chat_emote(draw, chat::kEmotes[i].face, {x + step * 0.55f, middle}, std::min(step * 0.5f, row * 0.8f), 1.0f);
            }
        }
    } else {
        const std::string marker = unread_.text(now);
        if (!marker.empty()) {
            const std::u32string text(marker.begin(), marker.end());
            const float w = ink.width(text) + 2 * pad;
            const float desired = !view.visible ? foot - row - pad :
                                  foot + row + pad <= display.y ? foot + pad * 0.5f : top - row - pad;
            const float y = std::clamp(desired, 0.0f, std::max(0.0f, display.y - row - pad));
            draw->AddRectFilled(ImVec2(left, y), ImVec2(left + w, y + row + pad * 0.5f), im_colour(0x101A38FFu, 0.75f * strength), row * 0.3f);
            box_ = view.visible ? HudBox{box_.left, std::min(box_.top, y), std::max(box_.right, left + w), std::max(box_.bottom, y + row + pad * 0.5f)}
                                : HudBox{left, y, left + w, y + row + pad * 0.5f};
            ink.row(draw, text, {left + pad, y + row * 0.1f + pad * 0.25f}, im_colour(0xFFA0D2FFu, strength), true);
        }
    }
}

void ChatOverlay::draw_notice(const chat::Log& log, ImFont* font, double now) {
    notice_box_ = {};
    notices_.take(log, now);
    const auto shown = notices_.current(now);
    if (shown.text.empty() || !font) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    if (display.x <= 0 || display.y <= 0) return;
    // Large, centred, at most two lines over the game and menus.
    const float row = std::round(display.y * 27.5f / 480.0f);
    const ChatInk ink{font, std::round(row * 0.8f)}, title{font, std::round(row * 0.5f)};
    auto lines = chat::wrap(online::wire::decode_utf8(shown.text).value_or(U"?"), display.x * 0.85f,
                            [&](std::u32string_view run) { return ink.width(run); });
    if (lines.size() > 2) lines.resize(2);
    const float title_row = row * 0.6f;
    const float height = title_row + row * float(lines.size());
    float y = display.y * 0.32f - height * 0.5f;
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    notice_box_ = {0, y - row * 0.3f, display.x, y + height + row * 0.3f};
    draw->AddRectFilled(ImVec2(0, notice_box_.top), ImVec2(display.x, notice_box_.bottom), im_colour(0x000000FFu, 0.7f * shown.alpha));
    title.row(draw, U"Notice", {(display.x - title.width(U"Notice")) * 0.5f, y}, im_colour(0xFFD24BFFu, shown.alpha), true);
    y += title_row;
    for (const auto& line : lines) {
        ink.row(draw, line, {(display.x - ink.width(line)) * 0.5f, y}, im_colour(0xFFFFFFFFu, shown.alpha), true);
        y += row;
    }
}

#ifdef DW4_ONLINE_DEV
void ChatOverlay::preview(std::string_view mode, ImFont* font, const Settings& settings, double now) {
    static chat::Log log;
    // ("faded": a frozen clock and lines of several ages, the box mid-fade.)
    static double start = now;
    const bool faded = mode == "faded";
    if (log.size() == 0) {
        using C = online::wire::ChatChannel;
        static const double kAges[] = {30, 30, 20, 10.25, 4, 2, 1};
        std::size_t k = 0;
        const auto add = [&](C channel, std::string name, std::string text, std::uint8_t flags = 0, std::string other = {}) {
            chat::Line line;
            line.channel = channel;
            line.sender_name = std::move(name);
            line.other = std::move(other);
            line.text = std::move(text);
            line.flags = flags;
            line.at = faded ? start - kAges[std::min(k++, std::size(kAges) - 1)] : now;
            line.wall = std::int64_t(std::time(nullptr));
            line.local = channel == C::system;
            line.toast = channel == C::system;
            log.add(std::move(line));
        };
        add(C::system, "", "ann joined your instance.");
        add(C::room, "kim", "Anyone up for the Goblin Pass boss?", online::wire::Chat::staff);
        add(C::instance, "ann", "On my way! :cool:", online::wire::Chat::friend_);
        add(C::whisper_from, "ann", "Meet me at the gate.");
        add(C::whisper_to, "", "See you there. :wink:", 0, "ann");
        add(C::room, "bob", "The Bomb Mines are much harder with four players, bring "
                            "some Recovery Floppies and keep the Digivolve gauge full before the last room.");
        add(C::global, "lee", "Anyone selling a Gold Floppy? :smile:");
        if (mode == "notice") add(C::notice, "", "Server restart at 20:00. Please finish your quests before then.");
    }
    Settings shown = settings;
    if (!faded) shown.chat_fade = 0; // (always: the screenshot comes long after the lines)
    if (mode == "typing" && !line_.is_open()) {
        line_.open();
        line_.set("/w ann Thanks, see you at the gate!");
    }
    draw(log, mode == "typing" ? "To ann" : "Goblin Pass", font, shown, false, faded ? start : now);
    if (mode == "notice") draw_notice(log, font, now);
}
#endif

} // namespace dw4::game
