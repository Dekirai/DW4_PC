#pragma once

// The online chat's client rules (release 0.2.6, the chat design 4.3, 5.1,
// 5.2 with its critic; the wire is wire.hpp's CHAT_SEND / CHAT / CHAT_RESULT):
// the characters a line may contain, the line parser and the input line's
// label, Tab (a name in a command's first argument, else the channel), the
// session's log ring and the texts of the system lines.
//
// Presentation only: nothing here touches the engine, the sealed record or
// the fingerprints. The relay checks everything again (a modified client
// gains nothing).

#include "wire.hpp"

#include <cstdint>
#include <deque>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game::online::chat {

// ---- The characters (data/online/chat_charset.txt: what the game's NORMAL
// font draws of Basic Latin, Latin-1 and the general punctuation; never
// { } [ ]). The relay embeds the same file and refuses any other character.
std::span<const char32_t> charset(); // ascending
bool drawable(char32_t c);
// Valid UTF-8 and every character in the list (an empty text too).
bool drawable(std::string_view utf8);
// Trims spaces and collapses runs of spaces to one (as the relay's ChatText.Clean).
std::string clean(std::string_view text);
// The length in characters (code points; an invalid text counts its bytes).
std::size_t length(std::string_view utf8);
// A user name as the relay knows them: ^[a-z0-9_-]{3,20}$ in any case.
bool user_name(std::string_view name);
std::string lower(std::string_view ascii);

// ---- The input line's channel (Tab cycles it; a prefix with no text sets it).
enum class Channel : std::uint8_t { say, instance, party, whisper };
struct Current {
    Channel channel = Channel::say;
    std::string whisper_to; // Channel::whisper's name (lower case)
    bool operator==(const Current&) const = default;
};

// Where this member is (the session fills it in).
struct Context {
    bool home = true;              // at home (no instance, a hub stage): say is the lobby
    bool in_instance = false;
    bool private_instance = false; // a Private instance's room is its own members only
    std::string stage;             // the stage's (floor's) name for the room's label
    std::string last_whisperer;    // /r (the last whisper from someone)
    std::string whisper_partner;   // Tab's whisper entry (the last whisper either way)
    bool global = true;            // [chat] global (Addendum G): off refuses /g on this machine
    bool in_party = false;         // release 0.2.6: a member of a party (PARTY_STATE): /p and the Party channel
};

// The texts of the client's own lines.
inline constexpr const char* kNotInInstance = "You're not in an instance.";
inline constexpr const char* kNotInParty = "You're not in a party.";
inline constexpr const char* kLobbyOnly = "Lobby chat works only in the lobby.";
inline constexpr const char* kRoomOnly = "Room chat works only outside the lobby.";
inline constexpr const char* kNoWhisperer = "Nobody has whispered to you yet.";
inline constexpr const char* kWhisperUsage = "Type /w <name> <text>.";
inline constexpr const char* kNoticeUsage = "Type /notice <text>.";
inline constexpr const char* kGlobalUsage = "Type /g <text>.";
// (Where the switch is: the PC's F1 > Settings > Online chat, Android's
// console menu Online > Chat; __ANDROID__ as machine_words.hpp has it, no SDL
// in this header.)
#ifdef __ANDROID__
inline constexpr const char* kGlobalOff = "Global chat is off (F1 > Online > Chat).";
#else
inline constexpr const char* kGlobalOff = "Global chat is off (F1 > Settings > Online chat).";
#endif
inline constexpr const char* kCharacters = "That line has a character the game can't show.";
inline constexpr const char* kTooLong = "That line is too long.";
inline constexpr const char* kNotSent = "Not sent.";
// After a typed /help (session_chat.cpp): the server's list does not know the
// gestures' words, they never reach it.
inline constexpr const char* kGestureHelp = "/gesture <name> plays a gesture.";

enum class Action : std::uint8_t {
    none,        // nothing to do (an empty line)
    send,        // CHAT_SEND `channel` / `target` / `text`
    set_channel, // a prefix without text: the line's channel is `current` now
    local,       // a system line (`system`) and nothing sent
    gesture      // "/gesture wave" or "/wave": `gesture` is asked for, nothing sent and no line
};
struct Parsed {
    Action action = Action::none;
    wire::ChatSendChannel channel = wire::ChatSendChannel::say;
    std::string target; // a whisper's name, lower case
    std::string text;   // cleaned (a command: the whole line with its slash)
    Current current;    // the input line's channel after this line
    std::string system; // Action::local's line
    int gesture = 0;    // Action::gesture's id (gesture_table.hpp)
    std::string label;  // the label of the line as typed
};
// A typed line: a plain line goes to the current channel; /l, /s (the place's
// channel), /i, /p, /w <name> (also /tell), /r, /notice, /g (also /global:
// never the line's channel, only a line with text); "/gesture <word>" and a
// gesture's word alone ("/wave", gesture_table.hpp) ask this machine for a
// gesture: nothing is sent, so no chat limit counts it and a muted player may
// use it; any other "/..." is a command for the relay (/help, the moderation
// and GM commands). Prefixes in any case. The characters and the length are
// checked before sending.
// A command's quotes reach the relay as the ASCII '"' (0.2.6 GM4b: the GM
// commands take an item's "name" in quotes, the server resolves it): the
// console keyboard's closing quote U+201D is folded into it.
Parsed parse(std::string_view typed, const Context& context, const Current& current);
// The input line's label for the current channel ("Lobby", "Goblin Pass",
// "Goblin Pass (your instance)", "Instance", "Party", "To kim").
std::string label(const Context& context, const Current& current);
// The label for what is typed now: a prefix counts once a space follows it
// ("/w kim " is "To kim"); a line starting with another "/..." is "Command".
std::string label_of(std::string_view typed, const Context& context, const Current& current);

// ---- Tab: in a "/command" line with the cursor (the end) in its first
// argument a name (repeated Tab: the next match), else the channel.
struct TabState {
    std::string base;      // the line before the first Tab of a run
    std::string produced;  // the line the last Tab gave (a further Tab continues the run)
    std::size_t index = 0;
};
struct TabResult {
    std::string line;
    Current current;
};
// `names`: the names this session knows (any case, the own excluded by the caller).
TabResult tab(std::string_view typed, std::span<const std::string> names, const Context& context, const Current& current,
              TabState& state);
// The channel after Tab: the place's channel, Instance (in one), Party (in
// one), the last whisper partner, then the place's again.
Current cycle(const Current& current, const Context& context);

// ---- The session's log: the last 300 lines in memory (never on disk).
struct Line {
    std::uint64_t seq = 0; // 1, 2, ... in arrival order
    wire::ChatChannel channel = wire::ChatChannel::system;
    std::uint8_t flags = 0;
    std::uint32_t sender = 0;
    std::string sender_name, other, text;
    bool local = false;    // the client's own system line (a refusal, a result, a WORLD_NOTICE toast)
    bool toast = false;    // a WORLD_NOTICE toast's line (the box hides them with [chat] system_lines off)
    double at = 0;         // the session clock at arrival (the fade)
    std::int64_t wall = 0; // seconds since 1970 at arrival (the timestamps)
    std::uint32_t style = 0; // a later welcome or style change does not rewrite old lines
};
class Log {
public:
    static constexpr std::size_t kCapacity = 300;
    const Line& add(Line line);
    const std::deque<Line>& lines() const { return lines_; }
    std::uint64_t last_seq() const { return seq_; }
    std::size_t size() const { return lines_.size(); }

private:
    std::deque<Line> lines_;
    std::uint64_t seq_ = 0;
};
// A line as the box and the log show it: "kim: hello", "From kim: hi",
// "To kim: hi", "Notice: ...", "Warning: ...", "(G) kim: hi" (Global), a
// system line as it is.
std::string display(const Line& line);

// ---- CHAT_RESULT as text (nothing for done). `sent`: the channel of the line it answers.
std::string result_text(const wire::ChatResult& result, wire::ChatSendChannel sent, std::string_view target);
// "1 more minute", "N more minutes" (up to 2 hours), "N more hours" (up to 2
// days), "N more days"; rounded up (the relay's MuteLeftText).
std::string mute_left_text(std::uint32_t seconds);

} // namespace dw4::game::online::chat
