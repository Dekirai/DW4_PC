#include "subwnd_travel.hpp"
#include "subwnd_hole.hpp"
#include "dw4/engine/security_hole.hpp"
#include "subwnd_windows.hpp"
#include "dw4/host_alloc.hpp"

#include "dw4/engine/game_options.hpp"
#include "dw4/engine/randomizer.hpp"
#include "dw4/engine/weapon_fusion.hpp"
#include "dw4/engine/weapon_medals.hpp"

namespace dw4::engine {

namespace weapon_medals {
namespace {
using Slot = GameSystem::PlayerSlot;

// One chip per raised stat, as in the pocket editor. A weapon change must
// never stack a stored medal's effect with one of the shared pockets.
const char* stat_of(const DatabaseManager& db, int record) {
    static constexpr const char* stats[] = {"TSUYOSA", "KASHIKOSA", "SEISHIN", "SUBAYASA", "RES_FIRE", "RES_ICE",
                                            "RES_THUNDER", "RES_DARK", "CHIMEIRITSU", "HPDRAIN", "MPDRAIN", "CHOHATURITSU"};
    for (const char* stat : stats)
        if (db.number("abChip", record, stat).value_or(0) > 0) return stat;
    return nullptr;
}

bool accepts(const Slot& p, int weapon) {
    const auto* d = p.device(weapon);
    return d && d->type == 0 && d->flag && d->record != 276 && d->rank >= 1 && d->rank <= 5;
}

bool usable(const Engine& engine, const Slot& p, int chip) {
    const auto* db = engine.get<DatabaseManager>();
    const auto* d = p.device(chip);
    if (!db || !d || d->type != 3 || d->record == 185 || !db->number("abChip", d->record, "WU").value_or(0)) return false;
    if (d->flag && (p.power_pocket.empty() || p.power_pocket[0] != chip)) return false;
    if (const char* stat = stat_of(*db, d->record))
        for (std::size_t i = 1; i < p.power_pocket.size(); ++i)
            if (const auto* other = p.device(p.power_pocket[i]); other && db->number("abChip", other->record, stat).value_or(0) > 0)
                return false;
    return true;
}

} // namespace

int first(const Engine& engine, const Slot& p, int socket) {
    if (p.power_pocket.empty() || socket < 0 || socket >= int(p.power_socket.size())) return -1;
    if (socket > 0 && enabled(engine) && accepts(p, p.power_socket[std::size_t(socket)]))
        for (int i = 0; i < int(p.devices.size()); ++i) {
            const auto& d = p.devices[std::size_t(i)];
            if (marked(d) && d.rank == socket && usable(engine, p, i)) return i;
        }
    return p.power_pocket[0];
}

void release_orphans(Slot& p) {
    int capacity = 0;
    for (const int index : p.power_socket)
        if (const auto* d = p.device(index); d && d->type == 0 && d->rank <= 5)
            capacity = std::max(capacity, int(d->rank));
    for (std::size_t i = std::size_t(capacity); i < p.power_pocket.size(); ++i) {
        int& index = p.power_pocket[i];
        const auto* d = p.device(index);
        if (!d || d->type != 3) continue;
        const int chip = index;
        index = -1;
        if (std::find(p.power_pocket.begin(), p.power_pocket.end(), chip) != p.power_pocket.end() ||
            std::find(p.main_pocket.begin(), p.main_pocket.end(), chip) != p.main_pocket.end()) continue;
        auto& item = p.devices[std::size_t(chip)];
        item.flag = false;
        if (marked(item)) item.rank = 0;
    }
}

static bool private_menu(const Engine& engine) {
    // Even a single player in the field can become a replay source for a
    // 0.5.0 peer. Repair there only once DISSOLVE returns the player home.
    return !engine.lan_session() && (!engine.online().enabled ||
           (!engine.online_shared() && Engine::hub_stage(engine.stage_name())));
}

void changed(const Engine& engine, Slot& p, const std::array<int, 3>& before) {
    if (private_menu(engine)) release_orphans(p);
    if (!enabled(engine) || p.power_socket.size() != before.size() || p.power_pocket.empty()) return;
    const int held = p.power_pocket[0];
    int incoming = -1;
    std::array<bool, 3> assigned{};
    for (int i = 0; i < int(p.devices.size()); ++i) {
        auto& d = p.devices[std::size_t(i)];
        if (d.type != 3 || (i != held && !marked(d))) continue;
        // A weapon without its own medal borrows the active one. Leave its
        // previous owner's mark on that copy until the player replaces it.
        const int owner = marked(d) ? d.rank : 0;
        d.rank = 0;
        const int weapon = before[std::size_t(owner)];
        if (!accepts(p, weapon) || !usable(engine, p, i)) continue;
        const auto where = std::find(p.power_socket.begin(), p.power_socket.end(), weapon);
        if (where == p.power_socket.end()) continue;
        const auto now = std::size_t(where - p.power_socket.begin());
        if (assigned[now]) continue;
        assigned[now] = true;
        if (now == 0) incoming = i;
        else d.rank = int(now);
    }
    if (incoming < 0 || incoming == held) return;
    if (p.device(held)) p.devices[std::size_t(held)].flag = false;
    p.power_pocket[0] = incoming;
    p.devices[std::size_t(incoming)].flag = true;
}

} // namespace weapon_medals

namespace subwnd {

// Title01 (803911B8 / 80392AE0 / 80392108): the status page of the player.
struct Title01 : Title {
    void open(Engine& engine) override {
        static const char* labels[] = {"font030", "font031", "font032", "font033", "font034", "font035",
                                       "font036", "font037", "font038", "font039", "font060", "font061"};
        for (const char* line : labels) remember("STWINFONT06", line);
        text(engine, "STWINFONT02", "font000", "", "LEFT");
        text(engine, "STWINFONT04", "font000", "", "CENTER");
        text(engine, "STWINFONT04", "font001", "", "LEFT");
        static const char* values[] = {"font000", "font001", "font010", "font011", "font040", "font041", "font042",
                                       "font043", "font044", "font045", "font046", "font047", "font048", "font049",
                                       "font070", "font071"};
        for (const char* line : values) text(engine, "STWINFONT06", line, "", "RIGHT");
        text_script(engine, "txt_status.lua", 3);
        show(engine, mode == 1);
    }
    // 80392AE0: the full page on i_stbase; 80392BF8 (mode 1, the lobby
    // programs): only name and portrait on j_shbase.
    void show(Engine& engine, bool shop) {
        refresh(engine);
        if (shop) open_model(engine, "j_shbase", player, "SQ_OPEN", "SQ_CLOSE");
        else open_model(engine, "i_stbase", player, "SQ_LOPEN", "SQ_CLOSE");
        static const char* shown[] = {"font030", "font031", "font032", "font033", "font034", "font035", "font036",
                                      "font037", "font038", "font039", "font060", "font061", "font000", "font001",
                                      "font010", "font011", "font040", "font041", "font042", "font043", "font044",
                                      "font045", "font046", "font047", "font048", "font049", "font070", "font071"};
        for (const char* line : shown) switch_line(engine, "STWINFONT06", line, !shop);
        switch_line(engine, "STWINFONT04", "font001", !shop);
    }
    // 80392108: SUBWND UPDATE fills the values; the portrait of the species.
    void refresh(Engine& engine) {
        close_models(engine);
        models.clear();
        Packet update;
        update.ints.push_back(player);
        engine.messenger().send(engine, "SUBWND", std::nullopt, -1, "UPDATE", update);
        std::string sequence = "SQ_agumonOPEN";
        if (auto* sys = engine.get<GameSystem>()) {
            const auto& digimon = sys->players[std::size_t(std::clamp(player, 0, 3))].digimon;
            if (digimon.starts_with("p_")) sequence = "SQ_" + digimon.substr(2) + "OPEN";
        }
        open_model(engine, "i_stdigiface", player, sequence, "SQ_CLOSE", {-410.0f, 240.0f, 0.0f});
    }
};

void status_panel(Window& parent, Engine& engine, int player, bool shop) {
    for (auto& child : parent.children)
        if (auto* panel = dynamic_cast<Title01*>(child.get())) {
            panel->player = player;
            panel->show(engine, shop);
            return;
        }
    if (!shop) return;
    auto& panel = parent.add_child<Title01>(engine);
    panel.player = player;
    panel.mode = 1;
}

Window& add_status_page(Window& parent, Engine& engine, int mode) {
    auto& page = parent.add_child<Title01>(engine);
    page.mode = mode;
    return page;
}

// The slot windows' +128: weapons need the species bit in SOUBI and the
// SKILL level, boards and accessories the player LEVEL.
static bool can_equip_device(Engine& engine, const GameSystem::PlayerSlot* p, int device, bool weapon) {
    const auto* d = p ? p->device(device) : nullptr;
    if (!d || (weapon ? d->type != 0 : d->type != 1 && d->type != 2)) return false;
    return meets_equipment_requirements(engine, *p, *d);
}

bool meets_equipment_requirements(Engine& engine, const GameSystem::PlayerSlot& p, const ItemDevice& d) {
    auto* db = engine.get<DatabaseManager>();
    if (!db || d.type < 0 || d.type > 2 || DeviceList::unknown(d)) return false;
    const char* table = device_table(d);
    // Every peer evaluates this for the actual wearer, including remote players.
    // Neither a character save nor the local view slot can grant permission.
    const auto& rules = engine.online();
    if (rules.enabled && rules.equip_any) {
        const auto* sys = engine.get<GameSystem>();
        for (std::size_t slot = 0; sys && slot < sys->players.size(); ++slot)
            if (&sys->players[slot] == &p && (rules.present & rules.equip_any & (1u << slot)))
                return db->number(table, d.record, d.type == 0 ? "SOUBI" : "LVPOINT").has_value();
    }
    if (d.type == 0) {
        const int species = playable_forms::weapon_row(p.stats.species);
        const std::uint32_t soubi = std::uint32_t(db->number(table, d.record, "SOUBI").value_or(0));
        const bool fits = species >= 0 && species < 32 && (soubi & (1u << species)) != 0;
        const int skill = db->number(table, d.record, "SKILL").value_or(0);
        const int level = skill >= 0 && skill < int(p.stats.skill.size()) ? p.stats.skill[std::size_t(skill)] : 0;
        return fits && level >= db->number(table, d.record, "SKILLPOINT").value_or(0);
    }
    return p.stats.level >= db->number(table, d.record, "LVPOINT").value_or(0);
}

// Chips stay in the folder while installed. Releasing them needs no free
// device slots, even when changing weapons with a full folder.
static void release_chips(GameSystem::PlayerSlot& p, std::vector<int>& pockets) {
    for (int& entry : pockets) {
        if (entry >= 0 && entry < int(p.devices.size())) p.devices[std::size_t(entry)].flag = false;
        entry = -1;
    }
}

// Select00 (80390730). Use the same four-line window as Select01 mode
// 61. TextCtlManager redirects the original labels to the matching lines
// on this layer, preserving the stage's own text and localization IDs.
struct Select00 : Select {
    void open(Engine& engine) override {
        open_model(engine, "i_stmenu01", 0, "SQ_4LINEOPEN", "SQ_CLOSE");
        for (const char* line : {"font000", "font001", "font002"}) remember("STWINFONT09", line);
        text_script(engine, "txt_status.lua", 15);
        text(engine, "STWINFONT09", "font003", "Options", "LEFT");
        cursor = "i_stcursor02";
        count = 4;
        position = {-83.0f, 172.0f, 0.0f};
        no_cancel = false;
    }
};

// The Device Folder, the bank and the Appraiser stand at `list`; the Weapon
// Slot's equip list (weapons are its only kind) at `sockets`, so the candidate
// takes the socket's place. A list for boards, accessories or chips has the
// weapons only as grey rows: no answer. The names stand from sub 1 on: sub 0
// still shows the page before, in sub 2 the parent works on the folder (Break,
// a deposit, the Appraiser), and B leaves the selection at -1 while the cursor
// closes.
std::optional<WeaponRow> DeviceList::weapon_row(const Engine& engine) const {
    if (state != 1) return std::nullopt;
    if (!kinds.empty() && std::find(kinds.begin(), kinds.end(), 0) == kinds.end()) return std::nullopt;
    const auto* devices = folder(engine);
    if (!devices) return std::nullopt;
    const auto place = kinds.size() == 1 ? WeaponRow::Place::sockets : WeaponRow::Place::list;
    return make_weapon_row(place, player, int(devices->size()), page, sub == 1 ? selection : -1,
                           [&](int i) { return &(*devices)[std::size_t(i)]; });
}

// ---------------------------------------------------------------------------
// beNDMWStatusCtrlBaseEquip (update 8037FF8C) and its PowerSocket / MainSlot /
// SubSlot windows (vtables 804EBE7C / 804EBDA8 / 804EBCD4): pick a slot, then
// change, remove or reorder its device or edit the chips in its pockets. Every
// change runs RECALCPLAYER; the stats preview the device under the cursor.
// ---------------------------------------------------------------------------
struct SlotWindow : Window {
    enum Kind { kPower, kMain, kSub } kind = kPower;
    int slot{};     // +84 _kindListPos
    int count = 1;  // +88 _kindListMax
    int pocket{};   // +92 _pocketPos
    // Port (the pause Device Folder's quick equip, add_quick_equip): the
    // folder device chosen in advance; -1 for every window of the original.
    int quick = -1;

    static constexpr const char* socket_lines[3] = {"font000", "font001", "font002"};
    static constexpr const char* pocket_lines[5] = {"font100", "font101", "font102", "font103", "font104"};

    std::vector<int>* slots(GameSystem::PlayerSlot& p) const {
        return kind == kPower ? &p.power_socket : kind == kMain ? &p.main_slot : &p.sub_slot;
    }
    std::vector<int>* pockets(GameSystem::PlayerSlot& p) const {
        return kind == kPower ? &p.power_pocket : kind == kMain ? &p.main_pocket : nullptr;
    }
    static int at(const std::vector<int>& list, int index) {
        return index >= 0 && index < int(list.size()) ? list[std::size_t(index)] : -1;
    }
    std::string column(Engine& engine, const ItemDevice& d, const char* name) const {
        auto* db = engine.get<DatabaseManager>();
        return db ? db->text(device_table(d), d.record, name) : std::string();
    }
    // The page previews the selected weapon. Only the hand can edit Mods.
    int pocket_count(GameSystem::PlayerSlot& p, int socket) const {
        const auto* d = p.device(at(*slots(p), kind == kPower ? socket : 0));
        return d && d->rank >= 1 && d->rank <= 5 ? int(d->rank) : 0;
    }
    static const char* pocket_sequence(int count) {
        static const char* sequences[6] = {"SQ_0LINEOPEN", "SQ_1LINEOPEN", "SQ_2LINEOPEN",
                                           "SQ_3LINEOPEN", "SQ_4LINEOPEN", "SQ_5LINEOPEN"};
        return sequences[count];
    }

    // 80381D20: put folder device into list[index]; the same device again
    // clears the entry, a device moves out of other entries of the list, a
    // chip replaces chips raising the same status.
    void equip_into(Engine& engine, std::vector<int>& list, int index, int device) {
        auto* p = player_slot(engine);
        if (!p) return;
        auto flag = [&](int d, bool on) {
            if (d >= 0 && d < int(p->devices.size())) p->devices[std::size_t(d)].flag = on;
        };
        const bool valid = index >= 0 && index < int(list.size());
        const int current = at(list, index);
        const int chosen = device >= 0 && device < int(p->devices.size()) ? device : -1;
        if (current == chosen) {
            if (valid) list[std::size_t(index)] = -1;
            flag(current, false);
            return;
        }
        if (current >= 0) {
            flag(current, false);
            list[std::size_t(index)] = -1;
        }
        if (chosen >= 0) {
            for (int& entry : list)
                if (entry == chosen) {
                    flag(entry, false);
                    entry = -1;
                }
            if (p->devices[std::size_t(chosen)].type == 3) {
                auto* db = engine.get<DatabaseManager>();
                if (const char* stat = db ? weapon_medals::stat_of(*db, p->devices[std::size_t(chosen)].record) : nullptr)
                    for (int& entry : list)
                        if (const auto* d = p->device(entry); d && db->number("abChip", d->record, stat).value_or(0) > 0) {
                            flag(entry, false);
                            entry = -1;
                        }
            }
            flag(chosen, true);
        }
        if (valid) list[std::size_t(index)] = chosen;
    }
    // 80382858: -1 previews list[index] emptied; otherwise the device under
    // the list cursor is equipped for the preview and the list restored.
    void preview(Engine& engine, std::vector<int>& list, int index, int arg) {
        auto* p = player_slot(engine);
        if (!p) return;
        if (arg == -1) {
            const bool valid = index >= 0 && index < int(list.size());
            const int saved = at(list, index);
            if (valid) list[std::size_t(index)] = -1;
            recalc(engine);
            subwnd(engine, "ONPREVIEW");
            if (valid) list[std::size_t(index)] = saved;
            recalc(engine);
            return;
        }
        if (selection == -1) return;
        auto* devices = find_child<DeviceList>();
        if (!devices || devices->state != 1 || devices->sub != 1) return;
        const int hovered = devices->hovered();
        if (hovered == -1 || (hovered == last && last != 999)) return;
        if (hovered >= int(p->devices.size())) return;
        const auto saved = list;
        const int line = devices->selection;
        bool ok = false;
        if (line >= 0 && line < int(devices->decide.size()) && devices->decide[std::size_t(line)])
            ok = p->devices[std::size_t(hovered)].type == 3 || can_equip(engine, hovered);
        const int other = &list == &p->power_socket ? swap_socket(*p, hovered) : -1;
        if (ok && other >= 0) {
            // Port (the pause menu's loadout): a weapon of another socket
            // previews the swap equip() makes, without changing any marks.
            if (allowed(engine, hovered)) {
                const auto chips = p->power_pocket;
                if (slot == 0 || other == 0) {
                    if (weapon_medals::enabled(engine) && !chips.empty())
                        p->power_pocket[0] = weapon_medals::first(engine, *p, slot == 0 ? other : slot);
                    else
                        std::fill(p->power_pocket.begin(), p->power_pocket.end(), -1);
                }
                list[std::size_t(other)] = at(list, slot);
                list[std::size_t(slot)] = hovered;
                recalc(engine);
                subwnd(engine, "ONPREVIEW");
                list = saved;
                p->power_pocket = chips;
                recalc(engine);
            } else {
                subwnd(engine, "OFPREVIEW");
            }
        } else if (ok) {
            preview_device(engine, list, index, hovered);
        } else {
            subwnd(engine, "OFPREVIEW");
        }
        last = hovered;
    }
    // The stats with device put into list[index], then the list restored.
    void preview_device(Engine& engine, std::vector<int>& list, int index, int device) {
        auto* p = player_slot(engine);
        if (!p) return;
        const auto saved = list;
        equip_into(engine, list, index, device);
        recalc(engine);
        subwnd(engine, "ONPREVIEW");
        for (int& entry : list) {
            if (auto* d = entry >= 0 && entry < int(p->devices.size()) ? &p->devices[std::size_t(entry)] : nullptr)
                d->flag = false;
            entry = -1;
        }
        for (std::size_t i = 0; i < list.size() && i < saved.size(); ++i) {
            list[i] = saved[i];
            if (saved[i] >= 0 && saved[i] < int(p->devices.size())) p->devices[std::size_t(saved[i])].flag = true;
        }
        recalc(engine);
    }
    // 80381A30: the i_stcursor04 marker of the chosen slot (-1 hides it).
    void marker(Engine& engine, int line) {
        if (line <= -1) {
            if (model_running(engine, "i_stcursor04", 0)) model(engine, "i_stcursor04", 0, "SQ_CLOSE");
            return;
        }
        char sequence[16];
        std::snprintf(sequence, sizeof sequence, "SQ_OPEN%02d", std::clamp(line, 0, 11));
        if (model_running(engine, "i_stcursor04", 0)) {
            model(engine, "i_stcursor04", 0, sequence);
        } else {
            Packet p;
            p.strings.emplace_back(sequence);
            p.vectors.push_back({-83.0f, 148.0f, 0.0f});
            engine.messenger().send(engine, "MODELCTRL", std::string("i_stcursor04"), 0, "GENERATE", p);
        }
    }
    // 80381BBC: the text lines of the page.
    void blank_lines(Engine& engine) {
        text(engine, "STWINFONT29", "font100", " ", "LEFT");
        text(engine, "STWINFONT10", "font000", " ", "LEFT");
        text(engine, "STWINFONT10", "font001", " ", "LEFT");
        for (const char* line : socket_lines) text(engine, "STWINFONT11", line, " ", "LEFT");
        for (const char* line : pocket_lines) text(engine, "STWINFONT11", line, " ", "LEFT");
        text(engine, "STWINFONT29", "font100", " ", "LEFT");
    }
    void add_select(Engine& engine) {
        auto& select = add_child<SelectE1>(engine);
        select.count = count;
        select.position = {-83.0f, 148.0f, 0.0f};
        select.initial = slot;
    }

    // +96 (80383700 / 80385588 / 80387084): the pocket lines.
    void show_pockets(Engine& engine, int socket, bool cursor = false) {
        auto* p = player_slot(engine);
        if (!p) return;
        if (kind == kSub) {
            static const char* rows[5] = {"font200", "font201", "font202", "font203", "font204"};
            for (int i = 0; i < 5; ++i) {
                switch_line(engine, "STWINFONT11", pocket_lines[i], false);
                switch_line(engine, "STWINFONT11", rows[i], false);
            }
            return;
        }
        // Model sequences and line switches participate in lockstep. Keep
        // the 0.5.0 frame in a shared stage and only change its text.
        const bool local = weapon_medals::private_menu(engine);
        const int frame_count = pocket_count(*p, local ? socket : 0);
        const int open = std::min(frame_count, pocket_count(*p, socket));
        if (local || !cursor) model(engine, "i_stpocket", 0, pocket_sequence(frame_count));
        const auto& list = *pockets(*p);
        for (int i = 0; i < 5 && i < int(list.size()); ++i) {
            const int chip = i == 0 && open && kind == kPower ? weapon_medals::first(engine, *p, socket) : at(list, i);
            const auto* d = i < open ? p->device(chip) : nullptr;
            if (d) textset(engine, "STWINFONT11", pocket_lines[i], column(engine, *d, "NAME"));
            else if (!local && p->device(list[i])) textset(engine, "STWINFONT11", pocket_lines[i], " ");
            if (local || !cursor)
                switch_line(engine, "STWINFONT11", pocket_lines[i], local ? d != nullptr : p->device(list[i]) != nullptr);
        }
    }
    // +100 (80382DC0 / 80384CA8 / 80386BDC): the frame opens, or everything
    // of the page closes.
    void frame(Engine& engine, bool open) {
        if (!open) {
            close_models(engine);
            models.clear();
            clear_lines(engine);
            return;
        }
        open_model(engine, "i_stsoubi", 0, kind == kPower ? "SQ_POWEROPEN" : kind == kMain ? "SQ_MAINOPEN" : "SQ_SUBOPEN",
                   "SQ_CLOSE");
        if (kind != kSub)
            if (auto* p = player_slot(engine))
                open_model(engine, "i_stpocket", 0,
                           pocket_sequence(pocket_count(*p, weapon_medals::private_menu(engine) ? slot : 0)), "SQ_CLOSE");
    }
    // +104 (803832D4 / 803851BC / 80386D7C): headers and slot names.
    void refresh(Engine& engine) {
        auto* p = player_slot(engine);
        if (!p) return;
        text_script(engine, "txt_status.lua", kind == kPower ? 136 : 137);
        text_script(engine, "txt_status.lua", kind == kPower ? 38 : kind == kMain ? 40 : 42);
        const auto& list = *slots(*p);
        for (std::size_t i = 0; i < list.size() && i < 3; ++i) {
            const auto* d = p->device(list[i]);
            if (d) {
                textset(engine, "STWINFONT11", socket_lines[i], column(engine, *d, "NAME"));
                const Vec3f rgb = device_color(*d);
                textctl(engine, "STWINFONT11", socket_lines[i], "COLOR", &rgb);
            }
            switch_line(engine, "STWINFONT11", socket_lines[i], d != nullptr);
        }
        show_pockets(engine, slot);
        if (sub == 3) describe(engine);
    }
    // +108: to the action menu; socket slots 1 and 2 have no pockets.
    void chose_slot() {
        set_sub(1);
        if (kind == kPower && (selection == 1 || selection == 2)) last = 1;
    }
    // +112: the description of the slot under the cursor.
    void describe(Engine& engine) {
        auto* p = player_slot(engine);
        const auto* d = p && selection != -1 ? p->device(at(*slots(*p), selection)) : nullptr;
        if (d) {
            std::string txt = column(engine, *d, "TXT");
            if (kind != kSub) txt += char('0' + d->rank);
            textset(engine, "STWINFONT29", "font000", txt);
        }
        switch_line(engine, "STWINFONT29", "font000", d != nullptr);
    }
    // The Digi-Lab's equipment page (CtrlEquip mode 1); the pause menu's is 0.
    bool lab() const { return parent && parent->mode == 1; }
    // Port (the pause menu's loadout, docs/ROUND_PAUSE_LOADOUT_NOTES.md): the
    // pause menu's Power Socket equips from the Device Folder like the
    // Digi-Lab, and a weapon of another socket swaps with the edited one.
    bool swaps() const { return kind == kPower && !lab(); }
    // The other socket that holds device (-1: none, or no swaps).
    int swap_socket(const GameSystem::PlayerSlot& p, int device) const {
        if (!swaps() || device < 0 || slot < 0 || slot >= int(p.power_socket.size())) return -1;
        for (int i = 0; i < int(p.power_socket.size()) && i < 3; ++i)
            if (i != slot && p.power_socket[std::size_t(i)] == device) return i;
        return -1;
    }
    // The other sockets' weapons the list offers: not the socket-1 weapon
    // while the edited socket is empty (socket 1 never becomes empty).
    std::vector<int> swap_candidates(const GameSystem::PlayerSlot& p) const {
        std::vector<int> out;
        if (!swaps()) return out;
        const bool empty = at(p.power_socket, slot) < 0;
        for (int i = 0; i < int(p.power_socket.size()) && i < 3; ++i) {
            const int device = p.power_socket[std::size_t(i)];
            if (i != slot && device >= 0 && !(i == 0 && empty)) out.push_back(device);
        }
        return out;
    }
    // can_equip, and after a swap the weapon in socket 1 must be usable too
    // (the lab's rule for every weapon it puts into a socket).
    bool allowed(Engine& engine, int device) {
        if (!can_equip(engine, device)) return false;
        auto* p = player_slot(engine);
        if (p && swap_socket(*p, device) == 0) {
            const int mine = at(p->power_socket, slot);
            return mine >= 0 && can_equip(engine, mine);
        }
        return true;
    }
    // The MODEL of the weapon in socket 1.
    std::string hand_model(Engine& engine) {
        auto* p = player_slot(engine);
        auto* db = engine.get<DatabaseManager>();
        const auto* d = p ? p->device(at(p->power_socket, 0)) : nullptr;
        return d && db ? db->text("weapon", d->record, "MODEL") : std::string();
    }
    // Port (the pause menu's loadout): a stage loads the three socketed
    // weapons' packages (boot.lua SYSgetWeaponName) and the Digi-Lab reloads
    // the stage after a change, so its leave without a change relies on all
    // three being loaded. Here every socket weapon without its package gets
    // it now (journaled online like every load_common_now), and a new weapon
    // in hand is hung on the model with its sequence labels, the moveset (a
    // direct start's GENERATE, model_ctrl.cpp). The original never sends
    // PLAYERARMS here: a port-only send. (load_hand_weapons, weapon_fusion.cpp:
    // a fusion of an equipped weapon does the same.)
    void commit_weapons(Engine& engine, const std::string& before) { load_hand_weapons(engine, player, before); }
    // Port (the quick equip): the stats with the chosen device in the first
    // socket or slot (as the Device Folder lists preview a folder device),
    // shown while the socket or slot cursor runs.
    void preview_quick(Engine& engine) {
        if (auto* p = player_slot(engine)) preview_device(engine, *slots(*p), 0, quick);
    }
    // Port (the quick equip): A on a socket or slot puts the chosen device
    // there with the Equipment page's rules (change_step 9: the chips of a
    // new first device come off, a weapon's package loads, a new weapon in
    // hand is hung on the model), then the window closes: back to the list.
    void quick_equip(Engine& engine) {
        subwnd(engine, "OFPREVIEW");
        if (allowed(engine, quick)) {
            const std::string before = swaps() ? hand_model(engine) : std::string();
            selection = quick;
            equip(engine);
            recalc(engine);
            subwnd(engine, "UPDATE");
            if (swaps()) commit_weapons(engine, before);
        }
        next_state(2);
    }
    // +116: change / chips / remove. (Port: the pause menu's Power Socket has
    // the Digi-Lab's menu, call 46 "Equip Weapon Unit." / "Edit Slot" /
    // "Remove Equipment"; the original's pause menu ran call 124 "Exchange
    // Weapon Unit." / "Edit Slot" and a reorder cursor (its preview 803816B0),
    // which the swap in the Device Folder list replaces.)
    void open_actions(Engine& engine) {
        auto* p = player_slot(engine);
        if (!p) return;
        auto& menu = add_child<SelectE0>(engine);
        menu.mode = kind == kPower ? 46 : 120;
        menu.count = 3;
        const auto& list = *slots(*p);
        const auto* first = p->device(at(list, 0));
        const bool chips = kind != kSub && last == 0 && first && first->rank > 0;
        const bool occupied = at(list, slot) >= 0;
        menu.enabled = {1, std::uint8_t(chips ? 1 : 0)};
        menu.enabled.push_back(occupied && (kind != kPower || slot != 0) ? 1 : 0);
        for (std::size_t i = 0; i < menu.enabled.size(); ++i)
            textctl(engine, "STWINFONT29", socket_lines[i], menu.enabled[i] ? "DEFAULTCOLOR" : "CANCELCOLOR");
    }
    // +120: the chosen action.
    void action(Engine& engine) {
        if (selection == 1) {
            set_sub(2);
        } else if (selection == 0) {
            set_sub(4);
        } else if (selection == 2) {
            selection = -1;
            equip(engine);
            selection = slot;
            refresh(engine);
            recalc(engine);
            subwnd(engine, "UPDATE");
            next_state(0);
            set_sub(1);
        }
    }
    // +124: the device list of the slot's kind.
    void open_list(Engine& engine) {
        auto& list = add_child<DeviceList>(engine);
        list.remember("STWINFONT29", "font100");
        list.text_script(engine, "txt_status.lua", 139);
        list.kinds = {kind == kPower ? 0 : kind == kMain ? 1 : 2};
        list.equip_disable = true;
        list.unknown_disable = true;
        list.auto_close = false;
        if (auto* p = player_slot(engine)) list.equipped_enable = swap_candidates(*p);
    }
    // +128 (can_equip_device): the Power Socket's weapons by form and skill,
    // the slots' boards and accessories by the level.
    bool can_equip(Engine& engine, int device) { return can_equip_device(engine, player_slot(engine), device, kind == kPower); }
    // +132: selection into the chosen slot; a new first device drops the chips.
    // (Port: in the pause menu a weapon of another socket swaps with the
    // chosen slot's, both stay equipped.)
    void equip(Engine& engine) {
        auto* p = player_slot(engine);
        if (!p) return;
        auto& list = p->power_socket;
        const std::array<int, 3> before{at(list, 0), at(list, 1), at(list, 2)};
        if (const int other = swap_socket(*p, selection); other >= 0) {
            list[std::size_t(other)] = at(list, slot);
            list[std::size_t(slot)] = selection;
            if (weapon_medals::enabled(engine)) weapon_medals::changed(engine, *p, before);
            else if (slot == 0 || other == 0) clear_pockets(engine);
            return;
        }
        equip_into(engine, *slots(*p), slot, selection);
        if (kind != kSub && slot == 0) clear_pockets(engine);
        if (kind == kPower) weapon_medals::changed(engine, *p, before);
        // (The lab's "equipped" mark; StatusCtrl00 would not read it.)
        if (kind == kPower && lab() && parent->parent) parent->parent->selection = 100;
    }
    // +136: stats preview of the slot (the socket previews the weapon in use).
    void preview_slot(Engine& engine, int arg) {
        auto* p = player_slot(engine);
        if (!p) return;
        auto& list = *slots(*p);
        if (kind == kPower) {
            if (arg != -1) preview(engine, list, 0, arg);
        } else if (kind == kMain && arg == -1) {
            auto& chips = *pockets(*p);
            const auto saved = chips;
            std::fill(chips.begin(), chips.end(), -1);
            preview(engine, list, slot, -1);
            chips = saved;
        } else {
            preview(engine, list, slot, arg);
        }
    }
    // +140: the pocket cursor, one line per rank.
    void open_pockets(Engine& engine) {
        auto* p = player_slot(engine);
        if (!p) return;
        auto& select = add_child<SelectE1>(engine);
        select.remember("STWINFONT29", "font100");
        select.text_script(engine, "txt_status.lua", 138);
        const auto* d = p->device(at(*slots(*p), slot));
        select.count = d ? d->rank : 1;
        select.position = {-83.0f, 55.0f, 0.0f};
        select.initial = pocket;
    }
    // +144: the description of the chip under the cursor.
    void describe_pocket(Engine& engine) {
        auto* p = player_slot(engine);
        const auto* d = p && selection != -1 && pockets(*p) ? p->device(at(*pockets(*p), selection)) : nullptr;
        if (d) textset(engine, "STWINFONT29", "font000", column(engine, *d, "TXT"));
        switch_line(engine, "STWINFONT29", "font000", d != nullptr);
    }
    // +148: change / remove a chip.
    void open_pocket_actions(Engine& engine) {
        auto* p = player_slot(engine);
        if (!p || !pockets(*p)) return;
        auto& menu = add_child<SelectE0>(engine);
        menu.count = 2;
        menu.text(engine, "STWINFONT29", "font000", " ", "LEFT");
        menu.text(engine, "STWINFONT29", "font001", " ", "LEFT");
        const bool occupied = at(*pockets(*p), pocket) >= 0;
        menu.enabled = {1, std::uint8_t(occupied ? 1 : 0)};
        if (!occupied) textctl(engine, "STWINFONT29", "font001", "CANCELCOLOR");
    }
    // +152: the chip list (red chips for weapons, blue ones for boards).
    void open_chip_list(Engine& engine) {
        auto& list = add_child<DeviceList>(engine);
        list.kinds = {3};
        list.ab_type = kind == kPower ? 0 : 1;
        list.equip_disable = true;
        list.unknown_disable = true;
    }
    // +156 / +160 / +164: the pocket counterparts.
    void equip_pocket(Engine& engine) {
        auto* p = player_slot(engine);
        if (!p || !pockets(*p)) return;
        // Only a committed edit takes the chip out of a reserve weapon.
        // The preview also calls equip_into, but must keep every mark.
        if (p->device(selection) && weapon_medals::waiting(engine, *p->device(selection)))
            p->devices[std::size_t(selection)].rank = 0;
        equip_into(engine, *pockets(*p), pocket, selection);
    }
    void clear_pockets(Engine& engine) {
        auto* p = player_slot(engine);
        if (p && pockets(*p)) release_chips(*p, *pockets(*p));
    }
    void preview_pocket(Engine& engine, int arg) {
        auto* p = player_slot(engine);
        if (p && pockets(*p)) preview(engine, *pockets(*p), pocket, arg);
    }

    // The Weapon Slot's sockets (the Armor and the Sub Slot show no weapon).
    // `selection` is a socket only under the slot cursor, sub 0; later the
    // menus and lists write their own answers there, so those steps read
    // `slot`. State 0 with sub 1 is the way back to the slot cursor, the names
    // already stand. From step 6 of sub 2 the chip list covers the page. In
    // sub 4 the equip list answers, and the panel stands still while that list
    // opens and closes.
    std::optional<WeaponRow> weapon_row(const Engine& engine) const override {
        if (state >= 2 || kind != kPower || (sub == 2 && step >= 6)) return std::nullopt;
        int line = slot;
        if (sub == 0) {
            line = state == 1 && step > 0 ? selection : -1;
        } else if (sub == 4) {
            const auto* list = find_child<DeviceList>();
            if (list && list->state == 1) return list->weapon_row(engine);
            line = -1;
        }
        const auto* p = player_slot(engine);
        if (!p) return std::nullopt;
        constexpr int sockets = 3;
        auto row = make_weapon_row(WeaponRow::Place::sockets, player, sockets, 0, line,
                                   [&](int i) { return p->device(at(p->power_socket, i)); });
        // (Three empty sockets are still the weapons' page: the empty frame.)
        if (!row) row = WeaponRow{WeaponRow::Place::sockets, player, line >= 0 && line < sockets};
        return row;
    }

    void update(Engine& engine) override {
        if (close_states(engine)) return;
        auto* p = player_slot(engine);
        if (!p) {
            next_state(2);
            return;
        }
        if (state == 0) {
            if (sub) {
                marker(engine, -1);
            } else {
                frame(engine, true);
                blank_lines(engine);
            }
            add_select(engine);
            mark();
            next_state(1);
            return;
        }
        switch (sub) {
        case 0: { // the slot cursor
            const bool fresh = step == 0;
            if (fresh) {
                refresh(engine);
                if (quick >= 0) preview_quick(engine);
                set_step(1);
            }
            if (step == 1) {
                describe(engine);
                // set_step resets last to zero, which is itself a valid weapon.
                if (kind == kPower && selection >= 0 && (!fresh || selection != slot)) show_pockets(engine, selection, true);
                set_step(2);
                last = selection;
            }
            if (!child_done()) {
                if (selection != -1 && last != selection) set_step(1);
            } else if (selection == -1) {
                if (quick >= 0) subwnd(engine, "OFPREVIEW");
                next_state(2);
            } else if (quick >= 0) {
                slot = selection;
                quick_equip(engine);
            } else {
                chose_slot();
                slot = selection;
                marker(engine, selection);
            }
            break;
        }
        case 1: // the action menu
            if (step == 0) {
                open_actions(engine);
                mark();
                set_step(1);
            }
            if (!child_done()) {
                if (selection != -1 && last != selection) {
                    if (selection == 2) preview_slot(engine, -1);
                    else subwnd(engine, "OFPREVIEW");
                    last = selection;
                }
            } else {
                subwnd(engine, "OFPREVIEW");
                for (const char* line : socket_lines) textctl(engine, "STWINFONT29", line, "DEFAULTCOLOR");
                if (selection == -1) {
                    next_state(0);
                    set_sub(1);
                } else {
                    action(engine);
                }
            }
            break;
        case 2: // the chip pockets
            pockets_step(engine);
            break;
        // (3: the pause menu's socket reorder, preview 803816B0; the port's
        // pause menu swaps in the Device Folder list instead, change_step.)
        case 4: // change the device
            change_step(engine);
            break;
        }
    }
    void pockets_step(Engine& engine) {
        switch (step) {
        case 0:
            open_pockets(engine);
            mark();
            set_step(1);
            break;
        case 1:
            describe_pocket(engine);
            set_step(2);
            last = selection;
            [[fallthrough]];
        case 2:
            if (!child_done()) {
                if (selection != -1 && selection != last) set_step(1);
            } else if (selection == -1) {
                pocket = 0;
                next_state(0);
                set_sub(1);
            } else {
                pocket = selection;
                set_step(3);
            }
            break;
        case 3:
            open_pocket_actions(engine);
            mark();
            set_step(4);
            break;
        case 4:
            text_script(engine, "txt_status.lua", 127);
            set_step(5);
            last = 999;
            break;
        case 5:
            if (!child_done()) {
                if (selection != -1 && last != selection) {
                    if (selection == 1) preview_pocket(engine, -1);
                    else subwnd(engine, "OFPREVIEW");
                    last = selection;
                }
                break;
            }
            subwnd(engine, "OFPREVIEW");
            textctl(engine, "STWINFONT29", "font001", "DEFAULTCOLOR");
            if (selection == 1) {
                selection = -1;
                equip_pocket(engine);
                selection = pocket;
                refresh(engine);
                recalc(engine);
                subwnd(engine, "UPDATE");
            } else if (selection == 0) {
                set_step(6);
                frame(engine, false);
                marker(engine, -1);
                break;
            }
            set_sub(2);
            break;
        case 6:
            open_chip_list(engine);
            mark();
            set_step(7);
            last = 999;
            [[fallthrough]];
        case 7:
            if (!child_done()) {
                preview_pocket(engine, 0);
                break;
            }
            subwnd(engine, "OFPREVIEW");
            if (selection != -1) {
                equip_pocket(engine);
                recalc(engine);
                subwnd(engine, "UPDATE");
            }
            frame(engine, true);
            blank_lines(engine);
            set_step(8);
            break;
        case 8:
            refresh(engine);
            marker(engine, slot);
            set_sub(2);
            break;
        }
    }
    // (The reorder of the original's pause menu, its preview 803816B0 and
    // its PLAYERARMS send are gone: see open_actions.)
    void change_step(Engine& engine) {
        switch (step) {
        case 0:
            frame(engine, false);
            marker(engine, -1);
            open_list(engine);
            mark();
            set_step(1);
            last = 999;
            [[fallthrough]];
        case 1: {
            auto* list = find_child<DeviceList>();
            if (!list) {
                set_step(10);
                break;
            }
            if (selection == -1) {
                subwnd(engine, "OFPREVIEW");
                list->next_state(2);
                set_step(10);
            } else if (list->state == 1 && list->sub == 2) {
                subwnd(engine, "OFPREVIEW");
                if (allowed(engine, selection)) {
                    set_step(9);
                    list->next_state(2);
                } else {
                    set_step(12);
                }
            } else {
                preview_slot(engine, 0);
            }
            break;
        }
        case 9: {
            const std::string before = swaps() ? hand_model(engine) : std::string();
            equip(engine);
            recalc(engine);
            subwnd(engine, "UPDATE");
            if (swaps()) commit_weapons(engine, before);
            set_step(10);
            break;
        }
        case 10:
            if (child_done()) {
                frame(engine, true);
                blank_lines(engine);
                set_step(11);
            }
            break;
        case 11:
            refresh(engine);
            next_state(0);
            set_sub(1);
            break;
        case 12: {
            // "Cannot equip" until A; then the list gets its cursor back.
            add_child<ShopSelect00>(engine);
            text_script(engine, "txt_status.lua", 130);
            mark();
            const int chosen = selection;
            set_step(13);
            last = chosen;
            break;
        }
        case 13:
            if (!child_done()) break;
            switch_line(engine, "STWINFONT29", "font000", false);
            if (auto* list = find_child<DeviceList>()) {
                selection = last;
                mark();
                list->step = 1;
                list->last = 0;
                set_step(1);
            }
            break;
        }
    }
};

// beNDMWStatusCtrlEquip (8037F7CC): the title, the slot menu with its
// descriptions and one slot window at a time.
struct CtrlEquip : Window {
    int last_menu{}; // +84
    void update(Engine& engine) override {
        if (close_states(engine)) return;
        if (state == 0) {
            if (mode == 1) add_child<Title02>(engine);
            else add_child<Title04>(engine).mode = 30;
            last_menu = 0;
            next_state(1);
            return;
        }
        if (sub == 0) {
            if (step == 0) {
                if (mode == 1 ? model_in(engine, "i_messwn", 0, "SQ_STOPEN") : model_in(engine, "i_sttitle", 0, "SQ_OPEN"))
                    return;
                auto& menu = add_child<Select01>(engine);
                menu.mode = 31;
                menu.initial = last_menu;
                menu.text(engine, "STWINFONT29", "font000", " ", "LEFT");
                mark();
                set_step(1);
            }
            if (step == 1) {
                if (selection != -1) text_script(engine, "txt_status.lua", selection + 35);
                set_step(2);
                last = selection;
            }
            if (!child_done()) {
                if (selection != -1 && last != selection) set_step(1);
                return;
            }
            if (selection != -1) last_menu = selection;
            if (selection >= 0 && selection <= 2) set_sub(selection + 1);
            else next_state(2);
            return;
        }
        if (step == 0) {
            auto& window = add_child<SlotWindow>(engine);
            window.kind = sub == 1 ? SlotWindow::kPower : sub == 2 ? SlotWindow::kMain : SlotWindow::kSub;
            if (sub == 1) window.count = 3;
            mark();
            set_step(1);
        }
        if (child_done()) {
            selection = last_menu;
            set_sub(0);
        }
    }
};

// STATUS > Options. Like the Device Folder this page shares the status
// panel and message window. Only stable keys enter TEXTCTL. Their displayed
// values belong to the host and never choose a page, a row or a result.
struct OptionsWindow : Window {
    static constexpr const char* list = "STWINFONT14";
    static constexpr const char* message = "STWINFONT29";

    void open(Engine& engine, int pages) {
        open_model(engine, "i_sttitle", 0, "SQ_OPEN", "SQ_CLOSE");
        open_model(engine, "i_stfolder", 0, "SQ_AWINONOPEN", "SQ_CLOSE");
        open_model(engine, "i_stcursorleft", 0, "SQ_HIDE", "SQ_CLOSE", {-146.0f, 25.0f, 0.0f});
        open_model(engine, "i_stcursorright", 0, pages > 1 ? "SQ_SELECT" : "SQ_HIDE", "SQ_CLOSE", {85.0f, 25.0f, 0.0f});
        text(engine, "STWINFONT12", "font000", "Options", "LEFT");
        text(engine, "STWINFONT13", "font000", " ", "LEFT");
        for (const char* at : DeviceList::lines) text(engine, list, at, " ", "LEFT");
        text(engine, "STWINFONT23", "font000", " ", "RIGHT");
        text(engine, "STWINFONT23", "font001", std::to_string(pages), "RIGHT");
        text(engine, message, "font000", " ", "LEFT");
        text(engine, message, "font001", "Left and right: Page", "LEFT");
        text(engine, message, "font002", u"≪ Next   ≒ Previous   ≫ Back", "LEFT");
    }

    // sub is the page. A new page starts at its first row. A on an option
    // returns to that option, with the same page and the same controls.
    void draw(Engine& engine, const game_options::Page& page) {
        textset(engine, "STWINFONT13", "font000", page.title);
        textset(engine, "STWINFONT23", "font000", std::to_string(sub + 1));
        for (std::size_t i = 0; i < std::size(DeviceList::lines); ++i) {
            const char* at = DeviceList::lines[i];
            if (i < page.rows.size()) {
                textset(engine, list, at, game_options::token(page.rows[i].key));
                textctl(engine, list, at, "DEFAULTCOLOR");
            }
            switch_line(engine, list, at, i < page.rows.size());
        }
        textset(engine, message, "font000", page.rows[std::size_t(selection)].hint);
        last = selection;
    }

    void update(Engine& engine) override {
        if (state == 2) {
            // A defeat or a forced departure closes the parent first.
            if (const auto* cursor = find_child<SelectE1>()) {
                Packet remove;
                engine.messenger().send(engine, "SELECTCTRL", cursor->cursor, player, "REMOVE", remove);
            }
        }
        if (close_states(engine)) return;
        const auto pages = game_options::pages(engine.online().enabled);
        if (sub < 0 || sub >= int(pages.size())) { next_state(2); return; }
        if (state == 0) {
            open(engine, int(pages.size()));
            next_state(1);
        }
        const auto& page = pages[std::size_t(sub)];
        if (page.rows.empty() || page.rows.size() > std::size(DeviceList::lines)) { next_state(2); return; }
        if (step == 0) {
            selection = std::clamp(selection, 0, int(page.rows.size()) - 1);
            auto& cursor = add_child<SelectE1>(engine);
            cursor.position = {-121.0f, 128.0f, 0.0f};
            cursor.count = int(page.rows.size());
            cursor.initial = selection;
            mark();
            set_step(1);
            draw(engine, page);
            return;
        }
        if (child_done()) {
            if (selection < 0 || selection >= int(page.rows.size())) {
                next_state(2);
            } else {
                const auto key = page.rows[std::size_t(selection)].key;
                engine.port_event({PortEvent::Kind::option_changed, player, int(key), 1, {}});
                set_step(0);
            }
            return;
        }
        auto* cursor = find_child<SelectE1>();
        if (!cursor || selection < 0 || selection >= int(page.rows.size())) return;
        if (last != selection) {
            textset(engine, message, "font000", page.rows[std::size_t(selection)].hint);
            last = selection;
        }
        Packet idle;
        engine.messenger().send(engine, "SELECTCTRL", cursor->cursor, player, "ISFO2TOP", idle);
        if (idle.bools.empty() || idle.bools[0]) return;
        const auto& pad = engine.pads()[std::size_t(engine.pad_reader_slot(player, player))];
        if (pad.buttons.trigger == pad_button::x && pad.buttons.held == pad_button::x) {
            // Previous value without having to wrap a slider through zero.
            const auto key = page.rows[std::size_t(selection)].key;
            engine.port_event({PortEvent::Kind::option_changed, player, int(key), -1, {}});
            return;
        }
        if (turn_list_page(engine, sub, int(pages.size()), false) || turn_list_page(engine, sub, int(pages.size()), true)) {
            const auto& next = pages[std::size_t(sub)];
            if (next.rows.empty() || next.rows.size() > std::size(DeviceList::lines)) { next_state(2); return; }
            selection = 0;
            cursor->count = int(next.rows.size());
            cursor->next_state(4);
            draw(engine, next);
        }
    }
};

// beNDMWStatusCtrl00 (8037E9F8): the STATUS program.
struct StatusCtrl00 : Window {
    int last_menu{}; // +84
    void update(Engine& engine) override {
        if (close_states(engine)) return;
        if (state == 0) {
            if (sub == 0) {
                add_child<Title00>(engine);
                ++sub;
            } else if (sub == 1) {
                if (model_in(engine, "i_stback", 0, "SQ_OPEN")) return;
                layers(engine, false);
                add_child<Title01>(engine).mode = mode;
                add_child<Title02>(engine);
                add_child<Title03>(engine);
                last_menu = 0;
                ++sub;
            } else if (!model_in(engine, "i_messwn", 0, "SQ_STOPEN")) {
                next_state(1);
            }
            return;
        }
        switch (sub) {
        case 0:
            if (step == 0) {
                auto& select = add_child<Select00>(engine);
                select.initial = last_menu;
                child_mark = children.size();
                step = 2;
            } else if (children.size() != child_mark) {
                if (selection != -1) last_menu = selection;
                sub = selection == 3 ? 5 : selection >= 0 && selection < 3 ? selection + 1 : 4;
                step = 0;
            }
            break;
        case 1:
            if (step == 0) {
                add_child<CtrlEquip>(engine);
                mark();
                ++step;
            } else if (child_done()) {
                sub = step = 0;
            }
            break;
        case 2:
            if (step == 0) {
                add_folder_page(*this, engine);
                mark();
                ++step;
            } else if (child_done()) {
                sub = step = 0;
            }
            break;
        case 3:
            if (step == 0) {
                add_skill_page(*this, engine);
                mark();
                ++step;
            } else if (child_done()) {
                sub = step = 0;
            }
            break;
        case 5:
            if (step == 0) {
                add_child<OptionsWindow>(engine);
                mark();
                ++step;
            } else if (child_done()) {
                sub = step = 0;
            }
            break;
        case 4:
            if (step == 0) {
                for (std::size_t i = 1; i < children.size(); ++i)
                    if (children[i]->state < 2) children[i]->next_state(2);
                ++step;
            } else if (!model_running(engine, "i_messwn", 0)) {
                layers(engine, true);
                next_state(2);
            }
            break;
        }
    }
};

Window& add_equip_page(Window& parent, Engine& engine, int mode) {
    auto& page = parent.add_child<CtrlEquip>(engine);
    page.mode = mode;
    return page;
}

bool device_usable(Engine& engine, int player, int device) {
    auto* sys = engine.get<GameSystem>();
    const auto* p = sys ? &sys->players[std::size_t(std::clamp(player, 0, 3))] : nullptr;
    const auto* d = p ? p->device(device) : nullptr;
    return d && d->type >= 0 && d->type <= 2 && can_equip_device(engine, p, device, d->type == 0);
}

Window& add_quick_equip(Window& parent, Engine& engine, int device) {
    auto& window = parent.add_child<SlotWindow>(engine);
    const auto* p = window.player_slot(engine);
    const auto* d = p ? p->device(device) : nullptr;
    const int type = d ? d->type : 0;
    window.kind = type == 1 ? SlotWindow::kMain : type == 2 ? SlotWindow::kSub : SlotWindow::kPower;
    if (window.kind == SlotWindow::kPower) window.count = 3; // (CtrlEquip's sockets)
    window.quick = device;
    return window;
}
} // namespace subwnd

// ===========================================================================
// SUBWND manager (beNDMWStatus, vtable 804E80EC)
// ===========================================================================
SubWindowManager::SubWindowManager() : Manager("beNDMWStatus") {}
SubWindowManager::~SubWindowManager() = default;

void SubWindowManager::add_info(Engine& engine, const ObjectView& info) {
    std::int32_t index = 0;
    for (const auto& record : info.list(6)) {
        auto ram = std::make_unique<Ram>();
        ram->manager = this;
        ram->info = info;
        ram->ram = record;
        ram->info_name = std::string(info.str(2));
        ram->index = index++;
        ram->active = true;
        engine.messenger().add_row("SUBWND", std::nullopt, ram->index, ram.get());
        rams_.push_back(std::move(ram));
    }
}

SubWindowManager::Stock* SubWindowManager::shop_stock(int program) {
    return program >= 6 && program <= 9 ? &stocks_[std::size_t(program - 6)] : nullptr;
}

void SubWindowManager::fill_stocks(Engine& engine) {
    auto* sys = engine.get<GameSystem>();
    auto* db = engine.get<DatabaseManager>();
    if (!sys || !db) return;
    int joined = 0;
    for (auto& p : sys->players) {
        if (!p.joined) continue;
        ++joined;
        p.bits = std::min(p.bits, 9999999);
        p.xdata = std::min(p.xdata, 9999);
    }
    const auto& first = sys->players[0];
    const int level = first.stats.level;
    // The level row: one step past each of these levels.
    static const int steps[] = {9,  16, 21, 26, 31,  36,  41,  46,  51,  60,  67,  72,  77,  82,  87,
                                92, 97, 102, 107, 112, 117, 127, 137, 147, 157, 167, 177, 187, 197};
    auto row_of = [&](int last) {
        int row = 0;
        while (row < last && level > steps[row]) ++row;
        return row;
    };
    auto column = [](int i, const char* suffix = "") {
        return std::string{char('0' + i / 10), char('0' + i % 10)} + suffix;
    };
    // 80351BB8 reads the GETDATABASE answer with 8031F608, which gives 0 for
    // a column the object lacks (8031F6B0) and -1 only where -1 is stored (an
    // empty line). Without the table (stagml11 has no shop tables) the answer
    // object has none of these columns, so every line is record 0. A row past
    // the table (the original reads past its data) stays an empty line.
    auto cell = [&](const char* table, int row, const std::string& name) {
        if (const auto value = db->number(table, row, name)) return *value;
        return db->has_column(table, name) ? -1 : 0;
    };
    if (main_.program == 6 && stocks_[0].empty()) {
        // Weapons: a species offset alone, 150 for a party.
        int offset = 0;
        if (joined <= 1) {
            switch (playable_forms::weapon_row(first.stats.species)) {
            case 1: case 4: case 12: offset = 25; break;
            case 2: case 7: case 14: offset = 50; break;
            case 3: case 9: offset = 75; break;
            case 6: case 10: offset = 100; break;
            case 8: case 11: case 13: offset = 125; break;
            default: offset = 0; break;
            }
        } else {
            offset = 150;
        }
        const int row = offset + row_of(24);
        for (int i = 0; i < 36; ++i) {
            const int record = cell("shopWeapon", row, column(i));
            if (record == -1) stocks_[0].emplace_back();
            else stocks_[0].push_back(roll_item_device(3, record, level));
        }
        // Keep every original offer. Select up to three more from the other
        // forms' rows of this same shop level, without touching combat RNG.
        const auto& run = engine.cheats().randomizer;
        if ((run.options & randomizer::option::shop) && db->has_column("shopWeapon", "00")) {
            std::vector<int> pool;
            for (int form = 0; form < 7; ++form)
                for (int i = 0; i < 36; ++i) {
                    const int record = cell("shopWeapon", form * 25 + row_of(24), column(i));
                    if (record < 0 || record == 276 || record >= db->rows("weapon")) continue;
                    if (std::any_of(stocks_[0].begin(), stocks_[0].end(), [&](const auto& d) { return d && d->record == record; })) continue;
                    if (std::find(pool.begin(), pool.end(), record) == pool.end()) pool.push_back(record);
                }
            auto state = randomizer::draw(run.seed, "shop weapons", row);
            for (int i = 0; i < 3 && !pool.empty(); ++i) {
                const auto pick = std::size_t(randomizer::splitmix64(state) % pool.size());
                const ItemDevice offer{0, pool[pick]};
                pool[pick] = pool.back();
                pool.pop_back();
                const auto empty = std::find(stocks_[0].begin(), stocks_[0].end(), std::nullopt);
                if (empty == stocks_[0].end()) stocks_[0].push_back(offer);
                else *empty = offer;
            }
        }
    } else if (main_.program == 7 && stocks_[1].empty()) {
        // Boards on lines 0..11, accessories on 12..35.
        const int row = row_of(29);
        for (int i = 0; i < 36; ++i) {
            const int record = cell("shopArmor", row, column(i));
            if (record == -1) stocks_[1].emplace_back();
            else stocks_[1].push_back(roll_item_device(i < 12 ? 4 : 5, record, level));
        }
    } else if (main_.program == 8 && stocks_[2].empty()) {
        const int row = row_of(29);
        for (int i = 0; i < 36; ++i) {
            const int record = cell("shopChip", row, column(i));
            if (record == -1) stocks_[2].emplace_back();
            else stocks_[2].push_back(ItemDevice{3, record});
        }
    } else if (main_.program == 9 && stocks_[3].empty()) {
        static const int levels[] = {1000, 6000, 26000, 86000, 206000, 456000, 956000, 1956000, 3956000};
        const int count = engine.counters()[1];
        junk_counter_ = count;
        int row = -1;
        while (row + 1 < 9 && count >= levels[row + 1]) ++row;
        if (row >= 0) {
            for (int i = 0; i < 36; ++i) {
                const int record = cell("shopJunk", row, column(i));
                if (record == -1) continue;
                const int kind = cell("shopJunk", row, column(i, "kind"));
                if (kind >= 0 && kind <= 2) stocks_[3].push_back(roll_item_device(3 + kind, record, level));
            }
        }
    }
}

void SubWindowManager::clear_stage(Engine& engine) {
    for (auto& stock : stocks_) stock.clear();
    junk_counter_ = 0; // (written with the junk shop's stock, which goes here; round I1b's integration, the tick state)
    rams_.clear();
    // A co-arrival reconstructs the visit on a fresh engine. Do not
    // carry the leader's previous window or preview values into a shared
    // checkpoint. Offline, the original program keeps them across stages.
    if (engine.online().enabled) {
        main_ = Program{};
    } else {
        main_.window.reset();
        main_.running = false;
    }
    for (auto& own : own_) own = Program{};
}

std::optional<SubWindowManager::WeaponRow> SubWindowManager::weapon_row(const Engine& engine, int view_slot) const {
    const Program& program = own_window_open(view_slot) ? own_[std::size_t(view_slot)] : main_;
    if (!program.running || !program.window) return std::nullopt;
    return program.window->weapon_row(engine);
}
std::optional<ItemDevice> SubWindowManager::described_device(const Engine& engine, int view_slot) const {
    const Program& program = own_window_open(view_slot) ? own_[std::size_t(view_slot)] : main_;
    if (!program.running || !program.window) return {};
    return program.window->described_device(engine);
}
int SubWindowManager::techniques_player(int view_slot) const {
    const Program& program = own_window_open(view_slot) ? own_[std::size_t(view_slot)] : main_;
    if (!program.running || !program.window) return -1;
    return program.window->techniques_player();
}

bool SubWindowManager::window_open() const {
    if (main_.running) return true;
    for (const auto& own : own_)
        if (own.running) return true;
    return false;
}

bool SubWindowManager::cycle_weapon(Engine& engine, int slot, bool next) {
    auto* sys = engine.get<GameSystem>();
    if (!sys || slot < 0 || slot >= 4 || shared_window_open() || own_window_open(slot)) return false;
    auto& p = sys->players[std::size_t(slot)];
    auto& sockets = p.power_socket;
    if (!p.joined || p.hp <= 0 || sockets.size() != 3) return false;

    // Socket 1 is always the hand. Rotate the device indices, leaving gaps
    // and unusable weapons in place. The reverse order undoes that rotation.
    auto equipped = [&](int index) {
        const auto* d = p.device(index);
        return d && d->flag && d->type == 0 && !subwnd::DeviceList::unknown(*d);
    };
    // Eligibility applies to the new hand. Stored equipment may outlive
    // e.g. a staff override, in which case switching away must still work.
    if (!equipped(sockets[0])) return false;
    const std::array<int, 3> old_sockets{sockets[0], sockets[1], sockets[2]};
    std::size_t previous = 0;
    for (std::size_t i = 1; i < sockets.size(); ++i) {
        const std::size_t other = next ? i : sockets.size() - i;
        const int index = sockets[other];
        if (index == sockets[previous] || !equipped(index) || !subwnd::can_equip_device(engine, &p, index, true)) continue;
        std::swap(sockets[previous], sockets[other]);
        previous = other;
    }
    if (!previous) return false;

    const auto before = p.weapons[0];
    // A lower rank only hides the shared pockets. The first pocket follows
    // the weapon when the new fight rules apply.
    weapon_medals::changed(engine, p, old_sockets);
    sys->recalc_player(engine, slot);
    load_hand_weapons(engine, slot, before);
    sys->change_hp(engine, slot, 0);
    sys->change_mp(engine, slot, 0);
    return true;
}

bool SubWindowManager::own_status_covers_world(int slot) const {
    if (!own_window_open(slot)) return false;
    const auto& window = own_[std::size_t(slot)].window;
    // StatusCtrl00 sends DISPOFF at the end of 0/1. A defeat can take
    // it straight to the close states 2/3, skipping 1/4's DISPON.
    return window && ((window->state == 0 && window->sub >= 2) || window->state == 1);
}

SubWindowManager::Program& SubWindowManager::program_of(Engine&, int slot) {
    if (slot >= 0 && slot < 4 && own_[std::size_t(slot)].running) return own_[std::size_t(slot)];
    return main_;
}

std::uint64_t SubWindowManager::own_windows_hash() const {
    std::uint64_t h = 0xcbf29ce484222325ull;
    auto mix = [&](std::int64_t value) {
        for (int i = 0; i < 8; ++i) {
            h ^= std::uint64_t(value >> (8 * i)) & 0xFFu;
            h *= 0x100000001b3ull;
        }
    };
    for (const auto& own : own_) {
        mix(own.running);
        if (!own.running) continue;
        if (own.program == hole::kProgram) mix(own.program);
        mix(own.state);
        mix(own.player);
        mix(own.shown_hp);
        mix(own.shown_mp);
        if (own.window) {
            mix(own.window->state);
            mix(own.window->sub);
            mix(own.window->step);
            mix(own.window->selection);
            mix(std::int64_t(own.window->children.size()));
        }
    }
    return h;
}

void SubWindowManager::end_own_window(Engine&, int slot) {
    // (The window's models and lines are the member's own copies, which no
    // picture shows once the member is gone; Engine::end_own_scenes.)
    if (slot >= 0 && slot < 4) own_[std::size_t(slot)] = Program{};
}

bool SubWindowManager::command(Engine& engine, Ram&, std::string_view command, Packet& packet) {
    auto* sys = engine.get<GameSystem>();
    auto& messenger = engine.messenger();
    auto freeze = [&](const char* category) {
        Packet p;
        messenger.send(engine, category, std::nullopt, -1, "ONFREEZE", p);
    };
    // Online: the member whose own window or scene sends this (SEAMLESS.md 5.3).
    const int scope = engine.scene_scope();
    if (command == "GENERATE") {
        // The pad and lobby share controls, never the form selection path.
        static const char* const programs[] = {"STATUS", "XDATA", "LABO", "BANK", "CNOS", "DISK", "WPU", "APU", "CHIP", "JUNK", "CARD",
                                                travel::kProgramName, hole::kProgramName, hole::kLobbyProgramName};
        static_assert(std::size(programs) == std::size_t(hole::kLobbyProgram) + 1);
        int program = 0;
        const auto name = packet.string(0);
        for (int i = 0; i < int(std::size(programs)); ++i)
            if (name == programs[i]) program = i;
        const int player = packet.integer(0, 0);
        if (name == "LABO" && !engine.main_lobby()) return false;
        if (program == travel::kProgram && !travel::part_of(engine.stage_name())) return false;
        if (program == hole::kProgram && !hole::offered(engine, player)) return false;
        if (program == hole::kLobbyProgram &&
            (!hole::lobby_available(engine) || travel::would_open(engine, player) != travel::Answer::opens)) return false;
        // A solo instance uses the original pause below for START. The
        // shared START window holds JOINs until unfreeze (membership_safe).
        // The Security Hole stays personal even when the last teammate leaves.
        // In a group outside the hub stages the window is the member's own:
        // it opens at once, also while other members have theirs, and
        // pauses nothing. Only the member's player stops taking its pad (what
        // the original's MODELCTRL freeze kept from the window's buttons; it
        // keeps its control, Engine::hold_own_input); the enemies, generators,
        // other members, timers, sounds and posted messages run on, and the
        // player can be hit (SEAMLESS.md 5.3).
        if ((program == 0 || program == hole::kProgram) && engine.scenes_scoped() && player >= 0 && player < 4 && (engine.online().present & (1u << player))) {
            if (own_window_open(player) || main_.running) return true;
            if (program == hole::kProgram || engine.online().present != (1u << player)) {
                auto& own = own_[std::size_t(player)];
                own = Program{};
                own.program = program;
                own.player = player;
                own.running = true;
                // (Not OFCTRL: a player off control takes no hit.)
                engine.hold_own_input(player, true, true);
                return true;
            }
        }
        if (main_.running) return true;
        main_.program = program;
        main_.player = player;
        main_.running = true;
        main_.state = 0;
        // 8034FBF0..8034FC40: models and generators freeze, the messenger
        // holds its posted messages until the program ends, the sounds freeze.
        // DW4_TEST_SUBWND_SKIP (an analysis switch of round 63, docs/SEAMLESS.md
        // 5.3: what the pause protects inside a window): a comma list of
        // modelctrl, generater, messenger, sound left out.
        static const std::string skip = [] {
            const char* value = std::getenv("DW4_TEST_SUBWND_SKIP");
            DW4_HOST_HEAP_SCOPE(); // (process-wide: host memory in a rollback build)
            return value ? std::string(value) : std::string();
        }();
        if (skip.find("modelctrl") == std::string::npos) freeze("MODELCTRL");
        if (skip.find("generater") == std::string::npos) freeze("GENERATER");
        if (skip.find("messenger") == std::string::npos) messenger.pause(engine, true);
        if (skip.find("sound") == std::string::npos) freeze("SOUND");
        return true;
    }
    if (command == "REMOVE") {
        // A member's own window closes for a REMOVE in its own scope; one
        // from outside (the gate disc, a soft reset) closes the original
        // program and every own window, as the original closes any.
        auto close_own = [&](int slot) {
            auto& own = own_[std::size_t(slot)];
            if (!own.running) return;
            if (own.window) {
                own.window->next_state(2);
            } else {
                // (No window yet: the REMOVE comes back a frame later, in
                // the member's scope.)
                const Engine::SceneScope again(engine, slot);
                messenger.post(engine.time() + kFrameNs, "SUBWND", std::nullopt, -1, "REMOVE", {});
            }
        };
        if (scope >= 0) {
            close_own(scope);
            return true;
        }
        if (main_.running) {
            if (main_.window) {
                main_.window->next_state(2);
            } else {
                // 8034FC80: no window yet: the messenger runs again and the
                // REMOVE comes back a frame later.
                messenger.pause(engine, false);
                messenger.post(engine.time() + kFrameNs, "SUBWND", std::nullopt, -1, "REMOVE", {});
            }
        }
        for (int slot = 0; slot < 4; ++slot) close_own(slot);
        return true;
    }
    if (command == "ISRUN") {
        // A member's own window counts only for its own scripts and quick
        // panel (the scope, else the trigger slot of the asking run).
        bool run = main_.running;
        const int whose = scope >= 0 ? scope : engine.trigger_slot();
        if (!run && whose >= 0 && whose < 4) run = own_[std::size_t(whose)].running;
        packet.bools.push_back(run ? 1 : 0);
        return true;
    }
    if (!sys) return true;
    const int slot = std::clamp(packet.integer(0, main_.player), 0, 3);
    auto& program = program_of(engine, slot);
    auto& p = sys->players[std::size_t(slot)];
    const auto& s = p.stats;
    auto set = [&](const char* layer, const char* line, const std::string& value) {
        Packet t;
        t.strings = {layer, line, value};
        messenger.send(engine, "TEXTCTL", std::nullopt, -1, "TEXTSET", t);
    };
    auto set_name = [&](const char* layer, const char* line, const std::u16string& value) {
        Packet t;
        t.strings = {layer, line};
        auto text = value;
        t.objects.push_back(&text); // PLAYERNAME string object
        messenger.send(engine, "TEXTCTL", std::nullopt, -1, "TEXTSET", t);
    };
    auto color = [&](const char* line, const Vec3f* rgb) {
        Packet c;
        c.strings = {"STWINFONT06", line};
        if (rgb) c.vectors.push_back(*rgb);
        messenger.send(engine, "TEXTCTL", std::nullopt, -1, rgb ? "COLOR" : "DEFAULTCOLOR", c);
    };
    static const char* stat_lines[] = {"font010", "font011", "font040", "font041", "font042", "font043",
                                       "font044", "font045", "font046", "font047", "font048"};
    auto current = [&]() {
        return std::array<int, 11>{p.max_hp, p.max_mp, s.tsuyosa, s.mamori, s.kashikosa, s.seishin, s.subayasa,
                                   s.resist[0], s.resist[1], s.resist[2], s.resist[3]};
    };
    if (command == "UPDATE") {
        // 8034FCD4: the status texts; the shown values are kept for PREVIEW.
        auto* db = engine.get<DatabaseManager>();
        set_name("STWINFONT02", "font000", p.name);
        // (The level the values below belong to: a player the level sync lowers
        // has a smaller one here. Next Level counts for the own one.)
        set("STWINFONT04", "font000", std::to_string(std::min(s.fight_level(), 999)));
        set("STWINFONT04", "font001", db ? subwnd::form_name(*db, s.species) : std::string());
        set("STWINFONT06", "font000", std::to_string(p.hp));
        set("STWINFONT06", "font001", std::to_string(p.mp));
        const auto values = current();
        for (std::size_t i = 0; i < 11; ++i) set("STWINFONT06", stat_lines[i], std::to_string(values[i]));
        set("STWINFONT06", "font049", std::to_string(p.xdata));
        set("STWINFONT06", "font070", std::to_string(p.bits));
        const int next = s.next_exp - s.exp;
        set("STWINFONT06", "font071", s.level >= 999 ? "----" : next >= 0 ? std::to_string(next) : "0");
        program.shown = values;
        program.shown_hp = p.hp;
        program.shown_mp = p.mp;
        return true;
    }
    if (command == "ONPREVIEW") {
        // 8034FEE8: cyan above, orange below the kept values.
        static const Vec3f up{0.0f, 0.96f, 1.0f}, down{0.94f, 0.4f, 0.25f}, same{0.9f, 0.9f, 0.9f};
        const auto values = current();
        for (std::size_t i = 0; i < 11; ++i) {
            set("STWINFONT06", stat_lines[i], std::to_string(values[i]));
            color(stat_lines[i], values[i] == program.shown[i] ? &same : values[i] > program.shown[i] ? &up : &down);
        }
        return true;
    }
    if (command == "OFPREVIEW") {
        for (std::size_t i = 0; i < 11; ++i) {
            set("STWINFONT06", stat_lines[i], std::to_string(program.shown[i]));
            color(stat_lines[i], nullptr);
        }
        if (&program == &main_) {
            p.hp = program.shown_hp;
            p.mp = program.shown_mp;
        } else {
            // An own window's kept values follow what the running world did
            // to HP and MP meanwhile (update_own): the preview's clamp goes,
            // a hit taken meanwhile stays.
            p.hp = std::clamp(program.shown_hp, 0, std::max(p.max_hp, 0));
            p.mp = std::clamp(program.shown_mp, 0, std::max(p.max_mp, 0));
        }
        return true;
    }
    if (command == "GETSHOPDATA") {
        engine.note("SUBWND GETSHOPDATA");
        return true;
    }
    return false;
}

// 8034F504: create the program window, run it, restore the stage afterwards.
void SubWindowManager::update(Engine& engine) {
    for (int slot = 0; slot < 4; ++slot)
        if (own_[std::size_t(slot)].running) update_own(engine, slot);
    if (!main_.running) return;
    auto& messenger = engine.messenger();
    if (main_.state == 0) {
        // The port creates players on first use; a program needs them made.
        if (auto* sys = engine.get<GameSystem>())
            for (int slot = 0; slot < 4; ++slot)
                if (sys->players[std::size_t(slot)].joined && !sys->players[std::size_t(slot)].stats.ready)
                    sys->prepare_player(engine, slot);
        fill_stocks(engine);
        Packet pad;
        pad.strings.emplace_back("ENABLE");
        messenger.send(engine, "STAGECTL", std::nullopt, -1, "PADINPUT", pad);
        if (main_.program == 0 || main_.program == hole::kProgram || main_.program == hole::kLobbyProgram) {
            for (const char* layer : {"WN01", "WN00"}) {
                Packet p;
                p.strings = {layer, "DISPOFF"};
                messenger.send(engine, "LAYERCTL", std::nullopt, -1, "SWITCH", p);
            }
            if (main_.program == 0) main_.window = std::make_unique<subwnd::StatusCtrl00>();
            else main_.window = subwnd::make_hole_window(main_.program == hole::kLobbyProgram);
            main_.window->manager = this;
            main_.window->player = main_.player;
        } else if (main_.program == travel::kProgram) {
            // (No shop: the lobby's own music stays.)
            main_.window = subwnd::make_travel_window();
            main_.window->manager = this;
            main_.window->player = main_.player;
        } else {
            // The lobby programs play the shop music (RM_NSHOP).
            main_.window = subwnd::make_shop_program(main_.program);
            main_.window->manager = this;
            main_.window->player = main_.player;
            for (const char* command : {"BGMSTOP", "ENVSTOP"}) {
                Packet p;
                messenger.send(engine, "SOUND", std::nullopt, -1, command, p);
            }
            Packet music;
            music.strings.emplace_back("RM_NSHOP");
            messenger.send(engine, "SOUND", std::nullopt, -1, "PLAY", music);
        }
        ++main_.state;
    }
    // A disconnected solo owner has no leader to close START for it. Let
    // the queued LEAVE (and any waiting JOIN) reach a safe step. A forced
    // close skips StatusCtrl00's normal DISPON, so restore those layers too.
    if (main_.program == 0 && engine.scenes_scoped() && main_.window && main_.window->state < 2 &&
        main_.player >= 0 && main_.player < 4 && (engine.online().leaving & (1u << main_.player))) {
        main_.window->layers(engine, true);
        main_.window->next_state(2);
    }
    if (main_.window) main_.window->run(engine);
    if (main_.window && main_.window->running) return;
    const int choice = main_.window ? main_.window->selection : -1;
    main_.window.reset();
    for (const char* category : {"SOUND", "GENERATER", "MODELCTRL"}) {
        Packet p;
        messenger.send(engine, category, std::nullopt, -1, "OFFREEZE", p);
    }
    messenger.pause(engine, false); // 0x8034F950
    main_.running = false;
    if (auto* sys = engine.get<GameSystem>())
        for (int slot = 0; slot < 4; ++slot)
            if (sys->players[std::size_t(slot)].joined) {
                sys->change_hp(engine, slot, 0);
                sys->change_mp(engine, slot, 0);
            }
    if (main_.program == 10) {
        // 8034FA18: the card program leaves for the lobby's point 4 unless a
        // reset is starting.
        Packet reset;
        messenger.send(engine, "STAGECTL", std::nullopt, -1, "ISRESETSTART", reset);
        if (!reset.boolean(0)) {
            Packet point;
            point.ints.push_back(4);
            messenger.send(engine, "PLAYERPOINT", std::nullopt, -1, "SETGENERATEPOS", point);
            Packet next;
            next.strings.emplace_back("stagML12");
            messenger.send(engine, "STAGECTL", std::nullopt, -1, "NEXTSTAGE", next);
        }
        return;
    }
    for (const char* layer : {"WN01", "WN00"}) {
        Packet p;
        p.strings = {layer, "DISPON"};
        messenger.send(engine, "LAYERCTL", std::nullopt, -1, "SWITCH", p);
    }
    if (main_.program == travel::kProgram) {
        // (The number stays in a tick state, though nothing reads it there:
        // never one an earlier program does not know.)
        main_.program = 0;
        if (choice == hole::kLobbyChoice && hole::lobby_available(engine)) {
            Packet window;
            window.ints.push_back(main_.player);
            window.strings.emplace_back(hole::kLobbyProgramName);
            messenger.send(engine, "SUBWND", std::nullopt, 0, "GENERATE", window);
        } else travel::leave(engine, main_.player, choice);
        return;
    }
    if (main_.program == hole::kProgram || main_.program == hole::kLobbyProgram) {
        const bool lobby = main_.program == hole::kLobbyProgram;
        main_.program = 0;
        if (lobby && choice >= 0) hole::change_form(engine, main_.player, choice);
        return;
    }
    if (main_.program != 0) engine.run_script("shopexit.lua");
}

// A member's own status window (SEAMLESS.md 5.3): the original program's
// steps in the member's scope, so its window models and lines are the
// member's own copies, its LAYERCTL and PADINPUT reach the member's own
// screen and pad only, and nothing freezes. The running world goes on
// meanwhile: HP / MP changes between two runs carry into the values
// OFPREVIEW restores and into the window's HP / MP lines, and a member
// defeated in its window leaves it.
void SubWindowManager::update_own(Engine& engine, int slot) {
    auto& own = own_[std::size_t(slot)];
    auto* sys = engine.get<GameSystem>();
    if (!sys) return;
    auto& player = sys->players[std::size_t(slot)];
    const Engine::SceneScope scope(engine, slot);
    auto& messenger = engine.messenger();
    if (own.state == 0) {
        if (player.joined && !player.stats.ready) sys->prepare_player(engine, slot);
        Packet pad;
        pad.strings.emplace_back("ENABLE");
        messenger.send(engine, "STAGECTL", std::nullopt, -1, "PADINPUT", pad);
        for (const char* layer : {"WN01", "WN00"}) {
            Packet p;
            p.strings = {layer, "DISPOFF"};
            messenger.send(engine, "LAYERCTL", std::nullopt, -1, "SWITCH", p);
        }
        if (own.program == hole::kProgram) own.window = subwnd::make_hole_window(false);
        else own.window = std::make_unique<subwnd::StatusCtrl00>();
        own.window->manager = this;
        own.window->player = slot;
        own.shown_hp = own.left_hp = player.hp;
        own.shown_mp = own.left_mp = player.mp;
        ++own.state;
    } else {
        const int hp_change = player.hp - own.left_hp, mp_change = player.mp - own.left_mp;
        own.shown_hp = std::max(0, own.shown_hp + hp_change);
        own.shown_mp = std::max(0, own.shown_mp + mp_change);
        // The window's HP / MP lines follow the running world at once (a hit
        // taken in the menu shows; the original's window froze the world, so
        // its lines never had to move).
        if (hp_change != 0 || mp_change != 0)
            for (const auto& [line, value] : {std::pair{"font000", own.shown_hp}, std::pair{"font001", own.shown_mp}}) {
                Packet t;
                t.strings = {"STWINFONT06", line, std::to_string(value)};
                messenger.send(engine, "TEXTCTL", std::nullopt, -1, "TEXTSET", t);
            }
        if (player.hp <= 0 && own.window && own.window->state < 2) own.window->next_state(2);
    }
    if (own.window) own.window->run(engine);
    own.left_hp = player.hp;
    own.left_mp = player.mp;
    if (own.window && own.window->running) return;
    own = Program{};
    sys->change_hp(engine, slot, 0);
    sys->change_mp(engine, slot, 0);
    for (const char* layer : {"WN01", "WN00"}) {
        Packet p;
        p.strings = {layer, "DISPON"};
        messenger.send(engine, "LAYERCTL", std::nullopt, -1, "SWITCH", p);
    }
    engine.hold_own_input(slot, true, false);
}

} // namespace dw4::engine
