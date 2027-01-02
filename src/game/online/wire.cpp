#include "wire.hpp"
#include "dw4/engine/bridge_flags.hpp"
#include "dw4/engine/difficulty.hpp"
#include "dw4/engine/timed_run.hpp"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cstring>

namespace dw4::game::online::wire {

const char* type_name(Type type) noexcept {
    switch (type) {
    case Type::input: return "INPUT";
    case Type::log: return "LOG";
    case Type::heading: return "HEADING";
    case Type::barrier: return "BARRIER";
    case Type::barrier_choice: return "BARRIER_CHOICE";
    case Type::split: return "SPLIT";
    case Type::snapshot: return "SNAPSHOT";
    case Type::snaphash: return "SNAPHASH";
    case Type::ready: return "READY";
    case Type::join_at: return "JOIN_AT";
    case Type::netfp: return "NETFP";
    case Type::state: return "STATE";
    case Type::intent: return "INTENT";
    case Type::story: return "STORY";
    case Type::presence: return "PRESENCE";
    case Type::resume: return "RESUME";
    case Type::rate: return "RATE";
    case Type::pong: return "PONG";
    case Type::bye: return "BYE";
    case Type::presence2: return "PRESENCE2";
    case Type::statehash: return "STATEHASH";
    case Type::checkpoint: return "CHECKPOINT";
    case Type::checkpoint_bad: return "CHECKPOINT_BAD";
    case Type::checkpoint_ask: return "CHECKPOINT_ASK";
    case Type::snapshot_ask: return "SNAPSHOT_ASK";
    case Type::chat_send: return "CHAT_SEND";
    case Type::vr_pose: return "VR_POSE";
    case Type::vr_pose_of: return "VR_POSE_OF";
    case Type::social: return "SOCIAL";
    case Type::social_of: return "SOCIAL_OF";
    case Type::style: return "STYLE";
    case Type::style_of: return "STYLE_OF";
    case Type::direct_opt: return "DIRECT_OPT";
    case Type::direct_cookie: return "DIRECT_COOKIE";
    case Type::direct_peers: return "DIRECT_PEERS";
    case Type::staff_load: return "STAFF_LOAD";
    case Type::staff_loaded: return "STAFF_LOADED";
    case Type::staff_done: return "STAFF_DONE";
    case Type::chat: return "CHAT";
    case Type::chat_result: return "CHAT_RESULT";
    case Type::staff_op: return "STAFF_OP";
    case Type::instance_op: return "INSTANCE_OP";
    case Type::report: return "REPORT";
    case Type::party_op: return "PARTY_OP";
    case Type::party_state: return "PARTY_STATE";
    case Type::follow: return "FOLLOW";
    case Type::gesture: return "GESTURE";
    case Type::gesture_of: return "GESTURE_OF";
    case Type::run_totals: return "RUN_TOTALS";
    case Type::run_op: return "RUN_OP";
    case Type::run_mark: return "RUN_MARK";
    case Type::run_state: return "RUN_STATE";
    case Type::look_of: return "LOOK_OF";
    case Type::entrance_of: return "ENTRANCE_OF";
    case Type::run_totals_of: return "RUN_TOTALS_OF";
    case Type::plan: return "PLAN";
    case Type::choice: return "CHOICE";
    case Type::options: return "OPTIONS";
    case Type::instance_info: return "INSTANCE_INFO";
    case Type::world_notice: return "WORLD_NOTICE";
    case Type::member_info: return "MEMBER_INFO";
    case Type::offer: return "OFFER";
    case Type::welcome: return "WELCOME";
    case Type::sealed: return "SEALED";
    case Type::live: return "LIVE";
    case Type::join_req: return "JOIN_REQ";
    case Type::barrier_ok: return "BARRIER_OK";
    case Type::barrier_wait: return "BARRIER_WAIT";
    case Type::state_data: return "STATE_DATA";
    case Type::presence_of: return "PRESENCE";
    case Type::resync: return "RESYNC";
    case Type::story_ack: return "STORY_ACK";
    case Type::room: return "ROOM";
    case Type::ping: return "PING";
    case Type::close: return "CLOSE";
    case Type::roster: return "ROSTER";
    case Type::presence2_of: return "PRESENCE2";
    case Type::reassign: return "REASSIGN";
    case Type::netstat: return "NETSTAT";
    }
    return "?";
}

// ---- writer / reader
void Writer::u16(std::uint16_t v) {
    out.push_back(std::uint8_t(v));
    out.push_back(std::uint8_t(v >> 8));
}
void Writer::u32(std::uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(std::uint8_t(v >> (8 * i)));
}
void Writer::u64(std::uint64_t v) {
    for (int i = 0; i < 8; ++i) out.push_back(std::uint8_t(v >> (8 * i)));
}
void Writer::f32(float v) { u32(std::bit_cast<std::uint32_t>(v)); }
void Writer::str8(std::string_view v) {
    if (v.size() > 255) throw WireError("string longer than 255 bytes");
    u8(std::uint8_t(v.size()));
    out.insert(out.end(), v.begin(), v.end());
}
void Writer::text16(std::string_view v) {
    if (v.size() > kChatMaxTextBytes) throw WireError("chat text longer than 800 bytes");
    if (!decode_utf8(v)) throw WireError("chat text is not UTF-8");
    u16(std::uint16_t(v.size()));
    out.insert(out.end(), v.begin(), v.end());
}
void Writer::blob(std::span<const std::uint8_t> v) {
    u32(std::uint32_t(v.size()));
    raw(v);
}
void Writer::pad(const WirePad& p) {
    const std::size_t at = out.size();
    out.resize(at + kWirePadBytes);
    write_pad(out.data() + at, p);
}

void Reader::need(std::size_t n) const {
    if (n > in.size() - at) throw WireError("short message");
}
std::uint8_t Reader::u8() {
    need(1);
    return in[at++];
}
std::uint16_t Reader::u16() {
    need(2);
    const std::uint16_t v = std::uint16_t(in[at] | (in[at + 1] << 8));
    at += 2;
    return v;
}
std::uint32_t Reader::u32() {
    need(4);
    std::uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= std::uint32_t(in[at + std::size_t(i)]) << (8 * i);
    at += 4;
    return v;
}
std::uint64_t Reader::u64() {
    need(8);
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= std::uint64_t(in[at + std::size_t(i)]) << (8 * i);
    at += 8;
    return v;
}
float Reader::f32() { return std::bit_cast<float>(u32()); }
std::string Reader::str8(std::size_t limit) {
    const std::size_t n = u8();
    if (n > limit) throw WireError("string too long");
    need(n);
    std::string s(reinterpret_cast<const char*>(in.data() + at), n);
    for (const char c : s)
        if (c < 0x20 || c > 0x7E) throw WireError("string is not printable ASCII");
    at += n;
    return s;
}
std::string Reader::text16(std::size_t limit) {
    const std::size_t n = u16();
    if (n > limit) throw WireError("chat text too long");
    need(n);
    std::string s(reinterpret_cast<const char*>(in.data() + at), n);
    if (!decode_utf8(s)) throw WireError("chat text is not UTF-8");
    at += n;
    return s;
}
std::vector<std::uint8_t> Reader::blob(std::size_t limit) {
    const std::size_t n = u32();
    if (n > limit) throw WireError("blob too large");
    need(n);
    std::vector<std::uint8_t> v(in.begin() + std::ptrdiff_t(at), in.begin() + std::ptrdiff_t(at + n));
    at += n;
    return v;
}
std::vector<std::uint8_t> Reader::rest() {
    std::vector<std::uint8_t> v(in.begin() + std::ptrdiff_t(at), in.end());
    at = in.size();
    return v;
}
WirePad Reader::pad() {
    need(kWirePadBytes);
    const WirePad p = read_pad(in.data() + at);
    at += kWirePadBytes;
    return p;
}
void Reader::end() const {
    if (!done()) throw WireError("trailing bytes in message");
}

// ---- handshake
std::string hello_line(std::string_view ticket, std::uint32_t protocol, std::uint64_t data_hash, std::uint64_t settings_hash) {
    char hex[17];
    for (int i = 0; i < 16; ++i) hex[i] = "0123456789abcdef"[(settings_hash >> (60 - 4 * i)) & 0xF];
    hex[16] = 0;
    return "DW4R2 " + std::string(ticket) + " " + std::to_string(protocol) + " " + std::to_string(data_hash) + " " + hex + "\n";
}

namespace {
std::vector<std::string_view> words(std::string_view line) {
    std::vector<std::string_view> out;
    std::size_t at = 0;
    while (at < line.size()) {
        while (at < line.size() && line[at] == ' ') ++at;
        const std::size_t start = at;
        while (at < line.size() && line[at] != ' ') ++at;
        if (at > start) out.push_back(line.substr(start, at - start));
    }
    return out;
}
template <class T> bool number(std::string_view text, T& value, int base = 10) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, base);
    return error == std::errc{} && end == text.data() + text.size();
}
} // namespace

std::optional<HelloAnswer> parse_hello_answer(std::string_view line) {
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    const auto w = words(line);
    HelloAnswer answer;
    if (w.size() == 3 && w[0] == "OK" && number(w[1], answer.member_id) && number(w[2], answer.server_time_ms)) {
        answer.ok = true;
        return answer;
    }
    if (w.size() == 2 && w[0] == "ERR") {
        answer.error = std::string(w[1]);
        return answer;
    }
    return std::nullopt;
}

std::optional<Hello> parse_hello(std::string_view line) {
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    const auto w = words(line);
    Hello hello;
    if (w.size() != 5 || w[0] != "DW4R2") return std::nullopt;
    hello.ticket = std::string(w[1]);
    if (!number(w[2], hello.protocol) || !number(w[3], hello.data_hash) || !number(w[4], hello.settings_hash, 16)) return std::nullopt;
    return hello;
}

// ---- framing
std::vector<std::uint8_t> encode_frame(Type type, std::span<const std::uint8_t> payload) {
    if (payload.size() > kMaxFrame) throw WireError("frame above 1 MiB");
    Writer w;
    w.out.reserve(payload.size() + 5);
    w.u8(std::uint8_t(type));
    w.u32(std::uint32_t(payload.size()));
    w.raw(payload);
    return std::move(w.out);
}

void FrameReader::feed(std::span<const std::uint8_t> bytes) {
    if (at_ > 0 && at_ == buffer_.size()) {
        buffer_.clear();
        at_ = 0;
    } else if (at_ > 65536) {
        buffer_.erase(buffer_.begin(), buffer_.begin() + std::ptrdiff_t(at_));
        at_ = 0;
    }
    buffer_.insert(buffer_.end(), bytes.begin(), bytes.end());
}

std::optional<Frame> FrameReader::next() {
    if (buffer_.size() - at_ < 5) return std::nullopt;
    const std::uint8_t* p = buffer_.data() + at_;
    const std::uint32_t length = std::uint32_t(p[1]) | (std::uint32_t(p[2]) << 8) | (std::uint32_t(p[3]) << 16) | (std::uint32_t(p[4]) << 24);
    if (length > kMaxFrame) throw WireError("frame above 1 MiB");
    if (buffer_.size() - at_ < 5 + std::size_t(length)) return std::nullopt;
    Frame frame{Type(p[0]), std::vector<std::uint8_t>(p + 5, p + 5 + length)};
    at_ += 5 + std::size_t(length);
    return frame;
}

// ---- checks
namespace {
void check_mask(std::uint8_t mask) {
    if (mask & 0xF0) throw WireError("slot mask above slot 3");
}
void check_stage(const std::string& stage, bool allow_empty) {
    if (stage.empty() ? !allow_empty : stage.size() > kMaxStage) throw WireError("bad stage name");
    for (const char c : stage)
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) throw WireError("bad stage name");
}
std::string stage_of(Reader& r, bool allow_empty) {
    auto s = r.str8(kMaxStage);
    check_stage(s, allow_empty);
    return s;
}
void put_stage(Writer& w, const std::string& stage, bool allow_empty) {
    check_stage(stage, allow_empty);
    w.str8(stage);
}
void check_pad(const WirePad& p) {
    auto ok = [](std::int8_t v) { return v >= -kStickSteps && v <= kStickSteps; };
    if (!ok(p.lx) || !ok(p.ly) || !ok(p.rx) || !ok(p.ry)) throw WireError("stick value outside the GameCube range");
}
std::vector<WirePad> read_pads(Reader& r, std::size_t count, std::size_t max) {
    if (count < 1 || count > max) throw WireError("pad count out of range");
    std::vector<WirePad> pads(count);
    for (auto& p : pads) {
        p = r.pad();
        check_pad(p);
    }
    return pads;
}
} // namespace

// ---- the settings block (protocol 49)
bool valid_run(const engine::randomizer::Run& run, bool personal) {
    return engine::randomizer::online_run(run, personal);
}

static void write_run(Writer& w, const engine::randomizer::Run& run, bool personal) {
    if (!valid_run(run, personal)) throw WireError("invalid Randomizer rules");
    w.u8(run.rules);
    w.u32(run.seed);
    w.u32(run.options);
}

static engine::randomizer::Run read_run(Reader& r, bool personal) {
    const auto rules = r.u8();
    const engine::randomizer::Run run{r.u32(), rules, r.u32()};
    if (!valid_run(run, personal)) throw WireError("invalid Randomizer rules");
    return run;
}

void write_settings(Writer& w, const Settings& s) {
    w.u8(s.difficulty);
    w.u8(s.camera);
    w.u8(s.light);
    w.u8(1);
    write_run(w, s.run, false);
}
Settings read_settings(Reader& r) {
    Settings s;
    s.difficulty = r.u8();
    s.camera = r.u8();
    s.light = r.u8();
    s.fast = r.u8();
    s.run = read_run(r, false);
    if (s.difficulty > engine::kMaxDifficulty || s.camera > 1 || s.light > 1 || s.fast > 1) throw WireError("settings out of range");
    s.fast = 1;
    return s;
}

static void write_bridge(Writer& w, std::uint32_t bits) {
    if (!bits || (bits & ~engine::kBridgeMask)) throw WireError("invalid bridge flags");
    w.u32(engine::kBridgeTag | bits);
}

static std::uint32_t read_bridge(Reader& r) {
    const auto value = r.u32();
    if ((value & ~engine::kBridgeMask) != engine::kBridgeTag || !(value & engine::kBridgeMask))
        throw WireError("invalid bridge flags");
    return value & engine::kBridgeMask;
}

static void write_bonus(Writer& w, const engine::BonusRates& b) {
    if (!b.valid()) throw WireError("invalid event rates");
    w.u16(b.exp);
    w.u16(b.bits);
    w.u16(b.drop);
    w.u16(b.xdata);
    for (const auto chance : b.color) w.u16(chance);
    w.u16(b.mods);
    w.u8(b.mods_min);
    w.u8(b.party);
    w.u8(b.boss);
    w.u8(b.flags);
}

static engine::BonusRates read_bonus(Reader& r) {
    engine::BonusRates b;
    b.exp = r.u16();
    b.bits = r.u16();
    b.drop = r.u16();
    b.xdata = r.u16();
    for (auto& chance : b.color) chance = r.u16();
    b.mods = r.u16();
    b.mods_min = r.u8();
    b.party = r.u8();
    b.boss = r.u8();
    b.flags = r.u8();
    if (!b.valid()) throw WireError("invalid event rates");
    return b;
}

static void write_guest_level(Writer& w, const engine::GuestLevel& g) {
    if (!g.valid()) throw WireError("invalid level cap");
    w.u16(g.cap);
    w.u16(g.grade);
    w.u8(g.host);
    w.u8(g.flags);
}

static engine::GuestLevel read_guest_level(Reader& r) {
    engine::GuestLevel g;
    g.cap = r.u16();
    g.grade = r.u16();
    g.host = r.u8();
    g.flags = r.u8();
    if (!g.valid()) throw WireError("invalid level cap");
    return g;
}

// ---- tick records
void write_tick(Writer& w, const TickBody& tick) {
    check_mask(tick.present);
    if (tick.events.size() > 255) throw WireError("too many events in a tick");
    w.u8(tick.present);
    w.u8(std::uint8_t(tick.events.size()));
    for (int slot = 0; slot < 4; ++slot)
        if (tick.present & (1u << slot)) w.pad(tick.pads[std::size_t(slot)]);
    for (const auto& e : tick.events) {
        Writer p;
        switch (e.kind) {
        case EventKind::join:
            if (!valid_spawn(e.spawn)) throw WireError("JOIN spawn out of range");
            if (e.slot > 3) throw WireError("JOIN slot above 3");
            p.u8(std::uint8_t(e.slot | (e.equip_any ? 0x80 : 0) | (e.kuzuhamon ? 0x40 : 0)));
            p.u8(e.point);
            p.u8(e.spawn);
            p.raw(e.carry);
            break;
        case EventKind::leave: p.u8(e.slot); break;
        case EventKind::intent:
            p.u8(e.slot);
            p.u8(e.intent_kind);
            p.i32(e.argument);
            break;
        case EventKind::lead_from: p.u32(e.tick); break;
        case EventKind::delay:
            p.u8(e.slot);
            p.u8(e.delay);
            break;
        case EventKind::home:
            check_mask(e.mask);
            p.u8(e.mask);
            p.u8(e.reason);
            break;
        case EventKind::go:
            p.u8(e.slot);
            p.u8(e.point);
            put_stage(p, e.stage, false);
            break;
        case EventKind::test:
            p.u8(e.slot);
            p.u8(e.hook);
            p.i32(e.argument);
            break;
        case EventKind::bonus: write_bonus(p, e.bonus); break;
        case EventKind::level_cap: write_guest_level(p, e.guest_level); break;
        case EventKind::bridge: write_bridge(p, e.bridge); break;
        case EventKind::staff:
            p.u32(e.staff_id);
            p.u8(e.slot);
            p.u8(e.staff_op);
            for (const auto v : e.staff_args) p.i32(v);
            break;
        default: throw WireError("unknown event kind");
        }
        if (p.out.size() > 0xFFFF) throw WireError("event too long");
        w.u8(std::uint8_t(e.kind));
        w.u16(std::uint16_t(p.out.size()));
        w.raw(p.out);
    }
}

TickBody read_tick(Reader& r) {
    TickBody tick;
    tick.present = r.u8();
    check_mask(tick.present);
    const int events = r.u8();
    for (int slot = 0; slot < 4; ++slot)
        if (tick.present & (1u << slot)) tick.pads[std::size_t(slot)] = r.pad();
    for (int i = 0; i < events; ++i) {
        const std::uint8_t type = r.u8();
        const std::size_t length = r.u16();
        r.need(length);
        Reader p{r.in.subspan(r.at, length)};
        r.at += length;
        Event e;
        e.kind = EventKind(type);
        switch (e.kind) {
        case EventKind::join:
            e.slot = p.u8();
            e.equip_any = (e.slot & 0x80) != 0;
            e.kuzuhamon = (e.slot & 0x40) != 0;
            e.slot &= 0x3f;
            e.point = p.u8();
            e.spawn = p.u8();
            if (!valid_spawn(e.spawn)) throw WireError("JOIN spawn out of range");
            e.carry = p.rest();
            break;
        case EventKind::leave: e.slot = p.u8(); break;
        case EventKind::intent:
            e.slot = p.u8();
            e.intent_kind = p.u8();
            e.argument = p.i32();
            break;
        case EventKind::lead_from: e.tick = p.u32(); break;
        case EventKind::delay:
            e.slot = p.u8();
            e.delay = p.u8();
            break;
        case EventKind::home:
            e.mask = p.u8();
            check_mask(e.mask);
            e.reason = p.u8();
            break;
        case EventKind::go:
            e.slot = p.u8();
            e.point = p.u8();
            e.stage = stage_of(p, false);
            break;
        case EventKind::test:
            e.slot = p.u8();
            e.hook = p.u8();
            e.argument = p.i32();
            break;
        case EventKind::bonus: e.bonus = read_bonus(p); break;
        case EventKind::level_cap: e.guest_level = read_guest_level(p); break;
        case EventKind::bridge: e.bridge = read_bridge(p); break;
        case EventKind::staff:
            if (length != kStaffEventBytes) throw WireError("STAFF event of another length");
            e.staff_id = p.u32();
            e.slot = p.u8();
            e.staff_op = p.u8();
            for (auto& v : e.staff_args) v = p.i32();
            break;
        default: continue; // an event type of a newer server: skipped
        }
        p.end();
        if (e.slot > 3) throw WireError("event slot above 3");
        tick.events.push_back(std::move(e));
    }
    return tick;
}

std::uint8_t BarrierOk::present() const {
    if (decision == Decision::dissolve) return 1;
    std::uint8_t mask = 0;
    for (const auto to : slot_map)
        if (to >= 0 && to < 4) mask |= std::uint8_t(1u << to);
    for (const auto& c : co_arrivals)
        if (c.slot < 4) mask |= std::uint8_t(1u << c.slot);
    if (decision == Decision::join || decision == Decision::co_arrive) mask |= std::uint8_t(1u << (own_slot & 3));
    return mask;
}

// ---- client -> server
std::vector<std::uint8_t> encode(const Input& m) {
    if (m.pads.empty() || m.pads.size() > kMaxInputPads) throw WireError("pad count out of range");
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.first);
    w.u8(std::uint8_t(m.pads.size()));
    for (const auto& p : m.pads) w.pad(p);
    return std::move(w.out);
}
Input decode_input(std::span<const std::uint8_t> b) {
    Reader r{b};
    Input m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.first = r.u32();
    m.pads = read_pads(r, r.u8(), kMaxInputPads);
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const Log& m) {
    if (m.pads.empty() || m.pads.size() > kMaxLogPads) throw WireError("pad count out of range");
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.first);
    w.u16(std::uint16_t(m.pads.size()));
    for (const auto& p : m.pads) w.pad(p);
    return std::move(w.out);
}
Log decode_log(std::span<const std::uint8_t> b) {
    Reader r{b};
    Log m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.first = r.u32();
    m.pads = read_pads(r, r.u16(), kMaxLogPads);
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const Heading& m) {
    Writer w;
    w.u32(m.inst);
    put_stage(w, m.stage, false);
    w.u8(m.point);
    w.u64(m.context);
    check_mask(m.asked);
    w.u8(m.asked);
    return std::move(w.out);
}
Heading decode_heading(std::span<const std::uint8_t> b) {
    Reader r{b};
    Heading m;
    m.inst = r.u32();
    m.stage = stage_of(r, false);
    m.point = r.u8();
    m.context = r.u64();
    m.asked = r.u8();
    check_mask(m.asked);
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const Barrier& m) {
    if (m.carry.size() > kMaxCarry) throw WireError("carry above 65,532 bytes");
    check_mask(m.alive);
    check_mask(m.present);
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.tick);
    put_stage(w, m.stage, false);
    w.u8(m.point);
    w.u8(m.alive);
    w.u8(m.present);
    w.u64(m.context);
    w.blob(m.carry);
    w.u32(m.token);
    w.u16(m.plan);
    write_settings(w, m.own);
    if (m.bridge) write_bridge(w, m.bridge);
    return std::move(w.out);
}
Barrier decode_barrier(std::span<const std::uint8_t> b) {
    Reader r{b};
    Barrier m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.tick = r.u32();
    m.stage = stage_of(r, false);
    m.point = r.u8();
    m.alive = r.u8();
    m.present = r.u8();
    check_mask(m.alive);
    check_mask(m.present);
    m.context = r.u64();
    m.carry = r.blob(kMaxCarry);
    m.token = r.u32();
    m.plan = r.u16();
    m.own = read_settings(r);
    if (r.at != r.in.size()) m.bridge = read_bridge(r);
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const BarrierChoice& m) {
    Writer w;
    w.u32(m.inst);
    w.u8(std::uint8_t(m.choice));
    return std::move(w.out);
}
BarrierChoice decode_barrier_choice(std::span<const std::uint8_t> b) {
    Reader r{b};
    BarrierChoice m;
    m.inst = r.u32();
    const auto c = r.u8();
    if (c > 1) throw WireError("unknown barrier choice");
    m.choice = Choice(c);
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const Split& m) {
    check_mask(m.leavers);
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.tick);
    w.u8(m.leavers);
    w.u8(std::uint8_t(m.kind));
    return std::move(w.out);
}
Split decode_split(std::span<const std::uint8_t> b) {
    Reader r{b};
    Split m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.tick = r.u32();
    m.leavers = r.u8();
    check_mask(m.leavers);
    const auto kind = r.u8();
    if (kind > 1) throw WireError("unknown split kind");
    if (m.leavers == 0) throw WireError("empty leaver mask");
    m.kind = SplitKind(kind);
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const Chunk& m) {
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.total);
    w.u32(m.offset);
    w.raw(m.bytes);
    return std::move(w.out);
}
Chunk decode_chunk(std::span<const std::uint8_t> b) {
    Reader r{b};
    Chunk m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.total = r.u32();
    m.offset = r.u32();
    m.bytes = r.rest();
    if (std::uint64_t(m.offset) + m.bytes.size() > m.total) throw WireError("chunk beyond its total");
    return m;
}

std::vector<std::uint8_t> encode(const SnapHash& m) {
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u64(m.hash);
    return std::move(w.out);
}
SnapHash decode_snaphash(std::span<const std::uint8_t> b) {
    Reader r{b};
    SnapHash m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.hash = r.u64();
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const Ready& m) {
    if (m.carry.size() > kMaxCarry) throw WireError("carry above 65,532 bytes");
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.tick);
    w.u64(m.fingerprint);
    w.u32(m.rate);
    w.blob(m.carry);
    if (m.flags) w.u8(m.flags);
    return std::move(w.out);
}
Ready decode_ready(std::span<const std::uint8_t> b) {
    Reader r{b};
    Ready m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.tick = r.u32();
    m.fingerprint = r.u64();
    m.rate = r.u32();
    m.carry = r.blob(kMaxCarry);
    if (!r.done()) m.flags = r.u8();
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const StateHash& m) {
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.tick);
    w.u64(m.hash);
    w.u32(m.load_end);
    w.u8(m.flags);
    return std::move(w.out);
}
StateHash decode_statehash(std::span<const std::uint8_t> b) {
    Reader r{b};
    StateHash m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.tick = r.u32();
    m.hash = r.u64();
    m.load_end = r.u32();
    m.flags = r.u8();
    r.end();
    if (m.load_end > m.tick) throw WireError("load end beyond the checkpoint");
    return m;
}

std::vector<std::uint8_t> encode(const Checkpoint& m) {
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.tick);
    w.u64(m.hash);
    w.u32(m.load_end);
    w.u32(m.total);
    w.u32(m.offset);
    w.raw(m.bytes);
    return std::move(w.out);
}
Checkpoint decode_checkpoint(std::span<const std::uint8_t> b) {
    Reader r{b};
    Checkpoint m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.tick = r.u32();
    m.hash = r.u64();
    m.load_end = r.u32();
    m.total = r.u32();
    m.offset = r.u32();
    m.bytes = r.rest();
    if (m.bytes.empty() || std::uint64_t(m.offset) + m.bytes.size() > m.total) throw WireError("checkpoint chunk beyond its total");
    return m;
}

std::vector<std::uint8_t> encode(const CheckpointBad& m) {
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.tick);
    w.u8(std::uint8_t(m.reason));
    w.str8(m.section.substr(0, 64));
    return std::move(w.out);
}
CheckpointBad decode_checkpoint_bad(std::span<const std::uint8_t> b) {
    Reader r{b};
    CheckpointBad m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.tick = r.u32();
    m.reason = CheckpointBadReason(r.u8());
    m.section = r.str8(64);
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const CheckpointAsk& m) {
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.tick);
    w.u8(m.flags);
    return std::move(w.out);
}
CheckpointAsk decode_checkpoint_ask(std::span<const std::uint8_t> b) {
    Reader r{b};
    CheckpointAsk m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.tick = r.u32();
    m.flags = r.u8();
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const SnapshotAsk& m) {
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    return std::move(w.out);
}
SnapshotAsk decode_snapshot_ask(std::span<const std::uint8_t> b) {
    Reader r{b};
    SnapshotAsk m;
    m.inst = r.u32();
    m.visit = r.u32();
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const JoinAt& m) {
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.tick);
    return std::move(w.out);
}
JoinAt decode_join_at(std::span<const std::uint8_t> b) {
    Reader r{b};
    JoinAt m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.tick = r.u32();
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const NetFp& m) {
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.tick);
    w.u64(m.hash);
    return std::move(w.out);
}
NetFp decode_netfp(std::span<const std::uint8_t> b) {
    Reader r{b};
    NetFp m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.tick = r.u32();
    m.hash = r.u64();
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const State& m) {
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.tick);
    w.u8(m.flags);
    w.u64(m.context);
    w.u8(std::uint8_t(m.reason));
    return std::move(w.out);
}
State decode_state(std::span<const std::uint8_t> b) {
    Reader r{b};
    State m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.tick = r.u32();
    m.flags = r.u8();
    if (m.flags & ~state_flag::known) throw WireError("unknown state flags");
    m.context = r.u64();
    m.reason = NotJoinable(r.u8());
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const Story& m) {
    const auto& d = m.delta;
    if (d.flags.size() > 1024 || d.folder.size() > 12 || d.counters.size() > kMaxStoryLines) throw WireError("story set too large");
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.revision);
    w.u8(d.phase);
    w.u16(std::uint16_t(d.flags.size()));
    for (const auto f : d.flags) w.u16(std::uint16_t(f));
    w.u8(std::uint8_t(d.folder.size()));
    for (const auto k : d.folder) w.u8(std::uint8_t(k));
    w.u8(std::uint8_t(d.counters.size()));
    for (const auto& g : d.counters) {
        w.u8(std::uint8_t(g.counter));
        w.u32(g.inst);
        w.u32(g.visit);
        w.i32(g.growth);
    }
    w.u32(m.owner);
    w.u8(m.box);
    return std::move(w.out);
}
Story decode_story(std::span<const std::uint8_t> b) {
    Reader r{b};
    Story m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.revision = r.u32();
    auto& d = m.delta;
    d.phase = r.u8();
    const auto nf = r.u16();
    if (nf > 1024) throw WireError("story: too many flags");
    for (unsigned i = 0; i < nf; ++i) {
        const auto f = r.u16();
        if (f >= 1024) throw WireError("story: flag out of range");
        d.flags.push_back(f);
    }
    const auto nk = r.u8();
    if (nk > 12) throw WireError("story: too many keys");
    for (unsigned i = 0; i < nk; ++i) {
        const auto k = r.u8();
        if (k >= 12) throw WireError("story: key out of range");
        d.folder.push_back(k);
    }
    const auto nc = r.u8();
    if (nc > kMaxStoryLines) throw WireError("story: too many counter lines");
    for (unsigned i = 0; i < nc; ++i) {
        engine::CounterGrowth g;
        g.counter = r.u8();
        if (g.counter >= 16) throw WireError("story: counter out of range");
        g.inst = r.u32();
        g.visit = r.u32();
        g.growth = r.i32();
        d.counters.push_back(g);
    }
    m.owner = r.u32();
    m.box = r.u8();
    r.end();
    return m;
}
std::vector<std::uint8_t> encode(const StoryAck& m) {
    if (!m.story.empty() && m.story.size() != engine::story::kStoryBytes) throw WireError("story_ack: story blob size");
    if (m.refused.size() > 0xFFFF) throw WireError("story_ack: too many refused keys");
    Writer w;
    w.u32(m.revision);
    w.blob(m.story);
    w.u8(m.flags);
    w.u16(std::uint16_t(m.refused.size()));
    for (const auto& x : m.refused) {
        w.u8(std::uint8_t(x.kind));
        w.u16(std::uint16_t(x.index));
        w.u8(std::uint8_t(x.reason));
    }
    w.u32(m.owner);
    w.u8(m.box);
    return std::move(w.out);
}
StoryAck decode_story_ack(std::span<const std::uint8_t> b) {
    Reader r{b};
    StoryAck m;
    m.revision = r.u32();
    m.story = r.blob(engine::story::kStoryBytes);
    if (!m.story.empty() && m.story.size() != engine::story::kStoryBytes) throw WireError("story_ack: story blob size");
    m.flags = r.u8();
    const auto n = r.u16();
    for (unsigned i = 0; i < n; ++i) {
        engine::StoryRefused x;
        const auto kind = r.u8();
        if (kind > 3) throw WireError("story_ack: unknown key kind");
        x.kind = engine::StoryRefused::Kind(kind);
        x.index = r.u16();
        x.reason = engine::StoryRefusal(r.u8());
        m.refused.push_back(x);
    }
    m.owner = r.u32();
    m.box = r.u8();
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const Intent& m) {
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u8(std::uint8_t(m.kind));
    w.i32(m.argument);
    return std::move(w.out);
}
Intent decode_intent(std::span<const std::uint8_t> b) {
    Reader r{b};
    Intent m;
    m.inst = r.u32();
    m.visit = r.u32();
    const auto kind = r.u8();
    if ((kind < 1 || kind > 4) && kind != std::uint8_t(IntentKind::test)) throw WireError("unknown intent");
    m.kind = IntentKind(kind);
    m.argument = r.i32();
    r.end();
    return m;
}

namespace {
// The fields PRESENCE and PRESENCE2 share.
void write_presence(Writer& w, const Presence& m) {
    put_stage(w, m.stage, true);
    w.u32(m.inst);
    w.f32(m.x);
    w.f32(m.y);
    w.f32(m.z);
    w.f32(m.yaw);
    w.u8(m.species);
    w.u16(m.level);
    w.u16(m.hp);
    w.u16(m.max_hp);
    w.u16(m.mp);
    w.u16(m.max_mp);
}
void read_presence(Reader& r, Presence& m) {
    m.stage = stage_of(r, true);
    m.inst = r.u32();
    m.x = r.f32();
    m.y = r.f32();
    m.z = r.f32();
    m.yaw = r.f32();
    m.species = r.u8();
    m.level = r.u16();
    m.hp = r.u16();
    m.max_hp = r.u16();
    m.mp = r.u16();
    m.max_mp = r.u16();
}
void check_presence(const Presence& m) {
    for (const float v : {m.x, m.y, m.z, m.yaw})
        if (!(v == v) || v > 3.0e38f || v < -3.0e38f) throw WireError("presence position is not finite");
}
// PRESENCE2's clip and weapon: A-Z a-z 0-9 _ (the stage names' characters), empty allowed.
void check_name(const std::string& name, std::size_t limit, const char* what) {
    if (name.size() > limit) throw WireError(std::string("presence ") + what + " too long");
    for (const char c : name)
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
            throw WireError(std::string("bad presence ") + what);
}
} // namespace

std::vector<std::uint8_t> encode(const Presence& m, bool with_member) {
    Writer w;
    if (with_member) {
        w.u32(m.member);
        w.u8(m.relation);
    }
    write_presence(w, m);
    return std::move(w.out);
}
Presence decode_presence(std::span<const std::uint8_t> b, bool with_member) {
    Reader r{b};
    Presence m;
    if (with_member) {
        m.member = r.u32();
        m.relation = r.u8();
    }
    read_presence(r, m);
    r.end();
    check_presence(m);
    return m;
}

std::vector<std::uint8_t> encode_presence2(const Presence& m, bool with_member) {
    check_name(m.clip, kMaxClip, "clip");
    check_name(m.weapon, kMaxWeapon, "weapon");
    Writer w;
    if (with_member) {
        w.u32(m.member);
        w.u8(m.relation);
    }
    w.u8(kPresenceVersion);
    write_presence(w, m);
    w.str8(m.clip);
    w.u8(m.flags);
    w.u8(m.warp);
    w.u32(m.sent_ms);
    w.str8(m.weapon);
    return std::move(w.out);
}
Presence decode_presence2(std::span<const std::uint8_t> b, bool with_member) {
    Reader r{b};
    Presence m;
    if (with_member) {
        m.member = r.u32();
        m.relation = r.u8();
    }
    m.version = r.u8();
    if (m.version == 0) throw WireError("presence version 0");
    read_presence(r, m);
    m.clip = r.str8(kMaxClip);
    m.flags = r.u8();
    m.warp = r.u8();
    m.sent_ms = r.u32();
    m.weapon = r.str8(kMaxWeapon);
    // (A later version appends: the rest is skipped.)
    if (m.version == kPresenceVersion) r.end();
    check_presence(m);
    check_name(m.clip, kMaxClip, "clip");
    check_name(m.weapon, kMaxWeapon, "weapon");
    return m;
}

std::vector<std::uint8_t> encode(const Resume& m) {
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u8(m.slot);
    w.u32(m.last_tick);
    put_stage(w, m.stage, true);
    return std::move(w.out);
}
Resume decode_resume(std::span<const std::uint8_t> b) {
    Reader r{b};
    Resume m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.slot = r.u8();
    m.last_tick = r.u32();
    m.stage = stage_of(r, true);
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(std::uint32_t rate) {
    Writer w;
    w.u32(rate);
    return std::move(w.out);
}
std::uint32_t decode_rate(std::span<const std::uint8_t> b) {
    Reader r{b};
    const auto v = r.u32();
    r.end();
    return v;
}

std::vector<std::uint8_t> encode(const Pong& m) {
    Writer w;
    w.u32(m.nonce);
    w.u64(m.client_time_ms);
    return std::move(w.out);
}
Pong decode_pong(std::span<const std::uint8_t> b) {
    Reader r{b};
    Pong m;
    m.nonce = r.u32();
    m.client_time_ms = r.u64();
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const Bye& m) {
    Writer w;
    w.u8(m.reason);
    return std::move(w.out);
}
Bye decode_bye(std::span<const std::uint8_t> b) {
    Reader r{b};
    Bye m;
    m.reason = r.u8();
    r.end();
    return m;
}

// ---- server -> client
std::vector<std::uint8_t> encode(const Welcome& m) {
    Writer w;
    w.u32(m.member);
    w.u32(m.inst);
    w.u32(m.visit);
    w.u8(m.slot);
    w.u8(std::uint8_t(m.mode));
    put_stage(w, m.stage, true);
    w.u32(m.last_tick);
    w.u8(m.delay);
    w.u16(m.max_catch_up);
    w.u8(m.flags);
    w.u32(m.wid);
    w.u8(m.box);
    write_run(w, m.run, true);
    return std::move(w.out);
}
Welcome decode_welcome(std::span<const std::uint8_t> b) {
    Reader r{b};
    Welcome m;
    m.member = r.u32();
    m.inst = r.u32();
    m.visit = r.u32();
    m.slot = r.u8();
    m.mode = Mode(r.u8());
    m.stage = stage_of(r, true);
    m.last_tick = r.u32();
    m.delay = r.u8();
    m.max_catch_up = r.u16();
    m.flags = r.u8();
    m.wid = r.u32();
    m.box = r.u8();
    m.run = read_run(r, true);
    r.end();
    if (m.slot > 3 || std::uint8_t(m.mode) > 2 || m.box < 1 || m.box > 4) throw WireError("bad welcome");
    return m;
}

std::vector<std::uint8_t> encode(const Ticks& m) {
    if (m.ticks.size() > 0xFFFF) throw WireError("too many ticks in one frame");
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.first);
    w.u16(std::uint16_t(m.ticks.size()));
    for (const auto& t : m.ticks) write_tick(w, t);
    return std::move(w.out);
}
Ticks decode_ticks(std::span<const std::uint8_t> b) {
    Reader r{b};
    Ticks m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.first = r.u32();
    const std::size_t n = r.u16();
    m.ticks.reserve(n);
    for (std::size_t i = 0; i < n; ++i) m.ticks.push_back(read_tick(r));
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const JoinReq& m) {
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u8(m.slot);
    w.u8(m.delay);
    w.u8(std::uint8_t(m.kind));
    if (m.kind == JoinKind::go) {
        put_stage(w, m.stage, false);
        w.u8(m.point);
    }
    return std::move(w.out);
}
JoinReq decode_join_req(std::span<const std::uint8_t> b) {
    Reader r{b};
    JoinReq m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.slot = r.u8();
    m.delay = r.u8();
    const auto kind = r.u8();
    if (kind < 1 || kind > 4) throw WireError("unknown join_req kind");
    m.kind = JoinKind(kind);
    if (m.kind == JoinKind::go) {
        m.stage = stage_of(r, false);
        m.point = r.u8();
    }
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const BarrierOk& m) {
    check_mask(m.equip_any);
    check_mask(m.kuzuhamon);
    if (m.own_slot > 3 || std::uint8_t(m.mode) > 2) throw WireError("bad barrier seat or mode");
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u8(std::uint8_t(m.decision));
    w.u32(m.new_inst);
    w.u32(m.new_visit);
    put_stage(w, m.stage, true);
    w.u8(m.point);
    w.u8(std::uint8_t(m.own_slot | (m.equip_any << 4)));
    for (const auto s : m.slot_map) w.i8(s);
    w.u8(std::uint8_t(std::uint8_t(m.mode) | (m.kuzuhamon << 4)));
    w.u8(m.delay);
    if (m.co_arrivals.size() > 4) throw WireError("more than four co-arrivals");
    w.u8(std::uint8_t(m.co_arrivals.size()));
    for (const auto& c : m.co_arrivals) {
        w.u8(c.slot);
        w.u32(c.member);
        w.blob(c.carry);
    }
    w.u32(m.story_revision);
    w.blob(m.story);
    w.u8(std::uint8_t(m.notice));
    if (m.names.size() > 255) throw WireError("too many names");
    w.u8(std::uint8_t(m.names.size()));
    for (const auto& n : m.names) w.str8(n);
    w.u32(m.wid);
    w.u32(m.host);
    w.u8(std::uint8_t(m.visibility));
    w.u8(std::uint8_t(m.arrival));
    write_settings(w, m.settings);
    w.u64(m.settings_hash);
    w.u32(m.owner);
    w.u8(m.box);
    w.u8(std::uint8_t(m.story_mode));
    put_stage(w, m.redirect_stage, true);
    w.u8(m.redirect_point);
    const bool starts = m.decision == Decision::new_instance || m.decision == Decision::co_arrive;
    if (!m.guest_level.none() && !starts) throw WireError("a level cap requires a new instance");
    write_guest_level(w, m.guest_level);
    if (m.bonus != engine::BonusRates{}) {
        if (!starts) throw WireError("event rates require a new instance");
        write_bonus(w, m.bonus);
    }
    if (m.bridge) {
        if (m.decision != Decision::new_instance || !m.wid || !engine::bridge_floor_mask(m.stage))
            throw WireError("unexpected bridge flags");
        write_bridge(w, m.bridge);
    }
    return std::move(w.out);
}
BarrierOk decode_barrier_ok(std::span<const std::uint8_t> b) {
    Reader r{b};
    BarrierOk m;
    m.inst = r.u32();
    m.visit = r.u32();
    const auto decision = r.u8();
    if (decision < 1 || decision > 4) throw WireError("unknown barrier decision");
    m.decision = Decision(decision);
    m.new_inst = r.u32();
    m.new_visit = r.u32();
    m.stage = stage_of(r, true);
    m.point = r.u8();
    m.own_slot = r.u8();
    m.equip_any = m.own_slot >> 4;
    m.own_slot &= 0x0f;
    if (m.own_slot > 3) throw WireError("own slot above 3");
    for (auto& s : m.slot_map) {
        s = r.i8();
        if (s < -1 || s > 3) throw WireError("slot map out of range");
    }
    const auto visit = r.u8();
    m.kuzuhamon = visit >> 4;
    m.mode = Mode(visit & 0x0f);
    if (std::uint8_t(m.mode) > 2) throw WireError("unknown instance mode");
    m.delay = r.u8();
    const int n = r.u8();
    if (n > 4) throw WireError("more than four co-arrivals");
    for (int i = 0; i < n; ++i) {
        CoArrival c;
        c.slot = r.u8();
        if (c.slot > 3) throw WireError("co-arrival slot above 3");
        c.member = r.u32();
        c.carry = r.blob(kMaxCarry);
        m.co_arrivals.push_back(std::move(c));
    }
    m.story_revision = r.u32();
    m.story = r.blob(1u << 16);
    m.notice = Notice(r.u8());
    const int names = r.u8();
    for (int i = 0; i < names; ++i) m.names.push_back(r.str8(64));
    m.wid = r.u32();
    m.host = r.u32();
    const auto visibility = r.u8();
    if (visibility > 2) throw WireError("unknown visibility");
    m.visibility = Visibility(visibility);
    const auto arrival = r.u8();
    if (arrival > 4) throw WireError("unknown arrival");
    m.arrival = Arrival(arrival);
    m.settings = read_settings(r);
    m.settings_hash = r.u64();
    m.owner = r.u32();
    m.box = r.u8();
    const auto mode = r.u8();
    if (mode > 1) throw WireError("unknown story mode");
    m.story_mode = StoryMode(mode);
    m.redirect_stage = stage_of(r, true);
    m.redirect_point = r.u8();
    const bool starts = m.decision == Decision::new_instance || m.decision == Decision::co_arrive;
    m.guest_level = read_guest_level(r);
    if (!m.guest_level.none() && !starts) throw WireError("unexpected level cap");
    if (r.in.size() - r.at >= 24) {
        if (!starts) throw WireError("unexpected event rates");
        m.bonus = read_bonus(r);
    }
    if (r.at != r.in.size()) {
        if (m.decision != Decision::new_instance || !m.wid || !engine::bridge_floor_mask(m.stage))
            throw WireError("unexpected bridge flags");
        m.bridge = read_bridge(r);
    }
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const BarrierWait& m) {
    Writer w;
    w.u32(m.inst);
    w.u8(std::uint8_t(m.reason));
    w.u16(m.seconds_left);
    if (m.names.size() > 255) throw WireError("too many names");
    w.u8(std::uint8_t(m.names.size()));
    for (const auto& n : m.names) w.str8(n);
    w.u8(m.flags);
    return std::move(w.out);
}
BarrierWait decode_barrier_wait(std::span<const std::uint8_t> b) {
    Reader r{b};
    BarrierWait m;
    m.inst = r.u32();
    m.reason = WaitReason(r.u8());
    m.seconds_left = r.u16();
    const int n = r.u8();
    for (int i = 0; i < n; ++i) m.names.push_back(r.str8(64));
    m.flags = r.u8();
    r.end();
    return m;
}

std::vector<std::uint8_t> encode_state_body(const StateData& m) {
    check_mask(m.kuzuhamon);
    check_mask(m.checkpoint_kuzuhamon);
    if (m.slot > 3) throw WireError("state slot above 3");
    Writer w;
    w.u8(std::uint8_t(m.purpose));
    w.u8(std::uint8_t(m.slot | (m.kuzuhamon << 4)));
    w.u8(m.checkpoint ? 2 : 0); // codec: raw tick records (2: with a checkpoint)
    w.blob(m.snapshot);
    if (m.forks.size() > 255) throw WireError("too many forks");
    w.u8(std::uint8_t(m.forks.size()));
    for (const auto& f : m.forks) {
        w.u32(f.tick);
        w.u8(f.leavers);
        w.u8(std::uint8_t(f.kind));
        w.u8(f.side);
    }
    if (m.checkpoint) {
        w.u32(std::uint32_t(m.load_ticks.size()));
        for (const auto& t : m.load_ticks) write_tick(w, t);
        w.u32(m.checkpoint_tick);
        w.u64(m.checkpoint_hash);
        if (m.checkpoint_flags & 0xf0) throw WireError("checkpoint flags above bit 3");
        w.u8(std::uint8_t(m.checkpoint_flags | (m.checkpoint_kuzuhamon << 4)));
        w.blob(*m.checkpoint);
    }
    w.u32(m.first);
    w.u32(std::uint32_t(m.ticks.size()));
    for (const auto& t : m.ticks) write_tick(w, t);
    return std::move(w.out);
}
StateData decode_state_body(std::span<const std::uint8_t> b) {
    Reader r{b};
    StateData m;
    const auto purpose = r.u8();
    if (purpose < 1 || purpose > 4) throw WireError("unknown state purpose");
    m.purpose = StatePurpose(purpose);
    const auto seat = r.u8();
    m.kuzuhamon = seat >> 4;
    m.slot = seat & 0x0f;
    if (m.slot > 3) throw WireError("state slot above 3");
    const auto codec = r.u8();
    if (codec != 0 && codec != 2) throw WireError("unknown state codec");
    m.snapshot = r.blob(4u << 20);
    const int forks = r.u8();
    for (int i = 0; i < forks; ++i) {
        Fork f;
        f.tick = r.u32();
        f.leavers = r.u8();
        check_mask(f.leavers);
        const auto kind = r.u8();
        if (kind > 1) throw WireError("unknown split kind");
        f.kind = SplitKind(kind);
        f.side = r.u8();
        m.forks.push_back(f);
    }
    if (codec == 2) {
        const std::uint32_t load = r.u32();
        if (load > 1u << 20) throw WireError("implausible load ticks");
        for (std::uint32_t i = 0; i < load; ++i) m.load_ticks.push_back(read_tick(r));
        m.checkpoint_tick = r.u32();
        m.checkpoint_hash = r.u64();
        const auto flags = r.u8();
        m.checkpoint_kuzuhamon = flags >> 4;
        m.checkpoint_flags = flags & 0x0f;
        m.checkpoint = r.blob(8u << 20);
    }
    m.first = r.u32();
    const std::uint32_t count = r.u32();
    m.ticks.reserve(std::min<std::uint32_t>(count, 1u << 20));
    for (std::uint32_t i = 0; i < count; ++i) m.ticks.push_back(read_tick(r));
    r.end();
    return m;
}

// ---- protocol 49 (round I1a)
std::vector<std::uint8_t> encode(const InstanceInfo& m) {
    if (m.members.size() > 255) throw WireError("too many instance members");
    Writer w;
    w.u32(m.wid);
    w.u32(m.host);
    w.u8(std::uint8_t(m.visibility));
    write_settings(w, m.settings);
    w.str8(m.area);
    w.str8(m.story_label);
    w.u8(std::uint8_t(m.members.size()));
    for (const auto& x : m.members) {
        w.u32(x.member);
        put_stage(w, x.stage, true);
        w.u16(x.level);
        w.u8(x.flags);
        w.u8(x.slot);
    }
    w.u8(m.taken);
    w.u8(m.held);
    w.u8(m.reserved);
    w.u16(m.grace);
    w.u8(std::uint8_t(m.role));
    return std::move(w.out);
}
InstanceInfo decode_instance_info(std::span<const std::uint8_t> b) {
    Reader r{b};
    InstanceInfo m;
    m.wid = r.u32();
    m.host = r.u32();
    const auto visibility = r.u8();
    if (visibility > 2) throw WireError("unknown visibility");
    m.visibility = Visibility(visibility);
    m.settings = read_settings(r);
    m.area = r.str8(32);
    m.story_label = r.str8(64);
    const int n = r.u8();
    for (int i = 0; i < n; ++i) {
        InstanceMember x;
        x.member = r.u32();
        x.stage = stage_of(r, true);
        x.level = r.u16();
        x.flags = r.u8();
        x.slot = r.u8();
        if (x.slot > 3 && x.slot != InstanceMember::no_slot) throw WireError("instance member slot out of range");
        m.members.push_back(std::move(x));
    }
    m.taken = r.u8();
    m.held = r.u8();
    m.reserved = r.u8();
    m.grace = r.u16();
    const auto role = r.u8();
    if (role > 3) throw WireError("unknown role");
    m.role = Role(role);
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const WorldNotice& m) {
    Writer w;
    w.u8(std::uint8_t(m.kind));
    w.u32(m.member);
    w.str8(m.name.size() > 64 ? m.name.substr(0, 64) : m.name);
    w.u32(m.argument);
    w.str8(m.text.size() > 200 ? m.text.substr(0, 200) : m.text);
    return std::move(w.out);
}
WorldNotice decode_world_notice(std::span<const std::uint8_t> b) {
    Reader r{b};
    WorldNotice m;
    m.kind = NoticeKind(r.u8());
    m.member = r.u32();
    m.name = r.str8(64);
    m.argument = r.u32();
    m.text = r.str8();
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const MemberInfo& m) {
    Writer w;
    w.u32(m.member);
    w.str8(m.name.size() > 64 ? m.name.substr(0, 64) : m.name);
    w.u16(m.level);
    w.u8(m.flags);
    return std::move(w.out);
}
MemberInfo decode_member_info(std::span<const std::uint8_t> b) {
    Reader r{b};
    MemberInfo m;
    m.member = r.u32();
    m.name = r.str8(64);
    m.level = r.u16();
    m.flags = r.u8();
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const Offer& m) {
    if (m.entrants.size() > 4) throw WireError("more than four entrants");
    Writer w;
    w.u16(m.id);
    w.u8(std::uint8_t(m.op));
    w.u8(m.flags);
    w.u8(std::uint8_t(m.entrants.size()));
    for (const auto e : m.entrants) w.u32(e);
    put_stage(w, m.stage, true);
    w.u8(m.notice_seconds);
    w.u8(std::uint8_t(m.close));
    return std::move(w.out);
}
Offer decode_offer(std::span<const std::uint8_t> b) {
    Reader r{b};
    Offer m;
    m.id = r.u16();
    if (m.id == 0) throw WireError("offer id 0");
    const auto op = r.u8();
    if (op < 1 || op > 3) throw WireError("unknown offer op");
    m.op = OfferOp(op);
    m.flags = r.u8();
    const auto n = r.u8();
    if (n > 4) throw WireError("more than four entrants");
    for (int i = 0; i < n; ++i) m.entrants.push_back(r.u32());
    m.stage = stage_of(r, true);
    m.notice_seconds = r.u8();
    const auto close = r.u8();
    if (close > 4) throw WireError("unknown offer close reason");
    m.close = OfferClose(close);
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const InstanceOp& m) {
    if (m.op == InstanceOpKind::visibility && m.argument > 2) throw WireError("visibility above 2");
    Writer w;
    w.u8(std::uint8_t(m.op));
    w.u32(m.argument);
    return std::move(w.out);
}
InstanceOp decode_instance_op(std::span<const std::uint8_t> b) {
    Reader r{b};
    InstanceOp m;
    const auto op = r.u8();
    if (op < 1 || op > 3) throw WireError("unknown instance op");
    m.op = InstanceOpKind(op);
    m.argument = r.u32();
    if (m.op == InstanceOpKind::visibility && m.argument > 2) throw WireError("visibility above 2");
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const Report& m) {
    if (std::uint8_t(m.reason) < 1 || std::uint8_t(m.reason) > 5) throw WireError("unknown report reason");
    Writer w;
    w.u32(m.member);
    w.u8(std::uint8_t(m.reason));
    w.u32(m.wid);
    return std::move(w.out);
}
Report decode_report(std::span<const std::uint8_t> b) {
    Reader r{b};
    Report m;
    m.member = r.u32();
    const auto reason = r.u8();
    if (reason < 1 || reason > 5) throw WireError("unknown report reason");
    m.reason = ReportReason(reason);
    m.wid = r.u32();
    r.end();
    return m;
}

// ---- Protocol 55: the chat (the server's ChatMessages.cs).
std::optional<std::u32string> decode_utf8(std::string_view text) {
    std::u32string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        const auto c = std::uint8_t(text[i]);
        if (c < 0x80) {
            out.push_back(c);
            ++i;
            continue;
        }
        int n = 0;
        char32_t v = 0, least = 0;
        if ((c & 0xE0) == 0xC0) n = 1, v = c & 0x1F, least = 0x80;
        else if ((c & 0xF0) == 0xE0) n = 2, v = c & 0x0F, least = 0x800;
        else if ((c & 0xF8) == 0xF0) n = 3, v = c & 0x07, least = 0x10000;
        else return std::nullopt; // a continuation byte or 0xF8-0xFF first
        if (i + std::size_t(n) >= text.size()) return std::nullopt; // cut
        for (int k = 1; k <= n; ++k) {
            const auto t = std::uint8_t(text[i + std::size_t(k)]);
            if ((t & 0xC0) != 0x80) return std::nullopt;
            v = (v << 6) | (t & 0x3F);
        }
        if (v < least || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) return std::nullopt;
        out.push_back(v);
        i += std::size_t(n) + 1;
    }
    return out;
}
std::string encode_utf8(std::u32string_view text) {
    std::string out;
    for (const char32_t c : text) {
        if (c < 0x80) {
            out.push_back(char(c));
        } else if (c < 0x800) {
            out.push_back(char(0xC0 | (c >> 6)));
            out.push_back(char(0x80 | (c & 0x3F)));
        } else if (c < 0x10000) {
            out.push_back(char(0xE0 | (c >> 12)));
            out.push_back(char(0x80 | ((c >> 6) & 0x3F)));
            out.push_back(char(0x80 | (c & 0x3F)));
        } else {
            out.push_back(char(0xF0 | (c >> 18)));
            out.push_back(char(0x80 | ((c >> 12) & 0x3F)));
            out.push_back(char(0x80 | ((c >> 6) & 0x3F)));
            out.push_back(char(0x80 | (c & 0x3F)));
        }
    }
    return out;
}

std::vector<std::uint8_t> encode(const ChatSend& m) {
    if (std::uint8_t(m.channel) > std::uint8_t(ChatSendChannel::global)) throw WireError("unknown chat channel");
    if (!m.target.empty() && m.channel != ChatSendChannel::whisper) throw WireError("a target outside a whisper");
    if (m.target.size() > kChatNameChars) throw WireError("whisper target too long");
    Writer w;
    w.u32(m.req);
    w.u8(std::uint8_t(m.channel));
    w.str8(m.target);
    w.text16(m.text);
    return std::move(w.out);
}
ChatSend decode_chat_send(std::span<const std::uint8_t> b) {
    Reader r{b};
    ChatSend m;
    m.req = r.u32();
    const auto channel = r.u8();
    if (channel > std::uint8_t(ChatSendChannel::global)) throw WireError("unknown chat channel");
    m.channel = ChatSendChannel(channel);
    m.target = r.str8(kChatNameChars);
    m.text = r.text16(kChatMaxTextBytes);
    r.end();
    if (!m.target.empty() && m.channel != ChatSendChannel::whisper) throw WireError("a target outside a whisper");
    return m;
}
std::vector<std::uint8_t> encode(const Chat& m) {
    if (std::uint8_t(m.channel) > std::uint8_t(ChatChannel::global)) throw WireError("unknown chat channel");
    if (m.sender_name.size() > kChatNameBytes || m.other.size() > kChatNameBytes) throw WireError("chat name too long");
    Writer w;
    w.u8(std::uint8_t(m.channel));
    w.u8(m.flags);
    w.u32(m.sender);
    w.str8(m.sender_name);
    w.str8(m.other);
    w.text16(m.text);
    return std::move(w.out);
}
Chat decode_chat(std::span<const std::uint8_t> b) {
    Reader r{b};
    Chat m;
    const auto channel = r.u8();
    if (channel > std::uint8_t(ChatChannel::global)) throw WireError("unknown chat channel");
    m.channel = ChatChannel(channel);
    m.flags = r.u8();
    m.sender = r.u32();
    m.sender_name = r.str8(kChatNameBytes);
    m.other = r.str8(kChatNameBytes);
    m.text = r.text16(kChatMaxTextBytes);
    r.end();
    return m;
}
std::vector<std::uint8_t> encode(const ChatResult& m) {
    if (m.name.size() > kChatNameBytes) throw WireError("chat name too long");
    Writer w;
    w.u32(m.req);
    w.u8(std::uint8_t(m.result));
    w.u32(m.seconds);
    w.str8(m.name);
    return std::move(w.out);
}
ChatResult decode_chat_result(std::span<const std::uint8_t> b) {
    Reader r{b};
    ChatResult m;
    m.req = r.u32();
    m.result = ChatResultCode(r.u8());
    m.seconds = r.u32();
    m.name = r.str8(kChatNameBytes);
    r.end();
    return m;
}

// Release 0.2.6, the GM tools (StaffMessages.cs).
namespace {
void check_hint(std::uint32_t id, unsigned value, unsigned limit) {
    if (id == 0 || value >= limit) throw WireError("bad staff load hint");
}
std::vector<std::uint8_t> hint(std::uint32_t inst, std::uint32_t visit, std::uint32_t id, std::uint8_t value) {
    Writer w;
    w.u32(inst);
    w.u32(visit);
    w.u32(id);
    w.u8(value);
    return std::move(w.out);
}
} // namespace
std::vector<std::uint8_t> encode(const StaffLoad& m) {
    check_hint(m.id, m.monster, 30);
    return hint(m.inst, m.visit, m.id, m.monster);
}
StaffLoad decode_staff_load(std::span<const std::uint8_t> b) {
    Reader r{b};
    const StaffLoad m{r.u32(), r.u32(), r.u32(), r.u8()};
    r.end();
    check_hint(m.id, m.monster, 30);
    return m;
}
std::vector<std::uint8_t> encode(const StaffLoaded& m) {
    check_hint(m.id, m.result, 3);
    return hint(m.inst, m.visit, m.id, m.result);
}
StaffLoaded decode_staff_loaded(std::span<const std::uint8_t> b) {
    Reader r{b};
    const StaffLoaded m{r.u32(), r.u32(), r.u32(), r.u8()};
    r.end();
    check_hint(m.id, m.result, 3);
    return m;
}

std::vector<std::uint8_t> encode(const StaffOpMsg& m) {
    if (m.slot > 3) throw WireError("STAFF_OP slot above 3");
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.id);
    w.u8(m.slot);
    w.u8(m.op);
    for (const auto v : m.args) w.i32(v);
    return std::move(w.out);
}
StaffOpMsg decode_staff_op(std::span<const std::uint8_t> b) {
    if (b.size() != 8 + kStaffEventBytes) throw WireError("STAFF_OP of another length");
    Reader r{b};
    StaffOpMsg m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.id = r.u32();
    m.slot = r.u8();
    m.op = r.u8();
    for (auto& v : m.args) v = r.i32();
    r.end();
    if (m.slot > 3) throw WireError("STAFF_OP slot above 3");
    return m;
}
std::vector<std::uint8_t> encode(const StaffDoneMsg& m) {
    Writer w;
    w.u32(m.id);
    w.u8(m.result);
    w.u8(m.where);
    w.i32(m.value);
    return std::move(w.out);
}
StaffDoneMsg decode_staff_done(std::span<const std::uint8_t> b) {
    Reader r{b};
    StaffDoneMsg m;
    m.id = r.u32();
    m.result = r.u8();
    m.where = r.u8();
    m.value = r.i32();
    r.end();
    return m;
}

// Release 0.2.6, the small party (PartyMessages.cs).
namespace {
void check_party_op(const PartyOp& m) {
    // (8, the reserved gather, is refused like an unknown op.)
    if (std::uint8_t(m.op) < std::uint8_t(PartyOpKind::invite) || std::uint8_t(m.op) > std::uint8_t(PartyOpKind::rules_no) ||
        std::uint8_t(m.op) == 8)
        throw WireError("unknown party op");
    if (m.name.size() > kChatNameChars) throw WireError("party name too long");
    const bool ok = m.op == PartyOpKind::invite        ? (m.argument != 0) != !m.name.empty()
                    : m.op == PartyOpKind::follow_join ? m.argument == 0 || m.name.empty()
                    : m.op == PartyOpKind::leave || m.op == PartyOpKind::follow_cancel ? m.argument == 0 && m.name.empty()
                                                                                       : m.argument != 0 && m.name.empty();
    if (!ok) throw WireError("party op fields");
}
void check_party_state(const PartyState& m) {
    if (m.rows.size() > kPartyMaxMembers || (m.party == 0) != m.rows.empty()) throw WireError("party rows");
    for (const auto& x : m.rows)
        if (x.flags & ~PartyRow::known_flags) throw WireError("party row flags");
    if (m.invite == 0 && (m.invite_from != 0 || !m.invite_from_name.empty() || m.invite_size != 0 || m.invite_seconds != 0))
        throw WireError("party invite fields");
}
} // namespace

std::vector<std::uint8_t> encode(const PartyOp& m) {
    check_party_op(m);
    Writer w;
    w.u8(std::uint8_t(m.op));
    w.u32(m.argument);
    w.str8(m.name);
    return std::move(w.out);
}
PartyOp decode_party_op(std::span<const std::uint8_t> b) {
    Reader r{b};
    PartyOp m;
    m.op = PartyOpKind(r.u8());
    m.argument = r.u32();
    m.name = r.str8(kChatNameChars);
    r.end();
    check_party_op(m);
    return m;
}
std::vector<std::uint8_t> encode(const PartyState& m) {
    check_party_state(m);
    Writer w;
    w.u32(m.party);
    w.u8(std::uint8_t(m.rows.size()));
    for (const auto& x : m.rows) {
        if (x.name.size() > kChatNameBytes || x.stage.size() > kPartyStageChars) throw WireError("party row text too long");
        w.u32(x.member);
        w.str8(x.name);
        w.str8(x.stage);
        w.u32(x.wid);
        w.u16(x.level);
        w.u16(x.hp);
        w.u16(x.hp_max);
        w.u8(x.flags);
    }
    if (m.invite_from_name.size() > kChatNameBytes) throw WireError("party name too long");
    w.u32(m.invite);
    w.u32(m.invite_from);
    w.str8(m.invite_from_name);
    w.u8(m.invite_size);
    w.u8(m.invite_seconds);
    return std::move(w.out);
}
PartyState decode_party_state(std::span<const std::uint8_t> b) {
    Reader r{b};
    PartyState m;
    m.party = r.u32();
    const std::size_t count = r.u8();
    if (count > kPartyMaxMembers || (m.party == 0) != (count == 0)) throw WireError("party rows");
    for (std::size_t i = 0; i < count; ++i) {
        PartyRow x;
        x.member = r.u32();
        x.name = r.str8(kChatNameBytes);
        x.stage = r.str8(kPartyStageChars);
        x.wid = r.u32();
        x.level = r.u16();
        x.hp = r.u16();
        x.hp_max = r.u16();
        x.flags = r.u8();
        if (x.flags & ~PartyRow::known_flags) throw WireError("party row flags");
        m.rows.push_back(std::move(x));
    }
    m.invite = r.u32();
    m.invite_from = r.u32();
    m.invite_from_name = r.str8(kChatNameBytes);
    m.invite_size = r.u8();
    m.invite_seconds = r.u8();
    r.end();
    check_party_state(m);
    return m;
}

// Protocol 58, party follow (the server's FollowMessages).
std::vector<std::uint8_t> encode(const Follow& m) {
    if (m.name.size() > kChatNameBytes || m.stage.size() > kPartyStageChars) throw WireError("follow text too long");
    Writer w;
    w.u8(std::uint8_t(m.op));
    w.u32(m.id);
    w.u32(m.member);
    w.u32(m.inst);
    w.u32(m.visit);
    w.u8(m.state);
    w.u8(std::uint8_t(m.reason));
    w.u16(m.seconds);
    w.str8(m.name);
    w.str8(m.stage);
    if (m.op == FollowOp::ask) {
        w.u8(m.rules);
        w.u32(m.options);
    }
    return std::move(w.out);
}
Follow decode_follow(std::span<const std::uint8_t> b) {
    Reader r{b};
    Follow m;
    m.op = FollowOp(r.u8());
    m.id = r.u32();
    m.member = r.u32();
    m.inst = r.u32();
    m.visit = r.u32();
    m.state = r.u8();
    m.reason = FollowReason(r.u8());
    m.seconds = r.u16();
    m.name = r.str8(kChatNameBytes);
    m.stage = r.str8(kPartyStageChars);
    if (m.op == FollowOp::ask) {
        m.rules = r.u8();
        m.options = r.u32();
        if (!m.visit || !valid_run({1, m.rules, m.options}, false)) throw WireError("unknown follow rules");
    }
    r.end();
    return m;
}

// Protocol 62, release 0.4.0.
std::vector<std::uint8_t> encode(const GestureWire& m) {
    Writer w;
    w.u8(m.op);
    w.u8(m.gesture);
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.tick);
    return std::move(w.out);
}
GestureWire decode_gesture(std::span<const std::uint8_t> b) {
    Reader r{b};
    GestureWire m;
    m.op = r.u8();
    m.gesture = r.u8();
    m.inst = r.u32();
    m.visit = r.u32();
    m.tick = r.u32();
    r.end();
    return m;
}
std::vector<std::uint8_t> encode(const LookOf& m) {
    Writer w;
    w.u32(m.member);
    w.u32(m.style);
    return std::move(w.out);
}
LookOf decode_look_of(std::span<const std::uint8_t> b) {
    Reader r{b};
    const LookOf m{r.u32(), r.u32()};
    r.end();
    return m;
}
std::vector<std::uint8_t> encode(const EntranceOf& m) {
    Writer w;
    w.u32(m.member);
    return std::move(w.out);
}
EntranceOf decode_entrance_of(std::span<const std::uint8_t> b) {
    Reader r{b};
    const EntranceOf m{r.u32()};
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const GestureOf& m) {
    Writer w;
    w.u32(m.member);
    w.u8(m.slot);
    w.u8(m.op);
    w.u8(m.gesture);
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.tick);
    w.u8(m.reason);
    return std::move(w.out);
}
GestureOf decode_gesture_of(std::span<const std::uint8_t> b) {
    Reader r{b};
    GestureOf m;
    m.member = r.u32();
    m.slot = r.u8();
    m.op = r.u8();
    m.gesture = r.u8();
    m.inst = r.u32();
    m.visit = r.u32();
    m.tick = r.u32();
    m.reason = r.u8();
    r.end();
    if (m.slot > 3) throw WireError("GESTURE_OF slot above 3");
    if (m.op > GestureOf::refused) throw WireError("GESTURE_OF op above 3");
    if (m.reason > GestureOf::not_available) throw WireError("GESTURE_OF reason above 2");
    return m;
}
namespace {
void check_run_totals(const RunTotals& m) {
    if (m.dungeon.empty() || m.dungeon.size() > kRunDungeonChars) throw WireError("RUN_TOTALS dungeon");
    if (m.players < 1 || m.players > 4) throw WireError("RUN_TOTALS players");
}
void write_run_totals(Writer& w, const RunTotals& m) {
    check_run_totals(m);
    w.u32(m.inst);
    w.u32(m.visit);
    w.str8(m.dungeon);
    w.u32(m.ticks);
    w.u8(m.flags);
    w.u8(m.players);
    w.u32(m.damage);
    w.u32(m.defeated);
    w.u32(m.best_hit);
}
RunTotals read_run_totals(Reader& r) {
    RunTotals m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.dungeon = r.str8(kRunDungeonChars);
    m.ticks = r.u32();
    m.flags = r.u8();
    m.players = r.u8();
    m.damage = r.u32();
    m.defeated = r.u32();
    m.best_hit = r.u32();
    r.end();
    check_run_totals(m);
    return m;
}
} // namespace
std::vector<std::uint8_t> encode(const RunTotals& m) {
    Writer w;
    write_run_totals(w, m);
    return std::move(w.out);
}
RunTotals decode_run_totals(std::span<const std::uint8_t> b) {
    Reader r{b};
    return read_run_totals(r);
}
std::vector<std::uint8_t> encode(const RunTotalsOf& m) {
    Writer w;
    w.u32(m.member);
    w.u8(m.slot);
    write_run_totals(w, m.row);
    return std::move(w.out);
}
RunTotalsOf decode_run_totals_of(std::span<const std::uint8_t> b) {
    Reader r{b};
    RunTotalsOf m;
    m.member = r.u32();
    m.slot = r.u8();
    m.row = read_run_totals(r);
    if (m.slot > 3) throw WireError("RUN_TOTALS_OF slot above 3");
    return m;
}

std::vector<std::uint8_t> encode(const RunOp& m) {
    if (m.op > 6 || m.kind < 1 || m.kind > 2 || (m.op >= 3 && !m.id)) throw WireError("RUN_OP");
    Writer w;
    w.u8(m.op);
    w.u8(m.kind);
    w.u32(m.id);
    return std::move(w.out);
}

std::vector<std::uint8_t> encode(const RunMark& m) {
    if (!m.id || m.index >= 15 || m.phase < 1 || m.phase > 4) throw WireError("RUN_MARK");
    Writer w;
    w.u32(m.id);
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.tick);
    w.u8(m.index);
    w.u8(m.phase);
    w.u16(m.falls);
    w.u64(m.hash);
    return std::move(w.out);
}

RunState decode_run_state(std::span<const std::uint8_t> b) {
    Reader r{b};
    RunState m;
    m.state = r.u8();
    m.kind = r.u8();
    m.id = r.u32();
    m.week = r.u32();
    m.course = r.u8();
    m.difficulty = r.u8();
    m.cap = r.u8();
    m.seed = r.u32();
    m.enemies = r.u32();
    m.players = r.u8();
    m.milliseconds = r.u32();
    m.text = r.str8(180);
    r.end();
    const bool course = m.kind == 1 ? m.course == 1 || m.course == 2 :
        m.course == 1 || m.course == 3 || m.course == 4 || m.course == 7 || m.course == 8;
    const bool practice = m.kind == 1 && engine::timed::practice_course(m.course);
    if (m.state > 6 || m.kind < 1 || m.kind > 2 || m.players > 4 ||
        (m.state >= 1 && m.state <= 3 && !m.id) ||
        (practice && (m.state < 3 || m.players != 1 || m.cap || m.week || m.enemies || m.difficulty >= engine::timed::caps.size())) ||
        (m.state == 3 && !practice && (!m.players || !m.cap || m.difficulty >= engine::timed::caps.size() || !course ||
                          (m.kind == 1 ? m.cap != engine::timed::caps[m.difficulty] : m.cap > engine::timed::weekly_max(m.difficulty)))))
        throw WireError("RUN_STATE");
    return m;
}

std::vector<std::uint8_t> encode(const NetStat& m) {
    Writer w;
    w.u16(m.rtt_ms);
    w.u16(m.spread_ms);
    w.u8(m.delay);
    w.i16(m.margin_ms);
    w.u32(m.sealed);
    w.u32(m.filled);
    w.u32(m.late);
    w.u8(m.flags);
    return std::move(w.out);
}
NetStat decode_netstat(std::span<const std::uint8_t> b) {
    Reader r{b};
    NetStat m;
    m.rtt_ms = r.u16();
    m.spread_ms = r.u16();
    m.delay = r.u8();
    m.margin_ms = r.i16();
    m.sealed = r.u32();
    m.filled = r.u32();
    m.late = r.u32();
    m.flags = r.u8();
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const Ping& m) {
    Writer w;
    w.u32(m.nonce);
    w.u64(m.server_time_ms);
    w.i16(m.margin_ms);
    w.u8(m.delay);
    return std::move(w.out);
}
Ping decode_ping(std::span<const std::uint8_t> b) {
    Reader r{b};
    Ping m;
    m.nonce = r.u32();
    m.server_time_ms = r.u64();
    m.margin_ms = r.i16();
    m.delay = r.u8();
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const Close& m) {
    Writer w;
    w.u8(std::uint8_t(m.reason));
    w.str8(m.text.size() > 200 ? m.text.substr(0, 200) : m.text);
    return std::move(w.out);
}
Close decode_close(std::span<const std::uint8_t> b) {
    Reader r{b};
    Close m;
    m.reason = CloseReason(r.u8());
    m.text = r.str8();
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const InstVisit& m) {
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    return std::move(w.out);
}
InstVisit decode_inst_visit(std::span<const std::uint8_t> b) {
    Reader r{b};
    InstVisit m;
    m.inst = r.u32();
    m.visit = r.u32();
    r.end();
    return m;
}

std::vector<std::uint8_t> encode(const Reassign& m) {
    Writer w;
    w.u32(m.inst);
    w.u32(m.visit);
    w.u32(m.new_inst);
    w.u32(m.from_tick);
    w.u8(std::uint8_t(m.mode));
    w.u8(m.flags);
    return std::move(w.out);
}
Reassign decode_reassign(std::span<const std::uint8_t> b) {
    Reader r{b};
    Reassign m;
    m.inst = r.u32();
    m.visit = r.u32();
    m.new_inst = r.u32();
    m.from_tick = r.u32();
    m.mode = Mode(r.u8());
    m.flags = r.u8();
    r.end();
    return m;
}

// ---- chunks
std::vector<Chunk> make_chunks(std::uint32_t inst, std::uint32_t visit, std::span<const std::uint8_t> body) {
    std::vector<Chunk> chunks;
    std::size_t offset = 0;
    do {
        const std::size_t n = std::min(kStateChunk, body.size() - offset);
        Chunk c;
        c.inst = inst;
        c.visit = visit;
        c.offset = std::uint32_t(offset);
        c.total = std::uint32_t(body.size());
        c.bytes.assign(body.begin() + std::ptrdiff_t(offset), body.begin() + std::ptrdiff_t(offset + n));
        chunks.push_back(std::move(c));
        offset += n;
    } while (offset < body.size());
    return chunks;
}

std::optional<std::vector<std::uint8_t>> ChunkAssembler::add(const Chunk& chunk, std::size_t limit) {
    if (chunk.total > limit) throw WireError("state transfer above its limit");
    if (chunk.offset == 0) {
        body_.clear();
        total_ = chunk.total;
        inst_ = chunk.inst;
        visit_ = chunk.visit;
        body_.reserve(total_);
    } else if (chunk.offset != body_.size() || chunk.total != total_ || chunk.inst != inst_ || chunk.visit != visit_) {
        throw WireError("state chunk out of order");
    }
    if (body_.size() + chunk.bytes.size() > total_) throw WireError("state chunk beyond its total");
    body_.insert(body_.end(), chunk.bytes.begin(), chunk.bytes.end());
    if (body_.size() < total_) return std::nullopt;
    auto done = std::move(body_);
    body_.clear();
    total_ = 0;
    return done;
}

std::uint64_t fnv1a64(std::span<const std::uint8_t> bytes, std::uint64_t seed) noexcept {
    std::uint64_t h = seed;
    for (const auto b : bytes) {
        h ^= b;
        h *= 0x100000001b3ull;
    }
    return h;
}

} // namespace dw4::game::online::wire
