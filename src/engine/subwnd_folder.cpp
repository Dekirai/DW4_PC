#include "subwnd_windows.hpp"
#include "dw4/engine/gear.hpp"

#include <numeric>
#include <utility>

namespace dw4::engine::quick_menus {
namespace {

// 803900A4 (record ascending) and 8038FD5C (value descending, the unknown
// records moved behind), both stable selections.
void by_record(const std::vector<ItemDevice>& devices, std::vector<int>& order) {
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return devices[std::size_t(a)].record < devices[std::size_t(b)].record; });
}
void by_value(const std::vector<ItemDevice>& devices, std::vector<int>& order, bool fast) {
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return devices[std::size_t(a)].value > devices[std::size_t(b)].value; });
    // A repeat of the bank shortcut should leave an already sorted list in
    // place. Only the original folder reverses the unidentified tail.
    if (fast) {
        std::stable_partition(order.begin(), order.end(), [&](int i) { return !subwnd::DeviceList::unknown(devices[std::size_t(i)]); });
        return;
    }
    for (int i = int(order.size()) - 1; i > -1; --i) {
        if (!subwnd::DeviceList::unknown(devices[std::size_t(order[std::size_t(i)])])) continue;
        order.push_back(order[std::size_t(i)]);
        order.erase(order.begin() + i);
    }
}

// Each equipped slot followed by its pockets, then favorites, then weapons,
// boards, accessories and chips. Sort indices so identical copies stay distinct.
void arrange(std::vector<ItemDevice>& devices, GameSystem::PlayerSlot* folder, bool favorites_first) {
    std::vector<int> order(devices.size());
    std::iota(order.begin(), order.end(), 0);
    by_record(devices, order);
    std::vector<int> sorted;
    auto equip = [&](int index) {
        if (index < 0) return;
        const auto it = std::find(order.begin(), order.end(), index);
        if (it == order.end()) return;
        sorted.push_back(index);
        order.erase(it);
    };
    auto add = [&](const std::vector<int>& slots, const std::vector<int>* pockets) {
        for (std::size_t i = 0; i < slots.size(); ++i) {
            equip(slots[i]);
            if (i == 0 && pockets)
                for (const int chip : *pockets) equip(chip);
        }
    };
    if (folder) {
        add(folder->power_socket, &folder->power_pocket);
        add(folder->main_slot, &folder->main_pocket);
        add(folder->sub_slot, nullptr);
    }
    const auto fixed = sorted.size();
    std::vector<int> kinds[5]; // Keep even a malformed entry, at the end.
    for (const int i : order) {
        const int type = devices[std::size_t(i)].type;
        kinds[type >= 0 && type < 4 ? type : 4].push_back(i);
    }
    for (int k = 0; k < 3; ++k) by_value(devices, kinds[k], favorites_first);
    for (const auto& kind : kinds) sorted.insert(sorted.end(), kind.begin(), kind.end());
    if (favorites_first)
        std::stable_partition(sorted.begin() + std::ptrdiff_t(fixed), sorted.end(),
                              [&](int i) { return devices[std::size_t(i)].favorite; });
    std::vector<ItemDevice> after;
    after.reserve(devices.size());
    std::vector<int> moved(devices.size(), -1);
    for (const int index : sorted) {
        moved[std::size_t(index)] = int(after.size());
        after.push_back(devices[std::size_t(index)]);
    }
    devices = std::move(after);
    if (folder)
        for (auto* slots : {&folder->power_socket, &folder->power_pocket, &folder->main_slot, &folder->main_pocket, &folder->sub_slot})
            for (int& entry : *slots)
                if (entry >= 0) entry = entry < int(moved.size()) ? moved[std::size_t(entry)] : -1;
}

} // namespace

void sort_folder(GameSystem::PlayerSlot& player, bool favorites_first) {
    arrange(player.devices, &player, favorites_first);
}

void sort_bank(GameSystem::PlayerSlot& player) {
    arrange(player.bank_devices, nullptr, true);
}

} // namespace dw4::engine::quick_menus

namespace dw4::engine::subwnd {
namespace {

// ISUSE players other than self: the partners of the give menus.
std::vector<int> other_players(Engine& engine, int self) {
    std::vector<int> out;
    if (auto* sys = engine.get<GameSystem>())
        for (int k = 0; k < 4; ++k)
            if (sys->players[std::size_t(k)].joined && k != self) out.push_back(k);
    return out;
}

// (A partner who left the instance while this window was open - online, a
// member's own window stays open while others come and go, SEAMLESS.md 5.3 -
// is no partner any more: nothing goes to it.)
GameSystem::PlayerSlot* slot_of(Engine& engine, int k) {
    auto* sys = engine.get<GameSystem>();
    auto* slot = sys ? &sys->players[std::size_t(std::clamp(k, 0, 3))] : nullptr;
    return slot && slot->joined ? slot : nullptr;
}

std::string digit(int value) { return std::string(1, char('0' + value)); }

constexpr const char* kLines[12] = {"font000", "font001", "font002", "font003", "font004", "font005",
                                    "font006", "font007", "font008", "font009", "font010", "font011"};
// Partner lines of the give menus (8045A578 / 8045A334 / 8045A40C).
constexpr const char* kPartnerLines[3] = {"font001", "font002", "font003"};
constexpr const char* kOpen[12] = {"SQ_OPEN00", "SQ_OPEN01", "SQ_OPEN02", "SQ_OPEN03", "SQ_OPEN04", "SQ_OPEN05",
                                   "SQ_OPEN06", "SQ_OPEN07", "SQ_OPEN08", "SQ_OPEN09", "SQ_OPEN10", "SQ_OPEN11"};
const Vec3f kListCursor{-121.0f, 128.0f, 0.0f};   // 8045A270 / 8045A274
const Vec3f kPartnerCursor{-121.0f, 109.0f, 0.0f}; // 8045A270 / 8045A3EC
const Vec3f kMenuCursor{115.0f, 145.0f, 0.0f};     // 8045A368 / 8045A36C
// Port (the pause Device Folder's quick equip, docs/ROUND_PAUSE_LOADOUT_NOTES.md
// stage 5): use the game's button glyphs in the shortcuts. The
// letter F matches the right column and the disabled shop price.
constexpr const char* kQuickEquipHint = "\x81\xe0 Favorite (F)   \x81\xdc Equip   \x81\xe6 Auto";

// The i_stmenu02 frame for one to three partners (SQ_1xOPEN .. SQ_3xOPEN).
std::string partner_frame(const char* kind, std::size_t partners) {
    const int lines = partners == 2 ? 2 : partners == 3 ? 3 : 1;
    return "SQ_" + std::to_string(lines) + kind + "OPEN";
}

// ---------------------------------------------------------------------------
// beNDMWStatusSubMenu (8038E638): discard, sort or give the chosen device.
// ---------------------------------------------------------------------------
struct DeviceMenu : Window {
    int device{};                   // +84
    std::shared_ptr<Window> list;   // +88: the device list, closed to give
    int target{};                   // +92
    std::vector<int> partners;      // +96
    std::vector<std::size_t> sizes; // +100: their folder sizes
    int message{};                  // +40: -1 once the give message runs

    ShopSelect00& add_message(Engine& engine, int call) {
        auto& note = add_child<ShopSelect00>(engine);
        note.remember("STWINFONT29", "font000");
        note.text_script(engine, "txt_status.lua", call);
        return note;
    }
    // Port: the device may leave the folder (GameSystem::device_may_leave).
    bool may_leave(Engine& engine) const {
        auto* sys = engine.get<GameSystem>();
        return sys && sys->device_may_leave(engine, player, device);
    }
    // The weapon preview keeps the chosen row's weapon, below this menu, as
    // long as the menu is there, also while it closes (states 2 and 3). Never
    // settled, and never a look at `device`: after Break, Sort and Give that
    // index names another device. Once the menu is gone the list answers again.
    std::optional<WeaponRow> weapon_row(const Engine&) const override {
        return WeaponRow{WeaponRow::Place::menu, player};
    }

    void update(Engine& engine) override {
        if (state == 2) {
            close_models(engine);
            clear_lines(engine);
            close_children();
            if (message == -1) textctl(engine, "STWINFONT14", "font000", "DEFAULTCOLOR");
            next_state(3);
            return;
        }
        if (state == 3) {
            if (closed(engine)) running = false;
            return;
        }
        auto* p = player_slot(engine);
        auto* db = engine.get<DatabaseManager>();
        if (!p || !db || device < 0 || device >= int(p->devices.size())) {
            next_state(2);
            return;
        }
        if (state == 0) {
            open_model(engine, "i_stcursor04", 0, kOpen[mode % 12], "SQ_CLOSE", kListCursor);
            open_model(engine, "i_stmenu02", 0, "SQ_3LINEOPEN", "SQ_CLOSE");
            for (const char* line : {"font000", "font001", "font002"}) remember("STWINFONT26", line);
            text_script(engine, "txt_status.lua", 67);
            auto& select = add_child<SelectE1>(engine);
            select.count = 3;
            select.position = kMenuCursor;
            select.initial = 0;
            mark();
            next_state(1);
        }
        const ItemDevice& d = p->devices[std::size_t(device)];
        switch (sub) {
        case 0:
            if (!child_done()) return;
            if (selection >= 0 && selection <= 2) set_sub(selection + 1);
            else next_state(2);
            return;
        case 1: // discard
            if (step == 0) {
                // Port (docs/ROUND_WEAPON_NOTES.md): the original broke a
                // weapon only with ISHAKAI 1, which kept the ten start
                // weapons (ISHAKAI 0) for good. Now any weapon breaks while
                // another weapon the form can equip stays in the folder and
                // no form loses its last usable weapon
                // (GameSystem::device_may_leave); otherwise the original's
                // "This Item cannot be damaged." (call 145) as before.
                if (d.flag) {
                    add_message(engine, 144);
                    set_step(10);
                } else if (may_leave(engine)) {
                    add_message(engine, 78);
                    set_step(1);
                } else {
                    add_message(engine, 145);
                    set_step(10);
                }
                mark();
            }
            if (step == 1) {
                if (!child_done()) return;
                auto& ask = add_child<SelectE0>(engine);
                ask.mode = 79;
                ask.count = 2;
                mark();
                set_step(2);
            }
            if (step == 2) {
                if (!child_done()) return;
                if (selection == 0 && may_leave(engine)) p->remove_device(device);
            }
            if (child_done()) next_state(2);
            return;
        case 2: // sort
            quick_menus::sort_folder(*p, quick_menus::enabled(engine));
            next_state(2);
            return;
        case 3: // give
            give(engine, *p, *db, d);
            return;
        }
    }
    void give(Engine& engine, GameSystem::PlayerSlot& p, DatabaseManager& db, const ItemDevice& d) {
        if (step == 0) {
            partners = other_players(engine, player);
            int call = 0;
            // (Port, docs/ROUND_WEAPON_NOTES.md: a weapon is not given away
            // while it is the last one the form can equip or the last one a
            // form could use, GameSystem::device_may_leave: "This Item
            // cannot be sent." as for the devices the original never gives.)
            if (d.flag) call = 146;
            else if (!may_leave(engine)) call = 147;
            else if (db.number(device_table(d), d.record, "ISJYOUDO").value_or(0)) call = partners.empty() ? 148 : 0;
            else call = 147;
            if (call) {
                add_message(engine, call);
                mark();
                set_step(4);
                return;
            }
            if (list) {
                list->next_state(2);
                model(engine, "i_stcursor04", 0, "SQ_CLOSE");
                std::erase_if(models, [](const Model& m) { return m.name == "i_stcursor04"; });
                set_step(1);
            } else {
                next_state(2);
            }
            clear_lines(engine);
            return;
        }
        if (step == 1) {
            if (list && !list->closed(engine)) return;
            list.reset();
            open_model(engine, "i_stmenu02", 0, partner_frame("CHIP", partners.size()), "SQ_CLOSE");
            remember("STWINFONT39", "font000");
            text_script(engine, "txt_status.lua", 73);
            text(engine, "STWINFONT14", "font000", db.text(device_table(d), d.record, "NAME"), "LEFT");
            const Vec3f rgb = device_color(d);
            textctl(engine, "STWINFONT14", "font000", "COLOR", &rgb);
            sizes.clear();
            for (std::size_t k = 0; k < partners.size() && k < 3; ++k) {
                auto* other = slot_of(engine, partners[k]);
                text(engine, "STWINFONT14", kPartnerLines[k], other ? other->name : std::u16string(), "LEFT");
                sizes.push_back(other ? other->devices.size() : 36);
            }
            set_step(2);
            return;
        }
        if (step == 2) {
            auto& select = add_child<SelectE1>(engine);
            select.position = kPartnerCursor;
            select.count = int(partners.size());
            select.initial = target;
            mark();
            set_step(3);
        }
        if (step == 3) {
            if (!child_done()) return;
            if (selection == -1) {
                next_state(2);
                return;
            }
            auto& note = add_child<ShopSelect00>(engine);
            note.remember("STWINFONT29", "font000");
            mark();
            set_step(4);
            message = -1;
            target = selection;
            // (Online the partner's folder can fill while this window is
            // open - its own window takes gifts too and its player picks
            // items up, SEAMLESS.md 5.3 - so the gift looks at the room
            // again; offline the frozen world keeps the size the partner
            // list showed.)
            auto* other = target >= 0 && target < int(partners.size()) ? slot_of(engine, partners[std::size_t(target)]) : nullptr;
            if (!may_leave(engine)) {
                note.text_script(engine, "txt_status.lua", 147);
            } else if (other && target < int(sizes.size()) && sizes[std::size_t(target)] < 36 && other->devices.size() < 36 &&
                       device >= 0 && device < int(p.devices.size())) {
                note.text_script(engine, "txt_status.lua", 131);
                ItemDevice moved = p.devices[std::size_t(device)];
                if (moved.type == 3) moved.rank = 0; // a gift does not carry a weapon binding
                p.remove_device(device);
                other->devices.push_back(moved);
            } else {
                note.text_script(engine, "txt_status.lua", 149);
            }
            marker_at(engine, "i_stcursor04", kOpen[std::clamp(selection, 0, 2)], kPartnerCursor);
            return;
        }
        if (step >= 4 && child_done()) {
            model(engine, "i_stcursor04", 0, "SQ_CLOSE");
            const int kept = message;
            next_state(2);
            message = kept;
        }
    }
};

// ---------------------------------------------------------------------------
// beNDMWStatusCtrlFlag (80389760): the key items of the common FLAGFOLDER.
// ---------------------------------------------------------------------------
struct CtrlFlag : Window {
    std::vector<int> flags; // +84

    // 80389D38
    void fill(Engine& engine, bool names, bool description) {
        auto* db = engine.get<DatabaseManager>();
        if (!db) return;
        if (names) {
            for (std::size_t i = 0; i < flags.size() && i < 12; ++i)
                textset(engine, "STWINFONT14", kLines[i], db->text("impItem", flags[i], "NAME"));
            for (std::size_t i = flags.size(); i < 12; ++i) switch_line(engine, "STWINFONT14", kLines[i], false);
        }
        if (description && !flags.empty() && selection >= 0 && selection < int(flags.size()))
            textset(engine, "STWINFONT29", "font000", db->text("impItem", flags[std::size_t(selection)], "TXT"));
    }
    void update(Engine& engine) override {
        if (close_states(engine)) return;
        if (state == 0) {
            flags.clear();
            if (auto* sys = engine.get<GameSystem>())
                for (const auto& [flag, set] : sys->flag_folder)
                    if (set) flags.push_back(flag);
            remember("STWINFONT13", "font000");
            text_script(engine, "txt_status.lua", 71);
            for (const char* line : kLines) text(engine, "STWINFONT14", line, " ", "LEFT");
            text(engine, "STWINFONT23", "font000", " ", "RIGHT");
            text(engine, "STWINFONT23", "font001", " ", "RIGHT");
            text(engine, "STWINFONT29", "font000", " ", "LEFT");
            auto& select = add_child<SelectE1>(engine);
            select.count = flags.empty() ? 1 : int(flags.size());
            select.position = kListCursor;
            select.initial = 0;
            select.remember("STWINFONT29", "font100");
            select.text_script(engine, "txt_status.lua", 135);
            mark();
            open_model(engine, "i_stfolder", 0, "SQ_FLAGOPEN", "SQ_CLOSE");
            next_state(1);
        }
        if (sub == 0) {
            fill(engine, true, true);
            set_sub(1);
        }
        if (!child_done()) {
            if (selection != -1 && step != selection) {
                fill(engine, false, true);
                step = selection;
                last = 0;
            }
        } else {
            next_state(2);
        }
    }
};

// ---------------------------------------------------------------------------
// beNDMWStatusCtrlDisk (80389F0C): the disks, moved within the folder or
// given to a partner.
//
// Port (docs/ROUND_PAUSE_LOADOUT_NOTES.md, stage 3): the disk menu is the
// device menu's "Break / Sort / Give" (call 67 on the three-line frame; the
// original's call 65 had "Sort / Give"), and Break throws disks away: none
// left > "No disk " (call 141), the B. Pack and the Key Chain (records 10 and
// 11, never in the ten shown slots) > "This Item cannot be damaged." (call
// 145), one disk > the device menu's "Break Item?" (call 78) and its yes / no
// (call 79) over the list, more > first "How many?" on the give's one-line
// frame with its count picker (sub 9). Only original pack strings.
// ---------------------------------------------------------------------------
struct CtrlDisk : Window {
    int line{};                     // +84
    std::vector<int> partners;      // +88
    int target{};                   // +92
    std::vector<int> target_slots;  // +96: the same disk in each partner's folder
    int amount_max{};               // +104
    int amount{};                   // port: the disks Break throws away

    GameSystem::PlayerSlot::Disk* partner_disk(Engine& engine, int index) {
        if (index < 0 || index >= int(partners.size()) || index >= int(target_slots.size())) return nullptr;
        auto* other = slot_of(engine, partners[std::size_t(index)]);
        return other ? &other->disks[std::size_t(target_slots[std::size_t(index)])] : nullptr;
    }
    // 8038BB14
    void fill(Engine& engine, bool names, bool description) {
        auto* p = player_slot(engine);
        auto* db = engine.get<DatabaseManager>();
        if (!p || !db) return;
        if (names)
            for (std::size_t i = 0; i < p->disks.size(); ++i) {
                textset(engine, "STWINFONT14", kLines[i], db->text("conItem", p->disks[i].record, "NAME"));
                textset(engine, "STWINFONT15", kLines[i], digit(p->disks[i].count));
            }
        if (description) {
            if (selection >= 0 && selection < int(p->disks.size()))
                textset(engine, "STWINFONT29", "font000", db->text("conItem", p->disks[std::size_t(selection)].record, "TXT"));
            switch_line(engine, "STWINFONT29", "font000", selection != -1);
        }
    }
    ShopSelect00& add_message(Engine& engine, int call) {
        auto& note = add_child<ShopSelect00>(engine);
        note.remember("STWINFONT29", "font000");
        note.text_script(engine, "txt_status.lua", call);
        return note;
    }
    void back_to_list(Engine& engine) {
        model(engine, "i_stcursor04", 0, "SQ_CLOSE");
        set_sub(0);
    }
    void update(Engine& engine) override {
        if (close_states(engine)) return;
        auto* p = player_slot(engine);
        if (!p) {
            next_state(2);
            return;
        }
        if (state == 0) {
            if (sub == 0) line = 0;
            open_model(engine, "i_stfolder", 0, "SQ_AWINOFFOPEN", "SQ_CLOSE");
            remember("STWINFONT13", "font000");
            text_script(engine, "txt_status.lua", 72);
            for (const char* l : kLines) text(engine, "STWINFONT14", l, " ", "LEFT");
            for (const char* l : kLines) text(engine, "STWINFONT15", l, " ", "RIGHT");
            text(engine, "STWINFONT29", "font000", " ", "LEFT");
            next_state(1);
        }
        auto& own = p->disks[std::size_t(std::clamp(line, 0, 11))];
        switch (sub) {
        case 0: {
            auto& select = add_child<SelectE1>(engine);
            select.count = 10;
            select.position = kListCursor;
            select.initial = line;
            select.remember("STWINFONT29", "font100");
            select.text_script(engine, "txt_status.lua", 43);
            mark();
            set_sub(2);
            step = line;
            last = 999;
            fill(engine, true, false);
            return;
        }
        case 2:
            if (!child_done()) {
                if (selection != -1 && (step != selection || last == 999)) {
                    fill(engine, false, true);
                    step = selection;
                    last = 0;
                }
            } else if (selection == -1) {
                next_state(2);
            } else {
                set_sub(3);
                line = selection;
            }
            return;
        case 3: // break / move / give (the original: move / give, call 65 on SQ_2LINEOPEN)
            if (step == 0) {
                marker_at(engine, "i_stcursor04", kOpen[std::clamp(line, 0, 11)], kListCursor);
                auto& select = add_child<SelectE1>(engine);
                select.count = 3;
                select.position = kMenuCursor;
                select.initial = 0;
                select.open_model(engine, "i_stmenu02", 0, "SQ_3LINEOPEN", "SQ_CLOSE");
                for (const char* l : {"font000", "font001", "font002"}) select.text(engine, "STWINFONT26", l, " ", "LEFT");
                mark();
                set_step(1);
            }
            if (step == 1) {
                text_script(engine, "txt_status.lua", 67);
                set_step(2);
            }
            if (!child_done()) return;
            if (selection == 0) set_sub(8);
            else if (selection == 1) set_sub(4);
            else if (selection == 2) set_sub(5);
            else back_to_list(engine);
            return;
        case 4: // move to another slot
            if (step == 0) {
                auto& select = add_child<SelectE1>(engine);
                select.count = 10;
                select.position = kListCursor;
                select.initial = line;
                for (int j = 0; j < 10; ++j) select.enabled.push_back(j == line ? 0 : 1);
                mark();
                set_step(1);
            }
            if (step == 1) {
                set_step(2);
                last = line;
                return;
            }
            if (child_done()) {
                if (selection >= 0 && selection < 12) std::swap(p->disks[std::size_t(line)], p->disks[std::size_t(selection)]);
                back_to_list(engine);
            } else if (selection != -1 && last != selection) {
                fill(engine, false, true);
                last = selection;
            }
            return;
        case 5: // give: find partners holding a slot for this disk
            if (step == 0) {
                if (own.count >= 1) {
                    partners.clear();
                    target_slots.clear();
                    for (const int k : other_players(engine, player)) {
                        auto* other = slot_of(engine, k);
                        partners.push_back(k);
                        int found = 0;
                        for (std::size_t s = 0; other && s < other->disks.size(); ++s)
                            if (other->disks[s].record == own.record) {
                                found = int(s);
                                break;
                            }
                        target_slots.push_back(found);
                    }
                    if (!partners.empty()) {
                        set_sub(6);
                        target = 0;
                        return;
                    }
                    add_message(engine, 142);
                } else {
                    add_message(engine, 141);
                }
                set_step(1);
                return;
            }
            if (step == 1) {
                mark();
                set_step(2);
                return;
            }
            if (child_done()) back_to_list(engine);
            return;
        case 6:
            give(engine, own);
            return;
        case 7:
            if (step == 0) {
                close_models(engine);
                models.clear();
                clear_lines(engine);
            }
            next_state(0);
            set_sub(1);
            return;
        case 8: // port: break
            if (step == 0) {
                if (own.count < 1) {
                    add_message(engine, 141);
                } else if (own.record == 10 || own.record == 11) {
                    add_message(engine, 145);
                } else if (own.count > 1) {
                    set_sub(9);
                    return;
                } else {
                    amount = 1;
                    add_message(engine, 78);
                    mark();
                    set_step(2);
                    return;
                }
                mark();
                set_step(1);
                return;
            }
            if (step == 1) {
                if (child_done()) back_to_list(engine);
                return;
            }
            if (confirm_break(engine, own, 2)) back_to_list(engine);
            return;
        case 9:
            break_count(engine, own);
            return;
        }
    }
    // Port: "Break Item?" (call 78, acknowledged), then "Yes break this
    // Item." / "No change Item." (call 79), from step `first`; true once
    // answered, the disks gone on yes. (A gift from a partner can only raise
    // the count while an own window is open online, SEAMLESS.md 5.3.)
    bool confirm_break(Engine& engine, GameSystem::PlayerSlot::Disk& own, int first) {
        if (step == first) {
            if (!child_done()) return false;
            auto& ask = add_child<SelectE0>(engine);
            ask.mode = 79;
            ask.count = 2;
            mark();
            set_step(first + 1);
            return false;
        }
        if (!child_done()) return false;
        if (selection == 0) own.count -= std::clamp(amount, 0, own.count);
        return true;
    }
    // Port: the count to break on the give's one-line frame (give() steps
    // 2-7): call 74's "How many?" (its "Give to? " line switched off, the
    // partner row left empty), the disk's name, the count held and the
    // count picker (ShopSelect52) from 1 to all.
    void break_count(Engine& engine, GameSystem::PlayerSlot::Disk& own) {
        auto* db = engine.get<DatabaseManager>();
        switch (step) {
        case 0:
            model(engine, "i_stcursor04", 0, "SQ_CLOSE");
            close_models(engine);
            models.clear();
            clear_lines(engine);
            set_step(1);
            return;
        case 1:
            set_step(2);
            return;
        case 2: {
            amount_max = std::clamp(own.count, 1, 9);
            open_model(engine, "i_stmenu02", 0, partner_frame("ITEM", 1), "SQ_CLOSE");
            remember("STWINFONT39", "font000");
            remember("STWINFONT39", "font001");
            text_script(engine, "txt_status.lua", 74);
            switch_line(engine, "STWINFONT39", "font000", false);
            text(engine, "STWINFONT14", "font000", db ? db->text("conItem", own.record, "NAME") : std::string(), "LEFT");
            text(engine, "STWINFONT38", "font000", digit(own.count), "CENTER");
            text(engine, "STWINFONT38", "font001", "1", "CENTER");
            auto& picker = add_child<ShopSelect52>(engine);
            picker.mode = amount_max;
            picker.position = {68.0f, -3.0f, 0.0f};
            mark();
            set_step(3);
            last = amount_max - 1;
            return;
        }
        case 3:
            if (!child_done()) {
                if (selection >= 0 && selection != last) {
                    textset(engine, "STWINFONT38", "font001", digit(amount_max - selection));
                    last = selection;
                }
                return;
            }
            if (selection < 0 || selection >= amount_max) {
                set_sub(7);
                return;
            }
            amount = amount_max - selection;
            add_message(engine, 78);
            mark();
            set_step(4);
            return;
        default:
            if (confirm_break(engine, own, 4)) set_sub(7);
            return;
        }
    }
    void give(Engine& engine, GameSystem::PlayerSlot::Disk& own) {
        auto* db = engine.get<DatabaseManager>();
        switch (step) {
        case 0:
            model(engine, "i_stcursor04", 0, "SQ_CLOSE");
            close_models(engine);
            models.clear();
            clear_lines(engine);
            set_step(1);
            return;
        case 1:
            set_step(2);
            return;
        case 2: {
            open_model(engine, "i_stmenu02", 0, partner_frame("ITEM", partners.size()), "SQ_CLOSE");
            remember("STWINFONT39", "font000");
            remember("STWINFONT39", "font001");
            text_script(engine, "txt_status.lua", 74);
            text(engine, "STWINFONT14", "font000", db ? db->text("conItem", own.record, "NAME") : std::string(), "LEFT");
            for (std::size_t k = 0; k < partners.size() && k < 3; ++k) {
                auto* other = slot_of(engine, partners[k]);
                text(engine, "STWINFONT14", kPartnerLines[k], other ? other->name : std::u16string(), "LEFT");
                auto* disk = partner_disk(engine, int(k));
                text(engine, "STWINFONT15", kPartnerLines[k], digit(disk ? disk->count : 0), "CENTER");
            }
            text(engine, "STWINFONT38", "font000", digit(own.count), "CENTER");
            text(engine, "STWINFONT38", "font001", "0", "CENTER");
            set_step(3);
        }
            [[fallthrough]];
        case 3: {
            auto& select = add_child<SelectE1>(engine);
            select.position = kPartnerCursor;
            select.count = int(partners.size());
            select.initial = target;
            mark();
            set_step(4);
        }
            [[fallthrough]];
        case 4: {
            if (!child_done()) return;
            if (selection == -1) {
                set_sub(7);
                return;
            }
            target = selection;
            auto* disk = partner_disk(engine, target);
            if (disk && disk->count < 9) {
                marker_at(engine, "i_stcursor04", kOpen[std::clamp(target, 0, 2)], kPartnerCursor);
                set_step(5);
            } else {
                set_step(10);
            }
            return;
        }
        case 5: {
            auto* disk = partner_disk(engine, target);
            amount_max = std::min(own.count, 9 - (disk ? disk->count : 9));
            auto& amount = add_child<ShopSelect52>(engine);
            amount.mode = amount_max;
            amount.position = {68.0f, -3.0f, 0.0f};
            mark();
            set_step(6);
            return;
        }
        case 6:
            textset(engine, "STWINFONT38", "font001", digit(amount_max - selection));
            set_step(7);
            last = selection;
            [[fallthrough]];
        case 7:
            if (!child_done()) {
                if (selection != -1 && selection != last) set_step(6);
                return;
            }
            if (selection == -1) {
                textset(engine, "STWINFONT38", "font001", "0");
                model(engine, "i_stcursor04", 0, "SQ_CLOSE");
                set_step(3);
                return;
            }
            // (Online the partner's count can grow while this window is open -
            // its own window takes gifts too and its player picks disks up,
            // SEAMLESS.md 5.3 - so the gift gives what still fits, and with
            // no room left the partner is full (143); offline the frozen
            // world keeps the counts amount_max came from.)
            {
                auto* disk = partner_disk(engine, target);
                const int chosen = amount_max - selection;
                const int given = disk ? std::min({chosen, 9 - disk->count, own.count}) : 0;
                if (!disk || (chosen > 0 && given <= 0)) {
                    set_step(10);
                    return;
                }
                own.count -= given;
                disk->count += given;
            }
            add_child<ShopSelect00>(engine);
            text_script(engine, "txt_status.lua", 132);
            mark();
            set_step(8);
            return;
        case 8:
            if (!child_done()) return;
            switch_line(engine, "STWINFONT29", "font000", false);
            textset(engine, "STWINFONT38", "font001", "0");
            model(engine, "i_stcursor04", 0, "SQ_CLOSE");
            set_sub(7);
            return;
        case 10:
            add_message(engine, 143);
            mark();
            set_step(11);
            [[fallthrough]];
        case 11:
            if (!child_done()) return;
            textset(engine, "STWINFONT38", "font001", "0");
            model(engine, "i_stcursor04", 0, "SQ_CLOSE");
            set_step(3);
            return;
        }
    }
};

// ---------------------------------------------------------------------------
// beNDMWStatusCtrlSendBit (8038C31C): bits sent to a partner, the amount
// entered digit by digit.
// ---------------------------------------------------------------------------
struct CtrlSendBit : Window {
    int amount{};              // +84
    int amount_max{};          // +88
    std::vector<int> partners; // +92
    int target{};              // +96

    void update(Engine& engine) override {
        if (state == 2) {
            close_models(engine);
            clear_lines(engine);
            close_children();
            next_state(3);
            for (int i = 0; i < 7; ++i) switch_line(engine, "STWINFONT28", line_name("font%03d", i), false);
            return;
        }
        if (state == 3) {
            if (closed(engine)) running = false;
            return;
        }
        auto* p = player_slot(engine);
        if (!p) {
            next_state(2);
            return;
        }
        if (state == 0) {
            open_model(engine, "i_stmenu02", 0, partner_frame("BIT", partners.size()), "SQ_CLOSE");
            remember("STWINFONT39", "font000");
            remember("STWINFONT39", "font001");
            text_script(engine, "txt_status.lua", 76);
            text(engine, "STWINFONT28", "font000", " ", "CENTER");
            text(engine, "STWINFONT27", "font000", " ", "RIGHT");
            for (std::size_t k = 0; k < partners.size() && k < 3; ++k) {
                text(engine, "STWINFONT14", kPartnerLines[k], " ", "LEFT");
                text(engine, "STWINFONT27", kPartnerLines[k], " ", "RIGHT");
            }
            target = 0;
            next_state(1);
        }
        switch (step) {
        case 0: {
            for (int i = 0; i < 7; ++i) switch_line(engine, "STWINFONT28", line_name("font%03d", i), false);
            amount = 0;
            align(engine, "STWINFONT28", "font000", "CENTER");
            textset(engine, "STWINFONT28", "font000", "0");
            switch_line(engine, "STWINFONT28", "font000", true);
            textset(engine, "STWINFONT27", "font000", std::to_string(p->bits));
            for (std::size_t k = 0; k < partners.size() && k < 3; ++k) {
                auto* other = slot_of(engine, partners[k]);
                textset(engine, "STWINFONT14", kPartnerLines[k], other ? other->name : std::u16string());
                textset(engine, "STWINFONT27", kPartnerLines[k], std::to_string(other ? other->bits : 0));
            }
            auto& select = add_child<SelectE1>(engine);
            select.position = kPartnerCursor;
            select.count = int(partners.size());
            select.initial = target;
            mark();
            set_step(1);
        }
            [[fallthrough]];
        case 1: {
            if (!child_done()) return;
            if (selection == -1) {
                next_state(2);
                return;
            }
            target = selection;
            marker_at(engine, "i_stcursor04", kOpen[std::clamp(target, 0, 2)], kPartnerCursor);
            auto& digits = add_child<ShopSelect34>(engine);
            digits.mode = 3;
            show_digits(engine, digits, amount, 1);
            const int own = std::min(p->bits, 9999999);
            auto* other = slot_of(engine, partners[std::size_t(std::clamp(target, 0, int(partners.size()) - 1))]);
            amount_max = std::min(own, 9999999 - (other ? other->bits : 9999999));
            mark();
            set_step(2);
            return;
        }
        case 2:
            if (!child_done()) {
                if (selection == -1 || children.empty()) return;
                if (last != selection) {
                    show_digits(engine, *children.front(), amount, 7 - selection);
                    last = selection;
                    return;
                }
                Packet now;
                engine.messenger().send(engine, "SELECTCTRL", std::string("i_stcursor03"), player, "ISSELECTNOW", now);
                if (now.bools.empty() || !now.bools[0]) return;
                const auto& pad = engine.pads()[std::size_t(engine.pad_reader_slot(player, player))]; // (the window owner, or the leader for a leaving one: 6.5)
                const std::uint32_t stick = pad.left_directions.trigger | pad.left_directions.repeat;
                const std::uint32_t buttons = pad.buttons.trigger | pad.buttons.repeat;
                const bool up = (stick & pad_direction::positive_y) || (buttons & pad_button::up);
                const bool down = (stick & pad_direction::negative_y) || (buttons & pad_button::down);
                if (!up && !down) return;
                int step_value = 1;
                for (int k = 1; k < 7 - selection; ++k) step_value *= 10;
                const int before = amount;
                if (up) amount = std::min(amount + step_value, amount_max);
                else amount = std::max(amount - step_value, 0);
                if (amount != before) {
                    show_digits(engine, *children.front(), amount, 7 - selection);
                    Packet sound;
                    sound.strings.emplace_back("CURSOR_MOVE");
                    engine.messenger().send(engine, "SOUND", std::nullopt, -1, "PLAY", sound);
                }
                return;
            }
            if (selection == -1 || amount < 1) {
                model(engine, "i_stcursor04", 0, "SQ_CLOSE");
                set_step(0);
                return;
            }
            {
                // (Online the partner's bits can grow while this window is
                // open - its own window takes gifts too and its player picks
                // bits up, SEAMLESS.md 5.3 - so the gift sends what still
                // fits below 9,999,999, and nothing when nothing fits (back
                // to the amount, as an amount of 0); offline the frozen
                // world keeps the bits amount_max came from.)
                auto* other = slot_of(engine, partners[std::size_t(std::clamp(target, 0, int(partners.size()) - 1))]);
                const int given = other ? std::min({amount, 9999999 - other->bits, p->bits}) : 0;
                if (given < 1) {
                    model(engine, "i_stcursor04", 0, "SQ_CLOSE");
                    set_step(0);
                    return;
                }
                switch_line(engine, "STWINFONT29", "font100", false);
                p->bits -= given;
                other->bits += given;
            }
            set_step(3);
            return;
        case 3:
            add_child<ShopSelect00>(engine);
            text_script(engine, "txt_status.lua", 133);
            mark();
            set_step(4);
            return;
        case 4:
            if (!child_done()) return;
            switch_line(engine, "STWINFONT29", "font000", false);
            subwnd(engine, "UPDATE");
            model(engine, "i_stcursor04", 0, "SQ_CLOSE");
            set_step(0);
            return;
        }
    }
};

// beNDMWStatusCtrlBit (8038BD88): sending bits needs a partner.
struct CtrlBit : Window {
    std::vector<int> partners; // +84
    void update(Engine& engine) override {
        if (close_states(engine)) return;
        if (state == 0) {
            partners = other_players(engine, player);
            next_state(1);
            set_sub(partners.empty() ? 0 : 1);
        }
        if (sub == 0) {
            if (step == 0) {
                auto& note = add_child<ShopSelect00>(engine);
                note.remember("STWINFONT29", "font000");
                text_script(engine, "txt_status.lua", 88);
                mark();
                set_step(1);
                return;
            }
        } else if (step == 0) {
            add_child<CtrlSendBit>(engine).partners = partners;
            mark();
            set_step(1);
        }
        if (child_done()) next_state(2);
    }
};

// ---------------------------------------------------------------------------
// beNDMWStatusCtrlFolder (80388B74): Devices / Key Items / Disks / Bits.
// ---------------------------------------------------------------------------
struct CtrlFolder : Window {
    int last_menu{}; // +84
    // Port (the quick equip): the slot window of the device Y chose, and the
    // page and line the Device Folder list opens on again after it.
    std::shared_ptr<Window> quick_window;
    int quick_page{}, quick_line{};
    gear::Layout offered{};
    std::vector<std::uint32_t> offered_bag;
    bool show_mods{};
    std::optional<WeaponRow> weapon_row(const Engine& engine) const override {
        if (state != 1 || sub != 1 || step != 7) return Window::weapon_row(engine);
        // Keep the 3D preview on the proposed hand, not the last bag row.
        const auto* p = player_slot(engine);
        return make_weapon_row(WeaponRow::Place::list, player, 3, 0, 0,
                               [&](int i) { return p ? p->device(offered[std::size_t(i)]) : nullptr; });
    }
    void update(Engine& engine) override {
        if (close_states(engine)) return;
        if (state == 0) {
            add_child<Title04>(engine).mode = 60;
            last_menu = 0;
            next_state(1);
        }
        if (sub == 0) menu(engine);
        else if (sub == 1) devices(engine);
        else page(engine);
    }
    void menu(Engine& engine) {
        if (step == 0) {
            auto& select = add_child<Select01>(engine);
            select.mode = 61;
            select.initial = last_menu;
            select.text(engine, "STWINFONT29", "font000", " ", "LEFT");
            mark();
            set_step(1);
        }
        if (step == 1) {
            if (selection != -1) text_script(engine, "txt_status.lua", selection + 81);
            set_step(2);
            last = selection;
        }
        if (!child_done()) {
            if (selection != -1 && last != selection) set_step(1);
            return;
        }
        if (selection != -1) last_menu = selection;
        if (selection >= 0 && selection <= 3) set_sub(selection + 1);
        else next_state(2);
    }
    void devices(Engine& engine) {
        if (step == 0) {
            auto& list = add_child<DeviceList>(engine);
            list.auto_close = false;
            list.quick_equip = true; // (port)
            mark();
            set_step(1);
        }
        if (step == 1) {
            if (!last) {
                text_script(engine, "txt_status.lua", 43);
                // (Port: the hint names the quick equip.)
                textset(engine, "STWINFONT29", "font100", kQuickEquipHint);
                last = 1;
            }
            auto* list = find_child<DeviceList>();
            if (!list) return;
            if (selection == -1) {
                switch_line(engine, "STWINFONT29", "font100", false);
                list->next_state(2);
                set_step(3);
            } else if (list->state == 1 && list->sub == 2 && list->quick >= 0) {
                quick(engine, *list);
            } else if (list->state == 1 && list->sub == 2) {
                switch_line(engine, "STWINFONT29", "font100", false);
                auto& menu = add_child<DeviceMenu>(engine);
                menu.mode = selection;
                menu.device = selection;
                menu.list = shared_child(list);
                mark();
                set_step(2);
            }
            return;
        }
        if (step == 2) {
            if (!child_done()) return;
            mark();
            selection = 0;
            close_models(engine);
            models.clear();
            clear_lines(engine);
            if (auto* list = find_child<DeviceList>()) {
                list->step = 1;
                list->last = 0;
                set_step(1);
            } else {
                set_step(4);
            }
            return;
        }
        if (step == 3) {
            if (!find_child<DeviceList>()) {
                selection = last_menu;
                set_sub(0);
            }
            return;
        }
        if (step == 4 && child_done()) set_step(0);
        if (step == 5) {
            // "This Item cannot be equipped." until A; then the list gets its
            // cursor back on the same line (as after the item menu).
            if (!child_done()) return;
            switch_line(engine, "STWINFONT29", "font000", false);
            selection = 0; // (the message's cursor wrote its -1 or 0 here)
            if (auto* list = find_child<DeviceList>()) {
                list->step = 1;
                list->last = 0;
            }
            set_step(1);
            return;
        }
        if (step == 7) {
            auto* list = find_child<DeviceList>();
            auto* p = player_slot(engine);
            if (!list || !p) { next_state(2); return; }
            const auto key = engine.pads()[std::size_t(engine.pad_reader_slot(player, player))].buttons.trigger;
            if (key == pad_button::z) {
                show_mods = !show_mods;
                preview(engine, *p);
                return;
            }
            if (!(key & pad_button::b) && key != pad_button::a) return;
            // Another member can give the player an item or the player may
            // take damage during an online preview. Never restore a snapshot.
            if (key == pad_button::a && offered != gear::current(*p)) {
                if (bag(*p) == offered_bag && gear::equip_suggested(engine, player, offered)) {
                    subwnd(engine, "UPDATE");
                } else {
                    Packet sound;
                    sound.strings.emplace_back("CURSOR_NG");
                    engine.messenger().send(engine, "SOUND", std::nullopt, -1, "PLAY", sound);
                }
            }
            offered_bag.clear();
            text_script(engine, "txt_status.lua", 70);
            model(engine, "i_stcursorleft", 0, list->page ? "SQ_SELECT" : "SQ_HIDE");
            model(engine, "i_stcursorright", 0, list->page + 1 < list->pages ? "SQ_SELECT" : "SQ_HIDE");
            list->step = 1;
            list->last = 0;
            selection = 0;
            set_step(1);
            return;
        }
        if (step == 6) {
            // The slot window ran; once the old list has closed too, the
            // Device Folder opens again on the page and line Y was pressed.
            if ((quick_window && quick_window->running) || find_child<DeviceList>()) return;
            quick_window.reset();
            auto& list = add_child<DeviceList>(engine);
            list.auto_close = false;
            list.quick_equip = true;
            list.page = quick_page;
            list.last_line = quick_line;
            selection = 0;
            mark();
            set_step(1);
        }
    }
    static std::vector<std::uint32_t> bag(const GameSystem::PlayerSlot& p) {
        std::vector<std::uint32_t> words;
        for (const auto& d : p.devices) words.push_back(d.pack());
        return words;
    }
    // Reuse the Device Folder frame, twelve original rows and message area.
    // The preview has no live cursor and cannot sell, transfer or sort items.
    void preview(Engine& engine, const GameSystem::PlayerSlot& p) {
        const auto* db = engine.get<DatabaseManager>();
        const auto old = gear::current(p);
        textset(engine, "STWINFONT13", "font000", show_mods ? "Mods" : "Auto Equip");
        textset(engine, "STWINFONT23", "font000", show_mods ? "2" : "1");
        textset(engine, "STWINFONT23", "font001", "2");
        for (int i = 0; i < 12; ++i) {
            const auto* line = DeviceList::lines[i];
            const bool heading = show_mods && (i == 0 || i == 6);
            const int n = show_mods ? i + (i < 6 ? 4 : 3) : i;
            const auto* d = p.device(offered[n]);
            const bool shown = show_mods || i < 5;
            if (shown) {
                std::string name = "---";
                if (heading) name = i == 0 ? "Weapon Mods" : "Core Mods";
                else if (db && d) {
                    name = offered[n] != old[n] ? "\x81\xba" : "\x8a\x71";
                    name += db->text(device_table(*d), d->record, "NAME");
                }
                textset(engine, "STWINFONT14", line, name);
                textctl(engine, "STWINFONT14", line, heading || d ? "DEFAULTCOLOR" : "CANCELCOLOR");
                textset(engine, "STWINFONT16", line, !heading && d && d->favorite ? "F" : " ");
            }
            switch_line(engine, "STWINFONT14", line, shown);
            switch_line(engine, "STWINFONT16", line, shown);
        }
        textset(engine, "STWINFONT29", "font000", offered == old ? "Already equipped." :
                "Equip from your bag?\r\nFavorites first.\r\nOnly free Mod slots are filled.");
        textset(engine, "STWINFONT29", "font100", show_mods ?
                "\x81\xe1 Apply   \x81\xe2 Back   \x81\xe6 Gear" : "\x81\xe1 Apply   \x81\xe2 Back   \x81\xe6 Mods");
    }
    // Port (stage 5 of docs/ROUND_PAUSE_LOADOUT_NOTES.md): Y took a weapon,
    // a board or an accessory (DeviceList::take_quick). One the player
    // cannot use gets the Equipment page's "This Item cannot be equipped."
    // (call 130) over the list; otherwise the list closes and the slot
    // window of its kind opens with it (add_quick_equip).
    void quick(Engine& engine, DeviceList& list) {
        const int device = std::exchange(list.quick, -1);
        if (device == DeviceList::kAutoEquip) {
            const auto* p = player_slot(engine);
            if (!p) { next_state(2); return; }
            offered = gear::suggest(engine, *p);
            offered_bag = bag(*p);
            show_mods = false;
            model(engine, "i_stcursorleft", 0, "SQ_HIDE");
            model(engine, "i_stcursorright", 0, "SQ_HIDE");
            preview(engine, *p);
            set_step(7);
            return;
        }
        switch_line(engine, "STWINFONT29", "font100", false);
        if (!device_usable(engine, player, device)) {
            add_child<ShopSelect00>(engine);
            text_script(engine, "txt_status.lua", 130);
            mark();
            set_step(5);
            return;
        }
        quick_page = list.page;
        quick_line = list.last_line;
        list.next_state(2);
        quick_window = shared_child(&add_quick_equip(*this, engine, device));
        mark();
        set_step(6);
    }
    void page(Engine& engine) {
        if (step == 0) {
            if (sub == 2) add_child<CtrlFlag>(engine);
            else if (sub == 3) add_child<CtrlDisk>(engine);
            else add_child<CtrlBit>(engine);
            mark();
            set_step(1);
        }
        if (child_done()) {
            selection = last_menu;
            set_sub(0);
        }
    }
};

} // namespace

Window& add_folder_page(Window& parent, Engine& engine) { return parent.add_child<CtrlFolder>(engine); }

} // namespace dw4::engine::subwnd
