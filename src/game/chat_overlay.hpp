#pragma once

// The online chat on the PC (release 0.2.6, the chat design 3, 5.1, 5.2,
// 5.5): the keys (T opens the input line, keypad '/' opens it with "/",
// Enter sends, Esc closes, Up / Down the history, Tab, PageUp / PageDown and
// the wheel scroll, Ctrl+1..8 insert an emote), the box and the /notice
// in the online screens' scalable font.
//
// Presentation only, after the step: nothing here reaches the engine, the
// sealed record or the fingerprints. While the line is open the keys are the
// line's and this machine's pads are neutral (game_main reads no live input,
// so the sealed record holds neutral pads, a normal input); when it closes
// the pads wait until every key and button is released (HostView::pad_latch),
// so the Enter that sent a line never presses A. Offline, local co-op and LAN
// have no chat: the key does nothing there.

#include "hud_zones.hpp"
#include "online/chat_ui.hpp"

#include <SDL3/SDL.h>

#include <cstdint>
#include <string>
#include <string_view>

struct ImFont;

namespace dw4::game {
struct Settings;
namespace online {
class Session;
}

class ChatOverlay {
public:
    // A key or text event. `available`: an online world session, no F1 menu,
    // no title screen. True: the event was the chat's (the game never sees it).
    bool event(const SDL_Event& e, online::Session* session, bool available, const Settings& settings, double now, SDL_Window* window);
    // Once a pass after the events: the line closes when chat is no longer
    // available (F1 opened, the session ended).
    void update(bool available, SDL_Window* window);
    bool typing() const { return line_.is_open(); }
    void open_touch(SDL_Window* window) {
        open(false, window);
        swallow_ = false; // no keyboard shortcut to consume
    }
    // The line closed since the last call (the caller latches the pads).
    bool take_closed() {
        const bool c = closed_;
        closed_ = false;
        return c;
    }
    // The box (and the input line while typing) on the background of ImGui's
    // windows; `hide`: a movie or a story scene (with [chat] hide_in_scenes).
    void draw(const online::chat::Log& log, const std::string& label, ImFont* font, const Settings& settings, bool hide,
              double now, bool lower = false);
    static HudBox layout_preview(ImFont* font, const Settings& settings, double now, bool lower);
    // Where the box (or its marker of missed lines) stood in the last draw,
    // ImGui units (empty: nothing shown).
    const HudBox& box() const { return box_; }
    // The /notice, centred over everything (also the F1 menu).
    void draw_notice(const online::chat::Log& log, ImFont* font, double now);
    // Its band in the last draw_notice (empty: none shown).
    const HudBox& notice_box() const { return notice_box_; }
    const online::chat::InputLine& line() const { return line_; }
    // CH4: the lower screen (or the overlay) shows the Chat tab: with
    // [chat] box=auto the box shows new lines only, briefly.
    void set_lower_chat(bool on) { lower_chat_ = on; }
    // The gesture wheel is open: the box draws at about a third of its strength.
    void set_dimmed(bool on) { dimmed_ = on; }
#ifdef DW4_ONLINE_DEV
    // Dev builds (DW4_CHAT_PREVIEW=idle|typing|notice|faded): the box with sample
    // lines and no session, for the placement's hidden screenshots.
    void preview(std::string_view mode, ImFont* font, const Settings& settings, double now);
#endif

private:
    void open(bool command, SDL_Window* window);
    void close(SDL_Window* window);
    void submit(online::Session& session, double now, SDL_Window* window);
    void scroll_by(long rows);

    online::chat::InputLine line_;
    online::chat::Unread unread_;
    online::chat::NoticeQueue notices_;
    std::size_t scroll_ = 0;
    std::size_t page_ = 6;      // the rows the box showed last (PageUp / PageDown)
    std::uint64_t last_seq_ = 0; // the log's newest line when the box drew last
    const void* log_ = nullptr;  // the log the box drew last (a new session's starts afresh)
    bool closed_ = false;
    bool swallow_ = false; // the opening key's own text (same pass)
    double full_until_ = 0; // a shortcut could not fit the complete code
    bool lower_chat_ = false;
    bool dimmed_ = false;
    bool sample_ = false;
    HudBox box_, notice_box_;
};

} // namespace dw4::game
