// The online chat's client rules (release 0.2.6, src/game/online/chat.hpp):
// the character list against data/online/chat_charset.txt (the file the
// relay embeds), cleaning and length, the line parser and the labels, Tab
// (names in a command's first argument, the channel cycle), the 300-line
// log ring, the system lines' texts; the PC input line (keys, history), the
// box's rules (wrap, fade, the channel filter, scrolling, the unread marker)
// and the /notice queue (chat_ui.hpp); the pad's and the Thor's page (CH4,
// chat_page.hpp): quick phrases, the log as a page, the card's lines, the
// channel buttons, the on-screen keyboard, the box's "auto" mode; the
// gestures' words ("/gesture wave", "/wave"), which never leave the machine.
#include "gesture_table.hpp"
#include "online/chat.hpp"
#include "online/chat_page.hpp"
#include "online/chat_ui.hpp"
#include "online/look.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4::game::online;
namespace w = dw4::game::online::wire;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void charset(const char* path) {
    // The table is the file's list, in its order (the relay refuses any other character).
    std::ifstream in(path, std::ios::binary);
    check(in.good(), std::string("chat_charset.txt opens: ") + path);
    std::vector<char32_t> file;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        check(line.size() >= 6 && line.starts_with("U+"), "a U+XXXX line: " + line);
        file.push_back(char32_t(std::stoul(line.substr(2, 4), nullptr, 16)));
        // (The character after the code is the code point itself, for the eye.)
        if (line.size() > 7) check(w::decode_utf8(line.substr(7)) == std::u32string(1, file.back()), "the shown character: " + line);
    }
    const auto table = chat::charset();
    check(std::vector<char32_t>(table.begin(), table.end()) == file,
          "the client's table equals chat_charset.txt (" + std::to_string(table.size()) + " / " + std::to_string(file.size()) + ")");
    check(std::is_sorted(table.begin(), table.end()), "the table is ascending");
    for (const char32_t never : {U'{', U'}', U'[', U']', U'#', U'%', U'*', U'=', U'@', U'\\', U'`', U'~', U'$', U'€', U'\t', U'\n', U'\0'})
        check(!chat::drawable(never), "never drawable: U+" + std::to_string(unsigned(never)));
    for (const char32_t c : {U' ', U'a', U'Z', U'0', U'/', U'<', U'>', U'?', U'!', U'\'', U'ä', U'Ö', U'ß', U'’'})
        check(chat::drawable(c), "drawable: U+" + std::to_string(unsigned(c)));
    check(chat::drawable(std::string_view("Gr\xC3\xBC\xC3\x9F" "e, Kim! 3 < 4?")), "a line with umlauts");
    check(!chat::drawable(std::string_view("{START}")) && !chat::drawable(std::string_view("[Notice] hi")), "no button token, no fake notice");
    check(!chat::drawable(std::string_view("5 \xE2\x82\xAC")) && !chat::drawable(std::string_view("hi \xF0\x9F\x98\x80")), "no euro sign, no emoji");
    check(!chat::drawable(std::string_view("bad \xC3")) && !chat::drawable(std::string_view("\xC0\xAF")), "a cut or overlong sequence is never drawable");
    check(chat::drawable(std::string_view("")), "an empty text");
}

void utf8() {
    check(w::decode_utf8("A\xC3\xA4\xE2\x80\x99\xF0\x9F\x98\x80") == std::u32string{U'A', U'ä', U'’', U'\U0001F600'}, "decodes 1-4 bytes");
    check(!w::decode_utf8("\xC0\x80") && !w::decode_utf8("\xE0\x80\xAF") && !w::decode_utf8("\xF0\x80\x80\xAF"), "overlong forms refused");
    check(!w::decode_utf8("\xED\xA0\x80") && !w::decode_utf8("\xF4\x90\x80\x80") && !w::decode_utf8("\xF8\x88\x80\x80\x80"),
          "surrogates, above U+10FFFF, 5-byte forms refused");
    check(!w::decode_utf8("\x80") && !w::decode_utf8("\xC3") && !w::decode_utf8("\xE2\x80") && !w::decode_utf8("\xC3\x41"),
          "a lone continuation, a cut sequence, a broken continuation refused");
    const std::u32string all{U'a', U'ÿ', U'ࠀ', U'�', U'\U00010000', U'\U0010FFFF'};
    check(w::decode_utf8(w::encode_utf8(all)) == all, "encode / decode round trip");
}

void cleaning() {
    check(chat::clean("  hello    world  ") == "hello world", "trim and collapse");
    check(chat::clean("   ").empty() && chat::clean("").empty(), "only spaces: empty");
    check(chat::length("Gr\xC3\xBC\xC3\x9F" "e") == 5 && chat::length("") == 0, "length in characters");
    check(chat::user_name("kim") && chat::user_name("Kim_99-x") && chat::user_name(std::string(20, 'a')), "user names");
    check(!chat::user_name("ki") && !chat::user_name(std::string(21, 'a')) && !chat::user_name("kim!") && !chat::user_name("k im"),
          "not user names");
    check(chat::lower("KiM_9") == "kim_9", "lower case");
}

chat::Context field() {
    chat::Context c;
    c.home = false;
    c.in_instance = true;
    c.stage = "Goblin Pass";
    return c;
}

void parser() {
    using A = chat::Action;
    using S = w::ChatSendChannel;
    const chat::Context home;
    const auto out = field();
    const chat::Current say;
    // A plain line: the place's channel.
    auto p = chat::parse("  hello   there ", home, say);
    check(p.action == A::send && p.channel == S::say && p.target.empty() && p.text == "hello there" && p.label == "Lobby", "a lobby line");
    p = chat::parse("hi", out, say);
    check(p.action == A::send && p.channel == S::say && p.label == "Goblin Pass", "a room line");
    auto priv = out;
    priv.private_instance = true;
    check(chat::label(priv, say) == "Goblin Pass (your instance)", "a Private instance's room label");
    check(chat::parse("   ", home, say).action == A::none && chat::parse("", home, say).action == A::none, "an empty line does nothing");
    // Lengths: 120 characters a line (umlauts count once), 200 a command, 100 a notice.
    std::string umlauts;
    for (int i = 0; i < 120; ++i) umlauts += "\xC3\xA4";
    check(chat::parse(umlauts, home, say).action == A::send, "120 characters (240 bytes) pass");
    check(chat::parse(umlauts + "a", home, say).system == chat::kTooLong, "121 characters do not");
    check(chat::parse("/" + std::string(199, 'x'), home, say).action == A::send, "a 200-character command passes");
    check(chat::parse("/" + std::string(200, 'x'), home, say).system == chat::kTooLong, "a 201-character command does not");
    check(chat::parse("/notice " + std::string(100, 'n'), home, say).action == A::send, "a 100-character notice passes");
    check(chat::parse("/notice " + std::string(101, 'n'), home, say).system == chat::kTooLong, "a 101-character notice does not");
    // The characters: refused before anything is sent, also in a command or a whisper.
    for (const char* bad : {"5 \xE2\x82\xAC", "/w kim {START}", "/mute kim #1", "hi @kim", "\xC3"}) {
        p = chat::parse(bad, home, say);
        check(p.action == A::local && p.system == chat::kCharacters, std::string("refused characters: ") + bad);
    }
    // Lobby and room.
    p = chat::parse("/l hi", home, say);
    check(p.action == A::send && p.channel == S::say && p.text == "hi", "/l at home");
    check(chat::parse("/l hi", out, say).system == chat::kLobbyOnly, "/l outside the lobby");
    check(chat::parse("/s hi", home, say).system == chat::kRoomOnly, "/s in the lobby");
    p = chat::parse("/S hi", out, say);
    check(p.action == A::send && p.channel == S::say && p.text == "hi", "/s outside (any case)");
    // Instance.
    check(chat::parse("/i hi", home, say).system == chat::kNotInInstance, "/i without an instance");
    p = chat::parse("/i  together  ", out, say);
    check(p.action == A::send && p.channel == S::instance && p.text == "together", "/i in an instance");
    p = chat::parse("/i", out, say);
    check(p.action == A::set_channel && p.current.channel == chat::Channel::instance && p.label == "Instance", "/i alone sets the channel");
    p = chat::parse("again", out, p.current);
    check(p.action == A::send && p.channel == S::instance, "a plain line in the instance channel");
    p = chat::parse("again", home, {chat::Channel::instance, {}});
    check(p.action == A::local && p.system == chat::kNotInInstance && p.current == chat::Current{}, "the instance channel after the instance");
    // Party: outside one "not here"; in one (release 0.2.6) CHAT_SEND party, /p alone sets the channel.
    check(chat::parse("/p hi", out, say).system == chat::kNotInParty && chat::parse("/P", out, say).system == chat::kNotInParty, "/p");
    {
        auto in_party = out;
        in_party.in_party = true;
        p = chat::parse("/p  hi  all", in_party, say);
        check(p.action == A::send && p.channel == S::party && p.text == "hi all" && p.target.empty(), "/p in a party sends");
        p = chat::parse("/P", in_party, say);
        check(p.action == A::set_channel && p.current.channel == chat::Channel::party && p.label == "Party", "/p alone sets the channel");
        check(chat::parse("again", in_party, p.current).channel == S::party && chat::parse("again", in_party, p.current).action == A::send,
              "a plain line in the party channel");
        p = chat::parse("again", out, {chat::Channel::party, {}});
        check(p.action == A::local && p.system == chat::kNotInParty && p.current == chat::Current{}, "the party channel after the party");
    }
    // Whisper.
    p = chat::parse("/w Kim  hi there", out, say);
    check(p.action == A::send && p.channel == S::whisper && p.target == "kim" && p.text == "hi there", "/w Kim hi there");
    p = chat::parse("/TELL kim yo", home, say);
    check(p.action == A::send && p.channel == S::whisper && p.target == "kim" && p.text == "yo", "/tell");
    check(chat::parse("/w", home, say).system == chat::kWhisperUsage, "/w without a name");
    check(chat::parse("/w ki hi", home, say).system == "ki is not available.", "a name no account can have");
    p = chat::parse("/w Kim", home, say);
    check(p.action == A::set_channel && p.current == chat::Current{chat::Channel::whisper, "kim"} && p.label == "To kim", "/w Kim sets the channel");
    p = chat::parse("psst", home, p.current);
    check(p.action == A::send && p.channel == S::whisper && p.target == "kim" && p.text == "psst", "a plain line in the whisper channel");
    // Reply.
    check(chat::parse("/r hi", home, say).system == chat::kNoWhisperer, "/r before any whisper");
    auto replied = home;
    replied.last_whisperer = "Ann";
    p = chat::parse("/r ok", replied, say);
    check(p.action == A::send && p.channel == S::whisper && p.target == "ann" && p.text == "ok", "/r answers the last whisperer");
    check(chat::parse("/r", replied, say).current == chat::Current{chat::Channel::whisper, "ann"}, "/r alone sets the channel");
    // Notice (the relay checks the role) and commands.
    p = chat::parse("/notice  Restart at 18:00.", home, say);
    check(p.action == A::send && p.channel == S::notice && p.text == "Restart at 18:00." && p.label == "Notice", "/notice");
    check(chat::parse("/notice", home, say).system == chat::kNoticeUsage, "/notice without text");
    p = chat::parse("/help", home, say);
    check(p.action == A::send && p.channel == S::command && p.text == "/help" && p.target.empty() && p.label == "Command", "/help");
    p = chat::parse("/mute  kim   10m spam", out, say);
    check(p.action == A::send && p.channel == S::command && p.text == "/mute kim 10m spam", "a moderation command, cleaned");
    check(chat::parse("/x", home, say).channel == S::command, "an unknown command goes to the relay");
    // GM4b: an item's name in quotes reaches the relay as typed ('"' is in the font); the console keyboard's closing
    // quote U+201D becomes '"' in a command only (the server's parser reads '"').
    p = chat::parse("/giveitem kim \"Gaia Blade\" 2", out, say);
    check(p.action == A::send && p.channel == S::command && p.text == "/giveitem kim \"Gaia Blade\" 2", "a quoted item name passes");
    p = chat::parse("/giveitem kim \"Gaia  Blade\xE2\x80\x9D 2", out, say);
    check(p.action == A::send && p.text == "/giveitem kim \"Gaia Blade\" 2", "U+201D in a command: '\"' (spaces cleaned): " + p.text);
    p = chat::parse("\"hi\xE2\x80\x9D", out, say);
    check(p.action == A::send && p.text == "\"hi\xE2\x80\x9D", "a plain line keeps U+201D");
    // The labels while typing.
    check(chat::label_of("", home, say) == "Lobby" && chat::label_of("hello", out, say) == "Goblin Pass", "plain labels");
    check(chat::label_of("/w", home, say) == "Lobby" && chat::label_of("/w ", home, say) == "Whisper" && chat::label_of("/w Kim ", home, say) == "To kim" &&
              chat::label_of("/w kim hello", home, say) == "To kim",
          "the whisper label once the name is complete");
    check(chat::label_of("/i ", out, say) == "Instance" && chat::label_of("/p ", out, say) == "Party" && chat::label_of("/l ", out, say) == "Lobby" &&
              chat::label_of("/s ", home, say) == "Room" && chat::label_of("/notice ", home, say) == "Notice",
          "prefix labels");
    check(chat::label_of("/r ", home, say) == "Reply" && chat::label_of("/r ", replied, say) == "To ann", "the reply label");
    check(chat::label_of("/he", home, say) == "Command" && chat::label_of("/mute kim", home, say) == "Command", "command labels");
    check(chat::label(home, {chat::Channel::whisper, "kim"}) == "To kim" && chat::label(home, {chat::Channel::party, {}}) == "Party", "channel labels");
}

void tabs() {
    const std::vector<std::string> names{"Kim", "kiwi", "Lee", "kim", "Ann"};
    const chat::Context home;
    const auto out = field();
    chat::TabState st;
    auto r = chat::tab("/w ki", names, home, {}, st);
    check(r.line == "/w Kim ", "Tab completes the first match: " + r.line);
    r = chat::tab(r.line, names, home, {}, st);
    check(r.line == "/w kiwi ", "Tab again: the next match: " + r.line);
    r = chat::tab(r.line, names, home, {}, st);
    check(r.line == "/w Kim ", "and around (one entry per name in any case): " + r.line);
    r = chat::tab("/mute l", names, home, {}, st);
    check(r.line == "/mute Lee ", "a command's first argument: " + r.line);
    r = chat::tab("/report ", names, home, {}, st);
    check(r.line == "/report Ann ", "an empty argument: every name, sorted: " + r.line);
    check(chat::tab("/w zed", names, home, {}, st).line == "/w zed", "no match: the line stays");
    check(chat::tab("/w kim hel", names, home, {}, st).line == "/w kim hel", "past the first argument: nothing");
    check(chat::tab("/i ki", names, out, {}, st).line == "/i ki" && chat::tab("/i ki", names, out, {}, st).current == chat::Current{},
          "a text prefix: no name, no channel change");
    check(chat::tab("/mu", names, home, {}, st).line == "/mu", "in the command word: nothing");
    // Without a command: the channel cycles (the place's, Instance, the last whisper partner).
    auto ctx = out;
    ctx.whisper_partner = "Ann";
    r = chat::tab("hello", names, ctx, {}, st);
    check(r.line == "hello" && r.current.channel == chat::Channel::instance, "Tab: Instance");
    r = chat::tab("hello", names, ctx, r.current, st);
    check(r.current == chat::Current{chat::Channel::whisper, "ann"}, "Tab: the whisper partner");
    r = chat::tab("", names, ctx, r.current, st);
    check(r.current == chat::Current{}, "Tab: back to the place's channel");
    check(chat::cycle({}, home) == chat::Current{}, "at home with nobody to whisper: the lobby stays");
    auto partner = home;
    partner.whisper_partner = "kim";
    check(chat::cycle({}, partner).channel == chat::Channel::whisper && chat::cycle(chat::cycle({}, partner), partner) == chat::Current{},
          "at home: lobby, whisper, lobby");
    check(chat::cycle({chat::Channel::instance, {}}, partner) == chat::Current{}, "an instance left: back to the place's channel");
    // In a party: the place's, Instance, Party, the whisper partner.
    auto party = ctx;
    party.in_party = true;
    check(chat::cycle({chat::Channel::instance, {}}, party).channel == chat::Channel::party &&
              chat::cycle({chat::Channel::party, {}}, party) == chat::Current{chat::Channel::whisper, "ann"} &&
              chat::cycle({chat::Channel::party, {}}, ctx) == chat::Current{},
          "Tab: Party in a party; after the party back to the place's channel");
    // A run of Tabs ends with another line.
    chat::TabState fresh;
    r = chat::tab("/w k", names, home, {}, fresh);
    r = chat::tab("/w ki", names, home, {}, fresh);
    check(r.line == "/w Kim ", "a changed line starts a new run: " + r.line);
}

void ring() {
    chat::Log log;
    for (int i = 1; i <= 305; ++i) {
        chat::Line line;
        line.channel = w::ChatChannel::room;
        line.sender_name = "kim";
        line.text = std::to_string(i);
        const auto& added = log.add(line);
        check(added.seq == std::uint64_t(i), "seq counts every line");
    }
    check(log.size() == chat::Log::kCapacity && log.lines().front().seq == 6 && log.lines().front().text == "6" &&
              log.lines().back().seq == 305 && log.last_seq() == 305,
          "the ring keeps the last 300 lines");
}

void texts() {
    chat::Line l;
    l.sender_name = "kim";
    l.other = "lee";
    l.text = "hi";
    l.channel = w::ChatChannel::lobby;
    check(chat::display(l) == "kim: hi", "a lobby line");
    l.channel = w::ChatChannel::whisper_from;
    check(chat::display(l) == "From kim: hi", "a whisper");
    l.channel = w::ChatChannel::whisper_to;
    check(chat::display(l) == "To lee: hi", "the own whisper's echo");
    l.channel = w::ChatChannel::notice;
    check(chat::display(l) == "Notice: hi", "a notice");
    l.channel = w::ChatChannel::system;
    check(chat::display(l) == "hi", "a system line");
    // The relay's MuteLeftText (golden: 2520 s is the design's "42 more minutes").
    check(chat::mute_left_text(1) == "1 more minute" && chat::mute_left_text(60) == "1 more minute" && chat::mute_left_text(61) == "2 more minutes",
          "minutes");
    check(chat::mute_left_text(2520) == "42 more minutes" && chat::mute_left_text(7200) == "120 more minutes" &&
              chat::mute_left_text(7201) == "3 more hours" && chat::mute_left_text(48 * 3600) == "48 more hours" &&
              chat::mute_left_text(48 * 3600 + 1) == "3 more days" && chat::mute_left_text(0xFFFFFFFEu) == "49711 more days",
          "hours and days");
    using R = w::ChatResultCode;
    using S = w::ChatSendChannel;
    const auto text = [](R code, std::uint32_t seconds = 0, std::string name = {}, S sent = S::say, std::string target = {}) {
        return chat::result_text(w::ChatResult{7, code, seconds, std::move(name)}, sent, target);
    };
    check(text(R::done).empty(), "done: no line");
    check(text(R::muted, 2520) == "You're muted for 42 more minutes." && text(R::muted, w::kChatMuteNoEnd) == "You're muted until staff lift it.",
          "muted");
    check(text(R::too_fast, 3) == "You're sending too fast." && text(R::repeated) == "Please don't repeat yourself." &&
              text(R::length) == chat::kTooLong && text(R::refused_word) == "This word isn't allowed." &&
              text(R::busy, 1) == "Lobby chat is busy. Try again." && text(R::characters) == chat::kCharacters &&
              text(R::not_allowed) == "You can't do that.",
          "the refusals");
    check(text(R::not_available, 0, "kim", S::whisper, "kim") == "kim is not available." &&
              text(R::not_available, 0, "", S::whisper, "zed") == "zed is not available.",
          "not available names the whisper's target");
    check(text(R::not_here, 0, {}, S::instance) == chat::kNotInInstance && text(R::not_here, 0, {}, S::party) == chat::kNotInParty &&
              text(R::not_here, 0, {}, S::say) == "You can't chat here right now.",
          "not here by the channel");
    check(text(R(42)) == chat::kNotSent, "a later server's code");
    // Every text the client writes can be drawn with the game font.
    for (const char* t : {chat::kNotInInstance, chat::kNotInParty, chat::kLobbyOnly, chat::kRoomOnly, chat::kNoWhisperer, chat::kWhisperUsage,
                          chat::kNoticeUsage, chat::kGlobalUsage, chat::kGlobalOff, chat::kCharacters, chat::kTooLong, chat::kNotSent})
        check(chat::drawable(std::string_view(t)), std::string("drawable: ") + t);
    for (int code = 0; code <= 11; ++code) {
        check(chat::drawable(text(R(code), 2520, "kim", S::whisper, "kim")), "a result text is drawable: " + std::to_string(code));
        check(chat::drawable(text(R(code), 12, "", S::global)), "a Global result text is drawable: " + std::to_string(code));
    }
}
} // namespace

void input_line() {
    chat::InputLine in;
    check(!in.is_open() && in.text().empty(), "closed and empty at first");
    in.open();
    check(in.insert("hello") == 0 && in.text() == "hello" && in.cursor() == 5, "typing");
    // (The game font has no { } [ ] # $ ... : such characters never enter the line.)
    check(in.insert("{x}") == 2 && in.text() == "hellox", "characters the font lacks are refused");
    in.backspace();
    in.left();
    in.left();
    check(in.insert(", ") == 0 && in.text() == "hel, lo" && in.cursor() == 5, "insert at the cursor");
    in.home();
    in.erase();
    check(in.text() == "el, lo" && in.cursor() == 0, "Home, Delete");
    in.end();
    in.right();
    check(in.cursor() == 6, "End; Right stops at the end");
    in.home();
    in.left();
    in.backspace();
    check(in.cursor() == 0 && in.text() == "el, lo", "Left and Backspace stop at the start");
    check(in.insert("\xC3\xA4\xC3\x9F") == 0 && in.text() == "\xC3\xA4\xC3\x9F" "el, lo" && in.cursor() == 2, "umlauts are characters");
    check(in.insert("\xFF") == 1, "invalid UTF-8 is refused");
    // (GM4b: a keyboard's opening quotes U+201C / U+201E, not in the font, as '"'.)
    check(in.insert("\xE2\x80\x9C\xE2\x80\x9E") == 0 && in.text() == "\xC3\xA4\xC3\x9F\"\"" "el, lo", "opening quotes as '\"': " + in.text());
    in.backspace();
    in.backspace();
    in.close();
    check(!in.is_open() && in.text() == "\xC3\xA4\xC3\x9F" "el, lo", "Esc keeps the text");
    in.open();
    check(in.is_open() && in.text() == "\xC3\xA4\xC3\x9F" "el, lo", "T opens with the kept text");
    in.open_command();
    check(in.text() == "/" && in.cursor() == 1, "keypad / opens a new line with /");
    in.set("/w kim ");
    check(in.text() == "/w kim " && in.cursor() == 7, "Tab's line, the cursor at its end");
    in.clear();
    check(in.is_open() && in.text().empty(), "a prefix empties the line, it stays open");
    // The limit: a command's 200 characters.
    in.insert(std::string(250, 'a'));
    check(in.chars().size() == chat::InputLine::kMaxChars, "at most 200 characters");
    in.clear();
    // History: the last 20 sent lines, newest first.
    for (int i = 1; i <= 22; ++i) {
        in.open();
        in.insert("line " + std::to_string(i));
        in.sent();
        check(!in.is_open() && in.text().empty(), "a sent line empties and closes the line");
    }
    check(in.history().size() == 20 && in.history().front() == "line 22" && in.history().back() == "line 3", "20 lines kept");
    in.open();
    in.insert("line 22");
    in.sent();
    check(in.history().size() == 20 && in.history()[1] == "line 21", "the same line twice is kept once");
    in.open();
    in.sent();
    check(in.history().front() == "line 22", "an empty line is not kept");
    in.open();
    in.insert("draft");
    in.up();
    check(in.text() == "line 22" && in.cursor() == 7, "Up: the newest sent line");
    in.up();
    check(in.text() == "line 21", "Up again: the one before");
    in.down();
    check(in.text() == "line 22", "Down: newer");
    in.down();
    check(in.text() == "draft", "Down past the newest: the draft");
    in.down();
    check(in.text() == "draft", "Down on the draft: nothing");
    for (int i = 0; i < 25; ++i) in.up();
    check(in.text() == "line 3", "Up stops at the oldest");
    in.insert("!");
    in.up();
    check(in.text() == "line 22", "an edited line is the new draft; Up starts at the newest");
    in.down();
    check(in.text() == "line 3!", "the edited draft comes back");
}

// A font with one width per character (wider for 'W').
float measure(std::u32string_view text) {
    float w = 0;
    for (const char32_t c : text) w += c == U'W' ? 2.0f : 1.0f;
    return w;
}

void wrapping() {
    using V = std::vector<std::u32string>;
    check(chat::wrap(U"hello", 10, measure) == V{U"hello"}, "a short line is one row");
    check(chat::wrap(U"", 10, measure) == V{U""}, "an empty line is one empty row");
    check(chat::wrap(U"aaa bbb ccc", 7, measure) == V{U"aaa bbb", U"ccc"}, "breaks at a space; the space goes");
    check(chat::wrap(U"aaa  bbb", 3, measure) == V{U"aaa", U"bbb"}, "every space at a break goes");
    check(chat::wrap(U"abcdefghij", 4, measure) == V{U"abcd", U"efgh", U"ij"}, "a word wider than a row breaks inside");
    check(chat::wrap(U"WWW", 4, measure) == V{U"WW", U"W"}, "measured, not counted");
    check(chat::wrap(U"ab cdefghij k", 4, measure) == V{U"ab", U"cdef", U"ghij", U"k"}, "a long word after a short one");
    // The design's measure: 46 characters a row in the box.
    const std::u32string line(120, U'x');
    const auto rows = chat::wrap(std::u32string(U"kim: ") + line, 46, measure);
    check(rows.size() == 4 && rows[0] == U"kim:" && rows[1].size() == 46 && rows[2].size() == 46 && rows[3].size() == 28,
          "a 120-character word under a name: the name's row, then rows of 46");
}

chat::Line make(w::ChatChannel channel, std::string name, std::string text, double at) {
    chat::Line line;
    line.channel = channel;
    line.sender_name = std::move(name);
    line.text = std::move(text);
    line.at = at;
    return line;
}

void emotes() {
    using C = w::ChatChannel;
    for (std::size_t i = 0; i < chat::kEmotes.size(); ++i) {
        const auto& face = chat::kEmotes[i];
        const std::string code(face.code);
        const auto sent = chat::parse(code, field(), {});
        check(chat::phrase_usable(code) && sent.action == chat::Action::send && sent.text == code, "plain chat code: " + code);
        const auto cells = chat::emote_text(*w::decode_utf8(code));
        check(cells.size() == 1 && chat::emote_at(cells.front()) == &face, "one distinct face: " + code);
    }
    check(chat::emote_text(U":no: :Smile: 12:45 :smil") == U":no: :Smile: 12:45 :smil", "only complete, exact codes");
    check(chat::emote_text(std::u32string(1, chat::kFirstEmote)) == U"?", "raw marker cannot inject an emote");
    const auto cells = chat::emote_text(U"hi:smile::wink:!");
    auto rows = chat::wrap(cells, 3, measure);
    check(cells.size() == 5 && rows.size() == 2 && chat::emote_at(rows[0].back()) == &chat::kEmotes[0] &&
              chat::emote_at(rows[1].front()) == &chat::kEmotes[2], "adjacent faces wrap as whole cells");
    chat::InputLine in;
    in.open();
    in.insert("hi!");
    in.left();
    check(in.insert_emote(0) && in.text() == "hi:smile:!" && in.cursor() == 9, "shortcut inserts at cursor");
    in.sent();
    in.open();
    in.up();
    check(in.text() == "hi:smile:!" && !in.insert_emote(chat::kEmotes.size()), "history keeps the editable code");
    in.set(std::string(114, 'a'));
    check(!in.insert_emote(0) && in.text() == std::string(114, 'a'), "no partial code past 120");
    in.backspace();
    check(in.insert_emote(0) && in.text().size() == 120, "fits exactly");
    in.set("/" + std::string(192, 'a'));
    check(in.insert_emote(0) && in.text().size() == 200 && !in.insert_emote(0), "commands still have 200 characters");
    auto room = make(C::room, "kim", "hi:smile::wink:!", 1);
    room.sender = 6;
    chat::Log log;
    log.add(room);
    const auto lines = chat::page_lines(log, {});
    check(lines.size() == 1 && lines[0].card && lines[0].sender == 6 && lines[0].text.ends_with("kim: " + room.text) &&
              lines[0].rich == chat::box_text(room, true, nullptr) && lines[0].rich.ends_with(cells),
          "page and overlay agree, original text and sender card survive");
    for (auto channel : {C::system, C::notice, C::warn})
        check(chat::box_text(make(channel, "", ":wink:", 2), false, nullptr).ends_with(U":wink:"), "relay lines stay literal");
    auto global = make(C::global, ":smile:", ":wink:", 3);
    std::size_t name = 0;
    const auto shown = chat::box_text(global, false, &name);
    check(shown.starts_with(U"(G) :smile:") && name == 11 && chat::emote_at(shown.back()) == &chat::kEmotes[2],
          "no expansion in channel marks and names");
}

void box() {
    using C = w::ChatChannel;
    // Fade: 10 s full, then 0.5 s down.
    check(chat::fade(0, 10) == 1 && chat::fade(9.99, 10) == 1 && chat::fade(10.25, 10) == 0.5f && chat::fade(10.5, 10) == 0 &&
              chat::fade(100, 10) == 0,
          "fade: 10 s, then 0.5 s");
    check(chat::fade(1e6, 0) == 1, "fade 'always': never");
    check(chat::parse_box_mode("Whispers") == chat::BoxMode::whispers && chat::parse_box_mode("off") == chat::BoxMode::off &&
              chat::parse_box_mode("what") == chat::BoxMode::on && std::string(chat::box_mode_name(chat::BoxMode::whispers)) == "whispers",
          "box modes");
    // Colours by channel; names by relation.
    auto room = make(C::room, "kim", "hello", 0);
    check(chat::line_colour(room) == 0xFFFFFFFFu && chat::line_colour(make(C::instance, "a", "b", 0)) == 0x8CC8FFFFu &&
              chat::line_colour(make(C::whisper_from, "a", "b", 0)) == 0xFFA0D2FFu &&
              chat::line_colour(make(C::system, "", "b", 0)) == 0xB9B9B9FFu && chat::line_colour(make(C::notice, "", "b", 0)) == 0xFFD24BFFu,
          "channel colours");
    room.flags = w::Chat::staff | w::Chat::friend_;
    check(chat::name_colour(room) == 0xFFD24BFFu, "a staff name is gold");
    room.flags = w::Chat::friend_;
    check(chat::name_colour(room) == 0x6EB4FFFFu, "a friend's name is blue");
    room.flags = 0;
    // The text and the name's span.
    std::size_t name = 0;
    check(chat::box_text(room, false, &name) == U"kim: hello" && name == 3, "kim: hello, the name's 3 characters");
    auto whisper = make(C::whisper_from, "kim", "psst", 0);
    check(chat::box_text(whisper, false, &name) == U"From kim: psst" && name == 0, "a whisper keeps its colour");
    room.wall = 0;
    check(chat::box_text(room, true, &name).size() == std::u32string(U"00:00 kim: hello").size() && name == 9, "a timestamp in front");
    check(chat::clock_text(0).size() == 5 && chat::clock_text(0)[2] == ':', "the clock HH:MM");

    chat::Log log;
    for (int i = 0; i < 10; ++i) log.add(make(C::room, "kim", "line " + std::to_string(i), double(i)));
    chat::BoxInput in;
    in.now = 9;
    auto view = chat::box_view(log, in, 46, measure);
    check(view.visible && view.rows.size() == 6 && view.rows.front().line->text == "line 4" && view.rows.back().line->text == "line 9",
          "idle: the newest 6 rows, top to bottom");
    const auto preview = chat::box_view(chat::layout_sample(), {.show_seconds = 0, .now = 600}, 46, measure);
    check(preview.visible && preview.rows.size() == 4 && preview.rows.back().line->text == "Chat preview" && log.size() == 10,
          "the layout sample stays visible without writing to the real chat");
    check(view.rows.back().name == 3 && view.rows.back().alpha == 1, "the name's span, full");
    in.now = 14.25;
    view = chat::box_view(log, in, 46, measure);
    check(view.rows.size() == 6 && view.rows[1].line->text == "line 5" && view.rows[1].alpha == 1, "rows fade one after the other");
    check(view.rows.front().line->text == "line 4" && view.rows.front().alpha == 0.5f, "line 4 at half");
    in.now = 15.6;
    view = chat::box_view(log, in, 46, measure);
    check(view.rows.size() == 4 && view.rows.front().line->text == "line 6", "faded rows drop");
    in.now = 100;
    view = chat::box_view(log, in, 46, measure);
    check(!view.visible && view.rows.empty(), "everything faded: the box hides");
    in.typing = true;
    view = chat::box_view(log, in, 46, measure);
    check(view.visible && view.rows.size() == 10 && view.rows.front().alpha == 1, "typing: the whole box (up to 12 rows), full");
    in.typing = false;
    in.scroll = 2;
    view = chat::box_view(log, in, 46, measure);
    check(view.visible && view.rows.size() == 6 && view.rows.back().line->text == "line 7" && view.rows.front().line->text == "line 2",
          "scrolled back 2 rows, shown in full");
    in.scroll = 50;
    view = chat::box_view(log, in, 46, measure);
    check(view.rows.size() == 6 && view.rows.front().line->text == "line 0", "scrolled past the oldest: the oldest page");
    in.scroll = 0;
    // Wrapped lines: a line of 3 rows takes 3 of the 6.
    log.add(make(C::room, "kim", std::string(80, 'x'), 100));
    in.now = 100;
    view = chat::box_view(log, in, 46, measure);
    check(view.rows.size() == 3 && view.rows[0].text == U"kim:" && view.rows[0].name == 3 && view.rows[1].name == 0 &&
              view.rows[2].line == view.rows[0].line,
          "a long line wraps into 3 rows under one fade");
    // The filter: whispers only; the toasts' lines.
    auto toast = make(C::system, "", "kim joined your instance.", 100);
    toast.local = toast.toast = true;
    log.add(toast);
    log.add(make(C::whisper_from, "ann", "hi", 100));
    in.mode = chat::BoxMode::whispers;
    view = chat::box_view(log, in, 46, measure);
    check(view.rows.size() == 1 && view.rows[0].line->channel == C::whisper_from, "whispers only: the room and the toast go");
    in.mode = chat::BoxMode::on;
    in.system_lines = false;
    view = chat::box_view(log, in, 46, measure);
    check(view.rows.size() == 4 && view.rows.back().line->channel == C::whisper_from && view.rows[2].line->channel == C::room,
          "system lines off: the toast's line goes");
    in.mode = chat::BoxMode::off;
    view = chat::box_view(log, in, 46, measure);
    check(!view.visible, "box off: nothing");
    // Unread: whispers and party lines the box did not show (ann's whisper
    // came at 100).
    {
        chat::Unread unread;
        in.mode = chat::BoxMode::on;
        unread.drawn(log, chat::box_view(log, in, 46, measure), 100);
        check(unread.count() == 0 && unread.text(100).empty(), "box on: the whisper showed, no marker");
    }
    {
        chat::Unread unread;
        in.mode = chat::BoxMode::off;
        unread.drawn(log, chat::box_view(log, in, 46, measure), 100);
        check(unread.count() == 1 && unread.text(105) == "1 new", "box off: 1 new");
        check(unread.text(110.5).empty(), "the marker goes after 10 s");
        log.add(make(C::party, "kim", "here", 120));
        unread.drawn(log, chat::box_view(log, in, 46, measure), 120);
        check(unread.text(125) == "2 new", "another one: 2 new, the 10 s again");
        unread.seen_up_to(log.last_seq());
        check(unread.count() == 0 && unread.text(125).empty(), "seen when the line opened");
    }
    {
        // Box on, hidden in a scene (no drawn frame) from 100 to 112: the
        // whisper faded meanwhile, the marker shows its 10 s once the box is back.
        chat::Log scene;
        scene.add(make(C::room, "kim", "hi", 90));
        scene.add(make(C::whisper_from, "ann", "psst", 100));
        chat::Unread unread;
        in.mode = chat::BoxMode::on;
        in.now = 112;
        unread.drawn(scene, chat::box_view(scene, in, 46, measure), 112);
        check(unread.count() == 1 && unread.text(112) == "1 new" && unread.text(121.5) == "1 new" && unread.text(122.5).empty(),
              "faded while hidden: the marker after the scene, for 10 s");
        // Back at 105 instead: the whisper still shows, so it is seen.
        chat::Unread early;
        in.now = 105;
        early.drawn(scene, chat::box_view(scene, in, 46, measure), 105);
        check(early.count() == 0, "still on screen after the scene: seen");
        // Whispers only shows them too.
        chat::Unread whispers;
        in.mode = chat::BoxMode::whispers;
        whispers.drawn(scene, chat::box_view(scene, in, 46, measure), 105);
        check(whispers.count() == 0, "whispers only: they show, no marker");
        in.mode = chat::BoxMode::on;
    }
}

void notices() {
    using C = w::ChatChannel;
    check(chat::NoticeQueue::seconds_for("") == 4 && std::abs(chat::NoticeQueue::seconds_for(std::string(50, 'a')) - 7) < 1e-9 &&
              chat::NoticeQueue::seconds_for(std::string(200, 'a')) == 12,
          "4 s + 0.06 s a character, at most 12 s");
    chat::Log log;
    log.add(make(C::room, "kim", "hi", 0));
    log.add(make(C::notice, "", "Server restart at 20:00.", 0));
    log.add(make(C::notice, "", "Back soon.", 0));
    chat::NoticeQueue queue;
    queue.take(log, 0);
    queue.take(log, 0);
    check(queue.queued() == 2, "two notices queue, once each");
    auto shown = queue.current(10);
    check(shown.text == "Server restart at 20:00." && shown.alpha == 0, "the first starts, faded in from 0");
    check(std::abs(queue.current(10.15).alpha - 0.5f) < 1e-3 && queue.current(12).alpha == 1, "0.3 s fade in");
    const double first = chat::NoticeQueue::seconds_for("Server restart at 20:00.");
    check(std::abs(queue.current(10 + first - 0.15).alpha - 0.5f) < 1e-3, "0.3 s fade out");
    shown = queue.current(10 + first + 0.01);
    check(shown.text == "Back soon." && queue.queued() == 1, "then the next");
    shown = queue.current(100);
    check(shown.text.empty() && queue.queued() == 0, "then none");
    // A new session's log starts at seq 1 again: its notices are new.
    chat::Log next;
    next.add(make(C::notice, "", "Welcome back.", 200));
    queue.take(next, 200);
    check(queue.queued() == 1 && queue.current(200).text == "Welcome back.", "another log: its own notices");
    queue.take(next, 201);
    check(queue.queued() == 1, "still once each");
}

// Addendum G: the Global channel (/g, /global; never the line's channel).
void global() {
    using A = chat::Action;
    using S = w::ChatSendChannel;
    using C = w::ChatChannel;
    const chat::Context home;
    const auto out = field();
    const chat::Current say;
    auto p = chat::parse("/g Anyone selling a Gold Floppy?", out, say);
    check(p.action == A::send && p.channel == S::global && p.target.empty() && p.text == "Anyone selling a Gold Floppy?" && p.label == "Global",
          "/g sends to Global");
    check(p.current == say, "/g leaves the line's channel as it was");
    p = chat::parse("/GLOBAL hi", home, say);
    check(p.action == A::send && p.channel == S::global && p.text == "hi", "/global in any case, also at home");
    p = chat::parse("/g", out, say);
    check(p.action == A::local && p.system == chat::kGlobalUsage && p.current == say, "/g without text: the usage, no channel change");
    p = chat::parse("/g " + std::string(121, 'a'), out, say);
    check(p.action == A::local && p.system == chat::kTooLong, "a Global line over 120 characters is refused here");
    auto off = out;
    off.global = false;
    p = chat::parse("/g hi", off, say);
#ifdef __ANDROID__
    const std::string global_off = "Global chat is off (F1 > Online > Chat).";
#else
    const std::string global_off = "Global chat is off (F1 > Settings > Online chat).";
#endif
    check(p.action == A::local && p.system == chat::kGlobalOff && p.system == global_off,
          "[chat] global off refuses /g with the pinned text (this platform's path to the switch)");
    check(chat::label_of("/g ", out, say) == "Global" && chat::label_of("/global hi", out, say) == "Global" &&
              chat::label_of("/g", out, say) == "Goblin Pass",
          "the input line names Global once a space follows");
    chat::TabState tab;
    const std::vector<std::string> names{"gina"};
    check(chat::tab("/g gi", names, out, say, tab).line == "/g gi", "Tab completes no name after /g (its argument is text)");
    // The line, its colour and its mark.
    chat::Line l = make(C::global, "lee", "hi", 0);
    check(chat::display(l) == "(G) lee: hi", "a Global line: (G) lee: hi");
    std::size_t name = 0;
    check(chat::box_text(l, false, &name) == U"(G) lee: hi" && name == 7, "the mark goes with the name's span");
    check(chat::line_colour(l) == chat::kGlobalColour && chat::kGlobalColour == 0xFF9A3CFFu, "Global is orange");
    check(chat::line_colour(l) != chat::line_colour(make(C::notice, "", "x", 0)), "and not the notices' gold");
    l.flags = w::Chat::friend_;
    check(chat::name_colour(l) == 0x6EB4FFFFu, "a friend's Global name is blue");
    for (const char32_t c : std::u32string_view(U"(G) ")) check(chat::drawable(c), "the mark's characters are in the game font");
    // The box: [chat] global off hides the lines; whispers-only never shows them.
    chat::Log log;
    log.add(make(C::room, "kim", "room", 0));
    log.add(make(C::global, "lee", "global", 0));
    chat::BoxInput in;
    in.now = 1;
    auto view = chat::box_view(log, in, 46, measure);
    check(view.rows.size() == 2 && view.rows.back().line->channel == C::global, "the box shows a Global line");
    in.global = false;
    view = chat::box_view(log, in, 46, measure);
    check(view.rows.size() == 1 && view.rows.back().line->channel == C::room, "[chat] global off: hidden");
    in.global = true;
    in.mode = chat::BoxMode::whispers;
    view = chat::box_view(log, in, 46, measure);
    check(view.rows.empty(), "whispers and party only: no Global line");
    // The relay's Global answers (Addendum G limits).
    check(chat::result_text(w::ChatResult{1, w::ChatResultCode::too_fast, 12, ""}, S::global, "") ==
              "You can write in Global chat again in 12 seconds.",
          "Global's 15 s limit");
    check(chat::result_text(w::ChatResult{1, w::ChatResultCode::too_fast, 1, ""}, S::global, "") ==
              "You can write in Global chat again in 1 second.",
          "one second");
    check(chat::result_text(w::ChatResult{1, w::ChatResultCode::too_fast, 0, ""}, S::say, "") == "You're sending too fast.",
          "the general limit as before");
    check(chat::result_text(w::ChatResult{1, w::ChatResultCode::busy, 0, ""}, S::global, "") == "Global chat is busy. Try again.",
          "Global is busy");
    check(chat::result_text(w::ChatResult{1, w::ChatResultCode::busy, 0, ""}, S::say, "") == "Lobby chat is busy. Try again.",
          "the lobby's busy as before");
}

// CH4 (chat_page.hpp): the quick phrases, the log page and the card, the
// channel buttons, the on-screen keyboard, [chat] box=auto.
void pad_page() {
    using C = w::ChatChannel;
    // Quick phrases: 16 English defaults, all sendable; a configured one replaces its default when usable.
    for (std::size_t i = 0; i < chat::kPhraseCount; ++i)
        check(chat::phrase_usable(chat::kDefaultPhrases[i]) && chat::phrase_or_default("", i) == chat::kDefaultPhrases[i],
              std::string("a default phrase sends: ") + chat::kDefaultPhrases[i]);
    check(chat::phrase_or_default("  Over   here! ", 3) == "Over here!" && chat::phrase_or_default("/g Hi all", 0) == "/g Hi all",
          "a configured phrase, cleaned (a /g phrase too)");
    check(chat::phrase_or_default("5 \xE2\x82\xAC", 0) == "Hello!" && chat::phrase_or_default(std::string(121, 'x'), 15) == "Bye!" &&
              chat::phrase_or_default("   ", 1) == "Thanks!",
          "an undrawable, too long or empty phrase: the default");
    // The page: every line with its time, the card only for another member's line.
    chat::Log log;
    auto room = make(C::room, "kim", "hello", 1);
    room.sender = 6;
    log.add(room);
    auto own = make(C::room, "lee", "hi kim", 2);
    own.sender = 2;
    own.flags = w::Chat::own;
    log.add(own);
    auto toast = make(C::system, "", "kim joined your instance.", 3);
    toast.local = toast.toast = true;
    log.add(toast);
    auto global = make(C::global, "ann", "WTB Gold Floppy", 4);
    global.sender = 9;
    log.add(global);
    auto notice = make(C::notice, "", "Restart at 18:00.", 5);
    log.add(notice);
    auto whisper = make(C::whisper_from, "kim", "psst", 6);
    whisper.sender = 6;
    log.add(whisper);
    auto lines = chat::page_lines(log, {});
    check(lines.size() == 6 && lines[0].text.size() == std::string("00:00 kim: hello").size() && lines[0].text.ends_with(" kim: hello") &&
              lines[0].card && lines[0].sender == 6 && lines[0].sender_name == "kim",
          "the page: the time, the line, the card");
    check(!lines[1].card && !lines[2].card && lines[3].card && !lines[4].card && lines[5].card && lines[5].text.ends_with("From kim: psst"),
          "no card for the own line, a toast or a notice; Global and whispers have one");
    check(lines[3].colour == chat::kGlobalColour && lines[1].colour == chat::line_colour(own), "the lines' colours");
    lines = chat::page_lines(log, {false, false, false});
    check(lines.size() == 4 && lines[0].text == "kim: hello" && lines[2].text == "Notice: Restart at 18:00.",
          "Global off and system lines off leave those out; no time");
    check(chat::find_line(log, 4) && chat::find_line(log, 4)->sender == 9 && !chat::find_line(log, 99) && !chat::find_line(log, 0),
          "a line by its seq");
    check(chat::block_command("Kim") == "/block kim" && chat::parse(chat::block_command("Kim"), {}, {}).channel == w::ChatSendChannel::command,
          "Block is a command line");
    check(std::size(chat::kReportReasons) == 5 && chat::kReportReasons[0].reason == w::ReportReason::chat &&
              std::string(chat::kReportReasons[0].name) == "Offensive chat" && std::string(chat::reason_word(w::ReportReason::chat)) == "chat",
          "Report: Offensive chat first, reason 5");
    for (const auto& r : chat::kReportReasons) check(chat::drawable(std::string(r.name)), "a reason's name is drawable");
    // The channel buttons: the place, Instance in one, the whisper partner.
    chat::Context context;
    check(chat::channels(context).size() == 1, "at home with nobody whispered: the lobby only");
    context.home = false;
    context.in_instance = true;
    context.whisper_partner = "Ann";
    const auto list = chat::channels(context);
    check(list.size() == 3 && list[1].channel == chat::Channel::instance && list[2] == chat::Current{chat::Channel::whisper, "ann"},
          "in an instance with a partner: three buttons");
    // The on-screen keyboard: only drawable keys, the moves, typing, Shift, the pages, the limit, Send.
    chat::Keys keys;
    for (int page = 0; page < 3; ++page) {
        for (int shift = 0; shift < 2; ++shift) {
            int count = 0;
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < chat::Keys::kColumns; ++c)
                    if (const char32_t k = keys.key(r, c)) {
                        check(chat::drawable(k), "every key is a chat character (page " + std::to_string(page) + ")");
                        ++count;
                    }
            check(count >= 39, "a page has its keys");
            keys.toggle_shift();
        }
        keys.next_page();
    }
    check(keys.page() == chat::Keys::Page::letters && !keys.shift(), "three pages round");
    keys.open("hi");
    check(keys.row() == 1 && keys.col() == 0 && keys.key(1, 0) == U'q' && keys.text() == "hi", "opens on q with the draft");
    keys.move(0, 1);
    keys.move(1, 0);
    check(keys.key(keys.row(), keys.col()) == U's' && !keys.press() && keys.text() == "his", "down, right, A types s");
    keys.toggle_shift();
    check(keys.label(2, 1) == "S" && keys.label(4, 0) == "abc", "Shift: capitals");
    keys.move(0, 1);
    keys.move(0, 1);
    check(keys.row() == 4 && keys.col() == 0 && keys.wide(keys.col()) == chat::Keys::Wide::shift, "down twice: the wide row's Shift");
    keys.move(1, 0);
    keys.move(1, 0);
    check(keys.wide(keys.col()) == chat::Keys::Wide::space && !keys.press() && keys.text() == "his ", "right twice: Space");
    keys.move(-1, 0);
    keys.move(-1, 0);
    keys.move(-1, 0);
    check(keys.wide(keys.col()) == chat::Keys::Wide::send && keys.press(), "left wraps to Send, A sends");
    keys.move(0, 1);
    check(keys.row() == 0, "down from the wide row: the digits");
    keys.next_page();
    keys.next_page();
    check(keys.page() == chat::Keys::Page::accents && keys.key(1, 4) == U'\u00C4' && keys.label(4, 2) == "Letters", "accents with Shift: Ä");
    keys.toggle_shift();
    check(keys.key(1, 4) == U'\u00E4' && keys.key(2, 2) == U'\u00EE', "accents: ä, î");
    keys.toggle_shift();
    check(keys.key(2, 2) == U'\u00EE', "no capital Î in the font: î stays");
    check(!keys.press_at(1, 4) && keys.text() == "his \xC3\x84", "a tap types Ä (UTF-8)");
    keys.erase();
    keys.erase();
    keys.erase();
    check(keys.text() == "hi", "Delete");
    check(!keys.type(U'{') && !keys.type(U'\u20AC') && keys.text() == "hi", "{ and the euro sign never type");
    chat::Keys small(3);
    small.open("abcdef");
    check(small.text() == "abc" && !small.type(U'x'), "the limit holds, also for the draft");
    // [chat] box=auto: as "on"; with the lower screen's Chat tab only new lines, briefly.
    check(chat::parse_box_mode("auto") == chat::BoxMode::automatic && std::string(chat::box_mode_name(chat::BoxMode::automatic)) == "auto" &&
              chat::box_shows(chat::BoxMode::automatic, whisper) && chat::box_shows(chat::BoxMode::automatic, room),
          "auto shows every line");
    chat::Log box_log;
    for (int i = 0; i < 8; ++i) box_log.add(make(C::room, "kim", "line " + std::to_string(i), 100));
    chat::BoxInput in;
    in.mode = chat::BoxMode::automatic;
    in.now = 103;
    auto view = chat::box_view(box_log, in, 46, measure);
    check(view.rows.size() == 6 && view.rows[0].alpha == 1, "auto without the Chat tab: 6 rows, 10 s");
    in.lower_chat = true;
    view = chat::box_view(box_log, in, 46, measure);
    check(view.rows.size() == chat::kBriefRows && view.rows.back().line->text == "line 7", "auto with the Chat tab: 3 rows");
    in.now = 100 + chat::kBriefSeconds + 0.6;
    view = chat::box_view(box_log, in, 46, measure);
    check(!view.visible && view.rows.empty(), "auto with the Chat tab: gone after 4 s");
    in.show_seconds = 0;
    view = chat::box_view(box_log, in, 46, measure);
    check(!view.visible, "auto with the Chat tab: brief even with \"always\"");
    in.typing = true;
    view = chat::box_view(box_log, in, 46, measure);
    check(view.visible && view.rows.size() == 8, "typing above: the whole box");
    in.mode = chat::BoxMode::on;
    in.typing = false;
    view = chat::box_view(box_log, in, 46, measure);
    check(view.rows.size() == 6 && view.visible, "on: the Chat tab changes nothing");
}

// The gestures' words: "/gesture <word>" and the single words, in any case and
// with extra spaces, ask for a gesture and change nothing else; "/gesture"
// alone lists them; a word with a text after it goes to the relay as before.
void gestures() {
    using A = chat::Action;
    using S = w::ChatSendChannel;
    const chat::Context home;
    const auto out = field();
    const chat::Current say;
    const auto played = [](const chat::Parsed& p) { return p.action == A::gesture ? p.gesture : 0; };
    int common = 0, booster = 0, staff = 0;
    for (const auto& row : dw4::game::gesture_table()) {
        if (row.staff_only) ++staff;
        else if (row.extra()) ++booster;
        else ++common;
        for (const std::string code : {row.rookie.code, row.digivolution.code}) {
            std::string upper = code;
            for (char& c : upper) c = char(c - 'a' + 'A');
            for (const std::string& line : {"/" + code, "/gesture " + code, "/" + upper, "/GESTURE " + upper, "  /" + code + "  ",
                                            "/Gesture    " + code + " "}) {
                const auto p = chat::parse(line, home, say);
                check(played(p) == int(row.id), "a gesture's word: '" + line + "'");
                check(p.system.empty() && p.text.empty() && p.target.empty() && p.label == "Command", "no line and nothing to send: '" + line + "'");
            }
        }
    }
    check(common == 12 && booster == 3 && staff == 2, "public, booster and staff commands are parsed before access is checked");
    check(played(chat::parse("/gesture Royal Salute", home, say)) == 131 &&
              played(chat::parse("/gesture Thunder Strike", home, say)) == 132,
          "staff gestures accept the labels shown on the wheel");
    check(played(chat::parse("/wave", home, say)) == 2 && played(chat::parse("/helpme", home, say)) == 8, "/wave and /helpme");
    check(played(chat::parse("/breakdance", home, say)) == 6 && played(chat::parse("/somersault", home, say)) == 6, "both words of the pair, whatever the form");
    check(played(chat::parse("/gesture Shadow Box", home, say)) == 5 && played(chat::parse("/gesture fist up", home, say)) == 7, "the name as the wheel shows it");
    // The line's channel stays, also one that is gone (a plain line would fall back).
    for (const chat::Current& c : {chat::Current{chat::Channel::whisper, "kim"}, chat::Current{chat::Channel::instance, {}}, chat::Current{chat::Channel::party, {}}})
        for (const char* line : {"/wave", "/gesture wave", "/gesture", "/gesture nope"})
            check(chat::parse(line, home, c).current == c, std::string("the channel stays: ") + line);
    check(played(chat::parse("/dance", out, say)) == 3, "in a field too (whether it may play there is the game's to say)");
    // The list, an unknown word, characters the chat cannot draw.
    auto p = chat::parse("/gesture", home, say);
    check(p.action == A::local && p.system == "Gestures: " + dw4::game::gesture_codes() && p.label == "Command", "/gesture lists them: " + p.system);
    check(p.system.starts_with("Gestures: victory, wave, dance, ") && p.system.find("breakdance, somersault") != std::string::npos &&
              chat::drawable(std::string_view(p.system)),
          "the list's words, all drawable");
    check(chat::parse("  /GESTURE   ", home, say).system == p.system, "in any case, with spaces");
    const auto unknown = [&](const char* line, const std::string& word) {
        const auto r = chat::parse(line, home, say);
        check(r.action == A::local && r.gesture == 0 && r.system == "No gesture called \"" + word + "\". Type /gesture for the list.",
              std::string("unknown: ") + line + " -> " + r.system);
        check(chat::drawable(std::string_view(r.system)), "the answer is drawable");
    };
    unknown("/gesture jump", "jump");
    unknown("/gesture wave hello", "wave hello");
    unknown("/gesture 2", "2"); // (a word, no id)
    unknown("/gesture 128", "128");
    unknown("/gesture ju\xE2\x82\xACmp#", "jump");
    unknown("/gesture jump\xC3", "jump"); // (a cut sequence: its ASCII characters)
    check(chat::parse("/gesture \xE2\x82\xAC", home, say).system == chat::kCharacters, "nothing left to name");
    // A word with a text after it, and what only starts like one, is the relay's as before.
    for (const char* line : {"/wave hello", "/wav", "/waves", "/gestures", "/gestures wave", "/dance kim"}) {
        const auto r = chat::parse(line, home, say);
        check(r.action == A::send && r.channel == S::command && r.text == line && r.gesture == 0, std::string("to the relay: ") + line);
    }
    check(chat::parse("wave", home, say).channel == S::say && chat::parse("wave", home, say).action == A::send, "without the slash it is a line");
    p = chat::parse("/help", home, say);
    check(p.action == A::send && p.channel == S::command && p.text == "/help" && p.gesture == 0, "/help still goes out");
    check(chat::drawable(std::string_view(chat::kGestureHelp)), "the line after /help is drawable");
    // No word is a prefix, a command of the server or of its staff.
    for (const char* taken : {"l", "s", "i", "p", "w", "r", "g", "global", "tell", "notice", "help", "gesture",
                              "invite", "follow", "join", "goto", "leave", "block", "unblock", "report", "mute", "unmute", "warn",
                              "giveitem", "setbits", "setlevel", "setxdata", "givecard", "unlockform", "heal", "dropitem", "onehit", "god", "tp",
                              "who", "players", "info", "remove", "kick", "ban", "gmlog"})
        check(!dw4::game::find_gesture(taken) && played(chat::parse(std::string("/") + taken, home, say)) == 0, std::string("not a gesture: /") + taken);
    // The label while typing, and Tab: no name in "/gesture ".
    check(chat::label_of("/gesture", home, say) == "Command" && chat::label_of("/gesture wa", out, say) == "Command" &&
              chat::label_of("/wave", home, {chat::Channel::whisper, "kim"}) == "Command",
          "the label of a gesture's line");
    const std::vector<std::string> names{"Kim", "Wanda"};
    chat::TabState st;
    for (const char* line : {"/gesture ", "/gesture wa", "/GESTURE k", "/gesture", "/wa"}) {
        const auto r = chat::tab(line, names, home, {chat::Channel::whisper, "kim"}, st);
        check(r.line == line && r.current == chat::Current{chat::Channel::whisper, "kim"}, std::string("Tab does nothing in: ") + line);
    }
}

int main(int argc, char** argv) {
    try {
        if (argc < 2) throw std::runtime_error("usage: dw4_chat_tests <data/online/chat_charset.txt>");
        charset(argv[1]);
        {
            chat::Line l;
            l.sender_name = "lee";
            l.channel = w::ChatChannel::room;
            l.text = "hello";
            l.style = 0x53;
            std::size_t name = 0;
            auto text = chat::box_text(l, false, &name);
            check(name == 5 && text[3] == look::symbol_cell(l.style) && text[4] == look::mode_cell, "one cell each for Star and R");
            check(chat::name_colour(l) == 0x60C0A8FFu && chat::name_colour(l, false) == chat::line_colour(l), "chosen ink and display switch");
            chat::Log page;
            page.add(l);
            const auto with = chat::page_lines(page, {true, true, false});
            check(with.size() == 1 && with[0].rich == text && with[0].name_chars == name && with[0].sender_colour == 0x60C0A8FFu,
                  "chat page shares the overlay's style");
            const auto without = chat::page_lines(page, {true, true, false, true, false});
            check(without.size() == 1 && without[0].rich == text && !without[0].sender_colour, "name colours off keeps the marks");
            chat::Log cards;
            l.sender = 9;
            l.flags = w::Chat::friend_;
            cards.add(l);
            l.flags = w::Chat::party | w::Chat::staff;
            cards.add(l);
            l.flags = w::Chat::staff;
            cards.add(l);
            const auto open = chat::page_lines(cards, {true, true, false});
            check(open.size() == 3 && open[0].card && look::name_ink(open[0].style) == 0x6EB4FFFFu &&
                      look::name_ink(open[1].style) == 0x7DE67DFFu && look::name_ink(open[2].style) == 0xFFD24BFFu &&
                      look::marks(open[0].style) == 2, "chat card maps friend, party and staff to the list colours");
            check(open[1].sender_colour == 0xFFD24BFFu, "the chat line itself keeps staff first");
            const auto hidden = chat::page_lines(cards, {true, true, false, false, false});
            check(hidden.size() == 3 && !hidden[0].sender_colour && !look::symbol(hidden[0].style) &&
                      (hidden[0].style & look::randomizer) && look::name_ink(hidden[0].style) == 0x6EB4FFFFu,
                  "the chat colour switch and hidden decorations leave the card's relation and mode visible");
            check(chat::name_colour(l) == 0xFFD24BFFu, "the staff colour wins over a chosen ink");
            text = chat::box_text(l, false, &name, false);
            check(name == 4 && text[3] == look::mode_cell, "the mode mark survives the display switch");
            l.flags = w::Chat::own;
            text = chat::box_text(l, false, &name, false);
            check(name == 5 && text[3] == look::symbol_cell(l.style), "own look stays visible");
            constexpr auto decorated = 0x53u;
            const auto offline = look::member_style(decorated, false, true, 1, false);
            check(!look::symbol(offline) && !look::floor(offline) && (offline & look::randomizer) &&
                  look::name_ink(offline) == look::name_ink(look::member_style(0, false, true, 1)),
                  "a disconnected row keeps its mode and relationship but no previous decoration");
            check(look::symbol(look::member_style(decorated, false, true, 1, true)) == 1, "the connected row displays the look again");
            check(!look::symbol(0x43Eu) && !look::symbol(0x83Eu) && !look::marks(look::self_flags) &&
                  !look::floor(0x10D2u) && look::visible(0x10D2u, true, true) == 0x12,
                  "unknown symbols, colours and floors never alias known ones");
            check(look::label(0x40FEu) == "Crown, Solar" && look::label(0x7C01u) == "Wings, Arc" &&
                  look::label(look::self_flags) == "No look", "extended looks and an unadorned account");
            std::u32string used;
            for (unsigned mark = 1; mark <= 4; ++mark) {
                for (unsigned tint = 1; tint <= 8; ++tint) {
                    const auto style = ((mark & 3) << 1) | ((tint & 7) << 3) | ((mark >> 2) << 10) | ((tint >> 3) << 11);
                    const auto c = look::symbol_cell(style);
                    const auto badge = look::badge(c);
                    check(look::cell(c) && c != look::mode_cell && !chat::emote_at(c) && used.find(c) == used.npos &&
                          badge.symbol == int(mark) && badge.ink == look::inks[tint], "every badge has its own drawable text cell");
                    used += c;
                }
            }
            l.flags = w::Chat::party;
            l.style = 0x7C01u;
            text = chat::box_text(l, false, &name);
            check(name == 5 && look::badge(text[3]).symbol == 4 && text[4] == look::mode_cell &&
                  chat::name_colour(l) == 0x7DE67DFFu, "Wings with R on a green party name");
            l.flags = w::Chat::staff;
            check(chat::name_colour(l) == 0xFFD24BFFu && look::name_ink(look::member_style(l.style, false, true, 4)) == 0xFFD24BFFu,
                  "a member's staff colour wins over Arc in chat and on the card");
            check(look::marked(l.style, "lee", " (here)") == U"lee" + std::u32string{look::symbol_cell(l.style), look::mode_cell} + U" (here)",
                  "member rows keep both marks before the suffix");
            l.style = 0;
            l.text = w::encode_utf8(used);
            text = chat::box_text(l, false, nullptr);
            check(std::none_of(text.begin(), text.end(), look::cell), "a message cannot inject any badge");
        }
        utf8();
        cleaning();
        parser();
        tabs();
        ring();
        texts();
        input_line();
        wrapping();
        emotes();
        box();
        notices();
        global();
        pad_page();
        gestures();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
