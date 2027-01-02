// The console F1 menu's pages (docs/CONSOLE_MENU.md 5): one function per
// category and sub-page, the only place with the visibility rules. Every
// row reads its value from Settings and F1Actions in every pass and changes
// it through menu_ops.hpp or F1Actions: the same code as the PC's F1 menu.
#include "console_builder.hpp"

#include "achievement_view.hpp"
#include "achievements.hpp"
#include "app_paths.hpp"
#include "cloud_backup_panel.hpp"
#include "gesture_ui.hpp"
#include "host_view.hpp"
#include "lan_page.hpp"
#include "language.hpp"
#include "menu_choices.hpp"
#include "mods.hpp"
#include "online/character_texts.hpp"
#include "online/chat_ui.hpp"
#include "online/look.hpp"
#include "online/cpu_gate.hpp"
#include "online/lobby.hpp"
#include "online_ui.hpp"
#include "online/token_store.hpp"
#include "online/website.hpp"
#include "save_import_page.hpp"
#include "screen2.hpp"
#include "texture_pack.hpp"

#include "dw4/engine/lobby_travel.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/save_import.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dw4::game::console {

namespace {

std::string percent(double v) { return std::to_string(int(std::lround(v))) + " %"; }

PadFamily binding_family(const HostView& view) {
    // (The names of the inputs: the prompts' family when it is a pad, else the first pad's.)
    PadFamily family = view.prompt_family();
    if (family == PadFamily::keyboard) family = view.pads.pads().empty() ? PadFamily::xbox_one : view.pads.pads().front().family;
    return family;
}

// ---------------------------------------------------------------- Saves

void saves_root(Builder& b) {
    auto& a = b.a;
    State& st = b.st;
    b.section("Save states");
    // (Saving can be refused for every slot at once, as on the title: one
    // line above them; Load is its own question, docs/CONSOLE_MENU.md.)
    const std::string refused = a.can_save ? a.can_save() : std::string();
    if (!refused.empty()) b.info(refused, InfoTone::warn);
    for (std::size_t slot = 0; slot < a.state_count; ++slot) {
        const std::string n = std::to_string(slot + 1);
        const std::string text = a.slot_text ? a.slot_text(slot) : std::string();
        Row& r = b.add(RowKind::cells, "saves.state." + n, "State " + n);
        r.desc = text.empty() ? "empty" : text;
        Cell save;
        save.label = "Save";
        save.locked = refused;
        const std::string id = r.id;
        const auto do_save = [&a, &st, slot, id] {
            a.save_state(slot);
            note(st, id, a.state_message ? *a.state_message : std::string(), a.state_message && a.state_message->rfind("Saved state", 0) == 0 ? InfoTone::ok : InfoTone::warn);
        };
        if (!text.empty()) save.confirm = confirm("Overwrite state " + n + "?", "It holds " + text + ".", {"Save", "Cancel"}, {do_save, {}}, 0);
        else save.run = do_save;
        Cell load;
        load.label = "Load";
        load.locked = a.can_load ? a.can_load(slot) : text.empty() ? "State " + n + " is empty." : std::string();
        const std::string stage = a.slot_stage ? a.slot_stage(slot) : std::string();
        // (The load runs at the pass after its card showed: console_menu.cpp.)
        load.confirm = confirm("Load state " + n + "?", "Play continues from " + stage + ". Progress since then is lost.", {"Load", "Cancel"},
                               {[&st, slot, id] {
                                    st.pending_load = int(slot);
                                    st.pending_load_drawn = false;
                                    st.pending_load_row = id;
                                },
                                {}},
                               0);
        r.cells = {save, load};
        if (!load.locked.empty()) r.cells[1].confirm.reset();
    }
    // (Android: the folder is under General > Files, not in the player's way.)
    if (st.platform != MenuPlatform::android) b.info("Files: " + (a.state_dir ? a.state_dir().string() : std::string()));
    b.section("Memory card");
    {
        // (Android: the card in the player's words, the first line of the
        // page; the PC: slot A's file.)
        std::string where = a.save_slot_a ? a.save_slot_a() : std::string();
        if (st.platform == MenuPlatform::android && a.saves_summary)
            if (const auto lines = a.saves_summary(true); !lines.empty()) where = lines.front().text;
        b.link("saves.card", "Where the save lives", "card", where);
    }
    {
        // (A build without an HTTPS transport: only the refusal, online::cloud_refusal; nothing to log in to.)
        const std::string refusal = a.cloud_panel ? a.cloud_panel->refusal() : std::string();
        std::string desc = refusal.empty() ? "Not logged in" : "";
        if (a.cloud_panel && refusal.empty()) {
            const auto v = a.cloud_panel->view();
            if (v.logged_in) desc = "Logged in as " + v.account;
        }
        Row& r = b.link("saves.cloud", "Cloud backup", "cloud", desc);
        if (a.cloud_available && !a.cloud_available())
            r.locked = "Not while you play online: the cloud backup is your local save's. Leave the room or session first.";
        if (!refusal.empty()) r.locked = refusal;
        if (!a.cloud_panel) r.locked = "This run has no cloud backup.";
    }
    if (a.save_import) b.link("saves.import", "Import a GameCube save", "import", "From Dolphin, a memory card image or a save tool");
}

// F1 > Saves > Import a GameCube save (save_import_page.hpp): the system's
// file picker (Android: the documents UI, a content:// URI), the file's boxes,
// where each goes, the slot, the import (the current save backed up first).
void saves_import(Builder& b) {
    auto& a = b.a;
    if (!a.save_import || !a.card_store) {
        b.page.valid = false;
        return;
    }
    SaveImportPage& page = *a.save_import;
    if (page.poll())
        menu_log("menu: import file " + page.name() + ": " + (page.source() ? page.source()->container : page.message));
    b.info("Dolphin / GCMM .gci, GameShark .gcs, MaxDrive / Action Replay .sav or a memory card image (.raw / .gcp: Dolphin, "
           "Nintendont, card dumps).");
    Row& pick = b.action("import.choose", page.source() ? "Choose another file..." : "Choose a file...",
                         [&page, window = b.view.window] { page.choose(window); });
    if (page.picking()) pick.locked = "The file picker is open.";
    if (!page.message.empty()) b.info(page.message, page.message_ok ? InfoTone::ok : InfoTone::warn);
    if (!page.source()) return;
    const save::ImportSource& source = *page.source();
    const std::string saved = save::save_time_text(source.gci);
    b.info(page.name() + ": " + source.container + ", " + source.detail + (saved.empty() ? std::string() : ", saved " + saved), InfoTone::normal);
    const auto boxes = save::summarize_save(source.gci);
    if (!boxes) return;
    b.section("Boxes of the file");
    for (std::size_t i = 0; i < boxes->size(); ++i) {
        const std::string n = std::to_string(i + 1);
        Row& r = b.choice("import.box." + n, "Box " + n, {"Leave out", "Into box 1", "Into box 2", "Into box 3", "Into box 4"},
                          page.into[i] + 1, [&page, i](int k) { page.into[i] = k - 1; });
        r.desc = save::describe_box((*boxes)[i]);
    }
    if (std::any_of(boxes->begin(), boxes->end(), [](const save::BoxSummary& box) { return box.extra; })) b.info(save::kExtraFormNote);
    b.section("Into");
    b.choice("import.slot", "Into the save of", {"Slot A", "Slot B"}, page.slot, [&page](int k) { page.slot = k; });
    const std::string slot = page.slot == 0 ? "slot A" : "slot B";
    const std::string refused = a.import_refusal ? a.import_refusal() : std::string();
    const auto moves = page.moves();
    std::string list;
    for (const auto& m : moves) list += (list.empty() ? "" : ", ") + std::string("box ") + std::to_string(m.from + 1) + " into box " + std::to_string(m.to + 1);
    Row& run = b.action("import.run", "Import the chosen boxes", {});
    run.destructive = true;
    run.locked = !refused.empty() ? refused : moves.empty() ? "Choose a box to import first." : page.clash() ? "Two boxes go into the same box." : "";
    run.confirm = confirm("Import into " + slot + "?",
                          "The file's " + list + ". The other boxes of " + slot + " stay. Your current save is copied to the backups first.",
                          {"Import", "Cancel"}, {[&a] { a.import_run(false); }, {}}, 1, 0);
    Row& whole = b.action("import.whole", "Replace the whole save", {});
    whole.destructive = true;
    whole.locked = refused;
    whole.confirm = confirm("Replace the whole save of " + slot + "?",
                            "Every box of " + slot + " becomes the file's. Your current save is copied to the backups first.",
                            {"Replace", "Cancel"}, {[&a] { a.import_run(true); }, {}}, 1, 0);
    b.info("The game reads the card again at the next Call Digimon or save room visit.");
}

void saves_card(Builder& b) {
    // (Android: in the player's words; the files, the store's choice and the
    // Dolphin note fold under "Technical details".)
    const bool player_words = b.st.platform == MenuPlatform::android;
    if (b.a.saves_summary) b.infos_of(b.a.saves_summary(player_words));
    if (b.a.saves_details) {
        std::string text;
        for (const auto& line : b.a.saves_details()) text += (text.empty() ? "" : "\n\n") + line.text;
        if (!text.empty()) b.more("saves.card.details", "Technical details", text);
    }
}

std::string when(const std::string& iso) { return iso.size() < 16 ? iso : iso.substr(0, 10) + " " + iso.substr(11, 5) + " UTC"; }

void saves_cloud(Builder& b, bool revisions_page) {
    auto& a = b.a;
    State& st = b.st;
    if (!a.cloud_panel || !a.card_store || !a.cloud_panel->refusal().empty() || (a.cloud_available && !a.cloud_available())) {
        b.page.valid = false;
        return;
    }
    CloudBackupPanel& panel = *a.cloud_panel;
    const save::CardStore& store = *a.card_store;
    panel.test_step(store); // (DW4_MENU_CLOUD: the test login and action, as the PC's panel runs them)
    const auto v = panel.view();
    // A request's answer as a notice too (the page's line shows it as well).
    auto& local = st.cloud_local;
    const bool finished = (local.was_busy && !v.busy) || (local.was_logging_in && !v.logging_in);
    if (finished && st.actions.toast) {
        if (local.was_busy && !v.message.empty()) st.actions.toast("Cloud backup", v.message);
        else if (local.was_logging_in && !v.login_message.empty()) st.actions.toast("Cloud backup", v.login_message);
        else if (local.was_logging_in && v.logged_in) st.actions.toast("Cloud backup", "Logged in as " + v.account + ".");
    }
    local.was_busy = v.busy;
    local.was_logging_in = v.logging_in;
    // This device's save: read every 2 s, and at once after a request
    // (an upload or a download changed it), not at every build.
    if (local.read_at < 0 || st.now - local.read_at >= 2.0 || finished) {
        local.read_at = st.now;
        const auto bytes = store.read(0);
        local.has = bytes.has_value();
        local.describe = local.has ? store.describe(0) : std::string();
        local.boxes.clear();
        if (bytes)
            if (const auto boxes = save::summarize_save(*bytes))
                for (const auto& box : *boxes) local.boxes.push_back(save::describe_box(box));
    }
    if (revisions_page) {
        if (!v.logged_in || !v.overview) {
            b.page.valid = false;
            return;
        }
        for (const auto& h : v.overview->history) {
            const std::string n = std::to_string(h.revision);
            Row& r = b.add(RowKind::cells, "cloud.revision." + n, "Revision " + n);
            r.desc = when(h.uploaded_at) + " from " + (h.device.empty() ? std::string("an unnamed PC") : h.device);
            if (v.busy) r.locked = "Wait for the request.";
            Cell download;
            download.label = "Download";
            const int rev = h.revision;
            download.confirm = confirm("Replace your save with revision " + n + "?",
                                       "Your current save is copied to " + save::backup_folder(store).generic_string() + " first.", {"Download", "Cancel"},
                                       {[&panel, &store, rev] { panel.request_download(rev, store); }, {}}, 1, 0);
            Cell latest;
            latest.label = "Make latest";
            latest.confirm = confirm("Make revision " + n + " the latest?", "The latest cloud backup becomes revision " + n + " again (on the server only).",
                                     {"Make latest", "Cancel"}, {[&panel, rev] { panel.request_restore(rev); }, {}}, 1);
            r.cells = {download, latest};
        }
        if (v.overview->history.empty()) b.info("No earlier revisions.");
        return;
    }
    if (!v.message.empty()) b.info(v.message, v.message_error ? InfoTone::error : InfoTone::ok);
    // (A build that cannot keep a login protected keeps none: online/token_store.hpp,
    // DPAPI on Windows, the Android Keystore on Android.)
    const bool remembers = online::tokens_remembered();
    if (!v.logged_in) {
        b.info("One backup of your local save per online account, plus its five earlier revisions.");
        Row& account = b.add(RowKind::text, "cloud.account", "Account");
        account.text = v.typed_account;
        account.max_length = 63;
        account.plain = true; // (a name: no suggestions, no autocorrection, no capitals)
        account.commit = [&panel](const std::string& text) { panel.set_account(text); };
        Row& password = b.add(RowKind::password, "cloud.password", "Password");
        password.text = v.password_typed ? "****" : "";
        password.max_length = 127;
        password.next_focus = "cloud.login";
        password.commit = [&panel](const std::string& text) { panel.set_password(text); };
        if (remembers) b.toggle("cloud.remember", "Remember me", v.remember, [&panel](bool on) { panel.set_remember(on); });
        Row& login = b.action("cloud.login", "Log in", [&panel, remembers] {
            if (!remembers) panel.set_remember(false);
            panel.request_login();
        });
        if (remembers) login.desc = std::string("Without a password a remembered login of ") + kThisMachine + " is used.";
        if (v.typed_account.empty()) login.locked = "Enter the account and the password.";
        else if (v.logging_in) login.locked = "Logging in...";
        if (!v.login_message.empty()) b.info(v.login_message, v.login_message.rfind("Logg", 0) == 0 ? InfoTone::dim : InfoTone::warn);
        return;
    }
    b.info("Logged in as " + v.account, InfoTone::normal);
    if (!v.login_message.empty()) b.info(v.login_message);
    const std::string wait = v.busy ? "Wait for the request." : "";
    b.action("cloud.refresh", "Refresh", [&panel] { panel.request_refresh(); }).locked = wait;
    if (v.busy) {
        Row& p = b.add(RowKind::progress, "cloud.working", "Working...");
        p.progress = -1;
    }
    b.section("Latest backup");
    if (v.overview) {
        const auto& latest = v.overview->latest;
        std::string boxes;
        for (const auto& box : v.overview->boxes)
            boxes += "Box " + std::to_string(box.box + 1) + ": " +
                     (box.used ? box.player_name + " - " + save::form_label(box.digimon) + " Lv " + std::to_string(box.level) : std::string("(empty)")) + "\n";
        b.info("Revision " + std::to_string(latest.revision) + ", " + when(latest.uploaded_at) + " from " +
                   (latest.device.empty() ? std::string("an unnamed PC") : latest.device),
               InfoTone::normal);
        b.more("cloud.boxes", "Boxes in the backup", boxes);
        Row& d = b.action("cloud.download", "Download into my save (slot A)", {});
        d.destructive = true;
        d.locked = wait;
        d.confirm = confirm("Replace your save with the backup of " + when(latest.uploaded_at) + "?", "Your current save is copied to backups first.",
                            {"Download", "Cancel"}, {[&panel, &store] { panel.request_download(0, store); }, {}}, 1, 0);
        if (!v.overview->history.empty())
            b.link("cloud.revisions", "Earlier revisions", "revisions", std::to_string(v.overview->history.size()) + " kept");
    } else if (v.known) {
        b.info("There is no cloud backup yet.");
    } else {
        b.info("Reading the backup...");
    }
    b.section(std::string(kThisMachine) == "this PC" ? "This PC's save" : "This device's save");
    if (st.platform == MenuPlatform::android) b.info(local.has ? std::string("Slot A: has a save") : std::string("Slot A: no save yet"), InfoTone::normal);
    else b.info(std::string("Slot A: ") + (local.has ? local.describe : std::string("none")), InfoTone::normal);
    for (std::size_t i = 0; i < local.boxes.size(); ++i) b.info("Box " + std::to_string(i + 1) + ": " + local.boxes[i]);
    Row& up = b.action("cloud.upload", "Upload this save", {});
    up.locked = !local.has ? "There is no local save." : !v.known ? "Wait for the backup to be read." : wait;
    up.confirm = confirm("Replace the cloud backup with this save?",
                         v.overview ? "The replaced one (revision " + std::to_string(v.overview->latest.revision) + ") stays as an earlier revision."
                                    : std::string("Your first cloud backup."),
                         {"Upload", "Cancel"}, {[&panel, &store] { panel.request_upload(store); }, {}}, 1);
    b.action("cloud.logout", "Log out", [&panel] { panel.request_logout(false); });
    Row& forget = b.action("cloud.forget", "Forget this login", {});
    forget.destructive = true;
    forget.confirm = confirm("Forget this login?", std::string("The remembered login is removed from ") + kThisMachine + ".", {"Forget", "Cancel"},
                             {[&panel] { panel.request_logout(true); }, {}}, 1, 0);
    if (!remembers) b.page.rows.pop_back(); // (nothing remembered: Log out is all)
}

// The comfort update's switches of one page (the table in comfort_options.hpp).
void comfort_rows(Builder& b, ComfortPage page) {
    HostView& view = b.view;
    for (const auto& s : kComfortSwitches) {
        if (s.page != page) continue;
        b.toggle(s.row, s.label, view.settings.comfort.*s.on, [&view, on = s.on](bool value) { ops::set_comfort(host_ops(view), on, value); }).desc = s.note;
    }
}

// ---------------------------------------------------------------- General

void general_root(Builder& b) {
    auto& a = b.a;
    const auto& settings = b.view.settings;
    if (a.play_shown && a.play_lock && a.set_play)
        b.link("general.play", kPlaySection, "play", "Combat, equipment and area changes");
    b.link("general.audio", "Audio", "audio", "Music, voices, effects and movies");
    b.link("general.labels", "Names", "labels", "Name tags, HP, MP and team arrows");
    b.link("general.system", "System", "system", "Language, presets, loading and pause");
    if (engine::travel::offered()) {
        b.section("Lobby");
        comfort_rows(b, ComfortPage::general);
        if (a.open_travel) {
            // (The way in without D-pad keys and by touch: F1Actions.)
            // Grey with its reason while the window can't open; the page is
            // built again at every draw, so the row follows the game.
            Row& r = b.action("general.open_travel", kOpenTravel, [&a] { a.open_travel(); });
            if (const std::string why = a.travel_refusal ? a.travel_refusal() : std::string(); !why.empty()) r.locked = why;
        }
    }
    b.section("Game files");
    if (a.mods && !a.mods->empty()) {
        std::size_t on = 0;
        for (const auto& mod : *a.mods) on += settings.disabled_mods.count(mod.id) ? 0 : 1;
        b.link("general.mods", "Mods", "mods", std::to_string(a.mods->size()) + " mods, " + std::to_string(on) + " on");
    }
    b.link("general.files", "Files", "files");
    b.link("general.updates", "Updates", "updates");
}

void general_play(Builder& b) {
    auto& a = b.a;
    if (!a.play_shown || !a.play_lock || !a.set_play) return;
    const bool online = a.online_room && a.online_room();
    for (const auto& row : kPlayRows) {
        if (!play_visible(row, online)) continue;
        Row& r = b.choice(row.row, row.label, {row.names[0], row.names[1]}, a.play_shown(row) ? 1 : 0, [&a, &row](int i) { a.set_play(row, i == 1); });
        r.desc = row.note;
        if (const char* why = a.play_lock(row)) r.locked = why;
        else if (row.rule && !online) r.badge = "Next stage";
    }
    b.action("general.gear", "Gear and appearance", [&view = b.view, &state = b.st] {
        view.menu_tab = "Gear";
        state.classic = true;
    }).desc = "Open the Gear tab of the classic menu.";
}

void general_audio(Builder& b) {
    HostView& view = b.view;
    Settings& settings = view.settings;
    b.values(RowKind::stepper, "general.volume", "Master volume", menu::grid(0, 100, 5), settings.volume, percent,
             [&view](double v) { ops::set_volume(host_ops(view), int(std::lround(v))); });
    // (Under the master volume: the BGM, the sound effects and voices, the movies' sound.)
    b.values(RowKind::stepper, "general.music_volume", "Music", menu::grid(0, 100, 5), settings.music_volume, percent,
             [&view](double v) { ops::set_music_volume(host_ops(view), int(std::lround(v))); });
    b.values(RowKind::stepper, "general.effects_volume", "Effects and voices", menu::grid(0, 100, 5), settings.effects_volume, percent,
             [&view](double v) { ops::set_effects_volume(host_ops(view), int(std::lround(v))); });
    b.values(RowKind::stepper, "general.movie_volume", "Movies", menu::grid(0, 100, 5), settings.movie_volume, percent,
             [&view](double v) { ops::set_movie_volume(host_ops(view), int(std::lround(v))); });
#if !defined(__ANDROID__)
    b.toggle("general.voice_chat", "Group voice chat", settings.vr.voice_chat, [&view](bool on) {
        auto next = view.settings.vr;
        next.voice_chat = on;
        ops::set_vr(host_ops(view), next);
    }).desc = "Hear nearby teammates. Hold F10 to send live mic audio via the server. F4 marks a target or exit.";
    b.toggle("general.voice_party", "Party voice only", settings.vr.voice_party, [&view](bool on) {
        auto next = view.settings.vr;
        next.voice_party = on;
        ops::set_vr(host_ops(view), next);
    }).desc = "Only send and hear voice from party members in your current area.";
#endif
}

void general_labels(Builder& b) {
    HostView& view = b.view;
    Settings& settings = view.settings;
    {
        const LabelMode mode = parse_label_mode(settings.overhead_labels);
        b.choice("general.label_mode", "Name tags", {menu::kLabelModeNames[0], menu::kLabelModeNames[1], menu::kLabelModeNames[2]}, int(mode),
                 [&view](int i) { ops::set_label_mode(host_ops(view), LabelMode(i)); });
        Row& own = b.toggle("general.own_label", menu::kOwnLabel, settings.own_label, [&view](bool on) { ops::set_own_label(host_ops(view), on); });
        own.desc = menu::kOwnLabelNote;
        if (mode == LabelMode::off) own.locked = menu::kOwnLabelLocked;
    }
    b.values(RowKind::stepper, "general.label_scale", "Name tag size", menu::grid(50, 200, 10), settings.label_scale, percent,
             [&view](double v) { ops::set_label_scale(host_ops(view), int(std::lround(v))); });
    b.toggle("general.label_numbers", "HP / MP numbers", settings.label_numbers, [&view](bool on) { ops::set_label_numbers(host_ops(view), on); });
    b.toggle("general.enemy_health", "Enemy HP bars and numbers", settings.enemy_health, [&view](bool on) { ops::set_enemy_health(host_ops(view), on); });
    comfort_rows(b, ComfortPage::name_tags);
}

void general_system(Builder& b) {
    auto& a = b.a;
    State& st = b.st;
    Settings& settings = b.view.settings;
    HostView& view = b.view;
    if (a.languages) {
        const auto& entries = a.languages->entries();
        std::vector<std::string> labels;
        int current = 0;
        for (std::size_t i = 0; i < entries.size(); ++i) {
            labels.push_back(entries[i].menu_label());
            if (entries[i].code == a.languages->selected()) current = int(i);
        }
        Row& r = b.choice("general.language", "Language", labels, current, [&a, &entries](int i) { a.select_language(entries[std::size_t(i)].code); });
        if (!a.languages->has_packs()) r.locked = "Language packs go into lang/<code>/";
        else if (a.languages->selected() != "en")
            r.desc = entries[std::size_t(current)].texts ? "Game text only; the menus stay English." : "Pictures only; the game text and the menus stay English.";
    }
    if (a.import_pal) {
        // The official German, Spanish and Italian text from the player's own
        // PAL PlayStation 2 disc (docs/L10N_PS2.md 8).
        const bool running = a.pal_import_running && a.pal_import_running();
        bool failed = false;
        const std::string status = a.pal_import_status ? a.pal_import_status(&failed) : std::string();
        if (running) {
            Row& r = b.action("general.pal_import", "Cancel the PAL import", [&a] { a.pal_import_cancel(); });
            r.desc = status;
        } else {
            Row& r = b.action("general.pal_import", "Import from a PS2 PAL disc...", [&a] { a.import_pal(); });
            r.desc = status.empty() || failed ? "German, Spanish and Italian text from your European PS2 disc (SLES-53405)."
                                              : status;
            if (failed) b.info(status, InfoTone::error);
            else if (const auto outdated = a.languages ? a.languages->outdated_imports() : std::string(); status.empty() && !outdated.empty())
                b.info(outdated, InfoTone::warn);
        }
    }
    b.section("Presets and loading");
    {
        const int current = a.preset_index ? a.preset_index() : 2;
        Row& r = b.choice("general.preset", "Preset", {menu::kPresetNames[0], menu::kPresetNames[1], menu::kPresetNames[2]}, current, {});
        r.picker_hidden = {2};
        r.badge = "Next start";
        const auto ask = [&a, &st](int target) {
            const bool modern = target == 1;
            const std::string name = menu::kPresetNames[target];
            const bool network = a.cheats_online && a.cheats_online();
            auto c = confirm("Apply " + name + "?",
                             network ? "This changes graphics, the intro and available Play options. Locked settings are kept." :
                             modern ? "Modernized: widescreen, smooth motion, 4x anti-aliasing, a texture pack's 4x textures, 16x anisotropic filtering, "
                                      "soft shadows, straight to the title, fast loading and the new choices under Play. Anti-aliasing and the "
                                      "intro apply at the next start."
                                    : "Original: 4:3, 60 fps motion, no anti-aliasing, the game's own textures and shadows, the intro, GameCube load "
                                      "times, the original EXP and damage rates, the randomizer off, and everything under Play as on the GameCube.",
                             {"Apply", "Cancel"}, {[&a, modern] { a.apply_preset(modern); }, {}}, 1);
            if ((!modern || network) && a.preset_notes)
                for (auto line : a.preset_notes()) {
                    line.tone = InfoTone::warn;
                    c->notes.push_back(line);
                }
            c->row = "general.preset";
            open_confirm(st, c);
        };
        const auto target_of = [current](int dir) { return current == 2 ? (dir < 0 ? 0 : 1) : std::clamp(current + (dir < 0 ? -1 : 1), 0, 1); };
        r.step = [current, ask, target_of](int dir) {
            if (const int target = target_of(dir); target != current) ask(target);
        };
        // (From Custom both arrows lead somewhere: Original and Modernized.)
        r.can_step = [current, target_of](int dir) { return target_of(dir) != current; };
        r.choose = [current, ask](int index) {
            if (index != current && index < 2) ask(index);
        };
    }
    b.more("general.preset_info", "About the presets",
           "Original: 4:3, 60 fps motion, no anti-aliasing, the game's own textures and shadows, the intro, GameCube load times, the original "
           "EXP and damage rates, the randomizer off, and everything under Play as on the GameCube. Modernized: widescreen, smooth motion, "
           "anti-aliasing, a texture pack's 4x textures, sharper filtering and shadows, straight to the title, fast loading and the new "
           "choices under Play.");
    if (a.preset_notes)
        for (const auto& line : a.preset_notes()) b.info(line.text, InfoTone::warn);
    {
        const bool fast = a.loading_fast ? a.loading_fast() : settings.fast_loading;
        Row& r = b.choice("general.loading", "Loading", {menu::kLoadingNames[0], menu::kLoadingNames[1]}, fast ? 1 : 0,
                          [&a](int i) { a.set_loading(i == 1); });
        // The displayed choice is the rate of this session.
        const bool world = a.online_room && a.online_room();
        if (!world && !(a.net_active && a.net_active())) r.badge = "Next stage";
        if (world) r.locked = "Online always loads fast.";
        r.desc = world  ? "Your offline choice is kept."
                 : fast ? "Skip the original loading waits."
                        : "Use the original loading times.";
        if (a.net_active && a.net_active()) r.locked = "On LAN, the host's choice applies.";
    }
    b.section("Pause and startup");
    const bool live = (a.online_room && a.online_room()) || (a.net_active && a.net_active());
    const char* pause_lock = "Only offline. Opening this menu or leaving the app does not pause a network game.";
    Row& pause = b.toggle("general.pause", "Pause while the menu is open", !live && settings.pause_in_menu,
                          [&view](bool on) { ops::set_pause_in_menu(host_ops(view), on); });
    if (live) pause.locked = pause_lock;
    {
        // ([menu] pause_unfocused on both platforms: default on Android, off on the PC.)
        Row& r = b.toggle("general.pause_unfocused", "Pause in the background", !live && settings.pause_unfocused,
                          [&view](bool on) { ops::set_pause_unfocused(host_ops(view), on); });
        if (live) r.locked = pause_lock;
        else r.desc = st.platform == MenuPlatform::android ? "While notifications, quick settings or another window are in front."
                                                      : "While another window is in front (Alt+Tab) or the game is minimized.";
    }
    b.toggle("general.skip_intro", "Skip intro", settings.skip_intro, [&view](bool on) { ops::set_skip_intro(host_ops(view), on); }).badge = "Next start";
}

void general_updates(Builder& b) {
    auto& view = b.view;
    b.page.live = true;
    const bool android = b.st.platform == MenuPlatform::android;
    b.toggle("updates.auto", "Automatic updates", view.settings.auto_update,
             [&view](bool on) { ops::set_auto_update(host_ops(view), on); })
        .desc = android ? "Check GitHub at startup. Android asks to install at the title screen."
                        : "Check GitHub at startup and install updates when the game closes.";
    if (const auto text = missing_model_text(view); !text.empty()) b.info(text);
    if (!view.settings.auto_update || view.test_run) return;
    b.info(view.updates.status());
    if (android && view.updates.ready()) {
        auto& install = b.action("updates.install", "Install update", [&view] { view.updates.install(); });
        if (!view.updates.at_title) install.locked = "Return to the title screen before installing.";
    } else {
        b.action("updates.check", "Check now", [&view] { view.updates.check(); });
    }
}

void general_mods(Builder& b) {
    if (!b.a.mods || b.a.mods->empty()) {
        b.page.valid = false;
        return;
    }
    HostView& view = b.view;
    for (const auto& mod : *b.a.mods) {
        Row& r = b.toggle("general.mod." + mod.id, mod.name + " " + mod.version, !view.settings.disabled_mods.count(mod.id),
                          [&view, id = mod.id](bool on) { ops::set_mod_enabled(host_ops(view), id, on); });
        r.desc = (mod.author.empty() ? std::string() : "by " + mod.author + ", ") + std::to_string(mod.file_count) + " files" +
                 (mod.description.empty() ? std::string() : ". " + mod.description);
        if (!mod.problem.empty()) r.extra.push_back({InfoTone::error, mod.problem});
        r.badge = "Next start";
    }
    b.info("Folder: " + b.a.mods_root.string());
}

void general_files(Builder& b) {
    auto& a = b.a;
    b.info("Save slot A: " + (a.save_slot_a ? a.save_slot_a() : std::string()), InfoTone::normal);
    b.info("Settings file: " + (a.settings_file ? a.settings_file().string() : std::string()), InfoTone::normal);
    b.info("Save states: " + (a.state_dir ? a.state_dir().string() : std::string()), InfoTone::normal);
    if (a.controller_log && !a.controller_log().empty()) b.info("Controller log: " + a.controller_log(), InfoTone::normal);
}

// ---------------------------------------------------------------- Display

Screen2Display display_now(const State& st) {
    Screen2Display d = screen2_display();
#ifndef SDL_PLATFORM_ANDROID
    // (A PC test run with DW4_MENU_PLATFORM=android: the Thor's lower screen.)
    if (st.platform == MenuPlatform::android) {
        d.found = d.surface = true;
        d.id = 4;
        d.name = "Screen-2";
        d.width = 1240;
        d.height = 1080;
        d.dpi = 369;
    }
#else
    (void)st;
#endif
    return d;
}

std::size_t active_layout(Builder& b) {
    const auto& settings = b.view.settings;
    return layout_index(settings.camera.view, settings.screen2_mode == Screen2Mode::automatic && display_now(b.st).surface);
}

void display_root(Builder& b) {
    Settings& settings = b.view.settings;
    HostView& view = b.view;
    State& st = b.st;
    b.section("Game screen");
    {
        const float display_scale = view.window ? SDL_GetWindowDisplayScale(view.window) : 1.0f;
        const bool follow = st.platform == MenuPlatform::android;
        const int automatic = int(std::lround(ui_scale_factor(0, display_scale, follow) * 100.0f));
        std::vector<double> list;
        for (const int v : kUiScaleChoices) list.push_back(v);
        b.values(RowKind::choice, "display.ui_scale", "Menu size", list, settings.ui_scale,
                 [automatic](double v) { return v == 0 ? "Automatic (now " + std::to_string(automatic) + " %)" : percent(v); },
                 [&view](double v) { ops::set_ui_scale(host_ops(view), int(std::lround(v))); });
    }
    b.toggle("display.widescreen", "Widescreen", settings.widescreen, [&view](bool on) { ops::set_widescreen(host_ops(view), on); }).desc =
        "3D fills the screen, 2D stays 4:3.";
    b.link("display.hud", "HUD", "hud", "Level, weapons, item details and timers");
    b.link("display.minimap", "Minimap", "minimap", "Size, zoom and markers");
    b.link("display.camera", "Camera", "camera", kCameraViews[int(settings.camera.view)]);
#ifdef DW4_STEAMVR
    if (view.steamvr) b.link("display.vr", "VR comfort", "vr", "Turning, HUD and swing attacks");
#endif
    b.section("Motion and quality");
    {
        std::vector<double> list(std::begin(menu::kFrameLimitsAndroid), std::end(menu::kFrameLimitsAndroid));
        Row& rate = b.values(RowKind::choice, "display.frame_limit", "Frame limit", list, settings.fps_limit,
                 [](double v) { return v == 0 ? std::string("Off") : std::to_string(int(std::lround(v))) + " fps"; },
                 [&view](double v) { ops::set_frame_limit(host_ops(view), int(std::lround(v))); });
        if (settings.fps_limit > 0 && settings.fps_limit < 30 &&
            ((b.a.online_room && b.a.online_room()) || (b.a.net_active && b.a.net_active()) || (b.a.net_in_lobby && b.a.net_in_lobby())))
            rate.desc = "The network session uses a 30 fps limit. Your lower limit applies offline.";
    }
    b.toggle("display.smooth_motion", "Smooth motion above 60 fps", settings.smooth_motion, [&view](bool on) { ops::set_smooth_motion(host_ops(view), on); })
        .desc = "Now " + st.live_fps + " fps. The game itself runs at 60 steps per second.";
    {
        const int offered = msaa_levels_offered();
        std::vector<std::string> labels;
        for (int i = 0; i < offered; ++i) labels.push_back(menu::kMsaaNames[i]);
        int current = 0;
        for (int i = 0; i < offered; ++i)
            if (settings.msaa >= menu::kMsaaValues[i]) current = i;
        Row& r = b.choice("display.msaa", "Anti-aliasing", labels, current, [&view](int i) { ops::set_msaa(host_ops(view), menu::kMsaaValues[i]); });
        const int now_samples = view.samples > 1 ? view.samples : 0;
        r.desc = "Now " + std::to_string(now_samples) + "x.";
        if (st.platform == MenuPlatform::android && menu::kMsaaValues[current] != now_samples)
            r.desc += " Applies after you close and reopen the app.";
        r.badge = "Next start";
    }
    b.section("Second screen");
    if (st.platform == MenuPlatform::android) {
        b.choice("display.screen2_mode", "Lower screen", {menu::kScreen2ModeShort[0], menu::kScreen2ModeShort[1]},
                 settings.screen2_mode == Screen2Mode::off ? 1 : 0,
                 [&view](int i) { ops::set_screen2_mode(host_ops(view), i == 1 ? Screen2Mode::off : Screen2Mode::automatic); });
        const Screen2Display d = display_now(st);
        if (settings.screen2_mode == Screen2Mode::off) b.info("The panels are not shown on a second screen.");
        else if (d.surface)
            b.info("Now on display " + std::to_string(d.id) + " \"" + d.name + "\", " + std::to_string(d.width) + " x " + std::to_string(d.height));
        else b.info("No second screen now");
    }
    b.toggle("display.screen2_overlay", "Panels over the game", settings.screen2_overlay, [&view](bool on) { ops::set_screen2_overlay(host_ops(view), on); })
        .desc = "The Status, Online and Gestures panels as a window over the game.";
    b.link("display.advanced", "Advanced", "advanced");
    b.section("Personal layout");
    b.link("display.layout", "HUD layout and effects", "layout", kHudProfiles[active_layout(b)]);
}

void display_hud(Builder& b) {
    HostView& view = b.view;
    Settings& settings = view.settings;
    {
        // (Not locked online: it is this machine's picture only.)
        Row& r = b.choice("display.next_level", "Next level in the HUD",
                          {menu::kNextLevelNames[0], menu::kNextLevelNames[1], menu::kNextLevelNames[2]},
                          int(parse_next_level_mode(settings.next_level)), [&view](int i) { ops::set_next_level(host_ops(view), NextLevelMode(i)); });
        r.desc = "Show the EXP needed for the next level.";
        if (view.next_level.known_missing()) r.locked = menu::kNextLevelLocked;
    }
    b.choice("display.weapon_preview", menu::kWeaponPreview, {menu::kWeaponLookNames[0], menu::kWeaponLookNames[1], menu::kWeaponLookNames[2]},
             int(parse_weapon_look(settings.weapon_preview)), [&view](int i) { ops::set_weapon_preview(host_ops(view), WeaponLook(i)); })
        .desc = menu::kWeaponPreviewNote;
    b.choice("display.drop_mod_slots", menu::kDropModSlots, {std::begin(menu::kDropModNames), std::end(menu::kDropModNames)},
             settings.drop_mod_slots + 1, [&view](int i) { ops::set_drop_mod_slots(host_ops(view), i - 1); })
        .desc = menu::kDropModNote;
    comfort_rows(b, ComfortPage::screen);
}

void display_layout(Builder& b) {
    auto& view = b.view;
    if (b.st.nav.focus_id.starts_with("layout.chat_")) view.preview_chat_layout = true;
    const auto index = active_layout(b);
    const auto& layout = view.settings.layouts[index];
    b.section("Combat visibility");
    const auto& visibility = view.settings.visibility;
    auto effects = [&](const char* id, const char* name, int Visibility::*field) {
        b.values(RowKind::stepper, id, name, menu::grid(25, 100, 25), visibility.*field, percent, [&view, field](double v) {
            auto next = view.settings.visibility;
            next.*field = int(std::lround(v));
            ops::set_visibility(host_ops(view), next);
        });
    };
    effects("layout.own", "My effects", &Visibility::own);
    effects("layout.team", "Team effects", &Visibility::team);
    b.toggle("layout.flash", "Reduce flashes", visibility.reduce_flashes, [&view](bool on) {
        auto next = view.settings.visibility;
        next.reduce_flashes = on;
        ops::set_visibility(host_ops(view), next);
    }).desc = "Soften hit flashes and bright full-screen overlays.";
    b.toggle("layout.warnings", "Attack warnings", visibility.warnings, [&view](bool on) {
        auto next = view.settings.visibility;
        next.warnings = on;
        ops::set_visibility(host_ops(view), next);
    }).desc = "Warn about incoming hits near you. Instant and moving attacks can evade detection.";
    b.toggle("layout.meter", "DPS and EXP per minute", visibility.combat_meter, [&view](bool on) {
        auto next = view.settings.visibility;
        next.combat_meter = on;
        ops::set_visibility(host_ops(view), next);
    }).desc = "Your damage per second and EXP per minute over the last 60 seconds of play in this area.";
    b.section(kHudProfiles[index]);
    b.info("0% means left or top, 100% right or bottom. Auto uses the usual position.");
    b.action("layout.reset", "Reset this layout", [&view, index] { ops::set_hud_layout(host_ops(view), index, {}); });
    for (const auto& c : kHudComponents) {
        b.section(c.name);
        for (const auto& f : kHudFields) {
            const auto id = std::string("layout.") + c.key + f.key;
            b.values(RowKind::stepper, id, f.name, menu::grid(f.low, f.high, 5), (layout.*c.part).*f.value,
                     [](double v) { return v < 0 ? std::string("Auto") : percent(v); }, [&view, index, c, f](double v) {
                         auto next = view.settings.layouts[index];
                         (next.*c.part).*f.value = int(std::lround(v));
                         ops::set_hud_layout(host_ops(view), index, next);
                         if (c.part == &HudLayout::chat) view.preview_chat_layout = true;
                     }).desc = std::string(c.name) + " / " + kHudProfiles[index];
        }
    }
}

void display_minimap(Builder& b) {
    auto& view = b.view;
    const auto& map = view.settings.minimap;
    b.toggle("minimap.enabled", "Global minimap", map.enabled,
             [&view](bool on) { ops::set_map_option(host_ops(view), &MapOptions::enabled, on); })
        .desc = "Off restores the original map in dungeons with a map recorder.";
    if (!map.enabled) return;
    b.toggle("minimap.fit", "Fit whole area", map.fit,
             [&view](bool on) { ops::set_map_option(host_ops(view), &MapOptions::fit, on); });
    for (const auto& scale : kMapScales) {
        if (map.fit && scale.value == &MapOptions::zoom) continue;
        b.values(RowKind::stepper, std::string("minimap.") + scale.key, scale.label, menu::grid(scale.low, scale.high, 5),
                 map.*scale.value, percent, [&view, scale](double v) { ops::set_map_scale(host_ops(view), scale, int(std::lround(v))); });
    }
    b.section("Markers");
    for (const auto& layer : kMapLayers)
        b.toggle(std::string("minimap.") + layer.key, layer.label, map.*layer.visible,
                 [&view, layer](bool on) { ops::set_map_option(host_ops(view), layer.visible, on); });
}

void display_camera(Builder& b) {
    auto& view = b.view;
    auto& cfg = view.settings.camera;
    auto& mode = b.choice("camera.view", "View", {kCameraViews[0], kCameraViews[1]},
                          int(cfg.view), [&view](int i) {
                              auto next = view.settings.camera;
                              next.view = CameraView(i);
                              ops::set_camera(host_ops(view), next);
                          });
    mode.desc = "For one local player, including LAN and online. Scenes keep the original camera.";
    b.toggle("camera.split_screen", "Split screen for two local players", cfg.split_screen, [&view](bool on) {
        auto next = view.settings.camera;
        next.split_screen = on;
        ops::set_camera(host_ops(view), next);
    }).desc = "Side by side in third person. Each player controls their camera with the right stick.";
    if (cfg.view == CameraView::original && !cfg.split_screen) return;
    b.info(b.st.platform == MenuPlatform::android ? "Look with the right stick."
                                                 : "Look with the right stick or move the mouse. Middle-click to center.");
    for (const auto& slider : kCameraSliders) {
        if (slider.value == &CameraSettings::mouse && b.st.platform == MenuPlatform::android) continue;
        b.values(RowKind::stepper, std::string("camera.") + slider.key, slider.label, menu::grid(slider.low, slider.high, slider.step),
                 cfg.*slider.value, [slider](double v) {
                     return slider.value == &CameraSettings::fov ? std::to_string(int(std::lround(v))) + " deg" : percent(v);
                 }, [&view, slider](double v) {
                     auto next = view.settings.camera;
                     next.*slider.value = int(std::lround(v));
                     ops::set_camera(host_ops(view), next);
                 });
    }
    b.toggle("camera.invert_y", "Invert vertical look", cfg.invert_y, [&view](bool on) {
        auto next = view.settings.camera;
        next.invert_y = on;
        ops::set_camera(host_ops(view), next);
    });
    b.action("camera.reset", "Reset camera adjustments", [&view] {
        CameraSettings next;
        next.view = view.settings.camera.view;
        next.split_screen = view.settings.camera.split_screen;
        ops::set_camera(host_ops(view), next);
    });
}

#ifdef DW4_STEAMVR
void display_vr(Builder& b) {
    auto& view = b.view;
    const auto& cfg = view.settings.vr;
    b.choice("vr.turn", "Right stick turning", {std::begin(kVrTurnLabels), std::end(kVrTurnLabels)},
             int(cfg.turn), [&view](int i) {
                 auto next = view.settings.vr;
                 next.turn = VrTurn(i);
                 ops::set_vr(host_ops(view), next);
             }).desc = "Snap turns once per flick. Smooth turns faster as you push the stick farther.";
    for (const auto& slider : kVrSliders) {
        if (!slider.visible(cfg.turn)) continue;
        auto& row = b.values(RowKind::stepper, std::string("vr.") + slider.key, slider.label,
                             menu::grid(slider.low, slider.high, slider.step), cfg.*slider.value,
                             [slider](double v) { return std::to_string(int(std::lround(v))) + slider.unit(); },
                             [&view, slider](double v) {
                                 auto next = view.settings.vr;
                                 next.*slider.value = int(std::lround(v));
                                 ops::set_vr(host_ops(view), next);
                             });
        if (slider.value == &VrComfort::hud_offset) row.desc = "Positive values move the HUD up.";
    }
    for (const auto& toggle : kVrToggles) {
        b.toggle(std::string("vr.") + toggle.key, toggle.label, cfg.*toggle.value, [&view, toggle](bool on) {
            auto next = view.settings.vr;
            next.*toggle.value = on;
            ops::set_vr(host_ops(view), next);
        }).desc = toggle.help;
    }
    b.action("vr.reset", "Reset VR comfort", [&view] { ops::set_vr(host_ops(view), VrComfort{}); });
}
#endif

void display_advanced(Builder& b) {
    HostView& view = b.view;
    b.toggle("display.vsync", "VSync", view.settings.vsync, [&view](bool on) { ops::set_vsync(host_ops(view), on); });
    b.link("display.performance", "Performance", "performance");
}

void display_performance(Builder& b) {
    State& st = b.st;
    b.page.live = true;
    float worst = 0, total = 0;
    for (const float t : st.live_frames) {
        worst = std::max(worst, t);
        total += t;
    }
    char text[64];
    std::snprintf(text, sizeof text, "Average %.1f ms", total / float(st.live_frames.size()));
    b.info(text, InfoTone::normal);
    std::snprintf(text, sizeof text, "Worst %.1f ms", worst);
    b.info(text, InfoTone::normal);
    b.info("Now " + st.live_fps + " fps", InfoTone::normal);
    // The frame time graph (the last 240 frames; taken at 2 Hz like the
    // numbers, so the lower screen does not swap every pass).
    Row& graph = b.add(RowKind::progress, "display.frame_graph", "Frame time, the last 240 frames (the line: 16.7 ms)");
    graph.graph.assign(st.live_frames.begin(), st.live_frames.end());
    graph.graph_full = std::max(33.4f, worst);
}

// ---------------------------------------------------------------- Graphics

void graphics_root(Builder& b) {
    HostView& view = b.view;
    auto& g = view.settings.graphics;
    const GlRenderer::Caps caps = view.renderer ? view.renderer->caps() : GlRenderer::Caps{};
    const auto set = [&view](GraphicsOptions options) { ops::set_graphics(host_ops(view), options); };
    b.choice("graphics.texture_quality", "Texture quality",
             {texture_quality_label(TextureQuality::original), texture_quality_label(TextureQuality::high), texture_quality_label(TextureQuality::ultra)},
             int(g.texture_quality), [&g, set](int i) {
                 GraphicsOptions o = g;
                 o.texture_quality = TextureQuality(i);
                 set(o);
             });
    if (b.a.texture_panel) {
        const TexturePackPanel panel = b.a.texture_panel();
        if (panel.loading) b.info("Reading the texture pack folder " + panel.folder.string() + " ...");
        else if (panel.pack) {
            const auto& index = panel.pack->index();
            if (!index.error.empty()) b.info("The texture pack is not used: " + index.error, InfoTone::error);
            else if (index.textures.empty()) b.info("No texture pack in " + panel.folder.string() + ".");
            else b.info((index.name.empty() ? std::string() : index.name + ": ") + std::to_string(index.textures.size()) + " pack textures");
            if (!index.other_encodings.empty()) {
                std::string names;
                for (const auto& name : index.other_encodings) names += (names.empty() ? "" : ", ") + name;
                b.info("The pack also holds files for other devices (" + names + ").");
            }
            if (!index.warnings.empty()) b.link("graphics.pack_warnings", "Pack warnings (" + std::to_string(index.warnings.size()) + ")", "warnings");
        }
    }
    {
        const int count = texture_filters_offered(caps);
        std::vector<std::string> labels;
        for (int i = 0; i < count; ++i) labels.push_back(texture_filter_label(TextureFilter(i)));
        b.choice("graphics.texture_filter", "Texture filtering", labels, std::min(int(g.texture_filter), count - 1), [&g, set](int i) {
            GraphicsOptions o = g;
            o.texture_filter = TextureFilter(i);
            set(o);
        });
    }
    b.choice("graphics.sharpening", "Sharpening", {sharpening_label(Sharpening::off), sharpening_label(Sharpening::low), sharpening_label(Sharpening::high)},
             int(g.sharpening), [&g, set](int i) {
                 GraphicsOptions o = g;
                 o.sharpening = Sharpening(i);
                 set(o);
             });
    b.choice("graphics.shadow_quality", "Shadow quality",
             {shadow_quality_label(ShadowQuality::original), shadow_quality_label(ShadowQuality::high),
              shadow_quality_label(ShadowQuality::ultra), shadow_quality_label(ShadowQuality::soft)},
             int(g.shadow_quality), [&g, set](int i) {
                 GraphicsOptions o = g;
                 o.shadow_quality = ShadowQuality(i);
                 set(o);
             });
    {
        const std::vector<double> list(std::begin(menu::kTextureMemoryValues), std::end(menu::kTextureMemoryValues));
        Row& r = b.values(RowKind::choice, "graphics.texture_memory", "Texture memory", list, g.texture_memory_mb,
                          [](double v) {
                              for (std::size_t i = 0; i < std::size(menu::kTextureMemoryValues); ++i)
                                  if (menu::kTextureMemoryValues[i] == int(v)) return std::string(menu::kTextureMemoryNames[i]);
                              return std::to_string(int(v)) + " MiB (settings.ini)";
                          },
                          [&g, set](double v) {
                              GraphicsOptions o = g;
                              o.texture_memory_mb = int(v);
                              set(o);
                          });
        r.desc = b.st.live_memory;
    }
    b.link("graphics.advanced", "Advanced", "advanced");
}

void graphics_warnings(Builder& b) {
    if (!b.a.texture_panel) return;
    const TexturePackPanel panel = b.a.texture_panel();
    if (!panel.pack || panel.pack->index().warnings.empty()) {
        b.page.valid = false;
        return;
    }
    for (const auto& w : panel.pack->index().warnings) b.info(w, InfoTone::warn);
}

void graphics_advanced(Builder& b) {
    HostView& view = b.view;
    auto& g = view.settings.graphics;
    char buffer[16];
    b.values(RowKind::stepper, "graphics.lod_bias", "Mip LOD bias", menu::grid(GraphicsOptions::kLodBiasMin, GraphicsOptions::kLodBiasMax, menu::kLodBiasStep),
             g.lod_bias,
             [&buffer](double v) {
                 std::snprintf(buffer, sizeof buffer, "%+.2f", v);
                 return std::string(buffer);
             },
             [&view](double v) {
                 GraphicsOptions o = view.settings.graphics;
                 o.lod_bias = float(v);
                 ops::set_graphics(host_ops(view), o);
             })
        .desc = "For mipmapped textures: below 0 sharper (may shimmer), above 0 softer.";
    F1Actions& a = b.a;
    const bool android = b.st.platform == MenuPlatform::android;
    if (android) {
        // (Android: the packs' folder is the app's own; a typed path could
        // point nowhere the app may read.)
        // (A relative folder, while the app's mods folder does not exist
        // yet: where it goes, under the app's own folder.)
        std::filesystem::path folder = a.texture_panel ? a.texture_panel().folder : std::filesystem::path();
        if (folder.is_relative() && !app_root().empty()) folder = app_root() / folder;
        b.info("Put texture packs into " + folder.generic_string() + ".", InfoTone::normal);
    } else {
        Row& folder = b.add(RowKind::text, "graphics.pack_folder", "Texture pack folder");
        folder.text = view.settings.texture_pack.string();
        folder.hint = "mods/textures";
        folder.max_length = 255;
        folder.plain = true; // (a path: no suggestions, no autocorrection, no capitals)
        folder.commit = [&a, &view](const std::string& text) {
            const auto reload = a.texture_panel ? a.texture_panel().reload : std::function<void()>();
            ops::set_texture_pack_folder(host_ops(view), std::filesystem::path(std::u8string(text.begin(), text.end())), reload);
        };
    }
    b.action("graphics.reload", "Reload texture pack", [&a] {
        if (a.texture_panel)
            if (const auto reload = a.texture_panel().reload) reload();
    });
    b.info(std::string("A pack is a folder with a dw4pack.tsv manifest and DDS files, or loose PNG / DDS files named ..._<16 hex digit hash>.png / .dds") +
           (android ? "." : " (docs/TEXTURES.md)."));
}

// ---------------------------------------------------------------- Controls

void controls_root(Builder& b) {
    HostView& view = b.view;
    Settings& settings = view.settings;
    State& st = b.st;
    const auto& known = view.pads.pads();
    if (known.empty()) b.info("No controller: touch only", InfoTone::normal);
    for (std::size_t i = 0; i < known.size() && i < 4; ++i)
        b.info("Player " + std::to_string(i + 1) + ": " + family_name(known[i].family) + " (" + known[i].name + ")", InfoTone::normal);
    {
        int current = 0;
        for (int i = 0; i < int(std::size(menu::kPromptFamilies)); ++i)
            if (settings.prompts == family_id(menu::kPromptFamilies[i])) current = i + 1;
        std::vector<std::string> labels(std::begin(menu::kPromptNames), std::end(menu::kPromptNames));
        b.choice("controls.prompts", "Button prompts", labels, current, [&view](int i) {
            ops::set_prompts(host_ops(view), i == 0 ? std::nullopt : std::optional<PadFamily>(menu::kPromptFamilies[i - 1]));
        });
        const PadFamily family = view.prompt_family();
        // (Each GameCube control with the picture it shows: "L {L2}".)
        Row& preview = b.info(std::string("The game's buttons on ") + family_name(family) + ":");
        preview.glyph_family = family;
        static const std::pair<PromptControl, const char*> kPreview[] = {
            {PromptControl::a, "A"},         {PromptControl::b, "B"},     {PromptControl::x, "X"},           {PromptControl::y, "Y"},
            {PromptControl::start, "START"}, {PromptControl::l, "L"},     {PromptControl::r, "R"},           {PromptControl::z, "Z"},
            {PromptControl::stick, "Stick"}, {PromptControl::c_stick, "C-stick"}, {PromptControl::dpad, "D-pad"}};
        for (const auto& [control, name] : kPreview) {
            preview.glyphs.push_back(prompt_face(family, settings, control));
            preview.glyph_captions.push_back(name);
        }
    }
    {
        bool thor_pad = false, gc_pad = false;
        for (const auto& pad : known) {
            thor_pad = thor_pad || pad.family == PadFamily::thor;
            gc_pad = gc_pad || pad.family == PadFamily::gamecube;
        }
        // (As on the PC: with a Thor's pad or a chosen style; a PC test run
        // with Android's rules shows it always.)
        if (thor_pad || settings.thor_style != ThorStyle::automatic || (view.test_run && st.platform == MenuPlatform::android)) {
            const std::string automatic = std::string("As the Thor's setting (") +
                                          (view.thor_device ? (*view.thor_device == ThorStyle::xbox ? "Xbox" : "Standard") : "unknown") + ")";
            const int current = settings.thor_style == ThorStyle::standard ? 1 : settings.thor_style == ThorStyle::xbox ? 2 : 0;
            b.choice("controls.thor_style", "AYN Thor controller style", {automatic, menu::kThorStyleNames[0], menu::kThorStyleNames[1]}, current,
                     [&view](int i) {
                         ops::set_thor_style(host_ops(view), i == 1 ? ThorStyle::standard : i == 2 ? ThorStyle::xbox : ThorStyle::automatic);
                     })
                .desc = "Thor Settings > Controller style.";
        }
        b.choice("controls.nintendo_layout", "Nintendo layout", {menu::kLayoutNames[0], menu::kLayoutNames[1]},
                 settings.nintendo_layout == NintendoLayout::by_position ? 1 : 0,
                 [&view](int i) { ops::set_nintendo_layout(host_ops(view), i ? NintendoLayout::by_position : NintendoLayout::by_label); });
        Row& menu_row = b.choice("controls.menu_buttons", "Menu buttons",
                                 {menu::kMenuButtonNames[0], menu::kMenuButtonNames[1], menu::kMenuButtonNames[2]}, int(settings.menu_buttons),
                                 [&view](int i) { ops::set_menu_buttons(host_ops(view), MenuButtons(i)); });
        (void)menu_row;
        if (gc_pad || settings.gamecube_layout != GameCubeLayout::original)
            b.choice("controls.gamecube_layout", "GameCube controller", {menu::kGameCubeNames[0], menu::kGameCubeNames[1]},
                     settings.gamecube_layout == GameCubeLayout::bindings ? 1 : 0,
                     [&view](int i) { ops::set_gamecube_layout(host_ops(view), i ? GameCubeLayout::bindings : GameCubeLayout::original); });
        Row& glyphs = b.info("The menus' buttons now:");
        glyphs.glyph_family = view.prompt_family();
        glyphs.glyphs = {console_face(ConsoleGlyph::ok, glyphs.glyph_family, settings, st.platform),
                         console_face(ConsoleGlyph::back, glyphs.glyph_family, settings, st.platform)};
        glyphs.glyph_captions = {"Confirm", "Back"};
    }
    b.section("Bindings");
    for (int group = 0; group < 4; ++group) {
        static const char* ids[] = {"buttons", "stick", "dpad", "cstick"};
        b.link(std::string("controls.bind.") + ids[group], pad_group_name(PadGroup(group)), std::string("bindings.") + ids[group]);
    }
    if (b.a.gestures) b.link("controls.gestures", kGesturesTitle, "gestures", "Play one, choose the wheel's eight, its button.");
    Row& reset = b.action("controls.reset", "Default controller layout", {});
    reset.destructive = true;
    reset.confirm = confirm("Reset all controller bindings to the defaults?", "Every button, stick, D-pad and C-stick binding goes back to the default.",
                            {"Reset", "Cancel"}, {[&view] { ops::reset_pad_bindings(host_ops(view)); }, {}}, 1, 0);
    if (view.controller_log) b.info("Controller log: " + view.controller_log->path().string());
}

void controls_bindings(Builder& b, int group) {
    HostView& view = b.view;
    Settings& settings = view.settings;
    const PadFamily family = binding_family(view);
    {
        // ("Clear a slot: long-press it or {DEL}": the clear button's picture
        // after its caption, on a line of its own.)
        Row& how = b.info("Tap a slot, then press a button or pull a trigger.");
        how.glyph_family = view.prompt_family();
        how.glyphs = {console_face(ConsoleGlyph::del, how.glyph_family, settings, b.st.platform)};
        how.glyph_captions = {"Clear a slot: long-press it or"};
        if (how.glyphs.front().face == Face::none && how.glyphs.front().key.empty()) {
            how.glyphs.clear();
            how.glyph_captions.clear();
            how.label = "Tap a slot, then press a button or pull a trigger. To clear a slot, long-press it.";
        }
    }
    if (family == PadFamily::gamecube && settings.gamecube_layout == GameCubeLayout::original)
        b.info("A GameCube controller plays 1:1 and does not use these bindings.", InfoTone::warn);
    b.info(std::string("Pictures: ") + family_name(family));
    if (group == int(PadGroup::dpad)) b.info(kWeaponBindHelp);
    if (group == int(PadGroup::dpad) || group == int(PadGroup::buttons)) b.info(kBuffBindHelp);
    if (group == int(PadGroup::buttons)) b.info(kRapidBindHelp);
    static const char* ids[] = {"buttons", "stick", "dpad", "cstick"};
    for (std::size_t k = 0; k < settings.pad.size(); ++k) {
        if (pad_key_group(PadKey(k)) != PadGroup(group)) continue;
        Row& r = b.add(RowKind::binding, std::string("controls.bind.") + ids[group] + "." + pad_key_ini_name(PadKey(k)), pad_key_name(PadKey(k)));
        r.key = PadKey(k);
        for (std::size_t slot = 0; slot < settings.pad[k].size(); ++slot) {
            Cell cell;
            const PadInput& input = settings.pad[k][slot];
            cell.label = pad_input_label(family, settings, input);
            if (cell.label.empty()) cell.label = "-";
            const Face face = face_of(family, settings.nintendo_layout, input);
            if (face != Face::none && face != Face::misc) {
                cell.glyph.face = face;
                cell.has_glyph = true;
            }
            r.cells.push_back(cell);
        }
    }
}

// ---------------------------------------------------------------- Gestures

// F1 > Gestures (gesture_ui.hpp; from Controls and from Online): the gestures
// with their play rows, the wheel's places, its button and key. The PC's tab
// has the same (gesture_page.cpp).
void gestures_page(Builder& b) {
    HostView& view = b.view;
    const Settings& settings = view.settings;
    State& st = b.st;
    GestureUi* ui = b.a.gestures;
    if (!ui) {
        b.page.valid = false;
        return;
    }
    // (Android: a keyboard is the PC's controller.)
    const bool keyboard = st.platform != MenuPlatform::android;
    const char* key_name = keyboard && settings.gesture_key != SDL_SCANCODE_UNKNOWN ? SDL_GetScancodeName(settings.gesture_key) : nullptr;
    const char* pad_clash = gesture_button_clash(view);
    const char* key_clash = gesture_key_clash(settings);
    b.info(kGestureIntro, InfoTone::normal);
    for (const auto& line : gesture_how_to(pad_clash ? GesturePad::off : settings.gesture_pad, key_name && !key_clash ? key_name : "")) b.info(line);

    b.section("Play");
    // Offline the open menu pauses the game, and the figure would never come to
    // stand: the menu closes then. Online and in a LAN game it stays open.
    const bool pauses = b.a.game_paused && b.a.game_paused();
    for (const GestureButton& button : ui->all) {
        const GestureRow* gesture = find_gesture(button.id);
        if (!gesture) continue;
        const bool stops = button.stops;
        // (One id for both words of a pair: the rookies'.)
        Row& r = b.add(RowKind::entry, std::string("gestures.play.") + gesture->rookie.code, button.label);
        r.run = [&st, ui, id = button.id, pauses] {
            ui->play = id;
            if (pauses) request_close(st, "a gesture");
        };
        r.locked = button.grey;
        r.ok_hint = stops ? "Stop" : "Play";
        r.highlight = button.playing;
        r.right_tone = InfoTone::ok;
        if (button.playing) r.right = stops ? "Stop" : "Playing";
        if (pauses && button.grey.empty()) r.desc = stops ? "Closes the menu; then it stops." : "Closes the menu; then it starts.";
    }

    b.section("The wheel, clockwise from the top");
    std::vector<std::string> labels;
    std::vector<int> ids;
    for (const GestureButton& button : ui->all) {
        labels.push_back(button.label);
        ids.push_back(button.id);
    }
    for (std::size_t place = 0; place < settings.gesture_wheel.size(); ++place) {
        const auto at = std::find(ids.begin(), ids.end(), settings.gesture_wheel[place]);
        const int current = at == ids.end() ? -1 : int(at - ids.begin());
        const std::string name = "Place " + std::to_string(place + 1);
        Row& r = b.choice("gestures.place." + std::to_string(place + 1), name, labels, current,
                          [&view, place, ids](int i) { ops::set_gesture_place(host_ops(view), place, ids[std::size_t(i)]); });
        if (current < 0) r.value = "Empty"; // (an id this version does not know)
        // Left and Right go through the gestures that no place has, so a walk
        // through the list does not reorder the others; the list (A) offers all
        // twelve, and one of another place swaps the two.
        const auto next = [ids, current, wheel = settings.gesture_wheel](int dir) {
            for (int i = current + dir; i >= 0 && i < int(ids.size()); i += dir)
                if (std::find(wheel.begin(), wheel.end(), ids[std::size_t(i)]) == wheel.end()) return i;
            return -1;
        };
        r.can_step = [next](int dir) { return next(dir < 0 ? -1 : 1) >= 0; };
        r.step = [&st, &view, next, place, ids, labels, name](int dir) {
            const int i = next(dir < 0 ? -1 : 1);
            if (i < 0) return;
            ops::set_gesture_place(host_ops(view), place, ids[std::size_t(i)]);
            Row line;
            line.label = name;
            log_change(st, line, labels[std::size_t(i)]);
        };
    }
    b.info("Left and Right show the gestures that are on no place. In the list, one that another place has swaps the two.");
    Row& reset = b.action("gestures.reset", "Reset the wheel", {});
    reset.confirm = confirm("Reset the wheel?", "The first eight gestures go back to their places. The button and the key stay as they are.",
                            {"Reset", "Cancel"}, {[&view] { ops::reset_gesture_wheel(host_ops(view)); }, {}}, 1);

    b.section("Settings");
    {
        std::vector<std::string> names(std::begin(menu::kGesturePadNames), std::end(menu::kGesturePadNames));
        Row& r = b.choice("gestures.pad", "Wheel button", std::move(names), int(settings.gesture_pad),
                          [&view](int i) { ops::set_gesture_pad(host_ops(view), GesturePad(i)); });
        r.desc = pad_clash                                   ? gesture_clash_text(pad_clash, false)
                 : settings.gesture_pad == GesturePad::back ? std::string(gesture_back_note(back_button_toggles_menu(view)))
                                                            : std::string("The controller's button that opens the wheel.");
    }
    if (keyboard) {
        std::vector<std::string> names(std::begin(menu::kGestureKeyNames), std::end(menu::kGestureKeyNames));
        int current = -1;
        for (std::size_t i = 0; i < names.size(); ++i)
            if (SDL_GetScancodeFromName(names[i].c_str()) == settings.gesture_key) current = int(i); // ("Off": no key)
        // (A key set in settings.ini outside the list shows as itself.)
        if (current < 0) {
            names.push_back(key_name && *key_name ? key_name : "?");
            current = int(names.size()) - 1;
        }
        Row& r = b.choice("gestures.key", "Wheel key", names, current, [&view, names](int i) {
            ops::set_gesture_key(host_ops(view), SDL_GetScancodeFromName(names[std::size_t(i)].c_str()));
        });
        r.desc = key_clash ? gesture_clash_text(key_clash, true) : std::string("The keyboard's key that opens the wheel.");
    }
    b.toggle("gestures.show_others", "Show other players' gestures", settings.gesture_show_others,
             [&view](bool on) { ops::set_gesture_show_others(host_ops(view), on); })
        .desc = "Off: other players' Digimon just stand there. Players on this machine always show theirs.";
}

// ---------------------------------------------------------------- Cheats

void cheats_root(Builder& b) {
    auto& a = b.a;
    HostView& view = b.view;
    Settings& settings = view.settings;
    const bool off = a.cheats_online && a.cheats_online();
    b.section("This session (not saved)");
    if (a.cheats) {
        const auto& cheats = a.cheats();
        // (A plain write into the engine: offline only, the rows are locked in
        // a session, so it needs no entry of the rollback arena.)
        const auto session = [&](const char* id, const char* label, bool dw4::engine::Cheats::* field) {
            Row& r = b.toggle(id, label, cheats.*field, [&a, field](bool on) { a.cheats().*field = on; });
            r.badge = "This session";
            if (off) r.locked = "Cheats are off online.";
        };
        session("cheats.god", "God mode", &dw4::engine::Cheats::god);
        session("cheats.infinite_mp", "Infinite MP", &dw4::engine::Cheats::infinite_mp);
        session("cheats.one_hit", "One-hit defeats", &dw4::engine::Cheats::one_hit);
    }
    b.section("Balance (saved)");
    const std::vector<double> rates(std::begin(menu::kRateSteps), std::end(menu::kRateSteps));
    const auto rate = [&](const char* id, const char* label, int& field) {
        Row& r = b.values(RowKind::stepper, id, label, rates, field, percent, [&field, &a](double v) {
            field = int(std::lround(v));
            if (a.gameplay_changed) a.gameplay_changed();
        });
        if (off) {
            const bool lan = (a.net_active && a.net_active()) || (a.net_in_lobby && a.net_in_lobby());
            r.locked = lan ? "On LAN, the host's settings apply." : "Online, the server's settings apply.";
        }
    };
    rate("cheats.exp_rate", "EXP from enemies", settings.exp_rate);
    rate("cheats.damage_dealt", "Damage of your hits", settings.damage_dealt);
    rate("cheats.damage_taken", "Damage enemies do", settings.damage_taken);
    {
        std::string status;
        if (a.randomizer_status)
            for (const auto& line : a.randomizer_status()) status += (status.empty() ? "" : " ") + line.text;
        b.link("cheats.randomizer", "Randomizer", "randomizer", settings.rand_seed ? "Seed " + std::to_string(settings.rand_seed) + ". " + status : status);
    }
    if (a.players) {
        const auto players = a.players();
        if (!players.empty()) b.section("Players");
        for (const auto& p : players) b.link("cheats.player." + std::to_string(p.slot + 1), "Player " + std::to_string(p.slot + 1), "player." + std::to_string(p.slot + 1), p.stats);
    }
}

void cheats_randomizer(Builder& b) {
    auto& a = b.a;
    HostView& view = b.view;
    Settings& settings = view.settings;
    const bool off = a.cheats_online && a.cheats_online();
    if (a.randomizer_status) b.infos_of(a.randomizer_status());
    // (Online the PC shows them disabled: the same reason as the rows below.)
    const auto* lobby = a.online_lobby ? a.online_lobby() : nullptr;
    const std::string lock = randomizer_lock(off, lobby && lobby->in_world());
    if (a.randomizer_can_unbind && a.randomizer_can_unbind()) {
        Row& r = b.action("cheats.unbind", "Play this save without the randomizer", {});
        r.locked = lock;
        r.confirm = confirm("Play this save without the randomizer?", "The save plays the original game from now on, also after a restart.",
                            {"Play original", "Cancel"},
                            {[&a] {
                                 a.randomizer_unbind();
                                 if (a.gameplay_changed) a.gameplay_changed();
                             },
                             {}},
                            1);
    }
    if (a.randomizer_can_bind && a.randomizer_can_bind()) {
        Row& r = b.action("cheats.bind", "Bind the settings below to this save", {});
        r.locked = lock;
        r.confirm = confirm("Bind the settings below to this save?", "The save plays these randomizer settings from now on.", {"Bind", "Cancel"},
                            {[&a] {
                                 a.randomizer_bind();
                                 if (a.gameplay_changed) a.gameplay_changed();
                             },
                             {}},
                            1);
    }
    b.section("For new games");
    for (bool full : {false, true}) {
        auto& preset = b.action(full ? "cheats.full" : "cheats.light", full ? "Randomizer: Full" : "Randomizer: Light",
                                [&settings, &a, full] {
                                    if (!settings.rand_seed && a.randomizer_new_seed) a.randomizer_new_seed();
                                    settings.randomizer_preset(full);
                                    if (a.gameplay_changed) a.gameplay_changed();
                                });
        preset.locked = lock;
        preset.desc = full ? "Light, plus shuffled dungeon entrances within each area."
                           : "Loot per place, one enemy family per wave and three new start weapons.";
    }
    auto& chaos = b.action("cheats.chaos", "Randomizer: Chaos", [&settings, &a] {
        if (!settings.rand_seed && a.randomizer_new_seed) a.randomizer_new_seed();
        settings.randomizer_preset(true);
        settings.rand_enemies = 1;
        if (a.gameplay_changed) a.gameplay_changed();
    });
    chaos.locked = lock;
    chaos.desc = "Full with a separate roll for every eligible enemy.";
    Row& code = b.add(RowKind::text, "cheats.code", "Share code");
    code.text = settings.randomizer_code();
    code.desc = "Enter a code like 3-12345. Only a valid code changes the settings.";
    code.max_length = 13;
    code.locked = lock;
    code.commit = [&settings, &a](const std::string& value) {
        if (settings.import_randomizer(value) && a.gameplay_changed) a.gameplay_changed();
    };
    Row& seed = b.add(RowKind::number, "cheats.seed", "Seed");
    seed.text = std::to_string(settings.rand_seed);
    seed.desc = "0 is off.";
    seed.min = 0;
    seed.max = 2147483647.0; // (settings.ini keeps 31 bits: settings.cpp store)
    seed.max_length = 10;
    seed.locked = lock;
    seed.commit = [&settings, &a](const std::string& text) {
        settings.rand_seed = std::uint32_t(std::strtoull(text.c_str(), nullptr, 10));
        if (a.gameplay_changed) a.gameplay_changed();
    };
    b.action("cheats.new_seed", "New seed", [&a] {
         a.randomizer_new_seed();
         if (a.gameplay_changed) a.gameplay_changed();
     }).locked = lock;
    b.toggle("cheats.drops", "Loot per place", settings.rand_drops, [&settings, &a](bool on) {
         settings.rand_drops = on;
         if (a.gameplay_changed) a.gameplay_changed();
     }).locked = lock;
    b.toggle("cheats.start_weapon", "Start weapons", settings.rand_start_weapon, [&settings, &a](bool on) {
         settings.rand_start_weapon = on;
         if (a.gameplay_changed) a.gameplay_changed();
     }).locked = lock;
    b.choice("cheats.enemies", "Enemies", {menu::kEnemyModeNames[0], menu::kEnemyModeNames[1], menu::kEnemyModeNames[2]}, std::clamp(settings.rand_enemies, 0, 2),
             [&settings, &a](int i) {
                 settings.rand_enemies = i;
                 if (a.gameplay_changed) a.gameplay_changed();
             })
        .locked = lock;
    b.choice("cheats.zones", "Loading zones", {menu::kZoneModeNames[0], menu::kZoneModeNames[1]}, std::clamp(settings.rand_zones, 0, 1),
             [&settings, &a](int i) {
                 settings.rand_zones = i;
                 if (a.gameplay_changed) a.gameplay_changed();
             })
        .locked = lock;
    for (const auto& extra : kRandomizerExtras)
        b.toggle("cheats.extra." + std::to_string(extra.mask), extra.name, (settings.rand_extras & extra.mask) != 0,
                 [&settings, &a, mask = extra.mask](bool on) {
                     if (on) settings.rand_extras |= mask;
                     else settings.rand_extras &= ~mask;
                     if (a.gameplay_changed) a.gameplay_changed();
                 }).locked = lock;
    b.info("These apply to new games.");
}

void cheats_player(Builder& b, int slot) {
    auto& a = b.a;
    const auto players = a.players ? a.players() : std::vector<PlayerLine>{};
    const auto found = std::find_if(players.begin(), players.end(), [&](const PlayerLine& p) { return p.slot == slot; });
    if (found == players.end()) {
        b.page.valid = false;
        return;
    }
    b.info(found->stats, InfoTone::normal);
    b.action("cheats.refill", "Refill HP / MP", [&a, slot] { a.cheat_refill(slot); });
    b.action("cheats.level1", "+1 level", [&a, slot] { a.cheat_levels(slot, 1); });
    b.action("cheats.level10", "+10 levels", [&a, slot] { a.cheat_levels(slot, 10); });
    b.action("cheats.bits", "+100,000 bits", [&a, slot] { a.cheat_bits(slot, 100000); });
}

// ---------------------------------------------------------------- Achievements

void achievements_root(Builder& b) {
    auto& a = b.a;
    HostView& view = b.view;
    b.toggle("achievements.enabled", "Achievements", view.settings.achievements, [&view](bool on) { ops::set_achievements(host_ops(view), on); });
    b.toggle("achievements.popups", "Unlock notices", view.settings.achievement_popups,
             [&view](bool on) { ops::set_achievement_popups(host_ops(view), on); });
    if (!a.achievements) return;
    const auto& profile = a.achievements->profile();
    const auto all = achievement_count(profile);
    b.info(std::to_string(all.done) + " of " + std::to_string(all.total) + " unlocked - play time " + (a.play_time ? a.play_time() : ""),
           InfoTone::normal);
    if (a.achievement_notes) b.infos_of(a.achievement_notes());
    b.more("achievements.about", "About achievements",
           std::string("Offline achievements stay on ") + kThisMachine +
               ". Cheats, rebalancing and a save state loaded in the running stage pause them; runs with the randomizer count separately. " +
               std::string(kOnlineAchievementAbout));
    b.link("achievements.results", "Results", "results", "After a boss, since the program started");
    for (int category = 0; category <= int(AchievementCategory::multiplayer); ++category) {
        const auto cat = AchievementCategory(category);
        const auto count = achievement_count(profile, cat);
        b.link("achievements.cat." + std::to_string(category), achievement_category_name(cat), "cat." + std::to_string(category),
               std::to_string(count.done) + " / " + std::to_string(count.total));
    }
}

void achievements_category(Builder& b, int category) {
    auto& a = b.a;
    if (!a.achievements || category < 0 || category > int(AchievementCategory::multiplayer)) {
        b.page.valid = false;
        return;
    }
    for (const auto& line : achievement_lines(a.achievements->profile(), AchievementCategory(category))) {
        Row& r = b.add(RowKind::entry, std::string("achievements.") + line.id, line.title);
        r.desc = line.text;
        r.right = line.right;
        r.right_tone = line.unlocked ? InfoTone::ok : InfoTone::dim;
        r.progress = line.progress;
        r.dimmed = line.online;
        if (!line.randomizer.empty()) r.extra.push_back({InfoTone::dim, "Randomizer: " + line.randomizer});
    }
}

// ---------------------------------------------------------------- Online

// The account and world screens of the lobby, as the PC's F1 Online tab has
// them (online_ui.cpp draw_online_screens): the same model
// (online::OnlineLobby), the same form fields and requests (OnlineUiState:
// game_main carries out the go-along choice, the player card's Remove and
// Report, the host's visibility, Leave instance and Play's close for both
// menus), one console page for the lobby's current screen. B goes back a
// screen there as on the PC (draw_title_online's rule); the player card is a
// sub-page of the Instance page (online/card.<member>, its reasons
// online/card.<member>/report).

using online::Gate;
using online::Screen;

template <std::size_t N> void put_text(char (&buffer)[N], const std::string& text) { std::snprintf(buffer, N, "%s", text.c_str()); }
template <std::size_t N> void wipe_text(char (&buffer)[N]) { std::memset(buffer, 0, N); }

// A form field over one of OnlineUiState's buffers (the system keyboard; a
// password's text never shows).
template <std::size_t N> Row& form_text(Builder& b, const std::string& id, const std::string& label, char (&buffer)[N], bool plain) {
    Row& r = b.add(RowKind::text, id, label);
    r.text = buffer;
    r.max_length = N - 1;
    r.plain = plain;
    char* at = buffer;
    r.commit = [at](const std::string& text) { std::snprintf(at, N, "%s", text.c_str()); };
    return r;
}
template <std::size_t N> Row& form_secret(Builder& b, const std::string& id, const std::string& label, char (&buffer)[N]) {
    Row& r = b.add(RowKind::password, id, label);
    r.text = buffer[0] ? "****" : "";
    r.max_length = N - 1;
    char* at = buffer;
    r.commit = [at](const std::string& text) { std::snprintf(at, N, "%s", text.c_str()); };
    return r;
}

std::string busy_lock(const online::OnlineLobby& lobby) { return lobby.busy() ? "Wait for the request." : ""; }

std::string capitalized(std::string text) {
    if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') text[0] = char(text[0] - 'a' + 'A');
    return text;
}

const RoomLive* room_live_of(const F1Actions& a) { return a.room_live ? a.room_live() : nullptr; }

void world_counts(Builder& b, const online::OnlineLobby& lobby) {
    if (const auto& counts = lobby.world_counts())
        b.info("Online now: " + std::to_string(counts->players) + (counts->players == 1 ? " player, " : " players, ") +
               std::to_string(counts->instances) + (counts->instances == 1 ? " instance" : " instances"));
}

void lobby_welcome(Builder& b, online::OnlineLobby& lobby) {
    b.info(std::string("Play Digimon World 4 together over the DW4Online server: one online world, where up to four players share an "
                       "instance. Everyone plays an online character that starts from zero and is saved on the server; your own save on ") +
               kThisMachine + " is not used online.",
           InfoTone::normal);
    const std::string wait = busy_lock(lobby);
    const bool registration = lobby.status().registration_open;
    b.action("online.welcome.login", "Log in", [&lobby] { lobby.go(Screen::login); }).locked = wait;
    b.action("online.welcome.register", "Register", [&lobby] { lobby.go(Screen::register_account); }).locked =
        !wait.empty() ? wait : registration ? std::string() : std::string("Registration is closed on this server.");
    b.action("online.welcome.recover", "Forgot the password?", [&lobby] { lobby.go(Screen::recover); }).locked = wait;
    if (!registration) b.info("Registration is closed on this server.");
}

void lobby_login(Builder& b, online::OnlineLobby& lobby, OnlineUiState& s, bool remembers) {
    b.section("Log in");
    if (!lobby.recover_name().empty() && !s.login_name[0]) put_text(s.login_name, lobby.recover_name());
    form_text(b, "online.login.name", "User name", s.login_name, true);
    form_secret(b, "online.login.password", "Password", s.login_password).next_focus = "online.login.submit";
    if (remembers)
        b.toggle("online.login.remember", "Remember me on " + std::string(kThisMachine), s.login_remember, [&s](bool on) { s.login_remember = on; });
    b.action("online.login.submit", "Log in", [&lobby, &s, remembers] {
         lobby.login(s.login_name, s.login_password, remembers && s.login_remember);
         wipe_text(s.login_password);
     }).locked = busy_lock(lobby);
    if (remembers && s.login_remember) b.info(remember_note());
}

void lobby_register(Builder& b, online::OnlineLobby& lobby, OnlineUiState& s, bool remembers) {
    b.section("Register");
    form_text(b, "online.register.name", "User name", s.reg_name, true);
    form_secret(b, "online.register.password", "Password", s.reg_password);
    form_secret(b, "online.register.again", "Password again", s.reg_again);
    form_text(b, "online.register.email", "E-mail (optional)", s.reg_email, true);
    if (remembers)
        b.toggle("online.register.remember", "Remember me on " + std::string(kThisMachine), s.reg_remember, [&s](bool on) { s.reg_remember = on; });
    b.info(menu::kRegisterNote);
    b.action("online.register.submit", "Register", [&lobby, &s, remembers] {
         lobby.register_account(s.reg_name, s.reg_password, s.reg_again, s.reg_email, remembers && s.reg_remember);
         if (lobby.busy()) {
             wipe_text(s.reg_password);
             wipe_text(s.reg_again);
         }
     }).locked = busy_lock(lobby);
}

void lobby_code(Builder& b, online::OnlineLobby& lobby, bool registered) {
    b.section(registered ? "Account created" : "New password set");
    b.info(registered ? "Your account is ready. This is its recovery code:"
                      : "Your password is changed. This is your new recovery code (the old one no longer works):",
           InfoTone::normal);
    b.info(lobby.recovery_code(), InfoTone::ok);
    b.action("online.code.copy", "Copy", [&lobby] { copy_secret(lobby.recovery_code()); });
    b.info("Write it down or keep it somewhere safe. It is the only way back into the account if you forget the password, and it is shown "
           "only now.",
           InfoTone::warn);
    b.action("online.code.saved", "I saved it", [&lobby] {
        // (Not left behind in the clipboard after Copy.)
        if (const char* clip = ImGui::GetClipboardText(); clip && !lobby.recovery_code().empty() && lobby.recovery_code() == clip)
            ImGui::SetClipboardText("");
        lobby.acknowledge_code();
    });
}

void lobby_recover(Builder& b, online::OnlineLobby& lobby, OnlineUiState& s) {
    b.section("Forgot the password");
    b.info("With the recovery code you got at registration you set a new password (and get a new code).");
    form_text(b, "online.recover.name", "User name", s.rec_name, true);
    form_text(b, "online.recover.code", "Recovery code", s.rec_code, true);
    form_secret(b, "online.recover.password", "New password", s.rec_password);
    form_secret(b, "online.recover.again", "Password again", s.rec_again);
    b.action("online.recover.submit", "Set the new password", [&lobby, &s] {
         lobby.recover(s.rec_name, s.rec_code, s.rec_password, s.rec_again);
         if (lobby.busy()) {
             wipe_text(s.rec_password);
             wipe_text(s.rec_again);
             wipe_text(s.rec_code);
         }
     }).locked = busy_lock(lobby);
}

void lobby_account(Builder& b, online::OnlineLobby& lobby) {
    const std::string wait = busy_lock(lobby);
    b.section("Account");
    b.info("User name: " + lobby.account(), InfoTone::normal);
    if (const auto& info = lobby.account_info()) {
        b.info("E-mail: " + (info->email.empty() ? std::string("none") : info->email));
        if (!info->created_at.empty()) b.info("Since: " + info->created_at.substr(0, 10));
    }
    b.info(capitalized(kThisMachine) + ": " + (lobby.remembered() ? "remembers the login" : "forgets the login when the game ends"));
    b.section("Online character");
    const auto& c = lobby.character();
    if (c) {
        if (c->exists) {
            b.info("Character: " + (c->name.empty() ? std::string("(no name)") : c->name) + ", " + c->digimon + ", level " + std::to_string(c->level) +
                       (lobby.shows_boxes() ? ", box " + std::to_string(lobby.chosen_box()) : std::string()),
                   InfoTone::normal);
            b.info("Played: " + online_play_time(c->play_seconds));
            b.info("Story clears: " + online_clears_text(c->clears));
        } else {
            b.info(lobby.no_character_text());
        }
        b.info(std::string("Difficulty: up to ") + online_difficulty_name(lobby.max_difficulty()) + " (chosen at the Game Start)");
    } else {
        b.info("Loading...");
    }
    const std::string offline = lobby.in_world() ? "Go offline to log out." : "";
    b.action("online.account.password", "Change password", [&lobby] { lobby.go(Screen::change_password); }).locked = wait;
    if (lobby.shows_boxes()) {
        b.action("online.account.characters", "Your characters", [&lobby] { lobby.go(Screen::characters); }).locked =
            !wait.empty() ? wait : lobby.in_world() ? std::string("Go offline first.") : std::string();
    } else {
        Row& reset = b.action("online.account.reset", "Reset online character", [&lobby] { lobby.go(Screen::reset_character); });
        reset.destructive = true;
        reset.locked = !wait.empty()            ? wait
                       : lobby.in_world()       ? std::string("Go offline first.")
                       : !(c && c->exists)      ? std::string("There is no online character yet.")
                                                : std::string();
    }
    b.action("online.account.logout", "Log out", [&lobby] { lobby.logout(); }).locked = !wait.empty() ? wait : offline;
    b.action("online.account.logout_all", "Log out everywhere", [&lobby] { lobby.logout_everywhere(); }).locked = !wait.empty() ? wait : offline;
}

void lobby_change_password(Builder& b, online::OnlineLobby& lobby, OnlineUiState& s) {
    b.section("Change password");
    form_secret(b, "online.password.current", "Current password", s.pw_current);
    form_secret(b, "online.password.next", "New password", s.pw_next);
    form_secret(b, "online.password.again", "Password again", s.pw_again).next_focus = "online.password.submit";
    b.info("Your other devices are logged out; this one stays logged in.");
    b.action("online.password.submit", "Change", [&lobby, &s] {
         lobby.change_password(s.pw_current, s.pw_next, s.pw_again);
         if (lobby.busy()) {
             wipe_text(s.pw_current);
             wipe_text(s.pw_next);
             wipe_text(s.pw_again);
         }
     }).locked = busy_lock(lobby);
}

void lobby_reset_character(Builder& b, online::OnlineLobby& lobby, OnlineUiState& s) {
    b.section("Reset online character");
    if (const auto& c = lobby.character(); c && c->exists)
        b.info("Your online character " + (c->name.empty() ? std::string("(no name)") : c->name) + " (" + c->digimon + ", level " +
                   std::to_string(c->level) + ") ends, and so does its online story: your lobby and the instances you host start a new "
                   "story, and only Normal is open again. Your next online game starts a new character at level 1. An instance you host ends.",
               InfoTone::warn);
    b.info("Your local save is not touched. The server keeps the old character for 30 days, so the staff can undo a reset made by mistake.");
    form_secret(b, "online.reset.password", "Password", s.reset_password).next_focus = "online.reset.submit";
    Row& reset = b.action("online.reset.submit", "Reset", [&lobby, &s] {
        lobby.reset_character(s.reset_password);
        if (lobby.busy()) wipe_text(s.reset_password);
    });
    reset.destructive = true;
    reset.locked = busy_lock(lobby);
}

// "Your characters" (release 0.4.0): a row for every box, its choices in the dialog that A opens, and what was erased and can still
// come back. The page opens on the box Play starts.
void lobby_characters(Builder& b, online::OnlineLobby& lobby) {
    namespace chars = online::characters_api;
    State& st = b.st;
    const std::string wait = busy_lock(lobby);
    b.section("Your characters");
    if (!lobby.characters_error().empty()) b.info(lobby.characters_error(), InfoTone::warn);
    if (!lobby.characters()) return;
    const auto& list = *lobby.characters();
    const auto now = chars::unix_now();
    if (list.paused) b.info("The boxes above 1 are closed at the moment. What is in them stays.", InfoTone::warn);
    for (const auto& box : list.boxes) {
        // (An empty box the server does not offer is not shown.)
        if (box.state == chars::BoxState::empty && box.box > list.max_boxes) continue;
        const int n = box.box;
        const std::string number = "Box " + std::to_string(n);
        const std::string closed = "This box is closed at the moment.";
        // The box's question: what can be done now, then Cancel. The focus is on Play, without it on Cancel; Erase is red.
        const auto question = [&](const std::string& title, const std::string& text, const char* play_label) {
            std::vector<std::string> buttons;
            std::vector<std::function<void()>> actions;
            int focus = -1, danger = -1;
            const auto button = [&](const char* label, std::function<void()> run) {
                buttons.push_back(label);
                actions.push_back(std::move(run));
                return int(buttons.size()) - 1;
            };
            for (const auto action : chars::box_actions(box)) {
                switch (action) {
                case chars::BoxAction::play: focus = button(play_label, [&lobby, n] { lobby.play_box(n); }); break;
                case chars::BoxAction::history: button("History", [&lobby, n] { online::open_website(online::WebPage::character, lobby.account(), n); }); break;
                case chars::BoxAction::give_back: button("Give back", [&lobby, n] { lobby.give_back(n); }); break;
                case chars::BoxAction::erase: danger = button("Erase", [&lobby, n] { lobby.open_erase(n); }); break;
                }
            }
            const int cancel = button("Cancel", {});
            return confirm(title, box.locked ? text + "\n" + closed : text, std::move(buttons), std::move(actions), focus < 0 ? cancel : focus, danger);
        };
        Row& r = b.add(RowKind::entry, "online.box." + std::to_string(n), number);
        r.locked = wait;
        // (The level below the name: on the handheld's lower screen the row would break in the middle of it.)
        r.extra.push_back({InfoTone::dim, (box.state == chars::BoxState::living ? "Lv " + std::to_string(chars::shown_level(box)) + "   " : std::string()) +
                                              chars::detail_text(box, now)});
        switch (box.state) {
        case chars::BoxState::empty:
            if (r.locked.empty() && box.locked) r.locked = closed;
            r.ok_hint = "New character";
            r.run = [&lobby, n] { lobby.play_box(n); };
            break;
        case chars::BoxState::taken:
            r.label += "   New character";
            r.ok_hint = box.locked ? "Give back" : "Start, Give back";
            r.confirm = question(number + ": not started yet",
                                 box.locked ? "You can start this character later, or give the box back." : "Start your new character, or give the box back.", "Start");
            break;
        case chars::BoxState::living:
            r.label += "   " + chars::form_text(box);
            r.ok_hint = box.locked ? "History, Erase" : "Play, History, Erase";
            r.confirm = question(chars::short_text(box), chars::detail_text(box, now) + "\nHistory opens the website.", "Play");
            break;
        }
        if (box.locked && box.state != chars::BoxState::empty) {
            r.right = "Closed";
            r.right_tone = InfoTone::warn;
        } else if (n == lobby.chosen_box() && box.state != chars::BoxState::empty) {
            r.right = "Chosen";
            r.right_tone = InfoTone::ok;
        }
        if (box.preset != chars::Preset::normal) {
            r.right = std::string(chars::badge(box.preset)) + (r.right.empty() ? "" : "   " + r.right);
            r.right_tone = InfoTone::violet;
        }
    }
    if (!list.ended.empty()) b.section("Erased");
    for (const auto& ended : list.ended) {
        const auto number = ended.character;
        Row& r = b.action("online.ended." + std::to_string(number), "Bring back " + chars::short_text(ended), [&lobby, number] { lobby.open_bring_back(number); });
        r.extra.push_back({InfoTone::dim, "Box " + std::to_string(ended.box) + ", until " + chars::date_text(ended.until)});
        r.locked = !wait.empty() ? wait : lobby.bring_back_lock(ended);
    }
    b.info(chars::kPageNote);
    if (!online::website_note().empty()) b.info(online::website_note());
    if (st.online_screen != int(Screen::characters)) {
        st.nav.request_focus("online", "online.box." + std::to_string(lobby.chosen_box()), true);
        st.reveal = true;
        st.online_focus_set = true;
    }
}

void lobby_erase(Builder& b, online::OnlineLobby& lobby, OnlineUiState& s) {
    namespace chars = online::characters_api;
    State& st = b.st;
    const std::string wait = busy_lock(lobby);
    const auto& box = lobby.to_erase();
    b.section(chars::erase_title(box));
    b.info(chars::erase_text(box), InfoTone::warn);
    form_secret(b, "online.erase.password", "Password", s.erase_password).next_focus = "online.erase.name";
    form_text(b, "online.erase.name", chars::erase_field(box), s.erase_name, true).next_focus = "online.erase.keep";
    b.action("online.erase.keep", "Keep it", [&lobby] { lobby.back(); }).locked = wait;
    Row& erase = b.action("online.erase.submit", "Erase", [&lobby, &s] {
        lobby.erase_character(s.erase_password, s.erase_name);
        if (lobby.busy()) wipe_text(s.erase_password);
    });
    erase.destructive = true;
    erase.locked = wait;
    if (st.online_screen != int(Screen::erase_character)) {
        st.nav.request_focus("online", "online.erase.keep", true);
        st.reveal = true;
        st.online_focus_set = true;
    }
}

void lobby_bring_back(Builder& b, online::OnlineLobby& lobby, OnlineUiState& s) {
    namespace chars = online::characters_api;
    const auto& ended = lobby.to_bring_back();
    b.section(chars::bring_back_title(ended));
    b.info(chars::bring_back_text(ended));
    form_secret(b, "online.bring_back.password", "Password", s.bring_back_password).next_focus = "online.bring_back.submit";
    b.action("online.bring_back.submit", "Bring back", [&lobby, &s] {
         lobby.bring_back(s.bring_back_password);
         if (lobby.busy()) wipe_text(s.bring_back_password);
     }).locked = busy_lock(lobby);
}

void lobby_home(Builder& b, online::OnlineLobby& lobby) {
    const std::string wait = busy_lock(lobby);
    b.info("Logged in as " + lobby.account(), InfoTone::normal);
    b.section("Online");
    std::string play_lock = wait;
    if (!lobby.can_play())
        play_lock = !lobby.refusal().empty() ? lobby.refusal() : lobby.gate() != Gate::open ? lobby.gate_text() : std::string("Log in first.");
    Row& play = b.action("online.home.play", lobby.play_label(), [&lobby] { lobby.play(); });
    play.locked = play_lock;
    play.ok_hint = "Play";
    if (lobby.shows_boxes()) {
        Row& all = b.action("online.home.characters", "Your characters", [&lobby] { lobby.go(Screen::characters); });
        all.locked = wait;
        all.desc = "Play another one, start a new one, erase one or bring one back.";
    } else if (const auto why = lobby.characters_missing(); !why.empty()) {
        b.info(why, InfoTone::warn);
    }
    b.action("online.home.settings", "Settings", [&lobby] { lobby.go(Screen::settings); }).locked = wait;
    b.action("online.home.account", "Account", [&lobby] { lobby.go(Screen::account); }).locked = wait;
    b.action("online.home.logout", "Log out", [&lobby] { lobby.logout(); }).locked = wait;
    if (lobby.test_account()) {
        b.info("Test account. All difficulties are open. Play solo or host an admin. Use /help in chat for test commands.");
        b.info("Your runs stay off leaderboards. Trading and public profiles are disabled.");
        return;
    }
    b.action("online.home.friends", lobby.friends_label(), [&lobby] { lobby.go(Screen::friends); }).locked = wait;
    b.action("online.home.quests", "Daily and weekly quests", [&lobby] { lobby.go(Screen::quests); }).locked = wait;
    b.action("online.home.look", "Choose a look", [&lobby] { lobby.go(Screen::appearance); }).desc =
        "Customize your character and profile. Available to boosters, moderators and administrators.";
    b.action("online.home.trade", "Player trade", [&lobby] { online::open_website(online::WebPage::trade, lobby.account()); }).desc =
        "Open the trading page. Leave the world before exchanging items or Bits.";
    // (0.2.6 W9: the website's pages in the system browser.)
    b.action("online.home.profile", "Open my profile", [&lobby] { online::open_website(online::WebPage::profile, lobby.account()); }).desc =
        "Your profile page on the server's website, in the browser.";
    b.action("online.home.leaderboards", "Leaderboards", [&lobby] { online::open_website(online::WebPage::leaderboards, lobby.account()); })
        .desc = "The server's leaderboards, in the browser.";
    if (!online::website_note().empty()) b.info(online::website_note());
    world_counts(b, lobby);
    b.info("Play takes you to your own lobby with your online character and your own story. Leaving home for a field puts you into an "
           "instance of that area: a running one you may join, or a new one you host.");
}

void lobby_quests(Builder& b, online::OnlineLobby& lobby) {
    b.action("quests.refresh", "Refresh quests", [&lobby] { lobby.refresh_quests(); }).locked =
        lobby.can_refresh_quests() ? "" : "Wait a moment before refreshing.";
    if (!lobby.quest_error().empty()) b.info(lobby.quest_error(), InfoTone::warn);
    else if (!lobby.quests()) b.info("Loading quests...");
    else {
        const auto& board = *lobby.quests();
        int index = 0;
        for (const bool weekly : {false, true}) {
            b.section(weekly ? "Weekly quests" : "Daily quests");
            b.info("Resets " + (weekly ? board.weekly_reset : board.daily_reset));
            for (const auto& q : board.quests) {
                if (q.weekly != weekly) continue;
                auto& row = b.add(RowKind::entry, "quests." + std::to_string(++index), q.title);
                row.progress = float(q.progress) / float(q.goal);
                row.right = std::to_string(q.progress) + " / " + std::to_string(q.goal);
                if (q.paid) row.right_tone = InfoTone::ok;
                row.extra.push_back({q.paid ? InfoTone::ok : InfoTone::dim, q.reward_text()});
                row.desc = "Progress updates with online stats. Rewards arrive automatically.";
            }
        }
        b.info("Online stats update about once a minute. Rewards arrive automatically.");
    }
}

void lobby_friends(Builder& b, online::OnlineLobby& lobby, OnlineUiState& s) {
    using online::api::FriendAction;
    const auto wait = lobby.friends_busy() ? "Updating friends..." : busy_lock(lobby);
    b.section(lobby.friends_label());
    b.action("friends.mail", lobby.mail_preview().empty() ? "Preview private mail" : "Hide private mail",
             [&lobby] { lobby.toggle_mail(); }).desc = "Show up to eight incoming messages without marking them read.";
    b.action("friends.mail.web", "Mail on website", [&lobby] { online::open_website(online::WebPage::mail, lobby.account()); })
        .desc = "Write to a friend, review a trade or check deliveries.";
    for (const auto& line : lobby.mail_preview()) b.info(line);
    b.action("friends.refresh", "Refresh", [&lobby] { lobby.refresh_friends(); }).locked =
        lobby.can_refresh_friends() ? "" : "Wait a moment before refreshing.";
    if (!lobby.friends_error().empty()) b.info(lobby.friends_error(), InfoTone::warn);
    form_text(b, "friends.name", "User name", s.friend_name, true).next_focus = "friends.send";
    Row& add = b.action("friends.send", "Send friend request", [&lobby, &s] {
        if (lobby.friend_action(FriendAction::send, s.friend_name)) wipe_text(s.friend_name);
    });
    add.locked = wait;
    add.desc = "Enter the player's exact account name.";
    if (!lobby.friends()) {
        if (lobby.friends_error().empty()) b.info("Updating friends...");
        return;
    }
    const auto& list = *lobby.friends();
    // The confirmation may outlive this GET. Capture the name rather
    // than a row index or a pointer to a previous list.
    if (!list.incoming.empty()) b.section("Received requests");
    for (const auto& name : list.incoming) {
        Row& r = b.add(RowKind::entry, "friends.in." + name, name);
        r.locked = wait;
        r.right = "Answer";
        r.confirm = confirm("Friend request", "Become friends with " + name + "?", {"Accept", "Decline", "Cancel"},
                            {[&lobby, name] { lobby.friend_action(FriendAction::accept, name); },
                             [&lobby, name] { lobby.friend_action(FriendAction::decline, name); }, {}}, 2);
    }
    if (!list.outgoing.empty()) b.section("Sent requests");
    for (const auto& name : list.outgoing) {
        Row& r = b.add(RowKind::entry, "friends.out." + name, name);
        r.locked = wait;
        r.right = "Withdraw";
        r.confirm = confirm("Cancel request?", "Withdraw your friend request to " + name + "?", {"Withdraw", "Keep"},
                            {[&lobby, name] { lobby.friend_action(FriendAction::cancel, name); }, {}}, 1, 0);
    }
    b.section("Your friends");
    if (list.players.empty()) b.info("No friends yet. Enter a player's exact account name above.");
    for (const auto& player : list.players) {
        const auto& name = player.name;
        Row& r = b.add(RowKind::entry, "friends.player." + name, name);
        r.locked = wait;
        r.right = player.online ? "Online" : player.status;
        if (player.online) r.right_tone = InfoTone::ok;
        if (player.online && player.status != "Online") r.extra.push_back({InfoTone::normal, player.status});
        const auto remove = [&lobby, name] { lobby.friend_action(FriendAction::remove, name); };
        const auto lock = friend_invite_lock(s.party, player);
        if (lock.empty()) {
            r.ok_hint = "Invite, Remove";
            r.confirm = confirm(name, "Invite " + name + " to your party or remove them from your friends?", {"Invite", "Remove friend", "Cancel"},
                                {[&s, name] { s.party_ask.invite_name = name; }, remove, {}}, 2, 1);
        } else {
            if (s.party.active) r.desc = lock;
            r.ok_hint = "Remove";
            r.confirm = confirm("Remove friend?", "Remove " + name + " from your friends?", {"Remove", "Cancel"}, {remove, {}}, 1, 0);
        }
    }
}

void lobby_settings(Builder& b, online::OnlineLobby& lobby, OnlineUiState& s) {
    const std::string wait = busy_lock(lobby);
    b.section("Online settings");
    if (!s.settings_filled) {
        if (const auto& prefs = lobby.prefs()) {
            s.set_visibility = online::api::visibility_index(prefs->default_visibility);
            s.set_camera = prefs->settings.camera_mode;
            s.set_light = prefs->settings.light_mode;
            s.settings_filled = true;
        } else {
            b.info("Loading...");
        }
    }
    b.choice("online.settings.visibility", "Default visibility", {online_visibility_name(0), online_visibility_name(1), online_visibility_name(2)},
             std::clamp(s.set_visibility, 0, 2), [&s](int i) { s.set_visibility = i; });
    b.choice("online.settings.camera", "Camera", {camera_mode_name(0), camera_mode_name(1)}, std::clamp(s.set_camera, 0, 1),
             [&s](int i) { s.set_camera = i; });
    b.choice("online.settings.light", "Light", {light_mode_name(0), light_mode_name(1)}, std::clamp(s.set_light, 0, 1), [&s](int i) { s.set_light = i; });
    b.info(kOnlineRandomizerNote);
    b.info("Your settings count at home and in every instance you host; as a guest you play with the host's. The difficulty is your "
           "character's: you choose it at the Game Start. Online there are no cheats and no rebalancing, and every "
           "stage loads fast.");
    b.action("online.settings.save", "Save", [&lobby, &s] {
         online::api::OnlinePrefs prefs;
         prefs.default_visibility = online::api::visibility_key(s.set_visibility);
         prefs.settings.camera_mode = s.set_camera;
         prefs.settings.light_mode = s.set_light;
         lobby.save_settings(prefs);
         s.settings_filled = false;
     }).locked = !wait.empty() ? wait : !s.settings_filled ? std::string("Wait for the settings to load.") : std::string();
}

void lobby_confirm(Builder& b, online::OnlineLobby& lobby) {
    const std::string wait = busy_lock(lobby);
    b.section("Start online?");
    b.info("The game you are playing now ends: progress since your last save is lost.", InfoTone::warn);
    b.info("Online progress saves automatically during play, when you change areas and when you go offline. "
           "Your local save stays as it is.");
    b.action("online.confirm.start", "Start online", [&lobby] { lobby.confirm_start(); }).locked = wait;
    b.action("online.confirm.cancel", "Cancel", [&lobby] { lobby.cancel_start(); }).locked = wait;
}

void lobby_starting(Builder& b, online::OnlineLobby& lobby) {
    b.section("Starting");
    if (!lobby.busy()) b.info("Starting the online game...");
    b.action("online.starting.back", "Back", [&lobby] { lobby.back(); }).locked = busy_lock(lobby);
}

// The playing screen: the PC's Instance page (19.5.4) with round I1b's go
// along box (19.30.6) first and the members' player cards, then the own
// character, *Play* and *Go offline*. The host's one-shot focus requests
// (OnlineUiState focus_go / focus_below_go / focus_visibility, set when F1
// opens on Online) put the console's focus where the PC puts its cursor.
void lobby_playing(Builder& b, online::OnlineLobby& lobby, OnlineUiState& s, const RoomLive* live) {
    State& st = b.st;
    const std::string wait = busy_lock(lobby);
    std::string focus;
    // Release 0.2.6 (the chat design 6): the party invite first: A accepts,
    // B declines; either closes the menu.
    if (live && live->active && live->party_invite != 0) {
        b.section("Party invite");
        const std::uint32_t invite = live->party_invite;
        Row& r = b.add(RowKind::entry, "online.party_invite", live->party_invite_text);
        r.right = "Accept";
        r.right_tone = InfoTone::ok;
        r.ok_hint = "Accept";
        r.run = [&s, invite] {
            s.party_answer = 1;
            s.party_answer_id = invite;
            s.close_requested = true;
        };
        r.on_back = [&s, invite] {
            s.party_answer = 2;
            s.party_answer_id = invite;
            s.close_requested = true;
        };
        r.back_hint = "Decline";
        if (s.focus_party) focus = "online.party_invite";
    }
    s.focus_party = false;
    // Protocol 58: the way to a party member, where the line's "{MENU} cancel" leads.
    if (live && live->active && !live->follow_line.empty()) {
        b.section("Party");
        Row& r = b.add(RowKind::entry, "online.follow", live->follow_line);
        if (live->follow_cancellable) {
            r.right = "Cancel";
            r.ok_hint = "Cancel";
            r.run = [&s] { s.party_ask.join_cancel = true; };
        } else {
            r.locked = "You're on the way: nothing to cancel now.";
        }
    }
    if (live && live->active && !live->go_rows.empty()) {
        b.section("Go along");
        std::string first;
        bool named = false;
        for (const auto& row : live->go_rows) {
            const std::string id = "online.go." + std::to_string(row.id);
            if (first.empty()) first = id;
            if (s.focus_go && s.focus_go_id != 0 && row.id == s.focus_go_id) named = true;
            Row& r = b.add(RowKind::entry, id, row.own && !live->go_line.empty() ? live->go_line : row.text);
            const std::uint16_t offer = row.id;
            if (row.closing) {
                r.locked = "This offer has closed.";
            } else if (row.own) {
                // (The own waiting request: A withdraws it; stamped or going: nothing to cancel.)
                if (row.cancellable) {
                    r.right = "Cancel";
                    r.ok_hint = "Cancel";
                    r.run = [&s] { s.go_cancel_requested = true; };
                } else {
                    r.locked = "Your request is on its way: nothing to cancel now.";
                }
            } else if (!row.grey.empty()) {
                r.right = row.grey;
                r.locked = "You can't go along now " + row.grey + ".";
            } else {
                r.right = "Go along";
                r.right_tone = InfoTone::ok;
                r.ok_hint = "Go along";
                r.run = [&s, offer] { s.go_requested = offer; };
            }
            // (B in the box: no more notices for this offer, and the menu closes, as on the PC.)
            r.on_back = [&s, offer] {
                s.go_closed = offer;
                s.close_requested = true;
            };
            r.back_hint = "Close";
        }
        if (s.focus_go) focus = named ? "online.go." + std::to_string(s.focus_go_id) : first;
    }
    s.focus_go = false;
    b.section("Instance");
    std::string below; // (the first row below the boxes: a reflexive A there does nothing)
    if (!live || !live->active) {
        b.info("Entering the server...");
    } else if (live->wid == 0) {
        // (A row without an action, as the Host row in an instance: the
        // cursor's place below the boxes at home too, 0.2.6's invite notice.)
        Row& home = b.add(RowKind::entry, "online.instance.home", "You're at home");
        home.desc = "Your own lobby, your own story.";
        below = home.id;
        b.info("Leave your lobby for a field to join a running instance of that area, or to start one you host.");
    } else {
        Row& host = b.add(RowKind::entry, "online.instance.host", "Host");
        host.right = live->is_host ? std::string("you") : live->host_name;
        host.right_tone = live->is_host ? InfoTone::ok : InfoTone::normal;
        below = "online.instance.host";
        if (!live->run_line.empty()) b.info(live->run_line);
        const int vis = std::clamp(live->visibility, 0, 2);
        if (live->is_host) {
            b.choice("online.instance.visibility", "Visibility", {online_visibility_name(0), online_visibility_name(1), online_visibility_name(2)}, vis,
                     [&s](int i) { s.visibility_requested = i; })
                .locked = wait;
            // (F1 opened from the status window's "{MENU} change": the visibility focused.)
            if (s.focus_visibility && focus.empty()) focus = "online.instance.visibility";
        } else {
            Row& v = b.add(RowKind::entry, "online.instance.visibility", "Visibility");
            v.right = online_visibility_name(vis);
        }
        s.focus_visibility = false;
        for (const auto& m : live->members) {
            const bool you = m.member == live->member;
            const std::string tags = you && m.owner ? " (you, host)" : you ? " (you)" : m.owner ? " (host)" : "";
            Row& r = b.add(RowKind::entry, "online.member." + std::to_string(m.member), m.name + tags);
            r.name_style = m.style;
            r.chat_text = online::look::marked(m.style, m.name, tags);
            r.desc = area_line(m.stage) + (m.level > 0 ? "   Lv " + std::to_string(m.level) : std::string());
            r.right = !m.connected ? "reconnecting" : m.lagging ? "lagging" : "online";
            r.right_tone = !m.connected || m.lagging ? InfoTone::warn : InfoTone::ok;
            if (!you) {
                // (A on another member's row: its player card, round I1b.)
                const std::string page = "card." + std::to_string(m.member);
                r.ok_hint = "Player card";
                r.run = [&st, page] {
                    st.nav.open_page(page);
                    st.buttons.latch();
                    menu_log("menu: page " + st.nav.path());
                };
            }
        }
        Row& leave = b.action("online.instance.leave", "Leave instance", {});
        leave.locked = wait;
        if (live->is_host) {
            leave.destructive = true;
            leave.confirm = confirm("End the instance for everyone?", "Your guests return to their lobbies.", {"End it", "Cancel"},
                                    {[&s] { s.leave_instance_requested = true; }, {}}, 1, 0);
        } else {
            leave.confirm = confirm("Leave " + live->host_name + "'s instance?", "You return to your lobby.", {"Leave", "Cancel"},
                                    {[&s] { s.leave_instance_requested = true; }, {}}, 1);
        }
    }
    b.section("You");
    if (live && live->active) {
        if (live->in_game) {
            if (!live->character.empty()) b.info(live->character);
            if (!live->story.empty()) b.info(live->story);
        } else if (const auto& c = lobby.character(); c && c->exists) {
            b.info("You play " + (c->name.empty() ? std::string("your online character") : c->name) + " (" + c->digimon + ", level " +
                   std::to_string(c->level) + (lobby.shows_boxes() ? ", box " + std::to_string(lobby.chosen_box()) : std::string()) + "): Play loads it into your lobby. A character made with Create Digimon is not saved online.");
        } else {
            b.info(std::string("Your online character starts new: Play takes you to Create Digimon (your save on ") + kThisMachine + " is not used).");
        }
    }
    if (live && live->active && (live->own_style & online::look::extras)) {
        b.action("online.look", "Look: " + online::look::label(live->own_style),
                 [&lobby] { lobby.go(Screen::appearance); }).desc = "Change your character and profile look.";
    }
    world_counts(b, lobby);
    if (live && live->leave_prompt) {
        // (B + X + START held in the game: the host's question, answered here too.)
        b.info("Go offline? (you held B + X + START)", InfoTone::warn);
        b.action("online.leave_prompt.offline", "Go offline", [&lobby] { lobby.request_leave(); }).locked = wait;
        b.action("online.leave_prompt.stay", "Stay", [&s] { s.stay_requested = true; });
        if (!st.online_leave_prompt && focus.empty()) focus = "online.leave_prompt.offline";
    } else {
        if (live && live->active) b.action("online.play", "Play", [&s] { s.close_requested = true; }).desc = "Back to the game.";
        Row& off = b.action("online.go_offline", "Go offline", {});
        off.locked = wait;
        off.confirm = confirm("Go offline?", "The online game ends and you return to the title; your online character is saved first.", {"Go offline", "Stay"},
                              {[&lobby] { lobby.request_leave(); }, {}}, 1);
    }
    if (lobby.logged_in() && !lobby.test_account() && !(live && live->leave_prompt))
        b.action("online.friends", lobby.friends_label(), [&lobby] { lobby.go(Screen::friends); }).locked = wait;
    if (lobby.logged_in() && !lobby.test_account() && !(live && live->leave_prompt))
        b.action("online.quests", "Daily and weekly quests", [&lobby] { lobby.go(Screen::quests); }).locked = wait;
    st.online_leave_prompt = live && live->leave_prompt;
    if (!focus.empty()) {
        st.nav.request_focus("online", focus, true);
        st.reveal = true;
        st.online_focus_set = true;
    } else if (s.focus_below_go && !below.empty()) {
        st.nav.request_focus("online", below, true);
        st.reveal = true;
        st.online_focus_set = true;
    }
    s.focus_below_go = false;
}

void lobby_footer(Builder& b, const online::OnlineLobby& lobby) {
    if (lobby.busy()) {
        Row& p = b.add(RowKind::progress, "online.busy", lobby.busy_text().empty() ? std::string("Working...") : lobby.busy_text());
        p.progress = -1;
    }
    if (!lobby.error().empty()) b.info(lobby.error(), InfoTone::error);
    if (!lobby.info().empty()) b.info(lobby.info(), InfoTone::ok);
}

void online_lobby_page(Builder& b, online::OnlineLobby& lobby, OnlineUiState& s, const RoomLive* live) {
    State& st = b.st;
    if (!lobby.opened()) lobby.open();
    // (A build that cannot keep a login protected keeps none: online/token_store.hpp,
    // DPAPI on Windows, the Android Keystore on Android.)
    const bool remembers = online::tokens_remembered();
    const std::size_t first_row = b.page.rows.size();
    st.online_focus_set = false;
    // The banner (online_ui.cpp banner()): a device that cannot play online at
    // all says so first, and only that; elsewhere the gate, a newer version,
    // the machine's refusal once logged in.
    const Gate gate = lobby.gate();
    if (online_refusal_first() && !lobby.refusal().empty()) {
        b.info(lobby.refusal(), InfoTone::warn);
        if (!lobby.in_world()) {
            b.info("Offline play is not affected.");
            return;
        }
    } else {
        if (gate != Gate::open && gate != Gate::unknown) {
            b.info(lobby.gate_text(), gate == Gate::checking ? InfoTone::dim : InfoTone::warn);
            if (gate == Gate::unreachable || gate == Gate::maintenance) b.action("online.retry", "Try again", [&lobby] { lobby.open(); }).locked = busy_lock(lobby);
        }
        if (gate == Gate::open && lobby.newer_version()) b.info("A newer version of the game is available. This one still works with the server.", InfoTone::ok);
        if (!lobby.refusal().empty() && lobby.logged_in()) b.info(lobby.refusal(), InfoTone::warn); // (it names the machine itself)
    }
    if (!lobby.in_world() && gate != Gate::open) {
        if (gate == Gate::unknown) b.info("Connecting to the server...");
        else if (gate == Gate::outdated)
            b.info("Install the newest version of DW4_PC to play online (your saves and settings stay). Offline play is not affected.");
        else if (gate == Gate::not_set_up) b.info("Offline play and local co-op are not affected.");
        else if (gate == Gate::unreachable || gate == Gate::maintenance) b.info("Online play needs the DW4Online server. Offline play is not affected.");
        return;
    }
    // (The playing screen also while the server cannot be reached: the session runs on.)
    const Screen screen = lobby.in_world() && !lobby.logged_in() ? Screen::playing : lobby.screen();
    switch (screen) {
    case Screen::welcome: lobby_welcome(b, lobby); break;
    case Screen::login: lobby_login(b, lobby, s, remembers); break;
    case Screen::register_account: lobby_register(b, lobby, s, remembers); break;
    case Screen::registered: lobby_code(b, lobby, true); break;
    case Screen::recover: lobby_recover(b, lobby, s); break;
    case Screen::recovered: lobby_code(b, lobby, false); break;
    case Screen::account: lobby_account(b, lobby); break;
    case Screen::change_password: lobby_change_password(b, lobby, s); break;
    case Screen::reset_character: lobby_reset_character(b, lobby, s); break;
    case Screen::characters: lobby_characters(b, lobby); break;
    case Screen::new_mode:
    case Screen::create_character: {
        const bool confirming = screen == Screen::create_character;
        b.section("New character in box " + std::to_string(lobby.creation_box()));
        if (confirming) {
            const auto& mode = lobby.creation_mode();
            b.info(mode.label);
            b.info(mode.description);
            if (mode.preset != online::characters_api::Preset::normal) {
                const bool custom = mode.preset == online::characters_api::Preset::custom;
                Row& seed = b.add(custom ? RowKind::text : RowKind::number, "online.create.seed", custom ? "Seed or code" : "Seed");
                seed.text = !custom && lobby.creation_seed.empty() ? "0" : lobby.creation_seed;
                seed.desc = "0 draws a random seed. Enter 1 to 2147483647 for a fixed seed.";
                seed.min = 0;
                seed.max = 2147483647.0;
                seed.max_length = custom ? 13 : 10;
                seed.commit = [&lobby](const std::string& value) { lobby.creation_seed = value; };
                if (custom) {
                    seed.desc = "0 draws a random seed. Enter a seed or shared code like 3-12345.";
                    unsigned mask = 1;
                    for (const auto* label : online::characters_api::kCustomLabels) {
                        b.toggle("online.create.custom." + std::to_string(mask), label, (lobby.creation_flags() & mask) != 0,
                                 [&lobby, mask](bool on) { lobby.set_creation_flag(mask, on); });
                        mask <<= 1;
                    }
                }
                if (lobby.selected_seed() < 0) b.info("Invalid seed or code.", InfoTone::warn);
                else if (lobby.selected_seed() > 0) b.info("Share code: " + lobby.creation_code());
            }
            b.info("This cannot be changed later.", InfoTone::warn);
            b.action("online.create.back", "Back", [&lobby] { lobby.back(); });
            auto& submit = b.action("online.create.submit", "Create", [&lobby] { lobby.create_character(); });
            if (lobby.selected_seed() < 0) submit.locked = "Enter a valid seed or code.";
        } else {
            for (const auto& mode : online::characters_api::kModes) {
                Row& r = b.action(std::string("online.mode.") + mode.kind, mode.label, [&lobby, p = mode.preset] { lobby.choose_mode(p); });
                r.extra.push_back({InfoTone::dim, mode.description});
            }
            b.action("online.mode.back", "Back", [&lobby] { lobby.back(); });
        }
        if (b.st.online_screen != int(screen)) {
            b.st.nav.request_focus("online", confirming ? "online.create.back" : "online.mode.normal", true);
            b.st.reveal = true;
            b.st.online_focus_set = true;
        }
        break;
    }
    case Screen::erase_character: lobby_erase(b, lobby, s); break;
    case Screen::bring_back: lobby_bring_back(b, lobby, s); break;
    case Screen::home: lobby_home(b, lobby); break;
    case Screen::settings: lobby_settings(b, lobby, s); break;
    case Screen::appearance: {
        b.section("Choose a look");
        b.action("look.back", "Back", [&lobby] { lobby.back(); }).locked = busy_lock(lobby);
        if (const auto& editor = lobby.appearance()) {
            for (std::size_t i = 0; i < online::look::groups.size(); ++i) {
                const auto& group = online::look::groups[i];
                std::vector<std::string> labels;
                std::vector<int> ids;
                int selected = 0;
                for (int id = 0; id < int(group.names.size()); ++id) {
                    if (!group.allows(id, editor->staff)) continue;
                    if (id == editor->picks[i]) selected = int(labels.size());
                    labels.emplace_back(group.names[std::size_t(id)]);
                    ids.push_back(id);
                }
                b.choice("look.pick." + std::to_string(i), group.title, labels, selected,
                         [&lobby, i, ids](int k) { lobby.choose_look(i, ids.at(std::size_t(k))); }).locked = busy_lock(lobby);
            }
            if (editor->picks[0] == 0) b.info("Choose a symbol to show name and ground effects.");
            b.action("look.save", "Save look", [&lobby] { lobby.save_look(); }).locked = busy_lock(lobby);
        }
        b.action("look.web", "Look on website", [&lobby] { online::open_website(online::WebPage::look, lobby.account()); });
        break;
    }
    case Screen::quests: lobby_quests(b, lobby); break;
    case Screen::friends:
        lobby_footer(b, lobby);
        lobby_friends(b, lobby, s);
        break;
    case Screen::confirm: lobby_confirm(b, lobby); break;
    case Screen::starting: lobby_starting(b, lobby); break;
    case Screen::playing: lobby_playing(b, lobby, s, live); break;
    }
    if (screen != Screen::friends) lobby_footer(b, lobby);
    // B goes back a screen (draw_title_online's rule; not while a request
    // runs; the recovery code waits for "I saved it"; the first screen's B is
    // the sidebar's, as on every root page).
    std::function<void()> back;
    if (screen == Screen::confirm) {
        back = [&lobby] {
            if (!lobby.busy()) lobby.cancel_start();
        };
    } else if (screen == Screen::settings) {
        back = [&lobby, &s] {
            if (lobby.busy()) return;
            s.settings_filled = false;
            lobby.back();
        };
    } else if (screen != Screen::registered && screen != Screen::recovered && screen != Screen::playing && lobby.can_back()) {
        back = [&lobby] {
            if (!lobby.busy()) lobby.back();
        };
    }
    if (back)
        for (std::size_t i = first_row; i < b.page.rows.size(); ++i) {
            Row& r = b.page.rows[i];
            if (r.on_back) continue;
            r.on_back = back;
            r.back_hint = "Back";
        }
    // A new screen: the focus on its first row, as the PC's screens put the
    // controller's cursor there.
    // (Not over a row the screen asked for itself: the go-along box's focus
    // rules, the status line's visibility. Never on 0.2.6's party invite,
    // where A accepts: the playing screen's first build may bring one.)
    if (st.online_screen != int(screen)) {
        if (st.online_screen == int(Screen::friends)) wipe_text(s.friend_name);
        wipe_character_forms(s);
        st.online_screen = int(screen);
        for (std::size_t i = first_row; i < b.page.rows.size() && !st.online_focus_set; ++i)
            if (b.page.rows[i].nav().focusable && b.page.rows[i].id != "online.party_invite" && b.page.rows[i].id != "online.follow") {
                st.nav.focus_id = b.page.rows[i].id;
                st.nav.focus = -1;
                st.reveal = true;
                break;
            }
    }
}

// The player card (round I1b, 19.5.2 / 19.5.4 / 19.16) of an instance
// member: *Report* with the fixed list of reasons (no free text, its own
// sub-page) and, for the host and staff playing in the instance, *Remove*
// with its question (19.5.6). What is chosen goes into OnlineUiState as on
// the PC (game_main sends INSTANCE_OP remove / REPORT; the relay's answers
// come as toasts); the card closes and the focus goes back to the member's
// row. The page goes when the member leaves the instance.
// P2 (the chat design 6): a card's *Invite to party*, greyed with the reason
// when the relay would refuse (as far as this machine knows).
void party_invite_row(Builder& b, OnlineUiState& ui, const std::string& id, std::uint32_t member, const std::string& name,
                      std::function<void()> after) {
    if (!ui.party.active) return;
    OnlineUiState* u = &ui;
    Row& r = b.action(id, "Invite to party", [u, member, after = std::move(after)] {
        u->party_ask.invite_member = member;
        after();
    });
    r.desc = "Up to four play together; " + name + " answers the invite.";
    if (const std::string* why = ui.party.grey_of(member)) r.locked = *why;
}

// The same pending question on Online and Party, including /tp without a party.
// Only its two answers are active. Left / Right selects, A chooses, B goes back.
void online_rules(Builder& b, OnlineUiState& ui) {
    State& st = b.st;
    const auto& f = ui.party;
    b.page.title = "Randomizer";
    const auto first = f.follow_text.find('\n');
    b.info(f.follow_text.substr(0, first), InfoTone::violet);
    if (first != std::string::npos) b.info(f.follow_text.substr(first + 1), InfoTone::normal);
    Row& r = b.add(RowKind::cells, "online.rules", "Answer");
    const bool ready = f.can_answer();
    const bool opened = ui.rules_focus_at != f.follow_shown_at || st.nav.focus_id != r.id;
    if (opened || !ready) {
        ui.rules_focus_at = f.follow_shown_at;
        st.nav.focus_id = r.id;
        st.nav.focus = -1;
        st.nav.cells.erase(r.id); // no remembered Join
        st.nav.scroll = 0;
        st.buttons.latch();
    }
    // The tap resolves on release. A finger down before the question or
    // during the guard must never activate the cell under it afterwards.
    for (auto& t : st.touch)
        if (t.has_press && t.active && t.pressed.kind == Hit::cell_button &&
            (opened || t.active->started() < f.follow_shown_at + PartyFacts::kRulesGuard))
            t.active->take_long();
    const auto reply = [&st, &ui](bool yes) {
        ui.party_ask.answer_follow(ui.party, yes);
        st.buttons.latch();
    };
    Cell back, join;
    back.label = "Back";
    join.label = "Join";
    if (!ready) back.locked = join.locked = "Read the rules before joining.";
    back.run = [reply] { reply(false); };
    join.run = [reply] { reply(true); };
    r.cells = {back, join};
    r.on_back = back.run;
    r.back_hint = "Back";
}

// P2: F1 > Online > Party while a world session runs: the open invite (A
// accepts, B declines), the members (the leader marked, where they are,
// level and HP; the leader's A on another member: Promote and Remove), the
// invites sent that are open, Invite by name and Leave party.
void online_party(Builder& b) {
    State& st = b.st;
    OnlineUiState* ui = b.a.online_ui;
    if (!ui || !ui->party.active) {
        b.page.valid = false;
        return;
    }
    const PartyFacts& f = ui->party;
    const std::string wait = f.connected ? "" : "Wait for the connection.";
    if (f.invite != 0) {
        // (Accept and Decline as cells: B on this page goes back, as
        // everywhere in the menu; only the Online page's box declines with B.)
        b.section("Party invite");
        b.info(f.invite_text + " (" + std::to_string(f.invite_seconds) + " s)", InfoTone::normal);
        Row& r = b.add(RowKind::cells, "party.invite", "Answer");
        Cell accept;
        accept.label = "Accept";
        accept.locked = wait;
        accept.run = [ui, id = f.invite] {
            ui->party_ask.answer = 1;
            ui->party_ask.answer_id = id;
        };
        Cell decline;
        decline.label = "Decline";
        decline.locked = wait;
        decline.run = [ui, id = f.invite] {
            ui->party_ask.answer = 2;
            ui->party_ask.answer_id = id;
        };
        r.cells = {accept, decline};
    }
    b.section("Party");
    if (f.party == 0) {
        b.info("You're not in a party. Invite a player from the player card, by name below or with /invite name in the chat; up to four play "
               "together.");
    } else {
        for (const auto& m : f.rows) {
            const std::string marks = m.leader && m.you ? " (leader, you)" : m.leader ? " (leader)" : m.you ? " (you)" : "";
            Row& r = b.add(RowKind::entry, "party.member." + std::to_string(m.member), m.name + marks);
            r.name_style = m.style;
            r.chat_text = online::look::marked(m.style, m.name, marks);
            std::string desc = m.where;
            if (m.level > 0) desc += "   Lv " + std::to_string(m.level);
            if (m.hp_max > 0) desc += "   HP " + std::to_string(m.hp) + " / " + std::to_string(m.hp_max);
            r.desc = desc;
            r.right = m.connected ? "online" : "offline";
            r.right_tone = m.connected ? InfoTone::ok : InfoTone::warn;
            if (m.following) {
                r.right = "following";
                r.desc = m.line;
            }
            if (!m.you && (f.leader || m.out || m.following)) {
                // (A on another member: Join while it is out (protocol 58), the leader's Promote and Remove.)
                const std::string page = "m." + std::to_string(m.member);
                r.ok_hint = m.following ? "Cancel" : m.out ? "Join" : "";
                if (f.leader) r.ok_hint += r.ok_hint.empty() ? "Promote, Remove" : ", Promote, Remove";
                r.run = [&st, page] {
                    st.nav.open_page(page);
                    st.buttons.latch();
                    menu_log("menu: page " + st.nav.path());
                };
            }
        }
    }
    if (!f.sent.empty()) {
        std::string line = "Invited: ";
        for (std::size_t i = 0; i < f.sent.size(); ++i)
            line += (i ? ", " : "") + f.sent[i].name + (f.sent[i].seconds > 0 ? " (" + std::to_string(f.sent[i].seconds) + " s)" : std::string(" (sending)"));
        b.info(line);
    }
    b.section("Invite");
    form_text(b, "party.name", "Player's name", ui->party_name, true).next_focus = "party.invite_name";
    Row& invite = b.action("party.invite_name", "Invite", [ui] {
        if (!ui->party_name[0]) return;
        ui->party_ask.invite_name = ui->party_name;
        ui->party_name[0] = 0;
    });
    invite.locked = wait;
    invite.desc = "The name as the player shows it (any case).";
    if (f.party != 0) {
        Row& leave = b.action("party.leave", "Leave party", {});
        leave.destructive = true;
        leave.locked = wait;
        leave.confirm = confirm("Leave the party?", "The party ends when one member is left.", {"Leave", "Cancel"}, {[ui] { ui->party_ask.leave = true; }, {}},
                                1, 0);
    }
}

// P2: the choices for another member: Join while it is out in a field or
// dungeon (protocol 58; the menu closes) or Cancel while the own request for it
// runs; the leader's Promote (greyed while that member is offline) and Remove
// (a question).
void online_party_member(Builder& b, std::uint32_t member) {
    State& st = b.st;
    OnlineUiState* ui = b.a.online_ui;
    const PartyFacts::Row* who = nullptr;
    if (ui && ui->party.active)
        for (const auto& m : ui->party.rows)
            if (m.member == member && !m.you && (ui->party.leader || m.out || m.following)) who = &m;
    if (!who) {
        b.page.valid = false;
        return;
    }
    const std::string wait = ui->party.connected ? "" : "Wait for the connection.";
    const auto back = [&st, member] {
        st.nav.request_focus("online/party", "party.member." + std::to_string(member), true);
        menu_log("menu: page " + st.nav.path() + " (the party member's page closed)");
    };
    b.section(who->name);
    b.page.rows.back().name_style = who->style;
    b.info(who->where + (who->level > 0 ? "   Lv " + std::to_string(who->level) : std::string()), InfoTone::normal);
    if (who->following) {
        b.info(who->line);
        Row& cancel = b.action("party.cancel", "Cancel", [ui, back] {
            ui->party_ask.join_cancel = true;
            back();
        });
        cancel.desc = "Do not follow " + who->name + ".";
        cancel.locked = !who->cancellable ? std::string("You're on the way.") : wait;
    } else if (who->out) {
        Row& join = b.action("party.join", "Join", [ui, member, back] {
            ui->party_ask.join = member;
            back();
        });
        join.desc = "Travel to " + who->name + "'s place.";
        join.locked = who->join_grey;
    }
    if (!ui->party.leader) return;
    Row& promote = b.action("party.promote", "Promote", [ui, member, back] {
        ui->party_ask.promote = member;
        back();
    });
    promote.desc = "Make " + who->name + " the party's leader.";
    promote.locked = !who->connected ? std::string("That player is offline.") : wait;
    Row& remove = b.action("party.remove", "Remove", {});
    remove.destructive = true;
    remove.locked = wait;
    remove.desc = "From the party.";
    remove.confirm = confirm("Remove " + who->name + " from the party?", "The party ends when one member is left.", {"Remove", "Cancel"},
                             {[ui, member, back] {
                                  ui->party_ask.remove = member;
                                  back();
                              },
                              {}},
                             1, 0);
}

void online_card(Builder& b, std::uint32_t member, bool reasons) {
    auto& a = b.a;
    State& st = b.st;
    OnlineUiState* ui = a.online_ui;
    const RoomLive* live = room_live_of(a);
    const RoomLive::Member* who = nullptr;
    if (live && live->active && live->wid != 0)
        for (const auto& m : live->members)
            if (m.member == member && m.member != live->member) who = &m;
    if (!ui || !who) {
        if (ui) ui->card_member = 0;
        b.page.valid = false;
        return;
    }
    ui->card_member = member;
    const online::OnlineLobby* lobby = a.online_lobby ? a.online_lobby() : nullptr;
    const std::string wait = lobby && lobby->busy() ? "Wait for the request." : "";
    const auto back_to_row = [&st, member] {
        st.nav.request_focus("online", "online.member." + std::to_string(member), true);
        menu_log("menu: page " + st.nav.path() + " (the player card closed)");
    };
    b.section(who->name);
    b.page.rows.back().name_style = who->style;
    if (who->level > 0) b.info("Lv " + std::to_string(who->level) + "   " + area_line(who->stage), InfoTone::normal);
    if (const auto rules = live->card_rules(who->style); !rules.empty()) b.info(rules);
    if (reasons) {
        b.info("Report " + who->name + " for:", InfoTone::normal);
        // (Offensive chat, reason 5, after the four older reasons here.)
        static constexpr int kOrder[] = {1, 2, 3, 0, 4};
        for (const int i : kOrder) {
            const auto& reason = online::chat::kReportReasons[i];
            b.action(std::string("online.card.reason.") + online::chat::reason_word(reason.reason), reason.name,
                     [ui, member, r = int(reason.reason), back_to_row] {
                         ui->report_requested = member;
                         ui->report_reason_requested = r;
                         ui->card_member = 0;
                         back_to_row();
                     })
                .locked = wait;
        }
        return;
    }
    // CH4: Whisper (the chat page's Write, to this member) and Block (a question; "/block" to the relay).
    if (ui->chat.active) {
        b.action("online.card.whisper", "Whisper", [ui, &st, name = who->name] {
             ui->chat_ask.whisper = name;
             ui->card_member = 0;
             st.nav.request_focus("online/chat", "chat.write", true);
             st.buttons.latch();
             menu_log("menu: page " + st.nav.path() + " (whisper)");
         }).desc = "Write to " + who->name + " only.";
        party_invite_row(b, *ui, "online.card.party", member, who->name, [ui, back_to_row] {
            ui->card_member = 0;
            back_to_row();
        });
        Row& block = b.action("online.card.block", "Block", {});
        block.desc = "Neither of you sees the other's chat lines.";
        block.confirm = confirm("Block " + who->name + "?", "Neither of you sees the other's chat lines.", {"Block", "Cancel"},
                                {[ui, name = who->name, back_to_row] {
                                     ui->chat_ask.block = name;
                                     ui->card_member = 0;
                                     back_to_row();
                                 },
                                 {}},
                                1, 0);
    }
    b.link("online.card.report", "Report", "report", "Griefing, cheating, the name, offensive chat or something else").locked = wait;
    if (live->may_remove && !who->owner) {
        Row& remove = b.action("online.card.remove", "Remove", {});
        remove.destructive = true;
        remove.locked = wait;
        remove.desc = "From your instance; they can't rejoin it for a while.";
        remove.confirm = confirm("Remove " + who->name + " from your instance?", "They can't rejoin it for a while.", {"Remove", "Cancel"},
                                 {[ui, member, back_to_row] {
                                      ui->remove_requested = member;
                                      ui->card_member = 0;
                                      back_to_row();
                                  },
                                  {}},
                                 1, 0);
    }
}

// A UI test run's "card NAME" (online_ui_script.cpp; on the PC the card opens
// below the members' table): the console opens that member's card page with
// the focus on its first row. On the Online page itself no card is open.
bool online_card_request(Builder& b) {
    OnlineUiState* ui = b.a.online_ui;
    if (!ui) return false;
    if (ui->card_member != 0 && ui->card_focus) {
        ui->card_focus = ui->card_cursor = false;
        const RoomLive* live = room_live_of(b.a);
        bool member = false;
        if (live && live->wid != 0)
            for (const auto& m : live->members) member = member || (m.member == ui->card_member && m.member != live->member);
        if (member) {
            b.st.nav.request_focus("online/card." + std::to_string(ui->card_member), "online.card.report", true);
            menu_log("menu: page " + b.st.nav.path() + " (the player card)");
            return true;
        }
    }
    ui->card_member = 0;
    return false;
}

// The LAN page (lan_page.hpp, the PC's F1 Online tab shows the same): its
// lines, then by phase the Host and Join forms (the port and the address on
// the system keyboard; the question while a game runs as a dialog), the
// wait's Cancel or the session's Leave (its question). Online > LAN game, and
// the Online page itself while a LAN game waits or runs.
void online_lan(Builder& b) {
    auto& a = b.a;
    State& st = b.st;
    if (!a.lan || !a.lan_facts) {
        b.info("This run has no LAN page.");
        return;
    }
    lan::LanPage& page = *a.lan;
    const lan::Facts facts = a.lan_facts();
    b.page.live = facts.phase != lan::Phase::idle;
    const std::size_t first_row = b.page.rows.size();
    b.infos_of(page.lines(facts));
    const auto ask = [&a, &page](bool host) {
        return confirm(lan::question_title(host), lan::question_text(), {host ? "Host" : "Join", "Cancel"},
                       {[&a, &page, host] {
                            if (host) page.host(a.lan_facts());
                            else page.join(a.lan_facts());
                        },
                        {}},
                       1);
    };
    switch (facts.phase) {
    case lan::Phase::idle: {
        const std::string lock = page.lock(facts);
        b.section("Host");
        Row& port = b.add(RowKind::number, "lan.port", "Port");
        port.text = std::to_string(page.port);
        port.min = lan::kMinPort;
        port.max = lan::kMaxPort;
        port.max_length = 5;
        port.locked = lock;
        port.next_focus = "lan.host";
        port.commit = [&page](const std::string& text) { page.port = std::atoi(text.c_str()); };
        b.choice("lan.players", "Players", {"2", "3", "4"}, std::clamp(page.players, lan::kMinPlayers, lan::kMaxPlayers) - lan::kMinPlayers,
                 [&page](int i) { page.players = lan::kMinPlayers + i; })
            .locked = lock;
        Row& host = b.action("lan.host", "Host", [&a, &page] { page.host(a.lan_facts()); });
        host.locked = lock;
        if (page.asks(facts)) host.confirm = ask(true);
        // (The last error under the button that met it, where the focus is.)
        if (!page.error().empty() && !page.error_on_join()) host.extra.push_back({InfoTone::error, page.error()});
        b.info(lan::kRouterNote);
        b.section("Join");
        Row& address = b.add(RowKind::text, "lan.address", "Address");
        address.text = page.address;
        address.hint = lan::kJoinHint;
        address.plain = true;
        address.max_length = 255;
        address.locked = lock;
        address.next_focus = "lan.join";
        address.commit = [&page](const std::string& text) { page.address = text; };
        Row& join = b.action("lan.join", "Join", [&a, &page] { page.join(a.lan_facts()); });
        join.locked = lock;
        if (page.asks(facts)) join.confirm = ask(false);
        if (!page.error().empty() && page.error_on_join()) join.extra.push_back({InfoTone::error, page.error()});
        b.info(lan::kSavesNote);
        break;
    }
    case lan::Phase::hosting:
    case lan::Phase::joining:
        b.action("lan.cancel", "Cancel", [&page] { page.cancel(); });
        break;
    case lan::Phase::playing: {
        Row& leave = b.action("lan.leave", "Leave the LAN game", {});
        leave.destructive = true;
        leave.confirm = confirm(lan::kLeaveTitle, lan::kLeaveText, {"Leave", "Stay"}, {[&page] { page.leave(); }, {}}, 1, 0);
        break;
    }
    }
    // A new phase: the focus on its first button (Cancel, Leave; back from a
    // wait: Host or Join, where the player was), as on the PC.
    if (st.lan_phase != int(facts.phase)) {
        const int before = st.lan_phase;
        st.lan_phase = int(facts.phase);
        if (before >= 0) {
            std::string want = facts.phase == lan::Phase::idle ? (before == int(lan::Phase::joining) ? "lan.join" : "lan.host") : "";
            for (std::size_t i = first_row; i < b.page.rows.size() && want.empty(); ++i)
                if (b.page.rows[i].nav().focusable) want = b.page.rows[i].id;
            for (std::size_t i = first_row; i < b.page.rows.size(); ++i)
                if (b.page.rows[i].id == want) {
                    st.nav.focus_id = want;
                    st.nav.focus = -1;
                    st.reveal = true;
                    break;
                }
        }
    }
}

// CH4: the chat page with the focus on Write (the Online page's Chat entry,
// Whisper, a sent quick phrase, a card's answer).
void back_to_write(State& st, const char* why) {
    st.nav.request_focus("online/chat", "chat.write", true);
    st.buttons.latch();
    menu_log("menu: page " + st.nav.path() + " (" + why + ")");
}

void online_root(Builder& b) {
    auto& a = b.a;
    HostView& view = b.view;
    b.toggle("online.net_indicator", "Network indicator", view.settings.net_indicator, [&view](bool on) { ops::set_net_indicator(host_ops(view), on); })
        .desc = "Ping and input delay in online sessions.";
    b.toggle("online.follow_popup", "Ask to follow the party leader", view.settings.follow_popup,
             [&view](bool on) { ops::set_follow_popup(host_ops(view), on); })
        .desc = "A question when your party's leader leaves the lobby. Off: join on the Party page or with /follow.";
    {
        // (CH4: the chat page opens with the focus on Write while a world
        // session runs; else on its settings.)
        State& st = b.st;
        if (a.online_ui && a.online_ui->chat.active)
            b.action("online.chat", "Chat", [&st] { back_to_write(st, "chat"); }).desc = "The chat log, Write, quick phrases and the chat's settings.";
        else
            // (Android's chat page has no chat key row: online_chat's rule.)
            b.link("online.chat", "Chat", "chat",
                   st.platform == MenuPlatform::android ? "The chat box and its lines." : "The chat box, its lines and the chat key.");
        // P2: the party's page while a world session runs.
        const auto* lobby = a.online_lobby ? a.online_lobby() : nullptr;
        if (a.online_ui && a.online_ui->party.active && !(lobby && lobby->test_account())) {
            const PartyFacts& f = a.online_ui->party;
            const std::string desc = f.invite        ? f.invite_text
                                     : f.party != 0  ? std::to_string(f.rows.size()) + " members" + (f.leader ? "; you lead it." : ".")
                                                     : std::string("Invite players: up to four play together.");
            b.link("online.finder", "Quest groups", "finder", "Find a group or post your current lobby quest.");
            b.link("online.party", f.invite ? "Party (invite)" : "Party", "party", desc);
        }
    }
    // (The same page as under Controls: players look for it here too.)
    if (a.gestures) b.link("online.gestures", kGesturesTitle, "gestures", "Play one, choose the wheel's eight, hide other players'.");
    const bool net = a.net_active && a.net_active();
    const bool in_lobby = a.net_in_lobby && a.net_in_lobby();
    const bool room = a.online_room && a.online_room();
    online::OnlineLobby* lobby = a.online_lobby ? a.online_lobby() : nullptr;
    // (Offline: the LAN page one row away; online play and LAN never together.)
    if (!net && !in_lobby && !room && a.lan) b.link("online.lan", lan::kTitle, "lan", "Host or join a game on your network, without an account.");
    if (net || in_lobby) {
        // (A LAN game waits or runs: the LAN page itself, also for --host / --join.)
        online_lan(b);
    } else if (lobby && a.online_ui) {
        online_lobby_page(b, *lobby, *a.online_ui, room_live_of(a));
    } else if (room) {
        // (A world session of the command line without the online screens: a test run.)
        if (a.session_lines) b.infos_of(a.session_lines());
        Row& off = b.action("online.go_offline", "Go offline", {});
        off.confirm = confirm("Go offline?", "You leave the world session.", {"Go offline", "Stay"}, {[&a] { a.leave_room(); }, {}}, 1);
    } else {
        b.info("This run has no online screens.");
    }
    if (room) b.link("online.connection", "Connection", "connection");
    // Keep global settings out of lobby subpages. When the last friend
    // request disappears the next focusable row inherits focus. A global
    // toggle there would route B to the sidebar instead of back to Home.
    const bool root = !lobby || lobby->screen() == Screen::welcome || lobby->screen() == Screen::home || lobby->screen() == Screen::playing;
    if (root && rollback_available()) {
        Row& r = b.toggle("online.rollback", ops::kRollbackLabel, view.settings.rollback,
                          [&view](bool on) { ops::set_rollback(host_ops(view), on); });
        r.badge = "Next start";
        r.desc = std::string("Restart the game to apply. ") + ops::kRollbackHelp;
        const bool german = view.settings.language == "de";
        Row& direct = b.toggle("online.direct", german ? ops::kDirectLabelDe : ops::kDirectLabel, view.settings.direct_connection,
                               [&view](bool on) { ops::set_direct(host_ops(view), on); });
        direct.desc = german ? ops::kDirectHelpDe : ops::kDirectHelp;
    }
}

// CH4 (the chat design 5.3): the chat for the pad while a world session
// runs: the newest lines (A on another member's line: the sender's card),
// the channel (Left / Right), Write (A: the chat's own on-screen keyboard;
// X: the quick phrases), the quick phrases' page; then the [chat] settings.
// What is asked goes through OnlineUiState::chat_ask (game_main sends it).
constexpr std::size_t kChatPageLines = 30;

void online_chat_live(Builder& b, OnlineUiState& ui) {
    State& st = b.st;
    const ChatFacts& f = ui.chat;
    b.section("Chat");
    if (f.lines.empty()) b.info("No chat lines yet.");
    for (std::size_t i = f.lines.size() > kChatPageLines ? f.lines.size() - kChatPageLines : 0; i < f.lines.size(); ++i) {
        const auto& line = f.lines[i];
        Row& r = line.card ? b.add(RowKind::entry, "chat.line." + std::to_string(line.seq), line.text) : b.info(line.text, InfoTone::normal);
        r.chat_text = line.rich;
        r.chat_sender_colour = line.sender_colour;
        r.chat_name_chars = line.name_chars;
        if (!line.card) continue;
        r.ok_hint = "Player card";
        r.run = [&st, &ui, member = line.sender, name = line.sender_name, style = line.style] {
            ui.chat_card_style = style;
            ui.chat_card_member = member;
            ui.chat_card_name = name;
            st.nav.open_page("card");
            st.buttons.latch();
            menu_log("menu: page " + st.nav.path());
        };
    }
    {
        int current = 0;
        for (std::size_t i = 0; i < f.channels.size(); ++i)
            if (f.channels[i] == f.current) current = int(i);
        b.choice("chat.channel", "Channel", f.channel_labels, current, [&ui, channels = f.channels](int i) {
             if (i >= 0 && i < int(channels.size())) ui.chat_ask.channel = channels[std::size_t(i)];
         }).desc = "Where Write and the quick phrases go. /g in a line goes to Global.";
    }
    Row& write = b.action("chat.write", "Write", [&st, &ui] {
        open_keys(st, "chat.write", ui.chat.label, ui.chat_write, [&ui](const std::string& text, bool send) {
            if (send && !online::chat::clean(text).empty()) {
                ui.chat_ask.send.push_back(text);
                ui.chat_write[0] = 0;
            } else if (!send) {
                std::snprintf(ui.chat_write, sizeof ui.chat_write, "%s", text.c_str());
            }
        });
    });
    write.desc = ui.chat_write[0] ? f.label + ": " + ui.chat_write : "To " + f.label + ". X: quick phrases.";
    write.second_run = [&st] {
        st.nav.open_page("phrases");
        st.buttons.latch();
        menu_log("menu: page " + st.nav.path());
    };
    b.link("chat.phrases", "Quick phrases", "phrases", "16 short lines, one press sends one.");
    b.link("chat.emotes", "Emotes", "emotes", "Send one face into the selected channel.");
    b.link("chat.times", "Challenge times", "times", "Check public times in a private chat reply.");
}

void online_finder(Builder& b) {
    auto* ui = b.a.online_ui;
    if (!ui || !ui->chat.active) { b.page.valid = false; return; }
    auto send = [ui](std::string action) { ui->chat_ask.send.push_back(std::move(action)); };
    b.section("Quest groups");
    b.info("Accept a lobby quest first. Everyone checks their quest and step before leaving. Rewards still require personal completion.");
    b.action("finder.list", "Find groups", [send] { send("/lfg"); });
    b.action("finder.post", "List my quest for 5 minutes", [send] { send("/lfg post"); }).desc =
        "List your name, quest, difficulty, group size and Randomizer mode. You still choose whom to invite.";
    b.action("finder.check", "Check party quests", [send] { send("/lfg check"); });
    b.action("finder.close", "Remove my listing", [send] { send("/lfg close"); });
    int index = 0;
    for (const auto& row : ui->chat.finder) {
        if (row.command.empty()) b.info(row.label);
        else {
            auto& action = b.action("finder.row." + std::to_string(++index) + row.command, row.label,
                [send, command = row.command] { send(command); });
            action.desc = row.command.starts_with("/invite") ? "Send a party invitation." :
                          row.command.starts_with("/lfg join") ? "Ask the leader for an invitation." : "Next page.";
        }
    }
}

void online_challenge_times(Builder& b) {
    auto* ui = b.a.online_ui;
    if (!ui || !ui->chat.active) {
        b.page.valid = false;
        return;
    }
    State& st = b.st;
    const auto request = [&st, ui](std::string line) {
        ui->chat_ask.send.push_back(std::move(line));
        back_to_write(st, "challenge times");
    };
    b.section("Weekly Challenge");
    b.action("times.solo", "Solo", [request] { request("/weekly solo"); });
    b.action("times.party", "Party", [request] { request("/weekly party"); });
    b.section("Boss Rush");
    b.choice("times.course", "Course", {"The Finals", "All bosses"}, st.rush_board_course,
             [&st](int i) { if (i == 0 || i == 1) st.rush_board_course = i; });
    b.choice("times.grade", "Difficulty", {"Normal", "Hard", "Very Hard", "Ultimate"}, st.rush_board_grade,
             [&st](int i) { if (i >= 0 && i < 4) st.rush_board_grade = i; });
    b.choice("times.players", "Players", {"1", "2", "3", "4"}, st.rush_board_size,
             [&st](int i) { if (i >= 0 && i < 4) st.rush_board_size = i; });
    b.action("times.rush", "Show best times", [request, &st] {
        constexpr const char* grades[] = {"normal", "hard", "vh", "ultimate"};
        request(std::string(st.rush_board_course ? "/rush all " : "/rush finals ") +
                grades[st.rush_board_grade] + " " + std::to_string(st.rush_board_size + 1));
    });
    b.info("Only you see the top five in chat. The website has the full standings.");
}

void online_chat_phrases(Builder& b, bool emotes) {
    OnlineUiState* ui = b.a.online_ui;
    if (!ui || !ui->chat.active) {
        b.page.valid = false;
        return;
    }
    State& st = b.st;
    b.info("Into: " + ui->chat.label + " (Channel on the chat page)", InfoTone::normal);
    if (emotes) {
        for (std::size_t i = 0; i < online::chat::kEmotes.size(); ++i) {
            const auto& emote = online::chat::kEmotes[i];
            const std::string label = std::string(emote.name) + "   " + std::string(emote.code);
            Row& row = b.action("chat.emote." + std::to_string(i + 1), label, [&st, ui, code = std::string(emote.code)] {
                ui->chat_ask.send.push_back(code);
                back_to_write(st, "an emote");
            });
            row.ok_hint = "Send";
            row.chat_text = {online::chat::kFirstEmote + char32_t(i), U' ', U' '};
            row.chat_text.append(label.begin(), label.end());
        }
        return;
    }
    for (std::size_t i = 0; i < ui->chat.phrases.size(); ++i)
        b.action("chat.phrase." + std::to_string(i + 1), ui->chat.phrases[i], [&st, ui, text = ui->chat.phrases[i]] {
             ui->chat_ask.send.push_back(text);
             back_to_write(st, "a quick phrase");
         }).ok_hint = "Send";
}

// The card of a chat line's sender (also a stranger from another
// instance): Whisper, Block (its question), Report (the reasons, Offensive
// chat first). Gone when the session ends.
void online_chat_card(Builder& b, bool reasons) {
    OnlineUiState* ui = b.a.online_ui;
    if (!ui || !ui->chat.active || ui->chat_card_member == 0) {
        b.page.valid = false;
        return;
    }
    State& st = b.st;
    const std::uint32_t member = ui->chat_card_member;
    const std::string name = ui->chat_card_name;
    b.section(name);
    b.page.rows.back().name_style = ui->chat_card_style;
    if (reasons) {
        b.info("Report " + name + " for:", InfoTone::normal);
        for (const auto& reason : online::chat::kReportReasons)
            b.action(std::string("chat.card.reason.") + online::chat::reason_word(reason.reason), reason.name,
                     [&st, ui, member, r = int(reason.reason)] {
                         ui->report_requested = member;
                         ui->report_reason_requested = r;
                         ui->chat_card_member = 0;
                         back_to_write(st, "reported");
                     });
        return;
    }
    b.action("chat.card.whisper", "Whisper", [&st, ui, name] {
         ui->chat_ask.whisper = name;
         ui->chat_card_member = 0;
         back_to_write(st, "whisper");
     }).desc = "Write to " + name + " only.";
    party_invite_row(b, *ui, "chat.card.party", member, name, [&st, ui] {
        ui->chat_card_member = 0;
        back_to_write(st, "party invite");
    });
    Row& block = b.action("chat.card.block", "Block", {});
    block.desc = "Neither of you sees the other's chat lines.";
    block.confirm = confirm("Block " + name + "?", "Neither of you sees the other's chat lines.", {"Block", "Cancel"},
                            {[&st, ui, name] {
                                 ui->chat_ask.block = name;
                                 ui->chat_card_member = 0;
                                 back_to_write(st, "blocked");
                             },
                             {}},
                            1, 0);
    b.link("chat.card.report", "Report", "report", "Offensive chat, griefing, cheating, the name or something else");
}

// The online chat's [chat] rows (chat design 5.6 and Addendum G; the box is
// this machine's picture only, so nothing here is locked online).
void online_chat(Builder& b) {
    HostView& view = b.view;
    const Settings& settings = view.settings;
    if (b.a.online_ui && b.a.online_ui->chat.active) {
        online_chat_live(b, *b.a.online_ui);
        b.section("Settings");
    }
    {
        int current = 0;
        for (int i = 0; i < 4; ++i)
            if (settings.chat_box == menu::kChatBoxWords[i]) current = i;
        b.choice("chat.box", "Chat box", {menu::kChatBoxNames[0], menu::kChatBoxNames[1], menu::kChatBoxNames[2], menu::kChatBoxNames[3]}, current,
                 [&view](int i) { ops::set_chat_box(host_ops(view), menu::kChatBoxWords[i]); })
            .desc = "Off: the lines still go into the chat log.";
    }
    {
        std::vector<double> list;
        for (const int v : menu::kChatFadeValues) list.push_back(v);
        b.values(RowKind::choice, "chat.fade", "Line time", list, settings.chat_fade,
                 [](double v) { return v <= 0 ? std::string("Always") : std::to_string(int(std::lround(v))) + " s"; },
                 [&view](double v) { ops::set_chat_fade(host_ops(view), int(std::lround(v))); })
            .desc = "How long a new line shows before it fades.";
    }
    b.toggle("chat.timestamps", "Timestamps", settings.chat_timestamps, [&view](bool on) { ops::set_chat_timestamps(host_ops(view), on); })
        .desc = "The time of each line in the box.";
    b.toggle("chat.name_colours", "Name colours", settings.chat_name_colours, [&view](bool on) { ops::set_chat_name_colours(host_ops(view), on); })
        .desc = "Staff gold, friends blue, party green.";
    b.toggle("chat.other_looks", "Looks of other players", settings.other_looks, [&view](bool on) { ops::set_other_looks(host_ops(view), on); })
        .desc = "Name colours, symbols and lobby effects. The R for Randomizer stays visible.";
    b.toggle("chat.hide_in_scenes", "Hide in scenes", settings.chat_hide_in_scenes,
             [&view](bool on) { ops::set_chat_hide_in_scenes(host_ops(view), on); })
        .desc = "No box during movies and story scenes.";
    b.toggle("chat.system_lines", "Join and leave lines", settings.chat_system_lines,
             [&view](bool on) { ops::set_chat_system_lines(host_ops(view), on); })
        .desc = "Who joined or left your instance, in grey.";
    b.toggle("chat.global", "Global chat", settings.chat_global, [&view](bool on) { ops::set_chat_global(host_ops(view), on); }).desc =
        "Lines everyone online reads (/g). Off: hidden here, /g refused.";
    {
        std::vector<double> list;
        for (const int v : menu::kChatScaleValues) list.push_back(v);
        b.values(RowKind::choice, "chat.scale", "Text size", list, settings.chat_scale, percent,
                 [&view](double v) { ops::set_chat_scale(host_ops(view), int(std::lround(v))); });
    }
    if (b.st.platform != MenuPlatform::android) {
        std::vector<std::string> names(std::begin(menu::kChatKeyNames), std::end(menu::kChatKeyNames));
        int current = -1;
        for (std::size_t i = 0; i < names.size(); ++i)
            if (SDL_GetScancodeFromName(names[i].c_str()) == settings.chat_key) current = int(i);
        // (A key set in settings.ini outside the list shows as itself.)
        if (current < 0) {
            const char* own = SDL_GetScancodeName(settings.chat_key);
            names.push_back(own && *own ? own : "?");
            current = int(names.size()) - 1;
        }
        Row& r = b.choice("chat.key", "Chat key", names, current, [&view, names](int i) {
            const SDL_Scancode key = SDL_GetScancodeFromName(names[std::size_t(i)].c_str());
            ops::set_chat_key(host_ops(view), key);
        });
        const char* clash = chat_key_clash(settings);
        r.desc = clash ? names[std::size_t(current)] + " is also " + clash + "'s key in Controls: online it opens the chat instead."
                       : std::string("Opens the chat line online. Enter sends, Esc closes.");
    }
}

void online_connection(Builder& b) {
    auto& a = b.a;
    if (!(a.online_room && a.online_room())) {
        b.page.valid = false;
        return;
    }
    if (a.connection_lines) b.infos_of(a.connection_lines());
    b.action("online.copy_path", "Copy path", [&a] { a.copy_log_path(); });
}

// ---------------------------------------------------------------- Developer

void developer_root(Builder& b) {
    State& st = b.st;
    if (b.a.stage_info) b.info(b.a.stage_info(), InfoTone::normal);
    b.action("developer.classic", "Classic menu", [&st] { st.classic = true; }).desc = "The PC's F1 menu until it closes.";
}

const char* sub_title(const std::string& id) {
    if (id == "play") return kPlaySection;
    if (id == "system") return "System";
    if (id == "updates") return "Updates";
    if (id == "audio") return "Audio";
    if (id == "labels") return "Names";
    if (id == "hud") return "HUD";
    if (id == "minimap") return "Minimap";
    if (id == "camera") return "Camera";
#ifdef DW4_STEAMVR
    if (id == "vr") return "VR comfort";
#endif
    if (id == "layout") return "HUD layout and effects";
    if (id == "card") return "Where the save lives";
    if (id == "cloud") return "Cloud backup";
    if (id == "import") return "Import a GameCube save";
    if (id == "revisions") return "Earlier revisions";
    if (id == "mods") return "Mods";
    if (id == "files") return "Files";
    if (id == "advanced") return "Advanced";
    if (id == "performance") return "Performance";
    if (id == "warnings") return "Pack warnings";
    if (id == "randomizer") return "Randomizer";
    if (id == "connection") return "Connection";
    if (id == "chat") return "Chat";
    if (id == "gestures") return kGesturesTitle;
    if (id == "finder") return "Quest groups";
    if (id == "party") return "Party";
    if (id == "lan") return lan::kTitle;
    if (id == "bindings.buttons") return "Buttons";
    if (id == "bindings.stick") return "Main stick";
    if (id == "bindings.dpad") return "D-pad";
    if (id == "bindings.cstick") return "C-stick";
    return nullptr;
}

std::string page_title(const std::string& root, const std::string& id) {
    if (const char* t = sub_title(id)) return t;
    if (id.rfind("player.", 0) == 0) return "Player " + id.substr(7);
    if (root == "achievements" && id.rfind("cat.", 0) == 0) return achievement_category_name(AchievementCategory(std::atoi(id.c_str() + 4)));
    if (root == "achievements" && is_results_page(id)) return results_title(id);
    if (root == "lexicon") return lexicon_title(id);
    if (root == "online" && id.rfind("card.", 0) == 0) return "Player card";
    if (root == "online" && id == "report") return "Report";
    if (root == "online" && id == "card") return "Player card";
    if (root == "online" && id == "phrases") return "Quick phrases";
    if (root == "online" && id == "emotes") return "Emotes";
    if (root == "online" && id.rfind("m.", 0) == 0) return "Party member";
    return id;
}

} // namespace

std::vector<std::string> category_roots(const State& st) {
    std::vector<std::string> roots = {"saves", "general", "display", "graphics", "controls", "cheats", "achievements", "lexicon", "online"};
    if (st.developer) roots.push_back("developer");
    return roots;
}

const char* category_title(const std::string& root) {
    if (root == "saves") return "Saves";
    if (root == "general") return "General";
    if (root == "display") return "Display";
    if (root == "graphics") return "Graphics";
    if (root == "controls") return "Controls";
    if (root == "cheats") return "Cheats";
    if (root == "achievements") return "Achievements";
    if (root == "lexicon") return "Lexicon";
    if (root == "online") return "Online";
    if (root == "developer") return "Developer";
    return "";
}

std::string page_trail(State& st, HostView& view) {
    (void)view;
    const auto& stack = st.nav.stack();
    if (stack.empty()) return {};
    std::string trail = category_title(stack.front());
    for (std::size_t i = 1; i < stack.size(); ++i) trail += " > " + page_title(stack.front(), stack[i]);
    return trail;
}

std::string row_value_text(const Row& row) {
    switch (row.kind) {
    case RowKind::toggle: return row.on ? "On" : "Off";
    case RowKind::choice:
    case RowKind::stepper: return row.current >= 0 && row.current < int(row.options.size()) ? row.options[std::size_t(row.current)].label : row.value;
    case RowKind::text:
    case RowKind::number: return row.text;
    case RowKind::password: return row.text.empty() ? "" : "****";
    case RowKind::cells:
    case RowKind::binding: {
        std::string out;
        for (const auto& cell : row.cells) out += (out.empty() ? "" : "|") + cell.label;
        return out;
    }
    default: return row.label;
    }
}

void build_page(State& st, HostView& view, Page& page) {
    page.rows.clear();
    page.rows.reserve(96);
    page.valid = true;
    page.live = false;
    const auto& stack = st.nav.stack();
    if (stack.empty()) return;
    const std::string& root = stack.front();
    const std::string sub = stack.size() > 1 ? stack[1] : std::string();
    const std::string sub2 = stack.size() > 2 ? stack[2] : std::string();
    page.title = sub.empty() ? category_title(root) : page_title(root, stack.back());
    // (The texture memory's "In use" line, at 2 Hz like the other live texts.)
    if (root == "graphics" && view.renderer && (st.live_memory.empty() || st.live_at == st.now)) {
        const auto s = menu_still() ? GlRenderer::TextureStats{} : view.renderer->texture_stats();
        constexpr double mib = 1024.0 * 1024.0;
        char text[160];
        std::snprintf(text, sizeof text, "In use: %zu game texture%s (%.0f MiB), %zu pack texture%s (%.0f MiB)%s.", s.originals, s.originals == 1 ? "" : "s",
                      double(s.original_bytes) / mib, s.replacements, s.replacements == 1 ? "" : "s", double(s.replacement_bytes) / mib,
                      s.pending ? ", more loading" : "");
        st.live_memory = text;
    }
    Builder b{st, view, st.actions, page};
    if (root == "saves") {
        if (sub.empty()) saves_root(b);
        else if (sub == "card") saves_card(b);
        else if (sub == "cloud") saves_cloud(b, sub2 == "revisions");
        else if (sub == "import") saves_import(b);
        else page.valid = false;
    } else if (root == "general") {
        if (sub.empty()) general_root(b);
        else if (sub == "play") general_play(b);
        else if (sub == "audio") general_audio(b);
        else if (sub == "labels") general_labels(b);
        else if (sub == "system") general_system(b);
        else if (sub == "mods") general_mods(b);
        else if (sub == "files") general_files(b);
        else if (sub == "updates") general_updates(b);
        else page.valid = false;
    } else if (root == "display") {
        if (sub.empty()) display_root(b);
        else if (sub == "hud") display_hud(b);
        else if (sub == "minimap") display_minimap(b);
        else if (sub == "camera") display_camera(b);
#ifdef DW4_STEAMVR
        else if (sub == "vr" && view.steamvr) display_vr(b);
#endif
        else if (sub == "layout") display_layout(b);
        else if (sub == "advanced" && sub2.empty()) display_advanced(b);
        else if (sub == "advanced" && sub2 == "performance") display_performance(b);
        else page.valid = false;
    } else if (root == "graphics") {
        if (sub.empty()) graphics_root(b);
        else if (sub == "warnings") graphics_warnings(b);
        else if (sub == "advanced") graphics_advanced(b);
        else page.valid = false;
    } else if (root == "controls") {
        if (sub.empty()) controls_root(b);
        else if (sub == "bindings.buttons") controls_bindings(b, 0);
        else if (sub == "bindings.stick") controls_bindings(b, 1);
        else if (sub == "bindings.dpad") controls_bindings(b, 2);
        else if (sub == "bindings.cstick") controls_bindings(b, 3);
        else if (sub == "gestures") gestures_page(b);
        else page.valid = false;
    } else if (root == "cheats") {
        if (sub.empty()) cheats_root(b);
        else if (sub == "randomizer") cheats_randomizer(b);
        else if (sub.rfind("player.", 0) == 0) cheats_player(b, std::atoi(sub.c_str() + 7) - 1);
        else page.valid = false;
    } else if (root == "achievements") {
        if (sub.empty()) achievements_root(b);
        else if (sub.rfind("cat.", 0) == 0) achievements_category(b, std::atoi(sub.c_str() + 4));
        else if (sub == "results") results_page(b, sub2);
        else page.valid = false;
    } else if (root == "lexicon") {
        lexicon_page(b, sub2.empty() ? sub : sub2);
    } else if (root == "online") {
        if ((sub.empty() || sub == "party") && b.a.online_ui && b.a.online_ui->party.asking_rules() &&
            st.nav.modal.kind == ModalKind::none) {
            online_rules(b, *b.a.online_ui);
            return;
        }
        // (A UI test run's "card NAME": the member's card page, built now.)
        if (sub.empty() && online_card_request(b)) {
            build_page(st, view, page);
            return;
        }
        if (sub.empty()) online_root(b);
        else if (sub == "connection") online_connection(b);
        else if (sub == "chat" && sub2.empty()) online_chat(b);
        else if (sub == "chat" && sub2 == "times") online_challenge_times(b);
        else if (sub == "chat" && (sub2 == "phrases" || sub2 == "emotes")) online_chat_phrases(b, sub2 == "emotes");
        else if (sub == "chat" && sub2 == "card") online_chat_card(b, stack.size() > 3 && stack[3] == "report");
        else if (sub == "gestures") gestures_page(b);
        else if (sub == "lan") online_lan(b);
        else if (sub == "finder") online_finder(b);
        else if (sub == "party" && sub2.empty()) online_party(b);
        else if (sub == "party" && sub2.rfind("m.", 0) == 0) online_party_member(b, std::uint32_t(std::strtoul(sub2.c_str() + 2, nullptr, 10)));
        else if (sub.rfind("card.", 0) == 0 && (sub2.empty() || sub2 == "report"))
            online_card(b, std::uint32_t(std::strtoul(sub.c_str() + 5, nullptr, 10)), sub2 == "report");
        else page.valid = false;
    } else if (root == "developer") {
        developer_root(b);
    }
}

} // namespace dw4::game::console
