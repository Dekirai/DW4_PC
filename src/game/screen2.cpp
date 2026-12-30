#include "screen2.hpp"

#include "app_paths.hpp"
#include "gesture_ui.hpp"
#include "host_view.hpp"
#include "menu_choices.hpp"
#include "menu_ops.hpp"
#include "overhead_labels.hpp"
#include "presence_data.hpp"
#include "timed_hud.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <imgui.h>
#include "look_draw.hpp"
#include "online/website.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <string>

// (screen2.hpp says what the panels are; the lower screen's own frame is
// Android's: screen2_android.cpp.)

namespace dw4::game {

Screen2Status screen2_status(engine::Engine& engine, const OverheadLabels& labels, int own_slot, bool techniques) {
    Screen2Status status;
    const auto* sys = engine.get<engine::GameSystem>();
    const std::string stage = engine.stage_name();
    status.loading = engine.loading();
    status.game = sys && !stage.empty() && !is_menu_stage(stage);
    if (!status.game) return status;
    if (const auto* area = find_area(stage)) status.area = area_display_name(*area);
    status.difficulty = difficulty_name(sys->difficulty);
    for (int slot = 0; slot < 4; ++slot) {
        const auto& player = sys->players[std::size_t(slot)];
        if (!player.joined) continue;
        Screen2Player p;
        p.slot = slot;
        p.own = slot == own_slot;
        if (const auto& slots = labels.slot_members()) p.style = (*slots)[std::size_t(slot)].style;
        // (Release 0.2.6: online the account name, as the member's tag shows it; offline couch co-op and LAN the save's.)
        p.name = online_member_name(slot, ascii_player_name(player.name), labels.slot_members() ? &*labels.slot_members() : nullptr);
        if (p.own && !labels.own_name().empty()) p.name = labels.own_name();
        const FormInfo* form = player.stats.ready ? form_by_species(player.stats.species) : nullptr;
        if (!form) form = form_by_model(player.digimon);
        if (form) p.form = form->name;
        p.level = player.stats.fight_level();
        p.own_level = player.stats.lowered() ? player.stats.level : 0;
        p.hp = player.hp;
        p.max_hp = player.max_hp;
        p.mp = player.mp;
        p.max_mp = player.max_mp;
        p.exp = player.stats.exp;
        p.next_exp = player.stats.next_exp;
        p.bits = player.bits;
        if (techniques && p.own && player.stats.ready && !status.loading) {
            const auto& stats = player.stats;
            const int limit = engine::GameSystem::skill_limit(stats.level);
            for (int type = 6; type <= 8; ++type) {
                p.techniques[std::size_t(type - 6)] = {
                    stats.skill[std::size_t(type)], limit, engine::fight::skill_up_chance(engine, slot, type, false),
                    engine::fight::skill_up_chance(engine, slot, type, true), stats.fight_skill(type)};
            }
        }
        status.party.push_back(std::move(p));
    }
    // The online members the name tags know (seamless co-op: another
    // machine's players in this stage, from their presence).
    for (const auto& remote : labels.remote_players()) {
        if (remote.stage != stage) continue;
        Screen2Player p;
        p.name = remote.name.empty() ? std::string("Online player") : remote.name;
        p.style = remote.style;
        if (const FormInfo* form = form_by_species(remote.species)) p.form = form->name;
        p.level = remote.level;
        p.hp = remote.hp;
        p.max_hp = remote.max_hp;
        p.mp = remote.mp;
        p.max_mp = remote.max_mp;
        p.where = remote.busy ? "in a menu" : "here";
        status.party.push_back(std::move(p));
    }
    return status;
}

namespace {

// A bar with its numbers ("HP 120 / 150"), in `colour`.
void stat_bar(const char* name, int value, int maximum, ImU32 colour) {
    const float fraction = maximum > 0 ? std::clamp(float(value) / float(maximum), 0.0f, 1.0f) : 0.0f;
    char text[64];
    std::snprintf(text, sizeof text, "%s %d / %d", name, value, maximum);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, colour);
    ImGui::ProgressBar(fraction, ImVec2(-1.0f, 0.0f), text);
    ImGui::PopStyleColor();
}

// HP green, yellow below half, red below a quarter.
ImU32 hp_colour(int hp, int max_hp) {
    const float f = max_hp > 0 ? float(hp) / float(max_hp) : 0.0f;
    if (f < 0.25f) return IM_COL32(214, 72, 64, 255);
    if (f < 0.5f) return IM_COL32(222, 180, 60, 255);
    return IM_COL32(76, 176, 92, 255);
}

void skill_progress(const Screen2Player& player) {
    if (player.techniques.front().limit <= 0) return;
    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.56f, 0.87f, 1.0f, 1.0f), "MP skills");
    ImGui::SameLine();
    ImGui::TextDisabled("Chance per hit");
    constexpr const char* names[] = {"Blast", "Heal", "Force"};
    const float minimum = ImGui::CalcTextSize("Force   9999/9999   99.999%   99.999%").x + 8 * ImGui::GetStyle().CellPadding.x;
    const bool wide = ImGui::GetContentRegionAvail().x >= minimum;
    if (wide && ImGui::BeginTable("skills", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Skill", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        for (const char* title : {"Rank / Max", "Normal", "Critical"})
            ImGui::TableSetupColumn(title, ImGuiTableColumnFlags_WidthStretch, 1.15f);
        ImGui::TableHeadersRow();
        for (std::size_t i = 0; i < player.techniques.size(); ++i) {
            const auto& s = player.techniques[i];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(names[i]);
            ImGui::TableNextColumn();
            ImGui::Text("%d/%d", s.current, s.limit);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(technique_percent(s.normal).c_str());
            ImGui::TableNextColumn();
            ImGui::TextColored(ImVec4(1, 0.88f, 0.55f, 1), "%s", technique_percent(s.critical).c_str());
        }
        ImGui::EndTable();
    } else if (!wide) {
        for (std::size_t i = 0; i < player.techniques.size(); ++i) {
            const auto& s = player.techniques[i];
            ImGui::Text("%s  %d/%d", names[i], s.current, s.limit);
            ImGui::TextWrapped("Normal %s   Critical %s", technique_percent(s.normal).c_str(), technique_percent(s.critical).c_str());
        }
    }
    for (std::size_t i = 0; i < player.techniques.size(); ++i) {
        const auto& s = player.techniques[i];
        if (s.effective < s.current) ImGui::TextDisabled("%s in combat: %d", names[i], s.effective);
    }
}

void challenge_panel(const TimedDisplay& run) {
    ImGui::SeparatorText(run.title.data());
    const auto blue = ImVec4(0.56f, 0.87f, 1.0f, 1.0f);
    const auto gold = ImVec4(1, 0.88f, 0.55f, 1);
    ImGui::TextColored(gold, "Time  %s", timed_text(run.elapsed).c_str());
    const auto difference = [&](std::int64_t elapsed, std::int64_t best) {
        const auto color = best <= 0 || elapsed / 10 == best / 10 ? blue :
            elapsed < best ? ImVec4(0.52f, 0.95f, 0.67f, 1) : ImVec4(1, 0.69f, 0.60f, 1);
        ImGui::TextColored(color, "%s", timed_delta(elapsed, best).c_str());
    };
    if (run.best) {
        ImGui::Text("Previous best  %s", timed_text(run.best).c_str());
        if (run.finished) difference(run.elapsed, run.best);
    } else ImGui::TextDisabled("No previous device best");
    if (!run.rows) return;

    // A wide lower screen fits four columns. A phone or a narrow desktop
    // overlay gets stacked lines. Show the newest fight first in either case.
    const auto number = ImGui::CalcTextSize("+0000:00.00").x + 2 * ImGui::GetStyle().CellPadding.x;
    const bool wide = ImGui::GetContentRegionAvail().x > ImGui::CalcTextSize("MaloMyotismon  ").x + 3 * number;
    if (wide) {
        if (!ImGui::BeginTable("challenge_splits", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) return;
        ImGui::TableSetupColumn("Fight", ImGuiTableColumnFlags_WidthStretch);
        for (const char* title : {"Time", "Best", "Difference"})
            ImGui::TableSetupColumn(title, ImGuiTableColumnFlags_WidthFixed, number);
        ImGui::TableHeadersRow();
    }
    for (int i = run.rows - 1; i >= 0; --i) {
        const auto& row = run.splits[i];
        const auto best = row.best ? timed_text(row.best) : "--";
        if (wide) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
        } else ImGui::Spacing();
        ImGui::TextColored(row.done ? blue : gold, "%.*s", int(row.name.size()), row.name.data());
        if (wide) {
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(timed_text(row.elapsed).c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(best.c_str());
            ImGui::TableNextColumn();
        } else {
            ImGui::TextWrapped("Time  %s    Best  %s", timed_text(row.elapsed).c_str(), best.c_str());
        }
        if (row.done) difference(row.elapsed, row.best);
        else ImGui::TextDisabled("In progress");
    }
    if (wide) ImGui::EndTable();
}

void status_panel(const Screen2Status& status, const RoomLive* live) {
    ImGui::PushTextWrapPos(0.0f);
    if (!status.game) {
        ImGui::TextUnformatted("No game is running.");
        ImGui::TextDisabled("The party's form, level, HP and MP show here once you play (after Game Start or Call Digimon).");
        ImGui::PopTextWrapPos();
        return;
    }
    if (status.challenge && !status.challenge->title.empty()) challenge_panel(*status.challenge);
    ImGui::TextUnformatted(status.loading ? "Loading..." : status.area.empty() ? "In the game" : status.area.c_str());
    if (!status.difficulty.empty()) ImGui::TextDisabled("Difficulty: %s", status.difficulty.c_str());
    ImGui::Spacing();
    for (const auto& p : status.party) {
        ImGui::PushID(p.slot >= 0 ? p.slot : 100 + int(&p - status.party.data()));
        ImGui::SeparatorText(p.slot >= 0 ? ("Player " + std::to_string(p.slot + 1)).c_str() : "Online");
        {
            online::look::Name badge(p.own && live && live->active ? live->own_style : p.style);
            if (p.own) ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "%s", p.name.c_str());
            else ImGui::TextUnformatted(p.name.c_str());
        }
        std::string info = p.form.empty() ? "" : p.form + "  ";
        info += level_label(p.level, p.own_level);
        if (!p.where.empty()) info += "  (" + p.where + ")";
        const float left = ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x;
        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        if (left + ImGui::CalcTextSize(info.c_str()).x <= right) ImGui::SameLine();
        ImGui::TextDisabled("%s", info.c_str());
        stat_bar("HP", p.hp, p.max_hp, hp_colour(p.hp, p.max_hp));
        stat_bar("MP", p.mp, p.max_mp, IM_COL32(74, 128, 214, 255));
        if (p.exp >= 0 && p.next_exp > 0) {
            if (p.bits >= 0) ImGui::TextDisabled("EXP %d (next level at %d)   %d bits", p.exp, p.next_exp, p.bits);
            else ImGui::TextDisabled("EXP %d (next level at %d)", p.exp, p.next_exp);
        } else if (p.bits >= 0) {
            ImGui::TextDisabled("%d bits", p.bits);
        }
        skill_progress(p);
        ImGui::PopID();
    }
    if (status.party.empty()) ImGui::TextDisabled("No player has joined yet.");
    ImGui::PopTextWrapPos();
}

const char* visibility_name(int visibility) {
    static const char* names[] = {"Public", "Friends", "Private"};
    return names[std::clamp(visibility, 0, 2)];
}

// The Online panel: what this machine knows (nothing is sent while it is only
// looked at; "Connect" opens the lobby as the title's Online entry would).
void online_panel(const Screen2Online& online, Screen2Place place, Screen2Menu* menu) {
    ImGui::PushTextWrapPos(0.0f);
    const auto offline = [](const char* why) {
        ImGui::TextColored(ImVec4(0.75f, 0.75f, 0.8f, 1.0f), "Offline");
        if (why && *why) ImGui::TextDisabled("%s", why);
    };
    // The page with the account screens: the F1 menu's Online tab (here on
    // the lower screen; the overlay names it).
    const auto online_page = [&](const char* label) {
        if (menu) {
            if (ImGui::Button(label)) {
                menu->ask = menu->here || !menu->open ? Screen2Menu::Ask::open : Screen2Menu::Ask::move_here;
                menu->tab = "Online";
            }
        } else {
            ImGui::TextDisabled("F1 > Online: log in, the world, the instance.");
        }
    };
    if (!online.direct.empty()) {
        ImGui::SeparatorText("Direct session");
        ImGui::TextUnformatted(online.direct.c_str());
    }
    auto* lobby = online.lobby;
    if (!lobby) {
        if (online.direct.empty()) offline("This run has no online screens.");
        ImGui::PopTextWrapPos();
        return;
    }
    ImGui::SeparatorText("Lobby");
    // (The reasons in F1 > Online's order: Android's refusal first, then the
    // server's state; the PC's CPU refusal once logged in.)
    if (online_refusal_first() && !lobby->refusal().empty()) {
        offline(lobby->refusal().c_str());
    } else if (!lobby->opened()) {
        offline("Not connected: nothing is sent to the server until you connect.");
        if (ImGui::Button("Connect")) lobby->open();
    } else if (lobby->gate() != online::Gate::open) {
        offline(lobby->gate_text().c_str());
        if (lobby->gate() == online::Gate::unreachable && ImGui::Button("Try again")) lobby->open();
    } else if (!lobby->logged_in()) {
        ImGui::TextUnformatted("Connected, not logged in.");
        online_page("Log in...");
    } else {
        ImGui::Text("Logged in as %s", lobby->account().c_str());
        if (!lobby->refusal().empty())
            ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "%s", lobby->refusal().c_str()); // (it names the machine itself)
        if (const auto& counts = lobby->world_counts())
            ImGui::TextDisabled("Online now: %d players, %d instances", counts->players, counts->instances);
        if (const auto& friends = lobby->friends_online())
            ImGui::TextDisabled("Friends online: %d", *friends);
        else
            ImGui::TextDisabled("Friends online: not known yet");
        if (!lobby->in_world()) {
            ImGui::TextDisabled("%s", lobby->play_label().c_str());
            online_page("Play...");
            // (Release 0.4.0: the page itself opens where the menu is shown, by touch too.)
            if (menu && lobby->shows_boxes() && ImGui::Button("Your characters...")) {
                if (!lobby->busy()) lobby->go(online::Screen::characters);
                menu->ask = menu->here || !menu->open ? Screen2Menu::Ask::open : Screen2Menu::Ask::move_here;
                menu->tab = "Online";
            }
        }
    }
    if (lobby->busy() && !lobby->busy_text().empty()) ImGui::TextDisabled("%s", lobby->busy_text().c_str());
    if (!lobby->error().empty()) ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "%s", lobby->error().c_str());
    // The running instance (the relay's INSTANCE_INFO).
    if (const RoomLive* live = online.live; live && live->active) {
        if (live->own_style & dw4::game::online::look::extras) {
            const auto text = "Look: " + dw4::game::online::look::label(live->own_style) + " (website)";
            if (ImGui::Button(text.c_str())) dw4::game::online::open_website(dw4::game::online::WebPage::look, {});
        }
        ImGui::SeparatorText("Instance");
        if (live->wid == 0) ImGui::TextUnformatted("Your home instance");
        else if (live->is_host) ImGui::Text("Your instance (%s)", visibility_name(live->visibility));
        else ImGui::Text("%s's instance (%s)", live->host_name.c_str(), visibility_name(live->visibility));
        ImGui::TextDisabled("Slot %d, %s, input delay %d%s", live->own_slot + 1, live->mode.c_str(), live->delay,
                            live->in_game ? "" : ", at the title");
        if (!live->story.empty()) ImGui::TextDisabled("%s", live->story.c_str());
        if (!live->members.empty() &&
            ImGui::BeginTable("members", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
            ImGui::TableSetupColumn("Player");
            ImGui::TableSetupColumn("Where");
            ImGui::TableSetupColumn("Lv");
            ImGui::TableSetupColumn("HP");
            ImGui::TableHeadersRow();
            for (const auto& m : live->members) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                const bool own = m.member == live->member;
                {
                    dw4::game::online::look::Name badge(m.style);
                    if (own) ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "%s", m.name.c_str());
                    else ImGui::TextUnformatted(m.name.c_str());
                    if (m.owner) {
                        ImGui::SameLine();
                        ImGui::TextDisabled("(host)");
                    }
                    if (!m.connected || m.lagging) {
                        ImGui::SameLine();
                        ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "%s", m.connected ? "lagging" : "away");
                    }
                }
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(area_line(m.stage).c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%d", m.level);
                ImGui::TableNextColumn();
                if (m.max_hp > 0) ImGui::Text("%d / %d", m.hp, m.max_hp);
                else ImGui::TextDisabled("-");
            }
            ImGui::EndTable();
        }
        if (place == Screen2Place::lower) online_page("Instance page...");
    }
    ImGui::PopTextWrapPos();
}

void menu_panel(Screen2Menu& menu) {
    if (menu.open && menu.here && menu.own_chrome) {
        // (The console menu: its own header, close button and scrolling.)
        if (menu.draw) menu.draw();
        return;
    }
    if (menu.open && menu.here) {
        if (ImGui::Button("Close the menu")) menu.ask = Screen2Menu::Ask::close;
        if (menu.pauses) {
            ImGui::SameLine();
            ImGui::TextDisabled("(the game is paused)");
        }
        if (menu.draw) menu.draw();
        return;
    }
    ImGui::PushTextWrapPos(0.0f);
    if (menu.open) {
        ImGui::TextUnformatted("The menu is open on the top screen.");
        if (menu.own_chrome) {
            // (The console menu: a target as large as "Open the menu", at
            // least 48 u high, for a finger on the lower screen.)
            const float width = ImGui::GetContentRegionAvail().x;
            if (ImGui::Button("Show it here", ImVec2(width, std::max(ImGui::GetFrameHeight() * 2.0f, ui_px(48.0f))))) menu.ask = Screen2Menu::Ask::move_here;
        } else if (ImGui::Button("Show it here")) {
            menu.ask = Screen2Menu::Ask::move_here;
        }
    } else {
        ImGui::TextUnformatted("The F1 menu: settings, controls, saves, cheats, achievements.");
        const float width = ImGui::GetContentRegionAvail().x;
        if (ImGui::Button("Open the menu", ImVec2(width, ImGui::GetFrameHeight() * 2.0f))) menu.ask = Screen2Menu::Ask::open;
        ImGui::TextDisabled(menu.pauses ? "The game pauses while the menu is open (F1 > Settings), as on the top screen."
                                        : "The game goes on while the menu is open (F1 > Settings).");
        ImGui::TextDisabled("Back or the touch button open it on the top screen.");
    }
    ImGui::PopTextWrapPos();
}

// A touch drag on an empty part of the panel scrolls it (ImGui scrolls by
// its scrollbar or a wheel only; a finger has neither).
void touch_scroll() {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.MouseSource != ImGuiMouseSource_TouchScreen) return;
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseDragging(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive())
        ImGui::SetScrollY(ImGui::GetScrollY() - io.MouseDelta.y);
}

// The tab a place showed last (a tab chosen elsewhere is selected when it
// changed: the setting, a test run's DW4_SCREEN2_TAB, the Menu tab's asks).
Screen2Tab g_drawn_tab[2] = {Screen2Tab(255), Screen2Tab(255)};
// CH4: whether a drawn panel showed the Chat tab (lower, overlay) and the
// newest chat line a shown Chat tab had (the tab's "Chat (3)").
bool g_chat_shown[2] = {false, false};
std::uint64_t g_chat_seen[2] = {0, 0};

} // namespace

bool draw_screen2_panels(Settings& settings, bool& settings_changed, Screen2Place place, const Screen2Status& status,
                         const Screen2Online& online, Screen2Menu* menu) {
    Screen2Tab& drawn = g_drawn_tab[place == Screen2Place::lower ? 0 : 1];
    // (The overlay has no Menu tab: F1 is the menu there.)
    Screen2Tab wanted = settings.screen2_tab;
    if (!menu && wanted == Screen2Tab::menu) wanted = Screen2Tab::status;
    // (The Chat tab only while a world session runs: else Online.)
    const int slot = place == Screen2Place::lower ? 0 : 1;
    const bool chat = online.chat && online.chat->chat.active;
    // Keep the user's tab and scroll position. A menu on this display handles
    // input itself; outside the menu, offer Back/Join on every lower tab.
    const bool review = place == Screen2Place::lower && online.chat && online.chat->party.asking_rules() &&
                        !(menu && menu->open && menu->here);
    if (!chat && wanted == Screen2Tab::chat) wanted = Screen2Tab::online;
    // (The Gestures tab while the host gives its buttons, offline too: else Status.)
    if (!status.gestures && wanted == Screen2Tab::gestures) wanted = Screen2Tab::status;
    // The F1 menu opened on this screen shows on the Menu tab.
    if (menu && menu->open && menu->here) wanted = Screen2Tab::menu;
    const bool select = wanted != drawn;
    Screen2Tab shown = drawn;
    bool online_shown = false;
    if (place == Screen2Place::lower) {
        // (Tabs for a finger: as tall as two lines.)
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ui_px(16.0f), ui_px(9.0f)));
    }
    ImGui::BeginDisabled(review);
    if (ImGui::BeginTabBar("screen2", ImGuiTabBarFlags_FittingPolicyResizeDown)) {
        const auto tab = [&](const char* name, Screen2Tab id) {
            const bool open = ImGui::BeginTabItem(name, nullptr, select && wanted == id ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None);
            if (open) {
                shown = id;
                ImGui::EndTabItem();
            }
        };
        tab("Status", Screen2Tab::status);
        tab("Online", Screen2Tab::online);
        if (chat) {
            // ("Chat (3)": other members' lines since the tab last showed.)
            int fresh = 0;
            for (const auto& line : online.chat->chat.lines) fresh += line.card && line.seq > g_chat_seen[slot] ? 1 : 0;
            const std::string name = (fresh > 0 && drawn != Screen2Tab::chat ? "Chat (" + std::to_string(fresh) + ")" : std::string("Chat")) + "###chat";
            tab(name.c_str(), Screen2Tab::chat);
        }
        if (status.gestures) tab(kGesturesTitle, Screen2Tab::gestures);
        if (menu) tab("Menu", Screen2Tab::menu);
        ImGui::EndTabBar();
    }
    ImGui::EndDisabled();
    if (place == Screen2Place::lower) ImGui::PopStyleVar();
    if (shown != drawn) {
        drawn = shown;
        if (settings.screen2_tab != shown && !(menu && menu->open && menu->here && shown == Screen2Tab::menu)) {
            settings.screen2_tab = shown;
            settings_changed = true;
        }
    }
    // Leaving the Menu tab while the F1 menu is open there closes it (the
    // game would stay paused behind a menu nobody sees).
    if (menu && menu->open && menu->here && shown != Screen2Tab::menu && !select) menu->ask = Screen2Menu::Ask::close;
    const bool own_chrome = menu && menu->own_chrome && menu->open && menu->here && shown == Screen2Tab::menu;
    ImGui::BeginChild(review ? "##run_rules" : "##panel", ImVec2(0, 0), ImGuiChildFlags_None,
                      own_chrome ? ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse : ImGuiWindowFlags_None);
    if (review) {
        if (ImGui::IsWindowAppearing()) ImGui::SetScrollY(0.0f);
        if (online.chat->chat_font) ImGui::PushFont(online.chat->chat_font, 16.0f);
        draw_party_section(*online.chat, true);
        if (online.chat->chat_font) ImGui::PopFont();
    } else switch (shown) {
    case Screen2Tab::status: status_panel(status, online.live); break;
    case Screen2Tab::online:
        online_panel(online, place, menu);
        online_shown = true;
        break;
    case Screen2Tab::menu:
        if (menu) menu_panel(*menu);
        break;
    case Screen2Tab::chat:
        if (chat) {
            // (P2: the party as a header above the chat, as the F1 Online tab's Party section.)
            if (online.chat->chat_font) ImGui::PushFont(online.chat->chat_font, 16.0f);
            draw_party_section(*online.chat, true);
            draw_chat_section(*online.chat, place == Screen2Place::lower ? ChatPlace::lower : ChatPlace::overlay);
            if (online.chat->chat_font) ImGui::PopFont();
            g_chat_seen[slot] = online.chat->chat.last_seq;
        }
        break;
    case Screen2Tab::gestures:
        // (A tap plays a gesture and nothing else: no menu opens, nothing pauses.)
        if (status.gestures) draw_gesture_buttons(*status.gestures);
        break;
    }
    g_chat_shown[slot] = !review && chat && shown == Screen2Tab::chat;
    if (!own_chrome) touch_scroll();
    ImGui::EndChild();
    return online_shown;
}

bool draw_screen2_screen(Settings& settings, bool& settings_changed, const Screen2Status& status, const Screen2Online& online,
                         Screen2Menu& menu) {
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(io.DisplaySize);
    bool online_shown = false;
    if (ImGui::Begin("##screen2", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoBringToFrontOnFocus))
        online_shown = draw_screen2_panels(settings, settings_changed, Screen2Place::lower, status, online, &menu);
    ImGui::End();
    return online_shown;
}

bool screen2_chat_shown() { return g_chat_shown[0] || g_chat_shown[1]; }
void screen2_lower_gone() { g_chat_shown[0] = false; }

bool draw_screen2_overlay(Settings& settings, bool& settings_changed, const Screen2Status& status, const Screen2Online& online, HudZones& zones) {
    g_chat_shown[1] = false;
    if (!settings.screen2_overlay) return false;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x - ui_px(12.0f), ui_px(56.0f)), ImGuiCond_FirstUseEver, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(std::min(ui_px(330.0f), display.x * 0.5f), std::min(ui_px(360.0f), display.y * 0.6f)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.85f);
    bool open = true;
    bool online_shown = false;
    // (It never takes the focus from the game's controller: no navigation,
    // and it stays behind the F1 menu.)
    if (ImGui::Begin("Second screen##screen2", &open,
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus |
                         ImGuiWindowFlags_NoSavedSettings))
        online_shown = draw_screen2_panels(settings, settings_changed, Screen2Place::overlay, status, online, nullptr);
    // (Collapsed it is its title bar alone, and that is its size then.)
    const ImVec2 at = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    zones.report(HudZone::panels, {at.x, at.y, at.x + size.x, at.y + size.y});
    ImGui::End();
    if (!open) {
        settings.screen2_overlay = false;
        settings_changed = true;
    }
    return online_shown;
}

void settings_screen2_section(Settings& settings, bool& settings_changed, std::string& scroll_to) {
    if (!ImGui::CollapsingHeader("Second screen", ImGuiTreeNodeFlags_DefaultOpen)) return;
    if (scroll_to == "Screen2") {
        ImGui::SetScrollHereY(0.0f);
        scroll_to.clear();
    }
    ImGui::PushTextWrapPos(0.0f);
#ifdef SDL_PLATFORM_ANDROID
    {
        int mode = settings.screen2_mode == Screen2Mode::off ? 1 : 0;
        if (ImGui::Combo("Lower screen", &mode, menu::kScreen2ModeNames, 2))
            ops::set_screen2_mode({settings, settings_changed, ops::no_effects()}, mode == 1 ? Screen2Mode::off : Screen2Mode::automatic);
        const Screen2Display display = screen2_display();
        if (settings.screen2_mode == Screen2Mode::off)
            ImGui::TextDisabled("The panels (Status, Online, Gestures, Menu) are not shown on a second screen.");
        else if (display.surface)
            ImGui::TextDisabled("Now on display %d \"%s\", %d x %d at %d dpi: the Status, Online, Gestures and Menu tabs, by touch.", display.id,
                                display.name.c_str(), display.width, display.height, display.dpi);
        else if (display.found)
            ImGui::TextDisabled("Display %d \"%s\" found; its picture is not ready.", display.id, display.name.c_str());
        else
            ImGui::TextDisabled("No second screen now (none, switched off, or the game runs on it): the overlay below shows the panels "
                                "on this screen.");
    }
#endif
    if (bool on = settings.screen2_overlay; ImGui::Checkbox("Panels over the game (Status, Online)", &on))
        ops::set_screen2_overlay({settings, settings_changed, ops::no_effects()}, on);
#ifdef SDL_PLATFORM_ANDROID
    ImGui::TextDisabled("A small window with the second screen's tabs, while no second screen shows them.");
#else
    ImGui::TextDisabled("A small window with the party's HP and MP, the online state and the gestures, as the AYN Thor's lower screen shows them.");
#endif
    ImGui::PopTextWrapPos();
}

#ifndef SDL_PLATFORM_ANDROID
// The PC has no second display: the panels are the overlay window.
Screen2Display screen2_display() { return {}; }
void screen2_request(bool) {}
bool screen2_frame(const std::function<void()>&, const std::function<void()>&, int, bool, const ChangingTexture&) { return false; }
void screen2_device_reset() {}
void screen2_enter_background() {}
bool screen2_take_event(const SDL_Event&) { return false; }
bool screen2_typing() { return false; }
void screen2_release_input() {}
void screen2_shutdown() {}
double screen2_seconds_since_touch() { return 1e9; }
void screen2_request_shot(const std::string&) {}
void screen2_touch(int, float, float) {}
#endif

} // namespace dw4::game
