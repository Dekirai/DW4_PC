#include "dw4/engine/quick_menus.hpp"
#include "form_change.hpp"

#include <algorithm>

namespace dw4::engine::quick_menus {

bool window_model(std::string_view name) {
    // A member's own copy in a dungeon has the same clock as its original.
    name = Engine::own_copy_source(name);
    if (name.starts_with("j_sh"))
        return name == "j_shback" || name == "j_shbase" || name == "j_shbooster" || name == "j_shcard00" ||
               name == "j_shcardcursor" || name == "j_shcardwin" || name == "j_shwin";
    if (!name.starts_with("i_")) return false;
    if (name.starts_with("i_stcursor") || name == "i_stmenu01" || name == "i_stmenu02") return true;
    return name == "i_messcr" || name == "i_messky" || name == "i_messwn" ||
           name == "i_staccount" || name == "i_stback" || name == "i_stbase" || name == "i_stdigiface" ||
           name == "i_stfolder" || name == "i_stmesscr" || name == "i_stmessky" || name == "i_stpocket" ||
           name == "i_stsoubi" || name == "i_sttitle";
}

void advance(Engine& engine, ActionManager::ActionRam& ram) {
    if (!window_model(ram.info_name)) return;
    // Keep scale at one. The combiner also applies that scale to its motion,
    // so doubling the scale itself would speed a motion up twice.
    const auto extra = static_cast<std::uint64_t>(engine.frame_delta());
    auto tick = [extra](NodeTimer& clock) {
        if (clock.scale != 0) clock.bias = static_cast<std::int64_t>(static_cast<std::uint64_t>(clock.bias) + extra);
    };
    tick(ram.node_clock);
    if (auto wait = ram.timers.find("WAIT"); wait != ram.timers.end()) tick(wait->second);
}

Sale quote(Engine& engine, int player, int index) {
    auto* sys = engine.get<GameSystem>();
    auto* db = engine.get<DatabaseManager>();
    if (!sys || !db || player < 0 || player >= int(sys->players.size())) return {};
    const auto* device = sys->players[std::size_t(player)].device(index);
    if (!device) return {};
    const int price = device_price(*db, *device, false);
    // The ten starting weapons may be sold even for zero Bits.
    const bool start = device->type == 0 && device->record != 276 && db->number("weapon", device->record, "ISHAKAI").value_or(1) == 0;
    return {price, !device->flag && (price > 0 || (start && price == 0)) && sys->device_may_leave(engine, player, index)};
}

bool sell(Engine& engine, int player, int index) {
    const auto sale = quote(engine, player, index);
    if (!sale.allowed) return false;
    auto& p = engine.get<GameSystem>()->players[std::size_t(player)];
    const int credited = std::min(sale.price, 9999999 - p.bits);
    p.bits += credited;
    engine.record_bits_earned(player, credited);
    p.remove_device(index);
    return true;
}

Sale Merchant::offer(Engine& engine, int player, Service service, int at) const {
    auto* sys = engine.get<GameSystem>();
    if (!sys || player < 0 || player >= int(sys->players.size())) return {};
    const auto& p = sys->players[std::size_t(player)];
    if (service == Service::buyback) {
        if (!item(at)) return {};
        const int price = receipts_[std::size_t(at)].paid;
        return {price, p.bits >= price && p.devices.size() < GameSystem::kFolderDevices};
    }
    const auto* d = p.device(at);
    if (!d) return {};
    // Both the packed flag and the slot lists must say that the copy is free.
    for (const auto* slots : {&p.power_socket, &p.power_pocket, &p.main_slot, &p.main_pocket, &p.sub_slot})
        if (std::find(slots->begin(), slots->end(), at) != slots->end()) return {};
    if (service == Service::salvage) {
        const int grade = device_grade(*d);
        return {grade, grade > 0 && !d->flag && p.xdata >= 0 && p.xdata <= 9999 - grade &&
                       form_change::worn_by(p, at) < 0 && sys->device_may_leave(engine, player, at)};
    }
    const auto sale = quote(engine, player, at);
    if (p.bits < 0 || p.bits > 9999999) return {};
    const int paid = std::min(sale.price, 9999999 - p.bits);
    return {paid, sale.allowed && !full() && (paid > 0 || sale.price == 0)};
}

bool Merchant::confirm(Engine& engine, int player, Service service, int at, std::uint32_t shown, int amount) {
    // Staff actions can change a slot or the wallet while the question is open.
    const auto current = offer(engine, player, service, at);
    if (!current.allowed || current.price != amount) return false;
    auto& p = engine.get<GameSystem>()->players[std::size_t(player)];
    const auto* d = service == Service::buyback ? item(at) : p.device(at);
    if (!d || d->pack() != shown) return false;
    if (service == Service::buyback) {
        p.devices.push_back(*d);
        p.bits -= amount;
        receipts_.erase(receipts_.begin() + at);
    } else {
        if (service == Service::sell) {
            receipts_.insert(receipts_.begin(), Receipt{*d, amount});
            p.bits += amount;
        } else {
            p.xdata += amount;
        }
        p.remove_device(at);
    }
    return true;
}

void Merchant::finish(Engine& engine, int player) {
    // Sales undone at this shop must not count towards Bits quests.
    for (const auto& receipt : receipts_) engine.record_bits_earned(player, receipt.paid);
    receipts_.clear();
}

} // namespace dw4::engine::quick_menus
