#pragma once

// The online chat on the PC (release 0.2.6, the chat design 3, 5.1, 5.2,
// 5.5): the keys (T opens the input line, keypad '/' opens it with "/",
// Enter sends, Esc closes, Up / Down the history, Tab, PageUp / PageDown and
// the wheel scroll), the box and the /notice in the game's own font
// (GameText: the NORMAL font's glyph quads on ImGui's draw lists).
//
// Presentation only, after the step: nothing here reaches the engine, the
// sealed record or the fingerprints. While the line is open the keys are the
// line's and this machine's pads are neutral (game_main reads no live input,
// so the sealed record holds neutral pads, a normal input); when it closes
// the pads wait until every key and button is released (HostView::pad_latch),
// so the Enter that sent a line never presses A. Offline, local co-op and LAN
// have no chat: the key does nothing there.

#include "online/chat_ui.hpp"

#include <SDL3/SDL.h>

#include <cstdint>
#include <string>
#include <string_view>

struct ImDrawList;

namespace dw4::engine {
struct FontImage;
}

namespace dw4::game {
struct Settings;
namespace online {
class Session;
}

// The game font on ImGui's draw lists: the NORMAL font's atlas as an own
// texture (decoded from the disc once per font), the quads of
// engine::layout_text. Never a foreign font: a missing glyph draws nothing.
class GameText {
public:
    // The atlas is uploaded (once per font); false without a GL context or font data.
    bool ready(const engine::FontImage& font);
    // In font units: the height from the lowest glyph foot to the highest top,
    // a line's width (layout_text's ink width).
    float height() const { return ascent_ - descent_; }
    float width(std::u16string_view text) const;
    // A line with its upper edge at `top` (pixels), `scale` pixels a font
    // unit, RGBA (0xRRGGBBAA) times alpha, with a dark outline; the first
    // `split` characters in `rgba_split` (a sender's name).
    void draw(ImDrawList* draw, std::u16string_view text, float x, float top, float scale, std::uint32_t rgba, float alpha,
              bool outline = true, std::size_t split = 0, std::uint32_t rgba_split = 0) const;

private:
    const engine::FontImage* font_ = nullptr;
    const void* image_ = nullptr;
    unsigned texture_ = 0;
    bool failed_ = false;
    float ascent_ = 0, descent_ = 0;
};

std::u16string to_u16(std::u32string_view text);

class ChatOverlay {
public:
    // A key or text event. `available`: an online world session, no F1 menu,
    // no title screen. True: the event was the chat's (the game never sees it).
    bool event(const SDL_Event& e, online::Session* session, bool available, const Settings& settings, double now, SDL_Window* window);
    // Once a pass after the events: the line closes when chat is no longer
    // available (F1 opened, the session ended).
    void update(bool available, SDL_Window* window);
    bool typing() const { return line_.is_open(); }
    // The line closed since the last call (the caller latches the pads).
    bool take_closed() {
        const bool c = closed_;
        closed_ = false;
        return c;
    }
    // The box (and the input line while typing) on the background of ImGui's
    // windows; `hide`: a movie or a story scene (with [chat] hide_in_scenes).
    void draw(const online::chat::Log& log, const std::string& label, const engine::FontImage* font, const Settings& settings, bool hide,
              double now);
    // The /notice, centred over everything (also the F1 menu).
    void draw_notice(const online::chat::Log& log, const engine::FontImage* font, double now);
    const online::chat::InputLine& line() const { return line_; }
    // CH4: the lower screen (or the overlay) shows the Chat tab: with
    // [chat] box=auto the box shows new lines only, briefly.
    void set_lower_chat(bool on) { lower_chat_ = on; }
#ifdef DW4_ONLINE_DEV
    // Dev builds (DW4_CHAT_PREVIEW=idle|typing|notice|faded): the box with sample
    // lines and no session, for the placement's hidden screenshots.
    void preview(std::string_view mode, const engine::FontImage* font, const Settings& settings, double now);
#endif

private:
    void open(bool command, SDL_Window* window);
    void close(SDL_Window* window);
    void submit(online::Session& session, double now, SDL_Window* window);
    void scroll_by(long rows);

    online::chat::InputLine line_;
    online::chat::Unread unread_;
    online::chat::NoticeQueue notices_;
    GameText text_;
    std::size_t scroll_ = 0;
    std::size_t page_ = 6;      // the rows the box showed last (PageUp / PageDown)
    std::uint64_t last_seq_ = 0; // the log's newest line when the box drew last
    const void* log_ = nullptr;  // the log the box drew last (a new session's starts afresh)
    bool closed_ = false;
    bool swallow_ = false; // the opening key's own text (same pass)
    bool logged_font_ = false;
    bool lower_chat_ = false;
};

} // namespace dw4::game
