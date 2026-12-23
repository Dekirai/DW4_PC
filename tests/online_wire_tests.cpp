// DW4R2 on the wire: the 6-byte quantized pads, every message's layout
// round trip, golden bytes shared with the relay's C# tests (one layout:
// server/DW4Online/tests/DW4Online.Tests/WireGoldenTests.cs), the handshake
// lines, framing with partial reads and the 1 MiB limit, chunked state
// transfers; the +-0.1 % pacing of sealed instances; the local leave combo;
// the input latency statistics, the link quality and the rotated online log
// of round 62.
#include "online/leave_combo.hpp"
#include "online/net_log.hpp"
#include "online/net_stats.hpp"
#include "online/pacing.hpp"
#include "online/pad_wire.hpp"
#include "online/wire.hpp"
#include "online/prompt_wire.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace dw4::game::online;
namespace w = dw4::game::online::wire;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
template <class F> bool throws(F&& f) {
    try {
        f();
    } catch (const w::WireError&) {
        return true;
    }
    return false;
}

void pads() {
    // Every button mask of the GameCube pad fits in 16 bits.
    for (const auto mask : {dw4::pad_button::start, dw4::pad_button::up, dw4::pad_button::right, dw4::pad_button::down,
                            dw4::pad_button::left, dw4::pad_button::z, dw4::pad_button::l, dw4::pad_button::r, dw4::pad_button::y,
                            dw4::pad_button::x, dw4::pad_button::a, dw4::pad_button::b})
        check(mask < 0x10000u, "button masks fit in 16 bits");
    check(quantize_axis(0.0f) == 0 && quantize_axis(1.0f) == 74 && quantize_axis(-1.0f) == -74, "axis ends");
    check(quantize_axis(72.0f / 74.0f) == 72, "the full main stick of host_pad_sample is step 72");
    check(quantize_axis(59.0f / 74.0f) == 59, "the full C-stick is step 59");
    check(quantize_axis(2.0f) == 74 && quantize_axis(-7.0f) == -74 && quantize_axis(NAN) == 0, "clamped, NaN neutral");
    check(quantize_axis(0.5f / 74.0f) == 1 && quantize_axis(0.49f / 74.0f) == 0, "round to the nearest step");
    // Every step k/74 survives the round trip exactly: the values a GameCube stick can give.
    for (int k = -74; k <= 74; ++k) check(quantize_axis(float(k) / 74.0f) == k, "k/74 is step k");
    for (int k = -60; k <= 60; ++k) {
        const auto stick = dw4::gamecube_stick(std::int8_t(k), std::int8_t(-k));
        const auto sample = online_pad({true, stick, {}, 0});
        check(sample.left.x == stick.x && sample.left.y == stick.y, "original stick values pass unchanged");
    }
    dw4::PadSample sample{true, {0.3f, -0.71f}, {-0.2f, 0.05f}, dw4::pad_button::a | dw4::pad_button::start | 0x10000u};
    const auto wire_pad = quantize_pad(sample);
    check(wire_pad.buttons == (dw4::pad_button::a | dw4::pad_button::start), "bits above 16 are dropped");
    std::uint8_t bytes[kWirePadBytes];
    write_pad(bytes, wire_pad);
    check(read_pad(bytes) == wire_pad, "6-byte round trip");
    check(kWirePadBytes == 6 && bytes[0] == 0x08 && bytes[1] == 0x40 && bytes[2] == std::uint8_t(std::int8_t(22)), "byte layout");
    const auto executed = dequantize_pad(wire_pad, true);
    check(executed.left.x == 22.0f / 74.0f && executed.left.y == -53.0f / 74.0f, "executed as k / 74");
    check(online_pad(executed).left.x == executed.left.x, "quantizing is idempotent");
    const auto absent = dequantize_pad(wire_pad, false);
    check(!absent.connected && absent.buttons == 0 && absent.left.x == 0, "an absent slot plays the neutral pad");
}

w::TickBody tick_with_events() {
    w::TickBody t;
    t.present = 0b1011;
    t.pads[0] = {0x4000, 10, -20, 0, 0};
    t.pads[1] = {0x0008, -74, 74, 3, -3};
    t.pads[3] = {0, 0, 0, 59, 0};
    w::Event join{w::EventKind::join, 2, 5, {1, 2, 3, 4}};
    join.spawn = 1; // (protocol 55: next to slot 1's player)
    w::Event leave{w::EventKind::leave, 1};
    w::Event intent{w::EventKind::intent, 3};
    intent.intent_kind = 2;
    intent.argument = -77;
    w::Event lead{w::EventKind::lead_from};
    lead.tick = 123456;
    w::Event delay{w::EventKind::delay, 0};
    delay.delay = 4;
    t.events = {join, leave, intent, lead, delay};
    return t;
}

std::string hex(const std::vector<std::uint8_t>& bytes) {
    std::string out;
    for (const auto b : bytes) {
        out += "0123456789abcdef"[b >> 4];
        out += "0123456789abcdef"[b & 15];
    }
    return out;
}

// An event that uses every field of the rates, and its 24 bytes.
constexpr dw4::engine::BonusRates kFestival{.exp = 200, .bits = 150, .drop = 300, .xdata = 200, .color = {2000, 600, 100, 10}, .mods = 2000,
                                            .mods_min = 2, .party = 50, .boss = 3, .flags = 7};
constexpr std::string_view kFestivalBytes = "c80096002c01c800d007580264000a000000d00702320307";

// Round I1a (protocol 49, docs/SEAMLESS.md 19.18; the layouts and golden
// bytes of DW4_PC-wt/i1a-contract.md, held by the relay's
// WireGoldenTests.World_messages_equal_the_clients too).
// Round I1b: the arrival prompt (prompt_wire.hpp). The relay's PromptTests.Prompt_messages_have_the_agreed_bytes holds the same bytes.
void prompt_messages() {
    check(hex(w::encode(w::Plan{7, w::PlanPurpose::gate, "stag0201", 0, 5, 1})) == "0700" "01" "08" "7374616730323031" "00" "0500000000000000" "01",
          "golden PLAN");
    check(hex(w::encode(w::PromptChoice{3, 0, 0, w::ChoiceKind::join, 9, w::Visibility::public_, 0, 0xFF})) ==
              "0300" "00000000" "00000000" "01" "09000000" "00" "00" "ff",
          "golden CHOICE");
    w::Options o;
    o.plan = 3;
    o.stage = "stag0201";
    o.visibility = w::Visibility::friends;
    o.preselected = 0;
    o.rtt = 38;
    w::OptionRow row;
    row.wid = 9;
    row.host = 5;
    row.host_name = "kim";
    row.relation = w::OptionRow::friend_host;
    row.friends_inside = 1;
    row.host_stage = "dng205b1";
    row.players = 2;
    row.taken = 2;
    row.story_label = "Chapter 4, Hard";
    row.difficulty = 1;
    row.settings = w::OptionRow::randomizer;
    row.ping = 41;
    row.members.push_back({"kim", 23, 4});
    o.rows.push_back(row);
    const auto bytes = w::encode(o);
    check(hex(bytes) == "0300" "00000000" "00000000" "08" "7374616730323031" "00" "01" "00" "2600" "00" "00" "01"
                        "09000000" "05000000" "03" "6b696d" "02" "01" "08" "646e673230356231" "02" "00" "02" "00" "00"
                        "0f" "436861707465722034" "2c2048617264" "00" "01" "01" "00" "ff" "2900" "01" "03" "6b696d" "1700" "04" "00",
          "golden OPTIONS " + hex(bytes));
    const auto back = w::decode_options(bytes);
    check(back.rows.size() == 1 && back.rows[0] == row && back.preselected == 0 && back.visibility == w::Visibility::friends && back.rtt == 38,
          "OPTIONS round trip");
    const auto plan = w::decode_plan(w::encode(w::Plan{9, w::PlanPurpose::return_mat, "dng205b2", 2, 77, 1}));
    check(plan.plan == 9 && plan.purpose == w::PlanPurpose::return_mat && plan.stage == "dng205b2" && plan.point == 2 && plan.context == 77,
          "PLAN round trip");
    const auto choice = w::decode_choice(w::encode(w::PromptChoice{0, 4, 5, w::ChoiceKind::back, 0, w::Visibility::private_, 0, 3}));
    check(choice.inst == 4 && choice.visit == 5 && choice.choice == w::ChoiceKind::back && choice.visibility == w::Visibility::private_ &&
              choice.back_point == 3,
          "CHOICE round trip");
    // Malformed: a preselection past the rows, a row count above eight, a plan id 0, an unknown choice.
    auto bad = [](auto f) {
        try {
            f();
        } catch (const w::WireError&) {
            return true;
        }
        return false;
    };
    w::Options past = o;
    past.preselected = 1;
    check(bad([&] { (void)w::decode_options(w::encode(past)); }), "OPTIONS preselection past the rows refused");
    auto many = bytes;
    many[26] = 9; // (the row count: after plan 2, inst 4, visit 4, stage 9, flags, visibility, preselected, rtt 2, notice, name 1)
    check(bad([&] { (void)w::decode_options(many); }), "OPTIONS damaged refused");
    check(bad([&] { (void)w::decode_plan(w::encode(w::Plan{0, w::PlanPurpose::gate, "stag0201", 0, 5, 1})); }), "PLAN id 0 refused");
    auto wrong = w::encode(w::PromptChoice{});
    wrong[10] = 9;
    check(bad([&] { (void)w::decode_choice(wrong); }), "CHOICE kind 9 refused");
    check(w::choosable(w::RowState::loading) && !w::choosable(w::RowState::story_not_here) && !w::choosable(w::RowState::full), "choosable states");
}

// Round 026's JT2 (protocol 55, the join design 1.4): JOIN's spawn byte, the
// OPTIONS row's travel byte, CHOICE 4 travel. The relay's
// WireGoldenTests.Join_spawn_is_on_the_wire and
// PromptTests.Travel_bytes_are_on_the_wire hold the same bytes.
void travel_messages() {
    // JOIN: slot | entrance point | spawn | carry; the walk-in's spawn is 0xFF.
    w::TickBody walk_in;
    walk_in.events.push_back(w::Event{w::EventKind::join, 1, 3, {7}});
    w::Writer ww;
    w::write_tick(ww, walk_in);
    check(hex(ww.out) == "00" "01" "01" "0400" "01" "03" "ff" "07", "golden tick record with a walk-in JOIN " + hex(ww.out));
    w::Reader wr{ww.out};
    const auto walk_back = w::read_tick(wr);
    check(walk_back == walk_in && walk_back.events[0].spawn == w::kSpawnEntrance && walk_back.events[0].carry == std::vector<std::uint8_t>{7},
          "walk-in JOIN round trip");
    {
        auto admin = walk_in;
        admin.events[0].equip_any = true;
        w::Writer writer;
        w::write_tick(writer, admin);
        check(hex(writer.out) == "00010104008103ff07", "relay-approved JOIN sets only bit 7 of the slot");
        w::Reader reader{writer.out};
        check(w::read_tick(reader) == admin, "JOIN seat, spawn and carry survive an equipment grant");
    }
    for (const std::uint8_t spawn : {0, 1, 2, 3, 0x80, 0x81, 0x82, 0x83}) {
        auto t = walk_in;
        t.events[0].spawn = spawn;
        w::Writer sw;
        w::write_tick(sw, t);
        check(sw.out[7] == spawn, "the spawn byte follows the entrance point");
        w::Reader sr{sw.out};
        check(w::read_tick(sr).events[0].spawn == spawn, "spawn " + std::to_string(spawn) + " round trip");
    }
    auto four = walk_in;
    four.events[0].spawn = 4;
    check(throws([&] { w::Writer x; w::write_tick(x, four); }), "a spawn of 4 is not written");
    auto damaged = ww.out;
    damaged[7] = 0x84;
    check(throws([&] { w::Reader x{damaged}; (void)w::read_tick(x); }), "a fifth staff spawn slot is refused");
    damaged[7] = 0xFE;
    check(throws([&] { w::Reader x{damaged}; (void)w::read_tick(x); }), "a spawn of 0xFE is refused");
    // A 0.2.5 JOIN (protocol 54: slot | point | carry) does not read as 55:
    // its first carry byte would be the spawn. The handshake's protocol check
    // keeps a 54 client off the relay (kOnlineProtocol, WorldProtocol.Version).
    const std::vector<std::uint8_t> old_join{0x00, 0x01, 0x01, 0x05, 0x00, 0x01, 0x03, 0x40, 0x41, 0x42};
    check(throws([&] { w::Reader x{old_join}; (void)w::read_tick(x); }), "a protocol 54 JOIN (carry 40 41 42) is refused");
    // The carry limit: the JOIN event's u16 length holds slot, point, spawn and the carry.
    check(w::kMaxCarry == 65532, "the carry limit is 65,532 bytes");
    w::TickBody full;
    full.events.push_back(w::Event{w::EventKind::join, 0, 0, std::vector<std::uint8_t>(w::kMaxCarry, 5)});
    w::Writer fw;
    w::write_tick(fw, full);
    check(fw.out[3] == 0xFF && fw.out[4] == 0xFF, "a full carry makes a 65,535-byte JOIN");
    full.events[0].carry.push_back(5);
    check(throws([&] { w::Writer x; w::write_tick(x, full); }), "a carry above the limit is not written");
    check(!throws([&] { (void)w::encode(w::Barrier{7, 2, 500, "dng101b1", 1, 1, 1, 0, std::vector<std::uint8_t>(w::kMaxCarry)}); }) &&
              throws([&] { (void)w::encode(w::Barrier{7, 2, 500, "dng101b1", 1, 1, 1, 0, std::vector<std::uint8_t>(w::kMaxCarry + 1)}); }),
          "BARRIER takes a carry up to the limit");

    // OPTIONS: the row's trailing travel byte.
    w::Options o;
    o.plan = 0;
    o.inst = 4;
    o.visit = 5;
    o.stage = "stag0201";
    o.preselected = 0;
    w::OptionRow row;
    row.wid = 9;
    row.host = 5;
    row.host_name = "kim";
    row.host_stage = "dng205b1";
    row.players = 1;
    row.state = w::RowState::story_not_here;
    row.travel = w::TravelState::busy;
    o.rows.push_back(row);
    const auto bytes = w::encode(o);
    check(hex(bytes) == "0000" "04000000" "05000000" "08" "7374616730323031" "00" "00" "00" "0000" "00" "00" "01"
                        "09000000" "05000000" "03" "6b696d" "00" "00" "08" "646e673230356231" "01" "00" "00" "00" "00"
                        "00" "00" "00" "00" "07" "ff" "0000" "00" "03",
          "golden OPTIONS with travel " + hex(bytes));
    check(w::decode_options(bytes).rows[0] == row, "OPTIONS travel round trip");
    for (int k = 0; k <= 6; ++k) {
        auto t = bytes;
        t.back() = std::uint8_t(k);
        check(w::decode_options(t).rows[0].travel == w::TravelState(k), "travel " + std::to_string(k) + " reads");
    }
    auto seven = bytes;
    seven.back() = 7;
    check(throws([&] { (void)w::decode_options(seven); }), "travel 7 is refused");
    auto cut = bytes;
    cut.pop_back();
    check(throws([&] { (void)w::decode_options(cut); }), "a row without its travel byte (protocol 54) is refused");
    check(w::travel_choosable(w::TravelState::now) && w::travel_choosable(w::TravelState::boss_fight) &&
              w::travel_choosable(w::TravelState::reconnecting) && w::travel_choosable(w::TravelState::busy) &&
              !w::travel_choosable(w::TravelState::other_quest) && !w::travel_choosable(w::TravelState::too_long) &&
              !w::travel_choosable(w::TravelState::hub),
          "travel 0-3 choosable, 4-6 not");

    // CHOICE 4: travel to the row's host (the layout of every CHOICE).
    const w::PromptChoice travel{0, 4, 5, w::ChoiceKind::travel, 9, w::Visibility::public_, 0, 0xFF};
    check(hex(w::encode(travel)) == "0000" "04000000" "05000000" "04" "09000000" "00" "00" "ff", "golden CHOICE travel");
    const auto choice = w::decode_choice(w::encode(travel));
    check(choice.choice == w::ChoiceKind::travel && choice.wid == 9 && choice.inst == 4 && choice.visit == 5, "CHOICE travel round trip");
}

std::vector<std::uint8_t> unhex(std::string_view text) {
    std::vector<std::uint8_t> out;
    for (std::size_t i = 0; i + 1 < text.size(); i += 2) out.push_back(std::uint8_t(std::stoi(std::string(text.substr(i, 2)), nullptr, 16)));
    return out;
}

// Release 0.2.6's chat (protocol 55): CHAT_SEND, CHAT and CHAT_RESULT. The
// bytes are the relay's WireGoldenTests.Chat_messages_have_the_pinned_layout
// (the server lane's ChatMessages.cs), case for case.
void chat_messages() {
    using S = w::ChatSendChannel;
    using C = w::ChatChannel;
    using R = w::ChatResultCode;
    // CHAT_SEND: req, channel, target (whisper only), text as u16 length + UTF-8 ("ä" is c3 a4).
    check(hex(w::encode(w::ChatSend{0x0A0B0C0D, S::whisper, "kim", "hi \xC3\xA4"})) == "0d0c0b0a" "03" "036b696d" "0500" "686920c3a4",
          "golden CHAT_SEND whisper");
    check(hex(w::encode(w::ChatSend{7, S::say, "", "Hello"})) == "07000000" "00" "00" "0500" "48656c6c6f", "golden CHAT_SEND say");
    check(w::decode_chat_send(unhex("09000000" "05" "00" "0500" "2f68656c70")) == w::ChatSend{9, S::command, "", "/help"}, "CHAT_SEND /help decodes");
    // CHAT: channel, flags, sender member, sender name, other name, text.
    check(hex(w::encode(w::Chat{C::room, w::Chat::staff | w::Chat::friend_, 9, "lee", "", "Hi"})) == "01" "03" "09000000" "036c6565" "00" "0200" "4869",
          "golden CHAT room");
    check(hex(w::encode(w::Chat{C::whisper_to, w::Chat::own, 5, "kim", "lee", "\xC3\x9F"})) ==
              "05" "08" "05000000" "036b696d" "036c6565" "0200" "c39f",
          "golden CHAT whisper echo");
    check(hex(w::encode(w::Chat{C::notice, 0, 0, "", "", "Off"})) == "07" "00" "00000000" "00" "00" "0300" "4f6666", "golden CHAT notice");
    const w::Chat whisper{C::whisper_from, w::Chat::friend_, 5, "kim", "", "Gr\xC3\xBC\xC3\x9F" "e"};
    check(w::decode_chat(w::encode(whisper)) == whisper, "CHAT round trip");
    // CHAT_RESULT: req, result, seconds, name.
    check(hex(w::encode(w::ChatResult{0x0A0B0C0D, R::not_available, 0, "kim"})) == "0d0c0b0a" "05" "00000000" "036b696d",
          "golden CHAT_RESULT not available");
    check(hex(w::encode(w::ChatResult{7, R::muted, 2520, ""})) == "07000000" "01" "d8090000" "00", "golden CHAT_RESULT muted");
    check(w::decode_chat_result(unhex("07000000" "00" "00000000" "00")) == w::ChatResult{7, R::done, 0, ""}, "CHAT_RESULT done decodes");
    // Malformed: an unknown channel, a target outside a whisper, a broken UTF-8 sequence, a text over 800 bytes, trailing bytes.
    // Addendum G (the Global channel): CHAT_SEND channel 6, CHAT channel 9.
    check(hex(w::encode(w::ChatSend{0x0A0B0C0D, S::global, "", "Hi all"})) == "0d0c0b0a" "06" "00" "0600" "486920616c6c", "golden CHAT_SEND global");
    check(w::decode_chat_send(unhex("07000000" "06" "00" "0200" "4869")) == w::ChatSend{7, S::global, "", "Hi"}, "CHAT_SEND global decodes");
    check(hex(w::encode(w::Chat{C::global, w::Chat::friend_, 9, "lee", "", "Hi"})) == "09" "02" "09000000" "036c6565" "00" "0200" "4869",
          "golden CHAT global");
    check(throws([] { (void)w::decode_chat_send(unhex("07000000" "06" "036b696d" "0100" "41")); }), "a global line with a target is refused");
    check(throws([] { (void)w::decode_chat_send(unhex("07000000" "07" "00" "0000")); }), "CHAT_SEND channel 7 is refused");
    check(throws([] { (void)w::decode_chat_send(unhex("07000000" "00" "036b696d" "0100" "41")); }), "a target outside a whisper is refused");
    check(throws([] { (void)w::decode_chat_send(unhex("07000000" "00" "00" "0100" "c3")); }), "a broken UTF-8 sequence is refused");
    {
        w::Writer long_text;
        long_text.u32(7);
        long_text.u8(0);
        long_text.u8(0);
        long_text.u16(801);
        long_text.out.insert(long_text.out.end(), 801, std::uint8_t('a'));
        check(throws([&] { (void)w::decode_chat_send(long_text.out); }), "a text over 800 bytes is refused");
        check(throws([] { (void)w::encode(w::ChatSend{7, S::say, "", std::string(801, 'a')}); }), "and never written");
        auto ok = long_text.out;
        ok[6] = 0x20, ok[7] = 0x03; // (800 bytes)
        ok.pop_back();
        check(w::decode_chat_send(ok).text.size() == 800, "a text of 800 bytes passes");
    }
    check(throws([] { (void)w::decode_chat_send(unhex("07000000" "00" "00" "0100" "41" "00")); }), "trailing bytes are refused");
    check(w::decode_chat(unhex("09" "00" "00000000" "00" "00" "0000")).channel == C::global, "CHAT channel 9 is Global");
    check(throws([] { (void)w::decode_chat(unhex("0a" "00" "00000000" "00" "00" "0000")); }), "CHAT channel 10 is refused");
    // The client's own checks before writing; the names are printable ASCII.
    check(throws([] { (void)w::encode(w::ChatSend{7, S::say, "kim", "hi"}); }), "a target outside a whisper is never written");
    check(throws([] { (void)w::encode(w::ChatSend{7, S::whisper, std::string(21, 'k'), "hi"}); }), "a target over 20 is never written");
    check(throws([] { (void)w::encode(w::ChatSend{7, S::say, "", "\xC3"}); }), "broken UTF-8 is never written");
    check(throws([] { (void)w::encode(w::ChatSend{7, S(7), "", "hi"}); }), "an unknown send channel is never written");
    check(throws([] { (void)w::decode_chat(unhex("00" "00" "00000000" "02" "6b09" "00" "0000")); }), "a name with a control character is refused");
    check(throws([] { (void)w::decode_chat_send(unhex("07000000" "03" "15" "616161616161616161616161616161616161616161" "0000")); }),
          "a whisper target over 20 is refused");
    // A result code of a later server passes as it came (the session shows "Not sent.").
    check(std::uint8_t(w::decode_chat_result(unhex("07000000" "2a" "00000000" "00")).result) == 42, "a later result code passes");
    // The type numbers (026_PLAN.md 5).
    check(std::uint8_t(w::Type::chat_send) == 0x1F && std::uint8_t(w::Type::chat) == 0x9D && std::uint8_t(w::Type::chat_result) == 0x9E,
          "CHAT_SEND 0x1F, CHAT 0x9D, CHAT_RESULT 0x9E");
}

// Release 0.2.6's small party (protocol 55): PARTY_OP and PARTY_STATE. The
// bytes are the server's (WireGoldenTests.Party_messages_have_the_pinned_layout),
// taken as they are, the refused forms too.
void party_messages() {
    using K = w::PartyOpKind;
    // PARTY_OP: op, argument (member id, invite id or 0), name (invite by name only).
    check(hex(w::encode(w::PartyOp{K::invite, 0, "kim"})) == "01" "00000000" "036b696d", "golden PARTY_OP invite by name");
    check(hex(w::encode(w::PartyOp{K::invite, 9, ""})) == "01" "09000000" "00", "golden PARTY_OP invite from the card");
    check(hex(w::encode(w::PartyOp{K::accept, 0x0102, ""})) == "02" "02010000" "00", "golden PARTY_OP accept");
    check(hex(w::encode(w::PartyOp{K::decline, 0x0102, ""})) == "03" "02010000" "00", "golden PARTY_OP decline");
    check(hex(w::encode(w::PartyOp{K::leave, 0, ""})) == "04" "00000000" "00", "golden PARTY_OP leave");
    check(hex(w::encode(w::PartyOp{K::promote, 5, ""})) == "05" "05000000" "00", "golden PARTY_OP promote");
    check(hex(w::encode(w::PartyOp{K::remove, 5, ""})) == "06" "05000000" "00", "golden PARTY_OP remove");
    check(w::decode_party_op(unhex("01" "00000000" "036b696d")) == w::PartyOp{K::invite, 0, "kim"}, "PARTY_OP decodes");
    for (const char* bad : {"00" "00000000" "00", "07" "00000000" "00", "08" "01000000" "00", "08" "00000000" "00",
                            "0d" "01000000" "00", "07" "07000000" "036b696d", "09" "00000000" "00", "0a" "02010000" "036b696d",
                            "0b" "01000000" "00", "0b" "00000000" "036b696d", "0c" "00000000" "00", "01" "09000000" "036b696d", "01" "00000000" "00",
                            "04" "01000000" "00", "04" "00000000" "036b696d", "02" "00000000" "00", "05" "05000000" "036b696d",
                            "06" "00000000" "00", "04" "00000000" "00" "00"})
        check(throws([&] { (void)w::decode_party_op(unhex(bad)); }), std::string("PARTY_OP refused: ") + bad);
    check(throws([] { (void)w::decode_party_op(unhex("01" "00000000" "15" + std::string(42, '6'))); }), "PARTY_OP: a name over 20 is refused");
    // The client never writes a form the relay refuses.
    check(throws([] { (void)w::encode(w::PartyOp{K::invite, 9, "kim"}); }) && throws([] { (void)w::encode(w::PartyOp{K::accept, 0, ""}); }) &&
              throws([] { (void)w::encode(w::PartyOp{K::leave, 1, ""}); }) && throws([] { (void)w::encode(w::PartyOp{K(8), 1, ""}); }) &&
              throws([] { (void)w::encode(w::PartyOp{K::follow_yes, 0, ""}); }) && throws([] { (void)w::encode(w::PartyOp{K::follow_join, 9, "kim"}); }),
          "PARTY_OP: refused forms are not written");
    // PARTY_STATE: party, count, rows (member, name, stage, wid, level, hp, hp max, flags), the open invite.
    using R = w::PartyRow;
    const w::PartyState two{3, {{5, "kim", "stag0101", 7, 12, 300, 450, R::leader | R::connected | R::you}, {9, "lee", "", 0, 0, 0, 0, 0}}, 0, 0, "", 0, 0};
    const std::string two_hex = "03000000" "02"
                                "05000000" "036b696d" "08" "7374616730313031" "07000000" "0c00" "2c01" "c201" "07"
                                "09000000" "036c6565" "00" "00000000" "0000" "0000" "0000" "00"
                                "00000000" "00000000" "00" "00" "00";
    check(hex(w::encode(two)) == two_hex, "golden PARTY_STATE of two");
    check(w::decode_party_state(unhex(two_hex)) == two, "PARTY_STATE of two decodes");
    const w::PartyState invite{0, {}, 11, 5, "kim", 2, 60};
    check(hex(w::encode(invite)) == "00000000" "00" "0b000000" "05000000" "036b696d" "02" "3c", "golden PARTY_STATE with an invite");
    check(w::decode_party_state(w::encode(invite)) == invite, "PARTY_STATE with an invite decodes");
    check(hex(w::encode(w::PartyState{})) == "00000000" "00" "00000000" "00000000" "00" "00" "00", "golden empty PARTY_STATE");
    for (const char* bad : {"00000000" "01" "09000000" "036c6565" "00" "00000000" "0000" "0000" "0000" "00" "00000000" "00000000" "00" "00" "00",
                            "03000000" "00" "00000000" "00000000" "00" "00" "00", "03000000" "05" "00000000",
                            "03000000" "01" "09000000" "036c6565" "00" "00000000" "0000" "0000" "0000" "08" "00000000" "00000000" "00" "00" "00",
                            "00000000" "00" "00000000" "00000000" "00" "00" "3c", "00000000" "00" "00000000" "00000000" "00" "00" "00" "00"})
        check(throws([&] { (void)w::decode_party_state(unhex(bad)); }), std::string("PARTY_STATE refused: ") + bad);
    check(std::uint8_t(w::Type::party_op) == 0x1D && std::uint8_t(w::Type::party_state) == 0x9A &&
              std::string(w::type_name(w::Type::party_state)) == "PARTY_STATE",
          "PARTY_OP 0x1D, PARTY_STATE 0x9A");
}

// Protocol 58's party follow: PARTY_OP 7 and 9-12, FOLLOW 0xA0 and
// BARRIER_WAIT's flag 2. The bytes are the contract with the relay
// (FollowTests.cs), taken as they are.
void follow_messages() {
    using K = w::PartyOpKind;
    using O = w::FollowOp;
    check(hex(w::encode(w::PartyOp{K::follow_yes, 7, ""})) == "07" "07000000" "00", "golden PARTY_OP follow_yes");
    check(hex(w::encode(w::PartyOp{K::follow_no, 7, ""})) == "09" "07000000" "00", "golden PARTY_OP follow_no");
    check(hex(w::encode(w::PartyOp{K::follow_join, 258, ""})) == "0a" "02010000" "00", "golden PARTY_OP follow_join a member");
    check(hex(w::encode(w::PartyOp{K::follow_join, 0, "kim"})) == "0a" "00000000" "036b696d", "golden PARTY_OP follow_join a name");
    check(hex(w::encode(w::PartyOp{K::follow_join, 0, ""})) == "0a" "00000000" "00", "golden PARTY_OP follow_join the leader");
    check(hex(w::encode(w::PartyOp{K::follow_cancel, 0, ""})) == "0b" "00000000" "00", "golden PARTY_OP follow_cancel");
    check(hex(w::encode(w::PartyOp{K::follow_moved, 9, ""})) == "0c" "09000000" "00", "golden PARTY_OP follow_moved");
    for (const auto& op : {w::PartyOp{K::follow_yes, 7, ""}, w::PartyOp{K::follow_join, 258, ""}, w::PartyOp{K::follow_join, 0, "kim"},
                           w::PartyOp{K::follow_join, 0, ""}, w::PartyOp{K::follow_cancel, 0, ""}, w::PartyOp{K::follow_moved, 9, ""}})
        check(w::decode_party_op(w::encode(op)) == op, "the follow ops decode");
    const w::Follow offer{O::offer, 7, 258, 0, 0, 0, w::FollowReason::none, 20, "kim", "stag0201"};
    const std::string offer_hex = "01" "07000000" "02010000" "00000000" "00000000" "00" "00" "1400" "036b696d" "08" "7374616730323031";
    check(hex(w::encode(offer)) == offer_hex && w::decode_follow(unhex(offer_hex)) == offer, "golden FOLLOW OFFER");
    const w::Follow depart{O::depart, 9, 0, 16, 3, 0, w::FollowReason::none, 0, "", ""};
    const std::string depart_hex = "05" "09000000" "00000000" "10000000" "03000000" "00" "00" "0000" "00" "00";
    check(hex(w::encode(depart)) == depart_hex && w::decode_follow(unhex(depart_hex)) == depart, "golden FOLLOW DEPART");
    const w::Follow knock{O::knock, 0, 258, 16, 3, 1, w::FollowReason::none, 0, "kim", ""};
    const std::string knock_hex = "06" "00000000" "02010000" "10000000" "03000000" "01" "00" "0000" "036b696d" "00";
    check(hex(w::encode(knock)) == knock_hex && w::decode_follow(unhex(knock_hex)) == knock, "golden FOLLOW KNOCK");
    // A later relay's op, state and reason decode (the session drops or generalizes them); a cut or long frame does not.
    const auto later = w::decode_follow(unhex("63" "07000000" "02010000" "00000000" "00000000" "2a" "63" "1400" "036b696d" "00"));
    check(std::uint8_t(later.op) == 99 && later.state == 42 && std::uint8_t(later.reason) == 99, "an unknown FOLLOW op decodes");
    check(throws([&] { (void)w::decode_follow(unhex(depart_hex + "00")); }) &&
              throws([&] { (void)w::decode_follow(unhex(depart_hex.substr(0, depart_hex.size() - 2))); }) &&
              throws([] { (void)w::decode_follow(unhex("01" "07000000" "02010000" "00000000" "00000000" "00" "00" "1400" "00" "11" +
                                                       std::string(34, '6'))); }),
          "FOLLOW: a long, a short frame and a stage over 16 are refused");
    check(std::uint8_t(w::Type::follow) == 0xA0 && std::string(w::type_name(w::Type::follow)) == "FOLLOW", "FOLLOW 0xA0");
    const auto wait = w::decode_barrier_wait(w::encode(w::BarrierWait{5, w::WaitReason::not_joinable, 30, {"kim"}, w::BarrierWait::target_menu}));
    check(wait.flags == 2 && wait.names.size() == 1, "BARRIER_WAIT's flag 2: the target's START menu");
}

void world_messages() {
    w::Settings settings{1, 1, 0, 1, 4242, 1, 1, 2};
    {
        w::Writer wr;
        w::write_settings(wr, settings);
        check(hex(wr.out) == "0101000192100000010102", "golden settings");
        w::Writer d;
        w::write_settings(d, w::Settings{});
        check(hex(d.out) == "0000010100000000000000", "golden default settings");
        w::Reader r{wr.out};
        check(w::read_settings(r) == settings, "settings round trip");
        auto bad = wr.out;
        bad[0] = 3;
        check(throws([&] { w::Reader rb{bad}; (void)w::read_settings(rb); }), "a difficulty above 2 is refused");
    }
    {
        w::Story s;
        s.inst = 7;
        s.visit = 2;
        s.revision = 12;
        s.delta.phase = 3;
        s.delta.flags = {19, 392};
        s.delta.folder = {1};
        s.delta.counters = {{7, 4, 2, 1}};
        s.owner = 5;
        s.box = 1;
        check(hex(w::encode(s)) == "07000000" "02000000" "0c000000" "03" "0200" "1300" "8801" "01" "01" "01" "07" "04000000" "02000000" "01000000"
                                   "05000000" "01",
              "golden STORY");
        const auto back = w::decode_story(w::encode(s));
        check(back.owner == 5 && back.box == 1 && back.delta == s.delta, "STORY round trip with the owner key");
    }
    {
        w::StoryAck a{13, {}, w::StoryAck::answer, {}};
        a.refused = {{dw4::engine::StoryRefused::Kind::flag, 23, dw4::engine::StoryRefusal::not_story}, {dw4::engine::StoryRefused::Kind::phase, 5, dw4::engine::StoryRefusal::phase_jump}};
        a.owner = 5;
        a.box = 1;
        check(hex(w::encode(a)) == "0d000000" "00000000" "01" "0200" "01" "1700" "07" "00" "0500" "04" "05000000" "01", "golden STORY_ACK");
        check(w::decode_story_ack(w::encode(a)).owner == 5, "STORY_ACK round trip");
        check(std::uint8_t(dw4::engine::StoryRefusal::owner) == 12, "refusal owner is 12");
    }
    {
        w::BarrierOk ok;
        ok.inst = 7;
        ok.visit = 3;
        ok.decision = w::Decision::co_arrive;
        ok.new_inst = 8;
        ok.new_visit = 1;
        ok.stage = "stag0101";
        ok.point = 2;
        ok.own_slot = 1;
        ok.slot_map = {-1, -1, -1, -1};
        ok.mode = w::Mode::sealed;
        ok.delay = 3;
        check(hex(w::encode(ok)) == "07000000" "03000000" "04" "08000000" "01000000" "08" "7374616730313031" "02" "01" "ffffffff" "02" "03" "00"
                                    "00000000" "00000000" "00" "00"
                                    "00000000" "00000000" "00" "00" "0000010100000000000000" "0000000000000000" "00000000" "01" "00" "00" "00"
                                    "00000000ff00",
              "golden BARRIER_OK (home world part)");
        ok.wid = 7;
        ok.host = 5;
        ok.visibility = w::Visibility::private_;
        ok.arrival = w::Arrival::guest_new;
        ok.settings = settings;
        ok.settings_hash = 0x0102030405060708ull;
        ok.owner = 5;
        ok.box = 1;
        ok.story_mode = w::StoryMode::replace;
        ok.redirect_stage = "stagml11";
        ok.redirect_point = 3;
        ok.guest_level = {33, 30, 0, 1};
        const auto bytes = hex(w::encode(ok));
        const std::string tail = "07000000" "05000000" "02" "04" "0101000192100000010102" "0807060504030201" "05000000" "01" "01" "08" "737461676d6c3131" "03"
                                 "2100" "1e00" "00" "01";
        check(bytes.size() > tail.size() && bytes.substr(bytes.size() - tail.size()) == tail, "golden BARRIER_OK world part");
        ok.co_arrivals = {{1, 0x01020304u, {}}};
        const auto back = w::decode_barrier_ok(w::encode(ok));
        check(back.wid == 7 && back.host == 5 && back.visibility == w::Visibility::private_ && back.arrival == w::Arrival::guest_new &&
                  back.settings == settings && back.settings_hash == ok.settings_hash && back.owner == 5 && back.story_mode == w::StoryMode::replace &&
                  back.redirect_stage == "stagml11" && back.redirect_point == 3 && back.guest_level == ok.guest_level &&
                  back.co_arrivals == ok.co_arrivals,
              "BARRIER_OK world round trip");
        check(hex(w::encode(ok)).find("01" "04030201" "00000000") != std::string::npos, "golden co-arrival row with a u32 member");
        ok.equip_any = 0b1010;
        const auto granted = w::decode_barrier_ok(w::encode(ok));
        check(granted.equip_any == 0b1010 && granted.own_slot == ok.own_slot, "BARRIER_OK keeps seat and equipment mask separate");
    }
    {
        w::InstanceInfo info;
        info.wid = 7;
        info.host = 5;
        info.visibility = w::Visibility::friends;
        info.settings = settings;
        info.area = "dry_land";
        // (Release 0.2.6, protocol 55: each row ends in its slot in the receiver's stage group, 0xFF none; the same bytes are in
        // WireGoldenTests.cs.)
        info.members = {{5, "stag0201", 23, 9}, {9, "dng204b1", 12, 17, 2}};
        info.taken = 2;
        info.role = w::Role::guest;
        check(info.members[0].slot == w::InstanceMember::no_slot, "an INSTANCE_INFO row names no slot by default");
        check(hex(w::encode(info)) == "07000000" "05000000" "01" "0101000192100000010102" "08" "6472795f6c616e64" "00" "02" "05000000" "08"
                                      "7374616730323031" "1700" "09" "ff" "09000000" "08" "646e673230346231" "0c00" "11" "02" "02" "00" "00"
                                      "0000" "01",
              "golden INSTANCE_INFO");
        const auto back = w::decode_instance_info(w::encode(info));
        check(back.members == info.members && back.area == "dry_land" && back.role == w::Role::guest && back.taken == 2, "INSTANCE_INFO round trip");
        // (Release 0.3.0, protocol 59, the AFK mark: row flag 32 away; the layout stays. The same bytes are in WireGoldenTests.cs.)
        auto away = info;
        away.members[1].flags |= w::InstanceMember::away;
        check(hex(w::encode(away)) == "07000000" "05000000" "01" "0101000192100000010102" "08" "6472795f6c616e64" "00" "02" "05000000" "08"
                                      "7374616730323031" "1700" "09" "ff" "09000000" "08" "646e673230346231" "0c00" "31" "02" "02" "00" "00"
                                      "0000" "01",
              "golden INSTANCE_INFO away");
        check(w::decode_instance_info(w::encode(away)).members == away.members, "INSTANCE_INFO away round trip");
        auto bad = info;
        bad.members[1].slot = 4;
        bool refused = false;
        try {
            (void)w::decode_instance_info(w::encode(bad));
        } catch (const w::WireError&) {
            refused = true;
        }
        check(refused, "an INSTANCE_INFO row's slot beyond the four and not 0xFF is refused");
        check(hex(w::encode(w::InstanceInfo{})) == "00000000" "00000000" "00" "0000010100000000000000" "00" "00" "00" "00" "00" "00" "0000" "00",
              "golden INSTANCE_INFO home");
    }
    check(hex(w::encode(w::WorldNotice{w::NoticeKind::ended, 5, "kim", 1, ""})) == "08" "05000000" "03" "6b696d" "01000000" "00", "golden WORLD_NOTICE");
    check(hex(w::encode(w::MemberInfo{9, "lee", 12, 9})) == "09000000" "03" "6c6565" "0c00" "09", "golden MEMBER_INFO");
    check(hex(w::encode(w::InstanceOp{w::InstanceOpKind::visibility, 2})) == "01" "02000000", "golden INSTANCE_OP");
    check(throws([&] { (void)w::encode(w::InstanceOp{w::InstanceOpKind::visibility, 3}); }), "a visibility above 2 is refused");
    // Round I1b, moderation (i1b-contract.md 16:25; the relay's WireGoldenTests hold the same bytes): INSTANCE_OP remove,
    // REPORT and its answer WORLD_NOTICE 14.
    check(hex(w::encode(w::InstanceOp{w::InstanceOpKind::remove, 9})) == "02" "09000000", "golden INSTANCE_OP remove");
    check(hex(w::encode(w::Report{9, w::ReportReason::cheating, 7})) == "09000000" "02" "07000000", "golden REPORT");
    {
        const auto back = w::decode_report(w::encode(w::Report{9, w::ReportReason::other, 0}));
        check(back.member == 9 && back.reason == w::ReportReason::other && back.wid == 0, "REPORT round trip");
        // (Protocol 55: reason 5 offensive chat, the chat design 4.1.)
        check(w::decode_report(w::encode(w::Report{9, w::ReportReason::chat, 0})).reason == w::ReportReason::chat, "REPORT reason 5 chat");
        check(hex(w::encode(w::Report{9, w::ReportReason::chat, 0})) == "09000000" "05" "00000000", "golden REPORT chat");
        check(throws([&] { (void)w::encode(w::Report{9, w::ReportReason(6), 0}); }), "a report reason above 5 is refused");
        check(throws([&] { (void)w::decode_report(std::vector<std::uint8_t>{9, 0, 0, 0, 6, 0, 0, 0, 0}); }), "report reason 6 is refused");
        check(throws([&] { (void)w::decode_report(std::vector<std::uint8_t>{9, 0, 0, 0, 0, 0, 0, 0, 0}); }), "report reason 0 is refused");
    }
    check(hex(w::encode(w::WorldNotice{w::NoticeKind::report, 9, "lee", std::uint32_t(w::ReportResult::limit), ""})) ==
              "0e" "09000000" "03" "6c6565" "01000000" "00",
          "golden WORLD_NOTICE report");
    check(hex(w::encode(w::JoinReq{7, 2, 1, 3, w::JoinKind::home})) == "07000000" "02000000" "01" "03" "02", "golden JOIN_REQ home");
    check(hex(w::encode(w::JoinReq{7, 2, 1, 3})) == "07000000" "02000000" "01" "03" "01", "golden JOIN_REQ join");
    {
        w::JoinReq go{7, 2, 1, 3, w::JoinKind::go, "dng204b1", 0};
        const auto back = w::decode_join_req(w::encode(go));
        check(back.kind == w::JoinKind::go && back.stage == "dng204b1", "JOIN_REQ go round trip");
    }
    {
        w::TickBody t;
        w::Event home{w::EventKind::home};
        home.mask = 0b0101;
        home.reason = std::uint8_t(w::HomeReason::ended);
        t.events = {home};
        w::Writer tw;
        w::write_tick(tw, t);
        check(hex(tw.out) == "00" "01" "06" "0200" "05" "02", "golden tick record with HOME");
        w::Reader r{tw.out};
        const auto back = w::read_tick(r);
        check(back.events.size() == 1 && back.events[0].kind == w::EventKind::home && back.events[0].mask == 5 && back.events[0].reason == 2,
              "HOME round trip");
        w::TickBody g;
        w::Event go{w::EventKind::go, 2, 1};
        go.stage = "dng204b1";
        g.events = {go};
        w::Writer gw;
        w::write_tick(gw, g);
        w::Reader gr{gw.out};
        const auto gb = w::read_tick(gr);
        check(gb.events.size() == 1 && gb.events[0].stage == "dng204b1" && gb.events[0].slot == 2, "GO round trip");
    }
    check(hex(w::encode(w::Intent{7, 2, w::IntentKind::leave, 0})) == "07000000" "02000000" "03" "00000000", "golden INTENT leave");
    check(w::decode_intent(w::encode(w::Intent{7, 2, w::IntentKind::leave, 0})).kind == w::IntentKind::leave, "INTENT leave round trip");
    {
        w::Presence p{9, "stagml11", 1, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6};
        p.relation = 8;
        const auto bytes = hex(w::encode(p, true));
        check(bytes.rfind("09000000" "08" "08" "737461676d6c3131", 0) == 0, "golden PRESENCE out (u32 member, relation)");
        check(w::decode_presence(w::encode(p, true), true) == p, "PRESENCE out round trip");
        p.version = w::kPresenceVersion;
        check(w::decode_presence2(w::encode_presence2(p, true), true) == p, "PRESENCE2 out round trip");
    }
    check(hex(w::encode(w::Resume{1, 2, 3, 4, "stag0101"})) == "01000000" "02000000" "03" "04000000" "08" "7374616730313031", "golden RESUME");
    check(w::decode_resume(w::encode(w::Resume{1, 2, 3, 4, "stag0101"})).stage == "stag0101", "RESUME round trip");
    check(std::uint8_t(w::Type::instance_op) == 0x1B && std::uint8_t(w::Type::instance_info) == 0x95 && std::uint8_t(w::Type::world_notice) == 0x96 &&
              std::uint8_t(w::Type::member_info) == 0x97,
          "protocol 49's numbers");
    check(std::uint8_t(w::CloseReason::account) == 9, "CLOSE account is 9");
}

// Round I1b's go along (docs/SEAMLESS.md 19.18, 19.30; DW4_PC-wt/i1b-contract.md
// "go 2026-11-07 16:15"; the relay's WireGoldenTests.Go_along_messages_equal_the_clients
// holds the same bytes).
void go_messages() {
    check(std::uint8_t(w::Type::offer) == 0x9B, "OFFER is 0x9B");
    // HEADING with the exit port's asked mask appended.
    check(hex(w::encode(w::Heading{7, "stag0201", 0, 0x10ull, 0b0100})) == "07000000" "08" "7374616730323031" "00" "1000000000000000" "04",
          "golden HEADING with asked");
    check(w::decode_heading(w::encode(w::Heading{7, "stag0201", 0, 0x10ull, 0b0100})).asked == 0b0100, "HEADING asked round trip");
    check(throws([&] { (void)w::decode_heading(w::encode(w::Heading{7, "stag0201", 0, 0x10ull, 0})) /* fine */; }) == false, "HEADING asked 0");
    {
        auto bad = w::encode(w::Heading{7, "stag0201", 0, 0x10ull, 0});
        bad.back() = 0x10;
        check(throws([&] { (void)w::decode_heading(bad); }), "HEADING asked above slot 3 is refused");
        bad.pop_back();
        check(throws([&] { (void)w::decode_heading(bad); }), "HEADING without asked is refused (protocol 49)");
    }
    // STATE flag 16, no living member.
    check(hex(w::encode(w::State{7, 3, 61, w::state_flag::no_living | w::state_flag::membership_safe, 5, w::NotJoinable::scene})) ==
              "07000000" "03000000" "3d000000" "12" "0500000000000000" "02",
          "golden STATE with no living member");
    check(w::decode_state(w::encode(w::State{7, 3, 61, 16, 5, w::NotJoinable::none})).flags == 16, "STATE flag 16 decodes");
    // INTENT 4 go along (the offer id) and its withdraw (0).
    check(hex(w::encode(w::Intent{7, 2, w::IntentKind::go_along, 3})) == "07000000" "02000000" "04" "03000000", "golden INTENT go along");
    check(hex(w::encode(w::Intent{7, 2, w::IntentKind::go_along, 0})) == "07000000" "02000000" "04" "00000000", "golden INTENT withdraw");
    // JOIN_REQ kind go with stage and point.
    {
        w::JoinReq req{7, 2, 1, 3, w::JoinKind::go, "dng204b1", 0};
        check(hex(w::encode(req)) == "07000000" "02000000" "01" "03" "03" "08" "646e673230346231" "00", "golden JOIN_REQ go");
        const auto back = w::decode_join_req(w::encode(req));
        check(back.kind == w::JoinKind::go && back.stage == "dng204b1" && back.point == 0 && back.slot == 1, "JOIN_REQ go round trip");
    }
    // Round I1b's scenario hooks: the TEST event (slot | hook | argument) and
    // INTENT kind test (WireGoldenTests.cs holds the same bytes).
    {
        w::TickBody t;
        w::Event test;
        test.kind = w::EventKind::test;
        test.slot = 2;
        test.hook = std::uint8_t(w::TestHook::busy);
        test.argument = 600;
        t.events.push_back(test);
        w::Writer tw;
        w::write_tick(tw, t);
        check(hex(tw.out) == "00" "01" "f0" "0600" "02" "02" "58020000", "golden tick record with TEST " + hex(tw.out));
        w::Reader tr{tw.out};
        check(w::read_tick(tr) == t, "TEST round trip");
        check(hex(w::encode(w::Intent{7, 2, w::IntentKind::test, 2 | (600 << 8)})) == "07000000" "02000000" "7f" "02580200", "golden INTENT test");
        check(w::decode_intent(w::encode(w::Intent{7, 2, w::IntentKind::test, 1})).kind == w::IntentKind::test, "INTENT test decodes");
    }
    {
        w::TickBody t;
        w::Event e;
        e.kind = w::EventKind::bonus;
        // The relay's BonusRelayTests hold the same bytes, case for case.
        const auto bytes = [&](const dw4::engine::BonusRates& rates) {
            e.bonus = rates;
            t.events = {e};
            w::Writer tw;
            w::write_tick(tw, t);
            w::Reader tr{tw.out};
            check(w::read_tick(tr) == t, "BONUS round trip");
            return tw.out;
        };
        const auto golden = bytes(kFestival);
        check(hex(golden) == "0001091800" + std::string(kFestivalBytes), "BONUS tick matches the relay " + hex(golden));
        check(hex(bytes({.color = {1250}, .flags = 5})) == "0001091800" "6400640064006400e2040000000000000000000000000005", "a blue chance as in protocol 58");
        check(hex(bytes({})) == "0001091800" "6400640064006400" "00000000000000000000000000000000", "BONUS reset");
        // Each field in turn out of its range, or without what belongs to it.
        const auto refused = [&](std::size_t at, std::initializer_list<std::uint8_t> value) {
            auto broken = golden;
            std::copy(value.begin(), value.end(), broken.begin() + std::ptrdiff_t(5 + at));
            return throws([&] { w::Reader bad{broken}; (void)w::read_tick(bad); });
        };
        check(!refused(0, {200, 0}), "the unchanged bytes read");
        for (const std::size_t rate : {0, 2, 4, 6}) check(refused(rate, {99, 0}) && refused(rate, {0xe9, 3}), "a rate outside 100 to 1000 is refused");
        for (const std::size_t color : {8, 10, 12, 14, 16}) check(refused(color, {0x10, 0x27}), "colours above 100 % in all are refused");
        check(refused(8, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}), "a flag for weapons without a colour is refused");
        check(refused(18, {0x11, 0x27}) && refused(18, {0, 0}) && refused(20, {0}) && refused(20, {6}), "Mods and their minimum belong together");
        check(refused(21, {101}) && refused(22, {6}), "party and boss above their limits are refused");
        check(refused(23, {8}) && refused(23, {4}) && refused(23, {0}), "a colour needs weapons or armour, and no unknown flag");
        // 57 and 58 had 8 bytes; one byte less or more is another version too.
        for (const std::size_t length : {8, 23, 25}) {
            auto other = golden;
            other.resize(5 + length);
            other[3] = std::uint8_t(length);
            check(throws([&] { w::Reader bad{other}; (void)w::read_tick(bad); }), "BONUS of another length is refused");
        }
        t.events.front().bonus.drop = 1001;
        check(throws([&] { w::Writer x; w::write_tick(x, t); }), "invalid BONUS rate is never sent");
    }
    // Protocol 59, the level sync: LEVEL_CAP (10): cap u16 | grade u16 | exempt slot u8 | flags u8. The relay's
    // WireGoldenTests "Guest_level" holds the same bytes, case for case.
    {
        using dw4::engine::GuestLevel;
        const auto record = [](const GuestLevel& level) {
            w::Event e;
            e.kind = w::EventKind::level_cap;
            e.guest_level = level;
            w::TickBody t;
            t.events = {e};
            w::Writer tw;
            w::write_tick(tw, t);
            w::Reader tr{tw.out};
            check(w::read_tick(tr) == t, "LEVEL_CAP round trip");
            return tw.out;
        };
        const auto golden = record({33, 30, 0, 1});
        check(golden.size() == 5 + w::kGuestLevelBytes && hex(golden) == "00010a0600" "2100" "1e00" "00" "01", "golden LEVEL_CAP " + hex(golden));
        check(hex(record({999, 999, GuestLevel::no_slot, 0})) == "00010a0600" "e703" "e703" "ff" "00", "the highest cap, the host elsewhere");
        check(hex(record({})) == "00010a0600" "0000" "0000" "ff" "00", "LEVEL_CAP none");
        const auto refused = [&](std::size_t at, std::initializer_list<std::uint8_t> value) {
            auto broken = golden;
            std::copy(value.begin(), value.end(), broken.begin() + std::ptrdiff_t(5 + at));
            return throws([&] { w::Reader bad{broken}; (void)w::read_tick(bad); });
        };
        check(!refused(0, {0x21, 0}), "the unchanged bytes read");
        check(refused(0, {0xe8, 3}) && refused(0, {0x1d, 0}), "a cap above 999 or below its grade is refused");
        check(refused(2, {0, 0}) && refused(2, {0x22, 0}), "a grade of 0 or above the cap is refused");
        check(refused(4, {4}) && refused(4, {0xfe}) && !refused(4, {3}) && !refused(4, {0xff}), "the exempt slot is 0 to 3 or 0xFF");
        check(refused(5, {2}) && refused(5, {0x81}) && !refused(5, {0}), "an unknown flag is refused");
        // One form of "none": no grade, slot or flag without a cap.
        check(!refused(0, {0, 0, 0, 0, 0xff, 0}) && refused(0, {0, 0, 1, 0, 0xff, 0}) && refused(0, {0, 0, 0, 0, 0, 0}) &&
                  refused(0, {0, 0, 0, 0, 0xff, 1}), "none has one form");
        for (const std::size_t length : {5, 7}) {
            auto other = golden;
            other.resize(5 + length);
            other[3] = std::uint8_t(length);
            check(throws([&] { w::Reader bad{other}; (void)w::read_tick(bad); }), "LEVEL_CAP of another length is refused");
        }
        w::TickBody t;
        t.events.emplace_back().kind = w::EventKind::level_cap;
        t.events.front().guest_level = {30, 33, 0, 0};
        check(throws([&] { w::Writer x; w::write_tick(x, t); }), "an invalid cap is never sent");
        check(GuestLevel{33, 30, 0, 1}.exempting(2) == GuestLevel{33, 30, 2, 1} && GuestLevel{}.exempting(2) == GuestLevel{},
              "another exempt slot; none stays none");
    }
    // Release 0.2.6, the GM tools: the STAFF tick event (8): op id u32 | slot u8 | op u8 | a..d i32, 22 bytes.
    {
        w::TickBody t;
        w::Event staff;
        staff.kind = w::EventKind::staff;
        staff.staff_id = 0x01020304;
        staff.slot = 2;
        staff.staff_op = 1;
        staff.staff_args = {0, 10, 1000, -1};
        t.events.push_back(staff);
        w::Writer tw;
        w::write_tick(tw, t);
        check(hex(tw.out) == "00" "01" "08" "1600" "04030201" "02" "01" "00000000" "0a000000" "e8030000" "ffffffff",
              "golden tick record with STAFF " + hex(tw.out));
        w::Reader tr{tw.out};
        check(w::read_tick(tr) == t, "STAFF round trip");
        auto shorter = tw.out;
        shorter[3] = 21; // (the length says 21, the payload is one byte short)
        shorter.pop_back();
        check(throws([&] {
                  w::Reader r{shorter};
                  (void)w::read_tick(r);
              }),
              "a STAFF event of 21 bytes is refused");
        auto high = tw.out;
        high[9] = 4;
        check(throws([&] {
                  w::Reader r{high};
                  (void)w::read_tick(r);
              }),
              "a STAFF event for slot 4 is refused");
    }
    // GM4: STAFF_OP (inst | visit | the STAFF event's 22 bytes), STAFF_DONE (op id | result | where | value) and JOIN_REQ kind 4,
    // the bytes of the server's StaffDeliveryTests.The_STAFF_event_STAFF_OP_and_STAFF_DONE_have_the_engines_bytes and
    // StaffSoloTests.
    {
        const w::StaffOpMsg op{7, 2, 0x01020304, 2, 1, {0, 10, 1000, -1}};
        const auto bytes = w::encode(op);
        check(hex(bytes) == "07000000" "02000000" "04030201" "02" "01" "00000000" "0a000000" "e8030000" "ffffffff", "golden STAFF_OP " + hex(bytes));
        check(w::decode_staff_op(bytes) == op, "STAFF_OP round trip");
        check(throws([&] { (void)w::decode_staff_op(std::span(bytes).first(29)); }), "a STAFF_OP of 29 bytes is refused");
        auto longer = bytes;
        longer.push_back(0);
        check(throws([&] { (void)w::decode_staff_op(longer); }), "a STAFF_OP of 31 bytes is refused");
        auto high = bytes;
        high[12] = 4;
        check(throws([&] { (void)w::decode_staff_op(high); }), "a STAFF_OP for slot 4 is refused");
        const w::StaffDoneMsg done{5, 1, 2, 0x1234};
        const auto done_bytes = w::encode(done);
        check(hex(done_bytes) == "05000000" "01" "02" "34120000", "golden STAFF_DONE " + hex(done_bytes));
        check(w::decode_staff_done(done_bytes) == done, "STAFF_DONE round trip");
        check(done_bytes.size() == 10, "STAFF_DONE is 10 bytes");
        check(throws([&] { (void)w::decode_staff_done(std::span(done_bytes).first(9)); }), "a STAFF_DONE of 9 bytes is refused");
        auto done_longer = done_bytes;
        done_longer.push_back(0);
        check(throws([&] { (void)w::decode_staff_done(done_longer); }), "a STAFF_DONE of 11 bytes is refused");
        check(hex(w::encode(w::JoinReq{1, 2, 1, 3, w::JoinKind::staff})) == "01000000" "02000000" "01" "03" "04", "golden JOIN_REQ staff");
        check(w::decode_join_req(w::encode(w::JoinReq{1, 2, 1, 3, w::JoinKind::staff})).kind == w::JoinKind::staff, "JOIN_REQ staff decodes");
        auto kind5 = w::encode(w::JoinReq{1, 2, 1, 3, w::JoinKind::staff});
        kind5.back() = 5;
        check(throws([&] { (void)w::decode_join_req(kind5); }), "JOIN_REQ kind 5 is refused");
    }
    // The GO tick event: slot | point | stage.
    {
        w::TickBody t;
        w::Event go;
        go.kind = w::EventKind::go;
        go.slot = 1;
        go.point = 2;
        go.stage = "dng204b1";
        t.events.push_back(go);
        w::Writer tw;
        w::write_tick(tw, t);
        check(hex(tw.out) == "00" "01" "07" "0b00" "01" "02" "08" "646e673230346231", "golden tick record with GO " + hex(tw.out));
        w::Reader tr{tw.out};
        check(w::read_tick(tr) == t, "GO round trip");
    }
    // OFFER: open with the notice (two entrants), the close.
    {
        w::Offer open{3, w::OfferOp::open, w::Offer::notice | w::Offer::late, {5, 9}, "dng204b1", 20, w::OfferClose::none};
        check(hex(w::encode(open)) == "0300" "01" "03" "02" "05000000" "09000000" "08" "646e673230346231" "14" "00", "golden OFFER open");
        check(w::decode_offer(w::encode(open)) == open, "OFFER round trip");
        w::Offer closed{3, w::OfferOp::closed, 0, {5}, "dng204b2", 20, w::OfferClose::left};
        check(hex(w::encode(closed)) == "0300" "03" "00" "01" "05000000" "08" "646e673230346232" "14" "01", "golden OFFER closed");
        auto bytes = w::encode(closed);
        bytes[0] = 0;
        bytes[1] = 0;
        check(throws([&] { (void)w::decode_offer(bytes); }), "OFFER id 0 is refused");
        bytes = w::encode(closed);
        bytes[2] = 4;
        check(throws([&] { (void)w::decode_offer(bytes); }), "OFFER op 4 is refused");
        bytes = w::encode(closed);
        bytes.back() = 5;
        check(throws([&] { (void)w::decode_offer(bytes); }), "OFFER close reason 5 is refused");
        w::Offer five{3, w::OfferOp::open, 0, {1, 2, 3, 4, 5}, "dng204b1", 20, w::OfferClose::none};
        check(throws([&] { (void)w::encode(five); }), "OFFER with five entrants is refused");
    }
    // WORLD_NOTICE go refused (kind 13) with its reason.
    {
        w::WorldNotice n{w::NoticeKind::go_refused, 5, "kim", std::uint32_t(w::GoRefused::closed), "dng204b1"};
        check(hex(w::encode(n)) == "0d" "05000000" "03" "6b696d" "01000000" "08" "646e673230346231", "golden WORLD_NOTICE go refused");
    }
}

void messages() {
    // Tick records: mask, event count, pads, events (type, u16 length, payload).
    const auto t = tick_with_events();
    w::Writer tw;
    w::write_tick(tw, t);
    check(tw.out.size() == 2 + 3 * 6 + (3 + 7) + (3 + 1) + (3 + 6) + (3 + 4) + (3 + 2), "tick record size");
    w::Reader tr{tw.out};
    check(w::read_tick(tr) == t && tr.done(), "tick round trip");
    // Client -> server.
    w::Input in{7, 2, 99, {{0x8000, 1, 2, 3, 4}, {0, 0, 0, 0, 0}}};
    auto in2 = w::decode_input(w::encode(in));
    check(in2.inst == 7 && in2.visit == 2 && in2.first == 99 && in2.pads == in.pads, "INPUT");
    check(w::encode(w::Input{7, 2, 99, {{}}}).size() == 4 + 4 + 4 + 1 + 6, "INPUT with one pad is 19 bytes");
    check(throws([&] { w::encode(w::Input{7, 2, 99, {}}); }), "INPUT needs a pad");
    check(throws([&] { w::encode(w::Input{7, 2, 99, std::vector<WirePad>(33)}); }), "INPUT carries at most 32 pads");
    w::Log log{7, 2, 100, {{1, 0, 0, 0, 0}, {2, 0, 0, 0, 0}}};
    auto log2 = w::decode_log(w::encode(log));
    check(log2.first == 100 && log2.pads.size() == 2 && log2.pads[1].buttons == 2, "LOG");
    check(throws([&] { w::encode(w::Log{7, 2, 0, std::vector<WirePad>(1201)}); }), "LOG carries at most 1200 pads");
    w::Heading heading{7, "stag0102", 3, 0xABCDull};
    auto heading2 = w::decode_heading(w::encode(heading));
    check(heading2.stage == "stag0102" && heading2.point == 3 && heading2.context == 0xABCDull, "HEADING");
    w::Barrier barrier{7, 2, 500, "dng101b1", 1, 0b11, 0b11, 0x1122334455667788ull, {9, 9}};
    auto barrier2 = w::decode_barrier(w::encode(barrier));
    check(barrier2.tick == 500 && barrier2.stage == "dng101b1" && barrier2.context == barrier.context && barrier2.carry == barrier.carry, "BARRIER");
    check(throws([&] { w::encode(w::Barrier{7, 2, 500, "bad name!", 1, 1, 1, 0, {}}); }), "a stage name is A-Z a-z 0-9 _");
    auto choice = w::decode_barrier_choice(w::encode(w::BarrierChoice{7, w::Choice::alone}));
    check(choice.choice == w::Choice::alone, "BARRIER_CHOICE");
    auto split = w::decode_split(w::encode(w::Split{7, 2, 800, 0b10, w::SplitKind::in_stage}));
    check(split.tick == 800 && split.leavers == 2 && split.kind == w::SplitKind::in_stage, "SPLIT");
    check(throws([&] { w::decode_split(w::encode(w::Split{7, 2, 800, 0, w::SplitKind::exit})); }), "SPLIT without leavers is refused");
    auto hash = w::decode_snaphash(w::encode(w::SnapHash{7, 3, 0xdeadbeefcafef00dull}));
    check(hash.hash == 0xdeadbeefcafef00dull && hash.visit == 3, "SNAPHASH");
    auto ready = w::decode_ready(w::encode(w::Ready{7, 3, 120, 42, 4100, {5, 6}}));
    check(ready.tick == 120 && ready.fingerprint == 42 && ready.rate == 4100 && ready.carry.size() == 2, "READY");
    check(w::decode_join_at(w::encode(w::JoinAt{7, 3, 333})).tick == 333, "JOIN_AT");
    check(w::decode_netfp(w::encode(w::NetFp{7, 3, 60, 77})).hash == 77, "NETFP");
    auto state = w::decode_state(w::encode(w::State{7, 3, 61, w::state_flag::joinable | w::state_flag::boss_lock, 5, w::NotJoinable::boss}));
    check(state.tick == 61 && state.flags == 5 && state.reason == w::NotJoinable::boss, "STATE");
    check(w::decode_state(w::encode(w::State{7, 3, 61, w::state_flag::load_ended | w::state_flag::boss_lock, 5, w::NotJoinable::boss})).flags == 12,
          "STATE with the load end");
    check(throws([&] { w::decode_state(w::encode(w::State{7, 3, 61, 32, 5, w::NotJoinable::none})); }), "STATE with an unknown flag is refused");
    auto intent = w::decode_intent(w::encode(w::Intent{7, 3, w::IntentKind::give_up, 0}));
    check(intent.kind == w::IntentKind::give_up, "INTENT");
    w::Presence presence{0, "stagml11", 9, 1.5f, -2.0f, 300.25f, 0.5f, 3, 12, 80, 120, 10, 30};
    check(w::decode_presence(w::encode(presence, false), false) == presence, "PRESENCE (client)");
    presence.member = 4;
    check(w::decode_presence(w::encode(presence, true), true) == presence, "PRESENCE (server)");
    presence.stage.clear();
    check(w::decode_presence(w::encode(presence, true), true).stage.empty(), "PRESENCE with an empty stage (hidden)");
    // PRESENCE2 (round 60): the version, the PRESENCE fields and the figure's.
    w::Presence ghost{0, "stagML11", 9, 1.5f, -2.0f, 300.25f, 0.5f, 3, 12, 80, 120, 10, 30};
    ghost.version = w::kPresenceVersion;
    ghost.clip = "runD";
    ghost.flags = w::Presence::loop | w::Presence::busy;
    ghost.warp = 250;
    ghost.sent_ms = 0xFFFFFFF0u;
    ghost.weapon = "w_aguclaw01";
    const auto ghost_bytes = w::encode_presence2(ghost, false);
    check(ghost_bytes.front() == 1 && w::decode_presence2(ghost_bytes, false) == ghost, "PRESENCE2 (client)");
    ghost.member = 9;
    check(w::decode_presence2(w::encode_presence2(ghost, true), true) == ghost, "PRESENCE2 (server)");
    {
        // Release 0.3.0 (protocol 59), the AFK mark: flag 4, beside busy and alone.
        auto away = ghost;
        for (const std::uint8_t flags : {std::uint8_t(ghost.flags | w::Presence::away), w::Presence::away}) {
            away.flags = flags;
            check(w::decode_presence2(w::encode_presence2(away, true), true) == away, "PRESENCE2 away");
        }
        check(w::Presence::away == 4 && w::Presence::known_flags == 7, "PRESENCE2's flags: 1 loop, 2 busy, 4 away");
    }
    check(w::encode(ghost, false).size() + 1 + 1 + 4 + 1 + 1 + 4 + 1 + 11 == ghost_bytes.size(), "PRESENCE2 is PRESENCE plus the figure's fields");
    check(w::decode_presence(w::encode(ghost, false), false).version == 0, "PRESENCE carries no version");
    ghost.clip.clear();
    ghost.weapon.clear();
    check(w::decode_presence2(w::encode_presence2(ghost, true), true) == ghost, "PRESENCE2 without a clip or weapon");
    ghost.clip = "run-D";
    check(throws([&] { w::encode_presence2(ghost, false); }), "a clip outside A-Z a-z 0-9 _ is refused");
    ghost.clip = std::string(17, 'a');
    check(throws([&] { w::encode_presence2(ghost, false); }), "a clip of 17 characters is refused");
    ghost.clip = "runD";
    {
        auto bytes = w::encode_presence2(ghost, false);
        auto zero = bytes;
        zero[0] = 0;
        check(throws([&] { w::decode_presence2(zero, false); }), "version 0 is refused");
        auto later = bytes;
        later[0] = 2;
        later.push_back(0xAB);
        later.push_back(0xCD);
        const auto read = w::decode_presence2(later, false);
        check(read.version == 2 && read.clip == "runD" && read.warp == 250, "a later version's appended bytes are skipped");
        auto extra = bytes;
        extra.push_back(0);
        check(throws([&] { w::decode_presence2(extra, false); }), "version 1 with a byte too many is refused");
        auto cut = bytes;
        cut.pop_back();
        check(throws([&] { w::decode_presence2(cut, false); }), "a cut PRESENCE2 is refused");
        auto bad = bytes;
        const std::size_t clip_at = bytes.size() - (1 + 1 + 4 + 1 + ghost.weapon.size()) - ghost.clip.size();
        bad[clip_at] = '-';
        check(throws([&] { w::decode_presence2(bad, false); }), "a received clip with a '-' is refused");
        auto nan = bytes;
        const std::size_t x_at = 1 + 1 + ghost.stage.size() + 4;
        nan[x_at] = 0;
        nan[x_at + 1] = 0;
        nan[x_at + 2] = 0xC0;
        nan[x_at + 3] = 0x7F;
        check(throws([&] { w::decode_presence2(nan, false); }), "a NaN position is refused");
    }
    auto resume = w::decode_resume(w::encode(w::Resume{7, 3, 1, 999}));
    check(resume.slot == 1 && resume.last_tick == 999, "RESUME");
    check(w::decode_rate(w::encode(std::uint32_t(4321))) == 4321, "RATE");
    check(w::decode_pong(w::encode(w::Pong{5, 123})).client_time_ms == 123, "PONG");
    check(w::decode_bye(w::encode(w::Bye{1})).reason == 1, "BYE");
    // Server -> client.
    w::Welcome welcome{3, 41, 1, 0, w::Mode::hub, "", w::kNoTick, 0, 30, 0};
    check((w::decode_welcome(w::encode(w::Welcome{3, 41, 1, 0, w::Mode::hub, "", w::kNoTick, 0, 30,
                                                  std::uint8_t(w::Welcome::resumable | w::Welcome::presence_v2)}))
               .flags & w::Welcome::presence_v2) != 0,
          "WELCOME's presence_v2 flag");
    auto welcome2 = w::decode_welcome(w::encode(welcome));
    check(welcome2.member == 3 && welcome2.inst == 41 && welcome2.mode == w::Mode::hub && welcome2.stage.empty() &&
              welcome2.last_tick == w::kNoTick && welcome2.max_catch_up == 30,
          "WELCOME");
    auto ticks = w::decode_ticks(w::encode(w::Ticks{7, 3, 10, {t, w::TickBody{}}}));
    check(ticks.first == 10 && ticks.ticks.size() == 2 && ticks.ticks[0] == t && ticks.ticks[1] == w::TickBody{}, "SEALED / LIVE");
    const auto join_req = w::decode_join_req(w::encode(w::JoinReq{7, 3, 2, 4}));
    check(join_req.slot == 2 && join_req.delay == 4, "JOIN_REQ");
    w::BarrierOk ok;
    ok.inst = 7;
    ok.visit = 3;
    ok.decision = w::Decision::new_instance;
    ok.new_inst = 8;
    ok.new_visit = 1;
    ok.stage = "dng101b1";
    ok.point = 2;
    ok.own_slot = 0;
    ok.slot_map = {0, -1, -1, 1};
    ok.mode = w::Mode::sealed;
    ok.delay = 3;
    ok.co_arrivals = {{2, 5, {1}}, {3, 6, {2, 2}}};
    ok.story_revision = 5;
    ok.story = {1, 2, 3};
    ok.notice = w::Notice::full;
    ok.names = {"kim", "lee"};
    auto ok2 = w::decode_barrier_ok(w::encode(ok));
    {
        auto active = ok;
        check(ok2.bonus == dw4::engine::BonusRates{}, "no trailer resets event rates");
        for (auto decision : {w::Decision::new_instance, w::Decision::co_arrive}) {
            active.decision = decision;
            active.bonus = {};
            const auto neutral_size = w::encode(active).size();
            active.bonus = kFestival;
            auto body = w::encode(active);
            check(body.size() == neutral_size + 24 && hex(body).ends_with(kFestivalBytes) &&
                      w::decode_barrier_ok(body).bonus == active.bonus, "fresh instance reads active event");
            body.push_back(0);
            check(throws([&] { (void)w::decode_barrier_ok(body); }), "an event trailer of 25 bytes is refused");
            body.resize(body.size() - 2);
            check(throws([&] { (void)w::decode_barrier_ok(body); }), "an event trailer of 23 bytes is refused");
            body.resize(neutral_size + 8);
            check(throws([&] { (void)w::decode_barrier_ok(body); }), "the trailer of protocol 58 is refused");
        }
        for (auto decision : {w::Decision::join, w::Decision::dissolve}) {
            active.decision = decision;
            check(throws([&] { (void)w::encode(active); }), "no event trailer for replay or dissolution");
        }
        // The level cap is always there, in front of the rates.
        check(ok2.guest_level.none(), "no level cap without one");
        for (auto decision : {w::Decision::new_instance, w::Decision::co_arrive, w::Decision::join, w::Decision::dissolve}) {
            const bool starts = decision == w::Decision::new_instance || decision == w::Decision::co_arrive;
            active.decision = decision;
            active.bonus = {};
            active.guest_level = {};
            auto body = w::encode(active);
            check(hex(body).ends_with("00000000ff00"), "every BARRIER_OK ends its world part with the level cap");
            auto capped = body;
            const std::vector<std::uint8_t> cap{0x21, 0, 0x1e, 0, 0, 1};
            std::copy(cap.begin(), cap.end(), capped.end() - std::ptrdiff_t(cap.size()));
            active.guest_level = {33, 30, 0, 1};
            if (!starts) {
                check(throws([&] { (void)w::encode(active); }), "a JOIN or DISSOLVE with a level cap is never sent");
                check(throws([&] { (void)w::decode_barrier_ok(capped); }), "a JOIN or DISSOLVE with a level cap is refused");
                continue;
            }
            check(w::encode(active) == capped && w::decode_barrier_ok(capped).guest_level == active.guest_level, "a new visit reads its level cap");
            capped[capped.size() - 2] = 4; // (the exempt slot)
            check(throws([&] { (void)w::decode_barrier_ok(capped); }), "an invalid level cap is refused here too");
            active.bonus = kFestival;
            const auto both = w::decode_barrier_ok(w::encode(active));
            check(both.guest_level == active.guest_level && both.bonus == kFestival, "a level cap and event rates together");
            body.pop_back();
            check(throws([&] { (void)w::decode_barrier_ok(body); }), "a BARRIER_OK without the level cap is refused");
        }
    }
    check(ok2.decision == w::Decision::new_instance && ok2.new_inst == 8 && ok2.stage == "dng101b1" && ok2.slot_map == ok.slot_map &&
              ok2.co_arrivals == ok.co_arrivals && ok2.story == ok.story && ok2.mode == w::Mode::sealed &&
              ok2.delay == 3 && ok2.notice == w::Notice::full && ok2.names == ok.names,
          "BARRIER_OK");
    check(ok.present() == 0b1111, "BARRIER_OK: the members are the slot map's new slots and the co-arrivals");
    ok.decision = w::Decision::dissolve;
    check(ok.present() == 0b0001, "DISSOLVE: slot 0 alone");
    auto wait = w::decode_barrier_wait(w::encode(w::BarrierWait{7, w::WaitReason::boss_lock, 12, {"kim", "lee"}, 1}));
    check(wait.reason == w::WaitReason::boss_lock && wait.seconds_left == 12 && wait.names.size() == 2 && wait.flags == 1, "BARRIER_WAIT");
    w::StateData body;
    body.purpose = w::StatePurpose::join;
    body.slot = 1;
    body.snapshot.assign(150000, 0x5A);
    body.first = 0;
    body.ticks.assign(3000, t);
    body.forks = {{800, 2, w::SplitKind::exit, 0}};
    const auto bytes = w::encode_state_body(body);
    auto chunks = w::make_chunks(7, 3, bytes);
    check(chunks.size() == (bytes.size() + w::kStateChunk - 1) / w::kStateChunk, "chunk count");
    w::ChunkAssembler assembler;
    std::optional<std::vector<std::uint8_t>> whole;
    for (const auto& c : chunks) {
        auto c2 = w::decode_chunk(w::encode(c));
        check(c2.inst == 7 && c2.visit == 3 && c2.total == bytes.size(), "STATE_DATA chunk header");
        whole = assembler.add(c2, 64u << 20);
    }
    check(whole && *whole == bytes, "chunks reassemble");
    auto body2 = w::decode_state_body(*whole);
    check(body2.purpose == w::StatePurpose::join && body2.slot == 1 && body2.snapshot == body.snapshot && body2.ticks.size() == 3000 &&
              body2.ticks[2999] == t && body2.forks == body.forks,
          "STATE_DATA body");
    check(throws([&] { w::ChunkAssembler a; a.add(chunks[1], 64u << 20); }), "a chunk out of order is refused");
    check(throws([&] { w::ChunkAssembler a; a.add(chunks[0], 1000); }), "a transfer above its limit is refused");
    auto empty_chunks = w::make_chunks(1, 1, {});
    check(empty_chunks.size() == 1 && w::ChunkAssembler{}.add(empty_chunks[0], 10).value().empty(), "an empty body is one chunk");
    world_messages();
    prompt_messages();
    travel_messages();
    chat_messages();
    party_messages();
    follow_messages();
    go_messages();
    auto ping = w::decode_ping(w::encode(w::Ping{9, 1000, -2, 3}));
    check(ping.margin_ms == -2 && ping.delay == 3, "PING");
    // NETSTAT (round 62): golden bytes shared with WireGoldenTests.cs.
    check(hex(w::encode(w::NetStat{24, 6, 3, -2, 1000, 5, 7, w::NetStat::in_stream})) == "1800" "0600" "03" "feff" "e8030000" "05000000" "07000000" "01",
          "golden NETSTAT");
    const auto netstat = w::decode_netstat(w::encode(w::NetStat{24, 6, 3, -2, 1000, 5, 7, 1}));
    check(netstat.rtt_ms == 24 && netstat.spread_ms == 6 && netstat.delay == 3 && netstat.margin_ms == -2 && netstat.sealed == 1000 &&
              netstat.filled == 5 && netstat.late == 7 && netstat.flags == 1,
          "NETSTAT round trip");
    check(std::uint8_t(w::Type::netstat) == 0x8F && std::string(w::type_name(w::Type::netstat)) == "NETSTAT", "NETSTAT type");
    // Round J (SEAMLESS.md 6.13.7): STATEHASH's golden bytes are WireGoldenTests.cs's too.
    check(hex(w::encode(w::StateHash{3, 4, 1200, 0x0123456789ABCDEFull, 17, 1})) == "03000000" "04000000" "b0040000" "efcdab8967452301" "11000000" "01",
          "golden STATEHASH");
    {
        const auto sh = w::decode_statehash(w::encode(w::StateHash{3, 4, 1200, 5, 17, 1}));
        check(sh.tick == 1200 && sh.hash == 5 && sh.load_end == 17 && sh.flags == 1, "STATEHASH round trip");
        bool refused = false;
        try {
            (void)w::decode_statehash(w::encode(w::StateHash{3, 4, 10, 5, 11, 0}));
        } catch (const w::WireError&) {
            refused = true;
        }
        check(refused, "STATEHASH: a load end beyond the tick is refused");
        w::Checkpoint c{3, 4, 1200, 9, 17, 10, 4, {1, 2, 3}};
        const auto cb = w::decode_checkpoint(w::encode(c));
        check(cb.tick == 1200 && cb.load_end == 17 && cb.total == 10 && cb.offset == 4 && cb.bytes == c.bytes, "CHECKPOINT round trip");
        const auto bad = w::decode_checkpoint_bad(w::encode(w::CheckpointBad{1, 2, 3, w::CheckpointBadReason::topology, "journal"}));
        check(bad.reason == w::CheckpointBadReason::topology && bad.section == "journal", "CHECKPOINT_BAD round trip");
        const auto ask = w::decode_checkpoint_ask(w::encode(w::CheckpointAsk{1, 2, 0, 1}));
        check(ask.inst == 1 && ask.visit == 2 && ask.flags == 1, "CHECKPOINT_ASK round trip");
        // SNAPSHOT_ASK (protocol 50, round I1b's integration, W7e): the relay's bytes (SnapshotAskTests).
        check(std::uint8_t(w::Type::snapshot_ask) == 0x9C && std::string(w::type_name(w::Type::snapshot_ask)) == "SNAPSHOT_ASK", "SNAPSHOT_ASK is 0x9C");
        check(hex(w::encode(w::SnapshotAsk{7, 3})) == "07000000" "03000000", "golden SNAPSHOT_ASK");
        check(w::decode_snapshot_ask(w::encode(w::SnapshotAsk{7, 3})) == (w::SnapshotAsk{7, 3}), "SNAPSHOT_ASK round trip");
        w::Ready ready{1, 2, 3, 4, 5, {6}};
        check(w::decode_ready(w::encode(ready)).flags == 0 && w::encode(ready).size() == 29, "READY without flags as before");
        ready.flags = w::Ready::from_checkpoint;
        check(w::decode_ready(w::encode(ready)).flags == w::Ready::from_checkpoint, "READY from a checkpoint");
        // STATE_DATA codec 2: the load ticks, the checkpoint and the ticks from T.
        w::StateData sd;
        sd.purpose = w::StatePurpose::join;
        sd.slot = 1;
        sd.snapshot = {7, 7};
        sd.load_ticks.resize(3);
        sd.checkpoint_tick = 650;
        sd.checkpoint_hash = 0xBEEF;
        sd.checkpoint_flags = 1;
        sd.checkpoint = std::vector<std::uint8_t>{0, 1, 2};
        sd.first = 650;
        sd.ticks.resize(2);
        const auto back = w::decode_state_body(w::encode_state_body(sd));
        check(back.checkpoint && *back.checkpoint == *sd.checkpoint && back.load_ticks.size() == 3 && back.checkpoint_tick == 650 &&
                  back.checkpoint_hash == 0xBEEF && back.checkpoint_flags == 1 && back.first == 650 && back.ticks.size() == 2,
              "STATE_DATA with a checkpoint");
        sd.checkpoint.reset();
        check(!w::decode_state_body(w::encode_state_body(sd)).checkpoint, "STATE_DATA without one");
    }
    {
        // The type registry (SEAMLESS.md 6.3; WireGoldenTests.Message_types_are_unique_and_registered): the numbers
        // type_name knows are exactly these. A number given twice does not compile (type_name's switch); a new type
        // fails this until it is entered here and in WireGoldenTests.cs (round 62 review: round 60's PRESENCE2 on 0x8F).
        std::string known;
        for (int b = 0; b < 256; ++b)
            if (std::string(w::type_name(w::Type(b))) != "?") known += (known.empty() ? "" : " ") + std::string(w::type_name(w::Type(b)));
        check(known == "INPUT LOG HEADING BARRIER BARRIER_CHOICE SPLIT SNAPSHOT SNAPHASH READY JOIN_AT NETFP STATE INTENT STORY PRESENCE RESUME "
                       "RATE PONG BYE PRESENCE2 STATEHASH CHECKPOINT CHECKPOINT_BAD PLAN CHOICE INSTANCE_OP PARTY_OP REPORT CHAT_SEND STAFF_DONE WELCOME "
                       "SEALED LIVE JOIN_REQ BARRIER_OK BARRIER_WAIT STATE_DATA PRESENCE RESYNC STORY_ACK ROOM PING CLOSE ROSTER REASSIGN "
                       "NETSTAT PRESENCE2 OPTIONS CHECKPOINT_ASK INSTANCE_INFO WORLD_NOTICE MEMBER_INFO PARTY_STATE OFFER SNAPSHOT_ASK CHAT CHAT_RESULT "
                       "STAFF_OP FOLLOW",
              "type registry: " + known);
        check(std::uint8_t(w::Type::bye) == 0x13 && std::uint8_t(w::Type::reassign) == 0x8E, "the registry's last numbers before NETSTAT");
        // Round 60's PRESENCE2: 0x14 to the relay, 0x90 back (first 0x8F, NETSTAT's since DW4Online 0.1.2).
        check(std::uint8_t(w::Type::presence2) == 0x14 && std::uint8_t(w::Type::presence2_of) == 0x90, "PRESENCE2's numbers");
        // Release 0.2.6 (protocol 55, SEAMLESS.md 6.3 "Round 026", pinned at int-026's I-2): the chat and the GM tools; the
        // layouts come with their lanes. 0x1D / 0x9A stay PARTY_OP / PARTY_STATE's.
        check(std::uint8_t(w::Type::chat_send) == 0x1F && std::uint8_t(w::Type::staff_done) == 0x20 && std::uint8_t(w::Type::chat) == 0x9D &&
                  std::uint8_t(w::Type::chat_result) == 0x9E && std::uint8_t(w::Type::staff_op) == 0x9F,
              "the 0.2.6 numbers");
    }
    auto close = w::decode_close(w::encode(w::Close{w::CloseReason::kicked, "bye"}));
    check(close.reason == w::CloseReason::kicked && close.text == "bye", "CLOSE");
    check(w::decode_inst_visit(w::encode(w::InstVisit{4, 5})).visit == 5, "RESYNC");
    const auto reassign = w::decode_reassign(w::encode(w::Reassign{4, 5, 9, 1200, w::Mode::solo, 1}));
    check(reassign.inst == 4 && reassign.new_inst == 9 && reassign.from_tick == 1200 && reassign.mode == w::Mode::solo && reassign.flags == 1, "REASSIGN");
    // Golden bytes: the relay's C# encoder writes the same (WireGoldenTests.cs).
    check(hex(tw.out) == "0b0500400aec00000800b64a03fd000000003b00" "01070002050101020304" "02010001" "0306000302b3ffffff" "04040040e20100"
                         "0502000004",
          "golden tick record " + hex(tw.out));
    check(hex(w::encode(w::Input{7, 2, 99, {{0x8000, 1, 2, 3, 4}}})) == "070000000200000063000000010080010203" "04", "golden INPUT");
    check(hex(w::encode(w::Heading{7, "stag0102", 3, 0xABCDull})) == "0700000008737461673031303203cdab000000000000" "00", "golden HEADING");
    // (Protocol 49: the token, the plan id and the own settings appended; the
    // relay's WireGoldenTests.World_messages_equal_the_clients holds the same.)
    check(hex(w::encode(w::Barrier{7, 2, 500, "dng101b1", 1, 3, 3, 0x1122334455667788ull, {9, 9}})) ==
              "0700000002000000f401000008646e67313031623101030388776655443322110200000009" "09" "00000000" "0000" "0000010100000000000000",
          "golden BARRIER");
    check(hex(w::encode(w::State{7, 3, 61, 5, 5, w::NotJoinable::boss})) == "07000000030000003d00000005050000000000000005", "golden STATE");
    check(hex(w::encode(w::Welcome{3, 41, 1, 0, w::Mode::hub, "", w::kNoTick, 0, 30, 0})) ==
              "03000000" "29000000" "01000000" "00" "00" "00" "ffffffff" "00" "1e00" "00" "00000000" "01",
          "golden WELCOME");
    {
        // (HubCoreTests / WireGoldenTests "PRESENCE2" on the relay's side.)
        w::Presence g{0, "stagml11", 9, 1.5f, -2.0f, 3.0f, 0.25f, 4, 99, 500, 600, 70, 80};
        g.clip = "runD";
        g.flags = w::Presence::loop | w::Presence::busy;
        g.warp = 7;
        g.sent_ms = 0x01020304u;
        g.weapon = "w_a1";
        check(hex(w::encode_presence2(g, false)) == "01" "08737461676d6c3131" "09000000" "0000c03f" "000000c0" "00004040" "0000803e" "04" "6300"
                                                    "f401" "5802" "4600" "5000" "0472756e44" "03" "07" "04030201" "04775f6131",
              "golden PRESENCE2 " + hex(w::encode_presence2(g, false)));
        // (Release 0.3.0, protocol 59: flag 4 away; the layout stays.)
        g.flags = w::Presence::away;
        check(hex(w::encode_presence2(g, false)) == "01" "08737461676d6c3131" "09000000" "0000c03f" "000000c0" "00004040" "0000803e" "04" "6300"
                                                    "f401" "5802" "4600" "5000" "0472756e44" "04" "07" "04030201" "04775f6131",
              "golden PRESENCE2 away " + hex(w::encode_presence2(g, false)));
    }
    w::BarrierOk golden;
    golden.inst = 7;
    golden.visit = 3;
    golden.decision = w::Decision::co_arrive;
    golden.new_inst = 8;
    golden.new_visit = 1;
    golden.stage = "stag0101";
    golden.point = 2;
    golden.own_slot = 1;
    golden.slot_map = {-1, -1, -1, -1};
    golden.mode = w::Mode::sealed;
    golden.delay = 3;
    check(hex(w::encode(golden)) == "0700000003000000" "04" "0800000001000000" "087374616730313031" "02" "01" "ffffffff" "02" "03" "00"
                                    "0000000000000000" "00" "00" "00000000" "00000000" "00" "00" "0000010100000000000000" "0000000000000000" "00000000" "01" "00" "00" "00" "00000000ff00",
          "golden BARRIER_OK " + hex(w::encode(golden)));
    w::StateData small;
    small.purpose = w::StatePurpose::co_arrival;
    small.slot = 1;
    small.snapshot = {0xAA, 0xBB};
    small.forks = {{800, 2, w::SplitKind::exit, 1}};
    small.first = 0;
    small.ticks = {w::TickBody{}};
    check(hex(w::encode_state_body(small)) == "02010002000000aabb0120030000020001000000000100000000" "00",
          "golden STATE_DATA blob " + hex(w::encode_state_body(small)));
    // STORY / STORY_ACK (SEAMLESS.md 8.3; the same bytes in WireGoldenTests.cs).
    w::Story story{7, 2, 12, {}};
    story.delta.phase = 3;
    story.delta.flags = {19, 392};
    story.delta.folder = {1};
    story.delta.counters = {{7, 4, 2, 1}};
    check(hex(w::encode(story)) == "07000000" "02000000" "0c000000" "03" "0200" "1300" "8801" "01" "01" "01" "07" "04000000" "02000000" "01000000" "00000000" "01",
          "golden STORY " + hex(w::encode(story)));
    const auto story_back = w::decode_story(w::encode(story));
    check(story_back.inst == 7 && story_back.visit == 2 && story_back.revision == 12 && story_back.delta == story.delta, "STORY round trip");
    w::StoryAck ack;
    ack.revision = 13;
    ack.flags = w::StoryAck::answer;
    ack.refused = {{dw4::engine::StoryRefused::Kind::flag, 23, dw4::engine::StoryRefusal::not_story},
                   {dw4::engine::StoryRefused::Kind::phase, 5, dw4::engine::StoryRefusal::phase_jump}};
    check(hex(w::encode(ack)) == "0d000000" "00000000" "01" "0200" "01" "1700" "07" "00" "0500" "04" "00000000" "01", "golden STORY_ACK " + hex(w::encode(ack)));
    dw4::engine::RoomStory room_story;
    room_story.flags[3] = 1;
    room_story.counters[1] = 500;
    ack.story = dw4::engine::story::encode_story(room_story);
    ack.refused.clear();
    const auto ack_bytes = w::encode(ack);
    check(ack_bytes.size() == 4 + 4 + 1100 + 1 + 2 + 5, "STORY_ACK with the story");
    const auto ack_back = w::decode_story_ack(ack_bytes);
    check(ack_back.revision == 13 && dw4::engine::story::decode_story(ack_back.story, ack_back.revision).counters[1] == 500, "STORY_ACK round trip");
    auto bad_ack = ack_bytes;
    bad_ack[4] = 0x4B; // a story blob of 1,099 bytes
    bad_ack[5] = 0x04;
    check(throws([&] { w::decode_story_ack(bad_ack); }), "a story blob of the wrong size is refused");
    auto bad_story = w::encode(story);
    bad_story[13] = 0x01;
    bad_story[14] = 0x04; // 1025 flags
    check(throws([&] { w::decode_story(bad_story); }), "too many story flags are refused");
    bad_story = w::encode(story);
    bad_story[18] = 0x04; // flag 0x0488
    check(throws([&] { w::decode_story(bad_story); }), "a story flag beyond 1023 is refused");
    // Malformed payloads.
    auto short_input = w::encode(in);
    short_input.pop_back();
    check(throws([&] { w::decode_input(short_input); }), "a short INPUT is refused");
    auto long_input = w::encode(in);
    long_input.push_back(0);
    check(throws([&] { w::decode_input(long_input); }), "trailing bytes are refused");
    auto wild_stick = w::encode(w::Input{7, 2, 99, {{0, 0, 0, 0, 0}}});
    wild_stick.back() = 0x7F;
    check(throws([&] { w::decode_input(wild_stick); }), "a stick value beyond 74 is refused");
    std::vector<std::uint8_t> bad_tick{0x10, 0x00};
    check(throws([&] { w::Reader r{bad_tick}; w::read_tick(r); }), "a mask bit above slot 3 is refused");
    std::vector<std::uint8_t> unknown_event{0x00, 0x01, 0x6F, 0x02, 0x00, 0xAA, 0xBB};
    {
        w::Reader r{unknown_event};
        const auto skipped = w::read_tick(r);
        check(skipped.events.empty() && r.done(), "an unknown event type is skipped by its length");
    }
    std::vector<std::uint8_t> bad_slot{0x00, 0x01, 0x02, 0x01, 0x00, 0x07};
    check(throws([&] { w::Reader r{bad_slot}; w::read_tick(r); }), "an event slot above 3 is refused");
    std::vector<std::uint8_t> short_event{0x00, 0x01, 0x03, 0x02, 0x00, 0x01, 0x02};
    check(throws([&] { w::Reader r{short_event}; w::read_tick(r); }), "a short event payload is refused");
    std::vector<std::uint8_t> huge_count{1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 0xff, 0x7f};
    check(throws([&] { w::decode_state_body(huge_count); }), "a tick count beyond the body is refused");
}

void handshake_and_frames() {
    check(w::hello_line("abc.def", 44, 18446744073709551615ull, 0xab12) == "DW4R2 abc.def 44 18446744073709551615 000000000000ab12\n",
          "hello line (settings hash as 16 hex digits)");
    const auto hello = w::parse_hello("DW4R2 abc.def 44 18446744073709551615 000000000000ab12\r");
    check(hello && hello->ticket == "abc.def" && hello->protocol == 44 && hello->data_hash == 18446744073709551615ull &&
              hello->settings_hash == 0xab12,
          "hello parse");
    check(!w::parse_hello("DW4R1 HOST x") && !w::parse_hello("DW4R2 t 1 2") && !w::parse_hello("DW4R2 t x 2 3"), "bad hello lines");
    const auto ok = w::parse_hello_answer("OK 17 1730000000123");
    check(ok && ok->ok && ok->member_id == 17 && ok->server_time_ms == 1730000000123ull, "OK line");
    const auto err = w::parse_hello_answer("ERR bad_ticket");
    check(err && !err->ok && err->error == "bad_ticket", "ERR line");
    check(!w::parse_hello_answer("OK x 1") && !w::parse_hello_answer("HELLO"), "bad answers");
    // Frames arrive in pieces.
    std::vector<std::uint8_t> stream;
    for (std::uint32_t i = 0; i < 50; ++i) {
        const auto f = w::encode_frame(w::Type::netfp, w::encode(w::NetFp{1, 1, i, i * 3ull}));
        stream.insert(stream.end(), f.begin(), f.end());
    }
    w::FrameReader reader;
    std::mt19937 random(5);
    std::size_t at = 0, seen = 0;
    while (at < stream.size()) {
        const std::size_t n = std::min<std::size_t>(stream.size() - at, 1 + random() % 23);
        reader.feed({stream.data() + at, n});
        at += n;
        while (auto frame = reader.next()) {
            check(frame->type == w::Type::netfp && w::decode_netfp(frame->payload).tick == seen, "frames in order");
            ++seen;
        }
    }
    check(seen == 50 && reader.buffered() == 0, "every frame cut");
    std::vector<std::uint8_t> big{std::uint8_t(w::Type::snapshot), 0x01, 0x00, 0x10, 0x00};
    w::FrameReader big_reader;
    big_reader.feed(big);
    check(throws([&] { big_reader.next(); }), "a frame above 1 MiB is refused");
    check(throws([&] { w::encode_frame(w::Type::snapshot, std::vector<std::uint8_t>(w::kMaxFrame + 1)); }), "and never sent");
}

void pacing() {
    // A server whose clock runs fast or slow by up to 0.05 %, with jitter on
    // the way: the client follows within +-0.1 %, the buffer stays small and
    // nothing starves for 10 minutes.
    for (const double drift : {-0.0005, 0.0, 0.0003, 0.0005}) {
        PaceController pace;
        std::mt19937 random(11);
        std::uniform_real_distribution<double> jitter(0.0, 0.008);
        const double server_field = kFieldSeconds / (1.0 + drift);
        double next_seal = 0.05, now = 0;
        std::vector<double> arrivals;
        std::size_t sealed = 0, executed = 0, max_waiting = 0, catchups = 0;
        double min_ratio = 2, max_ratio = 0;
        const double pass = 1.0 / 144.0;
        while (now < 600.0) {
            now += pass;
            while (next_seal <= now) {
                arrivals.push_back(next_seal + 0.02 + jitter(random));
                next_seal += server_field;
            }
            while (sealed < arrivals.size() && arrivals[sealed] <= now) ++sealed;
            const std::size_t waiting = sealed - executed;
            max_waiting = std::max(max_waiting, waiting);
            const int due = pace.due_steps(pass, waiting);
            check(due >= 0 && std::size_t(due) <= waiting, "never more steps than sealed ticks");
            executed += std::size_t(due);
            if (pace.catching_up()) ++catchups;
            if (now > 60) {
                min_ratio = std::min(min_ratio, pace.ratio());
                max_ratio = std::max(max_ratio, pace.ratio());
            }
        }
        check(min_ratio >= 1.0 - kMaxPaceDeviation - 1e-12 && max_ratio <= 1.0 + kMaxPaceDeviation + 1e-12, "the pace stays within 0.1 %");
        check(catchups == 0, "no backlog runs without a stall");
        check(max_waiting <= 4, "the buffer stays small (" + std::to_string(max_waiting) + ")");
        check(pace.starved() < 20, "almost never starved (" + std::to_string(pace.starved()) + ")");
        check(std::abs((pace.ratio() - 1.0) - drift) < 0.0004, "the ratio follows the drift");
    }
    // A stall: 0.3 s without arrivals, then the backlog runs at once.
    PaceController pace;
    check(pace.due_steps(0.01, 1) == 0, "waits for the playout buffer");
    check(pace.due_steps(0.01, 2) == 1, "starts with one tick in reserve");
    const int burst = pace.due_steps(0.3, 19);
    check(pace.catching_up() && burst == 18, "a backlog above three ticks runs at once, keeping one");
    check(pace.phase() == 0, "a backlog run's picture stands at its last step");
    // Release 0.2.7: smooth motion's phase. Before the first step 0; a due tick
    // that has not arrived holds it at one field (the debt kept), never beyond.
    {
        PaceController p;
        check(p.phase() == 0 && p.due_steps(0.05, 1) == 0 && p.phase() == 0, "no phase before the playout buffer fills");
        check(p.due_steps(0.004, 2) == 1 && p.phase() > 0 && p.phase() < 1, "the first step, then the pass's time since it");
        check(p.due_steps(0.004, 1) == 0 && p.phase() > 0.4 && p.phase() < 0.6, "a pass without a step moves the phase on");
        check(p.due_steps(0.1, 0) == 0 && p.phase() == 1.0, "a late tick holds the phase at one field");
        check(p.due_steps(0.1, 0) == 0 && p.phase() == 1.0, "and never beyond");
        check(p.due_steps(0.004, 1) == 1 && p.phase() < 1, "its arrival runs at once");
    }
    // At 90, 120, 144 and 240 Hz with arrivals on time the pictures spread over
    // the field between two steps (none stuck at a step) and stay within it.
    for (const double hz : {90.0, 120.0, 144.0, 240.0}) {
        PaceController p;
        const double pass = 1.0 / hz;
        double now = 0, next_arrival = 0.03, last = 0;
        std::size_t arrived = 0, executed = 0, passes = 0, at_step = 0, moved_back = 0;
        std::array<std::size_t, 4> quarters{};
        while (now < 60.0) {
            now += pass;
            while (next_arrival <= now) {
                ++arrived;
                next_arrival += kFieldSeconds;
            }
            const int due = p.due_steps(pass, arrived - executed);
            executed += std::size_t(due);
            const double phase = p.phase();
            check(phase >= 0 && phase <= 1.0, "the phase stays within one field");
            if (now > 5.0) {
                ++passes;
                if (phase < 0.001) ++at_step;
                ++quarters[std::size_t(std::min(3, int(phase * 4.0)))];
                if (due == 0 && phase < last) ++moved_back;
            }
            last = phase;
        }
        const std::string at = " at " + std::to_string(int(hz)) + " Hz";
        check(at_step * 100 < passes, "almost no picture at a step's own time" + at);
        check(moved_back == 0, "a pass without a step never goes back" + at);
        for (const auto q : quarters) check(q * 6 > passes, "the phases spread over the field" + at);
    }
    // Round 62: an excess below the backlog rule that lasts (a join's long step left three ticks waiting) drains by
    // extra steps within about a second instead of 17 s per tick at +0.1 %.
    {
        PaceController p;
        double now = 0, next_arrival = 0;
        std::size_t arrived = 0, executed = 0;
        const double pass = 1.0 / 60.0;
        // Steady arrivals, but the first second's ticks pile up to three waiting (below the backlog rule).
        while (now < 10.0) {
            now += pass;
            while (next_arrival <= now) {
                ++arrived;
                next_arrival += kFieldSeconds;
            }
            if (now < 0.06) continue; // the long step: nothing runs
            executed += std::size_t(p.due_steps(pass, arrived - executed));
            if (now > 6.0) check(arrived - executed <= 2, "the excess drained (" + std::to_string(arrived - executed) + " waiting at " + std::to_string(now) + ")");
        }
        check(p.drained() >= 1 && p.drained() <= 3, "a few extra steps (" + std::to_string(p.drained()) + ")");
        check(!p.catching_up(), "no backlog run for it");
    }
}

void leave_combo() {
    LeaveCombo combo;
    const auto all = dw4::pad_button::b | dw4::pad_button::x | dw4::pad_button::start;
    int fired = 0;
    for (int i = 0; i < 179; ++i) fired += combo.update(all | dw4::pad_button::a);
    check(fired == 0, "not before 180 fields");
    fired += combo.update(all);
    check(fired == 1, "fires in field 180");
    for (int i = 0; i < 400; ++i) fired += combo.update(all);
    check(fired == 1, "once per hold");
    combo.update(dw4::pad_button::b | dw4::pad_button::x);
    for (int i = 0; i < 180; ++i) fired += combo.update(all);
    check(fired == 2, "again after a release");
}
} // namespace

void net_stats() {
    // A pad sampled at step 10 for tick 13 runs at step 13 (three ticks of input delay, 50 ms); its picture follows.
    NetStats stats;
    const WirePad a{0x0100, 1, 2, 3, 4}, b{0x0200, 0, 0, 0, 0};
    stats.sampled(1, 13, 1.000, 10, a);
    stats.sampled(1, 14, 1.017, 11, b);
    stats.executed(1, 13, 1.050, 13, a);
    stats.presented(1.060);
    stats.executed(1, 14, 1.067, 14, a); // the relay sealed a fill (the previous pad): this input was lost
    stats.presented(1.080);
    const auto w = stats.take_window();
    check(w.samples == 2 && w.dropped == 1, "two inputs ran, one not as sent");
    check(std::abs(w.exec_avg() - 0.050) < 1e-9 && std::abs(w.steps_avg() - 3.0) < 1e-9, "50 ms, three steps");
    check(w.presented == 2 && std::abs(w.present_avg() - 0.0615) < 1e-9, "the pictures after them");
    check(std::abs(w.exec_quantile(0.5) - 3 * kFieldSeconds) < 1e-9, "the median is three fields");
    check(stats.take_window().samples == 0 && stats.total().samples == 2, "a window starts afresh, the total stays");
    // A tick that never runs here (a new visit) is forgotten, not counted.
    stats.sampled(1, 20, 2.0, 20, a);
    stats.forget_in_flight();
    stats.executed(1, 20, 2.05, 23, a);
    check(stats.total().samples == 2, "forgotten samples do not count");
    // The rolling window holds the last seconds only.
    stats.sampled(2, 1, 10.0, 30, a);
    stats.executed(2, 1, 10.0, 30, a);
    stats.roll_recent(10.5);
    check(stats.recent().samples == 1, "the recent window");
    stats.roll_recent(20.0);
    check(stats.recent().samples == 0, "the recent window forgets");

    check(link_quality(3, 25, 0, false) == LinkQuality::good, "d 3 at 25 ms is good");
    check(link_quality(5, 40, 0, false) == LinkQuality::fair, "d 5 is fair");
    check(link_quality(3, 25, 0.02, false) == LinkQuality::fair, "2 % lost inputs are fair");
    check(link_quality(8, 25, 0, false) == LinkQuality::poor, "d 8 is poor");
    check(link_quality(3, 200, 0, false) == LinkQuality::poor, "200 ms is poor");
    check(link_quality(0, -1, 0, true) == LinkQuality::poor, "waiting for the server is poor");
    check(link_quality(0, -1, 0, false) == LinkQuality::good, "solo, nothing known yet");
}

void online_log() {
    // saves/online.log: appended, rotated above its size (online.1.log ... online.3.log, the oldest goes).
    const auto folder = std::filesystem::temp_directory_path() / ("dw4_online_log_test_" + std::to_string(std::random_device{}()));
    std::filesystem::remove_all(folder);
    const auto path = folder / "online.log";
    {
        OnlineLog log;
        check(log.open(path, 4096, 3), "the log opens (and makes its folder)");
        for (int i = 0; i < 400; ++i) log.line("line %d of the link: input delay %d ticks", i, i % 9);
    }
    check(std::filesystem::exists(path), "online.log");
    check(std::filesystem::exists(rotated_log_name(path, 1)) && std::filesystem::exists(rotated_log_name(path, 3)), "rotated files");
    check(!std::filesystem::exists(rotated_log_name(path, 4)), "at most three old ones");
    check(std::filesystem::file_size(path) <= 4096 + 200, "the current file stays small");
    check(rotated_log_name(path, 2).filename() == "online.2.log", "rotated names");
    std::ifstream in(path);
    std::string first;
    std::getline(in, first);
    check(first.size() > 24 && first[4] == '-' && first[10] == ' ' && first[19] == '.' && first.find("of the link") != std::string::npos,
          "lines carry the date and time: " + first);
    in.close();
#ifdef _WIN32
    {
        // Two games from one folder (round 62 review): the second finds online.log over its size and held by the first.
        // It writes nothing there and rotates nothing: online.1-3.log keep what they held (OnlineRun::open_log then
        // takes online-2.log).
        const auto two = folder / "two";
        std::filesystem::create_directories(two);
        const auto held = two / "online.log";
        auto put = [](const std::filesystem::path& p, const std::string& text) {
            std::ofstream out(p, std::ios::binary);
            out << text;
        };
        auto get = [](const std::filesystem::path& p) {
            std::ifstream in(p, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(in), {});
        };
        put(held, std::string(10000, 'x'));
        for (int n = 1; n <= 3; ++n) put(rotated_log_name(held, n), "old " + std::to_string(n));
        OnlineLog game1;
        check(game1.open(held, 1u << 20, 3), "the first game holds online.log");
        OnlineLog game2;
        check(!game2.open(held, 4096, 3), "the second game cannot write the held online.log");
        check(get(rotated_log_name(held, 1)) == "old 1" && get(rotated_log_name(held, 2)) == "old 2" && get(rotated_log_name(held, 3)) == "old 3",
              "the older logs are untouched");
        check(std::filesystem::file_size(held) == 10000, "the held log is untouched");
        game1.line("still the first game's");
        game1.close();
        // The first game rotates its own file when it is over the size.
        OnlineLog again;
        check(again.open(held, 4096, 3), "online.log again");
        check(get(rotated_log_name(held, 1)).size() > 10000 && get(rotated_log_name(held, 2)) == "old 1" && get(rotated_log_name(held, 3)) == "old 2",
              "rotated once: online.log became online.1.log, the oldest went");
        check(!std::filesystem::exists(two / "online.log.rotating"), "nothing left aside");
    }
#endif
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
}

int main() {
    try {
        pads();
        messages();
        handshake_and_frames();
        pacing();
        leave_combo();
        net_stats();
        online_log();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
