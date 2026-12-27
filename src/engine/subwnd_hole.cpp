#include "subwnd_hole.hpp"
#include "form_change.hpp"

#include "dw4/engine/security_hole.hpp"

// The stage's own status frames: there is no txt_shop.lua in a field. In a
// group every cursor, line and action belongs to the member's own scope.
namespace dw4::engine::subwnd {
namespace {

constexpr const char* kList = "STWINFONT14";
constexpr const char* kRight = "STWINFONT16";
constexpr const char* kPages = "STWINFONT23";
constexpr const char* kMessage = "STWINFONT29";

struct HoleWindow final : DeviceList {
    enum class Page { root, items, bits, sell, deposit, withdraw, deposit_bits, withdraw_bits, forms, sale, change };
    Page view = Page::root;
    bool lobby{}, dimmed{};
    int release{}, amount{}, unit = 1;
    int target = -1, chosen = -1;
    std::uint32_t copy{};
    std::vector<int> forms;

    bool devices() const { return view == Page::sell || view == Page::deposit || view == Page::withdraw; }
    bool editing() const { return view == Page::deposit_bits || view == Page::withdraw_bits; }
    std::optional<WeaponRow> weapon_row(const Engine& e) const override {
        return devices() && step ? DeviceList::weapon_row(e) : std::nullopt;
    }
    std::vector<ShownDevice> shown_devices(const Engine& e) const override {
        if (!devices() || !step) return {};
        const auto* items = folder(e);
        if (!items || !running || state != 1) return {};
        return device_page(*items, page, lines, view == Page::sell);
    }
    const PadState& pad(Engine& e) const { return e.pads()[std::size_t(e.pad_reader_slot(player, player))]; }

    void open(Engine& e) {
        if (sub == 0) {
            add_child<Title00>(e);
            set_sub(1);
        } else if (sub == 1) {
            if (model_in(e, "i_stback", 0, "SQ_OPEN")) return;
            layers(e, false);
            dimmed = true;
            add_child<Title02>(e);
            open_model(e, "i_sttitle", 0, "SQ_OPEN", "SQ_CLOSE");
            open_model(e, "i_stfolder", 0, "SQ_AWINONOPEN", "SQ_CLOSE");
            open_model(e, "i_stcursorleft", 0, "SQ_HIDE", "SQ_CLOSE", {-146.0f, 25.0f, 0.0f});
            open_model(e, "i_stcursorright", 0, "SQ_HIDE", "SQ_CLOSE", {85.0f, 25.0f, 0.0f});
            text(e, "STWINFONT12", "font000", lobby ? "Fast Travel" : "Security Hole", "LEFT");
            text(e, "STWINFONT13", "font000", " ", "LEFT");
            for (const char* line : lines) {
                text(e, kList, line, " ", "LEFT");
                text(e, kRight, line, " ", "RIGHT");
            }
            for (int i = 0; i < 2; ++i) text(e, kPages, lines[i], " ", "RIGHT");
            for (int i = 0; i < 3; ++i) text(e, kMessage, lines[i], " ", "LEFT");
            set_sub(2);
        } else if (!model_in(e, "i_messwn", 0, "SQ_STOPEN")) {
            if ((pad(e).buttons.held & hole::kButton) && ++release < 60) return;
            next_state(1);
            set_sub(1);
            show(lobby ? Page::forms : Page::root);
        }
    }
    void show(Page next, int at = 0) {
        view = next;
        bank = view == Page::withdraw;
        page = at / 12;
        selection = at % 12;
        amount = 0;
        unit = 1;
        set_step(0);
    }
    void say(Engine& e, const std::string& a, const std::string& b = " ", const std::string& c = " ") {
        textset(e, kMessage, lines[0], a);
        textset(e, kMessage, lines[1], b);
        textset(e, kMessage, lines[2], c);
    }
    void worn(Engine& e) {
        const int species = form_change::worn_by(*player_slot(e), hovered());
        const auto hint = quick_menus::enabled(e) ? "X favorite" : " ";
        textset(e, kMessage, lines[1], species < 0 ? std::string(hint) : "Worn by " + form_name(*e.get<DatabaseManager>(), species));
    }
    void stats(Engine& e) {
        if (hovered() < 0 || hovered() >= int(forms.size())) return;
        const int species = forms[std::size_t(hovered())];
        const auto values = e.get<GameSystem>()->form_stats(e, player, species);
        auto n = [&](int i) { return std::to_string(values[std::size_t(i)]); };
        const bool current = species == player_slot(e)->stats.species;
        const bool allowed = decide[std::size_t(selection)] != 0;
        say(e, "HP " + n(0) + "   MP " + n(1) + (current ? "   Current" : allowed ? "" : "   No weapon"),
            "STR " + n(2) + "   DEF " + n(3), "INT " + n(4) + "  MND " + n(5) + "  DEX " + n(6));
    }
    int limit(const GameSystem::PlayerSlot& p) const {
        return std::max(0, view == Page::deposit_bits ? std::min(p.bits, 9999999 - p.bank_bits)
                                                     : std::min(p.bank_bits, 9999999 - p.bits));
    }
    void totals(Engine& e) {
        const auto& p = *player_slot(e);
        textset(e, kList, lines[0], std::to_string(amount) + " Bits");
        say(e, "Wallet " + std::to_string(p.bits) + "   Bank " + std::to_string(p.bank_bits),
            "Up or down by " + std::to_string(unit) + "   Left or right changes step", "Y all or none    A transfer    B back");
    }
    void adjust(Engine& e) {
        const auto& buttons = pad(e).buttons;
        const auto keys = buttons.repeat | buttons.trigger;
        const int maximum = limit(*player_slot(e));
        const int before = amount, previous = unit;
        if (buttons.trigger & pad_button::y) amount = quick_menus::all_bits(amount, maximum);
        else if (keys & pad_button::up) amount = std::min(maximum, amount + unit);
        else if (keys & pad_button::down) amount = std::max(0, amount - unit);
        else if (keys & pad_button::left) unit = std::min(1000000, unit * 10);
        else if (keys & pad_button::right) unit = std::max(1, unit / 10);
        if (amount != before || unit != previous) totals(e);
    }

    // One idle cursor for all pages. Keep the line's packed copy until the
    // answer so an intervening staff operation cannot sell a different item.
    std::vector<std::uint32_t> shown;
    void draw(Engine& e) {
        auto& p = *player_slot(e);
        auto* sys = e.get<GameSystem>();
        auto* db = e.get<DatabaseManager>();
        decide.clear();
        shown.clear();
        auto title = [&](const char* name) { textset(e, "STWINFONT13", "font000", std::string(name)); };
        auto row = [&](const std::string& name, bool enabled = true, const std::string& right = " ", const ItemDevice* d = nullptr) {
            const auto* line = lines[decide.size()];
            decide.push_back(enabled ? 1 : 0);
            textset(e, kList, line, name);
            textset(e, kRight, line, right);
            if (d && enabled) {
                const auto color = device_color(*d);
                textctl(e, kList, line, "COLOR", &color);
            } else textctl(e, kList, line, enabled ? "DEFAULTCOLOR" : "CANCELCOLOR");
        };
        auto range = [&](int count) {
            pages = std::max(1, (count + 11) / 12);
            page = std::min(page, pages - 1);
            selection = std::clamp(selection, 0, std::max(0, std::min(11, count - 12 * page - 1)));
        };
        pages = 1;
        if (view == Page::root) {
            title("Services");
            for (const char* label : {"Sell", "Item Bank", "Bits", "Digivolve"}) row(label);
            say(e, e.scenes_scoped() ? "Enemies can still attack you." : "Choose a service.", "A select    B close");
        } else if (view == Page::bits || view == Page::items) {
            title(view == Page::bits ? "Bits" : "Item Bank");
            row("Deposit");
            row("Withdraw");
            say(e, "Wallet " + std::to_string(p.bits) + "   Bank " + std::to_string(p.bank_bits),
                "Folder " + std::to_string(p.devices.size()) + " of 36   Bank " + std::to_string(p.bank_devices.size()) + " of 96");
        } else if (editing()) {
            title(view == Page::deposit_bits ? "Deposit" : "Withdraw");
            row(" ");
            totals(e);
        } else if (devices()) {
            const bool sale = view == Page::sell;
            title(sale ? "Sell" : bank ? "Withdraw" : "Deposit");
            const auto& list = *folder(e);
            const bool full = bank ? p.devices.size() >= GameSystem::kFolderDevices : !sale && p.bank_devices.size() >= GameSystem::kBankDevices;
            range(int(list.size()));
            for (int i = 12 * page; i < int(list.size()) && i < 12 * page + 12; ++i) {
                const auto& d = list[std::size_t(i)];
                const auto price = sale ? quick_menus::quote(e, player, i) : quick_menus::Sale{};
                const bool enabled = sale ? price.allowed : !full && (bank || (!d.flag && sys->device_may_leave(e, player, i, true)));
                const std::string prefix = d.flag ? "\x81\xba" : "\x8a\x71";
                row(prefix + db->text(device_table(d), d.record, "NAME"), enabled,
                    d.favorite ? "F" : sale ? std::to_string(price.price) : " ", &d);
                shown.push_back(d.pack());
            }
            if (list.empty()) row("Empty", false);
            say(e, full ? (bank ? "Device Folder full" : "Item Bank full") :
                    sale ? "Wallet " + std::to_string(p.bits) + " Bits" :
                    "Folder " + std::to_string(p.devices.size()) + " of 36   Bank " + std::to_string(p.bank_devices.size()) + " of 96",
                quick_menus::enabled(e) ? (bank ? "X favorite    Y sort" : "X favorite") : " ", "A select    B back");
            if (sale) worn(e);
        } else if (view == Page::forms) {
            title("Digivolve");
            forms.clear();
            for (int i = 0; i < extra_forms::count; ++i)
                if (playable_forms::reached(e, player, p, i)) forms.push_back(i);
            range(int(forms.size()));
            for (int i = 12 * page; i < int(forms.size()) && i < 12 * page + 12; ++i) {
                const int species = forms[std::size_t(i)];
                row(form_name(*db, species), species != p.stats.species && sys->weapon_usable(e, player, species),
                    "Lv " + std::to_string(p.base_level[std::size_t(species)]));
            }
            if (forms.empty()) {
                row("Empty", false);
                say(e, "No available form.");
            } else stats(e);
        } else {
            const bool sale = view == Page::sale;
            title(sale ? "Sell?" : "Digivolve?");
            row("Yes");
            row("No");
            if (sale) {
                const auto d = ItemDevice::unpack(copy);
                say(e, db->text(device_table(d), d.record, "NAME"), "Sell for " + std::to_string(device_price(*db, d, false)) + " Bits?");
            } else say(e, form_name(*db, forms[std::size_t(target)]), "Keep the current share of HP and MP.");
        }
        for (std::size_t i = 0; i < 12; ++i) {
            switch_line(e, kList, lines[i], i < decide.size());
            switch_line(e, kRight, lines[i], i < decide.size());
        }
        textset(e, kPages, lines[0], std::to_string(page + 1));
        textset(e, kPages, lines[1], std::to_string(pages));
        last = selection;
    }

    bool same(Engine& e, int index, std::uint32_t word) const {
        const auto& list = *folder(e);
        return index >= 0 && index < int(list.size()) && list[std::size_t(index)].pack() == word;
    }
    void move_item(Engine& e, int at) {
        auto& p = *player_slot(e);
        auto d = (*folder(e))[std::size_t(at)];
        if (d.type == 3) d.rank = 0;
        if (bank) {
            if (p.devices.size() >= GameSystem::kFolderDevices) return;
            p.devices.push_back(d);
            p.bank_devices.erase(p.bank_devices.begin() + at);
        } else {
            if (p.bank_devices.size() >= GameSystem::kBankDevices || d.flag || !e.get<GameSystem>()->device_may_leave(e, player, at, true)) return;
            p.bank_devices.push_back(d);
            p.remove_device(at);
        }
    }
    void pick(Engine& e) {
        const bool back = selection < 0;
        if (!back && (selection >= int(decide.size()) || !decide[std::size_t(selection)])) {
            show(view, std::max(0, hovered()));
            return;
        }
        if (view == Page::root) {
            static constexpr Page services[]{Page::sell, Page::items, Page::bits, Page::forms};
            if (back) next_state(2);
            else show(services[selection]);
        } else if (view == Page::bits || view == Page::items) {
            const bool bits = view == Page::bits;
            if (back) show(Page::root, bits ? 2 : 1);
            else if (bits) show(selection ? Page::withdraw_bits : Page::deposit_bits);
            else show(selection ? Page::withdraw : Page::deposit);
        } else if (editing()) {
            auto& p = *player_slot(e);
            const bool withdraw = view == Page::withdraw_bits;
            if (!back && amount > 0 && amount <= limit(p)) {
                p.bits += withdraw ? amount : -amount;
                p.bank_bits += withdraw ? -amount : amount;
                if (withdraw) p.stowed_bits = std::max(0, p.stowed_bits - amount);
            }
            show(Page::bits, withdraw ? 1 : 0);
        } else if (devices()) {
            if (back) {
                if (view == Page::sell) show(Page::root);
                else show(Page::items, bank ? 1 : 0);
                return;
            }
            target = hovered();
            copy = shown[std::size_t(selection)];
            if (!same(e, target, copy)) show(view, target);
            else if (view == Page::sell) show(Page::sale);
            else {
                move_item(e, target);
                show(view, target);
            }
        } else if (view == Page::sale) {
            if (selection == 0 && same(e, target, copy)) quick_menus::sell(e, player, target);
            show(Page::sell, target);
        } else if (view == Page::forms) {
            if (back) {
                if (lobby) next_state(2);
                else show(Page::root, 3);
            } else {
                target = hovered();
                show(Page::change);
            }
        } else if (selection == 0) {
            chosen = forms[std::size_t(target)];
            next_state(2);
        } else show(Page::forms, target);
    }
    void list(Engine& e) {
        if (step == 0) {
            draw(e);
            model(e, "i_stcursorleft", 0, page > 0 ? "SQ_SELECT" : "SQ_HIDE");
            model(e, "i_stcursorright", 0, page < pages - 1 ? "SQ_SELECT" : "SQ_HIDE");
            auto& cursor = add_child<SelectE1>(e);
            cursor.initial = selection;
            cursor.position = {-121.0f, 128.0f, 0.0f};
            cursor.count = int(decide.size());
            cursor.enabled = decide;
            mark();
            set_step(1);
            return;
        }
        if (child_done()) {
            pick(e);
            return;
        }
        auto* cursor = find_child<SelectE1>();
        if (!cursor || selection < 0 || selection >= int(decide.size())) return;
        Packet busy;
        e.messenger().send(e, "SELECTCTRL", cursor->cursor, player, "ISFO2TOP", busy);
        if (busy.bools.empty() || busy.bools[0]) return;
        if (editing()) {
            adjust(e);
            return;
        }
        if (last != selection) {
            if (view == Page::forms) stats(e);
            else if (view == Page::sell) worn(e);
            last = selection;
            return;
        }
        if (devices() && quick_menus::enabled(e)) {
            const bool sort = bank && (pad(e).buttons.trigger & pad_button::y);
            const bool current = selection < int(shown.size()) && same(e, hovered(), shown[std::size_t(selection)]);
            if (sort || (current && take_favorite(e))) {
                if (sort) quick_menus::sort_bank(*player_slot(e));
                draw(e);
                if (cursor->count == int(decide.size())) cursor->refresh_enabled(e, decide);
                else {
                    cursor->count = int(decide.size());
                    cursor->enabled = decide;
                    cursor->next_state(4);
                }
                return;
            }
        }
        if (turn(e, false) || turn(e, true)) {
            selection = 0;
            draw(e);
            cursor->next_state(4);
            cursor->count = int(decide.size());
            cursor->enabled = decide;
        }
    }
    void update(Engine& e) override {
        if (state < 2 && (!e.get<DatabaseManager>() || (lobby ? !hole::lobby_available(e) : !hole::on_pad(e, player))))
            next_state(2);
        if (state == 2) {
            for (const char* line : lines) textctl(e, kList, line, "DEFAULTCOLOR");
            if (const auto* cursor = find_child<SelectE1>()) {
                Packet remove;
                e.messenger().send(e, "SELECTCTRL", cursor->cursor, player, "REMOVE", remove);
            }
            if (dimmed) layers(e, true);
            dimmed = false;
        }
        if (close_states(e)) selection = running ? -1 : chosen;
        else if (state == 0) open(e);
        else list(e);
    }
};
} // namespace

std::unique_ptr<Window> make_hole_window(bool lobby) {
    auto window = std::make_unique<HoleWindow>();
    window->lobby = lobby;
    return window;
}
} // namespace dw4::engine::subwnd
