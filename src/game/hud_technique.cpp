#include "hud_technique.hpp"
#include "technique_skill.hpp"

namespace dw4::game {

value_line::Columns technique_values(int current, int limit, int normal, int critical) {
    return {std::to_string(current) + "/" + std::to_string(limit), "N " + technique_percent(normal), "C " + technique_percent(critical)};
}

const engine::Node* TechniqueHud::collect(const HudContext& hud, std::vector<HudInsert>& inserts) {
    const auto* windows = hud.engine.get<engine::SubWindowManager>();
    const int slot = windows ? windows->techniques_player(hud.engine.view_slot()) : -1;
    if (slot < 0 || slot > 3) return nullptr;
    const auto* sys = hud.engine.get<engine::GameSystem>();
    const auto* db = hud.engine.get<engine::DatabaseManager>();
    if (!sys || !db) return nullptr;
    auto* models = hud.engine.get<engine::ModelCtrlManager>();
    const int view = hud.engine.view_slot();
    const auto name = hud.engine.own_window_open(view) ? "i_stfolder@" + std::to_string(view) : std::string("i_stfolder");
    const auto* frame = models ? models->find(name, 0) : nullptr;
    if (!frame || !frame->node) return nullptr;
    const auto first = inserts.size();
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
            // Keep the text in the extended part of the folder.
            const auto digit = font.glyphs.find(u'0');
            const float room = digit == font.glyphs.end() || line.max_width <= 0 ? 0 : 4 * digit->second.advance;
            value_line::append(anchor, font, columns, {4.5f, 3.4f, 3.4f}, line.max_width + room, false,
                               lines_[used], 0x5445434800ULL + used * 3, inserts);
            ++used;
            return;
        }
    });
    return inserts.size() > first ? frame->node : nullptr;
}

void fit_technique_folder(std::vector<engine::DrawItem>& items, const engine::Node* folder) {
    // SQ_WAZAOPEN is the narrow (names-only) version of the game's folder.
    // Widen just its artwork about the left edge in the presentation list.
    // Text, selection, the simulation's matrices and other panels stay put.
    if (!folder) return;
    const auto widen = engine::translation(146, 0, 0) * engine::scaling(1.58f, 1, 1) * engine::translation(-146, 0, 0);
    for (auto& item : items)
        if (item.owner == folder) item.model = item.model * widen;
}
} // namespace dw4::game
