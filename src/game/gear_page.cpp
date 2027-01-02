#include "gear_page.hpp"
#include "online_run.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/weapon_fusion.hpp"
#include "imgui.h"

#include <algorithm>
#include <cstdio>

namespace dw4::game::gear_book {

bool own_character(OnlineRun& run, const engine::gear::Player& p, int slot) {
    const auto* character = run.character();
    if (slot < 0 || slot >= 4 || !p.joined || !p.stats.ready || !p.unique ||
        !character || !character->entered() || character->blocked() || character->foreign() ||
        !character->ended().empty() || character->unique() != p.unique ||
        character->which().box != run.room().box || !run.link().game_started()) return false;
    const auto& s = run.session();
    return s.connected() && !s.replaced() && !s.wrong_box() &&
           (s.mode() == online::Mode::solo || s.mode() == online::Mode::sealed) &&
           s.own_slot() == slot && (s.present() & (1u << slot)) && s.slot_member(slot) == s.member_id();
}

namespace {
using namespace engine::gear;

void compare(const Numbers& before, const Numbers& after, const Numbers& home, bool sync,
             const Numbers& base = {}, const char* baseline = "Now") {
    if (!ImGui::BeginTable("gear-values", sync ? 5 : 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) return;
    for (const char* title : {"Attribute", baseline, "Preview", "Change"}) ImGui::TableSetupColumn(title);
    if (sync) ImGui::TableSetupColumn("At home");
    ImGui::TableHeadersRow();
    auto row = [&](const char* label, int Numbers::*field, bool lower = false) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn(); ImGui::TextUnformatted(label);
        ImGui::TableNextColumn(); ImGui::Text("%d", before.*field);
        ImGui::TableNextColumn(); ImGui::Text("%d", after.*field);
        ImGui::TableNextColumn();
        const int difference = after.*field - before.*field;
        if (difference) ImGui::TextColored((difference > 0) != lower ? ImVec4(.38f, .9f, .73f, 1) : ImVec4(1, .63f, .43f, 1), "%+d", difference);
        else ImGui::TextDisabled("-");
        if (sync) { ImGui::TableNextColumn(); ImGui::Text("%d (%+d)", home.*field, home.*field - base.*field); }
    };
    row("Max HP", &Numbers::hp);
    row("Max MP", &Numbers::mp);
    row("Strength", &Numbers::strength);
    row("Defense", &Numbers::defense);
    row("Wisdom", &Numbers::intelligence);
    row("Spirit", &Numbers::spirit);
    row("Speed", &Numbers::speed);
    row("Critical", &Numbers::critical);
    row("Delay", &Numbers::delay, true);
    ImGui::EndTable();
}

std::string piece(const engine::DatabaseManager& db, const Player& p, int i) {
    if (const auto* d = p.device(i))
        return std::to_string(i + 1) + ". " + describe(db, d) + (d->favorite ? "  *" : "");
    return "Empty";
}

bool private_home(OnlineRun& run, int slot) {
    const auto& s = run.session();
    return !run.leave_prompt && !run.story_held() && s.mode() == online::Mode::solo &&
           s.hub() && !s.in_instance() && s.present() == (1u << slot) &&
           !s.leave_pending() && !s.holding_press() && !s.story_held() && !s.prompt() &&
           !s.follow_prompt() && !s.boss_choice();
}

void contents(const engine::DatabaseManager& db, const Player& p, const Outfit& target, bool expanded) {
    constexpr const char* labels[] = {"Hand", "Weapon 2", "Weapon 3", "Core", "Board"};
    for (int i = 0; i < 5; ++i) ImGui::Text("%s   %s", labels[i], piece(db, p, target.layout[i]).c_str());
    if (ImGui::TreeNodeEx("Installed Mods", expanded ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None)) {
        for (int i = 5; i < 15; ++i)
            ImGui::Text("%s %d   %s", i < 10 ? "Weapon" : "Core", (i % 5) + 1, piece(db, p, target.layout[i]).c_str());
        for (int i = 0; i < 2; ++i)
            if (target.medals[i] >= 0)
                ImGui::Text("Weapon %d medal   %s", i + 2, piece(db, p, target.medals[i]).c_str());
        ImGui::TreePop();
    }
}

void priorities(Page& ui, const Player& p) {
    ImGui::TextWrapped("Drag Mods into priority order. Core fills first, then weapons. Favorites win within each effect.");
    const auto path = order_file(ui.folder, p);
    auto next = ui.order;
    for (int i = 0; i < int(ui.order.size()); ++i) {
        const auto id = ui.order[i];
        ImGui::PushID(id);
        ImGui::BeginDisabled(i == 0);
        if (ImGui::ArrowButton("up", ImGuiDir_Up) && i > 0) std::swap(next[i], next[i - 1]);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(i + 1 == int(ui.order.size()));
        if (ImGui::ArrowButton("down", ImGuiDir_Down) && i + 1 < int(ui.order.size())) std::swap(next[i], next[i + 1]);
        ImGui::EndDisabled();
        ImGui::SameLine();
        const auto label = std::to_string(i + 1) + ". " + mod_names[id];
        ImGui::Selectable(label.c_str());
        if (ImGui::BeginDragDropSource()) {
            ImGui::SetDragDropPayload("DW4_GEAR_MOD", &id, sizeof(id));
            ImGui::TextUnformatted(mod_names[id]);
            ImGui::EndDragDropSource();
        }
        if (ImGui::BeginDragDropTarget()) {
            if (const auto* payload = ImGui::AcceptDragDropPayload("DW4_GEAR_MOD");
                payload && payload->DataSize == int(sizeof(id))) {
                const auto dragged = *static_cast<const std::uint8_t*>(payload->Data);
                const int from = int(std::find(next.begin(), next.end(), dragged) - next.begin());
                if (from >= 0 && from < int(ui.order.size())) {
                    if (from < i) std::rotate(next.begin() + from, next.begin() + from + 1, next.begin() + i + 1);
                    if (from > i) std::rotate(next.begin() + i, next.begin() + from, next.begin() + from + 1);
                }
            }
            ImGui::EndDragDropTarget();
        }
        ImGui::PopID();
    }
    if (ImGui::Button("Reset priority")) next = default_order;
    if (next != ui.order) {
        if (!path.empty() && !save_order(path, next)) ui.notice = "Could not save your Mod priority.";
        else {
            ui.order = next;
            ui.suggested.reset();
            ui.notice = path.empty() ? "Priority changed for this session." : "Mod priority saved for this form.";
        }
    }
}

void comparison(engine::Engine& e, const engine::DatabaseManager& db, const Player& p, int& candidate, int& against) {
    const auto now = current(p);
    auto weapon = [&](int i) {
        const auto* d = p.device(i);
        return d && d->type == 0 && d->record != 276;
    };
    if (!weapon(candidate)) candidate = now[0];
    if (!weapon(candidate)) { ImGui::TextWrapped("Equip an identified weapon first."); return; }
    if (against < 0 || against >= 3 || !weapon(now[against])) against = 0;
    ImGui::TextWrapped("Compare a folder weapon with one of your equipped slots. A star marks a favorite.");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##candidate", piece(db, p, candidate).c_str())) {
        for (int i = 0; i < int(p.devices.size()); ++i) {
            if (!weapon(i)) continue;
            if (ImGui::Selectable(piece(db, p, i).c_str(), i == candidate)) candidate = i;
        }
        ImGui::EndCombo();
    }
    for (int n = 0; n < 3; ++n) {
        if (!weapon(now[n])) continue;
        ImGui::PushID(n);
        ImGui::RadioButton(("Base " + std::to_string(n + 1)).c_str(), &against, n);
        ImGui::SameLine();
        if (ImGui::SmallButton("Preview")) candidate = now[n];
        ImGui::SameLine();
        ImGui::TextUnformatted(piece(db, p, now[n]).c_str());
        ImGui::PopID();
    }
    const auto base = weapon_view(e, p, against, now[against]);
    const auto target = weapon_view(e, p, against, candidate);
    if (!base || !target) { ImGui::TextDisabled("Select two identified weapons."); return; }
    if (ImGui::BeginTable("weapon-details", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
        for (auto heading : {"Weapon", "Skill", "Have / need", "Free Mods", "Inactive"})
            ImGui::TableSetupColumn(heading);
        ImGui::TableHeadersRow();
        auto info = [](const char* side, const WeaponView& v) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(side);
            ImGui::TableNextColumn(); ImGui::TextUnformatted(engine::weapon_skill_name(v.skill));
            ImGui::TableNextColumn(); ImGui::Text("%d / %d", v.trained, v.required);
            ImGui::TableNextColumn(); ImGui::Text("%d / %d", v.free(), v.capacity);
            ImGui::TableNextColumn(); ImGui::Text("%d", v.sleeping);
        };
        info("Base", *base);
        info("Preview", *target);
        ImGui::EndTable();
    }
    if (const auto reason = check(e, p, target->layout); !reason.empty()) {
        ImGui::TextWrapped("%s", reason.c_str());
        return;
    }
    ImGui::TextDisabled("%s", target->switching ? "D-pad switch with shared Mods" : "Replacement with weapon Mods removed");
    const bool sync = p.stats.level_cap > 0;
    if (sync) ImGui::TextWrapped("At home shows full strength and change from the same base without level sync.");
    compare(preview(e, p, base->layout, true), preview(e, p, target->layout, true),
            preview(e, p, target->layout, false), sync, preview(e, p, base->layout, false), "Base");
    ImGui::TextWrapped("Current effects included. Lower attack delay is faster. Preview only.");
}
} // namespace

void Page::select(int i) {
    selected = i;
    const auto& preset = presets[std::size_t(i)];
    if (preset) std::snprintf(name.data(), name.size(), "%s", preset->name.c_str());
    else std::snprintf(name.data(), name.size(), "Set %d", selected + 1);
    notice.clear();
}

void Page::draw(engine::Engine& e, bool remote, int local_seat, std::size_t steps, History& history,
                appearance::Page& looks, OnlineRun* run) {
    using namespace engine::gear;
    auto* sys = e.get<engine::GameSystem>();
    const auto* db = e.get<engine::DatabaseManager>();
    if (!sys || !db || !e.stage_active() || e.loading() || !db->rows("weapon")) {
        ImGui::TextWrapped("Load a character to view equipment. Manage presets in the Main Lobby and Digi-Lab.");
        return;
    }
    remote = remote || run || e.online().enabled || e.lan_session();
    if (remote && (local_seat < 0 || local_seat > 3)) {
        ImGui::TextDisabled("Waiting for your character.");
        return;
    }
    if (remote) seat = local_seat;
    auto ready = [&](int i) {
        const auto& player = sys->players[std::size_t(i)];
        return player.joined && player.stats.ready && player.device(player.power_socket.empty() ? -1 : player.power_socket[0]);
    };
    if (!remote && !ready(seat)) for (int n = 0; n < 4; ++n) if (ready(n)) { seat = n; break; }
    if (!ready(seat)) { ImGui::TextWrapped("Load a character to view equipment."); return; }
    if (!remote) for (int n = 0; n < 4; ++n) if (ready(n)) {
        if (ImGui::RadioButton(("P" + std::to_string(n + 1)).c_str(), seat == n)) seat = n;
        ImGui::SameLine();
    }
    const auto& p = sys->players[std::size_t(seat)];
    if (run && !own_character(*run, p, seat)) {
        previous_seat = -1;
        ImGui::TextWrapped("Waiting for your online character and its first confirmed save.");
        return;
    }
    const auto who = p.stats.species == engine::extra_forms::kuzuhamon ? std::string("Kuzuhamon MM")
                    : db->text("shinka", p.stats.species, "NAME");
    ImGui::Text("%s   Lv. %d", who.c_str(), p.stats.level);
    if (remote && !run) {
        previous_seat = -1;
        ImGui::TextDisabled("Compare only");
        comparison(e, *db, p, candidate, against);
        return;
    }
    if (previous_seat != seat || character != p.unique || form != p.stats.species || previous_folder != folder) {
        character = p.unique; form = p.stats.species; previous_seat = seat;
        previous_folder = folder;
        suggested.reset();
        order = load_order(order_file(folder, p));
        keep_installed = false;
        for (int i = 0; i < kCount; ++i) {
            auto& saved = presets[std::size_t(i)];
            saved = load(file(folder, p, i));
            if (saved && (saved->preset.character != character || saved->preset.form != form)) saved.reset();
        }
        select(0);
        candidate = -1; against = 0;
    }
    ImGui::Separator();
    ImGui::RadioButton("Presets", &page, 0);
    ImGui::SameLine();
    ImGui::RadioButton("Compare", &page, 1);
    ImGui::SameLine();
    ImGui::RadioButton("Appearance", &page, 2);
    ImGui::SameLine();
    ImGui::RadioButton("Auto Equip", &page, 3);
    ImGui::Spacing();
    if (page == 2) { looks.draw(e, seat); return; }
    if (page == 1) { comparison(e, *db, p, candidate, against); return; }
    auto why = availability(e, seat, run != nullptr);
    if (run && why.empty() && !private_home(*run, seat)) why = "Wait for your own character to be ready in the Main Lobby or Digi-Lab.";
    if (!run && (!steps || history.size() >= kMaxActions)) why = "Finish entering the area or visit the other lobby room.";
    if (!why.empty()) ImGui::TextWrapped("%s", why.c_str());
    auto apply = [&](const Outfit& target) {
        if (!why.empty() || target == worn(p)) return;
        notice = equip(e, seat, target, run != nullptr);
        if (!notice.empty()) return;
        if (run) {
            run->character()->kit_applied();
            notice = "Equipped. Online autosave queued.";
        } else {
            history.push_back({std::uint32_t(steps), seat, target});
            notice = "Equipped. Save your character as usual.";
        }
        candidate = -1;
        suggested.reset();
    };
    if (page == 3) {
        ImGui::TextWrapped("F1 Auto Equip uses your local priority for this form. Device Folder keeps its standard rules.");
        if (ImGui::BeginTable("auto-gear", 2, ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableNextColumn();
            priorities(*this, p);
            ImGui::TableNextColumn();
            if (ImGui::Checkbox("Keep installed Mods", &keep_installed)) suggested.reset();
            ImGui::TextWrapped("Uses your folder only. Keeps personal reserve medals with their weapons.");
            ImGui::BeginDisabled(!why.empty());
            if (ImGui::Button("Preview gear") && why.empty()) {
                suggested = suggest_ordered(e, p, order, keep_installed);
                notice.clear();
            }
            if (suggested) {
                const auto target = *suggested;
                const auto error = validate(e, p, target);
                if (!error.empty()) ImGui::TextWrapped("%s", error.c_str());
                else {
                    if (target == worn(p)) ImGui::TextDisabled("Already equipped");
                    else if (ImGui::Button("Auto Equip") && why.empty()) {
                        const auto checked = suggest_ordered(e, p, order, keep_installed);
                        if (checked != target) {
                            suggested = checked;
                            notice = "Gear changed. Check the new preview.";
                        } else apply(target);
                    }
                    contents(*db, p, target, true);
                }
            }
            ImGui::EndDisabled();
            if (!notice.empty()) ImGui::TextWrapped("%s", notice.c_str());
            ImGui::EndTable();
        }
        return;
    }
    ImGui::TextWrapped("Save all three weapons, Core, Board and both sets of Mods for this form. Your items stay in your folder.");
    ImGui::SetNextItemWidth(-1);
    auto label = [&](int i) { return std::to_string(i + 1) + ". " + (presets[i] ? presets[i]->name : "Empty"); };
    if (ImGui::BeginCombo("##set", label(selected).c_str())) {
        for (int i = 0; i < kCount; ++i) if (ImGui::Selectable(label(i).c_str(), selected == i)) select(i);
        ImGui::EndCombo();
    }
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##name", "Set name", name.data(), name.size());
    auto& preset = presets[std::size_t(selected)];
    auto path = file(folder, p, selected);
    if (path.empty()) ImGui::TextDisabled("Unsaved character   /   Session only");
    auto store = [&] {
        Entry entry{name.data(), capture(p)};
        if (auto reason = validate(e, p, worn(p)); !reason.empty()) { notice = reason; return; }
        if (entry.name.find_first_not_of(' ') == std::string::npos ||
            std::any_of(entry.name.begin(), entry.name.end(), [](unsigned char ch){ return ch < 32 || ch >= 127; })) {
            notice = "Use a name with 1 to 32 printable ASCII characters.";
            return;
        }
        if (!path.empty() && !save(path, entry)) { notice = "Could not save this set."; return; }
        preset = entry;
        notice = path.empty() ? "Set saved for this session." : "Set saved for this character and form.";
    };
    ImGui::BeginDisabled(!why.empty());
    if (ImGui::Button(preset ? "Replace with current" : "Save current set")) {
        if (preset) ImGui::OpenPopup("Replace set");
        else store();
    }
    ImGui::EndDisabled();
    if (ImGui::BeginPopup("Replace set")) {
        ImGui::TextUnformatted("Replace this saved set?");
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::SameLine();
        if (ImGui::Button("Replace") && why.empty()) { store(); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    Outfit target;
    if (preset) {
        auto error = resolve(p, preset->preset, target);
        if (error.empty()) error = validate(e, p, target);
        ImGui::SameLine();
        ImGui::BeginDisabled(!why.empty() || !error.empty() || target == worn(p));
        if (ImGui::Button("Equip set") && error.empty()) apply(target);
        ImGui::EndDisabled();
        if (!error.empty()) ImGui::TextWrapped("%s", error.c_str());
        else {
            if (target == worn(p)) ImGui::TextDisabled("Equipped");
            contents(*db, p, target, false);
            if (target != worn(p)) compare(numbers(e, p, true), preview(e, p, target.layout, true), {}, false);
        }
    }
    if (!notice.empty()) ImGui::TextWrapped("%s", notice.c_str());
}
} // namespace dw4::game::gear_book
