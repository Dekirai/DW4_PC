#pragma once

// The online chat on the pad and the AYN Thor (release 0.2.6, the chat
// design 5.3 and 5.4, plan row CH4): the quick phrases ([chat] phrase1..16),
// the log as a page (F1 > Online > Chat, the Thor's lower-screen Chat tab),
// the own on-screen keyboard with the chat's characters, the player card of
// a line's sender (Whisper, Block, Report with reason 5 "Offensive chat").
// No SDL, no ImGui: the menus draw what these say.
//
// Presentation only: nothing here touches the engine, the sealed record or
// the fingerprints. The relay checks everything again.

#include "chat.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game::online::chat {

// ---- Quick phrases: 16 fixed English lines; [chat] phraseN replaces its
// default when it is a line the input line would take (cleaned, 1-120
// characters, every character drawable). A phrase goes into the chosen
// channel as if typed (so "/g Hello!" goes to Global).
inline constexpr std::size_t kPhraseCount = 16;
extern const std::array<const char*, kPhraseCount> kDefaultPhrases;
bool phrase_usable(std::string_view text);
// The phrase `index` (0-15): the configured one if usable, else the default.
std::string phrase_or_default(std::string_view configured, std::size_t index);

// ---- The log as a page: every line the session kept, the time always
// shown, newest last. A line of another member opens the sender's card.
struct PageFilter {
    bool global = true;       // [chat] global
    bool system_lines = true; // [chat] system_lines (the WORLD_NOTICE toasts' lines)
    bool timestamps = true;   // (the page shows them always; tests switch them off)
    bool other_looks = true;
    bool name_colours = true;
};
struct PageLine {
    std::uint64_t seq = 0;
    std::string text;           // "18:42 kim: hello"
    std::u32string rich;        // display cells for a line with emotes, otherwise empty
    std::uint32_t colour = 0;   // line_colour (0xRRGGBBAA)
    std::uint32_t sender = 0;   // the sender's member id (0: none)
    std::string sender_name;
    std::uint32_t style = 0;
    std::uint32_t sender_colour = 0;
    std::size_t name_chars = 0;
    bool card = false;          // A / a tap opens the sender's card
};
std::vector<PageLine> page_lines(const Log& log, const PageFilter& filter);
// Whether a line opens its sender's card: another member's line with a
// sender id and a name (never the own echo, a system line, a notice or a warning).
bool card_line(const Line& line);
// The line `seq` in the log (nullptr: gone from the ring).
const Line* find_line(const Log& log, std::uint64_t seq);

// Sample lines for the dev builds' previews (DW4_CHAT_PREVIEW=page): a
// toast, a staff member's room line, a friend's instance line, whispers
// both ways, the own room line, a long line, Global, a notice.
Log sample_log(double at, std::int64_t wall);

// ---- The player card from a chat line.
// Block goes to the relay's command table as this line (channel 5).
std::string block_command(std::string_view name);
// Report's reasons in the order both menus list them (REPORT's u8: 1
// griefing, 2 cheating, 3 name, 4 other, 5 offensive chat).
struct ReasonName {
    wire::ReportReason reason;
    const char* name;
};
inline constexpr ReasonName kReportReasons[] = {{wire::ReportReason::chat, "Offensive chat"},
                                                {wire::ReportReason::griefing, "Griefing"},
                                                {wire::ReportReason::cheating, "Cheating"},
                                                {wire::ReportReason::name, "Name"},
                                                {wire::ReportReason::other, "Other"}};
// A report's reason id for the menus' row ids ("chat", "griefing", ...).
const char* reason_word(wire::ReportReason reason);

// ---- The input line's channels as buttons (the Thor's Chat tab, the
// pad page's channel row): the place's channel, Instance (in one), the last
// whisper partner (the order Tab and Y cycle through).
std::vector<Current> channels(const Context& context);

// ---- The own on-screen keyboard (the pad's Write): four rows of ten keys
// in three pages (letters, symbols, accented letters) holding only
// characters the game's font draws, and a row of five wide keys: Shift,
// the next page, Space, Delete, Send. The pad moves the cursor (rows wrap),
// A presses, X deletes, Y switches the capitals, START sends, B closes
// (the text stays for the next opening).
class Keys {
public:
    enum class Page : std::uint8_t { letters, symbols, accents };
    enum class Wide : std::uint8_t { shift, page, space, erase, send };
    static constexpr int kColumns = 10;
    static constexpr int kRows = 5;   // rows 0-3 the characters, row 4 the wide keys
    static constexpr int kWideKeys = 5;
    explicit Keys(std::size_t max_chars = wire::kChatLineChars) : max_(max_chars) {}

    // Opens on `text` (the draft); the cursor on the first letter row's first key.
    void open(std::string_view text);
    // The character key at (row 0-3, col 0-9) as shown now (Shift applied
    // where the font has the capital); 0 for an empty place.
    char32_t key(int row, int col) const;
    // A key's label (UTF-8): a character, or the wide key's word.
    std::string label(int row, int col) const;
    Wide wide(int col) const { return Wide(col / 2); } // row 4: two columns a key

    void move(int dx, int dy);
    int row() const { return row_; }
    int col() const { return col_; }
    // A on the cursor's key / a tap on (row, col): true when it was Send.
    bool press();
    bool press_at(int row, int col);

    // Typed characters (only drawable ones, up to the limit); false: refused.
    bool type(char32_t c);
    void erase();
    void toggle_shift() { shift_ = !shift_; }
    void next_page();
    void clear() { text_.clear(); }

    std::string text() const;
    std::size_t length() const { return text_.size(); }
    std::size_t max_chars() const { return max_; }
    bool shift() const { return shift_; }
    Page page() const { return page_; }

private:
    std::size_t max_;
    std::u32string text_;
    Page page_ = Page::letters;
    bool shift_ = false;
    int row_ = 1, col_ = 0;
};

} // namespace dw4::game::online::chat
