#pragma once

// The online chat's PC input line and the box's rules (release 0.2.6, the
// chat design 5.1, 5.2, 5.5): the typed line with its cursor and the last 20
// sent lines, the box's rows (wrap, fade, the channel filter, scrolling, the
// unread marker) and the /notice queue. No SDL, no ImGui, no engine: the
// overlay (chat_overlay.hpp) feeds keys in and draws what these say.
//
// Presentation only: nothing here touches the engine, the sealed record or
// the fingerprints.

#include "chat.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game::online::chat {

// On the wire, in the input line and in moderation logs these are ordinary
// chat characters. Only the displayed message packs a code to one cell so
// even a long word wraps between emotes. No font or OS emoji dependency.
enum class Face { smile, laugh, wink, love, sad, wow, angry, cool };
struct Emote {
    Face face;
    const char* name;
    std::string_view code;
};
inline constexpr std::array<Emote, 8> kEmotes{{
    {Face::smile, "Smile", ":smile:"}, {Face::laugh, "Laugh", ":laugh:"},
    {Face::wink, "Wink", ":wink:"},    {Face::love, "Love", ":love:"},
    {Face::sad, "Sad", ":sad:"},       {Face::wow, "Wow", ":wow:"},
    {Face::angry, "Angry", ":angry:"}, {Face::cool, "Cool", ":cool:"},
}};
inline constexpr char32_t kFirstEmote = 0xE000; // outside the chat alphabet
constexpr const Emote* emote_at(char32_t c) {
    return c >= kFirstEmote && c - kFirstEmote < kEmotes.size() ? &kEmotes[c - kFirstEmote] : nullptr;
}
std::u32string emote_text(std::u32string_view text);

// ---- The input line (T opens it, keypad '/' opens it with "/", Enter sends,
// Esc closes and keeps the text, Up / Down the last 20 sent lines).
class InputLine {
public:
    static constexpr std::size_t kHistory = 20;
    // (The longest line the relay takes: a command's. A plain line over 120
    // characters is refused by the parser before anything is sent.)
    static constexpr std::size_t kMaxChars = wire::kChatCommandChars;

    bool is_open() const { return open_; }
    // T: the line opens with the text the last Esc kept.
    void open();
    // Keypad '/': a new line with "/" typed (a text kept by Esc is dropped).
    void open_command();
    // Esc, F1 opening, the session ending: closed; the text stays for the next open.
    void close();
    // Typed text at the cursor: only characters the game font draws, up to
    // kMaxChars; returns how many characters were refused.
    std::size_t insert(std::string_view utf8);
    bool insert_emote(std::size_t index); // one complete code or no change
    void backspace();
    void erase(); // Delete
    void left();
    void right();
    void home();
    void end();
    // The history: Up an older sent line (the first Up keeps the typed text
    // as the draft), Down a newer one, past the newest the draft again.
    void up();
    void down();
    // Tab's result (Session::chat_tab): the whole line, the cursor at its end.
    void set(std::string_view utf8);
    // Enter's outcomes: a line went out (into the history, the line empties
    // and closes); a prefix set the channel (the line empties and stays open).
    void sent();
    void clear();

    std::string text() const;
    std::u32string_view chars() const { return text_; }
    std::size_t cursor() const { return cursor_; } // characters before the cursor
    const std::deque<std::string>& history() const { return history_; } // newest first

private:
    void edited() { browsing_ = -1; }
    bool open_ = false;
    std::u32string text_;
    std::size_t cursor_ = 0;
    std::deque<std::string> history_;
    int browsing_ = -1; // -1: the draft; else history_[browsing_]
    std::u32string draft_;
};

// ---- The box.
// The chat box's [chat] box setting: every line, only whispers / party /
// notices / warnings, none (the log still keeps every line); automatic (CH4,
// the Thor's default): every line, but while the lower screen shows the
// Chat tab only new lines, briefly (kBriefSeconds, kBriefRows).
enum class BoxMode : std::uint8_t { on, whispers, off, automatic };
BoxMode parse_box_mode(std::string_view word); // "on", "whispers", "off", "auto"; unknown: on
inline constexpr double kBriefSeconds = 4;
inline constexpr std::size_t kBriefRows = 3;
const char* box_mode_name(BoxMode mode);
bool box_shows(BoxMode mode, const Line& line);

inline constexpr double kFadeOutSeconds = 0.5;
// A line's opacity `age` seconds after it arrived: 1 for `show` seconds,
// then down to 0 in kFadeOutSeconds; show <= 0 ("always"): 1.
float fade(double age, double show);

// The rows of a text no wider than `width` (measure: a run's width): breaks
// at spaces, a word wider than the row inside the word; the spaces at a
// break go. Never an empty result for a non-empty text.
std::vector<std::u32string> wrap(std::u32string_view text, float width, const std::function<float(std::u32string_view)>& measure);

// The box's colour of a line (RGBA, 0xRRGGBBAA): Lobby / Room white,
// Instance light blue, Party green, Whisper pink, System grey, Notice and
// warnings gold, Global orange (Addendum G).
inline constexpr std::uint32_t kGlobalColour = 0xFF9A3CFFu;
std::uint32_t line_colour(const Line& line);
// The sender name's colour by relation ([chat] name_colours): staff gold,
// friend blue, party green; else the line's colour.
std::uint32_t name_colour(const Line& line, bool other_looks = true);

// "18:42" of a wall clock time (seconds since 1970, the local zone).
std::string clock_text(std::int64_t wall);

// What the box shows now: the rows of the newest lines (scrolled back by
// `scroll` rows), each with its opacity.
struct BoxRow {
    const Line* line = nullptr;
    std::u32string text;  // the row's characters
    std::size_t name = 0; // characters of the sender's name at the row's start (the first row only)
    float alpha = 1;
};
struct BoxInput {
    BoxMode mode = BoxMode::on;
    bool typing = false;      // the line is open: the whole box shows, 12 rows
    bool system_lines = true; // the WORLD_NOTICE toasts' lines
    bool global = true;       // [chat] global: off hides the Global lines
    bool timestamps = false;
    double show_seconds = 10; // <= 0: always
    std::size_t rows = 6;     // idle (typing: rows_typing)
    std::size_t rows_typing = 12;
    std::size_t scroll = 0;   // rows back from the newest
    double now = 0;
    bool other_looks = true;
    bool lower_chat = false;  // the lower screen shows the Chat tab (BoxMode::automatic: brief)
};
struct BoxView {
    std::vector<BoxRow> rows; // top to bottom
    std::size_t total_rows = 0; // all rows the filter lets through (the scroll's range)
    bool visible = false;       // a row with alpha > 0, or typing, or scrolled
    std::size_t scroll = 0;     // the scroll used (at most back to the oldest page)
};
BoxView box_view(const Log& log, const BoxInput& in, float width, const std::function<float(std::u32string_view)>& measure);
// The layout sliders have a local sample even with chat off or offline.
const Log& layout_sample();

// The text a row of the box starts with ("18:42 kim: hello").
std::u32string box_text(const Line& line, bool timestamps, std::size_t* name_chars, bool other_looks = true);

// The marker "2 new" (the chat design 5.1): whispers and party lines the
// player did not see. A line is seen once a drawn box showed it (a row with
// alpha > 0) or the input line opened after it came; one that came with the
// box off, while the box hid in a scene, or that faded before the box was
// drawn again stays missed. The marker shows for 10 s from the first drawn
// frame that missed the newest such line, so a whisper that came during a
// long movie still gets its 10 s once the box is back.
class Unread {
public:
    static constexpr double kShowSeconds = 10;
    // A frame the box was drawn in (not hidden): the log's new lines, the
    // box's rows on screen (none with the box off), the frame's clock.
    void drawn(const Log& log, const BoxView& view, double now);
    // The input line opened: every line up to `seq` is seen.
    void seen_up_to(std::uint64_t seq);
    std::size_t count() const { return missed_.size(); }
    // The marker's text, empty when none or shown long enough.
    std::string text(double now) const;

private:
    std::uint64_t scanned_ = 0;         // the log's lines up to this one were looked at
    std::vector<std::uint64_t> missed_; // whisper and party lines no drawn box showed, oldest first
    std::uint64_t marked_ = 0;          // the newest missed line the marker's clock started for
    double since_ = 0;                  // when that clock started
};

// ---- /notice on screen (the chat design 5.5): centred, 4 s + 0.06 s a
// character (at most 12 s), 0.3 s fade in and out, several queue.
class NoticeQueue {
public:
    static constexpr double kFadeSeconds = 0.3;
    static double seconds_for(std::string_view text);
    // The log's new notice lines go into the queue (once each; another log,
    // a new session's, starts from its first line).
    void take(const Log& log, double now);
    struct Shown {
        std::string text;
        float alpha = 0;
    };
    // The notice on screen now (none: empty text); drops the finished one.
    Shown current(double now);
    std::size_t queued() const { return queue_.size(); }

private:
    struct Item {
        std::string text;
        double seconds = 0;
    };
    std::deque<Item> queue_;
    const Log* log_ = nullptr;
    std::uint64_t seen_ = 0;
    double started_ = -1; // the front item's start, -1 not started
};

} // namespace dw4::game::online::chat
