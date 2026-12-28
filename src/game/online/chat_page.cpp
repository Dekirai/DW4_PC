// The online chat on the pad and the AYN Thor (chat_page.hpp): the quick
// phrases, the log as a page, the card's lines, the on-screen keyboard.
#include "chat_page.hpp"

#include "chat_ui.hpp"
#include "look.hpp"

#include <algorithm>

namespace dw4::game::online::chat {
namespace w = wire;

const std::array<const char*, kPhraseCount> kDefaultPhrases = {
    "Hello!",       "Thanks!", "Need help?", "Follow me", "Wait for me",       "On my way", "Boss here", "Good game!",
    "Be right back", "Ready?", "Let's go",   "Sorry",     "Nice!", "Join my instance?", "I'm stuck", "Bye!"};

bool phrase_usable(std::string_view text) {
    const std::string cleaned = clean(text);
    return !cleaned.empty() && drawable(cleaned) && length(cleaned) <= w::kChatLineChars;
}

std::string phrase_or_default(std::string_view configured, std::size_t index) {
    if (phrase_usable(configured)) return clean(configured);
    return index < kPhraseCount ? kDefaultPhrases[index] : "";
}

bool card_line(const Line& line) {
    if (line.local || line.sender == 0 || line.sender_name.empty() || (line.flags & w::Chat::own)) return false;
    using C = w::ChatChannel;
    switch (line.channel) {
    case C::lobby:
    case C::room:
    case C::instance:
    case C::party:
    case C::whisper_from:
    case C::global: return true;
    default: return false;
    }
}

std::vector<PageLine> page_lines(const Log& log, const PageFilter& filter) {
    std::vector<PageLine> out;
    out.reserve(log.size());
    for (const auto& line : log.lines()) {
        if (line.channel == w::ChatChannel::global && !filter.global) continue;
        if (line.toast && !filter.system_lines) continue;
        PageLine p;
        p.seq = line.seq;
        p.text = (filter.timestamps ? clock_text(line.wall) + " " : std::string()) + display(line);
        p.colour = line_colour(line);
        p.style = look::visible(line.style, (line.flags & w::Chat::own) != 0, filter.other_looks);
        const auto sender = filter.name_colours ? name_colour(line, filter.other_looks) : p.colour;
        if (sender != p.colour || p.style || line.text.find(':') != std::string::npos) {
            auto text = box_text(line, filter.timestamps, &p.name_chars, filter.other_looks);
            if (p.name_chars && sender != p.colour) p.sender_colour = sender;
            if (p.sender_colour || std::any_of(text.begin(), text.end(), [](char32_t c) { return emote_at(c) || look::cell(c); }))
                p.rich = std::move(text);
        }
        p.card = card_line(line);
        if (p.card) {
            // The card opens in this frame, before the next live refresh.
            // CHAT and MEMBER_INFO assign different bits to the same relations.
            const auto flags = std::uint8_t(((line.flags & w::Chat::party) ? w::MemberInfo::party : 0) |
                                            ((line.flags & w::Chat::friend_) ? w::MemberInfo::friend_ : 0) |
                                            ((line.flags & w::Chat::staff) ? w::MemberInfo::staff : 0));
            p.style = look::member_style(p.style, false, filter.other_looks, flags);
            p.sender = line.sender;
            p.sender_name = line.sender_name;
        }
        out.push_back(std::move(p));
    }
    return out;
}

const Line* find_line(const Log& log, std::uint64_t seq) {
    const auto& lines = log.lines();
    const auto it = std::lower_bound(lines.begin(), lines.end(), seq, [](const Line& l, std::uint64_t s) { return l.seq < s; });
    return it != lines.end() && it->seq == seq ? &*it : nullptr;
}

Log sample_log(double at, std::int64_t wall) {
    Log log;
    using C = w::ChatChannel;
    const auto add = [&](C channel, std::uint32_t sender, std::string name, std::string text, std::uint8_t flags = 0, std::string other = {}) {
        Line line;
        line.channel = channel;
        line.sender = sender;
        line.sender_name = std::move(name);
        line.other = std::move(other);
        line.text = std::move(text);
        line.flags = flags;
        line.local = line.toast = channel == C::system;
        line.at = at;
        line.wall = wall;
        log.add(std::move(line));
    };
    add(C::system, 0, "", "ann joined your instance.");
    add(C::room, 5, "kim", "Anyone up for the Goblin Pass boss?", w::Chat::staff);
    add(C::instance, 6, "ann", "On my way! :cool:", w::Chat::friend_);
    add(C::whisper_from, 6, "ann", "Meet me at the gate.");
    add(C::whisper_to, 2, "lee", "See you there.", w::Chat::own, "ann");
    add(C::room, 2, "lee", "Thanks!", w::Chat::own);
    add(C::room, 7, "bob", "The Bomb Mines are much harder with four players, bring some Recovery Floppies and keep the Digivolve gauge full "
                           "before the last room.");
    add(C::global, 8, "max", "Anyone selling a Gold Floppy?");
    add(C::notice, 0, "", "Server restart at 20:00. Please finish your quests before then.");
    return log;
}

std::string block_command(std::string_view name) { return "/block " + lower(name); }

const char* reason_word(w::ReportReason reason) {
    switch (reason) {
    case w::ReportReason::griefing: return "griefing";
    case w::ReportReason::cheating: return "cheating";
    case w::ReportReason::name: return "name";
    case w::ReportReason::chat: return "chat";
    case w::ReportReason::other: break;
    }
    return "other";
}

std::vector<Current> channels(const Context& context) {
    std::vector<Current> out{Current{}};
    for (Current c = cycle(Current{}, context); !(c == Current{}); c = cycle(c, context)) out.push_back(c);
    return out;
}

// ---- Keys
namespace {
// (Every character below is in chat_charset.txt; chat_tests checks it.)
constexpr std::u32string_view kPages[3][4] = {
    {U"1234567890", U"qwertyuiop", U"asdfghjkl'", U"zxcvbnm,.?"},
    {U"1234567890", U"!?\"&'()+-/", U":;<>^_|.,’", U"¡¿£§°µ¶×”"},
    {U"1234567890", U"àáâãäçèéêë", U"ìíîïñòóôõö",
     U"ùúûüß',.?!"}};

char32_t capital(char32_t c) {
    char32_t up = c;
    if (c >= U'a' && c <= U'z') up = c - 32;
    else if (c >= 0xE0 && c <= 0xFE && c != 0xF7) up = c - 32;
    return drawable(up) ? up : c;
}
} // namespace

void Keys::open(std::string_view text) {
    text_.clear();
    if (const auto decoded = w::decode_utf8(text))
        for (const char32_t c : *decoded) type(c);
    page_ = Page::letters;
    shift_ = false;
    row_ = 1;
    col_ = 0;
}

char32_t Keys::key(int row, int col) const {
    if (row < 0 || row > 3 || col < 0 || col >= kColumns) return 0;
    const std::u32string_view keys = kPages[int(page_)][row];
    if (std::size_t(col) >= keys.size()) return 0;
    return shift_ ? capital(keys[std::size_t(col)]) : keys[std::size_t(col)];
}

std::string Keys::label(int row, int col) const {
    if (row == 4) {
        switch (wide(std::clamp(col, 0, kColumns - 1))) {
        case Wide::shift: return shift_ ? "abc" : "ABC";
        case Wide::page: return page_ == Page::letters ? "Symbols" : page_ == Page::symbols ? "Accents" : "Letters";
        case Wide::space: return "Space";
        case Wide::erase: return "Delete";
        case Wide::send: return "Send";
        }
    }
    const char32_t c = key(row, col);
    return c ? w::encode_utf8(std::u32string_view(&c, 1)) : std::string();
}

void Keys::move(int dx, int dy) {
    if (dy != 0) row_ = (row_ + (dy > 0 ? 1 : -1) + kRows) % kRows;
    if (dx != 0) {
        const int step = row_ == 4 ? 2 : 1;
        col_ = (col_ + (dx > 0 ? step : -step) + kColumns) % kColumns;
    }
    if (row_ == 4) col_ -= col_ % 2; // (a wide key's first column)
}

bool Keys::press() { return press_at(row_, col_); }

bool Keys::press_at(int row, int col) {
    if (row == 4) {
        switch (wide(std::clamp(col, 0, kColumns - 1))) {
        case Wide::shift: toggle_shift(); return false;
        case Wide::page: next_page(); return false;
        case Wide::space: type(U' '); return false;
        case Wide::erase: erase(); return false;
        case Wide::send: return true;
        }
        return false;
    }
    if (const char32_t c = key(row, col)) type(c);
    return false;
}

bool Keys::type(char32_t c) {
    if (text_.size() >= max_ || !drawable(c)) return false;
    text_.push_back(c);
    return true;
}

void Keys::erase() {
    if (!text_.empty()) text_.pop_back();
}

void Keys::next_page() { page_ = Page((int(page_) + 1) % 3); }

std::string Keys::text() const { return w::encode_utf8(text_); }

} // namespace dw4::game::online::chat
