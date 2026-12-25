#include "dw4/engine/equipment_needs.hpp"

#include "subwnd_windows.hpp"

namespace dw4::engine {

// (Line for line what meets_equipment_requirements asks, subwnd.cpp: the same
// tables, columns and defaults. A change there belongs here too; the test
// over every row, form and level says so.)
std::optional<EquipmentNeeds> equipment_needs(const Engine& engine, int slot, const ItemDevice& device) {
    const auto* db = engine.get<DatabaseManager>();
    const auto* sys = engine.get<GameSystem>();
    if (!db || !sys || slot < 0 || slot >= int(sys->players.size())) return std::nullopt;
    if (device.type < 0 || device.type > 2 || subwnd::DeviceList::unknown(device)) return std::nullopt;
    const char* table = device_table(device);
    const auto& stats = sys->players[std::size_t(slot)].stats;
    const auto& rules = engine.online();
    const bool any = rules.enabled && (rules.present & rules.equip_any & (1u << slot)) != 0;
    EquipmentNeeds needs;
    if (device.type == 0) {
        const auto forms = db->number(table, device.record, "SOUBI");
        if (!forms) return std::nullopt;
        needs.kind = EquipmentNeeds::Kind::skill;
        needs.skill = db->number(table, device.record, "SKILL").value_or(0);
        needs.need = db->number(table, device.record, "SKILLPOINT").value_or(0);
        needs.have = needs.skill >= 0 && needs.skill < int(stats.skill.size()) ? stats.skill[std::size_t(needs.skill)] : 0;
        const int species = playable_forms::weapon_row(stats.species);
        needs.fits = any || (species >= 0 && species < 32 && (std::uint32_t(*forms) & (1u << species)) != 0);
    } else {
        const auto level = db->number(table, device.record, "LVPOINT");
        if (!level) return std::nullopt;
        needs.need = *level;
        needs.have = stats.level;
    }
    needs.met = any || (needs.fits && needs.have >= needs.need);
    return needs;
}

} // namespace dw4::engine
