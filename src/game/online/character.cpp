#include "character.hpp"
#include "dw4/engine/difficulty.hpp"

#include "achievement_api.hpp"
#include "api.hpp"
#include "characters_api.hpp"
#include "cloud_save.hpp"
#include "json.hpp"
#include "machine_words.hpp"

#include "dw4/engine/extra_forms.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iostream>
#include <sstream>

namespace dw4::game::online {

// ---------------------------------------------------------------------------
// base64
// ---------------------------------------------------------------------------
namespace {
constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int sextet(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

std::uint32_t be32(std::span<const std::uint8_t> bytes, std::size_t at) {
    return std::uint32_t(bytes[at]) << 24 | std::uint32_t(bytes[at + 1]) << 16 | std::uint32_t(bytes[at + 2]) << 8 | bytes[at + 3];
}
void put_be32(std::span<std::uint8_t> bytes, std::size_t at, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) bytes[at + std::size_t(i)] = std::uint8_t(v >> (24 - 8 * i));
}

// The record layout (save_data.cpp, 80364AEC): ISUSE u8 at 0, UNIQUE u32 at
// 4, PLAYERNAME at 40 (0xFFFF, then up to eight UTF-16 units).
constexpr std::size_t kUsed = 0, kUnique = 4, kName = 40, kLevel = 72, kFirstBaseLevel = 1908;
constexpr std::size_t kExtraBytes = 100, kExtraActive = 7, kExtraLevel = 12;
static_assert(save::kRecordSize + kExtraBytes <= save::kRecordStride);

auto http_record(const CharacterRecord& record) {
    auto bytes = record.bytes;
    if (record.extra && record.extra->active)
        put_be32(bytes, kLevel, be32(bytes, kFirstBaseLevel));
    return bytes;
}

// Use the card codec for both directions so the checks of the ID, version,
// level, skills and boosts are the same in memory, on disk and over HTTP.
std::array<std::uint8_t, kExtraBytes> extra_bytes(const CharacterRecord& record) {
    auto local = save::decode(record.bytes);
    local.extra = record.extra;
    const auto box = save::encode_box(local);
    std::array<std::uint8_t, kExtraBytes> extra{};
    std::copy_n(box.begin() + save::kRecordSize, extra.size(), extra.begin());
    return extra;
}

bool read_extra(CharacterRecord& record, const json::Value& field) {
    if (field.is_null()) {
        record.extra.emplace().skill.fill(1);
        return true;
    }
    const auto text = field.str();
    if (!text || text->size() != 4 * ((kExtraBytes + 2) / 3)) return false;
    const auto bytes = base64_decode(*text);
    if (!bytes || bytes->size() != kExtraBytes) return false;
    if ((*bytes)[kExtraActive]) {
        if (save::decode(record.bytes).digimon != engine::extra_forms::actor ||
            be32(record.bytes, kLevel) != be32(record.bytes, kFirstBaseLevel)) return false;
        put_be32(record.bytes, kLevel, be32(*bytes, kExtraLevel));
    }
    std::array<std::uint8_t, save::kRecordStride> box{};
    std::copy(record.begin(), record.end(), box.begin());
    std::copy(bytes->begin(), bytes->end(), box.begin() + save::kRecordSize);
    const auto decoded = save::decode_box(box);
    if (!decoded || !decoded->extra) return false;
    record.extra = decoded->extra;
    return true;
}

// The first data copy of a GCI whose checksum and version word hold (the
// offset in the GCI bytes), as the game's READ_MEDIA checks it.
std::optional<std::size_t> valid_copy(std::span<const std::uint8_t> gci) {
    if (gci.size() < save::kGciEntrySize + save::kFileSize) return std::nullopt;
    for (const auto offset : save::kCopyOffsets) {
        const auto copy = gci.subspan(save::kGciEntrySize + offset, save::kCopySize);
        if (be32(copy, 4) == save::kCopyVersion && be32(copy, 0) == save::checksum(copy)) return save::kGciEntrySize + offset;
    }
    return std::nullopt;
}
} // namespace

std::string base64_encode(std::span<const std::uint8_t> bytes) {
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    std::size_t i = 0;
    for (; i + 3 <= bytes.size(); i += 3) {
        const std::uint32_t v = std::uint32_t(bytes[i]) << 16 | std::uint32_t(bytes[i + 1]) << 8 | bytes[i + 2];
        for (int k = 3; k >= 0; --k) out.push_back(kAlphabet[(v >> (6 * k)) & 63]);
    }
    if (const std::size_t rest = bytes.size() - i; rest) {
        std::uint32_t v = std::uint32_t(bytes[i]) << 16;
        if (rest == 2) v |= std::uint32_t(bytes[i + 1]) << 8;
        out.push_back(kAlphabet[(v >> 18) & 63]);
        out.push_back(kAlphabet[(v >> 12) & 63]);
        out.push_back(rest == 2 ? kAlphabet[(v >> 6) & 63] : '=');
        out.push_back('=');
    }
    return out;
}

std::optional<std::vector<std::uint8_t>> base64_decode(std::string_view text) {
    std::vector<std::uint8_t> out;
    out.reserve(text.size() / 4 * 3);
    std::uint32_t v = 0;
    int bits = 0, padding = 0;
    for (const char c : text) {
        if (c == '=') {
            ++padding;
            continue;
        }
        if (padding) return std::nullopt; // data after the padding
        const int s = sextet(c);
        if (s < 0) return std::nullopt;
        v = (v << 6) | std::uint32_t(s);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(std::uint8_t(v >> bits));
        }
    }
    if (padding > 2 || (text.size() % 4) != 0) return std::nullopt;
    return out;
}

// ---------------------------------------------------------------------------
// REST
// ---------------------------------------------------------------------------
namespace character_api {

HttpRequest get_request(bool load, const Which& which) {
    HttpRequest r;
    if (which.character > 0)
        r.path = "/online-characters/" + std::to_string(which.box) + "?character=" + std::to_string(which.character) + (load ? "&load=1" : "");
    else r.path = load ? "/online-character?load=1" : "/online-character";
    return r;
}

HttpRequest put_request(const CharacterRecord& record, int revision, std::int64_t play_seconds, const Context& context,
                        std::span<const std::uint32_t> staff_ops, const Which& which, const std::string& base_digest, const std::string& base_extra) {
    HttpRequest r;
    r.method = "PUT";
    r.path = which.character > 0 ? "/online-characters/" + std::to_string(which.box) : "/online-character";
    r.content_type = "application/json";
    if (revision > 0) r.headers.emplace_back("If-Match", "\"" + std::to_string(revision) + "\"");
    else r.headers.emplace_back("If-None-Match", "*");
    std::string ctx = "{\"players\":" + std::to_string(std::clamp(context.players, 1, 10)) + ",\"randomizer\":" +
                      (context.randomizer ? "true" : "false") + ",\"cheats\":" + (context.cheats ? "true" : "false") +
                      ",\"rebalanced\":" + (context.rebalanced ? "true" : "false") + ",\"saveStateLoaded\":false,\"difficulty\":" +
                      std::to_string(std::clamp(context.difficulty, 0, engine::kMaxDifficulty)) + ",\"protocol\":" + std::to_string(context.protocol) +
                      ",\"clientVersion\":" + json::quote(context.client_version);
    if (!context.room_code.empty()) ctx += ",\"roomCode\":" + json::quote(context.room_code);
    if (context.room_players > 0) ctx += ",\"roomPlayers\":" + std::to_string(std::clamp(context.room_players, 1, 10));
    if (context.staff_cheats) ctx += ",\"staffCheats\":true";
    ctx += "}";
    std::string ops;
    for (const auto id : staff_ops) ops += (ops.empty() ? "" : ",") + std::to_string(id);
    const auto extra = record.extra ? ",\"extraForm\":\"" + base64_encode(extra_bytes(record)) + "\"" : std::string{};
    r.body = (which.character > 0 ? "{\"character\":" + std::to_string(which.character) + "," : std::string("{")) + "\"record\":\"" + base64_encode(http_record(record)) + "\"" + extra +
             ",\"playSeconds\":" + std::to_string(std::max<std::int64_t>(0, play_seconds)) +
             ",\"context\":" + ctx + ",\"staffOps\":[" + ops + "]" +
             (revision > 0 && !base_digest.empty() ? ",\"baseDigest\":" + json::quote(base_digest) : std::string()) +
             (revision > 0 && record.extra && !base_extra.empty() ? ",\"baseExtraDigest\":" + json::quote(base_extra) : std::string()) + "}";
    return r;
}

HttpRequest reset_request(const std::string& current_password) {
    HttpRequest r;
    r.method = "POST";
    r.path = "/online-character/reset";
    r.content_type = "application/json";
    r.body = "{\"currentPassword\":" + json::quote(current_password) + "}";
    return r;
}

std::optional<Character> parse_character(const HttpResponse& response) {
    if (response.status != 200) return std::nullopt;
    const auto v = json::parse(response.body);
    if (!v) return std::nullopt;
    Character c;
    const auto revision = (*v)["revision"].i64();
    const auto record = (*v)["record"].str();
    if (!revision || *revision < 1 || !record) return std::nullopt;
    const auto bytes = base64_decode(*record);
    if (!bytes || bytes->size() != save::kRecordSize) return std::nullopt;
    c.revision = int(*revision);
    if (const auto box = (*v)["box"].i64(); box && *box >= 1 && *box <= 4) c.box = int(*box);
    c.character = std::max<std::int64_t>(0, (*v)["character"].i64().value_or(0));
    if (const auto base = (*v)["rewardBase"].i64(); base && *base > 0 && *base < c.revision)
        c.reward_base = int(*base);
    if (c.reward_base) c.reward_base_digest = (*v)["rewardBaseDigest"].str().value_or("");
    if (const auto saved = (*v)["gameSave"].i64(); saved && *saved > 0 && *saved <= c.revision) c.game_save = int(*saved);
    if (c.game_save) c.game_save_digest = (*v)["gameSaveDigest"].str().value_or("");
    if (c.game_save) c.game_save_extra = (*v)["gameSaveExtraDigest"].str().value_or("");
    std::copy(bytes->begin(), bytes->end(), c.record.begin());
    if ((*v)["kuzuhamonUnlocked"].flag().value_or(false) && !read_extra(c.record, (*v)["extraForm"])) return std::nullopt;
    c.play_seconds = std::max<std::int64_t>(0, (*v)["playSeconds"].i64().value_or(0));
    c.flagged = (*v)["flagged"].flag().value_or(false);
    return c;
}

std::optional<int> parse_saved(const HttpResponse& response) {
    if (response.status != 200 && response.status != 201) return std::nullopt;
    const auto v = json::parse(response.body);
    if (!v) return std::nullopt;
    const auto revision = (*v)["revision"].i64();
    if (!revision || *revision < 1) return std::nullopt;
    return int(*revision);
}

std::string problem_code(const HttpResponse& response) {
    if (const auto v = json::parse(response.body)) return (*v)["code"].str().value_or("");
    return {};
}

std::optional<int> current_revision(const HttpResponse& response) {
    if (const auto v = json::parse(response.body))
        if (const auto r = (*v)["currentRevision"].i64(); r && *r >= 0) return int(*r);
    return std::nullopt;
}

std::vector<std::uint32_t> problem_ids(const HttpResponse& response) {
    std::vector<std::uint32_t> out;
    if (const auto v = json::parse(response.body))
        for (const auto& item : (*v)["ids"].items)
            if (const auto id = item.i64(); id && *id >= 1 && *id <= 0xFFFFFFFFLL) out.push_back(std::uint32_t(*id));
    return out;
}

} // namespace character_api

// ---------------------------------------------------------------------------
// The virtual card
// ---------------------------------------------------------------------------
std::filesystem::path online_card_folder(const std::filesystem::path& online_folder, const std::string& account, int box) {
    std::string name;
    for (const char c : account) {
        const char lower = c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
        name += (lower >= 'a' && lower <= 'z') || (lower >= '0' && lower <= '9') || lower == '-' || lower == '_' ? lower : '_';
    }
    if (name.empty()) name = "_";
    const auto folder = online_folder / name;
    return box <= 1 ? folder : folder / ("box" + std::to_string(std::min(box, int(save::kRecordsPerCopy))));
}

OnlineCard::OnlineCard(std::filesystem::path folder) : folder_(std::move(folder)), memory_(std::make_shared<save::MemoryCard>()) {
    // (Slot B has no mirror: nothing writes it.)
    if (!folder_.empty()) memory_->mirror[0] = file();
}

save::CardStore OnlineCard::store() const { return save::CardStore::memory(memory_); }

std::optional<std::vector<std::uint8_t>> OnlineCard::read() const { return store().read(0); }

bool OnlineCard::write(std::span<const std::uint8_t> gci, std::string* error) const {
    // (No .bak beside the cache: the backups below keep what a conflict replaces.)
    return store().write(0, gci, error);
}

void OnlineCard::hold(std::span<const std::uint8_t> gci) const {
    const std::lock_guard lock(memory_->lock);
    memory_->slots[0] = std::vector<std::uint8_t>(gci.begin(), gci.end());
}

void OnlineCard::forget() const {
    const std::lock_guard lock(memory_->lock);
    memory_->slots[0].reset();
}

void OnlineCard::drop() const {
    forget();
    std::error_code ec;
    if (!folder_.empty()) std::filesystem::remove(file(), ec);
}

std::optional<std::vector<std::uint8_t>> OnlineCard::read_cache_file() const {
    if (folder_.empty()) return std::nullopt;
    return save::read_whole_file(file());
}

std::optional<std::filesystem::path> OnlineCard::backup() const {
    const auto bytes = read();
    if (!bytes) return std::nullopt;
    return backup(*bytes);
}

std::optional<std::filesystem::path> OnlineCard::backup(std::span<const std::uint8_t> gci) const {
    const std::vector<std::uint8_t> bytes(gci.begin(), gci.end());
    if (folder_.empty() || !save::valid_save_gci(bytes)) return std::nullopt;
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &local);
    std::error_code ec;
    std::filesystem::create_directories(backups(), ec);
    auto target = backups() / ("online_card-" + std::string(stamp) + ".dat");
    for (int n = 2; std::filesystem::exists(target, ec) && n < 100; ++n)
        target = backups() / ("online_card-" + std::string(stamp) + "-" + std::to_string(n) + ".dat");
    if (!save::write_file_atomic(target, bytes, false)) return std::nullopt;
    return target;
}

CardCacheState OnlineCard::state() const {
    CardCacheState s;
    std::ifstream in(state_file());
    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const auto key = line.substr(0, eq);
        const auto value = line.substr(eq + 1);
        const auto digest = [&] { return value.size() == 64 && value.find_first_not_of("0123456789abcdef") == std::string::npos ? value : ""; };
        try {
            if (key == "revision") s.revision = std::max(0, std::stoi(value));
            else if (key == "play_seconds") s.play_seconds = std::max<std::int64_t>(0, std::stoll(value));
            else if (key == "pending") s.pending = value == "1";
            else if (key == "box") s.box = std::clamp(std::stoi(value), 0, int(save::kRecordsPerCopy) - 1);
            else if (key == "unique") s.unique = std::uint32_t(std::stoul(value));
            else if (key == "character") s.character = std::max<std::int64_t>(0, std::stoll(value));
            else if (key == "sent") s.sent = digest();
            else if (key == "base_digest") s.base_digest = digest();
            else if (key == "sent_extra") s.sent_extra = value;
            else if (key == "base_extra") s.base_extra = digest();
            else if (key == "pending_digest") s.pending_digest = value;
            else if (key == "staff_op" || key == "later_staff_op") {
                const bool later = key == "later_staff_op";
                auto& ids = later ? s.later_staff_ops : s.staff_ops;
                std::uint32_t id{};
                const auto end = value.data() + value.size();
                const auto parsed = std::from_chars(value.data(), end, id);
                if (parsed.ec != std::errc{} || parsed.ptr != end || id == 0 || ids.size() >= CharacterSync::kStaffNamed ||
                    std::find(ids.begin(), ids.end(), id) != ids.end()) return CardCacheState{};
                if (later && std::find(s.staff_ops.begin(), s.staff_ops.end(), id) == s.staff_ops.end()) return CardCacheState{};
                ids.push_back(id);
            }
        } catch (const std::exception&) {
            return CardCacheState{};
        }
    }
    return s;
}

bool OnlineCard::set_state(const CardCacheState& s) const {
    std::ostringstream out;
    out << "# The online character's card cache (docs/SEAMLESS.md 9); the server is the truth.\n"
        << "revision=" << s.revision << "\nplay_seconds=" << s.play_seconds << "\npending=" << (s.pending ? 1 : 0) << "\nbox=" << s.box
        << "\nunique=" << s.unique << "\n";
    if (s.character) out << "character=" << s.character << "\n";
    if (!s.sent.empty()) out << "sent=" << s.sent << "\n";
    if (!s.base_digest.empty()) out << "base_digest=" << s.base_digest << "\n";
    if (!s.sent_extra.empty()) out << "sent_extra=" << s.sent_extra << "\n";
    if (!s.base_extra.empty()) out << "base_extra=" << s.base_extra << "\n";
    if (s.pending) {
        if (!s.pending_digest.empty()) out << "pending_digest=" << s.pending_digest << "\n";
        for (auto id : s.staff_ops) out << "staff_op=" << id << "\n";
        for (auto id : s.later_staff_ops) out << "later_staff_op=" << id << "\n";
    }
    const auto text = out.str();
    return save::write_file_atomic(state_file(), std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()), false);
}

std::vector<std::uint8_t> card_with_record(const std::vector<std::uint8_t>* base, const CharacterRecord& record, int box, bool keep_others,
                                           std::uint32_t modified) {
    const auto copy_at = base ? valid_copy(*base) : std::nullopt;
    std::vector<std::uint8_t> gci(save::kGciEntrySize + save::kFileSize, 0);
    if (copy_at) {
        // The directory entry and the 8 KB header (comment, banner, icon) stay.
        std::copy_n(base->begin(), save::kGciEntrySize + save::kHeaderSize, gci.begin());
    } else {
        save::GciEntry entry;
        entry.modified = modified;
        const auto head = save::encode_gci_entry(entry);
        std::copy(head.begin(), head.end(), gci.begin());
    }
    if (modified && copy_at) put_be32(gci, 0x28, modified);
    std::vector<std::uint8_t> copy(save::kCopySize, 0);
    if (copy_at && keep_others) std::copy_n(base->begin() + std::ptrdiff_t(*copy_at), save::kCopySize, copy.begin());
    put_be32(copy, 4, save::kCopyVersion);
    const std::size_t at = 8 + std::size_t(std::clamp(box, 0, int(save::kRecordsPerCopy) - 1)) * save::kRecordStride;
    // (The game's write clears the whole 8 KB box buffer before the record, 803674C0.)
    std::fill_n(copy.begin() + std::ptrdiff_t(at), std::min(save::kRecordStride, save::kCopySize - at), std::uint8_t(0));
    std::copy(record.begin(), record.end(), copy.begin() + std::ptrdiff_t(at));
    if (record.extra) {
        const auto extra = extra_bytes(record);
        std::copy(extra.begin(), extra.end(), copy.begin() + std::ptrdiff_t(at + save::kRecordSize));
    }
    put_be32(copy, 0, save::checksum(copy));
    for (const auto offset : save::kCopyOffsets)
        std::copy(copy.begin(), copy.end(), gci.begin() + std::ptrdiff_t(save::kGciEntrySize + offset));
    return gci;
}

std::optional<CharacterRecord> record_of_box(std::span<const std::uint8_t> gci, int box, bool allow_extra) {
    if (box < 0 || box >= int(save::kRecordsPerCopy)) return std::nullopt;
    const auto at = valid_copy(gci);
    if (!at) return std::nullopt;
    CharacterRecord r{};
    const auto from = *at + 8 + std::size_t(box) * save::kRecordStride;
    // (An offline save's own story counts for nothing online: such a box never goes up.)
    if (save::has_offline_block(gci.subspan(from, save::kRecordStride))) return std::nullopt;
    const auto decoded = save::decode_box(gci.subspan(from, save::kRecordStride));
    if (!decoded || (decoded->extra && !allow_extra)) return std::nullopt;
    r.extra = decoded->extra;
    std::copy_n(gci.begin() + std::ptrdiff_t(from), save::kRecordSize, r.begin());
    return r;
}

std::optional<int> character_box(std::span<const std::uint8_t> gci, int first) {
    for (int k = 0; k < int(save::kRecordsPerCopy); ++k) {
        const int box = (std::max(first, 0) + k) % int(save::kRecordsPerCopy);
        if (const auto record = record_of_box(gci, box, true); record && record_used(*record)) return box;
    }
    return std::nullopt;
}

std::uint32_t record_unique(const CharacterRecord& r) { return be32(r, kUnique); }
bool record_used(const CharacterRecord& r) { return r[kUsed] != 0; }
std::string record_digest(const CharacterRecord& r) {
    auto outside = http_record(r);
    std::fill_n(outside.begin() + std::ptrdiff_t(save::kStoryOffset), save::kStoryBytes, std::uint8_t(0));
    return sha256_hex(outside);
}
std::string extra_digest(const CharacterRecord& r) { return r.extra ? sha256_hex(extra_bytes(r)) : std::string{}; }
std::string pending_digest(const CharacterRecord& r) { return record_digest(r) + (r.extra ? "." + extra_digest(r) : std::string{}); }

std::string record_name(const CharacterRecord& r) {
    std::u16string name;
    for (std::size_t i = 0; i < 8; ++i) {
        const char16_t c = char16_t(r[kName + 2 + i * 2] << 8 | r[kName + 3 + i * 2]);
        if (c == 0) break;
        name.push_back(c);
    }
    return save::name_from_card(name);
}

UnsentPlan plan_unsent(const CardCacheState& state, const CharacterRecord& unsent, const character_api::Character& server) {
    UnsentPlan plan;
    plan.record = unsent;
    plan.revision = server.revision;
    // (A state of 0.3.2 has no number; its base revision below tells whether it is this character's.)
    plan.another = state.character && server.character && state.character != server.character;
    if (plan.another) return plan;
    // What of it can go up now: the account's forms may have changed since that save. Without the grant an extra form it does not
    // play stays behind; with a grant that save did not know yet, the server's row of the form goes with it, not in use. A save
    // that plays the form cannot go without the grant.
    const bool granted = server.record.extra.has_value();
    auto& extra = plan.record.extra;
    if (!granted && extra && !extra->active) extra.reset();
    else if (granted && !extra) {
        extra = server.record.extra;
        extra->active = false;
    }
    // A revoked grant must never be restored by a pending private save.
    // Conversely a pre-grant cache must not erase the server's extra row.
    plan.forms = extra.has_value() != granted;
    const auto unique = record_unique(server.record);
    if (plan.forms || record_unique(unsent) != unique) return plan;
    // The int-022 review: this PC's own save that went up on the state's revision and whose answer never settled
    // it (the session ended before it went again: Android ended the app after onStop cut the PUT, the network
    // stayed away, a crash, the leave's wait ran out). The server's next revision (a create: its revision, as the
    // revisions go on after a reset) holding that very record is that write, not another PC's save.
    // With rewards written after it the save is the revision below them, which the server names by its digest. A newer
    // server names the newest save by the record its game sent, whatever was merged into it and at any distance.
    // (Those digests cover the original record alone, so the extra form has to be the same as well; but the server names
    // none without the grant, and one granted since stands beside that save, not in use. A newer server names the one
    // that game sent, too, for a change may be merged into the extra form alone; an older one's row has to be as sent.)
    const bool no_extra = !granted || (state.sent_extra.empty() && !server.record.extra->active);
    const bool same_extra = no_extra || state.sent_extra == extra_digest(server.record);
    const bool own_extra = server.game_save_extra.empty() ? same_extra : no_extra || state.sent_extra == server.game_save_extra;
    const bool own_save = own_extra && !state.sent.empty() && state.revision < server.game_save && server.game_save_digest == state.sent;
    const bool own_base = same_extra && server.reward_base > 0 && !state.sent.empty() && state.revision < server.reward_base &&
                          server.reward_base_digest == state.sent;
    const bool own_record = same_extra && !server.reward_base && !state.sent.empty() &&
                            (state.revision == 0 || state.revision == server.revision - 1) && record_digest(server.record) == state.sent;
    plan.own_write = own_save || own_base || own_record;
    // An award can have exactly the bytes this PC sent. Only the server knows whether it
    // accepted the upload. Keep the original If-Match so the merge credits the reward once
    // (after an own write whose answer was lost: that write's revision).
    // A crash between the card and state writes can leave ids for a different record.
    // (As the file holds the record, or as an earlier room entry sent it.)
    const bool match = state.pending_digest.empty() ? state.staff_ops.empty()
                                                    : state.pending_digest == pending_digest(unsent) || state.pending_digest == pending_digest(plan.record);
    // (Only a record the state names for sure goes up with what the game holds for the revision below: the cache may hold
    // the server's record with an older state.)
    const bool this_character = !state.unique || state.unique == unique;
    const bool exact = match && !state.pending_digest.empty() && this_character;
    const bool rewards = match && this_character && server.reward_base > 0 &&
                         (own_base || (state.revision >= server.reward_base && state.revision < server.revision));
    const bool sent_all = record_digest(plan.record) == state.sent &&
                          (!granted || state.sent_extra == extra_digest(unsent) || state.sent_extra == extra_digest(plan.record));
    // A grant can leave the record unchanged. When the server holds the first write, send only
    // the ids added since that PUT. If the PUT never arrived we still need the complete list.
    const bool more = plan.own_write && exact && !state.later_staff_ops.empty();
    if (plan.own_write && sent_all && !more) {
        plan.what = UnsentPlan::What::held; // (the save is that write: nothing newer to upload)
        return plan;
    }
    if (state.revision != server.revision && !own_record && !(own_save && exact) && !rewards) return plan;
    plan.what = UnsentPlan::What::upload;
    if (match) plan.upload_ops = more ? state.later_staff_ops : state.staff_ops;
    if (own_save && exact) plan.revision = server.game_save;
    else if (rewards) plan.revision = own_base ? server.reward_base : state.revision;
    if (exact) {
        plan.base_digest = plan.own_write ? state.sent : state.base_digest;
        plan.base_extra = plan.own_write ? state.sent_extra : state.base_extra;
    }
    return plan;
}

// ---------------------------------------------------------------------------
// The uploads
// ---------------------------------------------------------------------------
namespace {
// The one 404 that starts a new game: the box is taken and has no save yet (the old address: the account has no character).
bool no_save_yet(const HttpResponse& response, const character_api::Which& which) {
    if (which.character) return characters_api::refusal(response) == characters_api::Refusal::not_started;
    return response.status == 404 && character_api::problem_code(response) == "no_online_character";
}

// This character has ended: erased, or another one is in its box.
bool has_ended(const HttpResponse& response) {
    const auto refusal = characters_api::refusal(response);
    return refusal == characters_api::Refusal::replaced || refusal == characters_api::Refusal::box_empty;
}

std::uint32_t card_time_now() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    if (localtime_s(&local, &now) != 0) return 0;
#else
    if (!localtime_r(&now, &local)) return 0;
#endif
    return save::card_time(local);
}
} // namespace

CharacterSync::CharacterSync(Config config) : config_(std::move(config)) {}

const char* CharacterSync::why_name(Why why) {
    switch (why) {
    case Why::save_room: return "save room";
    case Why::stage_change: return "stage change";
    case Why::leave: return "leaving the room";
    case Why::recovered: return "an unsent save";
    case Why::staff_change: return "staff change";
    case Why::periodic: return "periodic";
    }
    return "?";
}

void CharacterSync::trace(const std::string& line) const {
    if (config_.trace) std::cout << "online-character: " << line << std::endl;
}

void CharacterSync::notice(std::string text) {
    trace("notice " + text);
    notices_.push_back(std::move(text));
}

std::vector<std::string> CharacterSync::take_notices() {
    std::vector<std::string> out;
    out.swap(notices_);
    return out;
}

std::int64_t CharacterSync::play_seconds() const { return std::int64_t(std::floor(base_play_ + session_play_)); }

save::StoryBytes record_story_bytes(const engine::RoomStory& story) {
    save::StoryBytes out{};
    std::copy(story.flags.begin(), story.flags.end(), out.begin());
    std::copy(story.folder.begin(), story.folder.end(), out.begin() + std::ptrdiff_t(story.flags.size()));
    std::size_t at = story.flags.size() + story.folder.size();
    for (const auto c : story.counters) {
        const auto u = std::uint32_t(c);
        for (int b = 3; b >= 0; --b) out[at++] = std::uint8_t(u >> (8 * b));
    }
    return out;
}

void CharacterSync::put_own_story(CharacterRecord& record) const {
    std::copy(own_story_.begin(), own_story_.end(), record.begin() + std::ptrdiff_t(save::kStoryOffset));
}

void CharacterSync::remember(std::int64_t play_seconds) const {
    CardCacheState s{revision_, play_seconds, false, box_, unique_};
    s.character = config_.which.character;
    if (revision_ > 0) {
        s.base_digest = base_digest_;
        s.base_extra = base_extra_;
    }
    config_.card.set_state(s);
}

bool CharacterSync::enter(const HttpResponse& response, std::string& error) {
    namespace api = character_api;
    const auto& card = config_.card;
    const auto& which = config_.which;
    const auto state = card.state();
    // The own story first (round G-core, 8.8): the server's record holds it (composed from the account's own story), no
    // character means none.
    kuzuhamon_unlocked_ = false;
    std::optional<api::Character> server;
    if (response.status == 200) {
        server = api::parse_character(response);
        if (!server || (which.character && (server->character != which.character || server->box != which.box))) {
            error = "The server's online character could not be read.";
            return false;
        }
        kuzuhamon_unlocked_ = server->record.extra.has_value();
        std::copy_n(server->record.begin() + std::ptrdiff_t(save::kStoryOffset), save::kStoryBytes, own_story_.begin());
    } else if (no_save_yet(response, which)) {
        own_story_.fill(0);
    } else {
        // (Any other 404 too: a box that is empty meanwhile or a server that does not know the address is no new game.)
        error = (config_.several ? "Loading the character of box " + std::to_string(which.box) : std::string("Loading the online character")) + " failed: " +
                (response.status == 0 ? response.error : api::problem_code(response).empty() ? "HTTP " + std::to_string(response.status)
                                                                                             : online::api::problem_text(response));
        return false;
    }
    // Stage C (the DB design 6): the card in play is built from the server's answer only. The cache file is read for crash
    // recovery alone: an unsent save goes up (the card holds it once the server took it, settle()) or into backups/.
    auto cached = card.read_cache_file();
    // A cache written before round G-core may hold a borrowed story (the save room wrote the engine's room story): every
    // used box gets the own story before anything uploads or backs it up.
    if (cached && save::valid_save_gci(*cached)) {
        auto own = save::with_story(*cached, own_story_);
        if (own != *cached) {
            trace("the card cache's boxes get the account's own story");
            cached = std::move(own);
        }
    }
    const auto cached_record = cached ? record_of_box(*cached, state.box, true) : std::nullopt;
    const bool unsent = state.pending && cached_record && record_used(*cached_record);
    const auto keep_aside = [&](bool another) {
        const auto kept = card.backup(*cached);
        if (!kept) return;
        if (another)
            notice("Unsent save, box " + std::to_string(which.box) + ": it was of a character that has ended, and was kept in " +
                   kept->generic_string() + ".");
        else
            notice((config_.several ? "The character of box " + std::to_string(which.box) : std::string("Your online character")) + " was saved on " +
                   kOtherMachineText + " since " + kThisMachineText + "'s last save; " + kThisMachineText + "'s unsent save was kept in " +
                   kept->generic_string() + ".");
    };
    recovering_ = false;
    card_settled_ = true;
    recovered_gci_.reset();
    entry_ = server;
    if (server) {
        revision_ = server->revision;
        unique_ = record_unique(server->record);
        base_play_ = double(server->play_seconds);
        const auto plan = unsent ? plan_unsent(state, *cached_record, *server) : UnsentPlan{};
        if (unsent && plan.what == UnsentPlan::What::held) {
            trace("enter revision " + std::to_string(revision_) + ": the server holds this PC's last save (its answer was lost)");
        } else if (unsent && plan.what == UnsentPlan::What::upload) {
            // A save of the last session that never reached the server (a
            // crash or a lost connection): it goes up first (after an own
            // write whose answer was lost: on that write's revision).
            box_ = state.box;
            revision_ = plan.revision;
            base_digest_ = plan.base_digest;
            base_extra_ = plan.base_extra;
            card_named_[std::size_t(box_)] = plan.upload_ops;
            base_play_ = double(std::max(server->play_seconds, state.play_seconds));
            entered_ = true;
            // (The card holds the server's record until the server took the save; the cache file keeps the save.)
            card.hold(card_with_record(nullptr, server->record, which.place(), false, card_time_now()));
            recovering_ = true;
            card_settled_ = false;
            recovered_gci_ = cached;
            trace("enter revision " + std::to_string(revision_) + ": an unsent save of box " + std::to_string(box_) + " goes up" +
                  (plan.own_write ? " (the server holds this PC's earlier save, whose answer was lost)" : ""));
            notice(config_.several ? "Uploading the last save of box " + std::to_string(which.box) + ", which did not reach the server before."
                                   : "Uploading the online character's last save, which did not reach the server before.");
            request(Save{plan.record, Why::recovered, card_named_[std::size_t(box_)]}, false);
            return true;
        } else if (unsent && plan.forms) {
            if (const auto kept = card.backup(*cached))
                notice("The available forms changed. Your unsent save was kept in " + kept->generic_string() + ".");
        } else if (unsent) {
            keep_aside(plan.another);
        }
        // (Nothing of the cache file: no header, no other box.)
        const auto gci = card_with_record(nullptr, server->record, which.place(), false, card_time_now());
        std::string problem;
        if (!card.write(gci, &problem)) {
            error = "The online card could not be written: " + problem;
            return false;
        }
        box_ = which.place();
        foreign_boxes_.clear();
        confirmed_ = server->record;
        hold(server->record);
        remember(server->play_seconds);
        entered_ = true;
        trace("enter revision " + std::to_string(revision_) + " unique " + std::to_string(unique_) + " name " + record_name(server->record) +
              " play " + std::to_string(server->play_seconds));
        return true;
    }
    revision_ = 0;
    base_digest_.clear();
    base_extra_.clear();
    unique_ = 0;
    base_play_ = 0;
    const bool another = state.character && which.character && state.character != which.character;
    if (unsent && state.revision == 0 && !another && !cached_record->extra) {
        // A new character whose first upload never arrived.
        box_ = state.box;
        base_play_ = double(state.play_seconds);
        entered_ = true;
        // (No card until the server took it: the cache file keeps the save.)
        card.forget();
        recovering_ = true;
        card_settled_ = false;
        recovered_gci_ = cached;
        trace("enter without a character: the unsent new character of box " + std::to_string(box_) + " goes up");
        notice("Uploading your new online character, which did not reach the server before.");
        request(Save{*cached_record, Why::recovered}, false);
        return true;
    }
    if (unsent && another) keep_aside(true);
    else if (cached && cached_record && record_used(*cached_record))
        if (const auto kept = card.backup(*cached))
            trace("the server has no online character; the old card cache was kept in " + kept->generic_string());
    card.drop();
    box_ = which.place();
    remember(0);
    entered_ = true;
    trace("enter without a character (a new game)");
    return true;
}

void CharacterSync::card_written(int box) {
    if (!entered_ || box < 0 || box >= int(save::kRecordsPerCopy)) return;
    const auto gci = config_.card.read();
    const auto record = gci ? record_of_box(*gci, box, kuzuhamon_unlocked_) : std::nullopt;
    if (!record || !record_used(*record)) {
        trace("card_written box " + std::to_string(box) + ": no character in the card file");
        return;
    }
    if (foreign_ || (unique_ && record_unique(*record) != unique_)) {
        // (Called from this box later, it is still another character, even with the online character's UNIQUE.)
        foreign_boxes_.insert(box);
        if (config_.several)
            notice("Box " + std::to_string(box + 1) + " of the save room holds another character than the one you are playing, so it was not "
                   "saved online. " +
                   std::string(box == box_ ? "Your character was in that box: go offline and press Play again to have it on the card. " : "") +
                   "A new character starts in Online > Your characters.");
        else
            notice("Box " + std::to_string(box + 1) + " holds another character than your online character, so it was not uploaded. " +
                   std::string(box == box_ ? "Your online character was in that box: go offline and press Play again to have it on the card. "
                                           : "") +
                   "Reset the online character (Online > Account) to start a new one.");
        skip_told_ = true;
        return;
    }
    foreign_boxes_.erase(box);
    box_ = box;
    // (The game wrote this box at this step: its record holds the named list as it is now.)
    card_named_[std::size_t(box)] = named_;
    request(Save{*record, Why::save_room, named_}, false);
}

void CharacterSync::new_game(std::uint32_t unique) {
    title_choice_ = TitleChoice::made_new;
    named_.clear(); // (a new character holds no staff op)
    kit_due_ = staff_due_ = -1;
    // (Without an online character yet the new one becomes it.)
    if (!entered_ || (revision_ == 0 && unique_ == 0)) return;
    trace("new character (unique " + std::to_string(unique) + ") while the online character (unique " + std::to_string(unique_) +
          ") exists: not uploaded if the game starts with it");
    // (Told at once, at the status window: B back to the character select and Call Digimon still plays the online one.)
    notice(config_.several ? "You made a NEW character, but this box already has one. The new one is not saved online. To play yours, go back (B) to "
                             "the character select and call it from the card; to make another one, go offline and choose New character in "
                             "Online > Your characters."
                           : "You made a NEW character, but your account already has an online character. The new one is not saved online. To play your "
                             "online character, go back (B) to the character select and call it from the card; to start over, reset it in Online > "
                             "Account first.");
}

void CharacterSync::character_called(int box, std::uint32_t unique) {
    title_choice_ = TitleChoice::called;
    called_box_ = box;
    // GM4b: the game plays that box's record now; the named list is the one it was written with (an op applied since
    // is not in the game any more).
    if (box >= 0 && box < int(save::kRecordsPerCopy)) {
        named_ = card_named_[std::size_t(box)];
        kit_due_ = staff_due_ = -1; // loading a card is not a new edit
        std::erase_if(named_, [&](std::uint32_t id) { return refused_ops_.contains(id); });
    }
    trace("called box " + std::to_string(box) + " (unique " + std::to_string(unique) + ")");
}

void CharacterSync::game_started() {
    since_snapshot_ = 0;
    const bool has_online = entered_ && !(revision_ == 0 && unique_ == 0);
    const bool made_new = title_choice_ == TitleChoice::made_new;
    const bool foreign_box = title_choice_ == TitleChoice::called && foreign_boxes_.contains(called_box_);
    title_choice_ = TitleChoice::none;
    if (has_online && (made_new || foreign_box)) {
        foreign_ = true;
        skip_told_ = true;
        trace(made_new ? std::string("the game starts with a new character: its saves are not uploaded")
                       : "the game starts with box " + std::to_string(called_box_) + ", another character: its saves are not uploaded");
        if (foreign_box)
            notice("Box " + std::to_string(called_box_ + 1) + " holds another character than your online character: this game is not "
                   "saved online.");
        return;
    }
    foreign_ = false;
    skip_told_ = false;
}

void CharacterSync::keep_here(std::string problem, std::string told) {
    if (!entered_ || auth_blocked_) return;
    // (A waiting or owed save stays as it is, pending in the card cache: nothing goes up any more, and idle() no longer
    // counts it, so the leave does not wait for it. int-022 review: the leave waited its whole 8 s, the window frozen.)
    auth_blocked_ = true;
    last_problem_ = std::move(problem);
    notice(std::move(told));
}

void CharacterSync::replaced() {
    trace("replaced by another connection of the account: saves stay pending in the card cache");
    keep_here(std::string("this account went online on ") + kOtherMachineText,
              std::string("This account went online on ") + kOtherMachineText + ", so " + kThisMachineText +
                  " stopped saving the online character. Its progress since the last save stays on " + kThisMachineText +
                  " and goes up the next time you play online here if the character was not saved elsewhere meanwhile.");
}

void CharacterSync::wrong_box() {
    trace("the relay opened another box: saves stay pending in the card cache");
    keep_here("the server opened another box",
              std::string("The server opened another box than the one you chose, so nothing was saved online. Your progress since the last save stays on ") +
                  kThisMachineText + " and goes up the next time you play this character here.");
}

void CharacterSync::skipped(Why why) {
    trace(std::string("auto save (") + why_name(why) + ") skipped: another character than the online one");
    if (skip_told_) return;
    skip_told_ = true;
    notice(config_.several ? "This game is not the character you chose, so it is not saved online. Load yours at the title, or start a new one in "
                             "Online > Your characters."
                           : "This game is not your online character, so it is not saved online. Load your online character at the title, or reset it in "
                             "Online > Account to start a new one.");
}

bool CharacterSync::staff_save_due() const {
    const bool due = (staff_due_ >= 0 && now_ >= staff_due_ && !named_.empty()) || (kit_due_ >= 0 && now_ >= kit_due_);
    return due && now_ >= next_staff_save_ && entered_ && !foreign_ && !leaving_ && !blocked() && idle() && !recovering_;
}

bool CharacterSync::periodic_save_due() const {
    // Wait for a scheduled batch, including its rate limit. A refused write
    // can leave named IDs without a deadline. Carry them on the next save.
    return since_snapshot_ >= 60 && kit_due_ < 0 && (named_.empty() || staff_due_ < 0) && entered_ && !foreign_ && !leaving_ &&
           !blocked() && idle() && !recovering_;
}

void CharacterSync::auto_save(const CharacterRecord& record, Why why) {
    if (why == Why::periodic) {
        if (!periodic_save_due()) return;
        since_snapshot_ = 0;
    } else if (why == Why::staff_change) {
        if (!staff_save_due()) return;
        // The API allows 12 character writes per minute by default. Keep room for stage and leave
        // saves. A refused save must not cause another attempt every frame. Normal retries own it.
        next_staff_save_ = now_ + 10;
        staff_due_ = -1;
    }
    if (!entered_ || !record_used(record)) return;
    if (foreign_ || (unique_ && record_unique(record) != unique_)) {
        skipped(why);
        return;
    }
    // A stage change or leaving can already cover the new equipment.
    kit_due_ = -1;
    request(Save{record, why, named_}, true);
}

void CharacterSync::staff_applied(std::uint32_t id) {
    if (id == 0 || refused_ops_.contains(id) || std::find(named_.begin(), named_.end(), id) != named_.end()) return;
    // Only applied data ops reach this list. Batch a burst from the first edit, so the next
    // edit cannot keep pushing the deadline out. Healing alone never starts a character upload.
    if (staff_due_ < 0 || named_.empty()) staff_due_ = now_ + 2;
    named_.push_back(id);
    if (named_.size() <= kStaffNamed) return;
    // (At most kStaffNamed: the oldest leaves the list.)
    ++staff_overflow_;
    trace("staff op " + std::to_string(named_.front()) + " leaves the named list unnamed (" + std::to_string(kStaffNamed) +
          " applied data ops wait for an accepted upload)");
    named_.erase(named_.begin());
}

void CharacterSync::request(const Save& given, bool write_cache) {
    // Reset even on an unchanged character. An idle player costs one comparison a minute.
    since_snapshot_ = 0;
    if (given.record.extra.has_value() != kuzuhamon_unlocked_) {
        notice("The saved forms no longer match your account. Reconnect to load your online character again.");
        return;
    }
    // A guest's cached or uploaded records carry the account's own story (round G-core, 8.8): the engine's records hold the
    // room owner's story in someone else's room, and the "unchanged" check below compares like with like. The room owner's
    // engine story is his own: his records keep it (a save that only moved his story on is not "unchanged").
    Save save = given;
    if (config_.guest) put_own_story(save.record);
    if (blocked_) {
        // (The conflict's reload put the server's character into the card and its cache file, but the game's later card
        // writes (the save room) still land in the cache file, while its state keeps the server's revision with nothing
        // pending: no room entry uploads them, since stage C the card in play is built from the server's answer and the
        // cache is read for an unsent save only. The session's later progress goes into the backup the conflict made,
        // which keeps the newest.)
        std::string where;
        if (blocked_backup_) {
            const auto before = save::read_whole_file(*blocked_backup_);
            const auto gci = card_with_record(before && save::valid_save_gci(*before) ? &*before : nullptr, save.record, box_, true, card_time_now());
            if (save::write_file_atomic(*blocked_backup_, gci, false)) where = ", kept in " + blocked_backup_->generic_string();
        }
        trace(std::string("save (") + why_name(save.why) + ") not uploaded: blocked (" + last_problem_ + ")" + where);
        return;
    }
    // A set to the current value can still have an operation id the server needs to consume.
    if (confirmed_ && *confirmed_ == save.record && save.staff_ops.empty() && in_flight_ == 0 && !waiting_ && !resend_) {
        trace(std::string("save (") + why_name(save.why) + ") unchanged since revision " + std::to_string(revision_));
        return;
    }
    // The cache first: a crash before the answer leaves a pending save that
    // the next room entry uploads.
    const auto& card = config_.card;
    if (write_cache) {
        const auto before = card.read();
        const auto gci = card_with_record(before ? &*before : nullptr, save.record, box_, true, card_time_now());
        std::string problem;
        if (!card.write(gci, &problem)) trace("the card cache could not be written: " + problem);
        else card_named_[std::size_t(box_)] = save.staff_ops;
    }
    pending_digest_ = pending_digest(save.record);
    store_state(true, record_unique(save.record));
    if (auth_blocked_) {
        // (Pending in the cache: the next room entry, after a new login, uploads it.)
        trace(std::string("save (") + why_name(save.why) + ") kept in the card cache, not uploaded (" + last_problem_ + ")");
        return;
    }
    // One upload at a time, and none before a retry is due (a rate limit):
    // the newest save waits and replaces an older waiting one.
    if (in_flight_ || resend_ || (retry_at_ >= 0 && now_ < retry_at_)) {
        waiting_ = save;
        return;
    }
    waiting_.reset();
    send(save);
}

void CharacterSync::store_state(bool pending, std::uint32_t unique) const {
    CardCacheState s{revision_, play_seconds(), pending, box_, unique_ ? unique_ : unique};
    if (unsettled_) {
        s.sent = record_digest(flying_.record);
        s.sent_extra = extra_digest(flying_.record);
    }
    if (pending) {
        s.pending_digest = pending_digest_;
        s.staff_ops = card_named_[std::size_t(box_)];
        if (unsettled_) {
            for (const auto id : s.staff_ops)
                if (std::find(flying_.staff_ops.begin(), flying_.staff_ops.end(), id) == flying_.staff_ops.end()) s.later_staff_ops.push_back(id);
        }
    }
    s.character = config_.which.character;
    if (revision_ > 0) {
        s.base_digest = base_digest_;
        s.base_extra = base_extra_;
    }
    config_.card.set_state(s);
}

void CharacterSync::hold(const CharacterRecord& record) {
    base_digest_ = record_digest(record);
    base_extra_ = extra_digest(record);
}

void CharacterSync::leaving() {
    leaving_ = true;
    if (retry_at_ >= 0 && !rate_limited_) retry_at_ = now_;
}

void CharacterSync::send(const Save& save) {
    flying_ = save;
    // (GM4b: never an id a 422 refused; the development hook's id once, beside a real one.)
    std::erase_if(flying_.staff_ops, [&](std::uint32_t id) { return refused_ops_.contains(id); });
    if (config_.test_unknown_staff_op && !test_unknown_sent_ && !flying_.staff_ops.empty()) {
        flying_.staff_ops.push_back(config_.test_unknown_staff_op);
        test_unknown_sent_ = true;
    }
    sent_play_ = session_play_;
    retry_at_ = -1;
    rate_limited_ = false;
    // (Named in the card state before it leaves: should no answer settle it, the next room entry knows the server's next
    // revision as this PC's own write.)
    unsettled_ = true;
    store_state(true, record_unique(save.record));
    in_flight_ = config_.submit(character_api::put_request(flying_.record, revision_, play_seconds(), config_.context, flying_.staff_ops,
                                                           config_.which, base_digest_, base_extra_));
    std::string ops;
    for (const auto id : flying_.staff_ops) ops += (ops.empty() ? " staff ops " : ",") + std::to_string(id);
    trace(std::string("upload (") + why_name(save.why) + ") if-match " + std::to_string(revision_) + " play " + std::to_string(play_seconds()) +
          " box " + std::to_string(box_) + ops);
}

void CharacterSync::reload(bool load) {
    reload_ = config_.submit(character_api::get_request(load, config_.which));
}

void CharacterSync::after_reload(const HttpResponse& response) {
    const auto& card = config_.card;
    if (const auto server = character_api::parse_character(response)) {
        kuzuhamon_unlocked_ = server->record.extra.has_value();
        revision_ = server->revision;
        unique_ = record_unique(server->record);
        base_play_ = double(server->play_seconds);
        session_play_ = 0;
        unsettled_ = false;
        std::copy_n(server->record.begin() + std::ptrdiff_t(save::kStoryOffset), save::kStoryBytes, own_story_.begin());
        const auto before = card.read();
        std::string problem;
        if (card.write(card_with_record(before ? &*before : nullptr, server->record, config_.which.place(), false, card_time_now()), &problem)) {
            card_settled_ = true;
            card_named_ = {}; // (the server's record: its base holds what it holds)
        } else trace("the card cache could not be written: " + problem);
        box_ = config_.which.place();
        confirmed_ = server->record;
        hold(server->record);
        remember(server->play_seconds);
        trace("reloaded revision " + std::to_string(revision_));
    } else if (has_ended(response)) {
        end(online::api::problem_text(response), false);
    } else if (no_save_yet(response, config_.which)) {
        kuzuhamon_unlocked_ = false;
        revision_ = 0;
        base_digest_.clear();
        base_extra_.clear();
        unique_ = 0;
        unsettled_ = false;
        own_story_.fill(0);
        card.drop();
        card_settled_ = true;
        box_ = config_.which.place();
        remember(0);
        trace("reloaded: the server has no online character now");
    } else {
        trace("reload failed: HTTP " + std::to_string(response.status));
    }
}

void CharacterSync::end(std::string reason, bool keep) {
    if (keep) {
        // The save is in the card and its cache (a recovered one in the cache file only).
        blocked_backup_ = recovering_ && recovered_gci_ ? config_.card.backup(*recovered_gci_) : config_.card.backup();
        waiting_.reset();
        resend_ = false;
        unsettled_ = false;
        // (Else pending as before: the next entry tries to keep it again, and by its number never sends it.)
        if (blocked_backup_) store_state(false);
    }
    blocked_ = true;
    recovering_ = false;
    last_problem_ = std::move(reason);
    ended_ = (config_.several ? "The character of box " + std::to_string(config_.which.box) : std::string("Your online character")) +
             " has ended on the server (erased on " + kOtherMachineText + " or on the website)." +
             (blocked_backup_ ? " Its last save was kept in " + blocked_backup_->generic_string() + "." : "");
    trace("the character has ended: " + last_problem_ + (blocked_backup_ ? " (kept in " + blocked_backup_->generic_string() + ")" : ""));
}

void CharacterSync::recovery_refused() {
    recovering_ = false;
    card_settled_ = true;
    std::string where;
    if (recovered_gci_)
        if (const auto kept = config_.card.backup(*recovered_gci_)) where = " (kept in " + kept->generic_string() + ")";
    box_ = config_.which.place();
    foreign_boxes_.clear();
    session_play_ = 0;
    if (entry_) {
        revision_ = entry_->revision;
        card_named_ = {};
        base_play_ = double(entry_->play_seconds);
        confirmed_ = entry_->record;
        hold(entry_->record);
        std::string problem;
        if (!config_.card.write(card_with_record(nullptr, entry_->record, box_, false, card_time_now()), &problem))
            trace("the card cache could not be written: " + problem); // (the memory holds that card already)
        remember(entry_->play_seconds);
    } else {
        base_play_ = 0;
        unique_ = 0;
        confirmed_.reset();
        config_.card.drop();
        remember(0);
    }
    trace("the recovered save was refused: the card holds the room entry's server character" + where);
    notice("Your online character's last save was not taken by the server" + where + "; the card holds the server's character.");
}

bool CharacterSync::settle(const std::function<HttpResponse(std::uint64_t)>& wait, std::string& error) {
    // (At most the recovered save, then the reload after it or after its 409.)
    for (int step = 0; step < 4; ++step) {
        const std::uint64_t id = reload_ ? reload_ : recovering_ ? in_flight_ : 0;
        if (!id || !wait) break;
        on_response(id, wait(id));
    }
    if (!ended_.empty()) {
        error = ended_;
        return false;
    }
    if (card_settled_) return true;
    error = recovering_ ? "The online character's last save could not be uploaded" + (last_problem_.empty() ? std::string() : " (" + last_problem_ + ")") +
                              ". It stays on " + kThisMachineText + ": press Play again to try once more."
                        : "The online character could not be loaded again after its last save went up. Press Play again.";
    trace("the card is not settled: " + error);
    return false;
}

bool CharacterSync::on_response(std::uint64_t id, const HttpResponse& response) {
    namespace api = character_api;
    if (id == 0) return false;
    if (id == reload_) {
        reload_ = 0;
        after_reload(response);
        return true;
    }
    if (id != in_flight_) return false;
    in_flight_ = 0;
    const auto& card = config_.card;
    if (const auto revision = api::parse_saved(response)) {
        revision_ = *revision;
        hold(flying_.record); // (what the game holds; the server may have merged a change into it)
        unique_ = record_unique(flying_.record);
        // The play time the upload reported is the character's from now on.
        base_play_ += sent_play_;
        session_play_ -= sent_play_;
        confirmed_ = flying_.record;
        resend_ = false; // (the server holds flying_ now: a newer save goes on this revision)
        unsettled_ = false;
        ++uploads_;
        caught_up_ += achievements::parse_server_unlocks(response).caught_up;
        last_problem_.clear();
        races_ = 0;
        // GM4b: the server holds the named ops from this revision on (their consumed revision): no later upload names them.
        const auto named = [&](std::uint32_t id) { return std::find(flying_.staff_ops.begin(), flying_.staff_ops.end(), id) != flying_.staff_ops.end(); };
        std::erase_if(named_, named);
        if (named_.empty()) staff_due_ = -1;
        for (auto& box : card_named_) std::erase_if(box, named);
        store_state(waiting_.has_value());
        trace(std::string("saved (") + why_name(flying_.why) + ") revision " + std::to_string(revision_) +
              (flying_.staff_ops.empty() ? std::string() : " (" + std::to_string(flying_.staff_ops.size()) + " staff ops named)"));
        if (flying_.why == Why::save_room) notice("Online character saved.");
        if (recovering_) {
            // (Stage C: the card gets the server's record of this revision, read again: the server may have merged an
            // edit into the save.)
            recovering_ = false;
            reload(true);
        }
        if (waiting_) {
            const Save next = *waiting_;
            waiting_.reset();
            const bool more = std::any_of(next.staff_ops.begin(), next.staff_ops.end(), [&](std::uint32_t id) { return !named(id); });
            if (*confirmed_ == next.record && !more) store_state(false);
            else if (!auth_blocked_) send(next);
            else waiting_ = next; // (pending in the cache: the next room entry; replaced() came while this one flew)
        }
        return true;
    }
    const auto code = api::problem_code(response);
    const std::string text = online::api::problem_text(response);
    // A 409 that names the very revision this save was based on is no save
    // from elsewhere: the server's write lost a race (a database deadlock
    // with another account's write). The same save goes again shortly.
    if (response.status == 409 && api::current_revision(response) == revision_ && races_ < 3) {
        ++races_;
        // (The server is still at the save's base revision: it holds no lost earlier write of flying_ either.)
        resend_ = false;
        unsettled_ = false;
        if (!waiting_) waiting_ = flying_;
        retry_at_ = now_ + 2.0;
        trace("409 at the same revision " + std::to_string(revision_) + " (a lost race on the server): retry in 2 s");
        return true;
    }
    if (has_ended(response)) {
        end(text, true);
        return true;
    }
    if (response.status == 409 || (response.status == 404 && revision_ > 0 && (!config_.which.character || no_save_yet(response, config_.which)))) {
        // Saved from another PC (or traded with, or reset) meanwhile: never overwrite it.
        blocked_ = true;
        waiting_.reset();
        resend_ = false;
        last_problem_ = "the online character changed on the server";
        // (A recovered save is the cache file's, not the card's: the card holds the room entry's server record. Blocked,
        // nothing goes up; the reload gives the card the server's newest.)
        const auto kept = recovering_ && recovered_gci_ ? card.backup(*recovered_gci_) : card.backup();
        recovering_ = false;
        card_settled_ = true;
        blocked_backup_ = kept;
        trace("conflict " + code + " current " + std::to_string(api::current_revision(response).value_or(-1)) + ": reloading");
        notice(std::string("Your online character was saved on ") + kOtherMachineText + " meanwhile, traded with or reset. " + kThisMachineTextStart +
               "'s progress was NOT uploaded" +
               (kept ? " (kept in " + kept->generic_string() + ")" : std::string()) +
               "; the card now holds the server's character. Go offline and press Play again to go on with it.");
        reload();
        return true;
    }
    if (response.status == 429 || response.status == 0 || response.status >= 500 || (response.status == 404 && config_.which.character)) {
        // Busy or unreachable: a save again later. Without an answer (0) or after a server error the server may have
        // written this save: it goes again first, on the revision it was based on (resend_, until an answer settles
        // it), whether a newer save waits already or comes before the retry; the newer one goes after it. A rate limit
        // (429) wrote nothing: a newer save replaces this one, unless this one is still owed from a lost answer.
        // Leaving the room (leaving()), the owed save goes again after 1 s: the leave waits a few seconds only.
        rate_limited_ = response.status == 429;
        if (!rate_limited_) resend_ = true;
        else if (!resend_) {
            unsettled_ = false;
            if (!waiting_) waiting_ = flying_;
        }
        const double wait = rate_limited_ ? 20.0 : leaving_ ? 1.0 : 10.0;
        retry_at_ = now_ + wait;
        if (last_problem_.empty())
            notice("The online character could not be saved yet (" + text + "); trying again.");
        last_problem_ = text;
        trace("upload failed (" + std::to_string(response.status) + " " + text + "), retry in " + std::to_string(int(wait)) + " s");
        return true;
    }
    if (response.status == 401 || response.status == 403 || response.status == 426) {
        // The login ended (logged out everywhere, a new password on another
        // PC) or the version is too old: the saves go on into the card cache
        // as pending (this one is there already), and the next room entry
        // uploads the newest when the server still has this revision.
        // (A refused resend leaves the lost write's record named in the card state: the server may hold it.)
        auth_blocked_ = true;
        if (!resend_) unsettled_ = false;
        waiting_.reset();
        resend_ = false;
        store_state(true, record_unique(flying_.record));
        last_problem_ = text;
        notice("The online character cannot be uploaded now (" + text + "). It is kept on " + kThisMachineText +
               " and goes up when you play online again.");
        trace("refused (" + std::to_string(response.status) + " " + code + "): saves stay pending in the card cache");
        return true;
    }
    // GM4b: 422 staff_op_unknown names the refused ids: exactly those are dropped (this save, the list, every later
    // upload of the room session), and the same save goes again on the same revision, once (the server wrote nothing;
    // a second one refuses the save like any 422).
    // A recovered save older than the server's revision does not go again without the ids it names: on refusal it stays in
    // the backups. The same on this game's own merged save, at the same revision (the digest both name), whether the merge
    // changed the record or the extra form.
    const bool on_own_merge = entry_ && !base_digest_.empty() && entry_->game_save == revision_ && entry_->game_save_digest == base_digest_ &&
                              (record_digest(entry_->record) != base_digest_ ||
                               (!base_extra_.empty() && entry_->game_save_extra == base_extra_ && extra_digest(entry_->record) != base_extra_));
    if (response.status == 422 && code == "staff_op_unknown" && !(recovering_ && entry_ && (entry_->revision > revision_ || on_own_merge))) {
        if (const auto ids = api::problem_ids(response); !ids.empty()) {
            refused_ops_.insert(ids.begin(), ids.end());
            const auto refused = [&](std::uint32_t id) { return refused_ops_.contains(id); };
            std::erase_if(named_, refused);
            for (auto& box : card_named_) std::erase_if(box, refused);
            if (waiting_) std::erase_if(waiting_->staff_ops, refused);
            std::string list;
            for (const auto op : ids) list += (list.empty() ? "" : ",") + std::to_string(op);
            const bool again = !flying_.staff_retried;
            trace("staff_op_unknown: the server refused staff ops " + list + (again ? "; dropped, the same save goes again" : "; dropped"));
            if (again) {
                Save retry = flying_;
                retry.staff_retried = true;
                if (!resend_) unsettled_ = false;
                resend_ = false;
                send(retry);
                return true;
            }
        }
    }
    // 422 (the record failed the server's checks) and the rest: this save is
    // refused; the next one may pass.
    last_problem_ = text;
    if (!resend_) unsettled_ = false;
    resend_ = false;
    notice("The server refused the online character's save: " + text);
    trace("refused (" + std::to_string(response.status) + " " + code + "): " + text);
    if (recovering_) {
        recovery_refused();
        return true;
    }
    if (waiting_) {
        const Save next = *waiting_;
        waiting_.reset();
        send(next);
    } else {
        store_state(false);
    }
    return true;
}

void CharacterSync::tick(double now) {
    now_ = now;
    if (retry_at_ >= 0 && now >= retry_at_ && in_flight_ == 0 && (waiting_ || resend_) && !blocked_ && !auth_blocked_) {
        if (resend_) {
            // (The save whose answer was lost, on the revision it was based on; waiting_ goes after its answer.
            // resend_ stays until an answer settles it: another lost answer or a rate limit sends it again.)
            const Save again = flying_;
            send(again);
            return;
        }
        const Save next = *waiting_;
        waiting_.reset();
        send(next);
    }
}

std::string CharacterSync::status_text() const {
    if (!entered_) return "Online character: not loaded";
    if (blocked_) return "Online character: not saving (" + last_problem_ + ")";
    if (foreign_ || skip_told_)
        return config_.several ? "Online character: not saving (this game is another character; load the one you chose at the title)"
                               : "Online character: not saving (this game is another character; load your online character at the title, or reset it in "
                                 "Online > Account to start a new one)";
    if (auth_blocked_)
        return std::string("Online character: kept on ") + kThisMachineText + ", uploaded when you play online again (" + last_problem_ + ")";
    if (in_flight_ || waiting_ || resend_) return "Online character: saving...";
    if (revision_ == 0) return "Online character: none yet (a new game makes it)";
    return "Online character: saved (revision " + std::to_string(revision_) + ")";
}

} // namespace dw4::game::online
