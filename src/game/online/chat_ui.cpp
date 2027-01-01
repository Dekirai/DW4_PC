// The online chat's PC input line and the box's rules (chat_ui.hpp).
#include "chat_ui.hpp"
#include "look.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace dw4::game::online::chat {
namespace w = wire;

std::u32string emote_text(std::u32string_view text) {
    std::u32string out;
    out.reserve(text.size());
    while (!text.empty()) {
        std::size_t count = 1;
        char32_t cell = emote_at(text.front()) || look::cell(text.front()) ? U'?' : text.front();
        if (cell == U':') {
            for (std::size_t i = 0; i < kEmotes.size(); ++i) {
                const auto code = kEmotes[i].code;
                if (text.size() >= code.size() && std::equal(code.begin(), code.end(), text.begin())) {
                    cell = kFirstEmote + char32_t(i);
                    count = code.size();
                    break;
                }
            }
        }
        out += cell;
        text.remove_prefix(count);
    }
    return out;
}

// ---- The input line.

void InputLine::open() {
    open_ = true;
    cursor_ = std::min(cursor_, text_.size());
    edited();
}

void InputLine::open_command() {
    open_ = true;
    text_ = U"/";
    cursor_ = 1;
    edited();
}

void InputLine::close() {
    open_ = false;
    edited();
}

std::size_t InputLine::insert(std::string_view utf8) {
    const auto typed = w::decode_utf8(utf8);
    if (!typed) return utf8.size();
    std::size_t refused = 0;
    for (char32_t c : *typed) {
        // (A keyboard's opening quotes, not in the game's font, as '"': a GM command's "item name", GM4b.)
        if (c == 0x201C || c == 0x201E) c = U'"';
        if (!drawable(c) || text_.size() >= kMaxChars) {
            ++refused;
            continue;
        }
        text_.insert(text_.begin() + std::ptrdiff_t(cursor_), c);
        ++cursor_;
    }
    edited();
    return refused;
}

bool InputLine::insert_emote(std::size_t index) {
    if (index >= kEmotes.size()) return false;
    const auto code = kEmotes[index].code;
    const auto limit = text_.starts_with(U"/") ? kMaxChars : w::kChatLineChars;
    if (text_.size() + code.size() > limit) return false;
    return insert(code) == 0;
}

void InputLine::backspace() {
    if (cursor_ == 0) return;
    text_.erase(--cursor_, 1);
    edited();
}

void InputLine::erase() {
    if (cursor_ >= text_.size()) return;
    text_.erase(cursor_, 1);
    edited();
}

void InputLine::left() { cursor_ = cursor_ > 0 ? cursor_ - 1 : 0; }
void InputLine::right() { cursor_ = std::min(cursor_ + 1, text_.size()); }
void InputLine::home() { cursor_ = 0; }
void InputLine::end() { cursor_ = text_.size(); }

void InputLine::up() {
    if (history_.empty() || browsing_ + 1 >= int(history_.size())) return;
    if (browsing_ < 0) draft_ = text_;
    ++browsing_;
    text_ = w::decode_utf8(history_[std::size_t(browsing_)]).value_or(U"");
    cursor_ = text_.size();
}

void InputLine::down() {
    if (browsing_ < 0) return;
    --browsing_;
    text_ = browsing_ < 0 ? draft_ : w::decode_utf8(history_[std::size_t(browsing_)]).value_or(U"");
    cursor_ = text_.size();
}

void InputLine::set(std::string_view utf8) {
    text_.clear();
    cursor_ = 0;
    (void)insert(utf8);
    cursor_ = text_.size();
}

void InputLine::sent() {
    const std::string line = text();
    if (!clean(line).empty() && (history_.empty() || history_.front() != line)) {
        history_.push_front(line);
        if (history_.size() > kHistory) history_.pop_back();
    }
    clear();
    open_ = false;
}

void InputLine::clear() {
    text_.clear();
    cursor_ = 0;
    draft_.clear();
    edited();
}

std::string InputLine::text() const { return w::encode_utf8(text_); }

// ---- The box.

BoxMode parse_box_mode(std::string_view word) {
    const std::string v = lower(word);
    if (v == "off") return BoxMode::off;
    if (v == "whispers") return BoxMode::whispers;
    if (v == "auto") return BoxMode::automatic;
    return BoxMode::on;
}

const char* box_mode_name(BoxMode mode) {
    switch (mode) {
    case BoxMode::whispers: return "whispers";
    case BoxMode::off: return "off";
    case BoxMode::automatic: return "auto";
    case BoxMode::on: break;
    }
    return "on";
}

bool box_shows(BoxMode mode, const Line& line) {
    using C = w::ChatChannel;
    switch (mode) {
    case BoxMode::off: return false;
    case BoxMode::whispers:
        return line.channel == C::whisper_from || line.channel == C::whisper_to || line.channel == C::party || line.channel == C::notice ||
               line.channel == C::warn || (line.channel == C::system && !line.toast);
    case BoxMode::on:
    case BoxMode::automatic: break;
    }
    return true;
}

float fade(double age, double show) {
    if (show <= 0 || age < show) return 1.0f;
    const double t = (age - show) / kFadeOutSeconds;
    return t >= 1 ? 0.0f : float(1 - t);
}

std::vector<std::u32string> wrap(std::u32string_view text, float width, const std::function<float(std::u32string_view)>& measure) {
    std::vector<std::u32string> rows;
    std::u32string row;
    std::size_t i = 0;
    while (i < text.size()) {
        // The next word with the spaces in front of it.
        std::size_t j = i;
        while (j < text.size() && text[j] == U' ') ++j;
        while (j < text.size() && text[j] != U' ') ++j;
        std::u32string candidate = row + std::u32string(text.substr(i, j - i));
        if (row.empty() || measure(candidate) <= width) {
            row = std::move(candidate);
            i = j;
        } else {
            rows.push_back(std::move(row));
            row.clear();
            while (i < text.size() && text[i] == U' ') ++i; // (the spaces at a break go)
            continue;
        }
        // A word wider than a whole row: broken inside the word.
        while (measure(row) > width && row.size() > 1) {
            std::size_t fit = 1;
            while (fit < row.size() && measure(std::u32string_view(row).substr(0, fit + 1)) <= width) ++fit;
            rows.push_back(row.substr(0, fit));
            row.erase(0, fit);
        }
    }
    if (!row.empty() || rows.empty()) rows.push_back(std::move(row));
    if (rows.size() == 1 && rows.front().empty() && !text.empty()) rows.front() = std::u32string(text);
    return rows;
}

std::uint32_t line_colour(const Line& line) {
    using C = w::ChatChannel;
    switch (line.channel) {
    case C::instance: return 0x8CC8FFFFu;
    case C::party: return 0x7DE67DFFu;
    case C::whisper_from:
    case C::whisper_to: return 0xFFA0D2FFu;
    case C::system: return 0xB9B9B9FFu;
    case C::notice:
    case C::warn: return 0xFFD24BFFu;
    case C::global: return kGlobalColour;
    case C::lobby:
    case C::room: break;
    }
    return 0xFFFFFFFFu;
}

std::uint32_t name_colour(const Line& line, bool other_looks) {
    if (line.flags & w::Chat::staff) return 0xFFD24BFFu;
    if (line.flags & w::Chat::friend_) return 0x6EB4FFFFu;
    if (line.flags & w::Chat::party) return 0x7DE67DFFu;
    if (const auto ink = look::ink(look::visible(line.style, (line.flags & w::Chat::own) != 0, other_looks))) return ink;
    return line_colour(line);
}

std::string clock_text(std::int64_t wall) {
    const std::time_t t = std::time_t(wall);
    std::tm tm{};
#ifdef _WIN32
    if (localtime_s(&tm, &t) != 0) return "--:--";
#else
    if (!localtime_r(&t, &tm)) return "--:--";
#endif
    char text[8];
    std::snprintf(text, sizeof text, "%02d:%02d", tm.tm_hour, tm.tm_min);
    return text;
}

std::u32string box_text(const Line& line, bool timestamps, std::size_t* name_chars, bool other_looks) {
    std::string prefix = timestamps ? clock_text(line.wall) + " " : std::string();
    const std::string shown = display(line);
    // (The name comes first in a line of the lobby, room, instance or party;
    // a whisper's "From kim:" and "To kim:" stay in the whisper's colour.)
    std::size_t name = 0;
    using C = w::ChatChannel;
    const bool named = !line.sender_name.empty() && (line.channel == C::lobby || line.channel == C::room || line.channel == C::instance ||
                                                     line.channel == C::party || line.channel == C::global);
    // (A Global line's "(G) " mark goes with the name.)
    if (named) name = length(line.sender_name) + (line.channel == C::global ? 4 : 0);
    auto text = w::decode_utf8(prefix + shown).value_or(U"?");
    // A user-supplied string never creates a trusted mark.
    std::replace_if(text.begin(), text.end(), look::cell, U'?');
    if (name_chars) *name_chars = named ? length(prefix) + name : 0;
    if (line.style && (named || (line.channel == C::whisper_from && !line.sender_name.empty()))) {
        auto after = length(prefix) + (named ? name : 5 + length(line.sender_name));
        const auto style = look::visible(line.style, (line.flags & w::Chat::own) != 0, other_looks);
        if (after <= text.size()) {
            if (look::symbol(style)) text.insert(after++, 1, look::symbol_cell(style));
            if (style & look::randomizer) text.insert(after, 1, look::mode_cell);
            if (name_chars && named) *name_chars += std::size_t(look::marks(style));
        }
    }
    if (line.channel == C::system || line.channel == C::warn || line.channel == C::notice) return text;
    // Keep names, timestamps and channel marks literal (including their
    // colour ranges). Only the player's message can contain emotes.
    const auto body = length(line.text);
    if (body > text.size() || line.text.find(':') == std::string::npos) return text;
    const auto start = text.size() - body;
    text.replace(start, body, emote_text(std::u32string_view(text).substr(start)));
    return text;
}

const Log& layout_sample() {
    static const Log sample = [] {
        Log log;
        const auto add = [&](w::ChatChannel channel, const char* name, const char* text) {
            Line line;
            line.channel = channel;
            line.sender_name = name;
            line.text = text;
            line.wall = std::int64_t(std::time(nullptr));
            log.add(std::move(line));
        };
        add(w::ChatChannel::room, "Kai", "Anyone going to Goblin Pass?");
        add(w::ChatChannel::instance, "Luna", "Meet me at the gate.");
        add(w::ChatChannel::room, "Kai", "On my way!");
        add(w::ChatChannel::system, "", "Chat preview");
        return log;
    }();
    return sample;
}

BoxView box_view(const Log& log, const BoxInput& given, float width, const std::function<float(std::u32string_view)>& measure) {
    BoxView view;
    // ([chat] box=auto with the lower screen's Chat tab: the log is down
    // there; the box above shows only new lines, briefly.)
    BoxInput in = given;
    if (in.mode == BoxMode::automatic && in.lower_chat) {
        in.show_seconds = in.show_seconds <= 0 ? kBriefSeconds : std::min(in.show_seconds, kBriefSeconds);
        in.rows = std::min(in.rows, kBriefRows);
    }
    const std::size_t n = in.typing ? in.rows_typing : in.rows;
    const std::size_t want = n + in.scroll;
    // From the newest line back until the rows on screen and the scroll are
    // covered (the log keeps 300; the box needs a handful).
    std::vector<BoxRow> rows; // newest first
    bool more = false;
    for (auto it = log.lines().rbegin(); it != log.lines().rend(); ++it) {
        const Line& line = *it;
        if (!box_shows(in.mode, line) || (line.toast && !in.system_lines) || (line.channel == w::ChatChannel::global && !in.global)) continue;
        if (rows.size() >= want) {
            more = true;
            break;
        }
        std::size_t name = 0;
        const auto parts = wrap(box_text(line, in.timestamps, &name, in.other_looks), width, measure);
        const bool full = in.typing || in.scroll > 0;
        const float alpha = full ? 1.0f : fade(in.now - line.at, in.show_seconds);
        for (std::size_t k = parts.size(); k-- > 0;) {
            BoxRow row;
            row.line = &line;
            row.text = parts[k];
            row.name = k == 0 ? std::min(name, parts[k].size()) : 0;
            row.alpha = alpha;
            rows.push_back(std::move(row));
        }
    }
    view.total_rows = rows.size() + (more ? 1 : 0);
    // (Scrolled past the oldest row: the oldest page.)
    const std::size_t scroll = std::min(in.scroll, rows.size() > n ? rows.size() - n : 0);
    view.scroll = more ? in.scroll : scroll;
    for (std::size_t k = std::min(rows.size(), scroll + n); k-- > scroll;) view.rows.push_back(std::move(rows[k]));
    // Idle: rows that faded out drop; the box hides with no row left.
    if (!in.typing && in.scroll == 0) {
        std::erase_if(view.rows, [](const BoxRow& r) { return r.alpha <= 0; });
        view.visible = !view.rows.empty();
    } else {
        view.visible = true;
    }
    return view;
}

namespace {
bool counts_unread(const Line& line) { return line.channel == w::ChatChannel::whisper_from || line.channel == w::ChatChannel::party; }
} // namespace

void Unread::drawn(const Log& log, const BoxView& view, double now) {
    for (const auto& line : log.lines())
        if (line.seq > scanned_ && counts_unread(line)) missed_.push_back(line.seq);
    scanned_ = std::max(scanned_, log.last_seq());
    // Seen: a row on screen. Gone: out of the log (it keeps 300 lines).
    const std::uint64_t oldest = log.lines().empty() ? log.last_seq() + 1 : log.lines().front().seq;
    std::erase_if(missed_, [&](std::uint64_t seq) {
        if (seq < oldest) return true;
        return std::any_of(view.rows.begin(), view.rows.end(), [&](const BoxRow& r) { return r.line && r.line->seq == seq && r.alpha > 0; });
    });
    if (!missed_.empty() && missed_.back() != marked_) {
        marked_ = missed_.back();
        since_ = now;
    }
}

void Unread::seen_up_to(std::uint64_t seq) {
    std::erase_if(missed_, [&](std::uint64_t s) { return s <= seq; });
    scanned_ = std::max(scanned_, seq);
}

std::string Unread::text(double now) const {
    if (missed_.empty() || now - since_ > kShowSeconds) return {};
    return std::to_string(missed_.size()) + " new";
}

double NoticeQueue::seconds_for(std::string_view text) { return std::min(12.0, 4.0 + 0.06 * double(length(text))); }

void NoticeQueue::take(const Log& log, double now) {
    (void)now;
    if (&log != log_ || log.last_seq() < seen_) {
        log_ = &log;
        seen_ = 0;
    }
    for (const auto& line : log.lines()) {
        if (line.seq <= seen_) continue;
        seen_ = line.seq;
        if (line.channel == w::ChatChannel::notice) queue_.push_back({line.text, seconds_for(line.text)});
    }
}

NoticeQueue::Shown NoticeQueue::current(double now) {
    while (!queue_.empty()) {
        if (started_ < 0) started_ = now;
        const double t = now - started_;
        const Item& item = queue_.front();
        if (t >= item.seconds) {
            queue_.pop_front();
            started_ = -1;
            continue;
        }
        const double a = std::min({1.0, t / kFadeSeconds, (item.seconds - t) / kFadeSeconds});
        return {item.text, float(std::clamp(a, 0.0, 1.0))};
    }
    return {};
}

} // namespace dw4::game::online::chat
