// DW4R2 on the wire: the 6-byte quantized pads, every message's layout
// round trip, golden bytes shared with the relay (golden("NAME", bytes): one
// file, data/online/wire.json, holds both sides' encoders and decoders; see
// wire_contract.hpp and the server's WireGoldenTests), the handshake
// lines, framing with partial reads and the 1 MiB limit, chunked state
// transfers; the +-0.1 % pacing of sealed instances; the local leave combo;
// the input latency statistics, the link quality and the rotated online log
// of round 62.
#include "online/leave_combo.hpp"
#include "online/look.hpp"
#include "online/net_log.hpp"
#include "online/net_stats.hpp"
#include "online/pacing.hpp"
#include "online/pad_wire.hpp"
#include "online/wire.hpp"
#include "online/vr_wire.hpp"
#include "online/social_wire.hpp"
#include "online/style_wire.hpp"
#include "online/prompt_wire.hpp"
#include "dw4/engine/timed_run.hpp"

#include "online/lobby_api.hpp"
#include "online/room_settings.hpp"
#include "online_run.hpp"
#include "wire_contract.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <random>
#include <set>
#include <sstream>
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
using wire_contract::hex;
using wire_contract::unhex;
wire_contract::File contract;
// The message's bytes are data/online/wire.json's vector of this name, which the relay's encoder writes too.
std::vector<std::uint8_t> golden(const std::string& name, const std::vector<std::uint8_t>& bytes) {
    ++checks;
    return contract.golden(name, bytes);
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

// An event that uses every field of the rates.
constexpr dw4::engine::BonusRates kFestival{.exp = 200, .bits = 150, .drop = 300, .xdata = 200, .color = {2000, 600, 100, 10}, .mods = 2000,
                                            .mods_min = 2, .party = 50, .boss = 3, .flags = 7};

// Round I1b: the arrival prompt (prompt_wire.hpp).
void prompt_messages() {
    golden("PLAN", w::encode(w::Plan{7, w::PlanPurpose::gate, "stag0201", 0, 5, 1}));
    golden("CHOICE", w::encode(w::PromptChoice{3, 0, 0, w::ChoiceKind::join, 9, w::Visibility::public_, 0, 0xFF}));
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
    row.settings = w::OptionRow::randomizer | w::OptionRow::ask_rules;
    row.rules = 2;
    row.options = 25;
    row.ping = 41;
    row.members.push_back({"kim", 23, 4});
    o.rows.push_back(row);
    const auto bytes = w::encode(o);
    golden("OPTIONS", bytes);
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

// The relay stamps the grants. No opaque carry, snapshot or checkpoint byte
// participates in these fields. The existing zero-mask vectors stay intact.
void form_permissions() {
    w::Welcome welcome{3, 41, 1, 0, w::Mode::hub, "", w::kNoTick, 0, 30, w::Welcome::kuzuhamon};
    const auto hello = unhex("03000000 29000000 01000000 00 00 00 ffffffff 00 1e00 80 00000000 01 00 00000000 00000000");
    check(w::encode(welcome) == hello && w::decode_welcome(hello).flags == w::Welcome::kuzuhamon,
          "WELCOME can grant a form independently of equipment and staff");

    for (const int box : {0, 5, 255}) {
        auto wrong = welcome;
        wrong.box = std::uint8_t(box);
        check(throws([&] { (void)w::decode_welcome(w::encode(wrong)); }), "WELCOME requires an actual character box");
    }
    welcome.run = {4242, 2, 281};
    check(w::decode_welcome(w::encode(welcome)).run == welcome.run, "WELCOME grants a personal Full run");
    welcome.run = welcome.run.world();
    check(throws([&] { (void)w::encode(welcome); }), "WELCOME refuses a world in place of a personal run");
    w::TickBody join;
    join.events.push_back(w::Event{w::EventKind::join, 1, 3, {7}});
    join.events[0].kuzuhamon = true;
    for (const bool equip : {false, true}) {
        join.events[0].equip_any = equip;
        const auto expected = unhex(equip ? "00 01 01 0400 c1 03 ff 07" : "00 01 01 0400 41 03 ff 07");
        w::Writer writer;
        w::write_tick(writer, join);
        w::Reader reader{expected};
        check(writer.out == expected && w::read_tick(reader) == join, "JOIN seat and both grants have independent bits");
    }
    const auto bad_join = unhex("00 01 01 0400 c4 03 ff 07");
    check(throws([&] { w::Reader reader{bad_join}; (void)w::read_tick(reader); }), "JOIN still rejects slot 4 under both grants");

    w::StateData state;
    state.purpose = w::StatePurpose::join;
    state.slot = 3;
    state.kuzuhamon = 5;
    state.snapshot = {0xaa, 0xbb};
    auto expected = unhex("01 53 00 02000000 aabb 00 00000000 00000000");
    auto decoded = w::decode_state_body(expected);
    check(w::encode_state_body(state) == expected && decoded.kuzuhamon == 5 && decoded.slot == 3 &&
          decoded.checkpoint_kuzuhamon == 0, "STATE_DATA carries the grant at visit start on a full replay");
    state.checkpoint_tick = state.first = 650;
    state.checkpoint_hash = 0xbeef;
    state.checkpoint_flags = 1;
    state.checkpoint_kuzuhamon = 9;
    state.checkpoint = std::vector<std::uint8_t>{0, 1, 2};
    expected = unhex("01 53 02 02000000 aabb 00 00000000 8a020000 efbe000000000000 91 03000000 000102 8a020000 00000000");
    decoded = w::decode_state_body(expected);
    check(w::encode_state_body(state) == expected && decoded.slot == 3 && decoded.kuzuhamon == 5 &&
          decoded.checkpoint_kuzuhamon == 9 && decoded.checkpoint_flags == 1 && decoded.checkpoint == state.checkpoint,
          "STATE_DATA distinguishes visit and checkpoint grants and preserves the agreed flag");
    expected[1] = 0x54;
    check(throws([&] { (void)w::decode_state_body(expected); }), "STATE_DATA rejects a fifth seat even with a grant mask");
    state.kuzuhamon = 16;
    check(throws([&] { (void)w::encode_state_body(state); }), "grant masks are bounded to four players");
}

// Round 026's JT2 (protocol 55, the join design 1.4): JOIN's spawn byte, the
// OPTIONS row's travel byte, CHOICE 4 travel.
void travel_messages() {
    // JOIN: slot | entrance point | spawn | carry; the walk-in's spawn is 0xFF.
    w::TickBody walk_in;
    walk_in.events.push_back(w::Event{w::EventKind::join, 1, 3, {7}});
    w::Writer ww;
    w::write_tick(ww, walk_in);
    golden("TICK JOIN walk-in", ww.out);
    w::Reader wr{ww.out};
    const auto walk_back = w::read_tick(wr);
    check(walk_back == walk_in && walk_back.events[0].spawn == w::kSpawnEntrance && walk_back.events[0].carry == std::vector<std::uint8_t>{7},
          "walk-in JOIN round trip");
    {
        auto admin = walk_in;
        admin.events[0].equip_any = true;
        w::Writer writer;
        w::write_tick(writer, admin);
        golden("TICK JOIN any equipment", writer.out);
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
    golden("OPTIONS with travel", bytes);
    check(w::decode_options(bytes).rows[0] == row, "OPTIONS travel round trip");
    for (int k = 0; k <= 8; ++k) {
        auto t = bytes;
        t.back() = std::uint8_t(k);
        check(w::decode_options(t).rows[0].travel == w::TravelState(k), "travel " + std::to_string(k) + " reads");
    }
    auto invalid_travel = bytes;
    invalid_travel.back() = 9;
    check(throws([&] { (void)w::decode_options(invalid_travel); }), "travel 9 is refused");
    auto locked = o;
    locked.rows.front().difficulty = 3;
    locked.rows.front().state = w::RowState::ultimate_level;
    locked.rows.front().travel = w::TravelState::ultimate_level;
    const auto back = w::decode_options(w::encode(locked)).rows.front();
    check(back == locked.rows.front() && !w::choosable(back.state) && !w::travel_choosable(back.travel), "Ultimate level gate on both actions");
    locked.rows.front().state = w::RowState::ultimate_randomizer;
    locked.rows.front().travel = w::TravelState::ultimate_randomizer;
    const auto randomizer = golden("OPTIONS Ultimate randomizer", w::encode(locked));
    const auto refused = w::decode_options(randomizer).rows.front();
    check(refused == locked.rows.front() && !w::choosable(refused.state) && !w::travel_choosable(refused.travel),
          "an explicit legacy server denial still blocks both actions");
    auto& host = locked.rows.front();
    host.settings = w::OptionRow::randomizer;
    host.state = w::RowState::joinable;
    host.travel = w::TravelState::now;
    host.rules = 2;
    host.options = 25;
    const auto allowed = w::decode_options(w::encode(locked)).rows.front();
    check(allowed == host && w::choosable(allowed.state) && w::travel_choosable(allowed.travel),
          "the relay can offer an Ultimate Randomizer world for walk-in and travel");
    host.rules = 255;
    check(throws([&] { (void)w::decode_options(w::encode(locked)); }), "Ultimate still rejects unknown world rules");
    host.rules = 2;
    locked.rows.front().difficulty = 4;
    check(throws([&] { (void)w::decode_options(w::encode(locked)); }), "unknown difficulty refused in OPTIONS");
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
    golden("CHOICE travel", w::encode(travel));
    const auto choice = w::decode_choice(w::encode(travel));
    check(choice.choice == w::ChoiceKind::travel && choice.wid == 9 && choice.inst == 4 && choice.visit == 5, "CHOICE travel round trip");
}

// Release 0.2.6's chat (protocol 55): CHAT_SEND, CHAT and CHAT_RESULT.
void chat_messages() {
    using S = w::ChatSendChannel;
    using C = w::ChatChannel;
    using R = w::ChatResultCode;
    // CHAT_SEND: req, channel, target (whisper only), text as u16 length + UTF-8 ("ä" is c3 a4).
    golden("CHAT_SEND whisper", w::encode(w::ChatSend{0x0A0B0C0D, S::whisper, "kim", "hi \xC3\xA4"}));
    golden("CHAT_SEND say", w::encode(w::ChatSend{7, S::say, "", "Hello"}));
    const w::ChatSend help{9, S::command, "", "/help"};
    check(w::decode_chat_send(golden("CHAT_SEND command", w::encode(help))) == help, "CHAT_SEND /help decodes");
    // CHAT: channel, flags, sender member, sender name, other name, text.
    golden("CHAT room", w::encode(w::Chat{C::room, w::Chat::staff | w::Chat::friend_, 9, "lee", "", "Hi"}));
    golden("CHAT whisper echo", w::encode(w::Chat{C::whisper_to, w::Chat::own, 5, "kim", "lee", "\xC3\x9F"}));
    golden("CHAT notice", w::encode(w::Chat{C::notice, 0, 0, "", "", "Off"}));
    const w::Chat whisper{C::whisper_from, w::Chat::friend_, 5, "kim", "", "Gr\xC3\xBC\xC3\x9F" "e"};
    check(w::decode_chat(w::encode(whisper)) == whisper, "CHAT round trip");
    // CHAT_RESULT: req, result, seconds, name.
    golden("CHAT_RESULT not available", w::encode(w::ChatResult{0x0A0B0C0D, R::not_available, 0, "kim"}));
    golden("CHAT_RESULT muted", w::encode(w::ChatResult{7, R::muted, 2520, ""}));
    const w::ChatResult done{7, R::done, 0, ""};
    check(w::decode_chat_result(golden("CHAT_RESULT done", w::encode(done))) == done, "CHAT_RESULT done decodes");
    // Addendum G (the Global channel): CHAT_SEND channel 6, CHAT channel 9.
    const w::ChatSend to_all{0x0A0B0C0D, S::global, "", "Hi all"};
    check(w::decode_chat_send(golden("CHAT_SEND global", w::encode(to_all))) == to_all, "CHAT_SEND global decodes");
    golden("CHAT global", w::encode(w::Chat{C::global, w::Chat::friend_, 9, "lee", "", "Hi"}));
    // (Malformed ones: refused_payloads().)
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
    check(w::decode_chat(unhex("09" "00" "00000000" "00" "00" "0000")).channel == C::global, "CHAT channel 9 is Global");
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

// Release 0.2.6's small party (protocol 55): PARTY_OP and PARTY_STATE.
void party_messages() {
    using K = w::PartyOpKind;
    // PARTY_OP: op, argument (member id, invite id or 0), name (invite by name only).
    check(w::decode_party_op(golden("PARTY_OP invite by name", w::encode(w::PartyOp{K::invite, 0, "kim"}))) == w::PartyOp{K::invite, 0, "kim"},
          "PARTY_OP decodes");
    golden("PARTY_OP invite from the card", w::encode(w::PartyOp{K::invite, 9, ""}));
    golden("PARTY_OP accept", w::encode(w::PartyOp{K::accept, 0x0102, ""}));
    golden("PARTY_OP decline", w::encode(w::PartyOp{K::decline, 0x0102, ""}));
    golden("PARTY_OP leave", w::encode(w::PartyOp{K::leave, 0, ""}));
    golden("PARTY_OP promote", w::encode(w::PartyOp{K::promote, 5, ""}));
    golden("PARTY_OP remove", w::encode(w::PartyOp{K::remove, 5, ""}));
    // The client never writes a form the relay refuses.
    check(throws([] { (void)w::encode(w::PartyOp{K::invite, 9, "kim"}); }) && throws([] { (void)w::encode(w::PartyOp{K::accept, 0, ""}); }) &&
              throws([] { (void)w::encode(w::PartyOp{K::leave, 1, ""}); }) && throws([] { (void)w::encode(w::PartyOp{K(8), 1, ""}); }) &&
              throws([] { (void)w::encode(w::PartyOp{K::follow_yes, 0, ""}); }) && throws([] { (void)w::encode(w::PartyOp{K::follow_join, 9, "kim"}); }),
          "PARTY_OP: refused forms are not written");
    // PARTY_STATE: party, count, rows (member, name, stage, wid, level, hp, hp max, flags), the open invite.
    using R = w::PartyRow;
    const w::PartyState two{3, {{5, "kim", "stag0101", 7, 12, 300, 450, R::leader | R::connected | R::you}, {9, "lee", "", 0, 0, 0, 0, 0}}, 0, 0, "", 0, 0};
    check(w::decode_party_state(golden("PARTY_STATE of two", w::encode(two))) == two, "PARTY_STATE of two decodes");
    const w::PartyState invite{0, {}, 11, 5, "kim", 2, 60};
    golden("PARTY_STATE with an invite", w::encode(invite));
    check(w::decode_party_state(w::encode(invite)) == invite, "PARTY_STATE with an invite decodes");
    golden("PARTY_STATE empty", w::encode(w::PartyState{}));
    check(std::uint8_t(w::Type::party_op) == 0x1D && std::uint8_t(w::Type::party_state) == 0x9A &&
              std::string(w::type_name(w::Type::party_state)) == "PARTY_STATE",
          "PARTY_OP 0x1D, PARTY_STATE 0x9A");
}

// Protocol 58's party follow: PARTY_OP 7 and 9-12, FOLLOW 0xA0 and
// BARRIER_WAIT's flag 2.
void follow_messages() {
    using K = w::PartyOpKind;
    using O = w::FollowOp;
    golden("PARTY_OP follow_yes", w::encode(w::PartyOp{K::follow_yes, 7, ""}));
    golden("PARTY_OP follow_no", w::encode(w::PartyOp{K::follow_no, 7, ""}));
    golden("PARTY_OP follow_join a member", w::encode(w::PartyOp{K::follow_join, 258, ""}));
    golden("PARTY_OP follow_join a name", w::encode(w::PartyOp{K::follow_join, 0, "kim"}));
    golden("PARTY_OP follow_join the leader", w::encode(w::PartyOp{K::follow_join, 0, ""}));
    golden("PARTY_OP follow_cancel", w::encode(w::PartyOp{K::follow_cancel, 0, ""}));
    golden("PARTY_OP follow_moved", w::encode(w::PartyOp{K::follow_moved, 9, ""}));
    for (const auto& op : {w::PartyOp{K::follow_yes, 7, ""}, w::PartyOp{K::follow_join, 258, ""}, w::PartyOp{K::follow_join, 0, "kim"},
                           w::PartyOp{K::follow_join, 0, ""}, w::PartyOp{K::follow_cancel, 0, ""}, w::PartyOp{K::follow_moved, 9, ""}})
        check(w::decode_party_op(w::encode(op)) == op, "the follow ops decode");
    const auto both = [](const std::string& name, const w::Follow& m) {
        check(w::decode_follow(golden(name, w::encode(m))) == m, name + " decodes");
    };
    both("FOLLOW offer", {O::offer, 7, 258, 0, 0, 0, w::FollowReason::none, 20, "kim", "stag0201"});
    both("FOLLOW offer closed", {O::offer_closed, 7, 0, 0, 0, 0, w::FollowReason::not_out, 0, "", ""});
    both("FOLLOW status", {O::status, 9, 258, 0, 0, std::uint8_t(w::FollowState::menu), w::FollowReason::none, 120, "kim", "stag0201"});
    both("FOLLOW end", {O::end, 9, 258, 0, 0, 0, w::FollowReason::full, 0, "kim", ""});
    both("FOLLOW depart", {O::depart, 9, 0, 16, 3, 0, w::FollowReason::none, 0, "", ""});
    both("FOLLOW knock", {O::knock, 0, 258, 16, 3, 1, w::FollowReason::none, 0, "kim", ""});
    // A later relay's op, state and reason decode (the session drops or generalizes them).
    const auto later = w::decode_follow(unhex("63" "07000000" "02010000" "00000000" "00000000" "2a" "63" "1400" "036b696d" "00"));
    check(std::uint8_t(later.op) == 99 && later.state == 42 && std::uint8_t(later.reason) == 99, "an unknown FOLLOW op decodes");
    check(std::uint8_t(w::Type::follow) == 0xA0 && std::string(w::type_name(w::Type::follow)) == "FOLLOW", "FOLLOW 0xA0");
    const auto wait = w::decode_barrier_wait(w::encode(w::BarrierWait{5, w::WaitReason::not_joinable, 30, {"kim"}, w::BarrierWait::target_menu}));
    check(wait.flags == 2 && wait.names.size() == 1, "BARRIER_WAIT's flag 2: the target's START menu");
}

void world_messages() {
    w::Settings settings{1, 1, 0, 1, {4242, 2, 25}};
    {
        w::Writer wr;
        w::write_settings(wr, settings);
        golden("settings", wr.out);
        w::Writer d;
        w::write_settings(d, w::Settings{});
        golden("settings default", d.out);
        w::Reader r{wr.out};
        check(w::read_settings(r) == settings, "settings round trip");
        auto ultimate = d.out;
        ultimate[0] = 3;
        w::Reader level{ultimate};
        check(w::read_settings(level).difficulty == 3, "the settings byte carries Ultimate");
        auto bad = wr.out;
        bad[0] = 3;
        w::Reader run{bad};
        auto expected = settings;
        expected.difficulty = 3;
        check(w::read_settings(run) == expected, "Ultimate keeps the host's Randomizer rules");
        bad[0] = 4;
        check(throws([&] { w::Reader rb{bad}; (void)w::read_settings(rb); }), "a difficulty above 3 is refused");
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
        golden("STORY", w::encode(s));
        const auto back = w::decode_story(w::encode(s));
        check(back.owner == 5 && back.box == 1 && back.delta == s.delta, "STORY round trip with the owner key");
    }
    {
        w::StoryAck a{13, {}, w::StoryAck::answer, {}};
        a.refused = {{dw4::engine::StoryRefused::Kind::flag, 23, dw4::engine::StoryRefusal::not_story}, {dw4::engine::StoryRefused::Kind::phase, 5, dw4::engine::StoryRefusal::phase_jump}};
        a.owner = 5;
        a.box = 1;
        golden("STORY_ACK", w::encode(a));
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
        auto expected = golden("BARRIER_OK co-arrival", w::encode(ok));
        {
            auto granted = ok;
            granted.equip_any = 0b1010;
            granted.kuzuhamon = 0b0101;
            expected.at(27) = 0xa1; // own slot 1 and equipment mask 10
            expected.at(32) = 0x52; // sealed mode and form mask 5
            const auto back = w::decode_barrier_ok(expected);
            check(w::encode(granted) == expected && back.mode == ok.mode && back.own_slot == 1 &&
                  back.equip_any == 10 && back.kuzuhamon == 5, "BARRIER_OK preserves both masks, seat and mode");
            expected.at(32) = 0x53;
            check(throws([&] { (void)w::decode_barrier_ok(expected); }), "BARRIER_OK still rejects unknown modes");
        }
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
        ok.co_arrivals = {{1, 0x01020304u, {}}};
        const auto back = w::decode_barrier_ok(golden("BARRIER_OK guest", w::encode(ok)));
        check(back.wid == 7 && back.host == 5 && back.visibility == w::Visibility::private_ && back.arrival == w::Arrival::guest_new &&
                  back.settings == settings && back.settings_hash == ok.settings_hash && back.owner == 5 && back.story_mode == w::StoryMode::replace &&
                  back.redirect_stage == "stagml11" && back.redirect_point == 3 && back.guest_level == ok.guest_level &&
                  back.co_arrivals == ok.co_arrivals,
              "BARRIER_OK world round trip");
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
        // (Release 0.2.6, protocol 55: each row ends in its slot in the receiver's stage group, 0xFF none.)
        info.members = {{5, "stag0201", 23, 9}, {9, "dng204b1", 12, 17, 2}};
        info.taken = 2;
        info.role = w::Role::guest;
        check(info.members[0].slot == w::InstanceMember::no_slot, "an INSTANCE_INFO row names no slot by default");
        golden("INSTANCE_INFO", w::encode(info));
        const auto back = w::decode_instance_info(w::encode(info));
        check(back.members == info.members && back.area == "dry_land" && back.role == w::Role::guest && back.taken == 2, "INSTANCE_INFO round trip");
        // (Release 0.3.0, protocol 59, the AFK mark: row flag 32 away; the layout stays.)
        auto away = info;
        away.members[1].flags |= w::InstanceMember::away;
        golden("INSTANCE_INFO away", w::encode(away));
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
        golden("INSTANCE_INFO home", w::encode(w::InstanceInfo{}));
    }
    golden("WORLD_NOTICE", w::encode(w::WorldNotice{w::NoticeKind::ended, 5, "kim", 1, ""}));
    golden("WORLD_NOTICE server restart", w::encode(w::WorldNotice{w::NoticeKind::restart_in, 0, "", 60, ""}));
    golden("MEMBER_INFO", w::encode(w::MemberInfo{9, "lee", 12, 9}));
    golden("INSTANCE_OP", w::encode(w::InstanceOp{w::InstanceOpKind::visibility, 2}));
    check(throws([&] { (void)w::encode(w::InstanceOp{w::InstanceOpKind::visibility, 3}); }), "a visibility above 2 is refused");
    // Round I1b, moderation: INSTANCE_OP remove,
    // REPORT and its answer WORLD_NOTICE 14.
    golden("INSTANCE_OP remove", w::encode(w::InstanceOp{w::InstanceOpKind::remove, 9}));
    golden("REPORT", w::encode(w::Report{9, w::ReportReason::cheating, 7}));
    {
        const auto back = w::decode_report(w::encode(w::Report{9, w::ReportReason::other, 0}));
        check(back.member == 9 && back.reason == w::ReportReason::other && back.wid == 0, "REPORT round trip");
        // (Protocol 55: reason 5 offensive chat, the chat design 4.1.)
        check(w::decode_report(w::encode(w::Report{9, w::ReportReason::chat, 0})).reason == w::ReportReason::chat, "REPORT reason 5 chat");
        golden("REPORT chat", w::encode(w::Report{9, w::ReportReason::chat, 0}));
        check(throws([&] { (void)w::encode(w::Report{9, w::ReportReason(6), 0}); }), "a report reason above 5 is refused");
        check(throws([&] { (void)w::decode_report(std::vector<std::uint8_t>{9, 0, 0, 0, 6, 0, 0, 0, 0}); }), "report reason 6 is refused");
        check(throws([&] { (void)w::decode_report(std::vector<std::uint8_t>{9, 0, 0, 0, 0, 0, 0, 0, 0}); }), "report reason 0 is refused");
    }
    golden("WORLD_NOTICE report", w::encode(w::WorldNotice{w::NoticeKind::report, 9, "lee", std::uint32_t(w::ReportResult::limit), ""}));
    golden("JOIN_REQ home", w::encode(w::JoinReq{7, 2, 1, 3, w::JoinKind::home}));
    golden("JOIN_REQ join", w::encode(w::JoinReq{7, 2, 1, 3}));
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
        golden("TICK HOME", tw.out);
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
    golden("INTENT leave", w::encode(w::Intent{7, 2, w::IntentKind::leave, 0}));
    check(w::decode_intent(w::encode(w::Intent{7, 2, w::IntentKind::leave, 0})).kind == w::IntentKind::leave, "INTENT leave round trip");
    {
        w::Presence p{9, "stagml11", 0, 1, 2, 3, 0, 4, 5, 6, 7, 8, 9};
        p.relation = 8;
        check(w::decode_presence(golden("PRESENCE out", w::encode(p, true)), true) == p, "PRESENCE out round trip");
        p.version = w::kPresenceVersion;
        check(w::decode_presence2(golden("PRESENCE2 out", w::encode_presence2(p, true)), true) == p, "PRESENCE2 out round trip");
    }
    golden("RESUME", w::encode(w::Resume{1, 2, 3, 4, "stag0101"}));
    check(w::decode_resume(w::encode(w::Resume{1, 2, 3, 4, "stag0101"})).stage == "stag0101", "RESUME round trip");
    check(std::uint8_t(w::Type::instance_op) == 0x1B && std::uint8_t(w::Type::instance_info) == 0x95 && std::uint8_t(w::Type::world_notice) == 0x96 &&
              std::uint8_t(w::Type::member_info) == 0x97,
          "protocol 49's numbers");
    check(std::uint8_t(w::CloseReason::account) == 9, "CLOSE account is 9");
}

// Round I1b's go along (docs/SEAMLESS.md 19.18, 19.30).
void go_messages() {
    check(std::uint8_t(w::Type::offer) == 0x9B, "OFFER is 0x9B");
    // HEADING with the exit port's asked mask appended.
    golden("HEADING with asked", w::encode(w::Heading{7, "stag0201", 0, 0x10ull, 0b0100}));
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
    golden("STATE with no living member", w::encode(w::State{7, 3, 61, w::state_flag::no_living | w::state_flag::membership_safe, 5, w::NotJoinable::scene}));
    check(w::decode_state(w::encode(w::State{7, 3, 61, 16, 5, w::NotJoinable::none})).flags == 16, "STATE flag 16 decodes");
    // INTENT 4 go along (the offer id) and its withdraw (0).
    golden("INTENT go along", w::encode(w::Intent{7, 2, w::IntentKind::go_along, 3}));
    golden("INTENT withdraw", w::encode(w::Intent{7, 2, w::IntentKind::go_along, 0}));
    // JOIN_REQ kind go with stage and point.
    {
        w::JoinReq req{7, 2, 1, 3, w::JoinKind::go, "dng204b1", 0};
        golden("JOIN_REQ go", w::encode(req));
        const auto back = w::decode_join_req(w::encode(req));
        check(back.kind == w::JoinKind::go && back.stage == "dng204b1" && back.point == 0 && back.slot == 1, "JOIN_REQ go round trip");
    }
    // Round I1b's scenario hooks: the TEST event (slot | hook | argument) and
    // INTENT kind test.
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
        golden("TICK TEST", tw.out);
        w::Reader tr{tw.out};
        check(w::read_tick(tr) == t, "TEST round trip");
        golden("INTENT test", w::encode(w::Intent{7, 2, w::IntentKind::test, 2 | (600 << 8)}));
        check(w::decode_intent(w::encode(w::Intent{7, 2, w::IntentKind::test, 1})).kind == w::IntentKind::test, "INTENT test decodes");
    }
    {
        w::TickBody t;
        w::Event e;
        e.kind = w::EventKind::bonus;
        const auto bytes = [&](const dw4::engine::BonusRates& rates) {
            e.bonus = rates;
            t.events = {e};
            w::Writer tw;
            w::write_tick(tw, t);
            w::Reader tr{tw.out};
            check(w::read_tick(tr) == t, "BONUS round trip");
            return tw.out;
        };
        const auto festival = golden("TICK BONUS", bytes(kFestival));
        golden("TICK BONUS one colour", bytes({.color = {1250}, .flags = 5}));
        golden("TICK BONUS reset", bytes({}));
        // Each field in turn out of its range, or without what belongs to it.
        const auto refused = [&](std::size_t at, std::initializer_list<std::uint8_t> value) {
            auto broken = festival;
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
            auto other = festival;
            other.resize(5 + length);
            other[3] = std::uint8_t(length);
            check(throws([&] { w::Reader bad{other}; (void)w::read_tick(bad); }), "BONUS of another length is refused");
        }
        t.events.front().bonus.drop = 1001;
        check(throws([&] { w::Writer x; w::write_tick(x, t); }), "invalid BONUS rate is never sent");
    }
    // Protocol 59, the level sync: LEVEL_CAP (10): cap u16 | grade u16 | exempt slot u8 | flags u8. The relay's
    // WireGoldenTests "Guest_level" refuses the same ones.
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
        const auto cap = golden("TICK LEVEL_CAP", record({33, 30, 0, 1}));
        check(cap.size() == 5 + w::kGuestLevelBytes, "LEVEL_CAP's size");
        golden("TICK LEVEL_CAP the highest", record({999, 999, GuestLevel::no_slot, 0})); // (the host elsewhere)
        golden("TICK LEVEL_CAP none", record({}));
        const auto refused = [&](std::size_t at, std::initializer_list<std::uint8_t> value) {
            auto broken = cap;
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
            auto other = cap;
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
        golden("TICK STAFF", tw.out);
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
    // GM4: STAFF_OP (inst | visit | the STAFF event's 22 bytes), STAFF_DONE (op id | result | where | value) and JOIN_REQ kind 4.
    {
        const w::StaffOpMsg op{7, 2, 0x01020304, 2, 1, {0, 10, 1000, -1}};
        const auto bytes = w::encode(op);
        golden("STAFF_OP", bytes);
        golden("DIRECT_OPT", std::vector<std::uint8_t>{1});
        w::Writer pin;
        pin.u32(0x102);
        pin.u32(3);
        pin.u8(std::uint8_t(w::SocialKind::Target));
        pin.i16(24);
        pin.i16(-8);
        pin.i16(0);
        golden("SOCIAL", pin.out);
        w::Writer relayed;
        relayed.u32(7);
        relayed.raw(pin.out);
        golden("SOCIAL_OF", relayed.out);
        const w::StyleMessage look{7, 0x102, 3, {15, 4, 3, 2, 1, 2, 276, 258}};
        for (const bool server : {false, true}) {
            const auto body = golden(server ? "STYLE_OF" : "STYLE", w::encode_style(look, server));
            const auto back = w::decode_style(body, server);
            check(back && back->member == (server ? 7u : 0u) && back->inst == 0x102 && back->visit == 3 &&
                      back->style == look.style, "style round trip");
            check(!w::decode_style(body, !server), "only relay can add a style member");
            for (std::size_t n = 0; n < body.size(); ++n)
                check(!w::decode_style(std::span(body).first(n), server), "style packet truncated");
        }
        check(w::valid_style({16, 4}) && !w::valid_style({16, 0, 0, 1}) &&
                  !w::valid_style({17}) && !w::valid_style({0, 5}) && !w::valid_style({0, 0, 1}) &&
                  !w::valid_style({0, 0, 0, 0, 0, 0, 0, 1}) && !w::valid_style({0, 0, 0, 0, 0, 0, 277}) &&
                  !w::valid_style({0, 0, 0, 0, 0, 0, 1, 277}), "only bounded, applicable styles are accepted");
        w::VrMessage hand{7, 0x102, 3, {}};
        hand.tracking.mask = 7;
        namespace e = dw4::engine;
        hand.tracking.pose[1] = e::quaternion_matrix(.5f, 0, 0, std::sqrt(.75f))*e::translation(-.2f, -.3f, -.4f);
        hand.tracking.pose[2] = e::quaternion_matrix(0, -.5f, 0, std::sqrt(.75f))*e::translation(.2f, -.3f, -.4f);
        for (const bool server : {false, true}) {
            const auto pose = golden(server ? "VR_POSE_OF" : "VR_POSE", w::encode_vr(hand, server));
            const auto back = w::decode_vr(pose, server);
            check(back && back->member == (server ? 7u : 0u) && back->inst == 0x102 && back->visit == 3 &&
                      w::encode_vr(*back, server) == pose, "VR pose round trip");
            check(!w::decode_vr(pose, !server), "only relay can add a member");
            for (std::size_t n = 0; n < pose.size(); ++n)
                check(!w::decode_vr(std::span(pose).first(n), server), "VR packet truncated");
        }
        std::vector<std::uint8_t> example(32);
        for (std::size_t n = 0; n < example.size(); ++n) example[n] = std::uint8_t(n + 1);
        golden("DIRECT_COOKIE", example);
        std::vector<std::uint8_t> peers = {7, 0, 0, 0, 2, 0, 0, 0, 0, 1, 1, 4, 192, 0, 2, 1, 0x45, 0x11};
        peers.insert(peers.end(), example.begin(), example.end());
        golden("DIRECT_PEERS", peers);
        check(w::decode_staff_op(bytes) == op, "STAFF_OP round trip");
        check(throws([&] { (void)w::decode_staff_op(std::span(bytes).first(29)); }), "a STAFF_OP of 29 bytes is refused");
        auto longer = bytes;
        longer.push_back(0);
        check(throws([&] { (void)w::decode_staff_op(longer); }), "a STAFF_OP of 31 bytes is refused");
        auto high = bytes;
        high[12] = 4;
        check(throws([&] { (void)w::decode_staff_op(high); }), "a STAFF_OP for slot 4 is refused");
        const w::StaffLoad request{7, 2, 0x01020304, 28};
        const w::StaffLoaded response{7, 2, 0x01020304, 1};
        check(w::decode_staff_load(golden("STAFF_LOAD", w::encode(request))) == request, "STAFF_LOAD round trip");
        check(w::decode_staff_loaded(golden("STAFF_LOADED", w::encode(response))) == response, "STAFF_LOADED round trip");
        const w::StaffDoneMsg done{5, 1, 2, 0x1234};
        const auto done_bytes = w::encode(done);
        golden("STAFF_DONE", done_bytes);
        check(w::decode_staff_done(done_bytes) == done, "STAFF_DONE round trip");
        check(done_bytes.size() == 10, "STAFF_DONE is 10 bytes");
        check(throws([&] { (void)w::decode_staff_done(std::span(done_bytes).first(9)); }), "a STAFF_DONE of 9 bytes is refused");
        auto done_longer = done_bytes;
        done_longer.push_back(0);
        check(throws([&] { (void)w::decode_staff_done(done_longer); }), "a STAFF_DONE of 11 bytes is refused");
        golden("JOIN_REQ staff", w::encode(w::JoinReq{1, 2, 1, 3, w::JoinKind::staff}));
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
        golden("TICK GO", tw.out);
        w::Reader tr{tw.out};
        check(w::read_tick(tr) == t, "GO round trip");
    }
    // OFFER: open with the notice (two entrants), the close.
    {
        w::Offer open{3, w::OfferOp::open, w::Offer::notice | w::Offer::late, {5, 9}, "dng204b1", 20, w::OfferClose::none};
        golden("OFFER open", w::encode(open));
        check(w::decode_offer(w::encode(open)) == open, "OFFER round trip");
        w::Offer closed{3, w::OfferOp::closed, 0, {5}, "dng204b2", 20, w::OfferClose::left};
        golden("OFFER closed", w::encode(closed));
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
        golden("WORLD_NOTICE go refused", w::encode(n));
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
        constexpr std::uint32_t flags = (1u << 25) | (1u << 13);
        auto report = barrier;
        report.stage = "dng310f2";
        report.bridge = 1u << 25;
        auto raw = w::encode(report);
        check(w::decode_barrier(raw).bridge == report.bridge && raw.back() == 0xba, "outgoing bridge report");
        raw.back() = 0xff;
        check(throws([&] { (void)w::decode_barrier(raw); }), "bad bridge tag");
        auto fresh = ok;
        fresh.wid = 17;
        fresh.bridge = flags;
        check(throws([&] { (void)w::encode(fresh); }), "bridge flags outside Dread Bridge");
        fresh.stage = "dng310f3";
        for (auto rates : {dw4::engine::BonusRates{}, kFestival}) {
            fresh.bonus = rates;
            const auto back = w::decode_barrier_ok(w::encode(fresh));
            check(back.bridge == flags && back.bonus == rates, "NEW bridge flags independent of bonus rates");
        }
        w::TickBody tick;
        auto& event = tick.events.emplace_back();
        event.kind = w::EventKind::bridge;
        event.bridge = flags;
        w::Writer out;
        w::write_tick(out, tick);
        w::Reader r{out.out};
        golden("TICK BRIDGE", out.out);
        check(w::read_tick(r) == tick, "JOIN bridge flags replay the relay's exact bytes");
        out.out.back() = 0;
        w::Reader bad{out.out};
        check(throws([&] { (void)w::read_tick(bad); }), "invalid bridge replay");
    }
    {
        auto active = ok;
        const auto festival = [] { // (the rates' 24 bytes, as in a BONUS event)
            w::TickBody tick;
            w::Event e;
            e.kind = w::EventKind::bonus;
            e.bonus = kFestival;
            tick.events = {e};
            w::Writer out;
            w::write_tick(out, tick);
            return std::vector<std::uint8_t>(out.out.begin() + 5, out.out.end());
        }();
        check(festival.size() == 24, "the rates are 24 bytes");
        check(ok2.bonus == dw4::engine::BonusRates{}, "no trailer resets event rates");
        for (auto decision : {w::Decision::new_instance, w::Decision::co_arrive}) {
            active.decision = decision;
            active.bonus = {};
            const auto neutral_size = w::encode(active).size();
            active.bonus = kFestival;
            auto body = w::encode(active);
            check(body.size() == neutral_size + 24 && hex(body).ends_with(hex(festival)) &&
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
    // NETSTAT (round 62).
    golden("NETSTAT", w::encode(w::NetStat{24, 6, 3, -2, 1000, 5, 7, w::NetStat::in_stream}));
    const auto netstat = w::decode_netstat(w::encode(w::NetStat{24, 6, 3, -2, 1000, 5, 7, 1}));
    check(netstat.rtt_ms == 24 && netstat.spread_ms == 6 && netstat.delay == 3 && netstat.margin_ms == -2 && netstat.sealed == 1000 &&
              netstat.filled == 5 && netstat.late == 7 && netstat.flags == 1,
          "NETSTAT round trip");
    check(std::uint8_t(w::Type::netstat) == 0x8F && std::string(w::type_name(w::Type::netstat)) == "NETSTAT", "NETSTAT type");
    // Round J (SEAMLESS.md 6.13.7).
    golden("STATEHASH", w::encode(w::StateHash{3, 4, 1200, 0x0123456789ABCDEFull, 17, 1}));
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
        // SNAPSHOT_ASK (protocol 50, round I1b's integration, W7e).
        check(std::uint8_t(w::Type::snapshot_ask) == 0x9C && std::string(w::type_name(w::Type::snapshot_ask)) == "SNAPSHOT_ASK", "SNAPSHOT_ASK is 0x9C");
        golden("SNAPSHOT_ASK", w::encode(w::SnapshotAsk{7, 3}));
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
        // The type registry (SEAMLESS.md 6.3): the numbers type_name knows are exactly these, and wire.json's "types" are
        // the relay's too (contract_tables). A number given twice does not compile (type_name's switch); a new type fails
        // this until it is entered here (round 62 review: round 60's PRESENCE2 on 0x8F).
        std::string known;
        for (int b = 0; b < 256; ++b)
            if (std::string(w::type_name(w::Type(b))) != "?") known += (known.empty() ? "" : " ") + std::string(w::type_name(w::Type(b)));
        check(known == "INPUT LOG HEADING BARRIER BARRIER_CHOICE SPLIT SNAPSHOT SNAPHASH READY JOIN_AT NETFP STATE INTENT STORY PRESENCE RESUME "
                       "RATE PONG BYE PRESENCE2 STATEHASH CHECKPOINT CHECKPOINT_BAD PLAN CHOICE INSTANCE_OP PARTY_OP REPORT CHAT_SEND STAFF_DONE GESTURE "
                       "RUN_TOTALS RUN_OP RUN_MARK STAFF_LOADED DIRECT_OPT VR_POSE SOCIAL STYLE WELCOME "
                       "SEALED LIVE JOIN_REQ BARRIER_OK BARRIER_WAIT STATE_DATA PRESENCE RESYNC STORY_ACK ROOM PING CLOSE ROSTER REASSIGN "
                       "NETSTAT PRESENCE2 OPTIONS CHECKPOINT_ASK INSTANCE_INFO WORLD_NOTICE MEMBER_INFO PARTY_STATE OFFER SNAPSHOT_ASK CHAT CHAT_RESULT "
                       "STAFF_OP FOLLOW GESTURE_OF LOOK_OF ENTRANCE_OF RUN_TOTALS_OF RUN_STATE STAFF_LOAD DIRECT_COOKIE DIRECT_PEERS VR_POSE_OF SOCIAL_OF STYLE_OF",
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
    golden("TICK", tw.out);
    golden("INPUT", w::encode(w::Input{7, 2, 99, {{0x8000, 1, 2, 3, 4}}}));
    golden("HEADING", w::encode(w::Heading{7, "stag0102", 3, 0xABCDull}));
    // (Protocol 49: the token, the plan id and the own settings appended.)
    golden("BARRIER", w::encode(w::Barrier{7, 2, 500, "dng101b1", 1, 3, 3, 0x1122334455667788ull, {9, 9}}));
    golden("STATE", w::encode(w::State{7, 3, 61, 5, 5, w::NotJoinable::boss}));
    golden("WELCOME", w::encode(w::Welcome{3, 41, 1, 0, w::Mode::hub, "", w::kNoTick, 0, 30, 0}));
    {
        w::Presence g{0, "stagml11", 9, 1.5f, -2.0f, 3.0f, 0.25f, 4, 99, 500, 600, 70, 80};
        g.clip = "runD";
        g.flags = w::Presence::loop | w::Presence::busy;
        g.warp = 7;
        g.sent_ms = 0x01020304u;
        g.weapon = "w_a1";
        golden("PRESENCE2", w::encode_presence2(g, false));
        // (Release 0.3.0, protocol 59: flag 4 away; the layout stays.)
        g.flags = w::Presence::away;
        golden("PRESENCE2 away", w::encode_presence2(g, false));
    }
    w::StateData small;
    small.purpose = w::StatePurpose::co_arrival;
    small.slot = 1;
    small.snapshot = {0xAA, 0xBB};
    small.forks = {{800, 2, w::SplitKind::exit, 1}};
    small.first = 0;
    small.ticks = {w::TickBody{}};
    golden("STATE_DATA body", w::encode_state_body(small));
    // STORY / STORY_ACK (SEAMLESS.md 8.3).
    w::Story story{7, 2, 12, {}};
    story.delta.phase = 3;
    story.delta.flags = {19, 392};
    story.delta.folder = {1};
    story.delta.counters = {{7, 4, 2, 1}};
    golden("STORY without an owner", w::encode(story));
    const auto story_back = w::decode_story(w::encode(story));
    check(story_back.inst == 7 && story_back.visit == 2 && story_back.revision == 12 && story_back.delta == story.delta, "STORY round trip");
    w::StoryAck ack;
    ack.revision = 13;
    ack.flags = w::StoryAck::answer;
    ack.refused = {{dw4::engine::StoryRefused::Kind::flag, 23, dw4::engine::StoryRefusal::not_story},
                   {dw4::engine::StoryRefused::Kind::phase, 5, dw4::engine::StoryRefusal::phase_jump}};
    golden("STORY_ACK without an owner", w::encode(ack));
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

    // A predicted input is measured at its first picture, even when it
    // was rerun many times. Its actual loss is known only at confirmation.
    NetStats instant;
    instant.sampled(1, 21, 1.0, 15, a);
    instant.predicted(1, 21, 1.002, 15, a);
    instant.presented(1.007);
    instant.predicted(1, 21, 1.018, 16, a);
    instant.presented(1.023);
    check(!instant.take_window().samples, "guesses do not add samples on their own");
    instant.executed(1, 21, 1.10, 21, b);
    instant.presented(1.12);
    const auto first = instant.take_window();
    check(first.samples == 1 && first.presented == 1 && first.dropped == 1 && first.steps_sum == 0 &&
              std::abs(first.exec_sum - 0.002) < 1e-9 && std::abs(first.present_sum - 0.007) < 1e-9,
          "first displayed prediction and the relay's actual fill");
    instant.sampled(1, 22, 2.0, 21, a);
    instant.predicted(1, 22, 2.001, 21, a);
    instant.cancel_predictions();
    instant.presented(2.01);
    instant.predicted(1, 22, 2.02, 22, b); // a different pad, no own sample shown
    instant.presented(2.03);
    instant.executed(1, 22, 2.08, 26, a);
    instant.presented(2.09);
    const auto missed = instant.take_window();
    check(missed.samples == 1 && missed.presented == 1 && !missed.dropped && missed.steps_sum == 5 &&
              std::abs(missed.exec_sum - 0.08) < 1e-9 && std::abs(missed.present_sum - 0.09) < 1e-9,
          "an abandoned picture and a different pad do not improve latency");
    instant.sampled(1, 23, 3.0, 27, a);
    instant.sampled(1, 24, 3.01, 28, b);
    instant.forget_from(1, 24);
    instant.executed(1, 23, 3.05, 30, a);
    instant.sampled(1, 24, 3.10, 31, a);
    instant.executed(1, 24, 3.10, 31, a, false);
    check(instant.take_window().dropped == 0 && instant.delayed_total().samples == 3,
          "lead keeps only the samples already shown and takes back the rest");

    check(first.input_ticks(8) == 0 && missed.input_ticks(8) == 5 && LatencyWindow{}.input_ticks(8) == 8,
          "rate actual execution when measured, otherwise use the server buffer");
    instant.roll_recent(3.2);
    check(instant.recent().samples != 0, "inputs belong to the rolling window");
    instant.clear_recent();
    check(!instant.recent().samples && instant.delayed_total().samples == 3, "new stage starts a fresh window only");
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

// The rest of the message types, one vector each: the game sends or reads
// every type of the registry but ROOM and ROSTER (the rooms' own, which it skips).
void other_messages() {
    const auto t = tick_with_events();
    golden("LOG", w::encode(w::Log{7, 2, 100, {{1, 0, 0, 0, 0}, {2, 0, 0, 0, 0}}}));
    golden("BARRIER_CHOICE", w::encode(w::BarrierChoice{7, w::Choice::alone}));
    golden("SPLIT", w::encode(w::Split{7, 2, 800, 0b10, w::SplitKind::in_stage}));
    golden("SNAPSHOT", w::encode(w::Chunk{7, 3, 5, 2, {1, 2, 3}}));
    golden("SNAPHASH", w::encode(w::SnapHash{7, 3, 0xdeadbeefcafef00dull}));
    w::Ready ready{7, 3, 120, 42, 4100, {5, 6}};
    golden("READY", w::encode(ready));
    ready.flags = w::Ready::from_checkpoint;
    golden("READY from a checkpoint", w::encode(ready));
    golden("JOIN_AT", w::encode(w::JoinAt{7, 3, 333}));
    golden("NETFP", w::encode(w::NetFp{7, 3, 60, 77}));
    golden("CHECKPOINT", w::encode(w::Checkpoint{3, 4, 1200, 9, 17, 10, 4, {1, 2, 3}}));
    golden("CHECKPOINT_BAD", w::encode(w::CheckpointBad{1, 2, 3, w::CheckpointBadReason::topology, "journal"}));
    golden("CHECKPOINT_ASK", w::encode(w::CheckpointAsk{1, 2, 0, w::CheckpointAsk::periodic}));
    golden("PRESENCE", w::encode(w::Presence{0, "stagml11", 9, 1.5f, -2.0f, 3.0f, 0.25f, 4, 99, 500, 600, 70, 80}, false));
    golden("RATE", w::encode(std::uint32_t(4321)));
    golden("PONG", w::encode(w::Pong{5, 123}));
    golden("BYE", w::encode(w::Bye{1}));
    golden("SEALED", w::encode(w::Ticks{7, 3, 10, {t, w::TickBody{}}}));
    golden("LIVE", w::encode(w::Ticks{7, 3, 11, {w::TickBody{}}}));
    golden("BARRIER_WAIT", w::encode(w::BarrierWait{7, w::WaitReason::boss_lock, 12, {"kim", "lee"}, w::BarrierWait::choice_needed}));
    golden("STATE_DATA", w::encode(w::Chunk{7, 3, 9, 4, {1, 2, 3, 4}}));
    golden("RESYNC", w::encode(w::InstVisit{4, 5}));
    golden("PING", w::encode(w::Ping{9, 1000, -2, 3}));
    golden("CLOSE", w::encode(w::Close{w::CloseReason::kicked, "bye"}));
    golden("REASSIGN", w::encode(w::Reassign{4, 5, 9, 1200, w::Mode::solo, 1}));
    w::StateData body; // (codec 2)
    body.purpose = w::StatePurpose::join;
    body.slot = 1;
    body.snapshot = {0xAA, 0xBB};
    body.load_ticks = {w::TickBody{}, t};
    body.checkpoint_tick = body.first = 650;
    body.checkpoint_hash = 0xBEEF;
    body.checkpoint_flags = 1;
    body.checkpoint = std::vector<std::uint8_t>{0, 1, 2};
    body.ticks = {w::TickBody{}};
    golden("STATE_DATA body with a checkpoint", w::encode_state_body(body));
    // The welcome's flags, as the relay's WelcomeMsg counts them.
    golden("WELCOME back", w::encode(w::Welcome{3, 41, 2, 1, w::Mode::sealed, "dng101b1", 1200, 4, 30,
                                                std::uint8_t(w::Welcome::resumable | w::Welcome::presence_v2 | w::Welcome::checkpoints | w::Welcome::world |
                                                             w::Welcome::seat_held | w::Welcome::staff | w::Welcome::equip_any),
                                                7, 2}));
}

// Release 0.4.0 (protocol 63) keeps the gesture and dungeon result messages of the protocol 62 development build.
void round_040_messages() {
    const auto sent = [](const std::string& name, const w::GestureWire& m) { check(w::decode_gesture(golden(name, w::encode(m))) == m, name + " decodes"); };
    sent("GESTURE", {2, 1, 0x102, 3, 1000});
    sent("GESTURE stop", {0, 0, 0x102, 3, 1200});
    const auto passed = [](const std::string& name, const w::GestureOf& m) { check(w::decode_gesture_of(golden(name, w::encode(m))) == m, name + " decodes"); };
    passed("GESTURE_OF", {7, 1, 2, 1, 0x102, 3, 1000, 0});
    passed("GESTURE_OF stop", {7, 1, 0, 0, 0x102, 3, 1200, 0});
    passed("GESTURE_OF refused", {7, 1, w::GestureOf::refused, 1, 0x102, 3, 1000, w::GestureOf::too_fast});
    // (The relay counts an op or a number it does not know and goes on: a bad gesture never costs the link.)
    check(w::decode_gesture(unhex("63" "ff" "02010000" "03000000" "e8030000")).op == 0x63, "an unknown GESTURE op decodes");
    const w::RunTotals row{0x102, 3, "dng103", 54321, w::RunTotals::from_start, 2, 123456, 87, 9999};
    check(w::decode_run_totals(golden("RUN_TOTALS", w::encode(row))) == row, "RUN_TOTALS decodes");
    const w::LookOf style{7, 0x153};
    const w::EntranceOf entrance{7};
    check(w::decode_look_of(golden("LOOK_OF", w::encode(style))) == style, "LOOK_OF decodes");
    check(w::decode_entrance_of(golden("ENTRANCE_OF", w::encode(entrance))) == entrance, "ENTRANCE_OF decodes");
    check(throws([] { (void)w::decode_look_of(unhex("07000000")); }) &&
              throws([] { (void)w::decode_entrance_of(unhex("0700000000")); }), "look messages require their exact length");
    const w::RunTotalsOf of{7, 1, row};
    check(w::decode_run_totals_of(golden("RUN_TOTALS_OF", w::encode(of))) == of, "RUN_TOTALS_OF decodes");
    check(w::encode(row).size() == 33, "RUN_TOTALS is 26 bytes and the dungeon");
    check(throws([&] { auto bad = row; bad.players = 5; (void)w::encode(bad); }) && throws([&] { auto bad = row; bad.dungeon.clear(); (void)w::encode(bad); }),
          "a row the relay refuses is not sent");
    check(std::uint8_t(w::Type::gesture) == 0x21 && std::uint8_t(w::Type::run_totals) == 0x22 && std::uint8_t(w::Type::gesture_of) == 0xA1 &&
              std::uint8_t(w::Type::run_totals_of) == 0xA5, "gesture and result message IDs have stayed the same since protocol 62");
}

// What wire.json's "refused" lists: payloads neither decoder may take.
void refused_payloads() {
    using Payload = std::vector<std::uint8_t>;
    const std::map<std::string, std::function<void(const Payload&)>> decoders{
        {"CHAT", [](const Payload& p) { (void)w::decode_chat(p); }},
        {"CHAT_SEND", [](const Payload& p) { (void)w::decode_chat_send(p); }},
        {"CHOICE", [](const Payload& p) { (void)w::decode_choice(p); }},
        {"FOLLOW", [](const Payload& p) { (void)w::decode_follow(p); }},
        {"GESTURE", [](const Payload& p) { (void)w::decode_gesture(p); }},
        {"GESTURE_OF", [](const Payload& p) { (void)w::decode_gesture_of(p); }},
        {"HEADING", [](const Payload& p) { (void)w::decode_heading(p); }},
        {"INSTANCE_OP", [](const Payload& p) { (void)w::decode_instance_op(p); }},
        {"JOIN_REQ", [](const Payload& p) { (void)w::decode_join_req(p); }},
        {"OFFER", [](const Payload& p) { (void)w::decode_offer(p); }},
        {"PARTY_OP", [](const Payload& p) { (void)w::decode_party_op(p); }},
        {"PARTY_STATE", [](const Payload& p) { (void)w::decode_party_state(p); }},
        {"PLAN", [](const Payload& p) { (void)w::decode_plan(p); }},
        {"REPORT", [](const Payload& p) { (void)w::decode_report(p); }},
        {"RUN_TOTALS", [](const Payload& p) { (void)w::decode_run_totals(p); }},
        {"RUN_TOTALS_OF", [](const Payload& p) { (void)w::decode_run_totals_of(p); }},
        {"SNAPSHOT_ASK", [](const Payload& p) { (void)w::decode_snapshot_ask(p); }},
        {"STAFF_LOAD", [](const Payload& p) { (void)w::decode_staff_load(p); }},
        {"STAFF_LOADED", [](const Payload& p) { (void)w::decode_staff_loaded(p); }},
        {"STAFF_DONE", [](const Payload& p) { (void)w::decode_staff_done(p); }},
        {"STAFF_OP", [](const Payload& p) { (void)w::decode_staff_op(p); }},
        {"STATE", [](const Payload& p) { (void)w::decode_state(p); }},
        {"TICK", [](const Payload& p) {
             w::Reader r{p};
             (void)w::read_tick(r);
             if (!r.done()) throw w::WireError("bytes after the tick record");
         }},
    };
    for (const auto& [type, cases] : contract.refused()) {
        const auto decode = decoders.find(type);
        check(decode != decoders.end(), "wire.json's refused " + type + ": no decoder here");
        for (const auto& [why, bytes] : cases)
            check(throws([&] { decode->second(unhex(bytes)); }), "wire.json's refused " + type + " \"" + why + "\" is taken: " + bytes);
    }
    for (const auto& [type, decode] : decoders) check(contract.refused().contains(type), "wire.json has no refused " + type);
}

// The numbers and names both sides have a table of.
void contract_tables() {
    contract.protocol(dw4::game::kOnlineProtocol);
    check(contract.minimum() > 0 && contract.minimum() <= contract.protocol(), "wire.json: the lowest protocol the relay admits is not above the protocol");
    std::map<std::string, std::string> types;
    for (int b = 0; b < 256; ++b) {
        const std::string name = w::type_name(w::Type(b));
        if (name == "?") continue;
        types[std::string("0x") + "0123456789ABCDEF"[b >> 4] + "0123456789ABCDEF"[b & 15]] = name;
        const auto& used = contract.used();
        const auto at = used.lower_bound(name);
        check(name == "ROOM" || name == "ROSTER" || (at != used.end() && (*at == name || at->starts_with(name + " "))), "no vector of a " + name);
    }
    contract.types(types);
    contract.limits({
        {"carryBytes", w::kMaxCarry},
        {"chatCommandChars", w::kChatCommandChars},
        {"chatLineChars", w::kChatLineChars},
        {"chatNameChars", w::kChatNameChars},
        {"chatNoticeChars", w::kChatNoticeChars},
        {"chatTextBytes", w::kChatMaxTextBytes},
        {"chunkBytes", w::kStateChunk},
        {"frameBytes", w::kMaxFrame},
        {"gestureBurst", w::kGestureBurst},
        {"gestureFirstExtra", w::kGestureFirstExtra},
        {"gestureMaxAhead", w::kGestureMaxAhead},
        {"goExpiryTicks", dw4::engine::kGoExpiryTicks},
        {"inputPads", w::kMaxInputPads},
        {"logPads", w::kMaxLogPads},
        {"optionRows", w::Options::kMaxRows},
        {"partyMembers", w::kPartyMaxMembers},
        {"partyStageChars", w::kPartyStageChars},
        {"presenceClipChars", w::kMaxClip},
        {"presenceVersion", w::kPresenceVersion},
        {"presenceWeaponChars", w::kMaxWeapon},
        {"readyCheckTicks", w::kReadyCheckTicks},
        {"runDungeonChars", w::kRunDungeonChars},
        {"runTotalsSeconds", w::kRunTotalsSeconds},
        {"staffEventBytes", w::kStaffEventBytes},
        {"guestLevelBytes", w::kGuestLevelBytes},
        {"stageNameChars", w::kMaxStage},
        {"storyLines", w::kMaxStoryLines},
    });
    contract.reserved_names(api::reserved_user_names());
    RoomSettings chosen;
    chosen.difficulty = 1;
    chosen.camera_mode = 1;
    chosen.light_mode = 0;
    chosen.run = {4242, 2, 281};
    const auto entry = [](const RoomSettings& s) { // (protocol 44 and data 123 are the vector's, not today's)
        char text[19];
        std::snprintf(text, sizeof text, "0x%016llx", static_cast<unsigned long long>(settings_hash(s, dw4::game::kOnlineProtocol, 123)));
        return std::pair<std::string, std::string>(settings_hash_text(s, dw4::game::kOnlineProtocol, 123), text);
    };
    contract.settings_hash({{"chosen", entry(chosen)}, {"default", entry(RoomSettings{})}});
}

// (No comparison of the text's line ends here: the ctest "contract" is about the file's bytes.)
std::string read_text(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot read " + path.string());
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

} // namespace

// dw4_online_wire_tests [WIRE.JSON]: the checks; --write [WIRE.JSON]: the file anew from the game's code (its "minimum" and
// "refused" stay, a new vector gets the name its golden() has here). Afterwards the manifest: tests/contract_check.cmake.
int main(int argc, char** argv) {
    try {
        std::vector<std::string> args(argv + 1, argv + argc);
        const bool write = !args.empty() && args[0] == "--write";
        if (write) args.erase(args.begin());
        if (args.size() > 1) throw std::runtime_error("usage: dw4_online_wire_tests [--write] [data/online/wire.json]");
        const std::filesystem::path file = args.empty() ? std::filesystem::path(DW4_SOURCE_DIR) / "data/online/wire.json" : std::filesystem::path(args.back());
        contract.load(read_text(file), write);
        const auto timed = json::parse(read_text(std::filesystem::path(DW4_SOURCE_DIR) / "data/online/timed_runs.json"));
        check(timed && (*timed)["protocol"].u64() == dw4::game::kOnlineProtocol, "timed runs contract");
        const auto& caps = (*timed)["rushCaps"].items;
        check(caps.size() == dw4::engine::timed::caps.size(), "one Boss Rush cap per difficulty");
        for (std::size_t i = 0; i < caps.size(); ++i)
            check(caps[i].u64() == std::uint64_t(dw4::engine::timed::caps.at(i)), "Boss Rush caps match relay");
        const auto packet = [&](const char* name) { return unhex((*timed)[name].str().value_or("")); };
        check(w::encode_frame(w::Type::run_op, golden("RUN_OP", w::encode(w::RunOp{1, 2, 20270104}))) == packet("runOp"), "RUN_OP frame");
        const w::RunMark run_mark{42, 7, 9, 1245, 2, 2, 1, 0x0123456789abcdefull};
        check(w::encode_frame(w::Type::run_mark, golden("RUN_MARK", w::encode(run_mark))) == packet("runMark"), "RUN_MARK frame");
        const auto frame = packet("runState");
        check(frame.size() > 5 && frame.front() == std::uint8_t(w::Type::run_state), "RUN_STATE header");
        const auto payload = std::span(frame).subspan(5);
        const auto state = w::decode_run_state(golden("RUN_STATE", std::vector<std::uint8_t>(payload.begin(), payload.end())));
        check(state.state == 3 && state.kind == 2 && state.id == 42 && state.week == 20270104 && state.course == 4 &&
              state.difficulty == 1 && state.cap == 50 && state.seed == 123456 && state.enemies == 0 &&
              state.players == 3 && state.milliseconds == 0 && state.text == "Go", "RUN_STATE payload");
        auto ultimate = packet("runStateUltimate");
        check(ultimate.size() == frame.size() && ultimate.front() == std::uint8_t(w::Type::run_state), "Ultimate RUN_STATE header");
        const auto decode_ultimate = [&] { return w::decode_run_state(std::span(ultimate).subspan(5)); };
        const auto weekly = decode_ultimate();
        check(weekly.difficulty == 3 && weekly.cap == 125 && weekly.kind == 2 && weekly.course == 4 && weekly.players == 3,
              "Ultimate weekly start");
        constexpr std::size_t kind_byte = 6, course_byte = 15, difficulty_byte = 16, cap_byte = 17;
        ultimate[cap_byte] = 126;
        check(throws(decode_ultimate), "Ultimate weekly cap over 125");
        ultimate[cap_byte] = 125;
        ultimate[difficulty_byte] = 4;
        check(throws(decode_ultimate), "unknown weekly difficulty");
        ultimate[difficulty_byte] = 3;
        ultimate[kind_byte] = 1;
        ultimate[course_byte] = 2;
        check(decode_ultimate().kind == 1, "Ultimate All Story Bosses start");
        ultimate[cap_byte] = 90;
        check(throws(decode_ultimate), "Very Hard cap on Ultimate Boss Rush");
        ultimate[course_byte] = 115;
        ultimate[cap_byte] = 0;
        std::fill(ultimate.begin() + 11, ultimate.begin() + 15, std::uint8_t{}); // no week
        check(throws(decode_ultimate), "no multiplayer practice approval");
        ultimate[26] = 1; // players
        check(decode_ultimate().course == 115, "one unranked practice arena");
        ultimate[course_byte] = 116;
        check(throws(decode_ultimate), "unknown practice arena");
        ultimate[course_byte] = 1;
        check(throws(decode_ultimate), "ranked run still requires a cap");
        for (std::size_t n = 0; n < payload.size(); ++n)
            check(throws([&] { (void)w::decode_run_state(payload.first(n)); }), "RUN_STATE truncated");
        check(!w::encode(w::RunMark{42, 7, 9, 1, 14, 2, 0, 0}).empty(), "last All Story Bosses arena");
        check(throws([] { (void)w::encode(w::RunMark{42, 7, 9, 1, 15, 2, 0, 0}); }), "no sixteenth arena");
        check(throws([] { (void)w::encode(w::RunOp{3, 1, 0}); }), "invite without run id");
        const auto looks = json::parse(read_text(std::filesystem::path(DW4_SOURCE_DIR) / "data/online/looks.json"));
        check(looks && (*looks)["format"].str() == "dw4-looks/1", "the look contract");
        const auto& bits = (*looks)["bits"];
        check(bits["randomizer"].u64() == look::randomizer && bits["extrasSelf"].u64() == look::extras &&
              bits["firstChoiceSelf"].u64() == look::first_choice && bits["symbol"].u64() == 6 &&
              bits["colour"].u64() == 56 && bits["floor"].u64() == 192 &&
              bits["symbolHigh"].u64() == look::symbol_high && bits["colourHigh"].u64() == look::colour_high &&
              bits["floorHigh"].u64() == look::floor_high && bits["entrance"].u64() == look::entrance_mask &&
              bits["staffSelf"].u64() == look::staff_extras, "public and private look bits");
        const auto& symbols = (*looks)["symbols"].items;
        check(symbols.size() == look::symbols.size(), "number of symbols");
        for (std::size_t n = 0; n < symbols.size(); ++n)
            check(symbols[n].str().value_or("") == look::symbols[n], "the website's symbol names");
        const auto& floor = (*looks)["floor"].items;
        const auto& arrivals = (*looks)["entrances"].items;
        const auto options = [&](const char* key, const auto& names) {
            const auto& values = (*looks)[key].items;
            check(values.size() == names.size(), "number of cosmetic options");
            for (std::size_t n = 0; n < values.size(); ++n)
                check(values[n].str().value_or("") == names[n], "shared cosmetic option name");
        };
        check(floor.size() == 6 && floor[5].str() == "Data Bloom", "extended floor ids");
        options("floor", look::floors);
        options("frames", look::frames);
        options("patterns", look::patterns);
        options("entrances", look::arrivals);
        check(arrivals.size() == 4 && arrivals[0].str() == "Off" && arrivals[1].str() == "Standard" &&
              arrivals[2].str() == "Sunburst" && arrivals[3].str() == "Thunder Gate", "entrance ids");
        // A public look must never set a relation bit in a list or grant
        // gestures. Exercise every combination independently of the server.
        for (unsigned mark = 1; mark <= 5; ++mark) {
            for (unsigned tint = 1; tint <= 8; ++tint) {
                for (unsigned ground = 0; ground <= 5; ++ground) {
                    for (unsigned entry = 0; entry <= 3; ++entry) {
                        const auto style = 1u | ((mark & 3) << 1) | ((tint & 7) << 3) | ((ground & 3) << 6) |
                                           ((mark >> 2) << 10) | ((tint >> 3) << 11) | ((ground >> 2) << 12) | (entry << 13);
                        check(look::symbol(style) == int(mark) && look::colour(style) == int(tint) &&
                              look::floor(style) == int(ground) && look::entrance(style) == int(entry), "decode all look fields");
                        check(look::public_style(style | look::self_flags | 0xFFFF0000u) == style &&
                              look::visible(style, false, false) == 1, "strip grants and local list flags, keep R when hidden");
                    }
                }
            }
        }
        const auto& palette = (*looks)["colours"].items;
        check(palette.size() + 1 == look::inks.size(), "number of colours");
        for (std::size_t n = 0; n < palette.size(); ++n) {
            const auto& entry = palette[n].items;
            check(entry.size() == 2 && entry[0].str().value_or("") == look::colours[n + 1], "the website's colour names");
            const auto rgba = std::uint32_t(std::stoul(entry[1].str().value_or("0"), nullptr, 16)) * 256u + 255u;
            check(rgba == look::inks[n + 1], "exact RGB values used by the shared colour distance tests");
        }
        pads();
        messages();
        form_permissions();
        other_messages();
        round_040_messages();
        refused_payloads();
        contract_tables();
        contract.finish();
        if (write) {
            std::ofstream out(file, std::ios::binary);
            out << contract.render();
            if (!out.flush()) throw std::runtime_error("cannot write " + file.string());
            std::cout << "wrote " << file.string() << ": " << contract.used().size() << " vectors\n";
            return 0;
        }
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
