// The additional form in an offline save (docs/SAVES.md, "The additional
// form"). A box stays what the original wrote: a record any version of the
// port, Dolphin and a GameCube can load. While she is the form in use the
// record shows the character as one of its original forms; her own values
// stand in a block in the unused rest of the 8 KB box:
//
//   +0   u32 DW4K, u16 version, u8 form, u8 in use
//   +8   u32 UNIQUE, i32 level, i32 EXP, 9 x i32 skills, 11 x i32 boosts
//   +100 u32 sum of the name, u32 sum of the record it was written with
//   +108 i32 HP, maximum HP, MP, maximum MP
//   +124 3 x i32 power sockets, u64 equipped devices (bit n: device n)
//   +144 u32 sum of the words before it
//
// Another program that plays the character on writes a new record: the sum
// differs, so she is not in use any more and keeps her progress. The original
// carries the block through its own saves (it never clears the box buffer).
// The port up to 0.3.2 clears the box it writes and leaves the file's header
// alone: a copy of the four blocks in the header's unused end brings them back
// (for a box without one: 0 and the sum of its record, so that a box nobody
// wrote since is known, and another save of the same character gets nothing).
#include "dw4/card_store.hpp"
#include "dw4/engine/extra_forms.hpp"
#include "dw4/save_data.hpp"

#include <algorithm>

namespace dw4::save {
namespace {
namespace forms = engine::extra_forms;

constexpr std::uint32_t kMagic = 0x4457344B; // DW4K
constexpr std::uint16_t kVersion = 1;
constexpr std::size_t kBlock = 148, kBlockSum = kBlock - 4;
using Block = std::array<std::uint8_t, kBlock>;

// Record offsets (save_data.cpp).
constexpr std::size_t kUnique = 4, kName = 40, kNameEnd = 72;

// The header ends with 2816 unused bytes behind the comment, the banner and
// the icon (64 + 3680 + 1632).
constexpr std::size_t kMirror = 0x1800, kMirrorHead = 8;
static_assert(kMirror >= 64 + 3680 + 1632 && kMirror + kMirrorHead + kRecordsPerCopy * kBlock <= kHeaderSize);
static_assert(kRecordSize + kBlock <= kRecordStride);

std::uint32_t get32(std::span<const std::uint8_t> b, std::size_t at) {
    return std::uint32_t(b[at]) << 24 | std::uint32_t(b[at + 1]) << 16 | std::uint32_t(b[at + 2]) << 8 | b[at + 3];
}
void put32(std::span<std::uint8_t> b, std::size_t at, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + std::size_t(i)] = std::uint8_t(v >> (24 - 8 * i));
}
std::uint32_t sum(std::span<const std::uint8_t> b, std::size_t from, std::size_t to) {
    std::uint32_t total = 0;
    for (std::size_t at = from; at + 4 <= to; at += 4) total += get32(b, at);
    return total;
}
// What another program would change by playing the character. (Without the
// loot box number and the story: neither says anything about its form.)
std::uint32_t record_sum(std::span<const std::uint8_t> record) {
    return sum(record, kUnique, kStoryOffset) + sum(record, kStoryOffset + kStoryBytes, kRecordSize);
}
std::uint32_t name_sum(std::span<const std::uint8_t> record) { return sum(record, kName, kNameEnd); }

constexpr std::uint32_t kEquipped = 1u << 10; // packed device word

std::uint64_t equipped(const Record& r) {
    std::uint64_t bits = 0;
    for (std::size_t i = 0; i < r.devices.size(); ++i)
        if (r.devices[i] != -1 && (std::uint32_t(r.devices[i]) & kEquipped)) bits |= std::uint64_t(1) << i;
    return bits;
}
void equip(Record& r, std::uint64_t bits) {
    for (std::size_t i = 0; i < r.devices.size(); ++i) {
        if (r.devices[i] == -1) continue;
        const auto word = std::uint32_t(r.devices[i]) & ~kEquipped;
        r.devices[i] = std::int32_t(bits >> i & 1 ? word | kEquipped : word);
    }
}

OriginalForm shown(const Record& r) {
    return {r.digimon, r.level, r.hp, r.max_hp, r.mp, r.max_mp, r.power_socket, equipped(r)};
}
void show(Record& r, const OriginalForm& form) {
    r.digimon = form.digimon;
    r.level = form.level;
    r.hp = form.hp;
    r.max_hp = form.max_hp;
    r.mp = form.mp;
    r.max_mp = form.max_mp;
    r.power_socket = form.power_socket;
    equip(r, form.equipped);
}

// A record from elsewhere (the online character's box) names no original
// form: the one with the highest level. Its HP and MP follow at the load.
OriginalForm original_of(const Record& r) {
    if (r.original) return *r.original;
    std::size_t best = std::size_t(forms::actor_source);
    bool found = false;
    for (std::size_t s = 0; s < r.base_isuse.size(); ++s)
        if (r.base_isuse[s] && (!found || r.base_level[s] > r.base_level[best])) {
            best = s;
            found = true;
        }
    auto form = shown(r);
    form.digimon = forms::original_models[best];
    form.level = r.base_level[best];
    return form;
}

bool valid(const Block& b) {
    if (get32(b, 0) != kMagic || (b[4] << 8 | b[5]) != kVersion || b[6] != forms::kuzuhamon || b[7] > 1 ||
        get32(b, kBlockSum) != sum(b, 0, kBlockSum))
        return false;
    const auto in = [&](std::size_t at, std::int32_t low, std::int32_t high) {
        const auto v = std::int32_t(get32(b, at));
        return v >= low && v <= high;
    };
    bool ok = in(12, 1, 999) && in(16, 0, 0x7FFFFFFF);
    for (std::size_t i = 0; i < 9; ++i) ok = ok && in(20 + i * 4, 0, 9999);
    for (std::size_t i = 0; i < 11; ++i) ok = ok && in(56 + i * 4, 0, 99999);
    for (std::size_t i = 0; i < 4; ++i) ok = ok && in(108 + i * 4, 0, 99999);
    for (std::size_t i = 0; i < 3; ++i) ok = ok && in(124 + i * 4, -1, 35);
    return ok;
}
bool belongs(const Block& b, std::span<const std::uint8_t> record) {
    return record[0] != 0 && get32(b, 8) == get32(record, kUnique) && get32(b, 100) == name_sum(record);
}
std::optional<Block> block_at(std::span<const std::uint8_t> bytes, std::span<const std::uint8_t> record) {
    Block b;
    std::copy_n(bytes.begin(), kBlock, b.begin());
    if (!valid(b) || !belongs(b, record)) return std::nullopt;
    return b;
}

Block make_block(const Record& r, std::span<const std::uint8_t> written) {
    Block b{};
    const auto& form = *r.extra;
    put32(b, 0, kMagic);
    b[5] = std::uint8_t(kVersion);
    b[6] = std::uint8_t(forms::kuzuhamon);
    b[7] = form.active ? 1 : 0;
    put32(b, 8, r.unique);
    put32(b, 12, std::uint32_t(form.level));
    put32(b, 16, std::uint32_t(form.exp));
    for (std::size_t i = 0; i < form.skill.size(); ++i) put32(b, 20 + i * 4, std::uint32_t(form.skill[i]));
    for (std::size_t i = 0; i < form.upcnt.size(); ++i) put32(b, 56 + i * 4, std::uint32_t(form.upcnt[i]));
    put32(b, 100, name_sum(written));
    put32(b, 104, record_sum(written));
    if (form.active) {
        const auto hers = shown(r);
        const std::array values{hers.hp, hers.max_hp, hers.mp, hers.max_mp};
        for (std::size_t i = 0; i < values.size(); ++i) put32(b, 108 + i * 4, std::uint32_t(values[i]));
        for (std::size_t i = 0; i < hers.power_socket.size(); ++i) put32(b, 124 + i * 4, std::uint32_t(hers.power_socket[i]));
        put32(b, 136, std::uint32_t(hers.equipped >> 32));
        put32(b, 140, std::uint32_t(hers.equipped));
    }
    put32(b, kBlockSum, sum(b, 0, kBlockSum));
    return b;
}
} // namespace

bool normal_finished(const Record& r) { return r.used && r.flags[std::size_t(forms::normal_finished_flag)] != 0; }

Record without_extra(const Record& record) {
    Record r = record;
    if (r.extra && r.extra->active) show(r, original_of(r));
    r.extra.reset();
    r.original.reset();
    return r;
}

bool has_offline_block(std::span<const std::uint8_t> box) {
    return box.size() >= kRecordSize + kBlock && get32(box, kRecordSize) == kMagic;
}

std::array<std::uint8_t, kRecordStride> encode_offline_box(const Record& r) {
    std::array<std::uint8_t, kRecordStride> box{};
    const auto record = encode(r.extra ? without_extra(r) : r);
    std::copy(record.begin(), record.end(), box.begin());
    if (r.extra && !r.blank && normal_finished(r)) {
        const auto block = make_block(r, record);
        std::copy(block.begin(), block.end(), box.begin() + kRecordSize);
    }
    return box;
}

std::optional<Record> decode_offline_box(std::span<const std::uint8_t> bytes) {
    auto r = decode_box(bytes);
    if (!r) return r;
    // (DW4F: the box comes from a copy of the online character's card.)
    if (r->extra) return normal_finished(*r) ? r : without_extra(*r);
    const auto block = normal_finished(*r) ? block_at(bytes.subspan(kRecordSize), bytes.first(kRecordSize)) : std::nullopt;
    if (!block) return r;
    const auto word = [&](std::size_t at) { return std::int32_t(get32(*block, at)); };
    auto& form = r->extra.emplace();
    form.level = word(12);
    form.exp = word(16);
    for (std::size_t i = 0; i < form.skill.size(); ++i) form.skill[i] = word(20 + i * 4);
    for (std::size_t i = 0; i < form.upcnt.size(); ++i) form.upcnt[i] = word(56 + i * 4);
    form.active = (*block)[7] != 0 && get32(*block, 104) == record_sum(bytes.first(kRecordSize));
    if (!form.active) return r;
    r->original = shown(*r);
    show(*r, {std::string(forms::actor), form.level, word(108), word(112), word(116), word(120), {word(124), word(128), word(132)},
              std::uint64_t(get32(*block, 136)) << 32 | get32(*block, 140)});
    return r;
}

bool settle_forms(std::span<std::uint8_t> file) {
    const auto at = checked_copy(file);
    if (!at) return false;
    std::vector<std::uint8_t> copy(file.begin() + std::ptrdiff_t(*at), file.begin() + std::ptrdiff_t(*at + kCopySize));
    const auto mirror = file.subspan(kMirror, kMirrorHead + kRecordsPerCopy * kBlock);
    const bool known = get32(mirror, 0) == kMagic;
    const auto kept = [&](std::size_t i) { return std::span<const std::uint8_t>(mirror).subspan(kMirrorHead + i * kBlock, kBlock); };

    std::array<std::optional<Block>, kRecordsPerCopy> blocks;
    std::array<std::uint32_t, kRecordsPerCopy> without{};
    bool any = false, changed = false;
    for (std::size_t i = 0; i < kRecordsPerCopy; ++i) {
        const auto box = std::span(copy).subspan(8 + i * kRecordStride, kRecordStride);
        const auto record = std::span<const std::uint8_t>(box).first(kRecordSize);
        const auto tail = box.subspan(kRecordSize, kBlock);
        const auto decoded = decode_box(box);
        if (!decoded || !normal_finished(*decoded)) continue;
        if (decoded->extra) { // the online character's layout
            const auto own = encode_offline_box(*decoded);
            std::copy(own.begin(), own.end(), box.begin());
            changed = true;
        }
        blocks[i] = block_at(tail, record);
        without[i] = sum(record, 0, kRecordSize);
        if (!blocks[i] && known && (get32(kept(i), 0) != 0 || get32(kept(i), 4) != without[i])) {
            // The box's own copy, else (saved into another box) the one that got furthest.
            for (std::size_t k = 0; k < kRecordsPerCopy; ++k) {
                const auto other = block_at(kept((i + k) % kRecordsPerCopy), record);
                if (!other) continue;
                if (!blocks[i] || get32(*other, 12) > get32(*blocks[i], 12)) blocks[i] = other;
                if (k == 0) break;
            }
            if (blocks[i]) {
                std::copy(blocks[i]->begin(), blocks[i]->end(), tail.begin());
                changed = true;
            }
        }
        any = any || blocks[i];
    }
    if (changed) {
        put32(copy, 0, checksum(copy));
        for (const auto offset : kCopyOffsets) std::copy(copy.begin(), copy.end(), file.begin() + std::ptrdiff_t(offset));
    }
    if (!any && !known) return changed; // the header of a save without her stays the original's
    std::vector<std::uint8_t> now(mirror.size(), 0);
    if (any) {
        put32(now, 0, kMagic);
        now[5] = std::uint8_t(kVersion);
        for (std::size_t i = 0; i < kRecordsPerCopy; ++i) {
            const auto entry = std::span(now).subspan(kMirrorHead + i * kBlock, kBlock);
            if (blocks[i]) std::copy(blocks[i]->begin(), blocks[i]->end(), entry.begin());
            else put32(entry, 4, without[i]);
        }
    }
    if (!std::equal(now.begin(), now.end(), mirror.begin())) {
        std::copy(now.begin(), now.end(), mirror.begin());
        changed = true;
    }
    return changed;
}

} // namespace dw4::save
