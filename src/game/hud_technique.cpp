#include "hud_technique.hpp"

namespace dw4::game {
namespace {
// The roll is out of 100000. Keep even a one-in-100000 hit visible.
std::string percent(int chance) {
    chance = std::clamp(chance, 0, 100000);
    std::string value = std::to_string(chance / 1000);
    if (chance % 1000) {
        value += "." + std::to_string(1000 + chance % 1000).substr(1);
        while (value.back() == '0') value.pop_back();
    }
    return value + "%";
}
} // namespace

value_line::Columns technique_values(int current, int limit, int normal, int critical) {
    return {std::to_string(current) + "/" + std::to_string(limit), "N " + percent(normal), "C " + percent(critical)};
}

void TechniqueHud::collect(const HudContext& hud, std::vector<HudInsert>& inserts) {
    const auto* windows = hud.engine.get<engine::SubWindowManager>();
    const int slot = windows ? windows->techniques_player(hud.engine.view_slot()) : -1;
    if (slot < 0 || slot > 3) return;
    const auto* sys = hud.engine.get<engine::GameSystem>();
    const auto* db = hud.engine.get<engine::DatabaseManager>();
    if (!sys || !db) return;
    const auto& p = sys->players[std::size_t(slot)];
    const int limit = engine::GameSystem::skill_limit(p.stats.level);
    std::size_t used = 0;
    value_line::names(hud, [&](const auto& anchor, const auto& font, const auto& line) {
        if (line.layer != "STWINFONT14" || used == lines_.size()) return;
        for (std::size_t i = 0; i < p.wazalist.size() && i < 9; ++i) {
            if (line.name != "font00" + std::to_string(i)) continue;
            const int type = db->number("pcTech", p.wazalist[i], "SKILL").value_or(-1);
            if (type < 6 || type > 8) return;
            const auto columns = technique_values(p.stats.skill[std::size_t(type)], limit,
                                                  engine::fight::skill_up_chance(hud.engine, slot, type, false),
                                                  engine::fight::skill_up_chance(hud.engine, slot, type, true));
            // The techniques list has the room that Skills uses for its
            // four-digit rank on the right (STWINFONT18).
            const auto digit = font.glyphs.find(u'0');
            const float room = digit == font.glyphs.end() || line.max_width <= 0 ? 0 : 4 * digit->second.advance;
            value_line::append(anchor, font, columns, {4.5f, 3.4f, 3.4f}, line.max_width + room, false,
                               lines_[used], 0x5445434800ULL + used * 3, inserts);
            ++used;
            return;
        }
    });
}
} // namespace dw4::game
