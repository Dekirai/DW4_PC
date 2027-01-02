#include "appearance_page.hpp"

#include "dw4/engine/gear_presets.hpp"
#include "host_view.hpp"
#include "presence_data.hpp"
#include "imgui.h"

#include <algorithm>
#include <set>

namespace dw4::game::appearance {
namespace {
std::string design_name(const engine::DatabaseManager& db, int row) {
    if (row < 0) return "Equipped model";
    const engine::ItemDevice weapon{0, row};
    auto text = engine::gear::describe(db, &weapon);
    if (auto pos = text.find("  ["); pos != std::string::npos) text.resize(pos);
    return text;
}

void choose_design(Collection& collection, Book& book, engine::Engine& e, const engine::DatabaseManager& db, int row) {
    const int selected = book.design(row);
    const bool usable = selected < 0 || collection.compatible(e, row, selected);
    if (ImGui::BeginCombo("Appearance", design_name(db, usable ? selected : -1).c_str())) {
        if (ImGui::Selectable("Equipped model", selected < 0)) book.looks[row] = 0;
        std::set<std::string> listed;
        if (usable && selected >= 0) listed.insert(db.text("weapon", selected, "MODEL"));
        for (int i = 0; i < kWeaponCount; ++i) {
            if (!book.learned[i] || !collection.compatible(e, row, i)) continue;
            if (i != selected && !listed.insert(db.text("weapon", i, "MODEL")).second) continue;
            ImGui::PushID(i);
            if (ImGui::Selectable(design_name(db, i).c_str(), i == selected)) book.looks[row] = std::uint16_t(i + 1);
            ImGui::PopID();
        }
        if (listed.empty()) ImGui::TextDisabled("No compatible designs yet.");
        ImGui::EndCombo();
    }
    if (!usable) ImGui::TextWrapped("That model is unavailable. Showing your equipped weapon.");
}
} // namespace

void Page::style(engine::Engine& e, std::vector<engine::DrawItem>& items, engine::ShadowFrame& shadow, const Seats* styles,
                 const engine::PictureOverrides* overrides) {
    if (e.lan_session() || (e.online().enabled && !styles) || e.replay() || e.loading() || !e.stage_active() ||
        !e.presenting() || is_menu_stage(e.stage_name())) return;
    const auto* sys = e.get<engine::GameSystem>();
    const auto* menus = e.get<engine::SubWindowManager>();
    if (!sys || (menus && menus->window_open())) return;
    for (int seat = 0; seat < 4; ++seat) {
        // Gestures and VR supply live arm bones. Keep the weapon finish and
        // tint below, but never overwrite an active pose with an idle one.
        if (overrides && overrides->poses[seat]) continue;
        auto form = carry::form(e, seat);
        if (!form) continue;
        if (styles) {
            const auto& look = (*styles)[seat];
            if (look && matches(*look, *form, equipped(sys->players[seat])))
                carry::apply(e, items, shadow, seat, pose(*look));
        } else if (const auto* book = profile(sys->players[seat])) {
            carry::apply(e, items, shadow, seat, book->poses[*form]);
        }
    }
    apply(e, items, styles != nullptr, styles);
}

void Page::draw(engine::Engine& e, int seat) {
    if (e.lan_session() || e.replay()) {
        ImGui::TextWrapped("Appearance is available offline and in DW4 Online.");
        return;
    }
    const auto* sys = e.get<engine::GameSystem>();
    const auto* db = e.get<engine::DatabaseManager>();
    if (!sys || !db || !e.stage_active() || e.loading() || db->rows("weapon") < kWeaponCount) {
        ImGui::TextWrapped("Load your character to change appearance.");
        return;
    }
    if (e.online().enabled)
        ImGui::TextWrapped("Saved on this device. Other players can see your current look.");
    ImGui::PushID("appearance");
    auto ready = [&](int slot) {
        const auto& p = sys->players[slot];
        return p.joined && p.stats.ready && p.stats.species >= 0 && p.stats.species < engine::extra_forms::count;
    };
    if (seat >= 0 && seat < 4 && ready(seat)) {
        const auto& p = sys->players[seat];
        const auto path = file(folder, p);
        if (auto* book = profile(p)) {
            const auto before = *book;
            auto& color = book->colors[p.stats.species];
            int index = int(color);
            if (ImGui::Combo("Form tint", &index, "Original\0Dusk\0Frost\0Copper\0Jade\0")) color = Tint(index);
            ImGui::Separator();
            if (p.stats.species < engine::extra_forms::first) carry::draw(book->poses[p.stats.species]);
            if (ImGui::Button("Register owned designs"))
                for (int i = 0; i < kWeaponCount; ++i) book->learn(p, i);
            ImGui::TextWrapped("Keep the looks of identified weapons from your folder and bank, even after selling them.");
            const int row = equipped(p);
            if (row >= 0) {
                ImGui::TextWrapped("Equipped   %s", engine::gear::describe(*db, p.device(p.power_socket[0])).c_str());
                choose_design(*this, *book, e, *db, row);
                int style = int(book->finishes[row]);
                if (ImGui::Combo("Finish", &style, "Original\0Blue steel\0Brass\0Quiet pulse\0")) book->finishes[row] = Finish(style);
                ImGui::TextWrapped("Only models with a matching class and grip are listed. These settings apply to all copies of this grade. "
                                   "Damage, element and reach stay the same.");
                if (ImGui::Button("Restore equipped weapon")) {
                    book->looks[row] = 0;
                    book->finishes[row] = Finish::original;
                }
            } else ImGui::TextWrapped("Equip an identified weapon to select its look.");
            if (ImGui::TreeNode("Registered weapons")) {
                bool any = false;
                for (int i = 0; i < kWeaponCount; ++i) {
                    if (!book->learned[i]) continue;
                    ImGui::TextUnformatted(design_name(*db, i).c_str());
                    any = true;
                }
                if (!any) ImGui::TextDisabled("Nothing registered yet.");
                ImGui::TreePop();
            }
            if (*book != before) {
                if (save(path, *book)) failed_.clear();
                else { *book = before; failed_ = path; }
            }
            if (failed_ == path) ImGui::TextWrapped("Could not save your changes. The previous look is still active.");
        } else if (path.empty()) ImGui::TextWrapped("A local character profile is required.");
        else ImGui::TextWrapped("The appearance file could not be read. It has been left untouched.");
    } else ImGui::TextWrapped("Load a Digimon to change appearance.");
    ImGui::PopID();
    ImGui::Separator();
}

} // namespace dw4::game::appearance
