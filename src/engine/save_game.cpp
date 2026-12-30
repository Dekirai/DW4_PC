// A character on the memory card (docs/SAVES.md): GameSystem players to and
// from the NDMWSaveData records of dw4::save.
#include "dw4/engine/level_sync.hpp"
#include "dw4/engine/weapon_medals.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/save_data.hpp"
#include "playable_forms.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>

namespace dw4::engine {
namespace {
// A disk word: record | kind 4 << 12 | count << 16.
constexpr std::uint32_t kDiskKind = 4;

template <std::size_t N> void copy_indices(std::array<std::int32_t, N>& out, const std::vector<int>& list) {
    out.fill(-1);
    for (std::size_t i = 0; i < N && i < list.size(); ++i) out[i] = list[i];
}
template <std::size_t N> std::vector<int> indices(const std::array<std::int32_t, N>& in) {
    return {in.begin(), in.end()};
}
} // namespace

void GameSystem::reset_common(Engine& engine) {
    ninzu = 0;
    difficulty = 0;
    camera_mode = 0;
    light_mode = 0;
    engine.flags().clear();
    flag_folder.clear();
    engine.counters().clear();
    bit_chips = {};
    reset_gate_stage();
}

void GameSystem::link_common(Engine& engine, int slot) {
    if (slot != 0) return;
    const auto& p = players[0];
    engine.flags() = p.base_flags;
    flag_folder = p.base_flag_folder;
    engine.counters() = p.base_counters;
}

// The level sync lowers only the derived values, HP, MP and the technique
// ranks; level, EXP, skills, boosts and items in the slot are the player's own
// at every moment. So the way back is the share of HP and MP on the stored
// maxima, HP without what a running Power Up adds to both. No table is read: a
// save can be made while a stage loads, when the tables are gone. Strength and
// the other fight values stay those of the last recalc_player; no save and no
// staff number holds them.
GameSystem::PlayerSlot GameSystem::real_player(int slot) const {
    auto own = players[std::size_t(std::clamp(slot, 0, 3))];
    auto& stats = own.stats;
    if (stats.level_cap == 0) return own;
    own.hp = rescaled_hp(own.hp, own.max_hp, stats.real_max_hp, own.updata[6]);
    own.mp = rescaled(own.mp, own.max_mp, stats.real_max_mp, 0);
    own.max_hp = stats.real_max_hp;
    own.max_mp = stats.real_max_mp;
    own.wazalist = own.real_wazalist;
    stats.level_cap = stats.grade_cap = 0;
    return own;
}

// 80364AEC after GAMERAM CURRENT2BASE: the player's record with its
// BASE_FLAG, BASE_FLAGFOLDER and BASE_COUNTER (0x80365278 on): player 1's
// are the common flags, flag folder and counters.
// Every save goes through here (the card, the online upload), so this is the
// one place that keeps the level sync out of it: HP, MP and their maxima in
// the player's own scale.
save::Record GameSystem::make_record(Engine& engine, int slot) {
    store_species(slot);
    const auto& p = players[std::size_t(std::clamp(slot, 0, 3))];
    const auto own = real_player(slot);
    save::Record r;
    r.blank = false;
    r.used = true;
    r.unique = p.unique;
    r.boxes_opened = p.boxes_opened;
    r.digimon = p.digimon;
    r.name = p.name.substr(0, 8);
    r.level = own.stats.level;
    r.hp = own.hp;
    r.max_hp = own.max_hp;
    r.mp = own.mp;
    r.max_mp = own.max_mp;
    r.xdata = p.xdata;
    r.bits = p.bits;
    r.devices.fill(-1);
    for (std::size_t i = 0; i < r.devices.size() && i < p.devices.size(); ++i) r.devices[i] = std::int32_t(p.devices[i].pack());
    for (std::size_t i = 0; i < r.disks.size(); ++i) {
        const auto& disk = p.disks[i];
        r.disks[i] = std::int32_t((std::uint32_t(disk.record) & 0x3FF) | kDiskKind << 12 | (std::uint32_t(disk.count) & 0xF) << 16);
    }
    for (const auto& [card, count] : p.cards)
        if (card >= 0 && card < int(r.cards.size())) r.cards[std::size_t(card)] = count;
    r.bank.fill(-1);
    for (std::size_t i = 0; i < r.bank.size() && i < p.bank_devices.size(); ++i) r.bank[i] = std::int32_t(p.bank_devices[i].pack());
    r.bank_bits = p.bank_bits;
    copy_indices(r.power_socket, p.power_socket);
    copy_indices(r.power_pocket, p.power_pocket);
    r.main_slot = p.main_slot.empty() ? -1 : p.main_slot[0];
    copy_indices(r.main_pocket, p.main_pocket);
    r.sub_slot = p.sub_slot.empty() ? -1 : p.sub_slot[0];
    const bool host = slot == 0;
    const auto& home = engine.timed_run().home;
    for (const auto& [flag, value] : host ? (home ? home->flags : engine.flags()) : p.base_flags)
        if (flag >= 0 && flag < int(r.flags.size())) r.flags[std::size_t(flag)] = value;
    for (const auto& [index, value] : host ? (home ? home->folder : flag_folder) : p.base_flag_folder)
        if (index >= 0 && index < int(r.flag_folder.size())) r.flag_folder[std::size_t(index)] = value;
    for (const auto& [index, value] : host ? (home ? home->counters : engine.counters()) : p.base_counters)
        if (index >= 0 && index < int(r.counters.size())) r.counters[std::size_t(index)] = value;
    for (const auto& [species, used] : p.base_isuse)
        if (species >= 0 && species < int(r.base_isuse.size())) r.base_isuse[std::size_t(species)] = used;
    std::copy_n(p.base_level.begin(), r.base_level.size(), r.base_level.begin());
    std::copy_n(p.base_exp.begin(), r.base_exp.size(), r.base_exp.begin());
    std::copy_n(p.base_skill.begin(), r.base_skill.size(), r.base_skill.begin());
    std::copy_n(p.base_upcnt.begin(), r.base_upcnt.size(), r.base_upcnt.begin());
    constexpr int form = extra_forms::kuzuhamon;
    if (playable_forms::reached(engine, slot, p, form))
        r.extra = save::ExtraForm{p.stats.species == form, p.base_level[form], p.base_exp[form], p.base_skill[form], p.base_upcnt[form]};
    if (r.extra && r.extra->active && !engine.online().enabled) r.original = original_form(engine, slot);
    return r;
}

// An offline save shows a player who is the additional form as the strongest
// of its original forms (docs/SAVES.md): the character a GameCube or an older
// version of the port goes on with.
save::OriginalForm GameSystem::original_form(Engine& engine, int slot) const {
    const auto own = real_player(slot);
    int species = extra_forms::actor_source;
    bool found = false;
    for (const auto& [id, used] : own.base_isuse) {
        if (id < 0 || id >= extra_forms::first || !used) continue;
        if (!found || own.base_level[std::size_t(id)] > own.base_level[std::size_t(species)]) species = id;
        found = true;
    }
    save::OriginalForm form;
    form.digimon = extra_forms::original_models[std::size_t(species)];
    form.level = own.base_level[std::size_t(species)];
    form.hp = own.hp;
    form.max_hp = own.max_hp;
    form.mp = own.mp;
    form.max_mp = own.max_mp;
    copy_indices(form.power_socket, own.power_socket);
    for (std::size_t i = 0; i < own.devices.size() && i < 36; ++i)
        if (own.devices[i].flag) form.equipped |= std::uint64_t(1) << i;
    const auto stats = form_stats(engine, slot, species);
    if (stats[0] <= 0) return form; // (no tables: the program that loads it works the values out again)
    // The same share of its own maxima, never dead by rounding.
    const auto share = [](std::int32_t now, std::int32_t of, std::int32_t max) {
        return of <= 0 ? max : std::clamp(std::int32_t(std::int64_t(now) * max / of), now > 0 ? 1 : 0, max);
    };
    form.hp = share(own.hp, own.max_hp, stats[0]);
    form.max_hp = stats[0];
    form.mp = share(own.mp, own.max_mp, stats[1]);
    form.max_mp = stats[1];
    // A weapon this form cannot hold is changed as the Digi-Lab does it.
    if (const int index = strongest_weapon(engine, slot, species); index >= 0 && !weapon_fits(engine, slot, species, form.power_socket[0])) {
        for (std::size_t i = 0; i < own.devices.size() && i < 36; ++i)
            if (own.devices[i].type == 0) form.equipped &= ~(std::uint64_t(1) << i);
        form.equipped |= std::uint64_t(1) << index;
        form.power_socket = {index, -1, -1};
    }
    return form;
}

// GAMESTART with a loaded record: the player takes the character over, the
// current form comes from its BASE_* entry (BASE2CURRENT); the common flags,
// flag folder and counters come from the host's record.
void GameSystem::apply_record(Engine& engine, int slot, const save::Record& r, bool common) {
    DW4_OBJECT_ENTRY(write);
    const bool online = engine.online().enabled;
    if (online && r.extra && !engine.extra_forms_enabled(slot)) {
        engine.log("This character requires access to the extra Digimon form.");
        return;
    }
    // Offline the record's own story decides, whatever else it holds.
    const bool finished = !online && save::normal_finished(r);
    if (!online && r.extra && !finished) return apply_record(engine, slot, save::without_extra(r), common);
    auto& p = players[std::size_t(std::clamp(slot, 0, 3))];
    const bool joined = p.joined;
    p = PlayerSlot{};
    p.joined = joined;
    p.unique = r.unique;
    p.boxes_opened = r.boxes_opened;
    p.digimon = r.digimon;
    p.name = r.name;
    p.xdata = r.xdata;
    p.bits = r.bits;
    for (const auto word : r.devices)
        if (word != -1) p.devices.push_back(ItemDevice::unpack(std::uint32_t(word)));
    for (std::size_t i = 0; i < r.disks.size(); ++i)
        if (r.disks[i] != -1)
            p.disks[i] = {int(std::uint32_t(r.disks[i]) & 0x3FF), int((std::uint32_t(r.disks[i]) >> 16) & 0xF)};
    for (std::size_t i = 0; i < r.cards.size(); ++i)
        if (r.cards[i]) p.cards[int(i)] = r.cards[i];
    for (const auto word : r.bank)
        if (word != -1) p.bank_devices.push_back(ItemDevice::unpack(std::uint32_t(word)));
    p.bank_bits = r.bank_bits;
    p.power_socket = indices(r.power_socket);
    p.power_pocket = indices(r.power_pocket);
    p.main_slot = {r.main_slot};
    p.main_pocket = indices(r.main_pocket);
    p.sub_slot = {r.sub_slot};
    // The title reads this character before anyone can join its world.
    if (!engine.lan_session() && !engine.online_shared()) weapon_medals::release_orphans(p);
    for (std::size_t s = 0; s < r.base_isuse.size(); ++s)
        if (r.base_isuse[s]) p.base_isuse[int(s)] = r.base_isuse[s];
    std::copy(r.base_level.begin(), r.base_level.end(), p.base_level.begin());
    std::copy(r.base_exp.begin(), r.base_exp.end(), p.base_exp.begin());
    std::copy(r.base_skill.begin(), r.base_skill.end(), p.base_skill.begin());
    std::copy(r.base_upcnt.begin(), r.base_upcnt.end(), p.base_upcnt.begin());
    if (finished || (online && engine.extra_forms_enabled(slot))) p.base_isuse[extra_forms::kuzuhamon] = 1;
    if (finished && !r.extra) engine.port_event({PortEvent::Kind::extra_form_unlocked, slot, std::int32_t(p.unique), 0, {}}); // observe-only
    if (r.extra) {
        constexpr int form = extra_forms::kuzuhamon;
        p.base_isuse[form] = 1;
        p.base_level[form] = r.extra->level;
        p.base_exp[form] = r.extra->exp;
        p.base_skill[form] = r.extra->skill;
        p.base_upcnt[form] = r.extra->upcnt;
    }
    // BASE2CURRENT: the current form is the "shinka" row of the record's
    // model name. The character select has the database and sets it at once.
    // A direct stage start reads a DW4_CARD_RECORD while boot.lua runs,
    // before the stage's usa_pack.igb is loaded: then the form stays open
    // (species -1) and the record's values stay as they are until the first
    // recalc_player with the tables (the player's GENERATE), as if the record
    // had been applied in the character select.
    p.stats.species = -1;
    // The actor is shared. Only the extension identifies the extra form,
    // even during a direct start before the database has been loaded.
    if (r.extra && r.extra->active) load_species(engine, slot, extra_forms::kuzuhamon);
    else if (auto* db = engine.get<DatabaseManager>())
        if (const int row = db->find_row("shinka", "MODEL_NAME", r.digimon); row >= 0) load_species(engine, slot, row);
    p.stats.level = r.level;
    p.hp = r.hp;
    p.max_hp = r.max_hp;
    p.mp = r.mp;
    p.max_mp = r.max_mp;
    // (The record is in the player's own scale: without the tables the
    // recalc_player below leaves these to a later call.)
    p.stats.real_max_hp = r.max_hp;
    p.stats.real_max_mp = r.max_mp;
    p.stats.ready = true;
    // 803657D8: the record's BASE_FLAG, BASE_FLAGFOLDER and BASE_COUNTER
    // replace the new player data's (BASE_FLAG[960] included).
    p.base_flags.clear();
    for (std::size_t i = 0; i < r.flags.size(); ++i)
        if (r.flags[i]) p.base_flags[std::int32_t(i)] = r.flags[i];
    p.base_flag_folder.clear();
    for (std::size_t i = 0; i < r.flag_folder.size(); ++i)
        if (r.flag_folder[i]) p.base_flag_folder[int(i)] = r.flag_folder[i];
    p.base_counters.clear();
    for (std::size_t i = 0; i < r.counters.size(); ++i)
        if (r.counters[i]) p.base_counters[std::int32_t(i)] = r.counters[i];
    if (common) link_common(engine, slot);
    recalc_player(engine, slot);
}

// DW4_CARD_RECORD=FILE.gci:N (test runs): player 1 starts as record N of a
// GCI save instead of a new character.
bool GameSystem::load_test_record(Engine& engine, int slot) {
    const char* spec = std::getenv("DW4_CARD_RECORD");
    if (!spec || slot != 0) return false;
    std::string path(spec);
    int index = 0;
    if (const auto colon = path.rfind(':'); colon != std::string::npos && colon > 1) {
        index = std::atoi(path.c_str() + colon + 1);
        path.resize(colon);
    }
    std::ifstream in(path, std::ios::binary);
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
    if (bytes.size() < save::kGciEntrySize + save::kFileSize) return false;
    const auto records = save::read_file(std::span(bytes).subspan(save::kGciEntrySize));
    if (!records || index < 0 || index >= int(records->size()) || !(*records)[std::size_t(index)].used) return false;
    const auto& record = (*records)[std::size_t(index)];
    if (record.extra && engine.online().enabled) {
        engine.log("DW4_CARD_RECORD: a record with the extra Digimon form is for offline games.");
        return false;
    }
    apply_record(engine, slot, record, true);
    engine.log("player 1 loaded card record " + std::to_string(index) + " (" + players[0].digimon + " level " +
               std::to_string(players[0].stats.level) + ")");
    return true;
}

} // namespace dw4::engine
