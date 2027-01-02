#include "dw4/engine/gear.hpp"
#include "dw4/engine/gear_presets.hpp"
#include "dw4/engine/level_sync.hpp"
#include "dw4/engine/weapon_fusion.hpp"
#include "dw4/engine/weapon_medals.hpp"
#include "playable_forms.hpp"
#include "subwnd_windows.hpp"

#include <algorithm>
#include <array>
#include <tuple>

namespace dw4::engine::gear {
namespace {
constexpr auto empty = Reference{}.word;
constexpr std::array<int, 15> types{0,0,0,1,2, 3,3,3,3,3, 3,3,3,3,3};
constexpr std::array<const char*, mod_names.size()> effects{
    "TSUYOSA","KASHIKOSA","SEISHIN","SUBAYASA","RES_FIRE","RES_ICE","RES_THUNDER",
    "RES_DARK","CHIMEIRITSU","HPDRAIN","MPDRAIN","CHOHATURITSU"};
constexpr std::array<const char*, 15> labels{
    "Hand", "Weapon 2", "Weapon 3", "Core", "Board", "Weapon Mod 1", "Weapon Mod 2", "Weapon Mod 3", "Weapon Mod 4",
    "Weapon Mod 5", "Core Mod 1", "Core Mod 2", "Core Mod 3", "Core Mod 4", "Core Mod 5"};
void assign(Player& p, const Layout& v) {
    p.power_socket.assign(v.begin(), v.begin() + 3);
    p.main_slot.assign(1, v[3]);
    p.sub_slot.assign(1, v[4]);
    p.power_pocket.assign(v.begin() + 5, v.begin() + 10);
    p.main_pocket.assign(v.begin() + 10, v.end());
    for (auto& d : p.devices) d.flag = false;
    for (int i : v) if (i >= 0) p.devices[std::size_t(i)].flag = true;
}
bool identified(Engine& engine, const Player& p, const ItemDevice& d) {
    if (d.type != 3) return subwnd::meets_equipment_requirements(engine, p, d);
    const auto* db = engine.get<DatabaseManager>();
    return db && d.record >= 0 && d.record < db->rows("abChip");
}
} // namespace

std::uint32_t key(const ItemDevice& d) {
    // Chip rank is a reserve weapon's mark. Neither that mark nor the
    // equipped and favorite flags identify the piece.
    return d.pack() & ~(d.type == 3 ? 0xf0c00u : 0xc00u);
}

Layout current(const Player& p) {
    Layout out;
    out.fill(-1);
    auto put = [&](const auto& slots, std::size_t offset, std::size_t count) {
        std::copy_n(slots.begin(), std::min(count, slots.size()), out.begin() + offset);
    };
    put(p.power_socket, 0, 3);
    put(p.main_slot, 3, 1);
    put(p.sub_slot, 4, 1);
    put(p.power_pocket, 5, 5);
    put(p.main_pocket, 10, 5);
    return out;
}

std::string check(Engine& e, const Player& p, const Layout& layout) {
    const auto* db = e.get<DatabaseManager>();
    if (!db || layout[0] < 0 || p.devices.size() > 36) return "A weapon is required.";
    std::array<bool, 36> seen{};
    int capacity = 0;
    for (std::size_t n = 0; n < layout.size(); ++n) {
        const int i = layout[n];
        if (i == -1) continue;
        const auto* d = p.device(i);
        if (!d || d->type != types[n] || d->rank < 0 || d->rank > 5 || seen[std::size_t(i)] ||
            d->record < 0 || d->record >= db->rows(device_table(*d))) return std::string(labels[n]) + " is invalid or repeated.";
        seen[std::size_t(i)] = true;
        if (n < 5) {
            if (!identified(e, p, *d)) return std::string(labels[n]) + " cannot be equipped by this form.";
            if (n < 3) capacity = std::max(capacity, d->rank);
            continue;
        }
        const bool weapon = n < 10;
        const int slots = weapon ? capacity : (p.device(layout[3]) ? p.device(layout[3])->rank : 0);
        const std::size_t first = weapon ? 5 : 10;
        if (int(n - first) >= slots || db->number("abChip", d->record, weapon ? "WU" : "BLUEAB").value_or(0) == 0)
            return std::string(labels[n]) + " does not fit.";
        for (auto effect : effects) {
            if (db->number("abChip", d->record, effect).value_or(0) <= 0) continue;
            for (std::size_t j = first; j < n; ++j)
                if (const auto* other = p.device(layout[j]); other && db->number("abChip", other->record, effect).value_or(0) > 0)
                    return std::string(labels[n]) + " duplicates a Mod effect.";
            break;
        }
    }
    return {};
}


namespace {
// Work on a copy for the medal bindings, but ask about equipment permissions
// on the real wearer. The online grant belongs to the slot, not the viewer.
Layout proposal(Engine& engine, const Player& p, Player& next, const ModOrder* order = nullptr, bool keep_installed = true) {
    const auto old = current(p);
    const auto* db = engine.get<DatabaseManager>();
    if (!db || !p.joined || !p.stats.ready || p.hp <= 0 || p.devices.size() > GameSystem::kFolderDevices ||
        p.power_socket.size() != 3 || p.main_slot.size() != 1 || p.sub_slot.size() != 1 ||
        p.power_pocket.size() != 5 || p.main_pocket.size() != 5) return old;
    Layout out = old;
    std::fill_n(out.begin(), 5, -1);
    auto taken = [&](int i) { return std::find(out.begin(), out.end(), i) != out.end(); };
    for (int n = 0; n < 5; ++n) {
        std::tuple<bool, int, int, bool, bool> best{};
        for (int i = 0; i < int(p.devices.size()); ++i) {
            const auto& d = p.devices[std::size_t(i)];
            if (d.type != types[n] || d.rank < 0 || d.rank > 5 || taken(i) || d.record < 0 ||
                d.record >= db->rows(device_table(d)) || !identified(engine, p, d)) continue;
            const auto field = d.type == 2 ? db->text("armor2", d.record, "SHUSEINOURYOKU") :
                               std::string(d.type == 0 ? "TSUYOSA" : "MAMORI");
            const int value = db->number(device_table(d), d.record, field).value_or(0) + d.value;
            const auto score = std::tuple{d.favorite, value, d.rank, i == old[n], d.flag};
            if (out[n] < 0 || score > best) {
                best = score;
                out[n] = i;
            }
        }
    }
    if (out[0] < 0) return old;
    auto rank = [&](int n) { const auto* d = p.device(out[n]); return d ? d->rank : 0; };
    // A lower hand rank only hides shared Mods. Release a Mod back into
    // the folder only if none of the new weapons (or the Core) can hold it.
    const int capacity = std::max({rank(0), rank(1), rank(2)});
    for (int j = capacity; j < 5; ++j) out[5 + j] = -1;
    for (int j = rank(3); j < 5; ++j) out[10 + j] = -1;
    if (!check(engine, p, out).empty()) return old;
    assign(next, out);
    if (!std::equal(old.begin(), old.begin() + 3, out.begin())) {
        weapon_medals::changed(engine, next, {old[0], old[1], old[2]});
        out[5] = next.power_pocket[0];
    }
    // On request the private F1 preview may refill occupied pockets. Preserve
    // personal reserve medals, including the borrowed one in the active hand.
    if (!keep_installed) {
        for (int n = 5; n < 15; ++n)
            if (const auto* d = next.device(out[n]); d && !weapon_medals::marked(*d)) out[n] = -1;
    }
    // A Core can use fewer types of Mod. Give it first choice of the shared
    // Wisdom, Spirit and Speed chips. The simulated Device Folder still uses
    // its standard order, independently of any local F1 preferences.
    std::array<int, effects.size()> priority{};
    if (order) for (int i = 0; i < int(order->size()); ++i) priority[(*order)[i]] = int(order->size()) - i;
    for (int pos = 0; pos < 10; ++pos) {
        const int n = order ? (pos < 5 ? pos + 10 : pos) : pos + 5;
        if (out[n] >= 0 || (n - 5) % 5 >= rank(n < 10 ? 0 : 3)) continue;
        int choice = -1;
        std::tuple<int, bool, int> best{};
        for (int i = 0; i < int(next.devices.size()); ++i) {
            const auto& d = next.devices[std::size_t(i)];
            if (d.type != 3 || d.record == 185 || d.record < 0 || d.record >= db->rows("abChip") ||
                weapon_medals::marked(d) || taken(i)) continue;
            auto trial = out;
            trial[n] = i;
            if (!check(engine, p, trial).empty()) continue;
            // Each reserve first Mod must still fit with all shared Mods.
            if (n > 5 && n < 10) {
                bool fits = true;
                for (int j = 0; j < int(next.devices.size()); ++j) {
                    if (!weapon_medals::waiting(engine, next.devices[std::size_t(j)])) continue;
                    trial[5] = j;
                    if (!check(engine, p, trial).empty()) { fits = false; break; }
                }
                if (!fits) continue;
            }
            int value = 0, preference = 0;
            for (std::size_t j = 0; j < effects.size(); ++j) {
                const int amount = db->number("abChip", d.record, effects[j]).value_or(0);
                if (amount > 0) preference = std::max(preference, priority[j]);
                value = std::max(value, amount);
            }
            const auto score = std::tuple{preference, d.favorite, value};
            if (choice < 0 || score > best) {
                choice = i;
                best = score;
            }
        }
        out[n] = choice;
    }
    return out;
}
} // namespace

Layout suggest(Engine& engine, const Player& p) {
    auto next = p;
    return proposal(engine, p, next);
}

bool valid_order(const ModOrder& order) {
    std::array<bool, effects.size()> seen{};
    for (const auto id : order) {
        if (id >= seen.size() || seen[id]) return false;
        seen[id] = true;
    }
    return true;
}

Outfit suggest_ordered(Engine& engine, const Player& p, const ModOrder& order, bool keep_installed) {
    if (!valid_order(order)) return worn(p);
    auto next = p;
    const auto layout = proposal(engine, p, next, &order, keep_installed);
    auto result = worn(next);
    result.layout = layout;
    return result;
}

bool equip_suggested(Engine& engine, int slot, const Layout& preview) {
    auto* sys = engine.get<GameSystem>();
    const auto& rules = engine.online();
    if (!sys || slot < 0 || slot >= 4 || (rules.enabled && !(rules.present & ~rules.leaving & (1u << slot)))) return false;
    auto& p = sys->players[std::size_t(slot)];
    if (current(p) == preview) return false;
    auto next = p;
    if (proposal(engine, p, next) != preview || !check(engine, p, preview).empty()) return false;
    const auto before = p.weapons[0];
    for (std::size_t i = 0; i < p.devices.size(); ++i) p.devices[i].rank = next.devices[i].rank;
    assign(p, preview);
    sys->recalc_player(engine, slot);
    load_hand_weapons(engine, slot, before);
    sys->change_hp(engine, slot, 0);
    sys->change_mp(engine, slot, 0);
    return true;
}

namespace {
// Compare the real weapon rows, including signature weapons at their own
// skill and species gates. Starter weapons have no rollable Mod slots.
bool best_weapons(Engine& engine, const DatabaseManager& db, const Player& wearer, int skill, Layout& records) {
    std::array<int, 3> power{};
    for (int i = 0; i < db.rows("weapon"); ++i) {
        const int strength = db.number("weapon", i, "TSUYOSA").value_or(0);
        if (strength <= power.back() || !db.number("weapon", i, "ISPOCKET").value_or(0) ||
            (skill != -1 && db.number("weapon", i, "SKILL").value_or(-1) != skill) ||
            !identified(engine, wearer, {0, i})) continue;
        // Keep the earlier table row on a tie.
        int value = strength, row = i;
        for (std::size_t n = 0; n < power.size(); ++n)
            if (value > power[n]) {
                std::swap(value, power[n]);
                std::swap(row, records[n]);
            }
    }
    if (records[0] < 0) return false;
    // At low levels an entire skill may offer just one or two weapons.
    // Fill each remaining socket with a separate copy of the strongest.
    for (int i : {1, 2}) if (records[i] < 0) records[i] = records[0];
    return true;
}

int best_armor(Engine& engine, const DatabaseManager& db, const Player& wearer, int type) {
    const auto* table = device_table({type});
    int record = -1, best = 0;
    for (int i = 0; i < db.rows(table); ++i) {
        if (!identified(engine, wearer, {type, i})) continue;
        int score = db.number(table, i, "MAMORI").value_or(0);
        // A combat Board adds attack and defence. Penalise a loss of
        // Spirit instead of treating elemental resistance as raw damage.
        if (type == 2) score += db.number(table, i, "TSUYOSA").value_or(0) + std::min(0, db.number(table, i, "SEISHIN").value_or(0));
        if (score > best) {
            best = score;
            record = i;
        }
    }
    return record;
}

int best_mod(const DatabaseManager& db, int level, bool weapon, std::string_view stat, std::string_view element = {}) {
    int record = -1, best = 0;
    for (int i = 0; i < db.rows("abChip"); ++i) {
        const int value = db.number("abChip", i, stat).value_or(0);
        if (value <= best || !db.number("abChip", i, weapon ? "WU" : "BLUEAB").value_or(0) ||
            (!element.empty() && db.text("abChip", i, "ZOKUSEI") != element)) continue;
        // SYUSEI is the training bonus. Use the same shop-grade boundaries
        // as level sync, then allow every trained step of that grade.
        const int base = value - db.number("abChip", i, "SYUSEI").value_or(0);
        if (base > played_chip(db, i, stat, level)) continue;
        best = value;
        record = i;
    }
    return record;
}
} // namespace

StaffResult best_equip(Engine& engine, int slot, int skill) {
    auto* sys = engine.get<GameSystem>();
    const auto* db = engine.get<DatabaseManager>();
    const auto& rules = engine.online();
    if (!sys || !db || slot < 0 || slot >= 4 || skill < -1 || skill > 5 ||
        (rules.enabled && !(rules.present & ~rules.leaving & (1u << slot)))) return StaffResult::invalid;
    auto& p = sys->players[std::size_t(slot)];
    const int level = p.stats.level;
    if (!p.joined || !p.stats.ready || p.hp <= 0 || level < 1 || level > 999 || p.stats.species < 0 ||
        p.stats.species >= playable_forms::limit(engine.extra_forms_enabled(slot), p) ||
        db->rows("shinka") <= playable_forms::stat_row(p.stats.species) || !db->rows("pcTech") ||
        p.devices.size() > GameSystem::kFolderDevices) return StaffResult::invalid;

    // Work on a detached wearer so the admin's equip-any override cannot
    // grant a weapon that would be unusable after the permission expires.
    Player next;
    next.stats = p.stats;
    next.stats.skill.fill(GameSystem::skill_limit(level));
    Layout records;
    records.fill(-1);
    if (!best_weapons(engine, *db, next, skill, records)) return StaffResult::invalid;
    records[3] = best_armor(engine, *db, next, 1);
    records[4] = best_armor(engine, *db, next, 2);
    records[5] = best_mod(*db, level, true, "TSUYOSA", "fire");
    constexpr std::string_view effects[]{"CHIMEIRITSU", "HPDRAIN", "MPDRAIN", "SUBAYASA",
                                         "KASHIKOSA", "SEISHIN", "CHOHATURITSU", "RES_FIRE", "RES_ICE"};
    for (std::size_t i = 0; i < std::size(effects); ++i)
        records[6 + i] = best_mod(*db, level, i < 4, effects[i]);

    // Keep folder order, favorites and the bank. Compare each physical copy
    // at most once, ignoring its old equipped bit and reserve binding.
    next.devices = p.devices;
    for (auto& d : next.devices) if (weapon_medals::marked(d)) d.rank = 0;
    std::array<bool, GameSystem::kFolderDevices> used{};
    auto obtain = [&](ItemDevice wanted) {
        if (!GameSystem::cheat_device_valid(engine, wanted)) return -1;
        for (std::size_t i = 0; i < next.devices.size(); ++i)
            if (!used[i] && key(next.devices[i]) == key(wanted)) {
                used[i] = true;
                return int(i);
            }
        if (next.devices.size() == used.size()) return -2;
        used[next.devices.size()] = true;
        next.devices.push_back(wanted);
        return int(next.devices.size()) - 1;
    };
    Layout layout;
    for (std::size_t i = 0; i < records.size(); ++i) {
        // roll_rank and roll_value (items.cpp): five pockets and level+1.
        layout[i] = obtain({types[i], records[i], false, i < 4 ? 5 : 0, i < 5 ? level + 1 : 0});
        if (layout[i] < 0) return layout[i] == -2 ? StaffResult::full : StaffResult::invalid;
    }
    assign(next, layout);
    if (!check(engine, next, layout).empty()) return StaffResult::invalid;
    if (weapon_medals::enabled(engine)) {
        for (int socket : {1, 2}) {
            const int chip = obtain({3, best_mod(*db, level, true, "TSUYOSA", socket == 1 ? "ice" : "thunder")});
            if (chip < 0) return chip == -2 ? StaffResult::full : StaffResult::invalid;
            next.devices[std::size_t(chip)].rank = socket;
            if (weapon_medals::first(engine, next, socket) != chip) return StaffResult::invalid;
        }
    }

    const auto before = p.weapons[0];
    p.devices = std::move(next.devices);
    assign(p, layout);
    p.stats.skill = next.stats.skill;
    sys->store_species(slot);
    sys->recalc_player(engine, slot);
    load_hand_weapons(engine, slot, before);
    return StaffResult::applied;
}

Outfit worn(const Player& p) {
    Outfit result{current(p)};
    for (int i = 0; i < int(p.devices.size()); ++i) {
        const auto& chip = p.devices[std::size_t(i)];
        if (weapon_medals::marked(chip)) result.medals[chip.rank - 1] = i;
    }
    return result;
}

Preset capture(const Player& p) {
    Preset preset{p.unique, p.stats.species};
    const auto active = worn(p);
    for (std::size_t n = 0; n < preset.pieces.size(); ++n) {
        const int index = n < 15 ? active.layout[n] : active.medals[n - 15];
        const auto* d = p.device(index);
        if (!d) continue;
        auto& ref = preset.pieces[n];
        ref.word = key(*d);
        for (int i = 0; i < index; ++i) if (key(*p.device(i)) == ref.word) ++ref.ordinal;
    }
    return preset;
}

bool valid(const Preset& preset) {
    if (preset.form < 0 || preset.form >= extra_forms::count || preset.pieces[0].word == empty) return false;
    for (std::size_t n = 0; n < preset.pieces.size(); ++n) {
        const auto& ref = preset.pieces[n];
        if (ref.word == empty) {
            if (ref.ordinal) return false;
            continue;
        }
        const auto d = ItemDevice::unpack(ref.word);
        if (key(d) != ref.word || d.type != (n < 15 ? types[n] : 3) || d.rank > 5 || ref.ordinal >= GameSystem::kFolderDevices)
            return false;
        for (std::size_t j = 0; j < n; ++j)
            if (preset.pieces[j] == ref && !(n >= 15 && j == 5)) return false;
    }
    return true;
}

std::string resolve(const Player& p, const Preset& preset, Outfit& out) {
    if (!valid(preset)) return "Invalid preset.";
    if (preset.form != p.stats.species || preset.character != p.unique) return "Different character or form.";
    Outfit result;
    result.layout.fill(-1);
    for (std::size_t n = 0; n < preset.pieces.size(); ++n) {
        const auto ref = preset.pieces[n];
        if (ref.word == empty) continue;
        int& index = n < 15 ? result.layout[n] : result.medals[n - 15];
        int skip = ref.ordinal;
        for (int i = 0; i < int(p.devices.size()); ++i) {
            if (key(*p.device(i)) != ref.word || skip-- > 0) continue;
            index = i;
            break;
        }
        if (index < 0)
            return std::string(n < 15 ? labels[n] : "Reserve medal") + " is missing or changed. Check the Device Folder.";
    }
    out = result;
    return {};
}

std::string availability(Engine& e, int slot, bool own_hub) {
    if (e.lan_session() || e.replay() || e.timed_run().active()) return "Changes are unavailable during LAN, replay and timed runs.";
    auto* sys = e.get<GameSystem>();
    if (!sys || slot < 0 || slot >= 4) return "Select a player.";
    const auto& p = sys->players[std::size_t(slot)];
    if (!p.joined || !p.stats.ready || p.hp <= 0) return "Select a ready player.";
    if (!e.stage_active() || e.loading() || e.pending_stage() ||
        (e.stage_name() != "stagml11" && e.stage_name() != "stagml12")) return "Visit the Main Lobby or Digi-Lab to make changes.";
    const auto& rules = e.online();
    if (rules.enabled != own_hub || (own_hub && (e.online_shared() || e.view_slot() != slot ||
        rules.present != (1u << slot) || rules.leaving || !rules.staff.pending.empty() || !e.staff_safe(slot, true))))
        return "Wait for your own character to be ready in the Main Lobby or Digi-Lab.";
    const auto* menus = e.get<SubWindowManager>();
    const auto* models = e.get<ModelCtrlManager>();
    const auto* actor = models ? models->player(slot) : nullptr;
    if ((menus && menus->window_open()) || !actor || !actor->generated || actor->frozen || !actor->control_enabled)
        return "Close other menus and wait until you can move.";
    if (p.devices.size() > GameSystem::kFolderDevices || p.power_socket.size() != 3 || p.main_slot.size() != 1 || p.sub_slot.size() != 1 ||
        p.power_pocket.size() != 5 || p.main_pocket.size() != 5) return "Unexpected equipment list.";
    for (int i : current(p)) if (i < -1 || i >= int(p.devices.size())) return "Invalid folder entry.";
    return {};
}

namespace {
void set_outfit(Player& p, const Outfit& target) {
    assign(p, target.layout);
    for (auto& d : p.devices) if (weapon_medals::marked(d)) d.rank = 0;
    for (int socket : {1, 2}) {
        const int index = target.medals[socket - 1];
        if (index >= 0) p.devices[std::size_t(index)].rank = socket;
    }
}
} // namespace

std::string validate(Engine& e, const Player& p, const Outfit& target) {
    if (auto why = check(e, p, target.layout); !why.empty()) return why;
    const auto& marks = target.medals;
    if (marks[0] != -1 && marks[0] == marks[1]) return "Duplicate reserve medal.";
    for (int socket : {1, 2}) {
        const int chip = marks[socket - 1];
        if (chip == -1) continue;
        const auto* weapon = p.device(target.layout[socket]);
        if (!weapon_medals::enabled(e)) return "The set needs the new Fight Rules for reserve medals.";
        if (!weapon || !weapon->rank || chip < 0 || !p.device(chip)) return "Invalid reserve medal.";
        auto trial = target.layout;
        trial[5] = chip;
        if (auto why = check(e, p, trial); !why.empty()) return why;
    }
    return {};
}

std::string equip(Engine& e, int slot, const Outfit& target, bool own_hub) {
    if (auto why = availability(e, slot, own_hub); !why.empty()) return why;
    auto* sys = e.get<GameSystem>();
    auto& p = sys->players[std::size_t(slot)];
    if (auto why = validate(e, p, target); !why.empty()) return why;
    if (worn(p) == target) return {};
    DW4_ENGINE_WRITE(e);
    const auto before = p.weapons[0];
    set_outfit(p, target);
    sys->recalc_player(e, slot);
    load_hand_weapons(e, slot, before);
    sys->change_hp(e, slot, 0);
    sys->change_mp(e, slot, 0);
    return {};
}

Numbers preview(Engine& engine, const Player& player, const Layout& layout, bool synced) {
    auto copy = player;
    for (int i : layout) if (i < -1 || i >= int(copy.devices.size())) return {};
    assign(copy, layout);
    return numbers(engine, copy, synced);
}
std::optional<WeaponView> weapon_view(Engine& engine, const Player& player, int socket, int item) {
    const auto* tables = engine.get<DatabaseManager>();
    if (!tables) return {};
    const auto& db = *tables;
    auto layout = current(player);
    const auto sockets = layout;
    auto known = [&](int i) {
        const auto* d = player.device(i);
        return d && d->type == 0 && d->record >= 0 && d->record < db.rows("weapon") &&
               !subwnd::DeviceList::unknown(*d) && d->rank >= 0 && d->rank <= 5;
    };
    if (socket < 0 || socket >= 3 || !known(layout[socket]) || !known(item)) return {};
    std::swap(layout[0], layout[socket]);
    const auto* d = player.device(item);
    WeaponView result{};
    result.skill = db.number("weapon", d->record, "SKILL").value_or(-1);
    result.required = db.number("weapon", d->record, "SKILLPOINT").value_or(0);
    if (result.skill >= 0 && result.skill < int(player.stats.skill.size()))
        result.trained = player.stats.skill[std::size_t(result.skill)];
    const auto end = layout.begin() + 3;
    auto target = std::find(layout.begin(), end, item);
    result.switching = target != end;
    if (result.switching) {
        std::iter_swap(layout.begin(), target);
        const auto equipped = std::find(sockets.begin(), sockets.begin() + 3, item);
        layout[5] = weapon_medals::first(engine, player, int(equipped - sockets.begin()));
    }
    else {
        layout[0] = item;
        std::fill_n(layout.begin() + 5, 5, -1);
    }
    result.capacity = d->rank;
    for (int i = 0; i < 5; ++i) {
        if (layout[5 + i] < 0) continue;
        if (i < result.capacity) ++result.occupied;
        else ++result.sleeping;
    }
    result.layout = layout;
    return result;
}

std::string catalog_name(std::string_view game_text) {
    // The F1 font does not always contain the game's Greek grades.
    // Keep them distinct even on a host with only the default glyphs.
    constexpr const char* grades[] = {"Alpha", "Beta", "Gamma", "Delta", "Epsilon"};
    std::string text;
    bool space = false;
    for (const char16_t c : decode_game_text(game_text)) {
        const bool grade = c >= 0x03b1 && c <= 0x03b5;
        if (c <= 32 || c == 0x3000) { space = true; continue; }
        // Device names can start with one of the game font's icons.
        if (c >= 127 && !grade && c != 0x2019 && (c < 0xff01 || c > 0xff5e)) continue;
        if ((space || grade) && !text.empty()) text += ' ';
        if (grade) text += grades[c - 0x03b1];
        else if (c == 0x2019) text += '\'';
        else text += char(c >= 0xff01 ? c - 0xfee0 : c);
        space = grade;
    }
    return text;
}

std::string describe(const DatabaseManager& db, const ItemDevice* d) {
    if (!d) return "Empty";
    if (subwnd::DeviceList::unknown(*d)) return "Unidentified";
    auto text = catalog_name(db.text(device_table(*d), d->record, "NAME"));
    if (d->value) text += " +" + std::to_string(d->value);
    if (d->type < 2) text += "  [" + std::to_string(d->rank) + " Mods]";
    return text;
}

void remember(Player& p) {
    const auto form = std::size_t(p.stats.species);
    if (!p.form_sets_on || form >= p.form_sets.size()) return;
    auto& set = p.form_sets[form];
    set = {};
    const auto slots = current(p);
    for (std::size_t i = 0; i < slots.size(); ++i) {
        const auto* d = p.device(slots[i]);
        if (!d) continue;
        auto& ref = set[i];
        ref.word = key(*d);
        for (int j = 0; j < slots[i]; ++j)
            if (key(*p.device(j)) == ref.word) ++ref.ordinal;
    }
}

namespace {
// A reference can select only an existing item. An upgrade is still the
// same record. Prefer its exact copy, then rank, then power, breaking
// ties by folder position. The chosen index is stable during a swap.
int find_piece(Engine& engine, const Player& p, const Layout& chosen, std::size_t n,
               const Reference& ref, bool& bank, bool bag_only = false) {
    const auto wanted = ItemDevice::unpack(ref.word);
    if (wanted.type != types[n]) return -1;
    int occurrence = 0, index = -1;
    std::tuple<int, int, int> best{-1, 0, 0};
    for (const bool from_bank : {false, true}) {
        if (from_bank && bag_only) break;
        const auto& items = from_bank ? p.bank_devices : p.devices;
        for (int i = 0; i < int(items.size()); ++i) {
            const auto& item = items[std::size_t(i)];
            if (item.type != wanted.type || item.record != wanted.record) continue;
            const bool exact = key(item) == ref.word;
            const bool same = exact && occurrence++ == ref.ordinal;
            if (!from_bank && std::find(chosen.begin(), chosen.end(), i) != chosen.end()) continue;
            if (!identified(engine, p, item)) continue;
            const auto score = std::tuple{same ? 2 : exact ? 1 : 0, item.type == 3 ? 0 : item.rank, item.value};
            if (score > best) {
                best = score;
                index = i;
                bank = from_bank;
            }
        }
    }
    return index;
}

// Never deposit an unrelated item to retrieve gear. Prefer a Mod or
// armor the last form just took off. Keep the last usable weapon of
// each unlocked form and pieces still needed by this set, upgrades too.
int exchange_slot(Engine& engine, GameSystem& sys, int slot, const Set& set, const Layout& removed,
                  const Layout& chosen, std::size_t n, const ItemDevice& incoming, bool preview) {
    const auto& p = sys.players[std::size_t(slot)];
    for (auto it = removed.rbegin(); it != removed.rend(); ++it) {
        const int j = *it;
        const auto* d = p.device(j);
        if (!d || d->favorite || (!preview && d->flag) || std::find(chosen.begin(), chosen.end(), j) != chosen.end()) continue;
        auto same = [&](const ItemDevice& item) { return item.type == d->type && item.record == d->record; };
        int needed = 0, spare = 0;
        for (std::size_t i = n + 1; i < set.size(); ++i)
            if (set[i].word != empty && same(ItemDevice::unpack(set[i].word))) ++needed;
        for (int i = 0; needed > 0 && i < int(p.devices.size()); ++i)
            if (i != j && same(p.devices[std::size_t(i)]) && std::find(chosen.begin(), chosen.end(), i) == chosen.end()) ++spare;
        if (spare < needed) continue;
        if (!sys.device_may_leave(engine, slot, j, true)) {
            // With the incoming weapon still in the bank a newly selected
            // form may have no weapon yet. Validate the exchange as a unit.
            if (preview || n != 0 || !sys.folder_change_allowed(engine, slot, {}, j, incoming)) continue;
        }
        return j;
    }
    return -1;
}
} // namespace

bool room_for_hand(Engine& engine, int slot, int species, const ItemDevice& weapon) {
    if (engine.online().enabled) return false;
    auto* sys = engine.get<GameSystem>();
    if (!sys || slot < 0 || slot >= 4) return false;
    const auto& p = sys->players[std::size_t(slot)];
    if (std::size_t(species) >= p.form_sets.size()) return false;
    if (p.devices.size() < GameSystem::kFolderDevices) return true;
    Layout chosen;
    chosen.fill(-1);
    return exchange_slot(engine, *sys, slot, p.form_sets[std::size_t(species)], current(p), chosen, 0, weapon, true) >= 0;
}

int restore(Engine& engine, int slot, const Layout& removed) {
    if (engine.online().enabled) return -1;
    auto* sys = engine.get<GameSystem>();
    if (!sys || slot < 0 || slot >= 4) return -1;
    auto& p = sys->players[std::size_t(slot)];
    const auto form = std::size_t(p.stats.species);
    if (!p.form_sets_on || form >= p.form_sets.size() || p.devices.size() > GameSystem::kFolderDevices ||
        p.bank_devices.size() > GameSystem::kBankDevices) return -1;
    const auto& set = p.form_sets[form];
    if (set[0].word == empty) return -1;
    const auto fallback = current(p);
    const auto original = p;
    Layout chosen;
    chosen.fill(-1);
    int missing = 0;
    for (std::size_t n = 0; n < set.size(); ++n) {
        const auto& ref = set[n];
        if (ref.word == empty) continue;
        bool bank = false;
        int idx = find_piece(engine, p, chosen, n, ref, bank);
        // Try the proposed swap on a copy. Rejecting a piece also rejects
        // its transfer. In particular a full bag may never lose the last
        // usable weapon, or a piece needed later in this very set.
        Player next = p;
        if (idx >= 0 && bank) {
            const auto where = next.bank_devices.begin() + idx;
            // A Mod from an old bank record has no binding to a reserve weapon.
            if (where->type == 3) where->rank = 0;
            if (next.devices.size() < GameSystem::kFolderDevices) {
                idx = int(next.devices.size());
                next.devices.push_back(*where);
                next.bank_devices.erase(where);
            } else {
                idx = exchange_slot(engine, *sys, slot, set, removed, chosen, n, *where, false);
                if (idx >= 0) std::swap(next.devices[std::size_t(idx)], *where);
                else idx = find_piece(engine, p, chosen, n, ref, bank, true);
            }
        }
        chosen[n] = idx;
        if (idx >= 0 && check(engine, next, chosen).empty()) {
            p.devices = std::move(next.devices);
            p.bank_devices = std::move(next.bank_devices);
        } else {
            chosen[n] = n == 0 ? fallback[0] : -1;
            ++missing;
        }
    }
    if (!check(engine, p, chosen).empty()) {
        p = original;
        return -1;
    }
    assign(p, chosen);
    sys->recalc_player(engine, slot);
    engine.port_event({PortEvent::Kind::gear_restored, slot, missing, int(form), {}});
    return missing;
}
} // namespace dw4::engine::gear
