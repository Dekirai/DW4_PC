#include "dw4/engine/randomizer.hpp"
#include "dw4/engine/randomizer_loot.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/host_alloc.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <cstdio>
#include <sstream>

namespace dw4::engine::randomizer {

std::uint64_t splitmix64(std::uint64_t& state) {
    state += 0x9E3779B97F4A7C15ull;
    std::uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

std::uint64_t sub_seed(std::uint32_t master, std::string_view salt) {
    std::uint64_t state = master;
    for (const char c : salt) state = state * 131 + std::uint8_t(c);
    splitmix64(state);
    return splitmix64(state);
}

std::uint64_t draw(std::uint64_t seed, std::string_view name, std::uint64_t counter) {
    // FNV-1a over the name, folded into the seed with the counter.
    std::uint64_t h = 0xCBF29CE484222325ull;
    for (const char c : name) h = (h ^ std::uint8_t(c)) * 0x100000001B3ull;
    std::uint64_t state = seed ^ h ^ (counter * 0xD6E8FEB86659FD93ull);
    return splitmix64(state);
}

namespace {
// The enemy families (model names of the 'enemy' table), their area tier and
// the smallest stage member holding their infos (AFS sizes of the stage
// main members, round 48 survey) where the family is an ordinary enemy: no
// quest stage (their hit scripts carry quest logic, dngQ8's e_mecha4 calls a
// ded_ script) and no stage where it is the boss (dng308b3 / dng411b3);
// MarineDevimon from dng310f1, whose sound list has the Otamamon death cry
// its SE set names (stag0303's lacks it).
constexpr Family kFamilies[] = {
    {"e_nume", 1, false, "dng101b1"},    {"e_goburi", 1, false, "stag0001"},  {"e_ogre", 1, false, "stag0001"},
    {"e_scum", 1, false, "dng102b1"},    {"e_cockatri", 1, false, "stag0001"}, {"e_mecha1", 1, false, "dng103f1"},
    {"e_mummy", 2, false, "dng204b1"},   {"e_minotaru", 2, false, "dng205b1"}, {"e_pharaoh", 2, false, "dng206f1"},
    {"e_mecha2", 2, false, "dng308b2"},  {"e_tyrano", 2, false, "stag0202"},  {"e_otama", 3, false, "dng307b1"},
    {"e_geko", 3, false, "dng308b1"},    {"e_mecha3", 3, false, "dng309b1"},  {"e_maridevi", 3, false, "dng310f1"},
    {"e_torta", 3, false, "stag0301"},   {"e_mecha4", 3, false, "dng412b2"},  {"e_infermo", 4, false, "dng411b2"},
    {"e_megadra", 4, false, "dng411b1"}, {"e_rare", 4, false, "dng412b1"},    {"e_mecha5", 4, false, "dng412b4"},
    // Bosses and the 1-RAM mid-bosses stay where they are.
    {"e_blosso", 0, true, nullptr},      {"e_mammos", 0, true, nullptr},      {"e_skulgrey", 0, true, nullptr},
    {"e_anomalo", 0, true, nullptr},     {"e_tonogeko", 0, true, nullptr},    {"e_diabolo", 0, true, nullptr},
    {"e_ldknight", 0, true, nullptr},    {"e_mecha4bs", 0, true, nullptr},    {"e_arachne", 0, true, nullptr},
    // stag0404's Imperialdramon hovers, its body 13..28 above its root:
    // on a flat floor no swing (feet to 8 above) would ever reach it.
    {"e_impdra", 0, true, nullptr},
};

// The shuffleable families of each enemy stage (its generators' and model
// infos' e_ families without bosses and 1-RAM mid-bosses, and without the
// dng308b3 / dng411b3 boss families), for the pools and the spoiler log.
struct StageFamilies {
    const char* stage;
    const char* families; // space-separated names without the e_ prefix
};
constexpr StageFamilies kStageFamilies[] = {
    {"dng101b1", "nume"}, {"dng101b2", "nume scum"}, {"dng102b1", "nume scum"}, {"dng102b2", "ogre scum"},
    {"dng102b3", "mecha1 nume ogre scum"}, {"dng103f1", "mecha1 ogre scum"}, {"dng103f2", "mecha1 ogre scum"},
    {"dng204b1", "mummy"}, {"dng204b2", "minotaru mummy"}, {"dng205b1", "minotaru mummy"},
    {"dng205b2", "mecha1 minotaru mummy pharaoh"}, {"dng205b3", "mecha1 mecha2 mummy pharaoh"},
    {"dng206f1", "mecha1 mecha2 minotaru pharaoh"}, {"dng206f2", "mecha1 mecha2 minotaru pharaoh"}, {"dng307b1", "otama"},
    {"dng307b2", "geko otama"}, {"dng308b1", "geko otama"}, {"dng308b2", "geko mecha2 mecha3 otama"},
    {"dng308b3", "geko mecha2 mecha3 otama"}, {"dng309b1", "geko mecha3 otama"},
    {"dng309b2", "geko maridevi mecha3 otama"}, {"dng309b3", "geko maridevi mecha3 otama"},
    {"dng309b4", "geko maridevi mecha3 otama"}, {"dng310f1", "geko maridevi mecha3 otama"},
    {"dng310f2", "geko maridevi mecha3 otama"}, {"dng310f3", "geko mecha3 otama"}, {"dng411b1", "megadra"},
    {"dng411b2", "infermo megadra"}, {"dng411b3", "infermo megadra rare"}, {"dng412b1", "infermo megadra rare"},
    {"dng412b2", "infermo mecha4 megadra rare"}, {"dng412b3", "infermo mecha4 megadra rare"},
    {"dng412b4", "infermo mecha5 megadra rare"}, {"dngq1b1e", "nume scum"}, {"dngq1b2e", "nume ogre scum"},
    {"dngq2b1e", "mecha1 minotaru mummy pharaoh"}, {"dngq2b2e", "mecha2 mummy pharaoh"}, {"dngq2b2h", "mecha2 mummy pharaoh"},
    {"dngq3b1e", "geko maridevi otama"}, {"dngq3b2e", "geko maridevi mecha3 otama"}, {"dngq4b1e", "mecha1 mummy pharaoh"},
    {"dngq4b1h", "mecha1 mummy pharaoh"}, {"dngq4b1v", "mecha1 mummy pharaoh"}, {"dngq4b2e", "mecha2 minotaru mummy pharaoh"},
    {"dngq4b2h", "mecha2 minotaru mummy pharaoh"}, {"dngq4b2v", "mecha2 minotaru mummy pharaoh"},
    {"dngq6b01", "infermo mecha4 megadra rare"}, {"dngq7b1e", "geko maridevi otama"}, {"dngq7b2e", "geko maridevi mecha3 otama"},
    {"dngq8b1e", "infermo mecha4 megadra rare"}, {"dngq8b2e", "infermo mecha4 megadra rare"},
    {"dngq8b3e", "infermo mecha4 mecha5 megadra rare"}, {"dngq8b3h", "infermo mecha4 mecha5 megadra rare"},
    {"dngq8b3v", "infermo mecha4 mecha5 megadra rare"}, {"stag0001", "cockatri goburi nume ogre"},
    {"stag0101", "goburi nume ogre"}, {"stag0102", "goburi ogre"}, {"stag0103", "nume"}, {"stag0104", "cockatri goburi ogre"},
    {"stag0201", "mecha2 mummy tyrano"}, {"stag0202", "mecha2 mummy tyrano"}, {"stag0203", "mecha1 mecha2"},
    {"stag0204", "mecha2"}, {"stag0301", "geko otama torta"}, {"stag0302", "geko otama"}, {"stag0303", "maridevi"},
    {"stag0304", "mecha1 mecha2"}, {"stag0401", "infermo mecha3 megadra"}, {"stag0403", "infermo"},
    {"stag0404", "infermo mecha3"},    {"staggf01", "goburi"}, {"staggf02", "goburi"}, {"staggf04", "goburi"},
};

std::vector<std::string> split_families(std::string_view text) {
    std::vector<std::string> out;
    for (std::size_t at = 0; at < text.size();) {
        const auto space = text.find(' ', at);
        const auto word = text.substr(at, space == std::string_view::npos ? std::string_view::npos : space - at);
        if (!word.empty()) out.push_back("e_" + std::string(word));
        if (space == std::string_view::npos) break;
        at = space + 1;
    }
    return out;
}

const StageFamilies* stage_families(std::string_view stage) {
    for (const auto& s : kStageFamilies)
        if (stage == s.stage) return &s;
    return nullptr;
}

// Coupled dungeon entrances per area (the mat scripts' funcStageChange
// calls: target, point 0, the STCHGFONT00 line; the dungeon b1 matz01 way
// back: the field point).
constexpr ZoneEntrance kZoneEntrances[] = {
    {"stag0101", "matz00", 32, "dng101b1", 2, 1}, {"stag0102", "matz00", 16, "dng102b1", 1, 1},
    {"stag0201", "matz01", 18, "dng204b1", 1, 2}, {"stag0202", "matz01", 14, "dng205b1", 1, 2},
    {"stag0301", "matz00", 17, "dng307b1", 5, 3}, {"stag0302", "matz00", 20, "dng308b1", 3, 3},
    {"stag0301", "matz01", 18, "dng309b1", 3, 3}, {"stag0401", "matz00", 21, "dng411b1", 4, 4},
    {"stag0401", "matz01", 22, "dng412b1", 5, 4},
};
// The dungeons' way back to their field: matz01 of b1, STCHGFONT00 line 10
// (the field's name).
constexpr int kWayBackText = 10;
} // namespace

std::span<const Family> families() { return kFamilies; }

const Family* family(std::string_view name) {
    for (const auto& f : kFamilies)
        if (name == f.name) return &f;
    return nullptr;
}

bool boss_family(std::string_view name) {
    if (name.starts_with("f_")) return true;
    const auto* f = family(name);
    return f && f->boss;
}

bool fixed_stage(std::string_view stage) {
    return stage.starts_with("stagbs") || stage == "staggf03" || stage.starts_with("stagis") || stage.starts_with("stagml");
}

int stage_tier(std::string_view stage) {
    if (stage.size() >= 6 && stage.starts_with("dngq")) {
        // Quests by the area they belong to (dngQ1 area 1 ... dngQ8 area 4).
        static constexpr int kQuest[] = {0, 1, 2, 3, 2, 3, 4, 3, 4};
        const int n = stage[4] - '0';
        return n >= 1 && n <= 8 ? kQuest[n] : 1;
    }
    if (stage.starts_with("dng") && stage.size() > 3) return std::clamp(stage[3] - '0', 1, 4);
    if (stage.starts_with("stag0") && stage.size() > 5) return std::clamp(stage[5] - '0', 1, 4);
    return 1;
}

int tier_weight(int stage_tier, int family_tier) {
    const int distance = std::abs(stage_tier - family_tier);
    return distance == 0 ? 8 : distance == 1 ? 3 : 1;
}

std::vector<std::string> stage_pool(std::uint64_t enemy_seed, std::string_view stage, const std::vector<std::string>& present, int extra) {
    constexpr std::size_t kMaxPool = 6;
    std::vector<std::string> pool;
    // The authored list where known (the same pool in every run and in the
    // spoiler log), else what the stage loaded.
    std::vector<std::string> base = present;
    if (const auto* known = stage_families(stage)) base = split_families(known->families);
    for (const auto& name : base)
        if (!boss_family(name) && std::find(pool.begin(), pool.end(), name) == pool.end() && pool.size() < kMaxPool) pool.push_back(name);
    const int tier = stage_tier(stage);
    for (int n = 0; n < extra && pool.size() < kMaxPool; ++n) {
        int total = 0;
        for (const auto& f : kFamilies)
            if (!f.boss && f.donor && std::find(pool.begin(), pool.end(), f.name) == pool.end()) total += tier_weight(tier, f.tier);
        if (total == 0) break;
        int roll = int(draw(enemy_seed, std::string(stage) + "/pool", std::uint64_t(n)) % std::uint64_t(total));
        for (const auto& f : kFamilies) {
            if (f.boss || !f.donor || std::find(pool.begin(), pool.end(), f.name) != pool.end()) continue;
            roll -= tier_weight(tier, f.tier);
            if (roll < 0) {
                pool.emplace_back(f.name);
                break;
            }
        }
    }
    return pool;
}

std::span<const ZoneEntrance> zone_entrances() { return kZoneEntrances; }

int dungeon_key(std::uint32_t seed, int record) {
    // The four gates each require a complete set. Never move a key across these
    // boundaries or touch the boat key, an objective handed out in the lobby.
    if (!seed || record < 0 || record > 10 || record == 2 || record == 3) return record;
    const int first = record < 2 ? 0 : record < 6 ? 4 : record < 9 ? 6 : 9;
    const int count = first == 6 ? 3 : 2;
    const int offset = int(draw(seed, "dungeon keys", first) % count);
    return first + (record - first + offset) % count;
}

int resistance_element(std::uint32_t seed, int enemy_record, int element) {
    if (!seed || element < 0 || element > 3 || enemy_record < 0) return element;
    return (element + 1 + int(draw(seed, "weak points", enemy_record) % 3)) % 4;
}

const char* zone_rule_text(int rule) {
    switch (rule) {
    case 0: return "off";
    case kZoneRuleDerangement: return "rule 1: no entrance keeps its own dungeon";
    case kZoneRuleFields: return "rule 3: field links";
    case kZoneRuleBoth: return "rule 4: field links and dungeon entrances";
    default: return "rule 2: any arrangement, an entrance may keep its own dungeon";
    }
}

std::vector<int> zone_permutation(std::uint64_t zone_seed, int rule) {
    const int count = int(std::size(kZoneEntrances));
    std::vector<int> perm(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) perm[std::size_t(i)] = i;
    if (rule == kZoneRuleFields) return perm;
    // Each area draws from its own stream.
    std::array<std::uint64_t, 5> states{};
    for (int area = 1; area <= 4; ++area) states[std::size_t(area)] = zone_seed ^ (std::uint64_t(area) * 0x9E3779B97F4A7C15ull);
    // Rule 2 draws all areas again (their streams go on) while the table
    // would change nothing: a game with the loading zone shuffle on always
    // has at least one entrance leading somewhere new.
    for (int attempt = 0; attempt < 64; ++attempt) {
        for (int area = 1; area <= 4; ++area) {
            std::vector<int> members;
            for (int i = 0; i < count; ++i)
                if (kZoneEntrances[i].area == area) members.push_back(i);
            if (members.size() < 2) continue;
            std::uint64_t& state = states[std::size_t(area)];
            std::vector<int> order = members;
            if (rule == kZoneRuleDerangement) {
                // Rule 1 (round 48, kept for the games bound to it): a seeded
                // shuffle without fixed points, the first derangement of the
                // seed's shuffles.
                for (int tries = 0; tries < 64; ++tries) {
                    order = members;
                    for (std::size_t i = order.size() - 1; i > 0; --i) std::swap(order[i], order[std::size_t(splitmix64(state) % (i + 1))]);
                    bool deranged = true;
                    for (std::size_t i = 0; i < order.size(); ++i) deranged &= order[i] != members[i];
                    if (deranged) break;
                }
            } else {
                // Rule 2: the area's arrangement drawn uniformly from all of
                // them (2 for two entrances, 6 for area 3's three): one draw
                // of the area's stream picks the permutation's index in
                // lexicographic order.
                std::uint64_t ways = 1;
                for (std::size_t n = 2; n <= members.size(); ++n) ways *= n;
                std::uint64_t index = splitmix64(state) % ways;
                std::vector<int> pool = members;
                for (std::size_t i = 0; i < members.size(); ++i) {
                    std::uint64_t block = 1;
                    for (std::size_t n = 2; n < pool.size(); ++n) block *= n;
                    const std::size_t pick = std::size_t(index / block);
                    index %= block;
                    order[i] = pool[pick];
                    pool.erase(pool.begin() + std::ptrdiff_t(pick));
                }
            }
            for (std::size_t i = 0; i < members.size(); ++i) perm[std::size_t(members[i])] = order[i];
        }
        if (rule == kZoneRuleDerangement) break;
        bool changed = false;
        for (int i = 0; i < count; ++i) changed |= perm[std::size_t(i)] != i;
        if (changed) break;
    }
    return perm;
}

namespace {
// A pair of adjacent entries describes two physical ends. Swapping the
// *roles* of two exits on the same field moves their return spawns as well.
// Only free exits can trade places. In particular the locked exit on
// stag0301 can never be the route to the console that unlocks it.
struct Door {
    const char* stage;
    int point;
    int text;
};
constexpr std::size_t kFirstLink = 2 * std::size(kZoneEntrances);
constexpr auto kDoors = [] {
    std::array<Door, kFirstLink + 6> doors{};
    for (std::size_t i = 0; i < std::size(kZoneEntrances); ++i) {
        const auto& d = kZoneEntrances[i];
        doors[2 * i] = Door{d.field, d.back_point, d.text};
        doors[2 * i + 1] = Door{d.dungeon, 0, kWayBackText};
    }
    doors[kFirstLink + 0] = {"stag0101", 4, 34};
    doors[kFirstLink + 1] = {"stag0102", 0, 17};
    doors[kFirstLink + 2] = {"stag0201", 3, 17};
    doors[kFirstLink + 3] = {"stag0202", 0, 13};
    doors[kFirstLink + 4] = {"stag0301", 1, 16};
    doors[kFirstLink + 5] = {"stag0302", 0, 19};
    return doors;
}();

auto field_destinations(std::uint64_t seed, int rule) {
    const auto permutation = zone_permutation(seed, rule);
    std::array<std::size_t, kDoors.size()> physical{}, destinations{};
    for (std::size_t i = 0; i < kDoors.size(); ++i) physical[i] = i;
    for (std::size_t i = 0; i < permutation.size(); ++i)
        physical[2 * i + 1] = 2 * std::size_t(permutation[i]) + 1;
    for (std::size_t area = 0; area < 3; ++area) {
        const auto sides = 1u + draw(seed, "field links", area) % 3;
        for (std::size_t side = 0; side < 2; ++side)
            if (sides & (1u << side)) std::swap(physical[area * 4 + side * 2], physical[kFirstLink + area * 2 + side]);
    }
    for (std::size_t i = 0; i < kDoors.size(); ++i) destinations[physical[i]] = physical[i ^ 1];
    return destinations;
}
} // namespace

std::optional<StageTarget> zone_remap(std::uint64_t zone_seed, int rule, std::string_view from, std::string_view target, int point) {
    if (rule == kZoneRuleFields || rule == kZoneRuleBoth) {
        for (std::size_t i = 0; i < kDoors.size(); ++i) {
            const auto& old = kDoors[i ^ 1];
            if (from != kDoors[i].stage || target != old.stage || point != old.point) continue;
            const auto& to = kDoors[field_destinations(zone_seed, rule)[i]];
            return StageTarget{to.stage, to.point};
        }
        return std::nullopt;
    }
    const auto perm = zone_permutation(zone_seed, rule);
    const int count = int(std::size(kZoneEntrances));
    for (int i = 0; i < count; ++i) {
        const auto& e = kZoneEntrances[i];
        // An entrance: the field's mat leads to the dungeon of entrance perm[i].
        if (from == e.field && target == e.dungeon && point == 0) return StageTarget{kZoneEntrances[perm[std::size_t(i)]].dungeon, 0};
        // A way back: the dungeon now behind entrance j leads back to j.
        if (from == e.dungeon && target == e.field && point == e.back_point)
            for (int j = 0; j < count; ++j)
                if (perm[std::size_t(j)] == i) return StageTarget{kZoneEntrances[j].field, kZoneEntrances[j].back_point};
    }
    return std::nullopt;
}

std::optional<StageTarget> zone_dialog_source(std::uint64_t zone_seed, int rule, std::string_view stage, int text) {
    if (rule == kZoneRuleFields || rule == kZoneRuleBoth) {
        for (std::size_t i = 0; i < kDoors.size(); ++i) {
            if (stage != kDoors[i].stage || text != kDoors[i].text) continue;
            const auto& line = kDoors[field_destinations(zone_seed, rule)[i] ^ 1];
            return StageTarget{line.stage, line.text};
        }
        return std::nullopt;
    }
    const auto perm = zone_permutation(zone_seed, rule);
    const int count = int(std::size(kZoneEntrances));
    for (int i = 0; i < count; ++i) {
        const auto& e = kZoneEntrances[i];
        // The entrance names its new dungeon: that dungeon's own field line.
        if (stage == e.field && text == e.text) {
            const auto& to = kZoneEntrances[perm[std::size_t(i)]];
            return StageTarget{to.field, to.text};
        }
        // The way back names the field it now leads to: the line of the
        // dungeon that field's entrance had.
        if (stage == e.dungeon && text == kWayBackText)
            for (int j = 0; j < count; ++j)
                if (perm[std::size_t(j)] == i) return StageTarget{kZoneEntrances[j].dungeon, kWayBackText};
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Enemy pool loads (Engine): after boot.lua, the pool's families the stage
// does not bring itself come from the smallest stage member that holds them
// (Family::donor), registered filtered like the original's own enemy
// packages (stag0202/separate/e_arachne.igb ...): the family's infos, the
// action starters aimed at it (and at its effects, transitively) with that
// target filter, the effect models they start unless the stage has them
// (generic x_099 / y_099 effects), the donor's enemy scene and its effect
// scenes, and the scripts named for the family or its effects (hit_ /
// LUACALL / bht_), consulted after the stage's own.
// ---------------------------------------------------------------------------
} // namespace dw4::engine::randomizer

namespace dw4::engine {

void Engine::load_enemy_donors() {
    namespace rnd = randomizer;
    if (rnd::fixed_stage(stage_name_)) return;
    std::vector<std::string> present;
    auto add_present = [&](std::string name) {
        if (name.starts_with("e_") && std::find(present.begin(), present.end(), name) == present.end()) present.push_back(std::move(name));
    };
    for (const auto& info : deferred_infos_)
        if (info.type() == "beModelCtrlInfo") add_present(std::string(info.str(2)));
    // The original's own enemy packages boot.lua queued (separate/e_*.igb).
    for (const auto& item : loader_queue_) {
        const auto slash = item.name.find_last_of('/');
        std::string base = item.name.substr(slash == std::string::npos ? 0 : slash + 1);
        if (base.starts_with("e_") && base.ends_with(".igb")) add_present(base.substr(0, base.size() - 4));
    }
    if (present.empty()) return; // no enemies here
    const auto seed = rnd::sub_seed(enemy_run().seed, "enemies");
    randomizer_pool_ = rnd::stage_pool(seed, stage_name_, present, rnd::kPoolExtra);
    std::map<std::string, std::vector<std::string>> by_donor;
    for (const auto& name : randomizer_pool_)
        if (std::find(present.begin(), present.end(), name) == present.end())
            if (const auto* family = rnd::family(name); family && family->donor) by_donor[family->donor].push_back(name);
    std::string text = "randomizer: enemy pool loads for " + stage_name_ + ":";
    for (const auto& [donor, families] : by_donor) {
        // Not the stage's own families, whether their load succeeds or not
        // (GeneraterManager::shuffle_generator).
        randomizer_donors_.insert(families.begin(), families.end());
        try {
            const auto descriptor = load_package_descriptor(resources_, donor + ".igb");
            const PackageMember* main = nullptr;
            const PackageMember* preliminary = nullptr;
            for (const auto& member : descriptor.members) {
                if (member.suffix != "/s" && !main) main = &member;
                if (member.suffix == "/s" && !preliminary) preliminary = &member;
            }
            if (!main) throw std::runtime_error("no main member");
            const auto document = acquire_member(*main);
            files_.push_back({donor + main->specifier, document, false});
            const auto targets = route_donor(*document, families);
            for (const auto& family : families)
                if (std::none_of(donor_infos_.begin(), donor_infos_.end(), [&](const auto& info) {
                        return info.type() == "beModelCtrlInfo" && info.str(2) == family;
                    }))
                    throw std::runtime_error("missing enemy model " + family);
            for (const auto& name : families) text += " " + name + " (" + donor + ")";
            // Their sounds: the SE sets, sounds and sfp banks of the donor's /s member.
            if (auto* sound = get<SoundManager>(); sound && preliminary) {
                const auto sounds = acquire_member(*preliminary);
                files_.push_back({donor + preliminary->specifier, sounds, false});
                for (const auto& bank : sound->add_donor_sounds(*this, *sounds, targets)) text += " +" + bank;
            }
        } catch (const std::exception& error) {
            const auto problem = "randomizer: enemy pool load " + donor + " failed: " + error.what();
            if (online_.enabled || lan_session_) throw std::runtime_error(problem);
            log(problem);
            for (const auto& name : families) randomizer_pool_.erase(std::remove(randomizer_pool_.begin(), randomizer_pool_.end(), name), randomizer_pool_.end());
        }
    }
    log(text);
}

std::set<std::string, std::less<>> Engine::route_donor(const IgbDocument& document, const std::vector<std::string>& families) {
    if (!document.info_list_reference) return {};
    std::vector<ObjectView> infos;
    for (const auto& element : document.object_list(*document.info_list_reference))
        if (element) infos.emplace_back(&document, *element);
    // The targets: the families, then every effect a starter aimed at a
    // target starts (an effect's own starters chain on).
    std::set<std::string, std::less<>> targets(families.begin(), families.end()), effects;
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& info : infos) {
            if (info.type() != "beActionStarterInfo") continue;
            const std::string name(info.str(2));
            if (effects.contains(name)) continue;
            for (const auto& target : info.list(7))
                if (target && targets.contains(target.str(2))) {
                    effects.insert(name);
                    targets.insert(name);
                    grew = true;
                    break;
                }
        }
    }
    // What the stage (and earlier donors) registers already.
    auto known = spawn_registering_ ? registered_infos_ : std::set<std::pair<std::string, std::string>>{};
    for (const auto& info : deferred_infos_) known.insert({info.type(), std::string(info.str(2))});
    for (const auto& info : donor_infos_) known.insert({info.type(), std::string(info.str(2))});
    auto script_wanted = [&](std::string_view script) {
        if (!script.ends_with(".lua") || script.starts_with("ded_")) return false;
        const auto stem = script.substr(0, script.size() - 4);
        for (const auto& target : targets)
            if (stem.size() > target.size() && stem.ends_with(target) && stem[stem.size() - target.size() - 1] == '_') return true;
        return false;
    };
    bool effect_models = false;
    for (const auto& info : infos) {
        const std::string type = info.type();
        const std::string name(info.str(2));
        if (type == "beLuaInfo") {
            for (const auto& data : info.list(7))
                if (data && script_wanted(data.str(2))) {
                    if (spawn_registering_) spawn_scripts_.push_back(data);
                    else if (!has_script(data.str(2))) donor_scripts_.push_back(data);
                }
            continue;
        }
        if (type == "beActionStarterInfo") {
            if (effects.contains(name)) donor_starters_.push_back({info, targets});
            continue;
        }
        if (type == "igSceneInfo") continue; // (by its root, below)
        const bool family = std::find(families.begin(), families.end(), name) != families.end();
        if (!family && (!effects.contains(name) || known.contains({type, name}))) continue;
        donor_infos_.push_back(info);
        known.insert({type, name});
        if (!family && type == "beModelCtrlInfo") effect_models = true;
    }
    // The scenes the models hang in, which the picture and the bone matrices
    // need. A stage has a single one for all its enemies (root EM01) and it
    // bears the name of one of them, so the name finds it for some families
    // only. The effect models hang in EF02, particles in EF01. What else is in
    // there stays out of the picture: every model lies behind a switch of its
    // own that only its ACTIONs open.
    for (const auto& info : infos) {
        if (info.type() != "igSceneInfo") continue;
        const auto root = info.ref(5);
        if (!root) continue;
        const std::string_view layer = root.str(2);
        if (spawn_registering_ && registered_parts_.contains({info.document(), info.reference()})) continue;
        if (layer == "EM01" || (effect_models && (layer == "EF01" || layer == "EF02"))) donor_infos_.push_back(info);
    }
    return targets;
}

} // namespace dw4::engine

namespace dw4::engine::randomizer {

std::optional<std::u16string> zone_dialog_text(Engine& engine, int text) {
    const auto source = zone_dialog_source(sub_seed(engine.cheats().randomizer.seed, "zones"), engine.cheats().randomizer.zones(), engine.stage_name(), text);
    if (!source) return std::nullopt;
    // (A process-wide memo: host memory in a rollback build, dw4/host_alloc.hpp. The allocator covers the map's
    // nodes, the head node its constructor makes included; the scope below the strings.)
    using Key = std::pair<std::string, int>;
    static std::map<Key, std::u16string, std::less<Key>, HostAlloc<std::pair<const Key, std::u16string>>> cache;
    const auto key = std::make_pair(source->stage, source->point);
    if (const auto found = cache.find(key); found != cache.end()) return found->second;
    std::u16string name;
    try {
        const auto document = read_igb_document(engine.resources().read(source->stage + "/separate/usa_pack.igb"));
        for (const auto& object : document.objects) {
            if (document.metadata.object_types[object.type_index].name != "beFontInfo") continue;
            const auto strings = ObjectView(&document, object.reference_index).list(7);
            if (source->point >= 0 && std::size_t(source->point) < strings.size() && strings[std::size_t(source->point)]) {
                const auto bytes = strings[std::size_t(source->point)].memory(3);
                for (std::size_t i = 0; i + 1 < bytes.size(); i += 2) {
                    const char16_t c = char16_t(bytes[i] | (bytes[i + 1] << 8));
                    if (!c) break;
                    name.push_back(c);
                }
            }
            break;
        }
    } catch (const std::exception& error) {
        engine.log(std::string("randomizer: exit name not read: ") + error.what());
        return std::nullopt;
    }
    if (name.empty()) return std::nullopt;
    DW4_ON_HOST_HEAP(cache[key] = name)
    return name;
}

std::string spoiler(const Cheats& cheats) {
    std::ostringstream out;
    out << "DW4_PC randomizer spoiler log\n";
    out << "seed " << cheats.randomizer.seed << "\n";
    if (cheats.randomizer.rules == kRulesPlaces)
        out << "rules 2, options " << cheats.randomizer.options << "\n";
    out << "item drops: " << (cheats.randomizer.places() ? "one kind per place, same strength"
                                 : cheats.randomizer.drops() ? "shuffled within their kind (key items stay)" : "original") << "\n";
    if (cheats.randomizer.starts()) out << "start weapons: specialty, pistol and random weapon\n";
    if (cheats.randomizer.rules == kRulesPlaces && custom_options(custom_flags(cheats.randomizer.options)) == cheats.randomizer.options)
        out << "share code: " << custom_flags(cheats.randomizer.options) << "-" << cheats.randomizer.seed << "\n";
    if (cheats.randomizer.options & option::keys)
        for (int key : {0, 1, 4, 5, 6, 7, 8, 9, 10}) out << "key " << key << " -> " << dungeon_key(cheats.randomizer.seed, key) << "\n";
    if (cheats.randomizer.options & option::weak_points) out << "elemental weaknesses shuffled\n";
    if (cheats.randomizer.options & option::shop) out << "extra weapon shop offers\n";
    out << "enemies: "
        << (!cheats.enemy_shuffle() ? "original" : cheats.randomizer.enemies() == 2 ? "one family per wave" : "every enemy drawn on its own")
        << " (stats, EXP and drops of the original enemy; bosses, mid-bosses and story fights stay)\n";
    out << "loading zones: "
        << (cheats.zone_shuffle() ? std::string("dungeon entrances within each area (coupled; ") + zone_rule_text(cheats.randomizer.zones()) + ")"
                                  : std::string("original"))
        << "\n";
    if (cheats.randomizer.places()) {
        out << "\n[loot per place] (first record of each line)\n";
        for (const auto& place : loot_places()) {
            out << place.name << ":";
            for (const auto& group : loot_groups())
                if (const int which = place_kind(cheats.randomizer.seed, place, group.group); which >= 0)
                    out << ' ' << group.name << '=' << group.first[std::size_t(which)];
            out << '\n';
        }
    }
    if (cheats.randomizer.options & option::field_links) {
        out << "\n[loading zones]\n";
        const auto destinations = field_destinations(sub_seed(cheats.randomizer.seed, "zones"), cheats.randomizer.zones());
        for (std::size_t i = 0; i < kDoors.size(); ++i) {
            const auto& to = kDoors[destinations[i]];
            out << kDoors[i].stage << " at point " << kDoors[i].point << " -> " << to.stage << " point " << to.point << "\n";
        }
    } else if (cheats.zone_shuffle()) {
        out << "\n[loading zones]\n";
        const auto perm = zone_permutation(sub_seed(cheats.randomizer.seed, "zones"), cheats.randomizer.zones());
        for (std::size_t i = 0; i < perm.size(); ++i) {
            const auto& e = kZoneEntrances[i];
            const auto& to = kZoneEntrances[std::size_t(perm[i])];
            out << "area " << e.area << ": " << e.field << " " << e.mat << " (to " << e.dungeon << ") -> " << to.dungeon
                << (perm[i] == int(i) ? " (its own)" : "") << ", its way back -> " << e.field << " point " << e.back_point << "\n";
        }
    }
    if (cheats.enemy_shuffle()) {
        out << "\n[enemy pools] (the families each stage's shuffled waves draw from)\n";
        const auto seed = sub_seed(cheats.randomizer.seed, "enemies");
        for (const auto& s : kStageFamilies) {
            out << s.stage << ":";
            for (const auto& name : stage_pool(seed, s.stage, {}, kPoolExtra)) out << " " << name;
            out << "\n";
        }
    }
    return out.str();
}

} // namespace dw4::engine::randomizer
