#include "dw4/engine/gear.hpp"
#include "dw4/engine/weapon_fusion.hpp"
#include "dw4/engine/weapon_medals.hpp"
#include "subwnd_windows.hpp"

#include <algorithm>
#include <array>
#include <tuple>

namespace dw4::engine::gear {
namespace {
constexpr auto empty = Reference{}.word;
constexpr std::array<int, 15> types{0,0,0,1,2, 3,3,3,3,3, 3,3,3,3,3};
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
        constexpr const char* effects[]{"TSUYOSA","KASHIKOSA","SEISHIN","SUBAYASA","RES_FIRE","RES_ICE","RES_THUNDER",
                                         "RES_DARK","CHIMEIRITSU","HPDRAIN","MPDRAIN","CHOHATURITSU"};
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
Layout proposal(Engine& engine, const Player& p, Player& next) {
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
    for (int n = 5; n < 15; ++n) {
        if (out[n] >= 0 || (n - 5) % 5 >= rank(n < 10 ? 0 : 3)) continue;
        int choice = -1;
        std::tuple<bool, int> best{};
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
            int value = 0;
            for (auto stat : {"TSUYOSA", "KASHIKOSA", "SEISHIN", "SUBAYASA", "RES_FIRE", "RES_ICE",
                              "RES_THUNDER", "RES_DARK", "CHIMEIRITSU", "HPDRAIN", "MPDRAIN", "CHOHATURITSU"})
                value = std::max(value, db->number("abChip", d.record, stat).value_or(0));
            const auto score = std::tuple{d.favorite, value};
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
