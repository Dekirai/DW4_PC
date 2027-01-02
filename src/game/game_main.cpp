// Native Digimon World 4 runtime: SDL3 window, OpenGL renderer and the
// reconstructed engine in dw4::engine. Original data is read from --data.
#include "button_prompts.hpp"
#include "dev_present.hpp"
#include "confirmed_outputs.hpp"
#include "engine_home.hpp"
#include "gc_adapter.hpp"
#include "pad_usb.hpp"
#include "gl_renderer.hpp"
#include "gl_reset.hpp"
#include "host_view.hpp"
#include "extra_form_view.hpp"
#include "form_asset.hpp"
#include "form_file.hpp"
#include "interpolation.hpp"
#include "mods.hpp"
#include "netplay.hpp"
#include "form_gear.hpp"
#include "gear_page.hpp"
#include "appearance_page.hpp"
#include "follow_camera.hpp"
#include "vr_rig.hpp"
#ifdef DW4_STEAMVR
#include "steamvr.hpp"
#endif
#include "movie_decoder.hpp"
#include "rvz.hpp"
#include "save_store.hpp"
#include "settings.hpp"
#include "stat_art.hpp"
#include "controls.hpp"
#include "campaign.hpp"
#include "online_script.hpp"
#include "randomizer_save.hpp"
#include "rollback_counts.hpp"
#include "rollback_torture.hpp"
#include "rollback_picture.hpp"
#include "test_path.hpp"
#include "texture_pack.hpp"
#include "language.hpp"
#include "pal_import_job.hpp"
#include "achievement_view.hpp"
#include "achievements.hpp"
#include "discord_presence.hpp"
#include "overhead_labels.hpp"
#include "chat_overlay.hpp"
#include "touch_controls.hpp"
#include "idle_tracker.hpp"
#include "ghost_figures.hpp"
#include "lobby_looks.hpp"
#include "gesture_ui.hpp"
#include "gesture_wheel.hpp"
#include "gesture_link.hpp"
#include "gestures.hpp"
#include "event_notice.hpp"
#include "folder_notice.hpp"
#include "form_notice.hpp"
#include "presence_art.hpp"
#include "web_export.hpp"
#include "presence_data.hpp"
#include "online_run.hpp"
#include "cloud_backup_panel.hpp"
#include "online_ui.hpp"
#include "online_prompt_ui.hpp"
#include "online/integrity.hpp"
#include "online/live_look.hpp"
#include "online_ui_script.hpp"
#include "console_glyphs.hpp"
#include "console_menu.hpp"
#include "game_options_host.hpp"
#include "menu_script.hpp"
#include "f1_actions.hpp"
#include "f1_lexicon.hpp"
#include "menu_choices.hpp"
#include "menu_ops.hpp"
#include "screen2.hpp"
#include "title_entry.hpp"
#include "travel_host.hpp"
#include "exit_answer.hpp"
#include "pad_helper.hpp"
#include "travel_players.hpp"
#include "timed_hud.hpp"
#include "app_paths.hpp"
#include "online/lobby.hpp"
#include "online/title_driver.hpp"
#include "online_achievements.hpp"
#include "lexicon.hpp"
#include "lexicon_sight.hpp"
#include "lexicon_texts.hpp"
#include "lexicon_view.hpp"
#include "map_markers.hpp"
#include "best_times.hpp"
#include "run_step.hpp"
#include "run_totals_link.hpp"
#include "run_tracker.hpp"
#include "hud_combat_meter.hpp"
#include "online/cpu_gate.hpp"
#include "dw4/engine/sim_selftest.hpp"
#include "dw4/sim_math.hpp"
#include "online/env_check.hpp"
#include "online/server_config.hpp"
#include "online/website.hpp"
#include "program_output.hpp"
#include "crash_report.hpp"
#include "story_notice.hpp"
#include "switch_notice.hpp"
#include "save_import_page.hpp"

#include "dw4/engine/enemy_watch.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/difficulty.hpp"
#include "dw4/engine/lobby_travel.hpp"
#include "dw4/engine/security_hole.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/picture_cache.hpp"
#include "dw4/engine/randomizer.hpp"
#include "dw4/disc.hpp"
#include "dw4/engine/state_archive.hpp"
#include "dw4/state_scope.hpp"
#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#if defined(SDL_PLATFORM_ANDROID) && defined(DW4_ANDROID_DET)
// The headless det executable (docs/ANDROID.md, "The det runs on Android"):
// a plain program for adb shell, main is its own.
#define SDL_MAIN_HANDLED 1
#include <SDL3/SDL_main.h>
// Without SDLActivity, SDL's Android event pump waits for lifecycle events
// that never come (Android_WaitLifecycleEvent on a semaphore Java makes): a
// det run reads no events.
#define SDL_PollEvent(event) (static_cast<void>(event), false)
#elif defined(SDL_PLATFORM_ANDROID)
// (SDLActivity calls SDL_main in libmain.so: main below is renamed to it.)
#include <SDL3/SDL_main.h>
#endif
#ifdef SDL_PLATFORM_ANDROID
// (DW4_TEST_CONTEXT_LOSS: the context destroyed by EGL itself. Also in the
// det executable, which compiles the same Android code and never gets the
// events: the UX line's context loss test had left dw4_det without EGL.)
#include <EGL/egl.h>
#include <SDL3/SDL_egl.h>
#endif
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>

#include <array>
#include <atomic>
#include <charconv>
#include <deque>
#include <thread>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <sstream>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The commit a release is built from (CMakeLists.txt DW4_PC_COMMIT, set by
// scripts/release.ps1); empty in every other build.
#ifndef DW4_PC_COMMIT
#define DW4_PC_COMMIT ""
#endif

namespace {

struct Options {
    std::filesystem::path data;
    std::string stage = "stagis08";
    bool stage_given{}; // --stage on the command line
    int smoke_frames = 0;
    std::string screenshot;
    std::vector<int> screenshot_frames;
    std::string input_script;
    std::filesystem::path online_script; // --online-script FILE: the scripted pad of an online room test run (online_script.hpp)
    std::filesystem::path online_card;   // --online-card FOLDER (DW4_ONLINE_DEV builds): the online card starts with these saves
    std::filesystem::path menu_script;   // --menu-script FILE (test runs): the F1 menus driven by a script (menu_script.hpp)
    std::filesystem::path online_ui;     // --online-ui FILE (test runs): the account and room screens driven by a script (online_ui_script.hpp)
    std::filesystem::path online_folder; // --online-folder DIR (test runs): the remembered login there instead of saves/online beside the program
    std::filesystem::path load_state; // --load-state FILE: start from a save state file
    bool overlay = true;
    std::vector<float> debug_camera; // eye xyz, target xyz
    std::vector<std::pair<int, int>> flags;
    std::filesystem::path card_dir; // memory card GCI folders (Card A / Card B)
    std::filesystem::path save_file; // --save-file FILE: slot A's single save file (slot B: <stem>_b<ext>)
    // --import-save FILE[:BOXES] (--import-slot A|B) / --save-info FILE: GC
    // save import into the run's store, or only its preview; then exit.
    std::filesystem::path import_save, save_info;
    std::string import_boxes;
    int import_slot = 0;
    std::filesystem::path convert_from, convert_to; // --convert-rvz IN OUT
    std::string import_disc; // --import-disc PATH (Android debug builds): the first start's import of PATH
    // --mute: no sound output this run (no audio device opened; settings.ini
    // and the device's volume untouched): checks on a device nobody hears.
    bool mute{};
    // Online co-op: --host (with --players, --port, --net-delay) or --join ADDRESS[:PORT].
    bool net_host{};
    std::string net_join;
    int net_port = 52040, net_players = 2, net_delay = 3;
    // The online world (online_run.hpp, docs/SEAMLESS.md 19.21): --online-login
    // NAME --online-play [BOX] (Play from the test profile); --online-calibrate
    // STEPS prints the replay rate of this machine and exits.
    dw4::game::OnlineOptions online;
    int online_calibrate = 0;
    std::string online_calibrate_stage = "stag0102";
    // --loading original|fast: this run's load timing instead of settings.ini
    // [gameplay] loading (test runs: else DW4_FAST_LOADING=1).
    std::optional<bool> fast_loading;
    std::filesystem::path export_art; // --export-presence-art FOLDER
    std::filesystem::path export_web; // --export-web FOLDER (the website profile's pictures and tables)
};

// The option or variable whose script plays this run's pads, "" when none
// does: a release build keeps such a run offline (online/env_check.hpp
// scripted_pad_refusal). The menu script's virtual pad reaches the game too.
std::string_view scripted_pad_option(const Options& options) {
    if (!options.input_script.empty()) return "--input";
#ifndef SDL_PLATFORM_ANDROID
    if (!options.smoke_frames) return ""; // (run() ignores a menu script then)
#ifdef DW4_STEAMVR
    // The smoke preview supplies synthetic controller poses, including swings.
    if (const char* mode = std::getenv("DW4_VR_MODE"); mode && std::string_view(mode) == "preview") return "DW4_VR_MODE";
#endif
#endif
    if (!options.menu_script.empty()) return "--menu-script";
    const char* file = std::getenv("DW4_MENU_SCRIPT");
    return file && *file ? "DW4_MENU_SCRIPT" : "";
}


using dw4::game::write_bmp;

// Scripted input for automated runs: lines "frame button [duration [player]]"
// (button: A,B,X,Y,START,Z,L,R, UP,DOWN,LEFT,RIGHT (the D-pad bit and the main
// stick pushed fully: the scripts' combined direction), DPAD_UP,DPAD_DOWN,
// DPAD_LEFT,DPAD_RIGHT (the D-pad only), STICK:x,y / CSTICK:x,y (main stick /
// C-stick at raw device values), several joined by '+'; player 1-4, default 1)
// and "frame GOTO x z [duration]",
// which steers player 1's stick toward world (x, z) relative to the camera, and
// "frame SEEK duration [target]", which walks to the nearest pickup or live
// enemy and presses A next to it (target: a model prefix first, <model>#N that
// one model on a route around walls, mat:<name> a route onto a mat, explore:<mat> play through the stage to that mat,
// campaign: the story from a new game, src/game/campaign.cpp), and
// "frame SEND CATEGORY COMMAND [argument]".
struct ScriptedInput {
    void load(const std::string& path) {
        std::ifstream in(path);
        int frame;
        std::string name;
        std::string line;
        while (std::getline(in, line)) {
            std::istringstream fields(line);
            int duration = 6;
            if (!(fields >> frame >> name)) continue;
            if (name == "GOTO") {
                Goto g{frame, 0, 0, 600};
                fields >> g.x >> g.z >> g.duration;
                gotos.push_back(g);
                continue;
            }
            if (name == "SEEK") {
                Goto g{frame, 0, 0, 600, true};
                fields >> g.duration >> g.target;
                gotos.push_back(g);
                continue;
            }
            if (name == "SEND") {
                // "frame SEND CATEGORY COMMAND [a/b/I<n> [ROW]]": a messenger
                // command like the stage scripts' DMsetSD (row -1 unless given,
                // "-" for no arguments), e.g. opening a shop.
                Send send{frame};
                fields >> send.category >> send.command >> send.argument >> send.row;
                if (send.argument == "-") send.argument.clear();
                sends.push_back(send);
                continue;
            }
            int player = 1;
            fields >> duration >> player;
            // The button may join several with '+'. UP / DOWN / LEFT / RIGHT
            // keep their meaning from before the separate D-pad (scripts,
            // determinism references and the campaign checkpoints rely on
            // it): the D-pad bit, and the main stick pushed fully unless a
            // GOTO / SEEK steers or a STICK holds it. DPAD_* is the D-pad
            // alone. STICK:x,y / CSTICK:x,y hold the main stick / C-stick at
            // the raw device values x,y (-128..127, y up, as work/dref's
            // dtm.py / dtm2.py record them), which the SDK clamp turns into
            // the stick the game reads (gamecube_stick).
            Press press{frame, 0, duration, std::clamp(player - 1, 0, 3)};
            for (std::size_t begin = 0; begin <= name.size();) {
                const std::size_t end = std::min(name.find('+', begin), name.size());
                const std::string part = name.substr(begin, end - begin);
                begin = end + 1;
                namespace b = dw4::pad_button;
                namespace d = dw4::pad_direction;
                int x = 0, y = 0;
                auto raw = [&](bool c_stick) {
                    return dw4::gamecube_stick(std::int8_t(std::clamp(x, -128, 127)), std::int8_t(std::clamp(y, -128, 127)), c_stick);
                };
                if (part.rfind("STICK:", 0) == 0 && std::sscanf(part.c_str() + 6, "%d,%d", &x, &y) == 2) press.stick = raw(false);
                else if (part.rfind("CSTICK:", 0) == 0 && std::sscanf(part.c_str() + 7, "%d,%d", &x, &y) == 2) press.c_stick = raw(true);
                else if (part == "A") press.bit |= b::a;
                else if (part == "B") press.bit |= b::b;
                else if (part == "X") press.bit |= b::x;
                else if (part == "Y") press.bit |= b::y;
                else if (part == "START") press.bit |= b::start;
                else if (part == "UP") press.bit |= b::up, press.push |= d::positive_y;
                else if (part == "DOWN") press.bit |= b::down, press.push |= d::negative_y;
                else if (part == "LEFT") press.bit |= b::left, press.push |= d::negative_x;
                else if (part == "RIGHT") press.bit |= b::right, press.push |= d::positive_x;
                else if (part == "DPAD_UP") press.bit |= b::up;
                else if (part == "DPAD_DOWN") press.bit |= b::down;
                else if (part == "DPAD_LEFT") press.bit |= b::left;
                else if (part == "DPAD_RIGHT") press.bit |= b::right;
                else if (part == "Z") press.bit |= b::z;
                else if (part == "L") press.bit |= b::l;
                else if (part == "R") press.bit |= b::r;
            }
            presses.push_back(press);
        }
    }
    struct Send { int frame; std::string category, command, argument; int row = -1; };
    std::vector<Send> sends;
    struct Press {
        int frame;
        std::uint32_t bit; // pad_button bits
        int duration;
        int slot;
        std::optional<dw4::PadStick> stick{}, c_stick{};
        std::uint32_t push{}; // pad_direction bits pushing the main stick (UP / DOWN / LEFT / RIGHT)
    };
    std::vector<Press> presses;
    // The STICK (CSTICK) of the last press holding one at this frame on the slot.
    std::optional<dw4::PadStick> stick(int frame, int slot = 0, bool c_stick = false) const {
        std::optional<dw4::PadStick> result;
        for (const auto& p : presses)
            if (p.slot == slot && frame >= p.frame && frame < p.frame + p.duration)
                if (const auto& held = c_stick ? p.c_stick : p.stick) result = held;
        return result;
    }
    // The main stick directions the slot's combined direction presses push.
    std::uint32_t pushed(int frame, int slot = 0) const {
        std::uint32_t directions = 0;
        for (const auto& p : presses)
            if (p.slot == slot && frame >= p.frame && frame < p.frame + p.duration) directions |= p.push;
        return directions;
    }
    // SEEK may name a model prefix to go for first (e.g. g_b01cpole); with
    // "#N" (n_digilfm#2) only that model, walked to on a route around walls
    // like a mat (a shopkeeper behind a counter).
    struct Goto { int frame; float x, z; int duration; bool seek = false; std::string target; };
    std::vector<Goto> gotos;
    const Goto* active_goto(int frame) const {
        for (const auto& g : gotos) if (frame >= g.frame && frame < g.frame + g.duration) return &g;
        return nullptr;
    }
    std::uint32_t held(int frame, int slot = 0) const {
        std::uint32_t bits = 0;
        for (const auto& p : presses)
            if (p.slot == slot && frame >= p.frame && frame < p.frame + p.duration) bits |= p.bit;
        return bits;
    }
    // A controller slot the script presses buttons on counts as connected.
    bool uses_slot(int slot) const {
        for (const auto& p : presses) if (p.slot == slot) return true;
        return false;
    }
};

// The supported game data: the GDJEB2 disc 0 revision 0 image or a Dolphin
// extraction of it. Returns a problem description, empty when usable.
std::string check_game_data(const std::filesystem::path& path) {
    std::error_code error;
    if (std::filesystem::is_directory(path, error)) {
        if (std::filesystem::is_regular_file(path / "files" / "ndmw.igb", error) ||
            std::filesystem::is_regular_file(path / "ndmw.igb", error))
            return {};
        return "This folder is not a Digimon World 4 extraction (no files/ndmw.igb):\n" + path.string();
    }
    if (!dw4::DiscImage::looks_like_disc(path))
        return "This is not a GameCube disc image the runtime can read:\n" + path.string() +
               "\n\nWIA, CISO and NKit images can be converted to ISO or RVZ in Dolphin "
               "(right-click the game > Convert File...).";
    try {
        const auto disc = dw4::DiscImage::open(path);
        if (disc.game_id() != "GDJEB2" || disc.disc_number() != 0 || disc.revision() != 0)
            return "This disc is " + disc.game_id() + " (revision " + std::to_string(disc.revision()) +
                   "), not Digimon World 4 USA (GDJEB2, revision 0).";
        if (!disc.find("ndmw.igb")) return "The disc image has no ndmw.igb.";
    } catch (const std::exception& problem) {
        return problem.what();
    }
    return {};
}

// The view whose settings the lifecycle watch saves (run() sets it while the
// game runs).
dw4::game::HostView* g_lifecycle_view = nullptr;

// The app's lifecycle (Android; SDL hands these only to event watches, on
// the thread that runs the game, from SDL_PollEvent, docs/ANDROID.md):
// logged. Going to the background saves changed settings (Android may end
// the app there without another word); in the background the game loop
// stands still in SDL_PollEvent (the game pauses) and SDL pauses the sound
// output. Coming back, the loop starts its clock again (no catch-up of the
// time it stood); a lost OpenGL context comes back as
// SDL_EVENT_RENDER_DEVICE_RESET (host_event). Low memory: the renderer lets
// its unused textures go at the next pass.
bool SDLCALL lifecycle_watch(void*, SDL_Event* event) {
    const char* what = nullptr;
    switch (event->type) {
    case SDL_EVENT_TERMINATING: what = "terminating"; break;
    case SDL_EVENT_LOW_MEMORY: what = "low memory"; break;
    case SDL_EVENT_WILL_ENTER_BACKGROUND: what = "entering the background"; break;
    case SDL_EVENT_DID_ENTER_BACKGROUND: what = "in the background"; break;
    case SDL_EVENT_WILL_ENTER_FOREGROUND: what = "entering the foreground"; break;
    case SDL_EVENT_DID_ENTER_FOREGROUND: what = "in the foreground"; break;
    default: break;
    }
    if (what) {
        std::printf("lifecycle: %s\n", what);
        std::fflush(stdout);
    }
    if (event->type == SDL_EVENT_WILL_ENTER_BACKGROUND)
        if (auto* view = g_lifecycle_view; view && view->settings_changed && !view->test_run) {
            const bool saved = view->settings.save();
            if (saved) view->settings_changed = false;
            std::printf("lifecycle: settings %s\n", saved ? "saved" : "could not be saved");
            std::fflush(stdout);
        }
    if (event->type == SDL_EVENT_DID_ENTER_FOREGROUND) dw4::game::note_lifecycle(dw4::game::LifecycleNote::foreground);
    if (event->type == SDL_EVENT_LOW_MEMORY) dw4::game::note_lifecycle(dw4::game::LifecycleNote::low_memory);
#ifdef SDL_PLATFORM_ANDROID
    // (SDL lets go of the OpenGL context right after this; the surface's end
    // waits for it: DW4Activity.GameSurface.surfaceDestroyed.)
    if (event->type == SDL_EVENT_DID_ENTER_BACKGROUND) dw4::game::android_note_game_paused(true);
    // (The second screen's EGL surface before SDL's pause, screen2.hpp.)
    if (event->type == SDL_EVENT_WILL_ENTER_BACKGROUND) dw4::game::screen2_enter_background();
    if (event->type == SDL_EVENT_WILL_ENTER_FOREGROUND) dw4::game::android_note_game_paused(false);
#endif
    return true;
}

// The game's one window with its OpenGL context, ImGui and the fonts. The
// first start's screens (the disc's copy or conversion), the LAN lobby and
// the game draw into it (docs/ANDROID.md: Android has one window); whoever
// needs it first opens it, run() keeps it to the end.
struct GameWindow {
    SDL_Window* window = nullptr;
    SDL_GLContext context = nullptr;
    int samples = 0;
    int samples_asked = 0;       // (the settings' anti-aliasing level the window was opened with)
    ImFont* tag_font = nullptr;  // the overhead name tags' font (also the online screens' headings)
    ImFont* body_font = nullptr; // the online screens' text over the title
    // glGetGraphicsResetStatus, when the context tells about resets
    // (gl_reset.hpp); null otherwise.
    unsigned(APIENTRY* reset_status)() = nullptr;
    bool gone = false;           // the driver did not come back: no OpenGL call any more
    int swap_interval = 1;       // (as the window was opened)
    dw4::game::ResetGuard reset_guard;
};
GameWindow g_game_window;

// crash/running.txt while the game plays (crash_report.hpp; not in test runs).
dw4::game::RunMark g_run_mark;

// After two troubles in a row (a run that did not end normally, a reset of the
// graphics driver; also both in one run): safer graphics for this and the next
// starts, if the player wants them. Before the window opens: it may be what fails.
void offer_safer_graphics(dw4::game::Settings& settings) {
    if (g_run_mark.trouble() < 2) return;
    g_run_mark.forget_trouble();
    // (Return as well as Escape starts as before: the other choice changes
    // the player's settings, and Windows also leaves a mark when it, or the
    // Task Manager, ended a run that had no trouble.)
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Start as before"},
        {0, 1, "Start with safer graphics"}};
    SDL_MessageBoxData box{};
    box.flags = SDL_MESSAGEBOX_INFORMATION;
    box.title = "Digimon World 4 PC";
    box.message = "The last runs did not end normally, or the graphics driver was reset.\n\n"
                  "Safer graphics: a window instead of full screen, VSync on, 60 pictures per second, no anti-aliasing, no smooth "
                  "motion and the Original graphics. You can change each of them again in F1 > Settings.";
    box.numbuttons = 2;
    box.buttons = buttons;
    int chosen = 0;
    if (!SDL_ShowMessageBox(&box, &chosen)) return;
    std::cout << "graphics: after troubled runs the player chose " << (chosen == 1 ? "safer graphics\n" : "to start as before\n");
    if (chosen != 1) return;
    dw4::game::use_safer_graphics(settings);
    settings.save();
}

// The window's context: one that is lost with a reset of the graphics driver
// and says so (GL_ARB_robustness), else, where the driver refuses that, an
// ordinary one. (Not on Android: a lost context there is SDL's to notice.)
// DW4_NO_RESET_NOTIFICATION=1: an ordinary one at once.
SDL_GLContext make_context(SDL_Window* window) {
#ifndef SDL_PLATFORM_ANDROID
    static const bool off = [] {
        const char* value = std::getenv("DW4_NO_RESET_NOTIFICATION");
        return value && *value && *value != '0';
    }();
    if (!off) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_RESET_NOTIFICATION, SDL_GL_CONTEXT_RESET_LOSE_CONTEXT);
        if (SDL_GLContext context = SDL_GL_CreateContext(window)) return context;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_RESET_NOTIFICATION, SDL_GL_CONTEXT_RESET_NO_NOTIFICATION);
#endif
    return SDL_GL_CreateContext(window);
}

// `context`, current now, is the window's: whether it tells about resets.
void use_context(GameWindow& w, SDL_GLContext context) {
    w.context = context;
    w.reset_status = nullptr;
    if (!dw4::game::gl_tells_resets()) return;
    for (const char* name : {"glGetGraphicsResetStatus", "glGetGraphicsResetStatusARB", "glGetGraphicsResetStatusKHR"})
        if (!w.reset_status) w.reset_status = reinterpret_cast<unsigned(APIENTRY*)()>(SDL_GL_GetProcAddress(name));
}

// A new context in the place of a lost one, which goes; false and SDL's
// reason when there is none.
bool renew_context(GameWindow& w, int swap_interval, std::string& why) {
    const SDL_GLContext lost = w.context;
    const SDL_GLContext fresh = make_context(w.window);
    if (!fresh) {
        why = SDL_GetError();
        return false;
    }
    SDL_GL_MakeCurrent(w.window, fresh);
    SDL_GL_DestroyContext(lost);
    use_context(w, fresh);
    SDL_GL_SetSwapInterval(swap_interval);
    if (w.samples > 1 && !dw4::game::gl_is_es()) glEnable(GL_MULTISAMPLE);
    return true;
}

// DW4_TEST_GL_RESET (gl_reset.hpp; read in test runs only): the made-up
// resets still to come and the one that is going on.
struct TestResets {
    std::vector<dw4::game::ResetTest> list;
    std::optional<dw4::game::ResetTest> now;
    int asks = 0;
    bool is(dw4::game::ResetTest::Kind kind) const { return now && now->kind == kind; }
    // The next one of this frame goes (`memory`: of that kind, or of the others).
    std::optional<dw4::game::ResetTest> take(bool status_screen, int frame, bool memory) {
        for (auto it = list.begin(); it != list.end(); ++it) {
            if (it->status_screen != status_screen || frame < it->frame || (it->kind == dw4::game::ResetTest::Kind::memory) != memory) continue;
            const auto test = *it;
            list.erase(it);
            return test;
        }
        return std::nullopt;
    }
    // The answer in the driver's place; 0: the driver is asked.
    unsigned status(bool status_screen, int frame) {
        if (!now && (now = take(status_screen, frame, false))) asks = 0;
        return now && (++asks <= 2 || now->kind == dw4::game::ResetTest::Kind::stuck) ? 0x8255u : 0u; // (unknown)
    }
};
TestResets g_test_resets;

// What the guard of the window's resets needs, without the objects to make
// again and the place (rebuild, where).
dw4::game::ResetHost window_reset_host(GameWindow& w, bool status_screen, const int& frame, std::function<int()> swap_interval) {
    dw4::game::ResetHost host;
    host.status = [&w, status_screen, &frame] {
        if (const unsigned made_up = g_test_resets.status(status_screen, frame)) return made_up;
        return w.reset_status ? w.reset_status() : 0u;
    };
    host.new_context = [&w, swap_interval = std::move(swap_interval)](std::string& why) {
        if (g_test_resets.is(dw4::game::ResetTest::Kind::nocontext)) {
            why = "refused (DW4_TEST_GL_RESET)";
            return false;
        }
        return renew_context(w, swap_interval(), why);
    };
    host.now = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    host.wait = [](double seconds) { SDL_Delay(Uint32(seconds * 1000.0)); };
    host.log = [](const std::string& line) { std::cerr << line << std::endl; };
    return host;
}

// Before the game runs (each frame of a status screen, and once before the
// renderer is made): the guard, with the menus' graphics alone to make
// again. False when the driver did not come back: the window shows nothing
// any more, and the game cannot start.
bool keep_window_context(GameWindow& w) {
    if (w.gone) return false;
    static int frame = 0;
    ++frame;
    static dw4::game::ResetHost host = [&w] {
        auto h = window_reset_host(w, true, frame, [&w] { return w.swap_interval; });
        h.rebuild = [] {
            if (g_test_resets.is(dw4::game::ResetTest::Kind::noshader)) throw std::runtime_error("shader: refused (DW4_TEST_GL_RESET)");
            dw4::game::restart_menu_graphics();
        };
        h.where = [] { return "a screen before the game (" + dw4::game::local_time_text() + ")"; };
        return h;
    }();
    const auto outcome = w.reset_guard.check(host);
    g_test_resets.now.reset();
    if (outcome != dw4::game::ResetGuard::Outcome::none) g_run_mark.note_reset();
    if (outcome != dw4::game::ResetGuard::Outcome::ended) return true;
    SDL_GL_MakeCurrent(w.window, nullptr);
    w.gone = true;
    return false;
}

// DW4_TEST_CONTEXT_LOSS (a test switch, presentation only): a comma list of
// frame numbers and the word "background". At each frame of a test run the
// game does what SDL does after a lost context (run(): a new context made
// current, the old one destroyed, SDL_EVENT_RENDER_DEVICE_RESET pushed; any
// platform). "background" (Android): every time the game comes back from
// the background its EGL context is destroyed first, so SDL itself finds
// it lost (context_loss_test_watch). Read when used (Android's --env sets
// it after the start).
struct ContextLossTest {
    std::vector<int> frames;
    bool background = false;
};
ContextLossTest context_loss_test() {
    ContextLossTest test;
    const char* list = std::getenv("DW4_TEST_CONTEXT_LOSS");
    if (!list) return test;
    std::string_view rest(list);
    while (!rest.empty()) {
        const auto comma = rest.find(',');
        const std::string_view item = rest.substr(0, comma);
        rest = comma == std::string_view::npos ? std::string_view() : rest.substr(comma + 1);
        if (item == "background") {
            test.background = true;
            continue;
        }
        int frame = 0;
        const auto [end, error] = std::from_chars(item.data(), item.data() + item.size(), frame);
        if (error == std::errc() && end == item.data() + item.size()) test.frames.push_back(frame);
    }
    std::sort(test.frames.begin(), test.frames.end());
    return test;
}

#ifdef SDL_PLATFORM_ANDROID
// A lost OpenGL context: SDL makes a new one current before it sends
// SDL_EVENT_RENDER_DEVICE_RESET (SDL_androidevents.c), the window keeps that
// handle (run() destroys it at the end). The GL objects: host_event and
// status_frame.
bool SDLCALL context_reset_watch(void*, SDL_Event* event) {
    if (event->type == SDL_EVENT_RENDER_DEVICE_RESET && g_game_window.window)
        if (SDL_GLContext current = SDL_GL_GetCurrentContext()) g_game_window.context = current;
    return true;
}

// DW4_TEST_CONTEXT_LOSS=background (context_loss_test; Android's --env in
// dw4args, docs/ANDROID.md "Robustness"): every time the game comes back
// from the background its OpenGL context is destroyed first (EGL's own
// eglDestroyContext; SDL let go of it on the way into the background), so
// SDL cannot make it current again, makes a new one and sends
// SDL_EVENT_RENDER_DEVICE_RESET (SDL_androidevents.c,
// android_egl_context_restore): the path of a device that lost the context.
// Read when the game comes back (--env sets it after the start).
bool SDLCALL context_loss_test_watch(void*, SDL_Event* event) {
    if (event->type != SDL_EVENT_WILL_ENTER_FOREGROUND || !g_game_window.context) return true;
    if (!context_loss_test().background) return true;
    const EGLDisplay display = static_cast<EGLDisplay>(SDL_EGL_GetCurrentDisplay());
    const bool destroyed = display != EGL_NO_DISPLAY && eglDestroyContext(display, static_cast<EGLContext>(g_game_window.context)) == EGL_TRUE;
    if (destroyed) std::printf("lifecycle: test: the OpenGL context destroyed in the background (DW4_TEST_CONTEXT_LOSS)\n");
    else std::printf("lifecycle: test: the OpenGL context could not be destroyed (EGL error 0x%x)\n", unsigned(eglGetError()));
    std::fflush(stdout);
    return true;
}
#endif

// Opens the window once (SDL's video must be started); test runs open it
// hidden at 1280x960 (DW4_WINDOW, DW4_WIDESCREEN; DW4_DEV_SETTINGS /
// DW4_DEV_WINDOW: the settings' window).
GameWindow& open_game_window(bool test_run, bool dev_window, dw4::game::Settings& settings) {
    if (g_game_window.window) return g_game_window;
    auto& w = g_game_window;
#ifdef SDL_PLATFORM_ANDROID
    // OpenGL ES 3.0 (gl_renderer.cpp's GLES path) on an RGBA8 surface (the
    // kept picture's blit needs its texture's format).
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#endif
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    Uint64 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE;
    if (test_run) flags |= SDL_WINDOW_HIDDEN;
#ifdef SDL_PLATFORM_ANDROID
    // The whole screen without the status and navigation bars (SDL's
    // immersive window style; DW4Activity keeps it so).
    flags |= SDL_WINDOW_FULLSCREEN;
#endif
    // Multisampling is chosen with the window (settings.ini msaa, read at
    // start-up); without support the window opens without it.
    // Test runs: none unless DW4_MSAA=n (screenshots at a player's settings);
    // with DW4_DEV_SETTINGS / DW4_DEV_WINDOW the settings' msaa.
    const int msaa = test_run && !dev_window
                         ? (std::getenv("DW4_MSAA") ? std::atoi(std::getenv("DW4_MSAA")) : 0)
                         : settings.msaa;
    w.samples_asked = msaa;
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, msaa > 1 ? 1 : 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, msaa > 1 ? msaa : 0);
    // Test runs ignore settings.ini: 1280x960 unless DW4_WINDOW=WxH, 4:3
    // unless DW4_WIDESCREEN=1.
    // (DW4_DEV_SETTINGS / DW4_DEV_WINDOW: the settings' window.)
    int window_width = test_run && !dev_window ? 1280 : settings.width;
    int window_height = test_run && !dev_window ? 960 : settings.height;
    if (test_run && !dev_window) {
        if (const char* size = std::getenv("DW4_WINDOW")) std::sscanf(size, "%dx%d", &window_width, &window_height);
        settings.widescreen = std::getenv("DW4_WIDESCREEN") != nullptr;
    }
#if defined(DW4_LOCAL_TEST_ONLY)
    constexpr auto window_title = "Digimon World 4 PC - LOCAL TEST";
#else
    constexpr auto window_title = "Digimon World 4 PC";
#endif
    w.window = SDL_CreateWindow(window_title, window_width, window_height, flags);
    w.context = w.window ? make_context(w.window) : nullptr;
    // A level the GPU does not have (8x on the AYN Thor's Adreno 740, which
    // has 4x): the next lower one, down to none.
    for (int samples = msaa / 2; !w.context && msaa > 1; samples /= 2) {
        if (w.window) SDL_DestroyWindow(w.window);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, samples > 1 ? 1 : 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, samples > 1 ? samples : 0);
        w.window = SDL_CreateWindow(window_title, window_width, window_height, flags);
        w.context = w.window ? make_context(w.window) : nullptr;
        if (w.context) std::printf("window: %dx anti-aliasing is not offered here; %dx instead\n", msaa, samples > 1 ? samples : 0);
        if (samples <= 1) break;
    }
    if (!w.window || !w.context) {
        // No half-open window stays behind (the next call would return it
        // without a context): the same error again at the next attempt.
        const std::string error = SDL_GetError();
        if (w.window) SDL_DestroyWindow(w.window);
        w.window = nullptr;
        w.context = nullptr;
        throw std::runtime_error(error);
    }
    SDL_GL_MakeCurrent(w.window, w.context);
    use_context(w, w.context);
#ifdef SDL_PLATFORM_WIN32
    g_run_mark.watch(SDL_GetPointerProperty(SDL_GetWindowProperties(w.window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
#endif
#ifdef SDL_PLATFORM_ANDROID
    SDL_AddEventWatch(context_reset_watch, nullptr);
    SDL_AddEventWatch(context_loss_test_watch, nullptr);
#endif
    w.swap_interval = test_run || !settings.vsync ? 0 : 1;
    SDL_GL_SetSwapInterval(w.swap_interval);
    if (!test_run && settings.fullscreen) SDL_SetWindowFullscreen(w.window, true);
    SDL_GL_GetAttribute(SDL_GL_MULTISAMPLESAMPLES, &w.samples);
    // (OpenGL ES has no switch: multisampling follows the surface.)
    if (w.samples > 1 && !dw4::game::gl_is_es()) glEnable(GL_MULTISAMPLE);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::StyleColorsDark();
    ImGui_ImplSDL3_InitForOpenGL(w.window, w.context);
    dw4::game::install_text_input_hook();
    ImGui_ImplOpenGL3_Init(dw4::game::gl_is_es() ? "#version 300 es" : "#version 330");
    // The menus keep ImGui's own font (the first one added is the
    // default); the overhead name tags take a bold system face when
    // there is one (Segoe UI Bold, Arial Bold: readable over any
    // background at their small size), else ImGui's scalable one.
    auto& fonts = *ImGui::GetIO().Fonts;
    ImFont* pixel_font = fonts.AddFontDefaultBitmap(); // what ImGui picks on its own at this size (13 px)
    // (The menus above 1x: ImGui's scalable font, update_ui_scale.)
    dw4::game::set_ui_fonts(pixel_font, fonts.AddFontDefaultVector());
    if (const char* windows = std::getenv("WINDIR"))
        for (const char* face : {"segoeuib.ttf", "arialbd.ttf"}) {
            const auto file = std::filesystem::path(windows) / "Fonts" / face;
            std::error_code error;
            if (!w.tag_font && std::filesystem::is_regular_file(file, error)) w.tag_font = fonts.AddFontFromFileTTF(file.string().c_str(), 18.0f);
        }
    if (!w.tag_font) w.tag_font = fonts.AddFontDefaultVector();
    // The online screens and chat use a medium weight where available.
    // Rasterise at the display size, including on the Thor's lower screen.
    if (const char* windows = std::getenv("WINDIR"))
        for (const char* face : {"seguisb.ttf", "segoeui.ttf", "arial.ttf"}) {
            const auto file = std::filesystem::path(windows) / "Fonts" / face;
            std::error_code error;
            if (!w.body_font && std::filesystem::is_regular_file(file, error)) w.body_font = fonts.AddFontFromFileTTF(file.string().c_str(), 18.0f);
        }
#ifdef SDL_PLATFORM_ANDROID
    for (const char* file : {"/system/fonts/Roboto-Medium.ttf", "/system/fonts/Roboto-Regular.ttf"}) {
        std::error_code error;
        if (!w.body_font && std::filesystem::is_regular_file(file, error)) w.body_font = fonts.AddFontFromFileTTF(file, 18.0f);
    }
#endif
    if (!w.body_font) w.body_font = fonts.AddFontDefaultVector();
    dw4::game::update_ui_scale(w.window, settings, test_run);
    dw4::game::request_frame_rate(settings);
    return w;
}

// DW4_GL_CHECK=1 (the renderer's switch, docs/ANDROID.md): the GL errors the
// status screens raise (the first start's copy and conversion, the LAN
// lobby: no renderer exists yet, whose check counts the game's frames), read
// after every frame of theirs; the first 20 logged, the totals when a screen
// ends ("status screen: GL error check (SCREEN): N errors in M frames").
struct StatusGlCheck {
    int on = -1; // (read at the first frame: Android's --env sets it after the start)
    std::uint64_t frames = 0, errors = 0;
    bool active() {
        if (on < 0) {
            const char* value = std::getenv("DW4_GL_CHECK");
            on = value && *value && *value != '0' ? 1 : 0;
        }
        return on == 1;
    }
    void frame() {
        if (!active()) return;
        ++frames;
        for (int i = 0; i < 8; ++i) {
            const GLenum error = glGetError();
            if (error == GL_NO_ERROR) break;
            if (++errors <= 20) std::cerr << "status screen: GL error 0x" << std::hex << error << std::dec << " (frame " << frames << ")\n";
        }
    }
    void report(const std::string& screen) {
        if (active()) std::cout << "status screen: GL error check (" << screen << "): " << errors << " errors in " << frames << " frames\n";
    }
};
StatusGlCheck g_status_gl;

// One frame of a screen in the game window before the game runs (the first
// start's copy or conversion, the LAN lobby): a panel with the lines, a
// progress bar when progress >= 0, and a Cancel button. False once the
// player cancels or closes the window. (After a reset of the graphics driver
// that did not come back, w.gone: only the window's closing is read.)
bool status_frame(GameWindow& w, const char* title, const std::vector<std::string>& lines, double progress) {
    bool keep = true;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        ImGui_ImplSDL3_ProcessEvent(&event);
        if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) keep = false;
        // Android's lost OpenGL context during the first start or the LAN
        // lobby (no renderer yet): ImGui's GL objects again. (No exception
        // may leave: a worker thread runs beside most of these screens.)
        if (event.type == SDL_EVENT_RENDER_DEVICE_RESET && !w.gone) {
            std::cout << "lifecycle: the OpenGL context was recreated (status screen)\n";
            try {
                dw4::game::restart_menu_graphics();
            } catch (const std::exception& error) {
                std::cerr << "lifecycle: the graphics could not be made again: " << error.what() << '\n';
                w.gone = true;
            }
        }
    }
    // (The PC's: a reset of the graphics driver.)
    if (!keep_window_context(w)) return keep;
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(display.x - dw4::game::ui_px(32.0f), dw4::game::ui_px(560.0f)), 0.0f), ImGuiCond_Always);
    ImGui::Begin(title, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
    for (const auto& line : lines) ImGui::TextWrapped("%s", line.c_str());
    if (progress >= 0.0) ImGui::ProgressBar(float(std::clamp(progress, 0.0, 1.0)), ImVec2(-1.0f, 0.0f));
    if (ImGui::Button("Cancel")) keep = false;
    ImGui::End();
    ImGui::Render();
    int width = 0, height = 0;
    SDL_GetWindowSizeInPixels(w.window, &width, &height);
    glViewport(0, 0, width, height);
    glClearColor(24.0f / 255.0f, 28.0f / 255.0f, 40.0f / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    SDL_GL_SwapWindow(w.window);
    g_status_gl.frame();
    return keep;
}

// A long job (the worker) with its progress shown in the game window until
// it ends; the player's Cancel sets `cancel`. Without a window it only waits.
void show_progress(GameWindow* w, const char* title, const std::string& line, std::atomic<double>& progress, std::atomic<bool>& cancel,
                   std::atomic<bool>& done) {
    while (!done.load()) {
        if (w) {
            if (!status_frame(*w, title, {line}, progress.load())) cancel.store(true);
        } else {
            SDL_Event event;
            while (SDL_PollEvent(&event))
                if (event.type == SDL_EVENT_QUIT) cancel.store(true);
        }
        SDL_Delay(16);
    }
    if (w) g_status_gl.report(line);
}

// An RVZ image becomes a plain disc image once, in data/ next to the program
// (the game window shows the progress when `ui` is set, Cancel or closing it
// cancels). Returns the problem.
std::string prepare_rvz(const std::filesystem::path& rvz, const std::filesystem::path& iso, dw4::game::Settings* ui) {
    std::atomic<double> progress{0.0};
    std::atomic<bool> cancel{false}, done{false};
    std::string result;
    std::thread worker([&] {
        result = dw4::game::convert_rvz(rvz, iso, &progress, &cancel);
        done.store(true);
    });
    GameWindow* window = nullptr;
    if (ui && SDL_Init(SDL_INIT_VIDEO)) {
        try {
            window = &open_game_window(false, false, *ui);
        } catch (const std::exception&) {
            window = nullptr;
        }
    }
    show_progress(window, "Digimon World 4 PC", "Preparing the game data from the RVZ image (once)...", progress, cancel, done);
    worker.join();
    return result;
}

// The first start's picker got a PlayStation 2 image (docs/L10N_PS2.md 8):
// the European release's official German, Spanish and Italian text can be
// imported from it at once (the packs land in data/lang of the game's
// folder); the game data itself is still the GameCube disc, which the picker
// asks for next. Another PS2 disc of the game (the US release) is named.
// False: not a PS2 image of the game (the caller checks it as game data).
// (`chosen` goes to SDL as UTF-8: path::string() is the ANSI code page on
// Windows, which SDL_IOFromFile cannot open for a name like "JÃ¼rgen".)
bool offer_pal_import(const std::filesystem::path& chosen, dw4::game::Settings& settings) {
    namespace pal = dw4::i18n::pal;
    pal::Identified id;
    std::string source;
    try {
        source = dw4::i18n::path_to_utf8(chosen);
        id = pal::identify(dw4::game::sdl_image_reader(source));
    } catch (const std::exception&) {
        return false;
    }
    if (id.kind == pal::ImageKind::ps2_other && id.dw4) {
        const std::string text = id.message + "\n\nThe game itself plays the GameCube USA disc (GDJEB2): choose that one.";
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Digimon World 4 PC", text.c_str(), nullptr);
        return true;
    }
    if (id.kind != pal::ImageKind::ps2_pal) return false;
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Import the text"},
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Not now"},
    };
    const SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION, nullptr, "Digimon World 4 PC",
                                 "This is the European PlayStation 2 disc of Digimon World 4 (SLES-53405). The game plays the "
                                 "GameCube USA disc, which you choose next. This disc's official German, Spanish and Italian "
                                 "text can be imported now as extra languages (F1 > Settings > Language; also later from there).",
                                 2, buttons, nullptr};
    int choice = 0;
    if (!SDL_ShowMessageBox(&box, &choice) || choice != 1) return true;
    dw4::game::PalImportPaths paths;
    const auto root = dw4::game::app_root().empty() ? std::filesystem::path(".") : dw4::game::app_root();
    paths.lang_root = root / "lang";
    paths.out_root = root / "data" / "lang";
#if defined(SDL_PLATFORM_ANDROID) && !defined(DW4_ANDROID_DET)
    dw4::game::install_bundled_language_packs(paths.lang_root);
#endif
    std::atomic<float> progress{0.0f};
    std::atomic<double> shown{0.0};
    std::atomic<bool> cancel{false}, done{false};
    std::string message;
    bool ok = false;
    std::thread worker([&] {
        try {
            message = dw4::game::describe_pal_import(dw4::game::run_pal_import(source, paths, &progress, &cancel));
            ok = true;
        } catch (const std::exception& error) {
            message = error.what();
        }
        done.store(true);
    });
    GameWindow* window = nullptr;
    try {
        window = &open_game_window(false, false, settings);
    } catch (const std::exception&) {
        window = nullptr;
    }
    std::thread mirror([&] {
        while (!done.load()) {
            shown.store(progress.load());
            SDL_Delay(50);
        }
    });
    show_progress(window, "Digimon World 4 PC", "Reading the PAL disc's text (once)...", shown, cancel, done);
    worker.join();
    mirror.join();
    std::cout << "pal import: " << message << '\n';
    SDL_ShowSimpleMessageBox(ok ? SDL_MESSAGEBOX_INFORMATION : SDL_MESSAGEBOX_ERROR, "Digimon World 4 PC",
                             (message + (ok ? "\n\nNow choose the GameCube USA disc." : "")).c_str(), nullptr);
    return true;
}

// RVZ data: the converted image next to the program, converting it first
// when needed (`ui`: shown in the game window). Other paths come back
// unchanged.
std::filesystem::path resolve_rvz(const std::filesystem::path& path, std::string& problem, dw4::game::Settings* ui = nullptr) {
    if (!dw4::game::is_rvz(path)) return path;
    const std::filesystem::path base = dw4::game::app_root();
    const auto iso = base / "data" / (path.stem().string() + ".iso");
    std::error_code error;
    if (std::filesystem::is_regular_file(iso, error)) return iso;
    problem = prepare_rvz(path, iso, ui);
    return problem.empty() ? iso : std::filesystem::path();
}

#ifdef SDL_PLATFORM_ANDROID
// Android's first start (docs/ANDROID.md, The disc): the image the player
// chose in the system's file picker (a content:// URI, which SDL_IOFromFile
// opens; a debug build's --import-disc takes a plain path the same way) is
// copied once into data/ of the app's folder, an RVZ image converted to
// ISO on the way (the RVZ copy removed after). The game reads data/dw4.iso
// from then on. Returns it, or empty and the problem.
std::filesystem::path import_disc(const std::string& source, dw4::game::Settings& settings, std::string& problem) {
    SDL_IOStream* in = SDL_IOFromFile(source.c_str(), "rb");
    if (!in) {
        problem = std::string("The chosen file cannot be read: ") + SDL_GetError();
        return {};
    }
    // The head first: a wrongly chosen file stops here, before a copy of its
    // whole size. An ISO: the game id at 0, the GameCube magic at 0x1C. An
    // RVZ: "RVZ\x01", the ISO's and its own size at 0x24 / 0x2C, the disc's
    // header at 0x58 (rvz.cpp).
    std::array<unsigned char, 0x80> head{};
    std::size_t head_size = 0;
    while (head_size < head.size()) {
        const std::size_t got = SDL_ReadIO(in, head.data() + head_size, head.size() - head_size);
        if (got == 0) break;
        head_size += got;
    }
    auto be32 = [&](std::size_t at) {
        return (Uint32(head[at]) << 24) | (Uint32(head[at + 1]) << 16) | (Uint32(head[at + 2]) << 8) | Uint32(head[at + 3]);
    };
    auto be64 = [&](std::size_t at) { return (Uint64(be32(at)) << 32) | be32(at + 4); };
    const bool rvz = head_size == head.size() && std::memcmp(head.data(), "RVZ\x01", 4) == 0;
    const std::size_t disc_at = rvz ? 0x58 : 0;
    if (head_size < head.size() || be32(disc_at + 0x1C) != 0xC2339F3Du) {
        SDL_CloseIO(in);
        problem = "The chosen file is not a GameCube disc image (ISO) or RVZ image.\n\nWIA, CISO and NKit images can be converted to "
                  "ISO or RVZ in Dolphin (right-click the game > Convert File...).";
        return {};
    }
    if (const std::string id(reinterpret_cast<const char*>(head.data() + disc_at), 6);
        id != "GDJEB2" || head[disc_at + 6] != 0 || head[disc_at + 7] != 0) {
        SDL_CloseIO(in);
        problem = "This disc is " + id + " (revision " + std::to_string(int(head[disc_at + 7])) +
                  "), not Digimon World 4 USA (GDJEB2, revision 0).";
        return {};
    }
    // The copy's size; a provider that streams through a pipe has none: an
    // RVZ names its own, an ISO is a whole GameCube disc.
    Sint64 size = SDL_GetIOSize(in);
    if (size <= 0) size = rvz ? Sint64(be64(0x2C)) : Sint64(1459978240);
    const auto folder = dw4::game::app_root() / "data";
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    // Room for the copy (and an RVZ's converted ISO next to it) plus a margin.
    if (const auto space = std::filesystem::space(folder, error); !error) {
        const Uint64 needed = Uint64(size) + (rvz ? be64(0x24) : 0) + (Uint64(64) << 20);
        if (space.available < needed) {
            SDL_CloseIO(in);
            problem = "There is not enough free space for the game data: " + std::to_string(needed >> 20) + " MB needed, " +
                      std::to_string(space.available >> 20) + " MB free.";
            return {};
        }
    }
    error.clear();
    // Back to the start; a provider that cannot seek (a pipe) gets the head
    // written first and the rest copied after it.
    const bool rewound = SDL_SeekIO(in, 0, SDL_IO_SEEK_SET) == 0;
    const auto image = folder / "dw4.iso";
    const auto copy = folder / (rvz ? "dw4.rvz.part" : "dw4.iso.part");
    std::cout << "import: " << source << " (" << size << " bytes, " << (rvz ? "RVZ" : "disc image") << ") -> " << image.string() << '\n';
    GameWindow* window = nullptr;
    if (SDL_Init(SDL_INIT_VIDEO)) {
        try {
            window = &open_game_window(false, false, settings);
        } catch (const std::exception& failed) {
            std::cerr << "import: no window (" << failed.what() << ")\n";
        }
    }
    std::atomic<double> progress{0.0};
    std::atomic<bool> cancel{false}, done{false};
    std::thread worker([&] {
        std::ofstream out(copy, std::ios::binary | std::ios::trunc);
        std::vector<char> buffer(std::size_t(4) << 20);
        Sint64 total = 0;
        if (!rewound) {
            out.write(reinterpret_cast<const char*>(head.data()), std::streamsize(head_size));
            total = Sint64(head_size);
        }
        for (;;) {
            if (cancel.load()) {
                problem = "Cancelled.";
                break;
            }
            const std::size_t got = SDL_ReadIO(in, buffer.data(), buffer.size());
            if (got == 0) {
                if (SDL_GetIOStatus(in) != SDL_IO_STATUS_EOF) problem = std::string("Reading the chosen file failed: ") + SDL_GetError();
                break;
            }
            out.write(buffer.data(), std::streamsize(got));
            if (!out) {
                problem = "Writing " + copy.string() + " failed (is there enough free space?).";
                break;
            }
            total += Sint64(got);
            if (size > 0) progress.store(std::min(1.0, double(total) / double(size)));
        }
        done.store(true);
    });
    show_progress(window, "Digimon World 4 PC", rvz ? "Copying the RVZ image into the game's folder (once)..." : "Copying the disc image into the game's folder (once)...",
                  progress, cancel, done);
    worker.join();
    SDL_CloseIO(in);
    if (problem.empty() && rvz) {
        const auto converted = folder / "dw4.iso.part";
        progress.store(0.0);
        done.store(false);
        std::thread converter([&] {
            problem = dw4::game::convert_rvz(copy, converted, &progress, &cancel);
            done.store(true);
        });
        show_progress(window, "Digimon World 4 PC", "Preparing the game data from the RVZ image (once)...", progress, cancel, done);
        converter.join();
        std::filesystem::remove(copy, error);
        if (problem.empty()) std::filesystem::rename(converted, image, error);
        else std::filesystem::remove(converted, error);
    } else if (problem.empty()) {
        std::filesystem::rename(copy, image, error);
    }
    if (problem.empty() && error) problem = "Moving the copy to " + image.string() + " failed: " + error.message();
    if (!problem.empty()) {
        std::filesystem::remove(copy, error);
        return {};
    }
    // The copy checked like any game data; an unusable one does not stay.
    if (problem = check_game_data(image); !problem.empty()) {
        std::filesystem::remove(image, error);
        return {};
    }
    return image;
}
#endif

// First start without game data: ask for the disc image or extraction folder.
// (Android: a disc image only, SDL has no folder picker there; the result is
// a content:// URI, import_disc copies it.)
std::filesystem::path choose_game_data() {
    if (!SDL_Init(SDL_INIT_VIDEO)) return {};
#ifdef SDL_PLATFORM_ANDROID
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Disc image..."},
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"},
    };
    const SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION, nullptr, "Digimon World 4 PC",
                                 "Choose your Digimon World 4 (USA) disc image (.iso / .gcm, or Dolphin's .rvz). "
                                 "It is copied into the game's folder once (an .rvz converted), so the picked "
                                 "file can go afterwards.",
                                 2, buttons, nullptr};
#else
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Disc image..."},
        {0, 2, "Extracted folder..."},
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"},
    };
    const SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION, nullptr, "Digimon World 4 PC",
                                 "Choose your Digimon World 4 (USA) game data: a disc image (.iso / .gcm, or "
                                 "Dolphin's .rvz, converted once) or a Dolphin extraction folder. The choice is "
                                 "saved in settings.ini.",
                                 3, buttons, nullptr};
#endif
    int choice = 0;
    if (!SDL_ShowMessageBox(&box, &choice) || choice == 0) return {};
    // The dialog may answer from another thread.
    struct Result {
        std::atomic<bool> done{false};
        std::filesystem::path path;
    } result;
    const SDL_DialogFileCallback callback = [](void* user, const char* const* files, int) {
        auto* r = static_cast<Result*>(user);
        if (files && files[0]) r->path = std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(files[0])));
        r->done.store(true);
    };
#ifdef SDL_PLATFORM_ANDROID
    // ("*": Android's picker knows no MIME type for .rvz / .gcm and would hide them.)
    static const SDL_DialogFileFilter filters[] = {{"All files", "*"}};
    std::cout << "first start: the file picker\n";
    SDL_ShowOpenFileDialog(callback, &result, nullptr, filters, 1, nullptr, false);
#else
    static const SDL_DialogFileFilter filters[] = {{"GameCube disc image", "iso;gcm;rvz"}, {"All files", "*"}};
    if (choice == 1) SDL_ShowOpenFileDialog(callback, &result, nullptr, filters, 2, nullptr, false);
    else SDL_ShowOpenFolderDialog(callback, &result, nullptr, nullptr, false);
#endif
    while (!result.done.load()) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {}
        SDL_Delay(10);
    }
    return result.path;
}

using dw4::game::KeyCapture;

// A save state: the snapshot of the running stage's load and the controller
// input of every step since; loading replays them on a new engine.
// One logged step: the controllers and whether a picture was drawn after it
// (the loading screens run on the drawing clock, as on the original).
struct LoggedStep {
    std::array<dw4::engine::PadSample, 4> pads;
    bool drawn{};
    bool legacy_controls{};
    bool travel{}; // the lobby fast travel could open in it (travel_host.hpp)
    bool repairs = true; // false: a game up to 0.56.0 made it (Engine::repairs)
    bool rules_071 = true;
    std::uint8_t form_page{};
};

struct SaveState {
    dw4::engine::StageSnapshot snapshot;
    bool load_step_drawn{}; // a picture followed the step that started the stage load
    std::vector<LoggedStep> inputs;
    std::uint64_t fingerprint{};
    int frame{};
    dw4::game::RandomizerLog randomizer;
    dw4::game::gear_book::History equipment;
};

// Save state files (saves/states/state<N>.dw4state next to the program):
// "DW4STATE", version, the snapshot bytes, then the logged steps.
// v2 keeps the size of v1's drawn byte. Bit 1 marks a step originally
// recorded before weapon cycling, even after loading and saving again.
// v3 only for what 0.3.1 could not replay (travel_host.hpp).
// v4 appends any in-stage bond changes after the frame number.
constexpr std::uint32_t kStateFileRunChanges = 4;
// Only stages with an offline equipment change need v5. It records
// the equipped slots for replay, never the player's local preset files.
constexpr std::uint32_t kStateFileEquipment = 5;
using dw4::game::kStateFileTravel;
using dw4::game::kStepRepairs;
using dw4::game::kStepTravel;

bool write_state_file(const std::filesystem::path& path, const SaveState& state) {
    std::vector<std::uint8_t> out;
    dw4::engine::StateArchive a(out);
    std::array<char, 8> magic{'D', 'W', '4', 'S', 'T', 'A', 'T', 'E'};
    a.io(magic);
    std::uint32_t version = dw4::game::state_file_version(
        std::any_of(state.inputs.begin(), state.inputs.end(), [](const LoggedStep& step) { return step.travel; }), state.snapshot.point_no);
    if (!state.randomizer.changes.empty()) version = kStateFileRunChanges;
    if (!state.equipment.empty()) version = kStateFileEquipment;
    a.io(version);
    auto snapshot = dw4::engine::encode_snapshot(state.snapshot);
    a.io(snapshot);
    bool drawn = state.load_step_drawn;
    a.io(drawn);
    std::uint32_t count = std::uint32_t(state.inputs.size());
    a.io(count);
    for (auto step : state.inputs) {
        for (auto& pad : step.pads) {
            a.io(pad.connected);
            a.io(pad.left.x);
            a.io(pad.left.y);
            a.io(pad.right.x);
            a.io(pad.right.y);
            a.io(pad.buttons);
        }
        std::uint8_t flags = (step.drawn ? 1 : 0) | (step.legacy_controls ? 2 : 0) | (step.travel ? kStepTravel : 0) |
                             (step.repairs ? kStepRepairs : 0) | (step.rules_071 ? dw4::game::kStepRules071 : 0) |
                             dw4::game::FormNotices::step_bits(step.form_page);
        a.io(flags);
    }
    std::uint64_t fingerprint = state.fingerprint;
    a.io(fingerprint);
    std::int32_t frame = state.frame;
    a.io(frame);
    bool has_run = !state.randomizer.changes.empty();
    if (version == kStateFileEquipment) a.io(has_run);
    if (has_run) {
        auto log = state.randomizer;
        log.io(a, state.inputs.size());
    }
    if (version == kStateFileEquipment) {
        auto equipment = state.equipment;
        dw4::game::gear_book::archive(a, equipment, count);
    }
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
    return bool(file);
}

std::optional<SaveState> read_state_file(const std::filesystem::path& path, std::string* reason = nullptr) {
    if (reason) reason->clear();
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::nullopt;
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)), {});
    try {
        dw4::engine::StateArchive a{std::span<const std::uint8_t>(bytes)};
        std::array<char, 8> magic{};
        a.io(magic);
        std::uint32_t version = 0;
        a.io(version);
        if (std::string(magic.data(), 8) != "DW4STATE" || version < 1 || version > kStateFileEquipment) return std::nullopt;
        SaveState state;
        std::vector<std::uint8_t> snapshot;
        a.io(snapshot);
        state.snapshot = dw4::engine::decode_snapshot(snapshot);
        a.io(state.load_step_drawn);
        std::uint32_t count = 0;
        a.io(count);
        if (count > bytes.size()) return std::nullopt;
        state.inputs.resize(count);
        for (auto& step : state.inputs) {
            for (auto& pad : step.pads) {
                a.io(pad.connected);
                a.io(pad.left.x);
                a.io(pad.left.y);
                a.io(pad.right.x);
                a.io(pad.right.y);
                a.io(pad.buttons);
            }
            std::uint8_t flags = 0;
            a.io(flags);
            step.drawn = (flags & 1) != 0;
            step.legacy_controls = version == 1 || (flags & 2) != 0;
            step.travel = version >= kStateFileTravel && (flags & kStepTravel) != 0;
            step.repairs = (flags & kStepRepairs) != 0;
            step.rules_071 = (flags & dw4::game::kStepRules071) != 0;
            step.form_page = dw4::game::FormNotices::step_page(flags);
        }
        a.io(state.fingerprint);
        std::int32_t frame = 0;
        a.io(frame);
        state.frame = frame;
        if (version >= kStateFileRunChanges) {
            if (state.snapshot.online.enabled) return std::nullopt;
            bool has_run = true;
            if (version == kStateFileEquipment) a.io(has_run);
            if (has_run) state.randomizer.io(a, state.inputs.size());
            if (version == kStateFileEquipment) {
                dw4::game::gear_book::archive(a, state.equipment, count);
                if (state.equipment.empty()) return std::nullopt;
            }
            if (!a.at_end()) return std::nullopt;
        }
        return state;
    } catch (const std::exception& e) {
        if (reason && std::string_view(e.what()) == dw4::engine::kNewerState) *reason = e.what();
        return std::nullopt;
    }
}

// Online co-op card handling (save_store.hpp): a machine shares only the DW4
// save of its slot A (never the card's other files); every machine plays
// from a session copy of the shared cards, and the owner's save goes back
// at the end.
using dw4::game::session_card;
using dw4::game::write_session_card;

// The names of a session card's files for the log ("-" when none).
std::string card_names(const std::vector<dw4::game::CardFile>& files) {
    std::string names;
    for (const auto& file : files) names += (names.empty() ? "" : ",") + file.name;
    return names.empty() ? "-" : names;
}

// The program's folder ("" when unknown); on Android the app's external
// files folder (app_paths.hpp).
std::filesystem::path program_dir() { return dw4::game::app_root(); }

// The online account's achievements of a room (online_achievements.hpp):
// their own HTTPS worker with the room's login, the account's profile in
// saves/online/<account>/achievements.dat (test runs: DW4_ONLINE_PROFILE,
// else none).
std::unique_ptr<dw4::game::OnlineAchievements> make_online_achievements(dw4::game::OnlineRun& online, bool created, bool test_run,
                                                                        const std::filesystem::path& online_folder) {
    const auto& room = online.room();
    if (room.role == "tester") return {}; // No account achievements or statistics uploads for balance tests.
    auto worker = std::make_unique<dw4::game::online::HttpWorker>(room.endpoint, std::string("DW4_PC/") + DW4_PC_VERSION);
    worker->set_token(room.token);
    dw4::game::OnlineAchievementConfig config;
    // (Round I1a: the server takes the world context from the relay, 19.8.9.)
    config.room_code = "world";
    config.owner_hint = created;
    config.room_interval = 0; // (no room to ask: the session's facts, set_world_facts)
    config.randomizer = room.settings.randomizer();
    config.box = room.box;
    config.character = room.character;
    if (const auto* character = online.character()) config.saved_play_seconds = character->play_seconds();
    config.protocol = int(dw4::game::kOnlineProtocol);
    config.client_version = DW4_PC_VERSION;
    std::string account;
    for (const char c : room.account) account += std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' ? char(std::tolower(c)) : '_';
    if (!test_run && !account.empty()) config.profile_file = online_folder / account / "achievements.dat";
    else if (const char* file = std::getenv("DW4_ONLINE_PROFILE"); test_run && file && *file) config.profile_file = file;
    return std::make_unique<dw4::game::OnlineAchievements>(std::make_unique<dw4::game::online::achievements::HttpQueue>(std::move(worker)),
                                                           std::move(config));
}

// The import preview: one line per box of the save in `source`.
std::vector<std::string> import_preview(const dw4::save::ImportSource& source) {
    std::vector<std::string> lines;
    const auto boxes = dw4::save::summarize_save(source.gci);
    if (!boxes) return lines;
    for (std::size_t i = 0; i < boxes->size(); ++i) lines.push_back("box " + std::to_string(i + 1) + ": " + dw4::save::describe_box((*boxes)[i]));
    return lines;
}

// The game data identity peers compare (catalog paths and locations).
std::uint64_t data_hash(const dw4::MountedResources& resources) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    auto mix = [&](const void* data, std::size_t size) {
        const auto* bytes = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < size; ++i) {
            h ^= bytes[i];
            h *= 0x100000001b3ull;
        }
    };
    for (const auto& archive : resources.catalog().archives) mix(&archive.declared_entries, sizeof archive.declared_entries);
    // Mods change the data: their file names and sizes count.
    for (const auto& folder : resources.overrides()) {
        std::vector<std::string> files;
        std::error_code error;
        for (auto it = std::filesystem::recursive_directory_iterator(folder, error);
             !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error))
            if (it->is_regular_file(error))
                files.push_back(std::filesystem::relative(it->path(), folder, error).generic_string() + ":" +
                                std::to_string(it->file_size(error)));
        std::sort(files.begin(), files.end());
        for (const auto& file : files) mix(file.data(), file.size());
    }
    for (const auto& resource : resources.catalog().resources) {
        mix(resource.logical_path.data(), resource.logical_path.size());
        if (resource.location) {
            mix(&resource.location->archive_index, sizeof resource.location->archive_index);
            mix(&resource.location->entry_index, sizeof resource.location->entry_index);
        }
    }
    return h;
}

// Round I1b: the online script's go-along view of the session (online_script.hpp).
void go_facts(dw4::game::OnlineScriptFacts& facts, const dw4::game::online::Session& session, double now) {
    for (const auto& offer : session.go_offers())
        if (offer.open) {
            ++facts.offers;
            facts.open_offers.emplace_back(offer.id, offer.stage);
            if (!facts.newest_offer) {
                facts.newest_offer = offer.id;
                facts.offer_stage = offer.stage;
            }
        }
    for (const auto& offer : session.go_offers())
        if (!offer.open && !facts.closing_offer) facts.closing_offer = offer.id;
    facts.notices = int(session.go_notices(now).size());
    static const char* kGo[] = {"none", "asked", "waiting", "boss", "stamped", "going"};
    facts.go = kGo[std::min<std::size_t>(std::size_t(session.go_state()), 5)];
    facts.go_back = session.overlay(now).go_back;
    // (Protocol 58: the popup counts once a click takes it, half a second after it came up.)
    static const char* kFollow[] = {"none", "waiting", "boss", "menu", "leaving", "joining", "full", "defeated"};
    if (const auto* request = session.follow_request()) facts.follow = kFollow[std::min<std::size_t>(std::size_t(request->state), 7)];
    else if (const auto* prompt = session.follow_prompt(); prompt && now - prompt->shown_at >= 0.5) facts.follow = "offer";
    for (const auto& offer : session.go_offers())
        if (offer.open) {
            facts.go_ready = session.go_grey(offer).empty();
            break;
        }
}

// The gestures' one hint, for the device player 1 uses: the wheel's button on
// his controller or the wheel's key ("" when that one is off, or a game
// control has it).
std::string gesture_hint(const dw4::game::HostView& view) {
    const auto& settings = view.settings;
    const auto family = view.prompt_family();
    if (family == dw4::game::PadFamily::keyboard) {
        if (settings.gesture_key == SDL_SCANCODE_UNKNOWN || dw4::game::gesture_key_clash(settings)) return {};
        return std::string("Hold ") + SDL_GetScancodeName(settings.gesture_key) + " for gestures.";
    }
    if (settings.gesture_pad == dw4::game::GesturePad::off || dw4::game::gesture_button_clash(view)) return {};
    if (settings.gesture_pad == dw4::game::GesturePad::dpad_up) return "Hold {DPAD} up for gestures.";
    return "Hold " + dw4::game::pad_input_label(family, settings, dw4::game::gesture_pad_input(settings.gesture_pad)) + " for gestures.";
}

// DW4_GESTURE=ID[:FRAME[:SLOT]],... (test runs, docs/DEVELOPMENT.md): gestures
// without a device, asked for as the wheel's choices are: at a frame (300
// without one), for a slot (0 to 3, the own player's without one), each entry
// once. A line when a player's gesture starts and one when it ends, also in a
// run with a menu script (watch(); its expect log and waitlog find them).
class GestureTest {
public:
    explicit GestureTest(const char* list) : watch_(list != nullptr) {
        for (std::istringstream entries(list ? list : ""); entries.good();) {
            std::string entry;
            std::getline(entries, entry, ',');
            Ask ask;
            if (std::sscanf(entry.c_str(), "%d:%d:%d", &ask.id, &ask.frame, &ask.slot) >= 1) asks_.push_back(ask);
        }
    }
    void watch() { watch_ = true; }
    // After Gestures::after_step; `frame`: the frames the run has stepped;
    // `tick`: online the step of the visit, the same on every machine.
    void step(dw4::engine::Engine& engine, dw4::game::Gestures& gestures, int frame, int own_slot, double now, std::optional<std::uint32_t> tick) {
        if (!watch_) return;
        const std::string at = "[" + std::to_string(frame) + "] gesture ";
        const std::string step = tick ? ", tick " + std::to_string(*tick) : std::string();
        for (auto& ask : asks_) {
            if (ask.done || frame < ask.frame) continue;
            ask.done = true;
            const int slot = ask.slot >= 0 && ask.slot < 4 ? ask.slot : own_slot;
            static constexpr const char* kAnswer[] = {"accepted", "stopped", "unknown", "locked", "only in the lobby", "wait a moment", "no figure", "extra form"};
            const auto answer = std::size_t(gestures.request(slot, ask.id, now));
            dw4::game::menu_log(at + std::to_string(ask.id) + " asked for slot " + std::to_string(slot) + ": " + kAnswer[std::min<std::size_t>(answer, 7)]);
        }
        for (int slot = 0; slot < 4; ++slot) {
            const auto shown = gestures.shown(slot);
            auto& before = shown_[std::size_t(slot)];
            if (shown.id != before.id || shown.serial != before.serial) {
                if (before.id) dw4::game::menu_log(at + std::to_string(before.id) + " ends, slot " + std::to_string(slot) + step);
                if (shown.id)
                    dw4::game::menu_log(at + std::to_string(shown.id) + " (" +
                                        dw4::game::gesture_label(shown.id, dw4::game::gesture_standing(engine, slot).species) + ") starts, slot " +
                                        std::to_string(slot) + step);
            }
            before = shown;
        }
    }

private:
    struct Ask {
        int id = 0, frame = 300, slot = -1;
        bool done = false;
    };
    bool watch_ = false;
    std::vector<Ask> asks_;
    std::array<dw4::game::GestureShown, 4> shown_{};
};

int run(const Options& options, dw4::game::Settings& settings) {
    int exit_code = 0; // (a test run's failed check: DW4_STATE_TEST)
    // F1 > Online's website buttons (0.2.6 W9) open the system browser (Android: the browser app).
    dw4::game::online::set_url_opener([](const std::string& url) { return SDL_OpenURL(url.c_str()); });
    // The engine is replaced in place when a save state loads, a session
    // starts or ends and the console reboots (same storage, so `engine` keeps
    // naming the running one). An online session's lives in the rollback arena
    // when DW4_ROLLBACK is on (engine_home.hpp).
    std::function<void()> drop_pointers; // what the picture's part keeps of the engine (the home outlives it)
    // Decide once, before the first engine. Test clients use the explicit
    // environment only; a player's INI cannot change a reference run.
    dw4::game::HomeOptions home_options;
#if defined(DW4_ONLINE_DEV)
    home_options = dw4::game::HomeOptions::from_environment();
    if (!options.smoke_frames && !std::getenv("DW4_ROLLBACK")) home_options.enabled = settings.rollback;
#else
    home_options.enabled = settings.rollback;
#endif
    home_options.enabled = home_options.enabled && dw4::game::rollback_available();
    dw4::game::EngineHome engine_home(home_options);
    // (Only with the arena: elsewhere every replacement goes as it always did.)
    if (engine_home.enabled())
        engine_home.on_drop([&drop_pointers] {
            if (drop_pointers) drop_pointers();
        });
    dw4::game::RollbackDisplay rollback_display;
    dw4::game::online::IntegrityWatch integrity;
    auto& engine = engine_home.replace(options.data);
    using dw4::game::EnginePlace;
    // Every later engine comes from here. The inspection camera (--debug-camera,
    // F2) goes with the engine it was set for, as it did as a field of the
    // engine; the free camera sets it again in the next pass.
    std::function<void()> end_inspection; // (set while the view lives)
    const auto new_engine = [&](EnginePlace place) {
        integrity.reset();
        rollback_display.reset();
        engine_home.replace(options.data, place);
        if (end_inspection) end_inspection();
    };
    dw4::game::ExtraFormView extra_forms;
    if (const auto model = dw4::game::embedded_kuzuhamon(); !model.empty())
        extra_forms.load(model);
    else if (const auto file = dw4::game::read_form_file(program_dir()); !file.empty())
        extra_forms.load(file);
    // Dev presentation tools of test runs (dev_present.hpp; off unless their
    // DW4_DEV_* variables are set): a fixed virtual refresh with smooth
    // motion, the window settings of a settings.ini copy, picture dumps.
    const auto dev = options.smoke_frames ? dw4::game::DevPresent::from_environment() : dw4::game::DevPresent{};
    const bool dev_window = options.smoke_frames && dev.window_settings();
    if (const char* list = options.smoke_frames ? std::getenv("DW4_TEST_GL_RESET") : nullptr) g_test_resets.list = dw4::game::parse_reset_tests(list);
    // Test runs retain the original picture unless they supply a settings file.
    if (options.smoke_frames) {
        settings.minimap.enabled = false;
        settings.camera = {};
    }
    if (dev_window) dev.apply(settings);
    // Steps of the engines a console reboot replaced (Engine::reboot_due):
    // the session's step count for the online frames and the sound output.
    std::uint64_t frame_base = 0;
    // Memory cards (save_store.hpp): --card-dir, DW4_CARD_DIR (GCI folders),
    // --save-file (single files), a test run's GCI folders
    // <program>/saves/GC/USA, settings.ini [data] cards (a GCI root such as
    // Dolphin's GC/USA, live), else the single save files [data] save /
    // save_b (saves/savedata.dat next to the program; an old saves/GC/USA
    // save is copied there once).
    const auto save_choice = dw4::game::choose_save_store(options.card_dir,
                                                         options.save_file, options.smoke_frames != 0, settings, program_dir());
    if (save_choice.settings_changed && !options.smoke_frames) settings.save();
    engine.set_card_store(save_choice.store);
    for (const auto& note : save_choice.notes) std::cout << "saves: " << note << '\n';
    for (const auto& problem : save_choice.problems) std::cout << "saves: " << problem << '\n';
    if (save_choice.why == dw4::game::SaveStoreChoice::Why::save_file || save_choice.why == dw4::game::SaveStoreChoice::Why::player)
        std::cout << "saves: slot A " << save_choice.store.describe(0) << ", slot B " << save_choice.store.describe(1) << '\n';
    // The randomizer's bond to the save (randomizer_save.hpp) lives next to
    // the save: beside saves/savedata.dat (or the --save-file), in the GCI
    // root of --card-dir / DW4_CARD_DIR, else saves/ beside the program (a
    // test run's default folders; never inside a [data] cards folder such
    // as Dolphin's GC/USA).
    std::filesystem::path randomizer_folder;
    switch (save_choice.why) {
    case dw4::game::SaveStoreChoice::Why::card_dir:
    case dw4::game::SaveStoreChoice::Why::env_card_dir: randomizer_folder = save_choice.store.root(); break;
    case dw4::game::SaveStoreChoice::Why::save_file:
    case dw4::game::SaveStoreChoice::Why::player: randomizer_folder = save_choice.store.save_path(0).parent_path(); break;
    case dw4::game::SaveStoreChoice::Why::test_run:
    case dw4::game::SaveStoreChoice::Why::dolphin_folder:
        if (const auto program = program_dir(); !program.empty()) randomizer_folder = program / "saves";
        break;
    }
    // What the slots hold: DW4_CARD_A / DW4_CARD_B, else settings.ini [data]
    // card_a / card_b (not in test runs): "none" (an empty slot),
    // "unformatted", "inserted" and / or the card's blocks ("251"; default
    // 2043 like Dolphin's GCI folder cards).
    for (int slot = 0; slot < 2; ++slot) {
        const char* variable = slot == 0 ? "DW4_CARD_A" : "DW4_CARD_B";
        std::string text;
        if (const char* value = std::getenv(variable)) text = value;
        else if (!options.smoke_frames) text = slot == 0 ? settings.card_a : settings.card_b;
        if (text.empty()) continue;
        if (const auto setting = dw4::engine::parse_card_setting(text)) engine.set_card_setting(slot, *setting);
        else std::cerr << variable << ": unknown memory card setting '" << text << "'\n";
    }
    // The player's own cards (what a state load and the end of an online
    // session go back to).
    const auto player_store = engine.card_store();
    const std::array<dw4::engine::CardSetting, 2> player_card_settings{engine.card_setting(0), engine.card_setting(1)};
    for (const auto& [flag, value] : options.flags) {
        DW4_ENGINE_WRITE(engine);
        engine.flags()[flag] = static_cast<std::uint8_t>(value);
    }
    // Content mods: mods/<id> next to the program (else in the working
    // folder); test runs only with DW4_MODS=<mods folder>.
    std::filesystem::path mods_root;
    if (options.smoke_frames) {
        if (const char* folder = std::getenv("DW4_MODS")) mods_root = folder;
    } else {
        std::error_code error;
        if (const auto program = program_dir(); !program.empty() && std::filesystem::is_directory(program / "mods", error))
            mods_root = program / "mods";
        else
            mods_root = "mods";
    }
    std::vector<dw4::game::ModInfo> mods = mods_root.empty() ? std::vector<dw4::game::ModInfo>{} : dw4::game::scan_mods(mods_root, settings.disabled_mods);
    const auto mod_folders = dw4::game::mod_overrides(mods);
    engine.set_resource_overrides(mod_folders);
    for (const auto& mod : mods)
        if (mod.enabled && mod.problem.empty()) std::cout << "mod: " << mod.name << " " << mod.version << " (" << mod.file_count << " files)\n";
    // The build's identity (docs/RELEASE.md): the version, the commit a
    // release is made from (the Windows and the Android build of a release
    // carry the same) and the online protocol.
    std::printf("DW4_PC %s, commit %s, online protocol %u\n", DW4_PC_VERSION, DW4_PC_COMMIT[0] ? DW4_PC_COMMIT : "none (not a release build)",
                unsigned(dw4::game::kOnlineProtocol));
    // The game data's identity the LAN and online peers compare: the same
    // disc (image or extraction, with the same mods) gives the same value on
    // the PC and on Android.
    std::printf("data: %s, data_hash %016llx\n", reinterpret_cast<const char*>(options.data.u8string().c_str()), static_cast<unsigned long long>(data_hash(engine.resources())));
    // The simulation's math (dw4::sim: the MSL routines, the Gekko
    // arithmetic, no contraction) checked once at start-up; online play
    // depends on it (online_cpu_refusal).
    if (const char* failure = dw4::engine::sim_self_test_failure())
        std::printf("math self-test: FAILED (%s): this build or machine does not compute the game's results exactly\n", failure);
    else
        std::printf("math self-test: passed\n");
    // The release server's certificate pins this build carries (a build
    // step: local/online_pins.txt). Without them the online
    // client refuses the server; the line tells which build that is (the
    // review of det51: an APK built in a checkout without the file).
    if (const auto release = dw4::game::online::release_endpoint(); release.pinned)
        std::printf("online: %zu server pin(s) in this build%s\n", release.pins.size(),
                    release.pins.empty() ? ": online play refuses the server until a build with them" : "");
    // Fast loading (settings.ini [gameplay] loading; --loading; test runs:
    // DW4_FAST_LOADING=1). A stage load latches it (Engine::fast_loading).
    // A choice in the F1 menu replaces the command line's.
    std::optional<bool> loading_override = options.fast_loading;
    auto fast_loading_choice = [&] {
        if (loading_override) return *loading_override;
        if (options.smoke_frames) {
            const char* text = std::getenv("DW4_FAST_LOADING");
            if (!text && !dev.settings_file.empty()) return settings.fast_loading;
            return text && std::atoi(text) != 0;
        }
        return settings.fast_loading;
    };
    // F1 > General > Play (play_options.hpp): the play rules' byte of the next
    // stage load (Engine::play_rules), and the own player's two choices, which
    // go into the own pad. Test runs: the original without DW4_PLAY_RULES=0..15,
    // DW4_AIM_HELP=1, DW4_AREA_QUESTION=1 (or a settings file of theirs).
    auto play_rules_choice = [&]() -> std::uint8_t {
        if (options.smoke_frames) {
            if (const char* text = std::getenv("DW4_PLAY_RULES")) return dw4::game::play_rules_env(text).value_or(0);
            if (dev.settings_file.empty()) return 0;
        }
        return dw4::game::play_rules_of(settings.play);
    };
    auto own_play_choice = [&](bool dw4::game::PlayOptions::*on, const char* variable) {
        if (options.smoke_frames) {
            if (const char* text = std::getenv(variable)) return dw4::game::comfort_env(text);
            if (dev.settings_file.empty()) return false;
        }
        return settings.play.*on;
    };
    // The randomizer of new games (settings.ini [randomizer]; test runs:
    // DW4_RANDOMIZER=seed[,enemies[,zones[,drops]]], or the old
    // DW4_GAMEPLAY drop seed) and the one bound to player 1's save once a
    // game started (randomizer_save.hpp).
    std::optional<dw4::game::RandomizerConfig> randomizer_bound;
    std::uint32_t randomizer_unique = 0;
    std::string randomizer_name; // player 1's character the bond belongs to
    std::set<std::uint32_t> new_characters; // UNIQUEs of player 1's new games in this session
    auto randomizer_settings = [&] {
        dw4::game::RandomizerConfig config;
        if (options.smoke_frames) {
            if (const char* text = std::getenv("DW4_RANDOMIZER")) config = dw4::game::parse_randomizer(text).value_or(config);
            else if (const char* gameplay = std::getenv("DW4_GAMEPLAY")) {
                int exp = 0, dealt = 0, taken = 0;
                unsigned seed = 0;
                std::sscanf(gameplay, "%d,%d,%d,%u", &exp, &dealt, &taken, &seed);
                config.seed = seed;
                config.drops = seed != 0;
            }
            return config;
        }
        config.seed = settings.rand_seed;
        config.rules = dw4::engine::randomizer::kRulesPlaces;
        config.drops = settings.rand_drops;
        config.start_weapon = settings.rand_start_weapon;
        config.extras = settings.rand_extras;
        config.enemies = settings.rand_enemies;
        // settings.ini [randomizer] zones = dungeons: the current rule of the
        // table (a bond keeps the rule its game started with).
        config.zones = settings.rand_zones ? dw4::engine::randomizer::kZoneRuleCurrent : 0;
        return config;
    };
    // Rebalancing (settings.ini [gameplay]; test runs:
    // DW4_GAMEPLAY=exp,dealt,taken,seed), the randomizer and the load timing.
    auto apply_gameplay = [&](dw4::engine::Cheats& cheats) {
        cheats.fast_loading = fast_loading_choice();
        cheats.play_rules = play_rules_choice();
        dw4::game::apply_randomizer(randomizer_bound.value_or(randomizer_settings()), cheats);
        if (options.smoke_frames) {
            if (const char* text = std::getenv("DW4_GAMEPLAY")) {
                unsigned seed = 0;
                std::sscanf(text, "%d,%d,%d,%u", &cheats.exp_rate, &cheats.damage_dealt, &cheats.damage_taken, &seed);
            }
            return;
        }
        cheats.exp_rate = settings.exp_rate;
        cheats.damage_dealt = settings.damage_dealt;
        cheats.damage_taken = settings.damage_taken;
    };
    // (Worked out on the host, then one write into the engine.)
    const auto set_gameplay = [&] {
        auto cheats = engine.cheats();
        apply_gameplay(cheats);
        DW4_ENGINE_WRITE(engine);
        engine.cheats() = cheats;
    };
    // A LAN session's: the host's for every machine.
    const auto set_session_cheats = [&](const dw4::game::SessionStart& started) {
        DW4_ENGINE_WRITE(engine);
        auto& cheats = engine.cheats();
        cheats.god = started.cheats & 1;
        cheats.infinite_mp = started.cheats & 2;
        cheats.one_hit = started.cheats & 4;
        cheats.exp_rate = started.exp_rate;
        cheats.damage_dealt = started.damage_dealt;
        cheats.damage_taken = started.damage_taken;
        cheats.randomizer = started.randomizer;
        cheats.fast_loading = started.fast_loading; // the host's choice for everyone
        cheats.play_rules = started.play_rules;
    };
    set_gameplay();
    // DW4_PLAYERS=n: test runs start with n joined players.
    if (const char* count = std::getenv("DW4_PLAYERS"))
        if (auto* sys = engine.get<dw4::engine::GameSystem>()) {
            DW4_ENGINE_WRITE(engine);
            for (int i = 0; i < std::clamp(std::atoi(count), 0, 4); ++i) sys->players[std::size_t(i)].joined = true;
        }
    // Seamless co-op test switches (development and test runs only; they
    // change the simulation, so an online session refuses them,
    // docs/SEAMLESS.md 6.12), applied to every new engine before its first
    // step:
    //   DW4_CAMERAS=<mask>   those slots get their own box camera
    //                        (OnlineRules::player_cameras); two or more bits
    //                        also switch the leash off
    //   DW4_CAM_LOCAL=<slot> this machine's view slot and split identity
    //   DW4_LEASH_OFF=1      the leash off alone (the solo check of 4.6)
    //   DW4_ONLINE=<mask>    the online overrides on with these slots present
    //                        (the exit port, the gate disc fork, give up);
    //                        loads are fast ones then, as in every online
    //                        world: compare with an offline run that has
    //                        --loading fast
    const auto apply_test_online = [](dw4::engine::Engine& e) {
        static const char* cameras = std::getenv("DW4_CAMERAS");
        static const char* local = std::getenv("DW4_CAM_LOCAL");
        static const char* leash = std::getenv("DW4_LEASH_OFF");
        static const char* online = std::getenv("DW4_ONLINE");
        if (!cameras && !local && !leash && !online) return;
        dw4::engine::OnlineRules rules;
        if (cameras) rules.player_cameras = std::uint8_t(std::strtol(cameras, nullptr, 0) & 15);
        rules.leash_off = leash != nullptr || std::popcount(unsigned(rules.player_cameras)) >= 2;
        if (online) {
            rules.enabled = true;
            rules.present = std::uint8_t(std::strtol(online, nullptr, 0) & 15);
        }
        const int slot = local ? std::clamp(std::atoi(local), 0, 3) : 0;
        e.set_view_slot(slot);
        e.set_split_identity(slot);
        e.set_online(rules);
    };
    apply_test_online(engine);
    // DW4_DIFFICULTY=n: the difficulty a test run plays (0 normal, 1 hard, 2
    // very hard, 3 ultimate). Character select writes GAMERAM DIFFICULTY before the
    // first stage (80368050 at 0x803687D4, then TITLE2 GAMESTART), so the first
    // stage's boot.lua (generatorN/H/V.igb), start.lua (GBOX-E/H/V), NPC
    // scripts and drop lists (802FCC44) all see it; a test character from
    // DW4_CARD_RECORD too. A title run's own choice replaces it at GAMESTART.
    if (const char* level = std::getenv("DW4_DIFFICULTY"))
        if (auto* sys = engine.get<dw4::engine::GameSystem>()) {
            DW4_ENGINE_WRITE(engine);
            sys->difficulty = std::clamp(std::atoi(level), 0, dw4::engine::kMaxDifficulty);
        }
    if (options.stage_given)
        if (auto* sys = engine.get<dw4::engine::GameSystem>()) {
            DW4_ENGINE_WRITE(engine);
            sys->direct_start = true;
        }
    // Skip intro: boot straight to the title (stagIS10) instead of the
    // license, logos and opening movie.
    std::string first_stage = (!options.smoke_frames || !dev.settings_file.empty()) && settings.skip_intro && !options.stage_given
                                  ? std::string("stagis10")
                                  : options.stage;
    // Online co-op: wait in the lobby, then start every machine the same way
    // with the shared cards.
    dw4::game::NetSession net;
    std::filesystem::path session_cards;
    auto use_card_gear = [&] { return own_play_choice(&dw4::game::PlayOptions::form_sets, "DW4_FORM_SETS"); };
    auto card_gear = [&](const auto& files) { return dw4::game::form_gear::for_card(randomizer_folder, files, use_card_gear()); };
    std::string own_card_name; // "Card A" (host) or "Card B" (first guest) in the session copy
    if (options.net_host || !options.net_join.empty()) {
        std::string error;
        const auto my_card = session_card(player_store);
        const bool ok = options.net_host
                            ? net.host(options.net_port, options.net_players, options.net_delay, data_hash(engine.resources()), error,
                                       options.smoke_frames != 0)
                            : net.join(options.net_join, options.net_port, data_hash(engine.resources()), my_card, error, card_gear(my_card));
        if (!ok) throw std::runtime_error(error);
        dw4::game::SessionStart start;
        start.stage = first_stage;
        start.cheats = std::uint8_t((engine.cheats().god ? 1 : 0) | (engine.cheats().infinite_mp ? 2 : 0) | (engine.cheats().one_hit ? 4 : 0));
        start.card_a = my_card;
        start.gear_a = card_gear(my_card);
        start.exp_rate = engine.cheats().exp_rate;
        start.damage_dealt = engine.cheats().damage_dealt;
        start.damage_taken = engine.cheats().damage_taken;
        start.randomizer = engine.cheats().randomizer;
        start.fast_loading = engine.cheats().fast_loading;
        start.play_rules = engine.cheats().play_rules;
        std::string status, shown;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(options.smoke_frames ? 1 : 30);
        SDL_Init(SDL_INIT_VIDEO);
        // (In the game window; a test run's only with DW4_RENDER=1, hidden.)
        const bool lobby_draws = !options.smoke_frames || (std::getenv("DW4_RENDER") && std::atoi(std::getenv("DW4_RENDER")) != 0);
        GameWindow* lobby_window = lobby_draws ? &open_game_window(options.smoke_frames != 0, dev_window, settings) : nullptr;
        bool cancelled = false;
        while (!net.lobby(start, status, error)) {
            if (!error.empty()) break;
            if (status != shown) {
                std::cout << "online: " << status << '\n';
                shown = status;
            }
            if (lobby_window) {
                const std::string where = options.net_host ? "Hosting on port " + std::to_string(options.net_port)
                                                           : "Joining " + options.net_join + ":" + std::to_string(options.net_port);
                if (!status_frame(*lobby_window, "Digimon World 4 PC - Online", {where, status}, -1.0)) cancelled = true;
                if (lobby_window->gone) throw std::runtime_error(dw4::game::kResetEnd);
            } else {
                SDL_Event event;
                while (SDL_PollEvent(&event))
                    if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) cancelled = true;
            }
            if (cancelled || std::chrono::steady_clock::now() > deadline) {
                error = cancelled ? "Cancelled." : "Nobody joined in time.";
                break;
            }
            SDL_Delay(10);
        }
        if (lobby_window) {
            std::cout << "online: the lobby drew in the game window\n";
            g_status_gl.report("the LAN lobby");
        }
        if (!error.empty()) throw std::runtime_error("online: " + error);
        const auto& started = net.start();
        first_stage = started.stage;
        // A guest of a host that started a stage directly (--stage) starts it
        // directly too: GameSystem::direct_start loads the players' weapon
        // packages at their GENERATE (without it the guest desynced at the
        // first attack, SEAMLESS.md 7.1). The boot and title stages are
        // stagis*.
        if (!options.net_host && first_stage.rfind("stagis", 0) != 0)
            if (auto* sys = engine.get<dw4::engine::GameSystem>()) {
                DW4_ENGINE_WRITE(engine);
                sys->direct_start = true;
            }
        engine.set_lan_session(true);
        set_session_cheats(started);
        // Every machine plays from the same card copies.
        session_cards = std::filesystem::temp_directory_path() /
                        ("dw4_session_" + std::to_string(net.local_slot()) + "_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        write_session_card(session_cards / "Card A", started.card_a);
        write_session_card(session_cards / "Card B", started.card_b);
        std::cout << "online: shared cards: Card A " << card_names(started.card_a) << ", Card B " << card_names(started.card_b) << '\n';
        if (net.local_slot() == 0) own_card_name = "Card A";
        else if (net.local_slot() == 1) own_card_name = "Card B";
        engine.set_card_root(session_cards);
        // The shared copies in the usual slots on every machine.
        for (int slot = 0; slot < 2; ++slot) engine.set_card_setting(slot, {});
        std::cout << "online: started as player " << net.local_slot() + 1 << " of " << started.players << ", delay " << started.delay << '\n';
    }
    // Seamless online rooms (docs/SEAMLESS.md 10, online_run.hpp): the CPU
    // gate and the environment check, the login and the room, the replay
    // rate calibration (a hidden replay, one engine at a time), then the
    // engine starts again at the title in online mode with the room's
    // settings and an empty online card (round S1 keeps nothing online).
    std::unique_ptr<dw4::game::OnlineRun> online;
    const auto integrity_sample = [&] {
        return dw4::game::online::IntegritySample::read(engine, online->session(), engine_home.confirmed());
    };
    const auto check_integrity = [&] {
        if (!online || !integrity.armed()) return;
        integrity.check(integrity_sample(), [&](int kind, std::int64_t expected, std::int64_t observed) {
            online->report_integrity(kind, expected, observed);
        });
    };
    auto gear_enabled = [&] { return !online && use_card_gear(); };
    // The player's own choices (settings.ini, the F1 menu, --loading, a
    // save's randomizer bond) into the running engine: offline only. In an
    // online world and in a LAN session the engine keeps the session's rules
    // (engine::online_cheats, the host's settings); a choice made meanwhile
    // is saved and applies at the offline title. Everything that changes a
    // running engine's gameplay settings goes through here.
    auto apply_own_gameplay = [&] {
        if (net.active() || online) return;
        set_gameplay();
    };
    // The online account's achievements in the room (online_achievements.hpp).
    std::unique_ptr<dw4::game::OnlineAchievements> online_achievements;
    // The story loop's gestures while it runs (the online hooks below are made before them).
    dw4::game::Gestures* running_gestures = nullptr;
    // The rollback's torture mode of this session (DW4_ROLLBACK_TORTURE; null
    // without it), and the lines the arena's session ends with: its costs, the
    // detectors, the torture (stdout and the net log; none without the arena).
    // Before the session and its engine go.
    std::unique_ptr<dw4::game::RollbackTorture> torture;
    const auto rollback_report = [&] {
        if (online && engine_home.in_arena())
            for (const auto& line : {engine_home.summary(), torture ? torture->summary() : std::string()})
                if (!line.empty()) {
                    std::cout << "online: " << line << '\n';
                    online->note(line);
                }
        torture.reset();
    };
    const auto steady_seconds = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    // Leaves the room: the online account's last counters and open unlocks
    // first (they need the room membership), then the online character's
    // automatic save, BYE and the REST leave (OnlineRun::leave).
    auto leave_room = [&] {
        check_integrity();
        if (online_achievements) online_achievements->flush(steady_seconds(), 2.0);
        online->leave();
    };
    if (options.online_calibrate || options.online.wanted()) {
        if (const auto refusal = dw4::game::online::online_cpu_refusal()) throw std::runtime_error("online: " + *refusal);
        if (const auto variable = dw4::game::online::first_forbidden_env([](const char* name) -> const char* { return std::getenv(name); }))
            throw std::runtime_error("online: " + dw4::game::online::env_refusal(*variable));
        if (net.active() || options.net_host || !options.net_join.empty()) throw std::runtime_error("online: a room and --host / --join are exclusive");
    }
    // Every replacement gets a new text manager, including F9, a soft
    // reboot and a resync that stays in the same online session.
    bool refresh_options = true;
    auto fresh_engine = [&](EnginePlace place) {
        refresh_options = true;
        new_engine(place);
        engine.set_lan_session(net.active());
        engine.set_resource_overrides(mod_folders);
    };
    // (Where a session's engine lives: the measured rate is that of its
    // catch-ups, and the last engine is the one the session goes on with.)
    auto calibrate = [&](int steps, double seconds) {
        fresh_engine(EnginePlace::session);
        // (DW4_ONLINE_CALIBRATION=nomusic: without the music position, to see what it costs.)
        const char* mode = std::getenv("DW4_ONLINE_CALIBRATION");
        const bool music = !(mode && std::string_view(mode) == "nomusic");
        const auto result = dw4::game::online::calibrate_replay_rate(engine, options.online_calibrate_stage, steps, seconds, music);
        fresh_engine(EnginePlace::session);
        std::printf("online: replay rate %s%s: %d steps in %.3f s, %.0f steps per second (four players, union of their cameras not yet)\n",
                    result.stage.c_str(), music ? "" : " without the music position", result.steps, result.seconds, result.steps_per_second);
        return result;
    };
    if (options.online_calibrate) return calibrate(options.online_calibrate, 1e9).ok ? 0 : 1;
    // The remembered login and the online character's account folders
    // (saves/online beside the program, on Android in the app's private
    // folder; --online-folder in test runs).
    const auto online_folder = options.smoke_frames && !options.online_folder.empty() ? options.online_folder
                               : (dw4::game::private_root().empty() ? std::filesystem::path(".") : dw4::game::private_root()) / "saves" / "online";
    // Opens a room's session (the command line's room before the game loop,
    // the one the title's Online screens or F1 Online prepared during it):
    // the replay rate calibration (a hidden replay, one engine at a time),
    // the session over `http` (logged in with the room's token), the online
    // character's virtual card, the relay connection. The engine is a new one
    // afterwards with the online card; the caller starts the title. False
    // (and `error`, `online` reset) when the character cannot be loaded or
    // the relay cannot be reached.
    //
    // The online character's virtual card (docs/SEAMLESS.md 9): card A is
    // in memory, built from the server's character (OnlineRun::load_character;
    // saves/online/<account>/online_card.dat is only its crash-recovery copy),
    // card B is absent; every engine of the session plays from it, never from
    // the player's own saves.
    std::vector<std::string> failed_start_notices; // what a start that failed has to tell (a save that went up or was kept aside)
    auto open_room = [&](dw4::game::OnlineRoom room, std::unique_ptr<dw4::game::online::HttpWorker> http, bool created,
                         std::string& error) -> bool {
        std::cout << "online: the world as " << room.account << " (box " << room.box << ", camera " << room.settings.camera_mode << ", light "
                  << room.settings.light_mode << ")\n";
        room.endpoint = http->endpoint();
        const auto rate = calibrate(100000, 0.5);
        auto online_card = std::make_shared<dw4::save::CardStore>();
        const auto use_online_card = [&engine, online_card, tester = room.role == "tester"] {
            engine.title_test_account = tester;
            engine.set_card_store(*online_card);
            engine.set_card_setting(0, {});
            dw4::engine::CardSetting absent;
            absent.mode = dw4::engine::CardSetting::Mode::none;
            engine.set_card_setting(1, absent);
        };
        const auto data = data_hash(engine.resources());
        dw4::game::online::EngineHooks hooks;
        hooks.engine = [&]() -> dw4::engine::Engine& { return engine; };
        // (The session calls it between two steps, never inside an entry.)
        hooks.fresh_engine = [&, use_online_card] {
            if (running_gestures) running_gestures->clear(); // (a join's or a resync's state: another engine)
            fresh_engine(EnginePlace::session);
            use_online_card();
        };
        hooks.hidden = [&] { return dw4::game::OverheadLabels::hidden(engine); };
        hooks.figure_hidden = [&] { return dw4::game::OverheadLabels::hidden(engine, false); };
        hooks.busy = [&] { return dw4::game::OverheadLabels::window_open(engine); };
        hooks.gesture = [&] {
            return running_gestures && online ? running_gestures->shown(std::clamp(online->session().own_slot(), 0, 3)) : dw4::game::GestureShown{};
        };
        online = std::make_unique<dw4::game::OnlineRun>(std::move(http), std::move(room), std::move(hooks), data,
                                                        rate.ok ? std::uint32_t(rate.steps_per_second) : 3000u);
        {
            // saves/online.log (round 62): what to send in when online play lags (DW4_ONLINE_LOG: another file, test runs).
            const char* log_override = std::getenv("DW4_ONLINE_LOG");
            online->open_log(log_override && *log_override ? std::filesystem::path(log_override) : online_folder.parent_path() / "online.log",
                             DW4_PC_VERSION);
        }
        online->link().start_online(0, 1);
        // The relay first, the character after it (round 59 review): the
        // relay's answer replaces a connection of this account that another
        // PC still holds in the room, whose session then ends without
        // uploading; loaded the other way round, that PC's leaving save came
        // after this load and this PC's first upload met a 409.
        if (!online->connect(steady_seconds(), error)) {
            online.reset();
            return false;
        }
        const auto end_start = [&] {
            failed_start_notices = online->take_notices();
            if (auto* character = online->character())
                for (auto& notice : character->take_notices()) failed_start_notices.push_back(std::move(notice));
            for (const auto& notice : failed_start_notices) std::cout << "online: " << notice << '\n';
            online.reset();
        };
        if (!online->load_character(online_folder, DW4_PC_VERSION, error)) {
            online->leave(0.0);
            end_start();
            return false;
        }
        const bool granted = online->character()->kuzuhamon_unlocked();
        if (!online->session().check_kuzuhamon_grant(granted)) {
            error = online->session().close_reason();
            online->replaced();
            online->leave(0.0);
            end_start();
            return false;
        }
        // (A game without the form's model plays her all the same, as her actor looks: ExtraFormView::missing_model.)
        online->link().set_kuzuhamon(0, granted);
        *online_card = online->character_card();
        // (A 409's reload gives a guest's own story anew: the store with it, for this
        // engine and the fresh ones of joins and resyncs; round G-core's review.)
        online->card_story_changed = [&engine, online_card, run = online.get()] {
            *online_card = run->character_card();
            engine.set_card_store(*online_card);
        };
        // --online-card FOLDER (development builds, test runs): the card
        // starts with the DW4 save of FOLDER (or of its "Card A") instead of
        // the server's character, a character to call at the title; its
        // saves go up as the online character (a new account's first one).
        if (!options.online_card.empty()) {
#ifdef DW4_ONLINE_DEV
            auto from = options.online_card;
            if (std::filesystem::is_directory(from / "Card A")) from /= "Card A";
            std::filesystem::path save = from / dw4::save::kSaveFileName;
            if (!std::filesystem::exists(save))
                for (const auto& entry : std::filesystem::directory_iterator(from))
                    if (entry.path().extension() == ".gci") save = entry.path();
            const auto bytes = dw4::save::read_whole_file(save);
            if (!bytes || !dw4::save::valid_save_gci(*bytes) || !online->character()->card().write(*bytes)) {
                online->leave(0.0);
                online.reset();
                error = "--online-card: no valid save in " + from.string();
                return false;
            }
            std::cout << "online: the online card starts with " << save.string() << '\n';
#else
            online.reset();
            error = "--online-card is a development build option";
            return false;
#endif
        }
        use_online_card();
        std::cout << "online: " << online->character()->status_text() << " (card " << online->character()->card().file().string() << ")\n";
        // The online account's achievements in the room (SEAMLESS.md 11).
        online_achievements = make_online_achievements(*online, created, options.smoke_frames != 0, online_folder);
        online->session().set_rollback(engine_home.enabled());
        online->session().set_direct(settings.direct_connection);
#if defined(DW4_ONLINE_DEV)
        torture = dw4::game::RollbackTorture::from_environment(engine_home);
#endif
        return true;
    };
    if (options.online.wanted()) {
        auto http = std::make_unique<dw4::game::online::HttpWorker>(dw4::game::online::server_endpoint(), std::string("DW4_PC/") + DW4_PC_VERSION);
        if (http->endpoint().development) std::cout << "online: development server " << http->endpoint().url() << '\n';
        std::string error;
        auto room = dw4::game::online_enter_world(*http, options.online, data_hash(engine.resources()), DW4_PC_VERSION, online_folder, error);
        if (!room) throw std::runtime_error("online: " + error);
        if (!open_room(std::move(*room), std::move(http), false, error)) throw std::runtime_error("online: " + error);
        first_stage = "stagis10"; // the title, as every online session starts
    }
    // The account and room screens (online_ui.hpp): the title's Online panel
    // and the F1 Online tab, over their own HTTP worker. Test runs have them
    // only with --online-ui (no network otherwise); nothing is sent before
    // the player opens them (or a remembered login is checked at the title).
    std::unique_ptr<dw4::game::online::OnlineLobby> lobby;
    if (!options.smoke_frames || !options.online_ui.empty()) {
        dw4::game::online::LobbyConfig config;
        config.protocol = int(dw4::game::kOnlineProtocol);
        config.data_hash = data_hash(engine.resources());
        config.client_version = DW4_PC_VERSION;
        config.folder = online_folder;
        const auto endpoint = dw4::game::online::server_endpoint();
        config.server_key = endpoint.host + ":" + std::to_string(endpoint.port);
        config.not_set_up = endpoint.pinned && endpoint.pins.empty();
        if (const auto refusal = dw4::game::online::online_cpu_refusal()) config.refusal = *refusal;
        else if (const auto variable = dw4::game::online::first_forbidden_env([](const char* name) -> const char* { return std::getenv(name); }))
            config.refusal = dw4::game::online::env_refusal(*variable);
        else if (const auto scripted = dw4::game::online::scripted_pad_refusal(scripted_pad_option(options)))
            config.refusal = *scripted;
        // (A test run's screens talk to a loopback development server only.)
        if (options.smoke_frames && !endpoint.development)
            throw std::runtime_error("online-ui: test runs need a DW4_ONLINE_DEV build with DW4_ONLINE_SERVER set to a loopback server");
        lobby = std::make_unique<dw4::game::online::OnlineLobby>(dw4::game::online::worker_queue(endpoint, std::string("DW4_PC/") + DW4_PC_VERSION),
                                                                 std::move(config));
        if (online) {
            lobby->open();
            lobby->adopt_world(online->room().account, online->room().token);
        }
    }
    // A UI test run starts at the title (the panel's screen).
    if (!options.online_ui.empty() && !options.stage_given) first_stage = "stagis10";
    // DW4_ENTRY=n (test runs): the first stage starts at its player point
    // group n, as when arriving from another stage's exit.
    if (const char* entry = std::getenv("DW4_ENTRY"); entry && options.smoke_frames)
        if (auto* points = engine.get<dw4::engine::PlayerPointManager>()) {
            DW4_ENGINE_WRITE(engine);
            points->set_point_no(std::atoi(entry));
        }
    // DW4_COUNTERS=n:v,... (test runs): story counters the first stage starts
    // with (COUNTERget/COUNTERset). COUNTER 2 names the dungeon whose b1/f1
    // start.lua last cleared the dungeon flags 100-299 (a flag preset for a
    // dungeon survives only with it, dngq3b1e: 903); COUNTER 0 is a quest's
    // time limit in seconds (dngq3b2e putitemyes.lua: 900).
    if (const char* list = std::getenv("DW4_COUNTERS"); list && options.smoke_frames)
        for (const char* at = list; *at;) {
            const int counter = std::atoi(at);
            while (*at && *at != ':' && *at != ',') ++at;
            if (*at == ':') {
                DW4_ENGINE_WRITE(engine);
                engine.counters()[counter] = std::atoi(++at);
            }
            while (*at && *at != ',') ++at;
            if (*at == ',') ++at;
        }
    engine.request_stage(first_stage);
    auto make_camera = [](dw4::engine::Vec3f eye, dw4::engine::Vec3f target) {
        dw4::engine::FrameCamera c;
        c.view = dw4::engine::look_at(eye, target, {0, 1, 0});
        // The stage cameras' horizontal field of view on the 640x448 viewer
        // window, as CameraManager::frame_camera.
        c.projection = dw4::engine::perspective_horizontal(54.43f * 3.14159265f / 180.0f, 640.0f / 448.0f, 1.0f, 4000.0f);
        return c;
    };
    dw4::engine::EnemyWatch enemy_watch;
    // Interactive free camera (F2): position + yaw/pitch.
    bool free_camera = false;
    dw4::game::LocalCameras follow;
    dw4::game::camera_detail::LookPointer look_pointer;
    dw4::game::MousePad game_mouse;
    dw4::engine::Vec3f free_eye{0, 60, 200};
    float free_yaw = 3.14159265f, free_pitch = -0.2f;

    // Test runs draw no pictures unless they need them (screenshots, texture
    // pack or dump folders, DW4_RENDER=1): no window, no OpenGL context, no
    // menu. The scene is still traversed after every step exactly as for a
    // picture (Engine::traverse_scene), since animation clocks, motion
    // combiners and recorded matrices advance there, so such a run simulates
    // the same frames as one that draws them.
    const bool draw = !options.smoke_frames || !options.screenshot.empty() || std::getenv("DW4_TEXTURE_PACK") ||
                      std::getenv("DW4_DUMP_TEXTURES") || (std::getenv("DW4_RENDER") && std::atoi(std::getenv("DW4_RENDER")) != 0) ||
                      dev.presenting() || !dev.dump_dir.empty();
    // The controller families' SDL drivers (host_view.hpp; no libusb: the
    // Switch 2 Pro Controller and the GameCube adapter are the port's own
    // readers', pad_usb.hpp). Test tool: DW4_TEST_SWITCH2=1 starts the Switch
    // 2 Pro reader in a test run too (a hidden start that draws then looks
    // at Windows' device list as play does).
    const bool test_switch2 = options.smoke_frames && std::getenv("DW4_TEST_SWITCH2") && std::atoi(std::getenv("DW4_TEST_SWITCH2")) != 0;
    dw4::game::controller_hints(settings);
    // A libusb-1.0.dll beside the game (earlier builds shipped one): never
    // loaded now; said so it can go.
    const auto leftover_libusb = dw4::game::leftover_libusb_dll();
    const std::string usb_line = "usb: no libusb (the Switch 2 Pro Controller and the GameCube adapter are read by the game itself)" +
                                 (leftover_libusb.empty() ? std::string()
                                                          : "; " + leftover_libusb.filename().string() +
                                                                " beside the game is left over from an earlier version and not used (it can be deleted)");
    std::cout << "controllers: " << usb_line << '\n';
    // saves/controllers.log (pad_usb.hpp: what to send in when a controller
    // does not work), opened before SDL starts so SDL's own messages about
    // the devices it finds are in it. Not in test runs, unless
    // DW4_CONTROLLER_LOG=<file> names one.
    std::optional<dw4::game::ControllerLog> controller_log;
    const char* controller_log_file = options.smoke_frames ? std::getenv("DW4_CONTROLLER_LOG") : nullptr;
    if (draw && (!options.smoke_frames || (controller_log_file && *controller_log_file))) {
        controller_log.emplace();
        const auto folder = dw4::game::private_root().empty() ? std::filesystem::path(".") : dw4::game::private_root();
        if (controller_log->open(options.smoke_frames ? std::filesystem::u8path(controller_log_file) : folder / "saves" / "controllers.log")) {
            int sdl_version = SDL_GetVersion();
            controller_log->write(std::string("DW4_PC ") + DW4_PC_VERSION + ", SDL " + std::to_string(SDL_VERSIONNUM_MAJOR(sdl_version)) + "." +
                                  std::to_string(SDL_VERSIONNUM_MINOR(sdl_version)) + "." + std::to_string(SDL_VERSIONNUM_MICRO(sdl_version)) +
                                  " (" + SDL_GetRevision() + ")");
            controller_log->write(usb_line);
            controller_log->write(std::string("settings: gc_adapter=") + (settings.gc_adapter ? "true" : "false") + ", nintendo_layout=" +
                                  (settings.nintendo_layout == dw4::game::NintendoLayout::by_label ? "label" : "position") +
                                  ", prompts=" + settings.prompts);
            controller_log->capture_sdl();
        } else {
            controller_log.reset();
        }
    }
#ifdef SDL_PLATFORM_ANDROID
    // Android's Back key reaches the game (host_event: the F1 menu) instead
    // of closing the app.
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
#endif
    if (!SDL_Init(draw ? SDL_INIT_VIDEO | SDL_INIT_GAMEPAD : SDL_INIT_EVENTS)) throw std::runtime_error(SDL_GetError());
    SDL_AddEventWatch(lifecycle_watch, nullptr);
    if (controller_log) controller_log->write(std::string("sdl: started; libusb-1.0.dll ") + (dw4::game::libusb_in_process() ? "in use" : "not in use"));
    SDL_Window* window = nullptr;
    SDL_GLContext context = nullptr;
    ImFont* tag_font = nullptr;  // the overhead name tags' font (also the online screens' headings)
    ImFont* body_font = nullptr; // the online screens' text over the title
    int samples = 0;
    if (draw) {
        // (The first start's screens or the LAN lobby may have opened it.)
        auto& opened = open_game_window(options.smoke_frames != 0, dev_window, settings);
        window = opened.window;
        context = opened.context;
        samples = opened.samples;
        tag_font = opened.tag_font;
        body_font = opened.body_font;
    }

    // Audio: the SoundManager's streams go to the default playback device
    // (not in smoke tests). DW4_AUDIO_DUMP=FILE.wav records what was mixed.
    SDL_AudioStream* audio = nullptr;
    if (options.mute && !options.smoke_frames) std::cout << "audio: muted (--mute)\n";
    if (!options.smoke_frames && !options.mute && SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, dw4::engine::SoundManager::kOutputRate};
        audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (audio) SDL_ResumeAudioStreamDevice(audio);
        else std::cerr << "audio: " << SDL_GetError() << '\n';
    }
    const char* audio_dump_path = std::getenv("DW4_AUDIO_DUMP");
    // DW4_AUDIO_MIX=1 (test runs): the mixer runs as with an audio device,
    // its output is dropped (the streams' decoding positions advance: the
    // canonical snapshot check, SEAMLESS.md 6.8).
    const bool audio_mix = options.smoke_frames && std::getenv("DW4_AUDIO_MIX") && std::atoi(std::getenv("DW4_AUDIO_MIX")) != 0;
    // (The output samples of a step and the mix: host_view.hpp.)
    using dw4::game::kAudioFrameSamples;
    using dw4::game::step_samples;

    {
        std::optional<dw4::game::GlRenderer> gl_renderer;
        // (A reset of the graphics driver since the window was opened, in the
        // LAN lobby or a long conversion: no renderer in a lost context.)
        if (draw && !keep_window_context(g_game_window)) {
            if (online) leave_room();
            throw std::runtime_error(dw4::game::kResetEnd);
        }
        if (draw) gl_renderer.emplace();
        // The sheet of the port's own symbols (stat_art.hpp) is painted beside
        // the start: at its first use, the first weapon change or the first
        // window, it would hold up one picture. (Nobody waits for it but its
        // first user and the end of the program.)
        std::future<void> symbols;
        if (draw) symbols = std::async(std::launch::async, [] { (void)dw4::game::stat_atlas(); });
#ifdef DW4_GHOST_PROBE
        if (draw && std::getenv("DW4_PROBE_GHOSTS_REPORT"))
            std::printf("ghost probe: OpenGL %s on %s\n", reinterpret_cast<const char*>(glGetString(GL_VERSION)),
                        reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
#endif
        dw4::game::GlRenderer* const renderer = gl_renderer ? &*gl_renderer : nullptr;
        // The Graphics options (settings.ini [graphics]); test runs read no
        // settings.ini: the defaults with DW4_TEXTURE_QUALITY,
        // DW4_TEXTURE_FILTER, DW4_LOD_BIAS, DW4_SHARPEN, DW4_SHADOW_QUALITY
        // and DW4_TEXTURE_MEMORY (graphics_options.hpp). (A test run's F1
        // menu shows those; test runs never save settings.ini.)
        if (options.smoke_frames)
            settings.graphics = dw4::game::graphics_from_env({}, [](const char* name) -> const char* { return std::getenv(name); });
        if (renderer) renderer->set_graphics(settings.graphics);
        // The window, the renderer, the sound output, the controllers, the
        // F1 menu and the pictures as the host's shared parts see them
        // (host_view.hpp).
        dw4::game::HostView view(settings, dev);
        // After a restore and before an engine goes, the view lets go of its
        // pointers into it (EngineHome::on_drop); until the view itself ends.
        drop_pointers = [&view] { dw4::game::drop_engine_pointers(view); };
        end_inspection = [&view] { view.picture.view.debug_camera.reset(); };
        struct ViewListenersEnd {
            std::function<void()>& drop;
            std::function<void()>& inspection;
            ~ViewListenersEnd() { drop = inspection = nullptr; }
        } const view_listeners_end{drop_pointers, end_inspection};
        if (options.debug_camera.size() >= 6)
            view.picture.view.debug_camera = make_camera({options.debug_camera[0], options.debug_camera[1], options.debug_camera[2]},
                                                         {options.debug_camera[3], options.debug_camera[4], options.debug_camera[5]});
        view.extra_forms = &extra_forms;
        view.test_run = options.smoke_frames != 0;
        view.updates.wants_figure = !extra_forms.loaded();
        if (!view.test_run && draw) view.updates.enable(settings.auto_update);
        view.controller_log = controller_log ? &*controller_log : nullptr;
        view.draw = draw;
        view.window = window;
        view.renderer = renderer;
#ifdef DW4_STEAMVR
        dw4::game::SteamVr vr_session;
        if (renderer && vr_session.start(view.test_run)) {
            view.steamvr = &vr_session;
            if (window) SDL_SetWindowTitle(window, "Digimon World 4 PC - SteamVR");
        }
#endif
        view.samples = samples;
        view.tag_font = tag_font;
        view.audio = audio;
        view.audio_dump_path = audio_dump_path;
        view.audio_mix = audio_mix;
        // The menu button for touch (Android; DW4_TOUCH_UI=1 in a test run,
        // also on the PC for its picture; a test run's screenshots stay
        // without it otherwise): shown for the first seconds too.
        const bool touch_test = std::getenv("DW4_TOUCH_UI") && std::atoi(std::getenv("DW4_TOUCH_UI")) != 0;
#ifdef SDL_PLATFORM_ANDROID
        view.touch_ui = draw && (!options.smoke_frames || touch_test);
#else
        view.touch_ui = draw && touch_test;
#endif
        view.last_touch = std::chrono::steady_clock::now();
        g_lifecycle_view = &view;
        // The controller prompts (button_prompts.hpp): the game's button
        // glyphs follow each player's device (the character select's lines
        // are the players' own, every other line player 1's), the port's
        // texts player 1's last device. Test runs show the original pictures
        // unless DW4_PROMPTS=<family id> (dualsense, xbox_one, keyboard ...).
        std::optional<dw4::game::ButtonPrompts> button_prompts;
        if (draw) {
            button_prompts.emplace();
            dw4::game::ButtonPrompts::set_active(&*button_prompts);
            renderer->set_prompts(&*button_prompts);
            view.prompts = &*button_prompts;
            dw4::game::set_ui_view(&view);
            button_prompts->set_line_lookup([&engine](const dw4::engine::GeometryData* geometry) {
                dw4::game::PromptSource::Line line;
                if (const auto* text = engine.get<dw4::engine::TextCtlManager>())
                    if (const auto found = text->line_of(geometry)) {
                        line.player = dw4::game::line_player(found->layer, found->name);
                        line.align = found->align;
                    }
                return line;
            });
        }
        if (const char* forced = std::getenv("DW4_PROMPTS"); forced && options.smoke_frames)
            for (std::string_view list = forced; !list.empty();) {
                const auto comma = list.find(',');
                if (const auto family = dw4::game::family_from_id(list.substr(0, comma))) view.forced_prompts.push_back(*family);
                list = comma == std::string_view::npos ? std::string_view{} : list.substr(comma + 1);
            }
        // A GameCube adapter in Wii U mode through WinUSB (gc_adapter.hpp):
        // not in test runs (no controller of this PC takes part in them).
        std::optional<dw4::game::GcAdapter> gc_adapter;
        if (draw && !options.smoke_frames) {
            gc_adapter.emplace(settings.gc_adapter);
            view.gc_adapter = &*gc_adapter;
        }
        // The Switch 2 Pro Controller on a cable (switch2_pro.hpp: Windows'
        // HID driver and WinUSB, no driver install): not in test runs unless
        // DW4_TEST_SWITCH2=1.
        std::optional<dw4::game::Switch2Reader> switch2_reader;
        if (draw && dw4::game::switch2_pro_owner(options.smoke_frames != 0, test_switch2) == dw4::game::AdapterOwner::port_reader) {
            switch2_reader.emplace(dw4::game::make_windows_switch2_platform());
            view.switch2_reader = &*switch2_reader;
        }
        std::set<dw4::game::Switch2Notice> switch2_noted; // (each Switch 2 Pro notice once a session)
        auto update_prompts = [&] {
            if (!button_prompts) return;
            button_prompts->update(settings);
            button_prompts->set_families({view.prompt_family(0), view.prompt_family(1), view.prompt_family(2), view.prompt_family(3)});
            // (The font loads with the first stage: its glyph cells, again
            // whenever the engine holds another font image.)
            if (const auto* text = engine.get<dw4::engine::TextCtlManager>())
                if (const auto* font = text->font("NORMAL"); font && font->binding && font->binding->image)
                    if (!renderer->prompt_glyphs_from(*font)) renderer->set_prompt_glyphs(dw4::game::prompt_glyphs(*font));
        };
        auto& audio_dump = view.audio_dump;
        auto mix_audio = [&](int frames) { dw4::game::mix_audio(view, engine, frames); };
        // Texture packs: settings.ini [mods] textures (default mods/textures
        // next to the program, else in the working folder); dumps go to
        // mods/dump/textures. Test runs use neither.
        dw4::game::TexturePack texture_pack;
        auto mods_folder = [&](const char* sub) {
            const std::filesystem::path base = program_dir();
            std::error_code error;
            if (!base.empty() && std::filesystem::is_directory(base / "mods", error)) return base / "mods" / sub;
            return std::filesystem::path("mods") / sub;
        };
        // At start the folder is read here; the F1 menu's reloads read it on
        // a thread of their own (PackLoader: a large folder does not stop
        // the game) and hand it over with use_pack once it is read. A pack
        // change keeps the stage's records (GlRenderer::set_texture_pack
        // keys them again); a dump folder switched on decodes the stage's
        // textures again so they are written out.
        dw4::game::PackLoader pack_loader;
        auto pack_folders = [&] {
            return std::make_pair(settings.texture_pack.empty() ? mods_folder("textures") : settings.texture_pack,
                                  settings.dump_textures ? mods_folder("dump/textures") : std::filesystem::path());
        };
        auto use_pack = [&](dw4::game::TexturePack read) {
            const bool dumped = texture_pack.dumping();
            texture_pack = std::move(read);
            if (texture_pack.dumping() && !dumped) renderer->clear_cache();
            renderer->set_texture_pack(&texture_pack);
            if (!texture_pack.index().error.empty()) std::cerr << "texture pack: " << texture_pack.index().error << '\n';
        };
        auto configure_pack = [&] {
            const auto [pack, dump] = pack_folders();
            dw4::game::TexturePack read;
            read.configure(pack, dump);
            use_pack(std::move(read));
        };
        auto reload_pack = [&] {
            auto [pack, dump] = pack_folders();
            pack_loader.start(std::move(pack), std::move(dump));
        };
        if (!options.smoke_frames) {
            configure_pack();
        } else if (std::getenv("DW4_TEXTURE_PACK") || std::getenv("DW4_DUMP_TEXTURES")) {
            // Test runs: DW4_TEXTURE_PACK=dir and / or DW4_DUMP_TEXTURES=dir.
            const char* pack = std::getenv("DW4_TEXTURE_PACK");
            const char* dump = std::getenv("DW4_DUMP_TEXTURES");
            texture_pack.configure(pack ? pack : "", dump ? dump : "");
            renderer->set_texture_pack(&texture_pack);
            if (!texture_pack.index().error.empty()) std::cerr << "texture pack: " << texture_pack.index().error << '\n';
            std::cout << "texture pack: " << texture_pack.replacement_count() << " textures (format " << texture_pack.index().format << ")\n";
        }
        // The graphics line (graphics_facts.hpp): the card, its driver and the
        // options in use, in the log now and when the F1 menu closes with
        // other options, and in every crash.log entry.
        std::string graphics_text;
        auto note_graphics = [&] {
            if (!renderer) return;
            dw4::game::GraphicsFacts facts;
            facts.gl = renderer->gl_strings();
            SDL_GetWindowSizeInPixels(window, &facts.width, &facts.height);
            facts.fullscreen = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
            if (const auto* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window))) facts.display_hz = mode->refresh_rate;
            facts.msaa = samples;
            facts.msaa_asked = g_game_window.samples_asked;
            facts.vsync_asked = settings.vsync && !options.smoke_frames;
            SDL_GL_GetSwapInterval(&facts.swap_interval);
            facts.fps_limit = settings.fps_limit;
            facts.smooth_motion = settings.smooth_motion;
            facts.options = renderer->graphics();
            facts.pack = texture_pack.replacement_count() > 0;
            facts.pack_textures = texture_pack.replacement_count();
            facts.reset_notification = renderer->caps().reset_notification;
            std::string text = dw4::game::graphics_line(facts);
            if (text == graphics_text) return;
            graphics_text = std::move(text);
            std::cout << "graphics (" << dw4::game::local_time_text() << "): " << graphics_text << std::endl;
            dw4::game::set_crash_graphics(graphics_text);
            g_run_mark.graphics(graphics_text);
        };
        note_graphics();
        bool graphics_menu_open = false;
        // The game text's display language (docs/L10N.md): the language packs
        // in lang/ next to the program, settings.ini [preferences] language.
        // Presentation only (the engine takes it between two steps). Test
        // runs show English unless DW4_LANGUAGE names a language; they may
        // read the packs from DW4_LANG_DIR, switch at frames (DW4_L10N_SWITCH
        // "F:code,..." or DW4_L10N_SWITCH_EVERY=N between English and
        // DW4_LANGUAGE) and write the language pictures (DW4_L10N_DUMP=dir).
        dw4::game::Languages languages;
        auto log_language_notes = [&] {
            for (const auto& note : languages.take_notes()) std::cout << "language: " << note << '\n';
        };
        // The PAL import (docs/L10N_PS2.md 8): the map and the fan
        // translation in lang/, its packs in data/lang of the game's folder
        // (test runs: DW4_PAL_DIR; DW4_PAL_IMPORT=<image> imports at the start).
        dw4::game::PalImportPaths pal_paths;
        dw4::game::PalImportJob pal_import;
        {
            std::filesystem::path lang_root = (program_dir().empty() ? std::filesystem::path(".") : program_dir()) / "lang";
            if (const char* folder = std::getenv("DW4_LANG_DIR"); folder && *folder && options.smoke_frames) lang_root = std::filesystem::u8path(folder);
#if defined(SDL_PLATFORM_ANDROID) && !defined(DW4_ANDROID_DET)
            // (Android: the APK's packs into lang/ of the app's folder first,
            // as the PC build copies them next to the program.)
            else
                dw4::game::install_bundled_language_packs(lang_root);
#endif
            pal_paths.lang_root = lang_root;
            pal_paths.out_root = (program_dir().empty() ? std::filesystem::path(".") : program_dir()) / "data" / "lang";
            if (const char* folder = std::getenv("DW4_PAL_DIR"); folder && *folder && options.smoke_frames) pal_paths.out_root = std::filesystem::u8path(folder);
            languages.discover(lang_root, pal_paths.out_root);
            std::string wanted = options.smoke_frames ? std::string("en") : settings.language;
            if (const char* forced = std::getenv("DW4_LANGUAGE"); forced && *forced) wanted = forced;
            if (options.smoke_frames) {
                if (const char* dump = std::getenv("DW4_L10N_DUMP"); dump && *dump) languages.set_dump(std::filesystem::u8path(dump));
                if (const char* list = std::getenv("DW4_L10N_SWITCH"); list && *list) {
                    std::string error;
                    if (!languages.parse_schedule(list, &error)) throw std::runtime_error("DW4_L10N_SWITCH: " + error);
                }
                if (const char* every = std::getenv("DW4_L10N_SWITCH_EVERY"); every && std::atoi(every) > 0)
                    languages.switch_every(std::atoi(every), wanted == "en" ? std::string("de") : wanted);
            }
            std::string message;
            if (wanted != "en" && !languages.select(wanted, &message)) std::cout << "language: " << message << " (the game text stays English)\n";
            if (languages.has_packs() || wanted != "en") std::cout << "language: " << languages.selected() << '\n';
            log_language_notes();
            if (const char* image = std::getenv("DW4_PAL_IMPORT"); image && *image && options.smoke_frames) {
                std::cout << "pal import: " << image << '\n';
                pal_import.start(image, pal_paths);
            }
        }
        auto& gamepads = view.gamepads;
        ScriptedInput scripted;
        if (!options.input_script.empty()) scripted.load(options.input_script);
        // --online-script FILE (test runs of online rooms, tools/online_test):
        // this machine's pad from a list of steps (online_script.hpp).
        dw4::game::OnlineScript online_script;
        if (!options.online_script.empty()) {
            std::string error;
            if (!online_script.load(options.online_script, error)) throw std::runtime_error("online script: " + error);
            if (online && online->character()) online_script.set_card_place(online->character()->box());
        }
        auto& items = view.picture.items;
        auto& shadow = view.picture.shadow;
        auto& camera = view.picture.camera;
        auto& clear = view.picture.clear;
        std::array<dw4::engine::PadSample, 4> pads{};
        auto& rendered_stage = view.picture.rendered_stage;
        auto& movie_decoder = view.picture.movie_decoder;
        auto& movie_serial = view.picture.movie_serial;
        auto& movie_stage = view.picture.movie_stage;
        // DW4_OPEN_MENU=1 opens the F1 menu at start (menu screenshots);
        // DW4_MENU_TAB=<tab> selects that tab when it first shows;
        // DW4_MENU_SECTION=Graphics scrolls the Settings tab to that section.
        bool running = true;
        auto& show_menu = view.show_menu;
        show_menu = std::getenv("DW4_OPEN_MENU") != nullptr;
        auto& menu_tab = view.menu_tab;
        menu_tab = std::getenv("DW4_MENU_TAB") ? std::getenv("DW4_MENU_TAB") : "";
        view.menu_section = std::getenv("DW4_MENU_SECTION") ? std::getenv("DW4_MENU_SECTION") : "";
        // The PC F1 menu's picture proofs (test runs, docs/CONSOLE_MENU.md K0):
        // DW4_MENU_EXPAND=1 every header open, DW4_MENU_STILL=1 the live
        // values fixed, DW4_MENU_SCROLL=page:<n> or <px> the window scrolled
        // there in every frame (stable from the second), logged as
        // "menu-scroll: page n of m" (m: the last page).
        int menu_scroll_page = -1;
        float menu_scroll_px = -1.0f;
        if (options.smoke_frames) {
            dw4::game::set_menu_picture_hooks(std::getenv("DW4_MENU_EXPAND") != nullptr, std::getenv("DW4_MENU_STILL") != nullptr);
            if (const char* scroll = std::getenv("DW4_MENU_SCROLL")) {
                const std::string_view text(scroll);
                if (text.rfind("page:", 0) == 0) menu_scroll_page = std::max(0, std::atoi(scroll + 5));
                else menu_scroll_px = std::max(0.0f, float(std::atof(scroll)));
            }
        }
        float menu_scroll_page_height = 0.0f; // the window's visible content height in the last frame
        std::string menu_scroll_logged;
        // The second screen's panels in a test run (screen2.hpp; test runs
        // read no settings.ini): DW4_SCREEN2_OVERLAY=1 shows the overlay
        // window (the PC's form), DW4_SCREEN2_TAB=status|online|menu|chat|gestures
        // chooses the tab, DW4_SCREEN2_MENU=1 puts DW4_OPEN_MENU's F1 menu on the
        // second screen. DW4_TEST_CONTEXT_LOSS's frames (context_loss_test):
        // at those frames the OpenGL context is lost and made again as
        // Android's SDL does after a lost context (a new context, the old
        // one gone, SDL_EVENT_RENDER_DEVICE_RESET), so both screens' rebuild
        // runs.
        std::vector<int> context_loss_frames;
        if (options.smoke_frames) {
            if (const char* overlay = std::getenv("DW4_SCREEN2_OVERLAY")) settings.screen2_overlay = std::atoi(overlay) != 0;
            if (const char* tab = std::getenv("DW4_SCREEN2_TAB"))
                for (const auto id : {dw4::game::Screen2Tab::online, dw4::game::Screen2Tab::status, dw4::game::Screen2Tab::menu, dw4::game::Screen2Tab::chat,
                                      dw4::game::Screen2Tab::gestures})
                    if (std::string_view(tab) == dw4::game::screen2_tab_id(id)) settings.screen2_tab = id;
            view.menu_on_screen2 = view.show_menu && std::getenv("DW4_SCREEN2_MENU") != nullptr;
            context_loss_frames = context_loss_test().frames;
        }
        auto tab_flags = [&](const char* name) -> ImGuiTabItemFlags {
            if (menu_tab != name) return ImGuiTabItemFlags_None;
            menu_tab.clear();
            return ImGuiTabItemFlags_SetSelected;
        };
        // Save states (this session): four slots, F5 saves and F9 loads slot 1.
        std::array<std::optional<SaveState>, 4> state_slots;
        std::array<std::string, 4> state_errors;
        std::vector<LoggedStep> input_log;
        dw4::game::RandomizerLog run_log;
        dw4::game::gear_book::History gear_log;
        dw4::game::gear_book::Page gear_page;
        dw4::game::appearance::Page appearance_page;
        // An online box uses its account's private cache. Presets and looks
        // never travel in a game card, snapshot or input frame.
        std::filesystem::path gear_root;
        double next_style = 0;
        bool sent_style = false;
        auto select_gear_folder = [&] {
            const auto* character = online ? online->character() : nullptr;
            const std::filesystem::path empty;
            const auto& root = options.smoke_frames ? empty : !online ? randomizer_folder :
                character ? character->card().folder() : empty; // online_card_folder already isolates boxes
            if (gear_root == root) return;
            gear_root = root;
            gear_page.folder = root.empty() ? empty : root / "gear";
            appearance_page.folder = root.empty() ? empty : root / "appearance";
            next_style = 0;
            sent_style = false;
        };
        select_gear_folder();
        appearance_page.test_colors = options.smoke_frames && std::getenv("DW4_TEST_APPEARANCE");
        bool load_step_drawn = false, last_step_loaded = false;
        auto& items_current = view.picture.items_current; // `items` is the draw list of the last update
        dw4::game::SerialMark log_serial; // the stage load input_log starts at (stage_mark)
        std::string state_message;
        auto message_until = std::chrono::steady_clock::now();
#if defined(__ANDROID__) && defined(DW4_ROLLBACK)
        if (home_options.enabled && !engine_home.enabled()) {
            state_message = "Rollback unavailable on this device. Using standard online controls.";
            message_until += std::chrono::seconds(8);
        }
#endif
        // DW4_STATE_TEST=N (test runs): save at frame N, run to the end, load
        // and run again, comparing every frame's fingerprint.
        const int state_test = options.smoke_frames && std::getenv("DW4_STATE_TEST") ? std::atoi(std::getenv("DW4_STATE_TEST")) : 0;
        int state_pass = 1, state_mismatch = -1;
        bool state_test_save = false; // saves after the picture, like F5 or the menu
        std::string state_test_refused; // why the state test's save was refused (can_save)
        std::vector<std::uint64_t> state_fingerprints;
        auto& settings_changed = view.settings_changed;
        // F1 Saves tab: the boxes of the slots (read again every 2 s while
        // shown), the import preview and the file dialog's answer (it may
        // come from another thread).
        struct SavesTab {
            std::array<std::optional<std::array<dw4::save::BoxSummary, 4>>, 2> boxes;
            std::array<bool, 2> has_file{};
            std::chrono::steady_clock::time_point read_at{};
            char path[1024]{};
            std::optional<dw4::save::ImportSource> source;
            std::array<bool, 4> chosen{};
            std::array<int, 4> into{0, 1, 2, 3};
            int slot = 0;
            std::string message;
            std::mutex dialog_mutex;
            std::string dialog_path;
            std::atomic<bool> dialog_done{false};
        };
        static SavesTab saves_tab;
        // The console menu's Saves > Import a GameCube save (Android's F1;
        // save_import_page.hpp): the system's picker, then the boxes. A test
        // run's DW4_MENU_IMPORT=<file> is that page's file from the start.
        static dw4::game::SaveImportPage save_import_page;
        if (const char* file = std::getenv("DW4_MENU_IMPORT"); file && *file && options.smoke_frames) save_import_page.load(file);
        // F1 Saves > Cloud backup (docs/SEAMLESS.md 9; outside rooms only).
        dw4::game::CloudBackupPanel cloud_panel(online_folder, DW4_PC_VERSION, int(dw4::game::kOnlineProtocol));
        // DW4_MENU_CLOUD=account:password[:upload|download] (test runs): the
        // cloud backup panel logs in at its first draw and runs the action.
        if (const char* cloud_test = std::getenv("DW4_MENU_CLOUD"); cloud_test && options.smoke_frames) {
            const std::string text = cloud_test;
            const auto a = text.find(':'), b = a == std::string::npos ? a : text.find(':', a + 1);
            if (a != std::string::npos)
                cloud_panel.set_test(text.substr(0, a), text.substr(a + 1, b == std::string::npos ? std::string::npos : b - a - 1),
                                     b == std::string::npos ? std::string() : text.substr(b + 1));
        }
        auto& capture = view.capture;
        auto& next_present = view.next_present;
        next_present = std::chrono::steady_clock::now();
        float online_audio_ratio = 1.0f; // the audio stream's frequency ratio in an online room
        std::uint64_t net_submitted = std::uint64_t(net.active() ? net.start().delay : 0);
        // Smooth motion above 60 presents per second (settings.ini smooth_motion).
        auto& interpolator = view.interpolator;
        // Seamless co-op: the steps START is held while the local member is
        // defeated (give up after kGiveUpFrames).
        int give_up_held = 0;
        constexpr int kGiveUpFrames = 120;
        auto& present_interval = view.present_interval;
        view.last_present = std::chrono::steady_clock::now();
        int frame = 0;
        // ---- Presence features: overhead name tags, Discord Rich Presence,
        // achievements. Host only: they read the engine after a step and
        // never write it (the engine's port events are observe-only).
        //
        // A new engine (state load, console reboot, online start) starts the
        // achievement tracker's stage over. Online the session counts the
        // visits: a resync's new engine goes on in the same one.
        std::uint64_t engine_generation = 0;
        // The stage (its load's mark and the generation) a save state was loaded
        // in: no achievement counts until the next stage load.
        std::optional<dw4::game::SerialMark> state_loaded_stage;
        auto stage_key = [&] {
            auto key = dw4::game::stage_mark(engine);
            if (online) key.serial = online->session().visits();
            key.serial ^= engine_generation << 40;
            return key;
        };
        auto own_slot = [&] { return net.active() ? net.local_slot() : online ? online->session().own_slot() : engine.view_slot(); }; // (offline: slot 0 unless a seamless co-op test run sets the view slot)
        // This machine's player's place (presentation: the ghost figures' cap and camera fade).
        auto own_position = [&]() -> std::optional<dw4::engine::Vec3f> {
            if (const auto* models = engine.get<dw4::engine::ModelCtrlManager>())
                if (const auto* player = models->player(own_slot()); player && player->node && player->generated)
                    return dw4::engine::Vec3f{player->node->matrix(3, 0), player->node->matrix(3, 1), player->node->matrix(3, 2)};
            return std::nullopt;
        };
        // Overhead name tags (settings.ini [hud]; test runs: DW4_LABELS=
        // auto|all|others|off, others: auto without the own tag; settings: as
        // settings.ini says; DW4_TRACE_LABELS=N prints their screen positions
        // and the AFK marks every N frames, without a window too).
        auto& labels = view.labels;
        // Ghost figures (ghost_figures.hpp, SEAMLESS.md 12): the other room
        // members in this hub stage as their Digimon, from their presence;
        // presentation only (DW4_GHOSTS=0 turns them off; DW4_TRACE_GHOSTS=N
        // prints them every N frames in test runs). `present_remote`: the
        // room members' presence samples of this loop pass (the figures and
        // the remote tags use the same ones).
        dw4::game::GhostFigures ghosts(extra_forms.ghost_playback(engine));
#ifdef DW4_STEAMVR
        double vr_next = 0;
        bool vr_shared = false;
#endif
        dw4::game::online::look::LobbyLooks lobby_looks;
        bool look_hint = false;
        const bool ghosts_enabled = !std::getenv("DW4_GHOSTS") || std::string_view(std::getenv("DW4_GHOSTS")) != "0";
        const int trace_ghosts = options.smoke_frames && std::getenv("DW4_TRACE_GHOSTS") ? std::atoi(std::getenv("DW4_TRACE_GHOSTS")) : 0;
        std::vector<dw4::game::online::RemoteSample> present_remote;
        // Gestures (gestures.hpp, docs/DEVELOPMENT.md): the players' gestures,
        // the wheel, and the buttons of the pages and the second screen.
        // Pictures only: they read the engine after its steps and hand
        // render() the poses; nothing of them is in a state, a hash or a
        // sealed pad. (After `ghosts`, which reads and keeps the forms'
        // packages: they go before it.)
        dw4::game::GestureWheel gesture_wheel;
        dw4::game::GestureUi gesture_ui;
        dw4::game::Gestures gestures(ghosts);
        running_gestures = &gestures;
        struct GesturesEnd {
            dw4::game::Gestures*& running;
            ~GesturesEnd() { running = nullptr; }
        } gestures_end{running_gestures};
        std::uint64_t gesture_steps = 0; // the live steps so far (the wheel's step clock: it never goes back)
        bool gesture_menu = false;       // the F1 menu was open at the wheel's last look
        GestureTest gesture_test(options.smoke_frames ? std::getenv("DW4_GESTURE") : nullptr);
        bool gesture_wheel_logged = false; // (a menu script's run: the wheel opens and closes in its log)
        // The slot a pad of this machine plays (-1: none).
        auto gesture_slot = [&](int pad) { return !online && !net.active() ? pad : pad == 0 ? std::clamp(own_slot(), 0, 3) : -1; };
        // Another engine, a loaded state, a session's start or end: no gesture goes on, no wheel stays open.
        auto gestures_over = [&] {
            follow.reset();
            gestures.clear();
            gesture_wheel.close();
        };
        auto gesture_say = [&](const std::string& text) {
            state_message = text;
            message_until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            if (options.smoke_frames) dw4::game::menu_log("[" + std::to_string(frame) + "] gesture message: " + text);
        };
        auto gesture_request = [&](int slot, int id) {
            if (slot < 0) return;
            switch (gestures.request(slot, id, steady_seconds())) {
            case dw4::game::GestureAnswer::accepted:
            case dw4::game::GestureAnswer::stopped:
            case dw4::game::GestureAnswer::unknown: break;
            case dw4::game::GestureAnswer::locked: gesture_say(dw4::game::gesture_lock(*dw4::game::find_gesture(id))); break;
            case dw4::game::GestureAnswer::lobby_only: gesture_say(dw4::game::kGestureLobbyOnly); break;
            case dw4::game::GestureAnswer::wait: gesture_say(dw4::game::kGestureWait); break;
            case dw4::game::GestureAnswer::no_figure: gesture_say(dw4::game::kGestureStandStill); break;
            }
        };
        double ghost_cost_max = 0, present_max = 0; // (DW4_TRACE_GHOSTS: the figures' own milliseconds a pass, the longest present)
        int ghost_trace_bucket = -1;
#ifdef DW4_GHOST_PROBE
        // Round I1a's ghost measurement (docs/SEAMLESS.md 19.13; the build
        // option DW4_GHOST_PROBE, never in a player build). Test runs only:
        // DW4_PROBE_GHOSTS=N stands N figures (forms and weapons in turn, half
        // of them walking a small circle) around the own player in a hub stage
        // without an online session; DW4_PROBE_GHOSTS_REPORT=P prints every P
        // drawn passes the pass time (pass start to after the swap, with a
        // glFinish first, so the GPU's work counts), the figures' update and
        // draw time and the pose / traversal split (mean, p50, p99, max).
        const int probe_ghosts = options.smoke_frames && std::getenv("DW4_PROBE_GHOSTS") ? std::atoi(std::getenv("DW4_PROBE_GHOSTS")) : 0;
        const int probe_report = std::getenv("DW4_PROBE_GHOSTS_REPORT") ? std::max(1, std::atoi(std::getenv("DW4_PROBE_GHOSTS_REPORT"))) : 0;
        std::vector<double> probe_pass_ms, probe_figures_ms, probe_pose_ms, probe_traverse_ms, probe_items;
        // DW4_PROBE_GHOSTS_SPREAD: units between two figures of the spiral (default 6).
        const float probe_spread = std::getenv("DW4_PROBE_GHOSTS_SPREAD") ? float(std::atof(std::getenv("DW4_PROBE_GHOSTS_SPREAD"))) : 6.0f;
        double probe_update_ms = 0;
        int probe_drawn = 0, probe_reused = 0;
        auto probe_print = [&](const char* what, std::vector<double>& v) {
            if (v.empty()) return;
            std::sort(v.begin(), v.end());
            double sum = 0;
            for (const double x : v) sum += x;
            std::printf("  %-10s mean %.3f p50 %.3f p99 %.3f max %.3f%s\n", what, sum / double(v.size()), v[v.size() / 2],
                        v[std::min(v.size() - 1, v.size() * 99 / 100)], v.back(), std::string_view(what) == "items" ? "" : " ms");
            v.clear();
        };
#endif
        const int trace_labels = options.smoke_frames && std::getenv("DW4_TRACE_LABELS") ? std::atoi(std::getenv("DW4_TRACE_LABELS")) : 0;
        view.trace_labels = trace_labels;
        auto& traced_occlusion = view.traced_occlusion; // the labels the last picture hid (traces)
        auto label_rule = [&] { return view.label_rule(engine.online().enabled); }; // (online: the own tag also while alone)
        // Discord Rich Presence (settings.ini [discord]). Test runs talk only
        // to a test pipe (DW4_DISCORD_PIPE=<pipe name prefix>), never to a
        // running Discord; DW4_TRACE_PRESENCE=1 prints each new activity.
        std::optional<dw4::game::DiscordPresence> discord;
#ifndef DW4_LOCAL_TEST_ONLY
        const char* discord_pipe = options.smoke_frames ? std::getenv("DW4_DISCORD_PIPE") : nullptr;
        if (!options.smoke_frames || discord_pipe) {
            dw4::game::DiscordPresence::Options discord_options;
            if (discord_pipe) discord_options.pipe_prefix = discord_pipe;
            discord.emplace(discord_options);
        }
#endif
        const bool trace_presence = options.smoke_frames && std::getenv("DW4_TRACE_PRESENCE");
        auto unix_now = [] {
            return std::int64_t(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
        };
        const std::int64_t session_started = unix_now();
        std::optional<dw4::game::discord::Activity> traced_activity;
        // An online instance's party (docs/SEAMLESS.md 13, 19.4: the party's
        // size from round I4, until then the instance's x/4): an id that names
        // no instance; Discord shows "(n of 4)" after the state. At home: none.
        auto room_party = [&](dw4::game::discord::Activity& activity) {
            if (!online || !online->session().in_instance()) return;
            activity.party_id = dw4::game::discord::party_id("wid-" + std::to_string(online->session().wid()) + "-" + std::to_string(online->session().host()));
            activity.party_size = std::clamp(online->session().instance_players(), 1, 4);
            activity.party_max = 4;
        };
        auto presence_activity = [&] {
            dw4::game::discord::Activity activity;
            activity.start = session_started;
            room_party(activity);
            const std::string stage = engine.stage_name();
            const auto* sys = engine.get<dw4::engine::GameSystem>();
            const int slot = own_slot();
            const bool menus = stage.empty() || dw4::game::is_menu_stage(stage) || engine.rebooting() || !sys ||
                               !sys->players[std::size_t(slot)].joined || !sys->players[std::size_t(slot)].stats.ready;
            if (menus) {
                activity.details = "In Menus";
                if (online) activity.state = "Online";
                activity.large_image = dw4::game::kLogoImageKey;
                activity.large_text = "Digimon World 4";
                return activity;
            }
            const auto& player = sys->players[std::size_t(slot)];
            const auto* form = dw4::game::form_by_species(player.stats.species);
            if (!form) form = dw4::game::form_by_model(player.digimon);
            activity.details = std::string(form ? form->name : "Digimon") + " Lv " + std::to_string(player.stats.level);
            const auto* area = dw4::game::find_area(stage);
            activity.state = area ? dw4::game::area_display_name(*area) : stage;
            activity.state += " - ";
            activity.state += dw4::game::difficulty_name(sys->difficulty);
            activity.large_image = area ? area->key : dw4::game::kLogoImageKey;
            activity.large_text = area ? area->region : "Digimon World 4";
            if (net.active()) activity.large_text += " - online co-op, " + std::to_string(net.start().players) + " players";
            if (online) activity.large_text += " - online";
            if (form) activity.small_image = form->key;
            activity.small_text = dw4::game::difficulty_name(sys->difficulty);
            return activity;
        };
        // Achievements (settings.ini [achievements]; saves/profile.dat next
        // to the program). Test runs only with DW4_ACHIEVEMENTS=1, their
        // profile in DW4_PROFILE (none written without it);
        // DW4_TRACE_EVENTS=1 prints the engine's port events.
        const bool achievements_test = options.smoke_frames && std::getenv("DW4_ACHIEVEMENTS");
        const bool trace_events = options.smoke_frames && std::getenv("DW4_TRACE_EVENTS");
        std::filesystem::path profile_path;
        if (!options.smoke_frames) {
            if (const auto program = program_dir(); !program.empty()) profile_path = program / "saves" / "profile.dat";
        } else if (const char* file = std::getenv("DW4_PROFILE")) {
            profile_path = file;
        }
        dw4::game::AchievementTracker achievements(profile_path.empty() ? dw4::game::AchievementProfile{}
                                                                        : dw4::game::AchievementProfile::load(profile_path).value_or(dw4::game::AchievementProfile{}));
        auto achievements_on = [&] { return options.smoke_frames ? achievements_test : settings.achievements; };
        auto last_profile_save = std::chrono::steady_clock::now();
        auto save_profile = [&] {
            if (!profile_path.empty() && achievements.dirty() && achievements.profile().save(profile_path)) achievements.clear_dirty();
            last_profile_save = std::chrono::steady_clock::now();
        };
        // The Digimon Lexicon (lexicon.hpp) and the results after a boss
        // (run_tracker.hpp): they count with the achievements on or off, in a
        // test run only with DW4_ACHIEVEMENTS=1. The lexicon's book is the
        // same profile file.
        const bool counts_on = !options.smoke_frames || achievements_test;
        dw4::game::LexiconCounter lexicon_counter;
        dw4::game::LexiconSight lexicon_sight;
        dw4::game::LexiconTexts lexicon_texts;
        dw4::game::LexiconNotices lexicon_notices;
        dw4::game::RunTracker run_tracker;
        dw4::game::CombatMeter combat_meter;
        bool timed_assisted = false;
        dw4::game::TimedBest timed_previous;
        dw4::game::RunTotalsLink run_totals; // (online: every member's own row of the result)
        // DW4_TEST_BEST_TIMES=1 in a development build's test run: a scripted
        // walk with cheats may set a best time.
#ifdef DW4_ONLINE_DEV
        const bool best_times_test = options.smoke_frames && std::getenv("DW4_TEST_BEST_TIMES");
#else
        constexpr bool best_times_test = false;
#endif
        if (counts_on && dw4::game::lexicon_start(achievements.profile(), unix_now())) achievements.touch();
        // (The kinds' pictures: a folder beside the saves that may be deleted at any time.)
        if (const auto program = program_dir(); !options.smoke_frames && !program.empty())
            view.lexicon_pictures.configure(program / "cache" / "lexicon", data_hash(engine.resources()));
        struct Toast {
            std::string title, text;
            std::chrono::steady_clock::time_point until;
        };
        std::deque<Toast> toasts;
        float toasts_below = 0; // (the results after a boss they went below, while one stands)
        dw4::engine::BonusRates last_bonus;
        // Release 0.2.6: the online chat's keys, box and notice (chat_overlay.hpp; presentation only).
        dw4::game::ChatOverlay chat_overlay;
        dw4::game::TouchControls touch;
#if defined(SDL_PLATFORM_ANDROID) && !defined(DW4_ANDROID_DET)
        const bool touch_enabled = !options.smoke_frames;
#elif defined(DW4_LOCAL_TEST_ONLY)
        const bool touch_enabled = std::getenv("DW4_TOUCH_UI") != nullptr;
#else
        constexpr bool touch_enabled = false;
#endif
        dw4::game::FolderNotices folder_notices; // (a refused pickup's toast, folder_notice.hpp)
        dw4::game::StoryNotices story_notices;   // (the way to the Dread Note, story_notice.hpp)
        dw4::game::FormNotices form_notices;     // (the additional form of a finished story, form_notice.hpp)
        dw4::game::SwitchNotices switch_notices; // (the floor switches before a gate, switch_notice.hpp)
        dw4::game::TravelPlayers travel_players; // (the travel window's page "Players", travel_players.hpp)
        bool go_back_b_held = false; // (round I1b: B on a GO's held loading screen, pressed once)
        bool go_back_a_held = false; // (and A on the host's question there)
        // The account and room screens (online_ui.hpp): over the title (its
        // menu's third entry "Online" opens them), the F1 Online tab, the test
        // run's script (--online-ui).
        dw4::game::OnlineUiState online_ui;
        online_ui.chat_font = body_font;
        dw4::game::TitleEntry title_entry; // the title menu's third entry in the picture
        dw4::game::TitleOnline title_online;
        bool title_online_shown = false; // the screens over the title (the last frame)
        bool online_tab_shown = false;   // F1 shows the Online tab (the last frame)
        bool screen2_online_shown = false; // the second screen's Online panel showed (the last frame; screen2.hpp)
        bool menu_shown_before = false;  // the F1 menu was open in the last frame (it opens on Online in the world)
        bool instance_line_shown = false; // the line under the own status window showed in the last frame (19.5.4)
        dw4::game::RoomLive last_room_live; // the last frame's session facts (a UI test run's wait-instance and wait-members)
        // After the screens close, the game's pad waits until every button
        // is up (the B that closed them must not also cancel the menu).
        auto& pad_latch = view.pad_latch;
        // A text field over the running game had the keyboard in the last
        // pass (the second screen's Chat tab or panels: the overlay, the
        // Thor's lower screen).
        bool field_typed = false;
        // Presses this program makes on player 1's pad: F1's "Open fast travel"
        // and a UI test run's.
        dw4::game::FedPress fed_press;
        std::array<dw4::game::PadHelper, 4> combat_pads{};
        dw4::game::ExitAnswer exit_answer; // Area changes: Go at once
        std::string hole_hint_stage;       // the stage the Security Hole hint came in last
        std::string ui_shot;            // a screenshot the script asked for this frame
        dw4::game::OnlineUiScript ui_script;
        if (!options.online_ui.empty()) {
            std::string error;
            if (!ui_script.load(options.online_ui, error)) throw std::runtime_error("online-ui: " + error);
        }
        // The controller's View / Back button opens and closes the F1 menu
        // (dw4::game::host_event), a UI test run's "view" too.
        auto view_button = [&] { dw4::game::toggle_menu(view); };
        // Opens the online screens over the title (the menu's Online entry;
        // a test run's "panel open").
        auto open_title_online = [&] {
            if (!lobby) return;
            title_online.active = title_online.focus = true;
#ifdef DW4_STEAMVR
            title_online.vr_controls = view.steamvr != nullptr;
#endif
            show_menu = false;
            if (!lobby->opened()) lobby->open();
        };
        // Keys a UI test run presses into the menus (pressed one frame, released the next).
        std::vector<int> ui_keys, ui_keys_down;
        // Round I1a's Play (SEAMLESS.md 19.5.1, online/title_driver.hpp): the
        // title's Game Start and the box's Call Digimon behind one loading
        // screen, straight into the own lobby; never with an online test
        // script or an input script (their campaign bot drives the title as
        // before).
        dw4::game::online::TitleDriver title_driver;
        double welcome_at = -1; // the drive reached the lobby: "Welcome back, ..." then (GET /world asked first)
        std::map<std::string, bool> exit_mats_home; // "stage/mat": the exit mat's script names only hub stages (the host's exit line)
        auto start_title_drive = [&] {
            if (!online || online_script.active() || !options.input_script.empty()) return;
            dw4::game::online::TitleDriver::Config config;
            // The card box holding the online character (none: a new account's
            // first character, the original new-character flow).
            if (auto* character = online->character())
                if (const auto gci = character->card().read(); gci && dw4::save::valid_save_gci(*gci))
                    config.box = dw4::game::online::character_box(*gci, character->box());
            config.difficulty = online->room().difficulty; // (--online-difficulty, development builds)
            title_driver.start(config);
            welcome_at = -1; // (an earlier session's welcome that never came: gone)
            std::cout << "online: Play drives the title (" << (config.box ? "box " + std::to_string(*config.box) : std::string("no online character yet"))
                      << ")\n";
        };
        if (online && options.online.wanted()) start_title_drive();
#ifdef DW4_ONLINE_DEV
        // DW4_TEST_TITLE_DRIVE=BOX (development test runs, offline): Play's
        // title drive on this run's own title with the card's box BOX, the
        // app's input path without a server (ctest online_title drives the
        // engine alone).
        const char* title_drive_test = options.smoke_frames ? std::getenv("DW4_TEST_TITLE_DRIVE") : nullptr;
        if (title_drive_test && !online) title_driver.start({std::clamp(std::atoi(title_drive_test), 0, 3), std::nullopt, 5400});
#else
        constexpr const char* title_drive_test = nullptr;
#endif
        // An old save the one-time move into saves/savedata.dat could not
        // copy (save_store.cpp): the player hears of it at once.
        for (const auto& warning : save_choice.warnings)
            toasts.push_back({"Saves", warning, std::chrono::steady_clock::now() + std::chrono::seconds(15)});
        // The last run's crash (crash_report.hpp): where its report is, once.
        if (const auto crash = dw4::game::take_crash_notice()) {
            std::cout << "crash report: the last run crashed; its report is crash/" << crash->file << '\n';
            toasts.push_back({crash->title, crash->text, std::chrono::steady_clock::now() + std::chrono::seconds(20)});
        } else if (g_run_mark.left()) {
            toasts.push_back({"Last run", dw4::game::kLeftRunNotice, std::chrono::steady_clock::now() + std::chrono::seconds(15)});
        }
        dw4::game::AchievementGate last_gate = dw4::game::AchievementGate::open;
        dw4::game::SerialMark taint_stage{~0ull};
        bool stage_cheats = false, stage_rebalanced = false;
        auto achievement_gate = [&]() {
            using Gate = dw4::game::AchievementGate;
            // The campaign / explore bots and scripted walks drive the player.
            if (scripted.active_goto(frame)) return Gate::bot;
            const auto key = stage_key();
            if (key != taint_stage) {
                taint_stage = key;
                stage_cheats = stage_rebalanced = false;
            }
            const auto& cheats = engine.cheats();
            stage_cheats |= cheats.god || cheats.infinite_mp || cheats.one_hit;
            // (0.2.6: the GM tools' one-hit / God close the gate as the
            // offline cheats do, 026_GM_design.md 4.)
            stage_cheats |= (engine.online().staff.one_hit | engine.online().staff.god | engine.online().staff.auto_revive) != 0 ||
                            engine.timed_run().rules.practice();
            stage_rebalanced |= cheats.exp_rate != 100 || cheats.damage_dealt != 100 || cheats.damage_taken != 100;
            if (stage_cheats) return Gate::cheats;
            if (stage_rebalanced) return Gate::rebalancing;
            if (state_loaded_stage && *state_loaded_stage == key) return Gate::save_state;
            return Gate::open;
        };
        auto achievement_step = [&] {
            dw4::game::AchievementStep step;
            const auto& run = engine.cheats().randomizer;
            step.fixed_signatures = (run.rules == dw4::engine::randomizer::kRulesPlaces &&
                                     (run.options & dw4::engine::randomizer::option::loot) != dw4::engine::randomizer::option::loot_tables) ||
                                    (online && !run.active());
            step.stage = engine.stage_name();
            step.live = !engine.loading() && engine.presenting() && engine.stage_active() && !dw4::game::is_menu_stage(step.stage);
            step.online = net.active();
            step.hosting = net.active() && net.role() == dw4::game::NetSession::Role::host;
            step.online_players = net.active() ? net.start().players : 0;
            const auto load = stage_key();
            step.stage_serial = load.serial;
            step.stage_undone = load.undone;
            // An online room (SEAMLESS.md 11): this machine's slot only, the
            // story is the room owner's, the room's members count.
            const int room_slot = online ? std::clamp(own_slot(), 0, 3) : 0;
            if (online) {
                step.online = true;
                step.own_slot = room_slot;
                step.shared_story = true;
                // Round I1a (19.8.9): the session's facts (the world has no
                // room to ask): the story is the own at home and the host's in
                // an instance; the instance's players; "Connected" only as a
                // guest in someone else's instance.
                const auto& world = online->session();
                step.story_owner = step.hosting = !world.in_instance() || world.is_host();
                step.online_players = std::max(1, world.instance_players());
                step.joined_other = world.in_instance() && !world.is_host();
                if (online_achievements) online_achievements->set_world_facts(step.story_owner, step.online_players);
            }
            if (const auto* sys = engine.get<dw4::engine::GameSystem>()) {
                step.difficulty = sys->difficulty;
                for (int slot = 0; slot < 4; ++slot) {
                    auto& seen = step.players[std::size_t(slot)];
                    seen = dw4::game::achievement_player(*sys, slot);
                    seen.local = online ? slot == room_slot : !net.active() || slot == net.local_slot();
                }
                for (const auto& [card, owned] : sys->players[std::size_t(room_slot)].cards) step.cards += owned == 1 ? 1 : 0;
            }
            // (find, not operator[]: a read must not add entries.)
            for (std::int32_t flag = 89; flag <= 98; ++flag)
                if (const auto found = engine.flags().find(flag); found != engine.flags().end() && found->second) ++step.numemon_freed;
            return step;
        };
        // Randomizer runs (item drops, enemy or loading zone shuffle) unlock
        // into their own list.
        auto randomized = [&] {
            const auto& cheats = engine.cheats();
            return cheats.randomizer.active() || (online && online->room().settings.run.active());
        };
        // The Digimon Lexicon and the results after a boss, after every step
        // this machine's players play themselves (offline and on LAN every
        // one). Read only: nothing of it reaches the engine.
        bool book_complete = dw4::game::lexicon_totals(achievements.profile()).found == dw4::game::kLexiconKinds;
        auto observe_counts = [&](dw4::game::AchievementStep& step, const std::vector<dw4::engine::PortEvent>& events) {
            if (engine.replay() || (online && !online->session().own_step())) return;
            const bool state_loaded = state_loaded_stage && *state_loaded_stage == dw4::game::SerialMark{step.stage_serial, step.stage_undone};
            if (!engine.timed_run().active() && !engine.timed_run().summary()) timed_assisted = false;
            else timed_assisted |= state_loaded || last_gate != dw4::game::AchievementGate::open;
            if (dw4::game::record_timed_result(engine, achievements.profile(), timed_assisted, timed_previous)) {
                achievements.touch();
                save_profile();
            }
            if (engine.timed_run().finals()) return;
            dw4::game::LexiconStep facts;
            facts.stage = step.stage;
            facts.visit = step.stage_serial;
            facts.difficulty = step.difficulty;
            facts.live = step.live;
            for (std::size_t slot = 0; slot < facts.local.size(); ++slot) facts.local[slot] = step.players[slot].joined && step.players[slot].local;
            facts.gate = last_gate;
            facts.mixed_enemies = engine.enemy_run().enemies() != 0;
            facts.now_unix = unix_now();
            const auto seen = lexicon_sight.look(engine, view.slots, step.live, step.stage_serial);
            const auto changes = lexicon_counter.observe(facts, events, seen);
            // Both books take the same; `found`: what the open one had not met.
            auto found = dw4::game::lexicon_apply(achievements.profile(), changes);
            if (!found.empty()) book_complete = dw4::game::lexicon_totals(achievements.profile()).found == dw4::game::kLexiconKinds;
            if (!online) step.lexicon_complete = book_complete;
            if (!changes.empty()) achievements.touch();
            if (online && online_achievements) found = online_achievements->count_lexicon(changes, facts.now_unix);
            if (options.smoke_frames)
                for (const auto& change : changes) std::printf("[%d] lexicon %s %lld\n", frame, change.key.c_str(), (long long)change.value);
            for (const int kind : found) view.lexicon_pictures.met(kind);
            // The notice at a first meeting: one at a time, never in a boss
            // fight, off with the unlock notices.
            lexicon_notices.met(found, step.stage, step.stage_serial);
            if (const int kind = lexicon_notices.step(view.hud_clock(engine), step.stage, step.stage_serial, events,
                                                      lexicon_notices.waiting() && dw4::game::boss_bar(engine).has_value(),
                                                      settings.achievement_popups || options.smoke_frames)) {
                const std::string name = dw4::game::lexicon_kind(kind)->name;
                if (options.smoke_frames) std::printf("[%d] toast Lexicon: %s\n", frame, name.c_str());
                toasts.push_back({"Lexicon", name, std::chrono::steady_clock::now() + std::chrono::seconds(4)});
            }
            if (engine.timed_run().active()) return;
            auto run = dw4::game::run_step(engine, step, online ? &online->session() : nullptr, state_loaded);
            run.assisted = last_gate != dw4::game::AchievementGate::open && !best_times_test;
            run.randomizer = randomized();
            run.now = steady_seconds();
            auto result = run_tracker.observe(run, events);
            if (result) {
                // The best times of this device (best_times.hpp), online too: saved at once.
                if (dw4::game::keep_best_time(achievements.profile(), *result)) {
                    run_tracker.update(*result);
                    achievements.touch();
                    save_profile();
                    if (options.smoke_frames) std::printf("[%d] %s\n", frame, dw4::game::best_time_note(*result).c_str());
                }
                view.results.offer(*result, view.hud_clock(engine));
            }
            // Online the own row goes to the others, and theirs take the place of what was counted for them here.
            if (online)
                if (const auto told = run_totals.step(online->session(), result ? &*result : nullptr, steady_seconds())) {
                    run_tracker.update(*told);
                    view.results.refresh(*told);
                    if (options.smoke_frames) {
                        std::printf("[%d] result %u with the others' rows: %s, %s\n", frame, told->serial, told->dungeon.c_str(), dw4::game::run_time_text(told->milliseconds).c_str());
                        for (const auto& row : told->rows)
                            std::printf("[%d]   %s%s%s: %s\n", frame, row.name.c_str(), row.own ? " (own)" : "", dw4::game::joined_later(*told, row) ? ", joined later" : "",
                                        row.counted ? (std::to_string(row.damage) + " " + std::to_string(row.defeated) + " " + std::to_string(row.best_hit)).c_str() : "-");
                    }
                }
        };
        // The native menu moves on every peer. Only its owner changes local
        // settings. The actions are bound below, before the first step.
        dw4::game::F1Actions f1;
        bool previous_lan = false, previous_world = false;
        // After every step: the step's events into the tracker.
        auto observe_step = [&](const dw4::game::StepOutputs& out, std::uint8_t& form_page) {
            const auto& events = out.events;
            for (const auto& event : events) {
                using Kind = dw4::engine::PortEvent::Kind;
                if (event.kind == Kind::save_keeper && online && !engine.replay() && event.slot == own_slot()) {
                    const auto now = std::chrono::steady_clock::now();
                    if (std::any_of(toasts.begin(), toasts.end(), [now](const Toast& t) { return t.title == "Save Keeper" && t.until > now; }))
                        continue;
                    const char* text = languages.selected() == "de"
                        ? "Online wird dein Fortschritt automatisch gespeichert. Das Spiel prÃ¼ft jede Minute auf Ã„nderungen. SchlieÃŸe dafÃ¼r das MenÃ¼."
                        : "Online progress saves automatically. The game checks for changes every minute. Close your menu to let it save.";
                    if (options.smoke_frames) std::printf("[%d] toast Save Keeper: %s\n", frame, text);
                    toasts.push_back({"Save Keeper", text, now + std::chrono::seconds(6)});
                    continue;
                }
                if (event.kind == Kind::option_changed) {
                    using Key = dw4::engine::game_options::Key;
                    const int slot = event.slot == -1 ? 0 : event.slot;
                    if (slot < 0 || slot >= 4 || ((online || net.active()) && slot != own_slot()) || engine.replay()) continue;
                    if (event.value < 0 || event.value >= int(Key::count)) continue;
                    if (dw4::game::game_options_host::change(view, f1, Key(event.value), event.extra)) {
                        refresh_options = true;
                        if (!options.smoke_frames && view.settings_changed && view.settings.save()) view.settings_changed = false;
                    }
                    continue;
                }
                if (event.kind != Kind::character_called && event.kind != Kind::new_character && event.kind != Kind::digivolution) continue;
                // Only local cards and LAN games own equipment sets. Never read or
                // write an online character's sidecar, even after an offline session.
                if (online) continue;
                dw4::game::form_gear::observe(engine, event, randomizer_folder, gear_enabled(), net.active() ? &net.start() : nullptr, own_slot());
                if (net.active() && event.kind == Kind::digivolution && event.slot >= 0 && event.slot < 4) {
                    if (const auto* sys = engine.get<dw4::engine::GameSystem>()) {
                        const auto& p = sys->players[std::size_t(event.slot)];
                        if (p.joined && p.form_sets_on) net.remember_gear(event.slot, p.unique, p.form_sets);
                    }
                }
            }
            view.slots = dw4::game::local_slots(bool(online), net.active(), own_slot());
            if (trace_events)
                for (const auto& e : events)
                    std::printf("[%d] event %s slot=%d value=%d extra=%d %s\n", frame, dw4::engine::port_event_name(e.kind), e.slot, e.value,
                                e.extra, e.text.c_str());
            // Player 1's new games (the randomizer binds only those).
            for (const auto& e : events)
                if (e.kind == dw4::engine::PortEvent::Kind::new_character && e.slot == 0) new_characters.insert(std::uint32_t(e.value));
            // The online character: the save room's card writes go up (SEAMLESS.md 9).
            if (online) online->port_events(events);
#ifdef DW4_STEAMVR
            if (view.steamvr && !engine.replay()) view.steamvr->combat_events(events, own_slot());
#endif
            // The full-folder notice (folder_notice.hpp): a pickup refused to
            // a player of this machine (offline every player, LAN and online
            // the own slot) as a toast; test runs print it.
            if (!engine.replay())
                for (const auto& e : events) {
                    using Event = dw4::engine::PortEvent::Kind;
                    if (e.kind != Event::pickup_refused && e.kind != Event::pickup_banked && e.kind != Event::bits_stowed && e.kind != Event::gear_restored) continue;
                    const bool local = view.slots(e.slot);
                    int joined = 0;
                    if (const auto* sys = engine.get<dw4::engine::GameSystem>())
                        for (const auto& player : sys->players) joined += player.joined ? 1 : 0;
                    if (auto notice = folder_notices.observe(e, local, !online && !net.active() && joined > 1, steady_seconds())) {
                        if (options.smoke_frames)
                            std::printf("[%d] toast %s: %s\n", frame, notice->title.c_str(), dw4::game::prompt_plain(notice->text).c_str());
                        toasts.push_back({notice->title, notice->text, std::chrono::steady_clock::now() + std::chrono::seconds(6)});
                    }
                }
            // The additional form a finished story brings (form_notice.hpp).
            if (!engine.replay()) {
                // Every LAN peer runs the same shared dialog. Online hub
                // visits run alone, after the relay granted this character.
                if (!online)
                    for (const auto& e : events) form_notices.observe(e, true);
                int joined = 0;
                const auto* sys = engine.get<dw4::engine::GameSystem>();
                if (sys)
                    for (const auto& player : sys->players) joined += player.joined ? 1 : 0;
                const bool ready = joined && engine.stage_active() && engine.main_lobby() && !engine.pending_stage() &&
                                   (!online || (online->session().own_step() && online->session().mode() == dw4::game::online::Mode::solo)) &&
                                   !dw4::game::OverheadLabels::hidden(engine) && engine.messenger().count("MODELCTRL", "i_messwn", 0) &&
                                   engine.messenger().count("SELECTCTRL", "i_messky", 0);
                if (ready && online && engine.extra_forms_enabled(own_slot()) && online->take_earned_kuzuhamon()) {
                    const auto unique = sys->players[std::size_t(own_slot())].unique;
                    form_notices.observe({dw4::engine::PortEvent::Kind::extra_form_unlocked, own_slot(), std::int32_t(unique), 0, {}}, true);
                }
                const auto has_form = [&](int slot, std::uint32_t unique) {
                    if (!sys || slot < 0 || std::size_t(slot) >= sys->players.size()) return false;
                    const auto& player = sys->players[std::size_t(slot)];
                    const auto form = player.base_isuse.find(dw4::engine::extra_forms::kuzuhamon);
                    return player.joined && player.unique == unique && form != player.base_isuse.end() && form->second != 0;
                };
                form_page = form_notices.take(ready, joined > 1, has_form);
                if (options.smoke_frames && form_page) std::printf("[%d] form unlocked in lobby\n", frame);
                dw4::game::FormNotices::show(engine, form_page);
            }
            // The way to the Dread Note (story_notice.hpp): the talk that opens
            // it; and what the floor switches before a gate wait for
            // (switch_notice.hpp).
            if (!engine.replay() && engine.stage_active() && !dw4::game::is_menu_stage(engine.stage_name())) {
                const bool ready = !dw4::game::OverheadLabels::hidden(engine);
                const auto tell = [&](const std::optional<dw4::game::StoryNotice>& notice) {
                    if (!notice) return;
                    if (options.smoke_frames) std::printf("[%d] toast %s: %s\n", frame, notice->title.c_str(), notice->text.c_str());
                    toasts.push_back({notice->title, notice->text,
                                      std::chrono::steady_clock::now() + std::chrono::seconds(dw4::game::StoryNotices::kSeconds)});
                };
                const bool owner = !online || !online->session().in_instance() || online->session().is_host();
                tell(story_notices.observe(dw4::game::story_step(engine, stage_key().serial, ready, owner)));
                tell(switch_notices.observe(dw4::game::switch_step(engine, stage_key().serial, ready, [&](int slot) { return view.slots(slot); })));
            }
            // The weapon window (hud_weapon_window.hpp): an own player's switch.
            if (!engine.replay() && view.comfort(&dw4::game::ComfortOptions::weapon_window))
                for (const auto& e : events)
                    if (e.kind == dw4::engine::PortEvent::Kind::weapon_switched) view.weapon_window.observe(e, view.slots, view.hud_clock(engine));
            // X-Data under an event's rate (event_notice.hpp): the own
            // pickup's real amount, one notice at a time.
            if (online && !engine.replay())
                for (const auto& e : events) {
                    if (e.kind != dw4::engine::PortEvent::Kind::xdata_bonus || e.slot != std::clamp(own_slot(), 0, 3)) continue;
                    if (options.smoke_frames) std::printf("[%d] event notice: %s\n", frame, dw4::game::xdata_notice(e.value).c_str());
                    std::erase_if(toasts, [](const Toast& toast) { return toast.title == "Item picked up"; });
                    toasts.push_back({"Item picked up", dw4::game::xdata_notice(e.value), std::chrono::steady_clock::now() + std::chrono::seconds(3)});
                }
            // The online account's achievements count whatever the local
            // setting says (a player who turned the local ones off got no
            // online ones either); test runs: DW4_ACHIEVEMENTS for both.
            const bool local_on = achievements_on();
            const bool online_on = online_achievements && online && !engine.replay() && (local_on || !options.smoke_frames);
            const bool meter_on = settings.visibility.combat_meter && !engine.replay() && (!online || online->session().own_step());
            if (!meter_on && combat_meter.readout().player) combat_meter.reset();
            if (!local_on && !online_on && !counts_on && !meter_on) return;
            last_gate = achievement_gate();
            auto step = achievement_step();
            if (meter_on) {
                const int slot = own_slot();
                if (!step.live || slot < 0 || slot >= 4 || !step.players[std::size_t(slot)].joined) {
                    combat_meter.reset();
                } else {
                    const auto& player = step.players[std::size_t(slot)];
                    const auto* windows = engine.get<dw4::engine::SubWindowManager>();
                    // A shared pause freezes combat. A personal co-op window does not.
                    const bool running = engine.pad_input_enabled() && !engine.demo().running_unscoped() &&
                                         !(windows && windows->shared_window_open());
                    combat_meter.step({step.stage_serial, step.stage_undone, player.unique, player.species, slot}, running, events);
                }
            }
            if (counts_on) observe_counts(step, events);
            if (!online && counts_on) dw4::game::observe_finals(step, engine.timed_run(), timed_assisted);
            const auto unlocked = local_on ? achievements.observe(step, events, last_gate, randomized(), unix_now())
                                           : decltype(achievements.observe(step, events, last_gate, randomized(), unix_now())){};
            // The online account (SEAMLESS.md 11): only the member's own live
            // ticks ("was there"); a catch-up replays without port events.
            if (online_on) {
                const auto& cheats = engine.cheats();
                online_achievements->set_cheats(cheats.god || cheats.infinite_mp || cheats.one_hit,
                                                cheats.exp_rate != 100 || cheats.damage_dealt != 100 || cheats.damage_taken != 100);
                if (online->session().own_step())
                    for (const auto& unlock : online_achievements->observe(step, events, last_gate, randomized(), unix_now(), out.now))
                        if (unlock.def && options.smoke_frames)
                            std::printf("[%d] online achievement %s (%s)\n", frame, unlock.def->id,
                                        dw4::game::achievement_online_kind_name(dw4::game::find_achievement_online(unlock.def->id)->kind));
            }
            if (options.smoke_frames)
                for (const auto& unlock : unlocked)
                    if (unlock.def)
                        std::printf("[%d] achievement %s%s (%s)\n", frame, unlock.def->id, unlock.randomizer ? " [randomizer]" : "", unlock.def->title);
            // (Many at once, as after an update that adds some: one notice per list, achievement_view.hpp.)
            if (settings.achievement_popups || options.smoke_frames)
                for (auto& notice : dw4::game::achievement_notices(unlocked)) {
                    if (options.smoke_frames) std::printf("[%d] achievement notice %s: %s\n", frame, notice.title.c_str(), notice.text.c_str());
                    toasts.push_back({std::move(notice.title), std::move(notice.text), std::chrono::steady_clock::now() + std::chrono::seconds(6)});
                }
            if (!unlocked.empty() || std::chrono::steady_clock::now() - last_profile_save > std::chrono::minutes(2)) save_profile();
        };
        // The online achievements the server only added now for what the
        // account had already done (its answers to the counters and to the
        // character's uploads name no single one of them): one line.
        auto caught_up_notice = [&] {
            int count = online_achievements ? online_achievements->take_caught_up() : 0;
            if (online)
                if (auto* character = online->character()) count += character->take_caught_up();
            if (count <= 0) return;
            const auto text = dw4::game::online_catch_up_notice(count);
            std::cout << "online: " << text << '\n';
            if (settings.achievement_popups || options.smoke_frames)
                toasts.push_back({"Online", text, std::chrono::steady_clock::now() + std::chrono::seconds(8)});
        };
        // DW4_DEV_DUMP: the presents of a test run, counted from its start.
        std::optional<dw4::game::DevDumper> dev_dumper;
        if (!dev.dump_dir.empty()) dev_dumper.emplace(dev);
        int dev_present = 0;
        if (dev.presenting()) present_interval = 1.0 / dev.hz;
        const int trace_player = std::getenv("DW4_TRACE_PLAYER") ? std::atoi(std::getenv("DW4_TRACE_PLAYER")) : 0;
        // DW4_TRACE_FINGERPRINT=N prints the state fingerprint every N frames:
        // two runs of the same script must print the same lines (determinism).
        const int trace_fingerprint = std::getenv("DW4_TRACE_FINGERPRINT") ? std::atoi(std::getenv("DW4_TRACE_FINGERPRINT")) : 0;
        auto last = std::chrono::steady_clock::now();
        double accumulator = 0;
        dw4::game::RefreshClock refresh_clock; // (the step clock in the display's refreshes, interpolation.hpp)
        bool focus_paused_before = false; // (the focus pause's log lines)
        // State files live in saves/states next to the program (not in test runs).
        std::filesystem::path state_dir;
        if (const auto program = program_dir(); !program.empty()) state_dir = program / "saves" / "states";
        auto state_path = [&](std::size_t slot) { return state_dir / ("state" + std::to_string(slot + 1) + ".dw4state"); };
        if (!options.smoke_frames && !state_dir.empty())
            for (std::size_t slot = 0; slot < state_slots.size(); ++slot)
                state_slots[slot] = read_state_file(state_path(slot), &state_errors[slot]);
        auto save_bond = [&](const dw4::game::RandomizerConfig& config) {
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(8);
            if (!dw4::game::store_randomizer_binding(randomizer_folder, randomizer_unique, randomizer_name, config)) {
                toasts.push_back({"Randomizer", "Could not save this character's settings to randomizer.ini.", until});
                return false;
            }
            if (config.active() && !dw4::game::write_randomizer_spoiler(randomizer_folder, randomizer_unique, config))
                toasts.push_back({"Randomizer", "Settings saved, but the spoiler file could not be written.", until});
            return true;
        };
        // The randomizer's bond (randomizer_save.hpp): when player 1's
        // character changes at the character select (a new game or a called
        // save), the seed and modes bound to it apply. A new game without one
        // is bound to the current settings when they randomize; a called save
        // without one plays the original game (the F1 menu can bind it).
        // Test runs bind every character to DW4_RANDOMIZER unless
        // DW4_RANDOMIZER_BIND=new.
        const bool bind_called_saves = options.smoke_frames && !(std::getenv("DW4_RANDOMIZER_BIND") && std::string_view(std::getenv("DW4_RANDOMIZER_BIND")) == "new");
        auto bind_randomizer = [&] {
            auto* sys = engine.get<dw4::engine::GameSystem>();
            // GAMESTART is the title's commit point. game_started alone
            // can still be set by the previous game or by an options change.
            // Never give a new character the previous one's starting gear.
            if (dw4::game::is_menu_stage(engine.stage_name())) {
                if (!engine.title_game_start) {
                    if (randomizer_bound) {
                        randomizer_bound.reset();
                        randomizer_unique = 0;
                        randomizer_name.clear();
                        new_characters.clear();
                        apply_own_gameplay();
                    }
                    return;
                }
            } else if (engine.stage_active()) {
                engine.clear_game_start();
            }
            if (!sys || !sys->game_started) return;
            const auto& player = sys->players[0];
            if (!player.joined || player.unique == 0 || player.unique == randomizer_unique) return;
            randomizer_unique = player.unique;
            std::string name;
            for (const char16_t c : player.name)
                name.push_back(c >= 0xFF01 && c <= 0xFF5E ? char(c - 0xFEE0) : c == 0x3000 ? ' ' : c < 0x80 ? char(c) : '?');
            while (!name.empty() && (name.back() == ' ' || name.back() == '\0')) name.pop_back();
            randomizer_name = name;
            bool unsupported = false;
            const auto bound = dw4::game::load_randomizer_binding(randomizer_folder, player.unique, &unsupported);
            if (unsupported) {
                randomizer_bound = dw4::game::RandomizerConfig{};
                apply_own_gameplay();
                toasts.push_back({"Randomizer", "Unsupported randomizer rules. Playing without them. The file is unchanged.",
                                  std::chrono::steady_clock::now() + std::chrono::seconds(8)});
                return;
            }
            const auto config = randomizer_settings();
            const bool new_game = new_characters.contains(player.unique);
            switch (dw4::game::choose_randomizer_bond(bound.has_value(), new_game, config.active(), bind_called_saves)) {
            case dw4::game::BondChoice::use_bond: randomizer_bound = bound; break;
            case dw4::game::BondChoice::bind_settings:
                randomizer_bound = config;
                save_bond(config);
                break;
            case dw4::game::BondChoice::original:
                // An explicit "off": later changes of the settings are for new games.
                randomizer_bound = dw4::game::RandomizerConfig{};
                if (config.active()) {
                    std::cout << "randomizer: save " << dw4::game::randomizer_unique_key(player.unique)
                              << " has no bond and plays the original game\n";
                    toasts.push_back({"Randomizer", "This save has no randomizer bond, so it plays the original game. F1 > Cheats can bind "
                                                    "the randomizer settings to it.",
                                      std::chrono::steady_clock::now() + std::chrono::seconds(8)});
                }
                break;
            }
            apply_own_gameplay();
            if (randomizer_bound->active())
                std::cout << "randomizer: save " << dw4::game::randomizer_unique_key(player.unique) << " plays seed " << randomizer_bound->seed
                          << " (enemies " << randomizer_bound->enemies << ", zones " << randomizer_bound->zones << ", drops "
                          << randomizer_bound->drops << (new_game ? ", new game" : "") << ")\n";
        };
        auto can_save = [&]() -> std::string {
            if (net.active() || online) return "Save states are off in online sessions.";
            if (engine.rebooting()) return "The console is restarting.";
            const auto* snapshot = engine.stage_snapshot();
            if (!snapshot) return "No stage has loaded yet.";
            if (snapshot->stage.rfind("stagis", 0) == 0) return "Save states work after the title screens.";
            return {};
        };
        auto save_state = [&](std::size_t slot) {
            if (const auto problem = can_save(); !problem.empty()) {
                state_message = problem;
            } else {
                const auto& snapshot = *engine.stage_snapshot();
                run_log.observe(input_log.size(), snapshot.cheats.randomizer, engine.cheats().randomizer);
                state_slots[slot] = SaveState{snapshot, load_step_drawn, input_log, engine.fingerprint(), frame, run_log, gear_log};
                state_errors[slot].clear();
                state_message = "Saved state " + std::to_string(slot + 1) + " (" + engine.stage_name() + ")";
                if (!options.smoke_frames && !state_dir.empty() && !write_state_file(state_path(slot), *state_slots[slot]))
                    state_message += " - the file could not be written";
            }
            message_until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        };
        // (Loading works on the title too, unlike saving: can_save.)
        auto can_load = [&](std::size_t slot) -> std::string {
            if (net.active() || online) return "Save states are off in online sessions.";
            // (The wait's game is paused; a loaded one would end at the session's start without the LAN page's question.)
            if (net.in_lobby()) return "No state loads while a LAN game waits for its players: Cancel the wait first.";
            if (!state_errors[slot].empty()) return state_errors[slot];
            if (!state_slots[slot]) return "State " + std::to_string(slot + 1) + " is empty.";
            return {};
        };
        auto load_state = [&](std::size_t slot) {
            if (const auto problem = can_load(slot); !problem.empty()) {
                state_message = problem;
                message_until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                return;
            }
            const SaveState state = *state_slots[slot];
            const auto started = std::chrono::steady_clock::now();
            gestures_over(); // (the replay's steps below are not shown to them)
            fresh_engine(EnginePlace::offline);
            // (The replay makes the stage's saves again: they never go over the player's own, which can be newer.)
            engine.set_card_store(player_store.for_replay());
            for (int slot = 0; slot < 2; ++slot) engine.set_card_setting(slot, player_card_settings[std::size_t(slot)]);
            apply_test_online(engine);
            engine.restore(state.snapshot);
            if (state.load_step_drawn) engine.traverse_scene();
            std::vector<std::int16_t> scratch(std::size_t(kAudioFrameSamples + 1) * 2);
            auto* sound = engine.get<dw4::engine::SoundManager>();
            const auto replay_started = std::chrono::steady_clock::now();
            std::chrono::steady_clock::duration audio_time{};
            auto change = state.randomizer.changes.begin();
            auto equipped = state.equipment.begin();
            bool gear_ok = true;
            const auto update_run = [&](std::size_t index) {
                if (change != state.randomizer.changes.end() && change->step == index) {
                    DW4_ENGINE_WRITE(engine);
                    engine.cheats().randomizer = (change++)->run;
                }
            };
            std::size_t index = 0;
            for (const auto& step : state.inputs) {
                update_run(index++);
                engine.step(step.pads, step.legacy_controls, step.travel, step.repairs, step.rules_071);
                if (step.form_page && engine.main_lobby()) dw4::game::FormNotices::show(engine, step.form_page);
                if (sound) {
                    const auto mixed = options.smoke_frames ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
                    sound->render(scratch.data(), std::size_t(step_samples(engine.frame()))); // music position
                    if (options.smoke_frames) audio_time += std::chrono::steady_clock::now() - mixed;
                }
                if (step.drawn) engine.traverse_scene();
                while (equipped != state.equipment.end() && equipped->after == index) {
                    if (gear_ok) gear_ok = dw4::engine::gear::equip(engine, equipped->slot, equipped->outfit).empty();
                    ++equipped;
                }
            }
            update_run(index);
            engine.set_card_store(player_store);
            // (Test runs: the replay's own rate without the engine's start,
            // and without the music mix, which a catch-up replay leaves out.)
            const double replay_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - replay_started).count();
            const double audio_seconds = std::chrono::duration<double>(audio_time).count();
            if (options.smoke_frames && !state.inputs.empty())
                std::printf("state replay: %zu steps in %.3f s (%.3f s music mix), %.0f steps per second, %.0f without the mix\n",
                            state.inputs.size(), replay_seconds, audio_seconds, double(state.inputs.size()) / std::max(replay_seconds, 1e-9),
                            double(state.inputs.size()) / std::max(replay_seconds - audio_seconds, 1e-9));
            const bool exact = gear_ok && engine.fingerprint() == state.fingerprint;
            // (No achievement counts in the rest of this stage.)
            ++engine_generation;
            fed_press.clear();
            exit_answer.clear();
            combat_pads = {};
            state_loaded_stage = stage_key();
            labels.reset();
            // The replay loaded with the state's load timing and play rules;
            // from the next stage load on the current choices apply again.
            {
                const bool fast = fast_loading_choice();
                const auto rules = play_rules_choice();
                DW4_ENGINE_WRITE(engine);
                engine.cheats().fast_loading = fast;
                engine.cheats().play_rules = rules;
            }
            // F9 may load another character or an old run. Keep the run
            // actually replayed, even if its sidecar was edited meanwhile.
            if (const auto* sys = engine.get<dw4::engine::GameSystem>()) {
                randomizer_unique = sys->players[0].unique;
                randomizer_name.clear();
                randomizer_bound = dw4::game::randomizer_from_cheats(engine.cheats());
            }
            input_log = state.inputs;
            run_log = state.randomizer;
            gear_log = state.equipment;
            gear_page.previous_seat = -1;
            load_step_drawn = state.load_step_drawn;
            last_step_loaded = false;
            log_serial = dw4::game::stage_mark(engine);
            frame = state.frame;
            accumulator = 0;
            if (renderer) renderer->clear_cache();
            interpolator.reset();
            rendered_stage.clear();
            const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            char line[160];
            std::snprintf(line, sizeof line, "Loaded state %zu (%zu steps replayed in %.1f s)%s", slot + 1, state.inputs.size(),
                          seconds, exact ? "" : " - the replay differs from the saved session");
            state_message = line;
            if (options.smoke_frames) std::cout << "state: " << line << '\n';
            message_until = std::chrono::steady_clock::now() + std::chrono::seconds(exact ? 2 : 6);
        };
        // Hosting or joining from the F1 menu: the lobby runs while the game
        // waits; once everyone is in, every machine starts at the title.
        std::string lobby_status;
        // (The host's Card A for the session's start, read once when it starts
        // hosting: the game is paused while it waits, nothing saves meanwhile.)
        std::vector<dw4::game::CardFile> lan_host_card;
        dw4::game::CardGear lan_host_gear;
        auto begin_session = [&] {
            const auto& started = net.start();
            gestures_over();
            fresh_engine(EnginePlace::offline); // LAN play does not predict.
            set_session_cheats(started);
            session_cards = std::filesystem::temp_directory_path() /
                            ("dw4_session_" + std::to_string(net.local_slot()) + "_" +
                             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
            write_session_card(session_cards / "Card A", started.card_a);
            write_session_card(session_cards / "Card B", started.card_b);
            std::cout << "online: shared cards: Card A " << card_names(started.card_a) << ", Card B " << card_names(started.card_b) << '\n';
            own_card_name = net.local_slot() == 0 ? "Card A" : net.local_slot() == 1 ? "Card B" : "";
            engine.set_card_root(session_cards);
            engine.request_stage(started.stage);
            frame_base = 0;
            net_submitted = std::uint64_t(started.delay);
            ++engine_generation;
            fed_press.clear();
            exit_answer.clear();
            combat_pads = {};
            labels.reset();
            input_log.clear();
            run_log.changes.clear();
            gear_log.clear();
            log_serial = {};
            accumulator = 0;
            if (renderer) renderer->clear_cache();
            interpolator.reset();
            rendered_stage.clear();
            state_message = "LAN: player " + std::to_string(net.local_slot() + 1) + " of " + std::to_string(started.players);
            message_until = std::chrono::steady_clock::now() + std::chrono::seconds(4);
            // (A test run counts its --smoke-test frames from the session's
            // start, as a command line session does: every machine then plays
            // the same steps, whenever its menu started the session.)
            if (options.smoke_frames) frame = 0;
            std::cout << "online: started as player " << net.local_slot() + 1 << " of " << started.players << ", delay " << started.delay
                      << " (the LAN page)\n";
        };
        auto end_session = [&] {
            gestures_over(); // (the slots of this machine change)
            // Only the DW4 save goes back, and only when the session changed it.
            if (!own_card_name.empty())
                if (const auto note = dw4::game::write_back_session_card(player_store, session_cards / own_card_name); !note.empty()) {
                    std::cout << note << '\n';
                    engine.log(note);
                }
            std::error_code error;
            if (!session_cards.empty()) std::filesystem::remove_all(session_cards, error);
            session_cards.clear();
            own_card_name.clear();
            net.close();
            engine.set_lan_session(false);
            engine.set_card_store(player_store);
            for (int slot = 0; slot < 2; ++slot) engine.set_card_setting(slot, player_card_settings[std::size_t(slot)]);
            apply_own_gameplay();
        };
        // The console reboots (Engine::reboot_due, the reset button): a new
        // engine boots from the disc as at power-on, with the license screen,
        // the memory card check, the logos and the opening (straight to the
        // title with Skip intro, not online). What is outside the console
        // stays: the memory cards and their slots, the mods, the PC options
        // and cheats.
        auto reboot_console = [&] {
            const auto cheats = engine.cheats();
            const auto cards = engine.card_store();
            const std::array<dw4::engine::CardSetting, 2> slots{engine.card_setting(0), engine.card_setting(1)};
            frame_base += engine.frame();
            gestures_over();
            fresh_engine(online ? EnginePlace::session : EnginePlace::offline);
            engine.set_card_store(cards);
            for (int slot = 0; slot < 2; ++slot) engine.set_card_setting(slot, slots[std::size_t(slot)]);
            {
                DW4_ENGINE_WRITE(engine);
                engine.cheats() = cheats;
            }
            if (!net.active()) apply_test_online(engine);
            engine.request_stage(!net.active() && !options.smoke_frames && settings.skip_intro ? "stagis10" : "stagis08");
            ++engine_generation;
            fed_press.clear();
            exit_answer.clear();
            combat_pads = {};
            labels.reset();
            input_log.clear();
            run_log.changes.clear();
            gear_log.clear();
            log_serial = {};
            load_step_drawn = last_step_loaded = false;
            movie_decoder.reset();
            movie_serial = {};
            movie_stage.clear();
            if (renderer) renderer->clear_cache();
            interpolator.reset();
            rendered_stage.clear();
            std::cout << "console reboot at frame " << frame << std::endl;
        };
        // A new engine for the pictures, labels, movies and achievements (an
        // online session's start and end).
        auto restart_presentation = [&] {
            ++engine_generation;
            fed_press.clear();
            exit_answer.clear();
            combat_pads = {};
            gestures_over();
            labels.reset();
            input_log.clear();
            run_log.changes.clear();
            gear_log.clear();
            log_serial = {};
            load_step_drawn = last_step_loaded = false;
            movie_decoder.reset();
            movie_serial = {};
            movie_stage.clear();
            if (renderer) renderer->clear_cache();
            interpolator.reset();
            rendered_stage.clear();
            accumulator = 0;
        };
        // Back to the offline title with the player's own cards (after an
        // online session, or when one could not start).
        auto offline_title = [&] {
            fresh_engine(EnginePlace::offline);
            engine.set_card_store(player_store);
            for (int slot = 0; slot < 2; ++slot) engine.set_card_setting(slot, player_card_settings[std::size_t(slot)]);
            apply_own_gameplay();
            engine.request_stage("stagis10");
            restart_presentation();
        };
        // --load-state FILE: the run starts where that state was saved.
        if (!options.load_state.empty()) {
            state_slots[0] = read_state_file(options.load_state, &state_errors[0]);
            if (!state_errors[0].empty()) throw std::runtime_error(state_errors[0]);
            if (!state_slots[0]) throw std::runtime_error("unreadable state file " + options.load_state.string());
            load_state(0);
            // (A campaign run resumed: the driver's memory saved with the state.)
            if (const auto memory = std::filesystem::path(options.load_state).replace_extension(".mem"); std::filesystem::exists(memory))
                dw4::game::campaign_memory_load(memory);
            // DW4_CHEATS_FROM_ENV=1 (test runs): the test cheats from the
            // environment (DW4_GOD, DW4_ONE_HIT, DW4_INFINITE_MP) instead of
            // the state's, from the loaded frame on (a cheat run resumed
            // without them).
            if (std::getenv("DW4_CHEATS_FROM_ENV")) {
                DW4_ENGINE_WRITE(engine);
                engine.cheats().god = std::getenv("DW4_GOD") != nullptr;
                engine.cheats().one_hit = std::getenv("DW4_ONE_HIT") != nullptr;
                engine.cheats().infinite_mp = std::getenv("DW4_INFINITE_MP") != nullptr;
            }
            // DW4_LEVEL_ON_LOAD=n, DW4_DISKS_ON_LOAD=record:count,... (test
            // aids for research runs, as DW4_LEVEL / DW4_DISKS for a new
            // player): player 1's level (the EXP that reaches it; RECALCPLAYER
            // refills HP and MP) and disk counts on the loaded state, to try a
            // later stage at the level and with the supplies a run would
            // bring there (a cheat run's state reaches it at a lower level).
            if (auto* sys = engine.get<dw4::engine::GameSystem>()) {
                auto& player = sys->players[0];
                DW4_ENGINE_WRITE(engine);
                if (const char* level = std::getenv("DW4_LEVEL_ON_LOAD")) {
                    auto& stats = player.stats;
                    stats.level = std::clamp(std::atoi(level), 1, 999);
                    const std::size_t form = std::size_t(std::clamp(stats.species, 0, int(player.base_level.size()) - 1));
                    player.base_level[form] = stats.level;
                    const int below = stats.level - 1;
                    stats.exp = (below + 140) * below * below + below * 200;
                    player.base_exp[form] = stats.exp;
                    player.hp = 0;
                    sys->recalc_player(engine, 0);
                }
                if (const char* disks = std::getenv("DW4_DISKS_ON_LOAD"))
                    for (const char* at = disks; *at;) {
                        int record = 0, count = 0;
                        if (std::sscanf(at, "%d:%d", &record, &count) == 2) player.disk_count(record) = std::clamp(count, 0, 9);
                        while (*at && *at != ',') ++at;
                        if (*at == ',') ++at;
                    }
            }
        }
        // DW4_STAGE_STATES=DIR (test runs): a state file at every stage start
        // (DIR/<frame>_<stage>.dw4state), for resuming long scripted runs.
        const char* stage_states = std::getenv("DW4_STAGE_STATES");
        // Round S1 test tools (SEAMLESS.md 6.8, 7.1), test runs only:
        // DW4_SNAPSHOT_DUMP=DIR writes every stage load's snapshot as
        // DIR/<serial>_<stage>.raw and .canon (SnapshotForm); DW4_PAD_REPLAY=FILE
        // steps with those pads instead of the composed ones wherever the log
        // has the frame (a run resumed with --load-state replays another
        // process's session: the cross-process join check). The log holds no
        // permission for the lobby fast travel: replay a lobby with the same
        // DW4_LOBBY_TRAVEL as the recording.
        // DW4_PAD_LOG=FILE (every run, also a normal online game: the pad
        // recorder of the rollback measurements, SEAMLESS.md 6.13.9) records
        // the four pads of every step (the frame before it, then per pad
        // connected u8, four f32 sticks, u32 buttons). Online these are the
        // sealed pads of all members; it only writes the file and never
        // changes what is stepped.
        const char* snapshot_dump = options.smoke_frames ? std::getenv("DW4_SNAPSHOT_DUMP") : nullptr;
        std::unique_ptr<std::FILE, int (*)(std::FILE*)> pad_log(nullptr, &std::fclose);
        if (const char* path = std::getenv("DW4_PAD_LOG"); path && *path) {
            pad_log.reset(std::fopen(path, "wb"));
            std::cout << "pad log: " << (pad_log ? "recording the pads of every step to " : "cannot open ") << path << '\n';
        }
        std::map<int, std::array<dw4::engine::PadSample, 4>> pad_replay;
        if (const char* path = options.smoke_frames ? std::getenv("DW4_PAD_REPLAY") : nullptr)
            if (std::FILE* f = std::fopen(path, "rb")) {
                std::uint32_t at = 0;
                while (std::fread(&at, sizeof at, 1, f) == 1) {
                    std::array<dw4::engine::PadSample, 4> logged{};
                    bool complete = true;
                    for (auto& pad : logged) {
                        std::uint8_t connected = 0;
                        float sticks[4]{};
                        complete = complete && std::fread(&connected, 1, 1, f) == 1 && std::fread(sticks, sizeof(float), 4, f) == 4 &&
                                   std::fread(&pad.buttons, sizeof pad.buttons, 1, f) == 1;
                        pad.connected = connected != 0;
                        pad.left = {sticks[0], sticks[1]};
                        pad.right = {sticks[2], sticks[3]};
                    }
                    if (!complete) break;
                    pad_replay[int(at)] = logged;
                }
                std::fclose(f);
                std::cout << "pad replay: " << pad_replay.size() << " steps\n";
            }
        // DW4_TRACE_LOADTIME=1 (test runs): for every stage load the fields
        // from the step that took the change to the stage start (first.lua)
        // and to the first step after it in which player 1 has control with
        // pad input on, and the real time the loop passes of the load took
        // (all of them and the longest); DW4_TRACE_LOADTIME=2 also every pass
        // of a load with the loader's state.
        const int trace_loadtime = std::getenv("DW4_TRACE_LOADTIME") ? std::atoi(std::getenv("DW4_TRACE_LOADTIME")) : 0;
        struct LoadTiming {
            std::string stage;
            dw4::game::SerialMark serial;
            std::uint64_t begin{}, started{}, control{};
            double total_ms{}, longest_ms{};
            bool fast{};
            // The stage start window: every pass from the change to 600
            // steps after the stage started (its first pictures, the
            // textures' first draws), its longest pass and where it was.
            double window_longest_ms{}, window_longest_texture_ms{}, window_texture_max_ms{};
            std::uint64_t window_longest_frame{}, window_passes{};
            bool window_done{};
            // The window's passes after the stage started (its first
            // pictures, when its textures are first drawn), for their
            // distribution: a single longest pass mostly shows the load's
            // own heaviest step and the machine's load, not the textures.
            std::vector<double> started_ms;
            double started_longest_ms{}, started_longest_texture_ms{};
        } load_timing;
        auto print_load_window = [&] {
            auto sorted = load_timing.started_ms;
            std::sort(sorted.begin(), sorted.end());
            // (Nearest rank.)
            auto rank = [&](double p) {
                if (sorted.empty()) return 0.0;
                const auto n = std::max<std::size_t>(1, std::size_t(std::ceil(p * double(sorted.size()))));
                return sorted[std::min(sorted.size(), n) - 1];
            };
            const auto over = [&](double ms) { return std::count_if(sorted.begin(), sorted.end(), [&](double v) { return v > ms; }); };
            std::printf("loadtime window %s: longest pass %.1f ms (texture work %.1f ms) at step %lld of %llu passes (stage change to 600 "
                        "steps after its start); most texture work in a pass %.2f ms; after the start %zu passes: median %.2f ms, p95 %.2f "
                        "ms, p99 %.2f ms, longest %.2f ms (texture work %.2f ms), %lld over 8.3 ms, %lld over 16.7 ms\n",
                        load_timing.stage.c_str(), load_timing.window_longest_ms, load_timing.window_longest_texture_ms,
                        (long long)load_timing.window_longest_frame - (long long)load_timing.begin, (unsigned long long)load_timing.window_passes,
                        load_timing.window_texture_max_ms, sorted.size(), rank(0.5), rank(0.95), rank(0.99), load_timing.started_longest_ms,
                        load_timing.started_longest_texture_ms, (long long)over(8.3), (long long)over(16.7));
            load_timing.window_done = true;
        };
        // ---- The F1 menu's actions (f1_actions.hpp): the classic menu calls
        // them where it ran the code inline, the console menu
        // (console_menu.hpp) calls the same ones.
        // Recheck at activation too. A confirmation can outlive the menu
        // page that offered it, e.g. while joining or reconnecting.
        const auto network_game = [&] { return net.active() || online != nullptr; };
        const auto offline_blocked = [&] { return network_game() || net.in_lobby(); };
        f1.languages = &languages;
        f1.gestures = &gesture_ui;
        f1.select_language = [&](const std::string& code) {
            std::string message;
            if (languages.select(code, &message)) {
                settings.language = code;
                settings_changed = true;
            } else {
                state_message = "Language: " + message;
                message_until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            }
        };
        f1.import_pal = [&] { pal_import.choose(view.window, pal_paths); };
        f1.pal_import_running = [&] { return pal_import.running(); };
        f1.pal_import_cancel = [&] { pal_import.cancel(); };
        f1.pal_import_status = [&](bool* failed) { return pal_import.status(failed); };
        f1.preset_index = [&] {
            // "Original" only while the running game is not randomized
            // either: a loaded save's bond keeps its randomizer whatever
            // the settings say. (In an online world the engine plays the
            // instance host's randomizer: not this player's choice, so it
            // does not count here.)
            const bool randomized = !offline_blocked() && dw4::game::randomizer_from_cheats(engine.cheats()).active();
            // (The Play rows: Original asks for them, Modernized does not, so
            // the update made nobody's Modernized a Custom.)
            const bool modern_graphics = dw4::game::is_modernized_graphics(settings.graphics);
            const bool original = settings.camera.view == dw4::game::CameraView::original &&
                                  dw4::game::original_presentation(settings, offline_blocked()) &&
                                  dw4::game::play_original(settings.play, online != nullptr, net.active()) && !randomized;
            const bool modernized = settings.widescreen && settings.smooth_motion && settings.msaa >= 4 && settings.skip_intro &&
                                    (network_game() || settings.fast_loading) && modern_graphics;
            return original ? 0 : modernized ? 1 : 2;
        };
        f1.apply_preset = [&](bool modern) {
            if (!modern) settings.camera.view = dw4::game::CameraView::original;
            settings.widescreen = modern;
            settings.smooth_motion = modern;
            settings.msaa = modern ? 4 : 0;
            settings.skip_intro = modern;
            if (!network_game()) settings.fast_loading = modern;
            dw4::game::set_play_preset(settings.play, modern, online != nullptr, net.active());
            if (!settings.play.area_at_once) exit_answer.cancel_press();
            // Graphics: Original is the GameCube's look (no pack, bilinear,
            // the game's shadow map); Modernized a pack's 4x textures, 16x
            // anisotropic filtering and soft shadows (sharpening is left
            // as it is: a matter of taste). graphics_options.hpp
            // preset_graphics.
            settings.graphics = dw4::game::preset_graphics(modern, settings.graphics);
            if (renderer) renderer->set_graphics(settings.graphics);
            if (!network_game()) loading_override.reset();
            if (!modern && !offline_blocked()) {
                settings.exp_rate = settings.damage_dealt = settings.damage_taken = 100;
                settings.rand_seed = 0;
            }
            apply_own_gameplay(); // (offline; a session's rules stay)
            settings_changed = true;
        };
        f1.preset_notes = [&] {
            std::vector<dw4::game::InfoLine> lines;
            if (online) lines.push_back({dw4::game::InfoTone::warn, "Presets leave the fixed online rules alone."});
            else if (net.active()) lines.push_back({dw4::game::InfoTone::warn, "Presets keep the LAN host's rules."});
            const auto playing = dw4::game::randomizer_from_cheats(engine.cheats());
            if (!playing.active()) return lines;
            if (net.active())
                lines.push_back({dw4::game::InfoTone::warn, "This session plays the host's randomizer (" + dw4::game::describe_randomizer(playing) + ")."});
            else if (online)
                lines.push_back({dw4::game::InfoTone::warn, "This online world plays its host's randomizer (" + dw4::game::describe_randomizer(playing) +
                                                                "), whatever the preset."});
            else if (randomizer_unique != 0 && randomizer_bound && randomizer_bound->active())
                lines.push_back({dw4::game::InfoTone::warn, "The loaded save plays the randomizer (" + dw4::game::describe_randomizer(*randomizer_bound) +
                                                                "): its bond keeps it, whatever the preset. F1 > Cheats can let this save play the "
                                                                "original game."});
            else
                lines.push_back({dw4::game::InfoTone::warn, "The randomizer is on for new games (" + dw4::game::describe_randomizer(playing) + ", F1 > Cheats)."});
            return lines;
        };
        f1.loading_fast = [&] { return online || (net.active() ? engine.cheats().fast_loading : fast_loading_choice()); };
        f1.set_loading = [&](bool fast) {
            if (network_game()) return;
            settings.fast_loading = fast;
            loading_override.reset();
            apply_own_gameplay(); // (offline; an online world always loads fast)
            settings_changed = true;
        };
        // F1 > General > Play (play_options.hpp).
        f1.play_shown = [&](const dw4::game::PlayRow& row) {
            return dw4::game::play_shown(row, settings.play, net.active(), online != nullptr, engine.cheats().play_rules);
        };
        f1.play_lock = [&](const dw4::game::PlayRow& row) { return dw4::game::play_lock(row, net.active(), online != nullptr); };
        f1.set_play = [&](const dw4::game::PlayRow& row, bool on) {
            if (dw4::game::play_lock(row, net.active(), online != nullptr)) return;
            dw4::game::ops::set_play(dw4::game::host_ops(view), row.on, on);
            if (row.on == &dw4::game::PlayOptions::area_at_once && !on) exit_answer.cancel_press();
            apply_own_gameplay(); // (offline; a session's rules stay)
        };
        f1.play_rules = [&] { return engine.play_rules(); };
        f1.net_active = [&] { return net.active(); };
        // Lobby fast travel's second way in: the menu closes and player 1
        // presses its button for three steps, recorded like any press.
        f1.travel_refusal = [&] {
            return dw4::game::travel_refusal(view.comfort(&dw4::game::ComfortOptions::lobby_travel), net.active(),
                                             engine.main_lobby() && engine.stage_active() && !engine.loading(),
                                             dw4::engine::travel::part_of(engine.stage_name()).has_value(),
                                             dw4::engine::travel::would_open(engine, 0));
        };
        f1.open_travel = [&] {
            if (view.show_menu) dw4::game::toggle_menu(view);
            view.pad_latch = true; // (the A or Enter of the row is still held: neither beside the button nor in the game)
            fed_press.press(dw4::engine::travel::kButton);
        };
        f1.online_room = [&] { return online != nullptr; };
        f1.can_save = [&] { return can_save(); };
        f1.can_load = [&](std::size_t slot) { return can_load(slot); };
        f1.save_state = [&](std::size_t slot) { save_state(slot); };
        f1.load_state = [&](std::size_t slot) {
            load_state(slot);
            return state_message.rfind("Loaded state", 0) == 0;
        };
        f1.slot_text = [&](std::size_t slot) -> std::string {
            if (slot < state_errors.size() && !state_errors[slot].empty()) return state_errors[slot];
            if (slot >= state_slots.size() || !state_slots[slot]) return {};
            return state_slots[slot]->snapshot.stage + ", " + std::to_string(state_slots[slot]->inputs.size()) + " steps since its stage loaded";
        };
        f1.slot_stage = [&](std::size_t slot) -> std::string {
            return slot < state_slots.size() && state_slots[slot] ? state_slots[slot]->snapshot.stage : std::string();
        };
        f1.state_count = state_slots.size();
        f1.state_message = &state_message;
        f1.state_dir = [&] { return state_dir; };
        f1.cheats = [&]() -> dw4::engine::Cheats& { return engine.cheats(); };
        f1.cheats_online = offline_blocked;
        f1.gameplay_changed = [&] {
            if (net.active() || online) return;
            apply_own_gameplay();
            settings_changed = true;
        };
        f1.randomizer_status = [&] {
            std::vector<dw4::game::InfoLine> lines;
            if (net.active()) {
                lines.push_back({dw4::game::InfoTone::normal, "This session: " +
                                                                  dw4::game::describe_randomizer(dw4::game::randomizer_from_cheats(engine.cheats())) +
                                                                  " (the host's)."});
            } else if (randomizer_unique != 0 && randomizer_bound) {
                const std::string who = randomizer_name.empty() ? "This save" : "This save (" + randomizer_name + ")";
                if (randomizer_bound->active())
                    lines.push_back({dw4::game::InfoTone::warn, who + " plays " + dw4::game::describe_randomizer(*randomizer_bound) + "."});
                else
                    lines.push_back({dw4::game::InfoTone::normal, who + " plays the original game."});
            } else {
                lines.push_back({dw4::game::InfoTone::dim, "No save in play: a new game binds the settings below to its save."});
            }
            return lines;
        };
        // (The classic menu shows these buttons by the same two questions.)
        f1.randomizer_can_unbind = [&] { return !offline_blocked() && randomizer_unique != 0 && randomizer_bound && randomizer_bound->active(); };
        f1.randomizer_can_bind = [&] {
            if (engine.timed_run().active() || engine.timed_run().summary()) return false;
            return !offline_blocked() && randomizer_unique != 0 && randomizer_bound && randomizer_settings().active() &&
                   !(*randomizer_bound == randomizer_settings());
        };
        f1.randomizer_unbind = [&] {
            if (offline_blocked()) return;
            // An explicit "off" bond: the save plays the original game from
            // now on (enemies spawning from here, the next stage change,
            // drops), also after a restart.
            if (!save_bond({})) return;
            randomizer_bound = dw4::game::RandomizerConfig{};
            std::cout << "randomizer: save " << dw4::game::randomizer_unique_key(randomizer_unique) << " plays the original game now\n";
            toasts.push_back({"Randomizer", "This save plays the original game now.", std::chrono::steady_clock::now() + std::chrono::seconds(6)});
        };
        f1.randomizer_bind = [&] {
            if (offline_blocked()) return;
            if (engine.timed_run().active() || engine.timed_run().summary()) return;
            const auto choice = randomizer_settings();
            if (!save_bond(choice)) return;
            randomizer_bound = choice;
            std::cout << "randomizer: save " << dw4::game::randomizer_unique_key(randomizer_unique) << " bound to "
                      << dw4::game::describe_randomizer(*randomizer_bound) << "\n";
        };
        f1.randomizer_new_seed = [&] {
            if (offline_blocked()) return;
            settings.rand_seed = std::uint32_t(std::chrono::steady_clock::now().time_since_epoch().count() & 0x7FFFFFFF) | 1u;
        };
        f1.players = [&] {
            std::vector<dw4::game::PlayerLine> lines;
            if (offline_blocked()) return lines;
            if (auto* sys = engine.get<dw4::engine::GameSystem>())
                for (int slot = 0; slot < 4; ++slot) {
                    const auto& player = sys->players[std::size_t(slot)];
                    if (!player.joined || !player.stats.ready) continue;
                    char text[128];
                    std::snprintf(text, sizeof text, "Level %d  HP %d/%d  MP %d/%d  Bits %d", player.stats.level, player.hp, player.max_hp, player.mp,
                                  player.max_mp, player.bits);
                    lines.push_back({slot, text});
                }
            return lines;
        };
        f1.cheat_refill = [&](int slot) {
            if (offline_blocked()) return;
            DW4_ENGINE_WRITE(engine);
            if (auto* sys = engine.get<dw4::engine::GameSystem>()) sys->cheat_refill(engine, slot);
        };
        f1.cheat_levels = [&](int slot, int levels) {
            if (offline_blocked()) return;
            DW4_ENGINE_WRITE(engine);
            if (auto* sys = engine.get<dw4::engine::GameSystem>()) sys->cheat_levels(engine, slot, levels);
        };
        f1.cheat_bits = [&](int slot, int bits) {
            if (offline_blocked()) return;
            DW4_ENGINE_WRITE(engine);
            if (auto* sys = engine.get<dw4::engine::GameSystem>()) sys->cheat_bits(slot, bits);
        };
        f1.achievements = &achievements;
        f1.achievement_notes = [&] {
            std::vector<dw4::game::InfoLine> lines;
            if (!achievements_on()) lines.push_back({dw4::game::InfoTone::warn, "Achievements are switched off (Settings)."});
            else if (last_gate != dw4::game::AchievementGate::open)
                lines.push_back({dw4::game::InfoTone::warn, dw4::game::achievement_gate_text(last_gate)});
            return lines;
        };
        f1.lexicon_inspect = [&] {
            return online && online->session().can_inspect_enemy();
        };
        f1.lexicon_book = [&]() -> const dw4::game::AchievementProfile& {
            return online && online_achievements ? online_achievements->tracker().profile() : std::as_const(achievements).profile();
        };
        f1.lexicon_notes = [&] {
            std::vector<dw4::game::InfoLine> lines;
            if (last_gate != dw4::game::AchievementGate::open)
                lines.push_back({dw4::game::InfoTone::warn, dw4::game::achievement_gate_text(last_gate)});
            return lines;
        };
        f1.lexicon_pictures = &view.lexicon_pictures;
        f1.lexicon_texts = [&]() -> dw4::game::LexiconTexts& { return lexicon_texts; };
        f1.engine = [&]() -> const dw4::engine::Engine& { return engine; };
        f1.results = &run_tracker;
        f1.play_time = [&] {
            const std::int64_t minutes = dw4::game::menu_still() ? 0 : achievements.profile().stat("play_minutes");
            char text[32];
            std::snprintf(text, sizeof text, "%lld:%02lld", (long long)(minutes / 60), (long long)(minutes % 60));
            return std::string(text);
        };
        f1.saves_summary = [&](bool player_words) {
            std::vector<dw4::game::InfoLine> lines;
            auto& tab = saves_tab;
            const auto now = std::chrono::steady_clock::now();
            if (now - tab.read_at > std::chrono::seconds(2)) {
                for (int slot = 0; slot < 2; ++slot) {
                    const auto gci = player_store.read(slot);
                    tab.has_file[std::size_t(slot)] = gci.has_value();
                    tab.boxes[std::size_t(slot)] = gci ? dw4::save::summarize_save(*gci) : std::nullopt;
                }
                tab.read_at = now;
            }
            const bool single = player_store.kind() == dw4::save::CardStore::Kind::single_file;
            bool extra = false;
            for (int slot = 0; slot < 2; ++slot) {
                const bool card = slot == 0 || player_store.slot_exists(1) ||
                                  player_card_settings[1].mode == dw4::engine::CardSetting::Mode::inserted;
                // (Android: where it is in the player's words; the path is in the details.)
                const std::string where = player_words ? (card ? std::string("on this device") : std::string("none")) : player_store.describe(slot);
                lines.push_back({dw4::game::InfoTone::normal, std::string(player_words ? "Memory card " : "Slot ") + (slot == 0 ? 'A' : 'B') + ": " + where +
                                                                  (!card ? (player_words ? "" : " (no memory card in this slot)")
                                                                   : tab.has_file[std::size_t(slot)] ? ""
                                                                                                      : " (no save yet)")});
                if (const auto& boxes = tab.boxes[std::size_t(slot)])
                    for (std::size_t i = 0; i < boxes->size(); ++i) {
                        lines.push_back({dw4::game::InfoTone::dim, "Box " + std::to_string(i + 1) + ": " + dw4::save::describe_box((*boxes)[i])});
                        extra = extra || (*boxes)[i].extra;
                    }
                else if (tab.has_file[std::size_t(slot)])
                    lines.push_back({dw4::game::InfoTone::error, "The save is damaged (neither data copy passes its check)."});
            }
            if (single && player_words) lines.push_back({dw4::game::InfoTone::dim, "Every save keeps the one before it as a backup copy."});
            for (const auto& note : save_choice.notes) lines.push_back({dw4::game::InfoTone::normal, note});
            for (const auto& problem : save_choice.problems) lines.push_back({dw4::game::InfoTone::warn, problem});
            if (extra) lines.push_back({dw4::game::InfoTone::normal, dw4::save::kExtraFormNote});
            if (net.active()) lines.push_back({dw4::game::InfoTone::normal, "Online, the session plays from shared copies of the cards."});
            return lines;
        };
        f1.saves_details = [&] {
            std::vector<dw4::game::InfoLine> lines;
            const bool single = player_store.kind() == dw4::save::CardStore::Kind::single_file;
            for (int slot = 0; slot < 2; ++slot)
                if (slot == 0 || player_store.slot_exists(1))
                    lines.push_back({dw4::game::InfoTone::dim, std::string("Slot ") + (slot == 0 ? 'A' : 'B') + ": " + player_store.describe(slot)});
            lines.push_back({dw4::game::InfoTone::dim, std::string("Chosen by ") + dw4::game::why_text(save_choice.why) + "."});
            if (single)
                lines.push_back({dw4::game::InfoTone::dim, "Each save keeps the previous file as .bak beside it. The file holds the same bytes as "
                                                           "Dolphin's B2-GDJE-NDMWSaveData.gci (rename it to use it there). settings.ini [data] "
                                                           "save / save_b move the files; [data] cards = a GCI folder (e.g. Dolphin's GC/USA) "
                                                           "plays from that folder instead. Slot B holds a card once its file exists."});
            return lines;
        };
        f1.save_slot_a = [&] { return player_store.describe(0); };
        f1.save_import = &save_import_page;
        f1.import_refusal = [&]() -> std::string {
            return offline_blocked() ? "Import offline, outside a network session." : std::string();
        };
        f1.import_run = [&](bool whole) {
            auto& page = save_import_page;
            if (!page.source() || offline_blocked()) return;
            const auto moves = whole ? std::vector<dw4::save::BoxMove>{} : page.moves();
            if (!whole && (moves.empty() || page.clash())) return;
            const auto outcome = dw4::game::import_save(player_store, page.slot, *page.source(), moves);
            page.message = outcome.message;
            page.message_ok = outcome.ok;
            engine.log(outcome.message);
            dw4::game::menu_log(std::string("menu: import ") + (outcome.ok ? "done: " : "failed: ") + outcome.message);
            saves_tab.read_at = {};
        };
        f1.settings_file = [&] { return settings.file; };
        f1.controller_log = [&] { return view.controller_log ? view.controller_log->path().string() : std::string(); };
        f1.cloud_panel = &cloud_panel;
        f1.card_store = &player_store;
        f1.cloud_available = [&] { return !online && !net.active() && !net.in_lobby(); }; // (the classic menu's panel too)
        f1.texture_panel = [&] {
            dw4::game::TexturePackPanel panel;
            panel.pack = &texture_pack;
            panel.folder = settings.texture_pack.empty() ? mods_folder("textures") : settings.texture_pack;
            panel.reload = reload_pack;
            panel.loading = pack_loader.busy();
            return panel;
        };
        f1.mods = &mods;
        f1.mods_root = mods_root;
        f1.net_in_lobby = [&] { return net.in_lobby(); };
        f1.session_lines = [&] {
            std::vector<dw4::game::InfoLine> lines;
            if (net.active()) {
                lines.push_back({dw4::game::InfoTone::normal, "Playing a direct session as player " + std::to_string(net.local_slot() + 1) + " of " +
                                                                  std::to_string(net.start().players) + " (input delay " +
                                                                  std::to_string(net.start().delay) + " steps)."});
                if (net.desync()) lines.push_back({dw4::game::InfoTone::error, "Desync at step " + std::to_string((unsigned long long)*net.desync()) + "."});
            } else if (net.in_lobby()) {
                lines.push_back({dw4::game::InfoTone::normal, lobby_status});
            } else if (online) {
                const auto& room = online->room();
                lines.push_back({dw4::game::InfoTone::normal,
                                 "The world as " + room.account + " (instance " + std::to_string(online->session().wid()) + ")"});
                lines.push_back({dw4::game::InfoTone::normal, "Instance " + std::to_string(online->session().inst()) + ", slot " +
                                                                  std::to_string(online->session().own_slot() + 1) + ", " +
                                                                  dw4::game::online::mode_name(online->session().mode()) + ", input delay " +
                                                                  std::to_string(online->session().delay())});
                if (auto* character = online->character()) lines.push_back({dw4::game::InfoTone::dim, character->status_text()});
                lines.push_back({dw4::game::InfoTone::dim, online->story_line()});
            }
            return lines;
        };
        f1.connection_lines = [&] {
            std::vector<dw4::game::InfoLine> lines;
            if (!online) return lines;
            const auto& session = online->session();
            const auto& link = session.net();
            const auto& recent = session.stats().recent();
            const auto& delayed = session.stats().delayed_total();
            const bool playing = session.mode() == dw4::game::online::Mode::sealed;
            const auto quality = dw4::game::online::link_quality(playing ? recent.input_ticks(session.delay()) : 0, link.network_rtt_ms(), recent.drop_rate(),
                                                                 session.overlay(steady_seconds()).waiting_for_server);
            const auto tone = quality == dw4::game::online::LinkQuality::good   ? dw4::game::InfoTone::ok
                              : quality == dw4::game::online::LinkQuality::fair ? dw4::game::InfoTone::warn
                                                                                : dw4::game::InfoTone::error;
            char text[320];
            lines.push_back({tone, std::string("Link: ") + dw4::game::online::link_quality_name(quality)});
            if (link.rtt_ms >= 0 && link.from_relay)
                std::snprintf(text, sizeof text, "Ping (network round trip to the server): %.0f ms. The server measures %.0f ms (spread %d ms): that "
                                                 "includes about %.0f ms of waiting for this game's next picture.",
                              link.network_rtt_ms(), link.rtt_ms, int(link.rtt_spread_ms), std::max(0.0, link.pass_wait_ms));
            else if (link.rtt_ms >= 0)
                std::snprintf(text, sizeof text, "Ping (network round trip to the server): %.0f ms (TCP estimate)", link.rtt_ms);
            else
                std::snprintf(text, sizeof text, "Ping: not measured yet");
            lines.push_back({link.rtt_ms >= 0 ? dw4::game::InfoTone::normal : dw4::game::InfoTone::dim, text});
            lines.push_back({dw4::game::InfoTone::normal, session.delay_details()});
            if (recent.samples) {
                std::snprintf(text, sizeof text, "Your inputs, last seconds: %.0f ms until they run (max %.0f); %.1f %% came too late for the server.",
                              recent.exec_avg() * 1000.0, recent.exec_max * 1000.0, recent.drop_rate() * 100.0);
                lines.push_back({dw4::game::InfoTone::normal, text});
            }
            if (link.from_relay && link.sealed) {
                std::snprintf(text, sizeof text, "Server: %llu of your inputs filled in, %llu late, of %llu in this stage.",
                              static_cast<unsigned long long>(link.filled), static_cast<unsigned long long>(link.late),
                              static_cast<unsigned long long>(link.sealed));
                lines.push_back({dw4::game::InfoTone::normal, text});
            }
            std::snprintf(text, sizeof text, "Session: %llu inputs with others, latency avg %.0f ms; %d reconnects, %d resyncs, %zu stalls caught up.",
                          static_cast<unsigned long long>(delayed.samples), delayed.exec_avg() * 1000.0, link.reconnects, link.resyncs,
                          session.backlog_runs());
            lines.push_back({dw4::game::InfoTone::dim, text});
            if (online->log().is_open()) {
                lines.push_back({dw4::game::InfoTone::dim, "When online play lags, send this file (it holds no password):"});
                lines.push_back({dw4::game::InfoTone::normal, online->log().path().string()});
            }
            return lines;
        };
        f1.end_session = [&] { end_session(); };
        f1.net_close = [&] { net.close(); };
        f1.leave_room = [&] { leave_room(); };
        f1.copy_log_path = [&] {
            if (online && online->log().is_open()) ImGui::SetClipboardText(online->log().path().string().c_str());
        };
        // (The console menu's Online page: the same lobby, form fields and
        // requests as the PC's F1 Online tab; the requests are carried out
        // below the menus for both.)
        f1.online_lobby = [&] { return lobby.get(); };
        f1.online_ui = &online_ui;
        f1.room_live = [&]() -> const dw4::game::RoomLive* { return online ? &last_room_live : nullptr; };
        // The LAN page of both menus (lan_page.hpp): its form from settings.ini
        // [lan], this pass's facts, its requests carried out in the loop.
        dw4::game::lan::LanPage lan_page;
        lan_page.port = settings.lan_port;
        lan_page.address = settings.lan_address;
        const auto lan_facts = [&] {
            dw4::game::lan::Facts facts;
            if (net.active()) {
                facts.phase = dw4::game::lan::Phase::playing;
                facts.slot = net.local_slot();
                facts.players = net.start().players;
                facts.delay = net.start().delay;
                facts.desync = net.desync();
            } else if (net.in_lobby()) {
                facts.phase = net.role() == dw4::game::NetSession::Role::host ? dw4::game::lan::Phase::hosting : dw4::game::lan::Phase::joining;
                facts.status = lobby_status;
            }
            facts.host = net.role() == dw4::game::NetSession::Role::host;
            // (Online play and LAN never together: a world session, or the
            // online screens starting one.)
            facts.online = online != nullptr || (lobby && (lobby->in_world() || lobby->screen() == dw4::game::online::Screen::starting));
            const auto* sys = engine.get<dw4::engine::GameSystem>();
            // (Past the title: a game the session's start ends; the boot,
            // before its first stage, and the title are none.)
            const std::string stage = engine.stage_name();
            facts.game_running = (sys && sys->game_started) || (!stage.empty() && !dw4::game::is_menu_stage(stage));
            if (const auto refusal = dw4::game::online::lan_refusal()) facts.refusal = *refusal;
            return facts;
        };
        f1.lan = &lan_page;
        f1.lan_facts = lan_facts;
        f1.stage_info = [&] {
            return "Stage: " + engine.stage_name() + "  (" + engine.loader_state() + ")  frame " +
                   std::to_string((unsigned long long)(dw4::game::menu_still() ? 0 : engine.frame()));
        };
        // (Whether F1 pauses the game when it is open: the loop's pause, the
        // lower screen's Menu tab and the console menu's chip.)
        const auto menu_pauses = [&] { return settings.pause_in_menu && !options.smoke_frames && !net.active() && !online; };
        f1.game_paused = [&, menu_pauses] { return show_menu && menu_pauses(); };
        f1.toast = [&](const std::string& title, const std::string& text) {
            toasts.push_back({title, text, std::chrono::steady_clock::now() + std::chrono::seconds(4)});
        };
        // ---- Android's console F1 menu (console_menu.hpp, docs/CONSOLE_MENU.md):
        // the same actions and ops in console style. Its test switches count
        // in test runs, and on Android through --env (debuggable builds).
        const auto menu_env = [&](const char* name) -> const char* {
#ifdef SDL_PLATFORM_ANDROID
            return std::getenv(name);
#else
            return options.smoke_frames ? std::getenv(name) : nullptr;
#endif
        };
        dw4::game::ConsoleMenu console{f1};
        const bool console_default = [&] {
            const char* style = menu_env("DW4_MENU_STYLE");
#ifdef DW4_STEAMVR
            if (view.steamvr && !style) return true;
#endif
#ifdef SDL_PLATFORM_ANDROID
            return !(style && std::string(style) == "classic");
#else
            return style && std::string(style) == "console";
#endif
        }();
        view.console_menu = console_default;
        bool console_open = false; // F1 showed in console style in the last pass
        // DW4_MENU_TRACE: the game's pad in the 3 passes after the console menu closed (the latch).
        const bool console_trace = menu_env("DW4_MENU_TRACE") != nullptr;
        int console_after_close = 0;
        // DW4_MENU_LOWER=1 (PC test runs): the window stands for the lower
        // screen, the console menu in its Menu panel (with DW4_WINDOW=1240x1080).
        // With DW4_SCREEN2_TAB=status|online|... its panels show there while
        // the menu is closed, and their buttons open it.
        const bool menu_lower_test = menu_env("DW4_MENU_LOWER") != nullptr;
        const bool lower_panels_test = menu_lower_test && menu_env("DW4_SCREEN2_TAB") != nullptr;
        if (const char* input = menu_env("DW4_MENU_INPUT")) console.set_input_mode(std::string(input) == "touch");
        // The menu script and its virtual pad (menu_script.hpp): --menu-script
        // FILE or DW4_MENU_SCRIPT=FILE, the pad's family DW4_MENU_PAD (thor).
        dw4::game::MenuScript menu_script;
        {
            std::string script_file = options.menu_script.string();
#ifndef SDL_PLATFORM_ANDROID
            // (A test switch: without --smoke-test it would attach a virtual
            // pad and end the run at the script's end.)
            if (!script_file.empty() && !options.smoke_frames) {
                std::cout << "menu script: ignored (--menu-script needs --smoke-test)\n";
                script_file.clear();
            }
#endif
            if (const char* file = menu_env("DW4_MENU_SCRIPT"); file && script_file.empty()) script_file = file;
            std::string error;
            if (!script_file.empty() && !menu_script.load(std::filesystem::u8path(script_file), error)) throw std::runtime_error("menu script: " + error);
            const char* pad = menu_env("DW4_MENU_PAD");
            if ((pad || !script_file.empty()) && !menu_script.attach_pad(pad ? pad : "thor", error)) throw std::runtime_error("menu script: " + error);
            if (menu_script.active()) gesture_test.watch();
        }
        auto print_load_timing = [&] {
            const std::string control = load_timing.control ? std::to_string(load_timing.control - load_timing.begin) : std::string("-");
            std::printf("loadtime %s%s: started after %lld fields, control after %s fields, loop %.1f ms (longest pass %.1f ms)\n",
                        load_timing.stage.c_str(), load_timing.fast ? " (fast)" : "",
                        load_timing.started ? (long long)(load_timing.started - load_timing.begin) : -1LL, control.c_str(),
                        load_timing.total_ms, load_timing.longest_ms);
        };
        // Release 0.3.0, the AFK mark (idle_tracker.hpp): how long this
        // machine's player gave no input in a world session.
        // DW4_AFK_SECONDS=N (development builds, the scenarios of
        // tools/online_test): away after N seconds instead of five minutes.
        dw4::game::IdleTracker idle{[]() -> double {
#ifdef DW4_ONLINE_DEV
            if (const char* text = std::getenv("DW4_AFK_SECONDS"); text && *text) return std::atof(text);
#endif
            return dw4::game::IdleTracker::kAwayAfter;
        }()};
        idle.start(steady_seconds()); // (a session of the command line runs already)
        dw4::game::PyramidIdle pyramid_idle;
        // A reset of the graphics driver (gl_reset.hpp), asked once per pass:
        // a new context and every object again, or the game ends as if the
        // player had closed it (no OpenGL call after that), with its own exit
        // code and a message after the shutdown (main).
        auto reset_host = window_reset_host(g_game_window, false, frame, [&] { return view.test_run || !settings.vsync ? 0 : 1; });
        reset_host.rebuild = [&] {
            if (renderer && g_test_resets.is(dw4::game::ResetTest::Kind::noshader)) renderer->fail_next_reset();
            dw4::game::rebuild_graphics(view);
        };
        reset_host.where = [&] { return "stage " + engine.stage_name() + ", frame " + std::to_string(frame) + " (" + dw4::game::local_time_text() + ")"; };
        const auto end_without_graphics = [&] {
            dw4::game::forget_graphics(view);
            SDL_GL_MakeCurrent(window, nullptr);
            g_game_window.gone = true;
            exit_code = dw4::game::kGraphicsLostExit;
            running = false;
        };
        while (running) {
            const auto pass_start = std::chrono::steady_clock::now();
            view.pass_started = pass_start;
            if (draw) {
                if (g_test_resets.take(false, frame, true) && renderer) renderer->make_up_out_of_memory();
                const auto outcome = g_game_window.reset_guard.check(reset_host);
                g_test_resets.now.reset();
                if (outcome == dw4::game::ResetGuard::Outcome::ended) {
                    g_run_mark.note_reset();
                    end_without_graphics();
                    break;
                }
                if (outcome == dw4::game::ResetGuard::Outcome::rebuilt) {
#ifdef DW4_STEAMVR
                    if (view.steamvr) view.steamvr->rebuild();
#endif
                    g_run_mark.note_reset();
                    toasts.push_back({"Graphics", dw4::game::kResetNotice, std::chrono::steady_clock::now() + std::chrono::seconds(10)});
                    // (The time it took is not caught up.)
                    dw4::game::note_lifecycle(dw4::game::LifecycleNote::foreground);
                }
            }
            bool pass_presented = false; // (online.log's pictures per second)
            float pass_phase = -1;       // (online.log's smooth motion: the picture's place between two steps; -1: none)
            if (draw && !context_loss_frames.empty() && frame >= context_loss_frames.front()) {
                context_loss_frames.erase(context_loss_frames.begin());
                // (DW4_TEST_CONTEXT_LOSS: SDL_androidevents.c's restore after a
                // lost context, with the old context really gone.)
                if (std::string why; renew_context(g_game_window, 0, why)) {
                    SDL_Event reset{};
                    reset.type = SDL_EVENT_RENDER_DEVICE_RESET;
                    reset.render.windowID = SDL_GetWindowID(window);
                    SDL_PushEvent(&reset);
                    std::cout << "test: the OpenGL context lost and made again at frame " << frame << '\n';
                } else {
                    std::cout << "test: no second OpenGL context at frame " << frame << ": " << why << '\n';
                }
            }
            // The menu script's inputs of this pass (before the events are read).
            if (menu_script.active()) {
                dw4::game::MenuScript::Host script_host{view, console};
                menu_script.update(script_host);
                if (!script_host.shot.empty() && !options.screenshot.empty()) ui_shot = script_host.shot;
                if (script_host.finished) {
                    if (menu_script.failures()) exit_code = 3;
                    running = false;
                }
            }
            SDL_Event event;
            // The online chat (release 0.2.6, chat_overlay.hpp): with an online
            // world session, no F1 menu and no title screen, T opens the input
            // line; while it is open the keys are the line's (F1 and F11 pass).
            // A text field of the panels over the running game (the second
            // screen's Chat tab, its Online panel: the PC's overlay in this
            // window's ImGui context, the Thor's lower screen in its own)
            // has the keyboard: its keys are the field's, as in the chat's
            // own line. The chat key opens no line then (the field gets the
            // character; an open line closes, one keyboard owner) and this
            // machine's pads stay neutral (below). (ImGui's WantTextInput is
            // the last frame's: a field active there takes this pass's keys.)
            const bool field_typing = (ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput) || dw4::game::screen2_typing();
            const auto chat_available = [&] { return online && !show_menu && !title_online.active && !title_driver.covering() && !field_typing; };
            // The original title, pause and in-game windows take the normal
            // first player's pad. Leave port dialogs and text fields tappable.
            const auto touch_visible = [&] {
                return touch_enabled && !show_menu && !title_online.active && !field_typing && !chat_overlay.typing() &&
                       !free_camera && !view.unfocused && !view.results.open() && !net.in_lobby();
            };
            if (touch_visible()) {
                touch.configure(!view.gamepads.empty(), chat_available());
                if (ImGui::GetCurrentContext()) {
                    const auto size = ImGui::GetIO().DisplaySize;
                    if (size.x > 0 && size.y > 0) touch.resize(size.x, size.y);
                }
            } else if (touch_enabled) touch.reset();
            if (!online) {
                idle.start(steady_seconds());
                pyramid_idle.update(steady_seconds(), 0, {}, false, false);
            }
            engine_home.before_events();
#ifdef DW4_STEAMVR
            // Wait once per presentation, before polling the pads and mouse.
            if (view.steamvr && !view.steamvr->begin()) { running = false; break; }
            if (view.steamvr) {
                const bool allowed = !view.capture && !view.console_capturing && !field_typing && !chat_overlay.typing() &&
                                     !title_online.active && !title_driver.covering() && !gesture_wheel.open() &&
                                     !net.in_lobby() && !view.pad_latch;
                if (view.steamvr->menu_pressed(steady_seconds(), allowed))
                    dw4::game::toggle_menu_logged(view, "Touch menu");
            }
#endif
            bool social_focus = !view.unfocused && !(SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED);
#ifdef DW4_STEAMVR
            if (view.steamvr) social_focus = view.steamvr->input_focused();
#endif
            if (!online || !online->session().social_ready() || !social_focus || engine.loading() || engine.held() || show_menu)
                view.social.suspend();
            dw4::PadStick mouse_motion{};
            bool pad_event = false, recenter = false;
            const auto mouse_available = [&](const SDL_Event* input = nullptr) {
                if (free_camera || title_online.active || title_driver.covering() || field_typing || chat_overlay.typing() ||
                    gesture_wheel.open() || net.in_lobby() || !dw4::game::game_mouse_free(view, input)) return false;
                if (!online) return true;
                using Mode = dw4::game::online::Mode;
                const auto& session = online->session();
                return (session.mode() == Mode::solo || session.mode() == Mode::sealed) && !online->leave_prompt &&
                       !session.prompt() && !session.holding_press() && !session.boss_choice() && !session.follow_prompt();
            };
            const auto mouse_panel = [&] {
                const int slot = online || net.active() ? own_slot() : 0;
                const auto* panels = engine.get<dw4::engine::PanelManager>();
                const int kind = panels && !engine.held() ? panels->quick_panel_kind(slot) : -1;
                if (kind >= 0) {
                    const auto player = dw4::game::gesture_standing(engine, slot);
                    if (player.present && player.alive && player.control && player.panel && !dw4::game::game_window_open(engine, slot)) {
                        game_mouse.panel(slot, kind);
                        return;
                    }
                }
                game_mouse.panel(-1, -1);
            };
            while (SDL_PollEvent(&event)) {
#ifdef DW4_STEAMVR
                if (view.steamvr && event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
                    if (event.key.key == SDLK_F6) { view.steamvr->toggle_view(); follow.reset(); continue; }
                    if (event.key.key == SDLK_F8) { view.steamvr->recenter(); continue; }
                    if (event.key.key == SDLK_F7) { view.steamvr->toggle_panel(); continue; }
                }
#endif
                if (online) idle.event(event, steady_seconds()); // (the AFK mark: before anybody takes the event)
                if (touch_enabled && (event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WILL_ENTER_BACKGROUND))
                    touch.reset();
                if (touch_visible() && (touch.event(event) || touch.consume_mouse(event))) {
#ifdef SDL_PLATFORM_ANDROID
                    if (event.type == SDL_EVENT_FINGER_DOWN) view.last_touch = std::chrono::steady_clock::now();
#endif
                    continue;
                }
                if (chat_overlay.event(event, online ? &online->session() : nullptr, chat_available(), settings, steady_seconds(), view.window))
                    continue;
                // A binding being edited, ImGui, quit, the window size,
                // controllers, the View button, F1 and F11 (host_view.hpp).
                // A results panel may close inside host_event. Its click is
                // still the panel's, even if the pointer now looks free.
                const bool mouse_event = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_WHEEL;
                const bool take_mouse = mouse_event && mouse_available(&event);
                if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WILL_ENTER_BACKGROUND) game_mouse = {};
                if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && view.window)
                    game_mouse.button(dw4::game::mouse_button(event.button, SDL_GetWindowID(view.window)), false);
                if (dw4::game::host_event(view, event)) continue;
                if (take_mouse) {
                    const auto window = SDL_GetWindowID(view.window);
                    if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                        mouse_panel();
                        if (game_mouse.scroll(event.wheel, window)) view.pads.key_input();
                    } else {
                        const auto button = dw4::game::mouse_button(event.button, window);
                        if (dw4::game::mouse_bound(settings, button.mouse)) {
                            game_mouse.button(button, true);
                            view.pads.key_input();
                        } else if (button.mouse == SDL_BUTTON_MIDDLE) recenter = true;
                    }
                }
                if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.key == SDLK_F5) save_state(0);
                if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.key == SDLK_F9) load_state(0);
                if (!free_camera && !title_online.active && !title_driver.covering() && !show_menu && !field_typing &&
                    !chat_overlay.typing() && !gesture_wheel.open() && !view.unfocused && !view.pad_latch) {
                    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.key == SDLK_F3 && !net.in_lobby() &&
                        settings.chat_key != event.key.scancode && settings.gesture_key != event.key.scancode &&
                        std::find(settings.gesture_keys.begin(), settings.gesture_keys.end(), event.key.scancode) == settings.gesture_keys.end() &&
                        std::none_of(settings.keys.begin(), settings.keys.end(), [&](const auto& keys) {
                            return std::find(keys.begin(), keys.end(), event.key.scancode) != keys.end();
                        })) {
                        auto cfg = settings.camera;
                        const int next = (int(cfg.view) + 1) % int(std::size(dw4::game::kCameraViews));
                        cfg.view = dw4::game::CameraView(next);
                        dw4::game::ops::set_camera(dw4::game::host_ops(view), cfg);
                        state_message = std::string("Camera: ") + dw4::game::kCameraViews[next];
                        message_until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                    }
                    if (dw4::game::real_input(event) == dw4::game::InputKind::pad && !view.pads.pads().empty()) {
                        const auto id = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? event.gbutton.which : event.gaxis.which;
                        if (id == view.pads.pads().front().id) pad_event = true;
                    }
                    if (event.type == SDL_EVENT_MOUSE_MOTION && view.window && event.motion.windowID == SDL_GetWindowID(view.window) &&
                        event.motion.which != SDL_TOUCH_MOUSEID && event.motion.which != SDL_PEN_MOUSEID) {
                        if (view.wheel_mouse || (!event.motion.state && SDL_GetMouseFocus() == view.window)) {
                            mouse_motion.x += event.motion.xrel;
                            mouse_motion.y += event.motion.yrel;
                        }
                    }
                }
                if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F2) {
                    free_camera = !free_camera;
                    if (!free_camera) view.picture.view.debug_camera.reset();
                }
                if (free_camera && event.type == SDL_EVENT_MOUSE_MOTION && (event.motion.state & SDL_BUTTON_RMASK)) {
                    free_yaw -= event.motion.xrel * 0.005f;
                    free_pitch = std::clamp(free_pitch - event.motion.yrel * 0.005f, -1.5f, 1.5f);
                }
            }
            // (F1 opened or the session ended: the line closes. A line that
            // closed latches the pads until every key is up: the Enter that
            // sent it, the Esc that closed it never reach the game.)
            if (touch_enabled && touch.chat_pressed() && touch_visible() && chat_available()) {
                touch.reset();
                game_mouse = {};
                chat_overlay.open_touch(view.window);
            }
            chat_overlay.update(chat_available(), view.window);
            if (chat_overlay.take_closed()) view.pad_latch = true;
            // (A field that let go of the keyboard latches the pads the same
            // way: the Enter that sent the Write line, the Esc that left the
            // field never reach the game.)
            if (field_typed && !field_typing) view.pad_latch = true;
            field_typed = field_typing;
            if (online) online->session().set_chat_global(settings.chat_global);
            // The AFK mark: what is held on this machine's devices, whoever has
            // the input (the game, the F1 menu, the chat, a field).
            if (online) {
                const double now_s = steady_seconds();
                int key_count = 0;
                const bool* keys = SDL_GetKeyboardState(&key_count);
                idle.held(keys, key_count, SDL_GetMouseState(nullptr, nullptr), now_s);
                for (SDL_Gamepad* pad : view.gamepads) idle.pad(dw4::game::read_pad(pad, view.family_of(pad)), now_s);
                idle.second_screen_touch(dw4::game::screen2_seconds_since_touch(), now_s);
                idle.chat_lines(online->session().chat_lines_sent(), now_s);
            }
            if (view.quit_requested) running = false;
            if (!view.graphics_failure.empty()) { // (host_event: the objects after a lost context)
                end_without_graphics();
                break;
            }
            if (graphics_menu_open && !show_menu) note_graphics();
            graphics_menu_open = show_menu;
            // Back from the background (Android; the loop stood in
            // SDL_PollEvent): the game goes on where it stopped, without
            // catching up the time it stood.
            if (dw4::game::take_lifecycle(dw4::game::LifecycleNote::foreground)) {
                last = std::chrono::steady_clock::now();
                accumulator = 0;
                view.next_present = view.last_present = last;
                std::cout << "lifecycle: the game goes on\n";
            }
            // Android said memory is short: the textures no picture used in
            // the last frames go (they come again when drawn).
            if (dw4::game::take_lifecycle(dw4::game::LifecycleNote::low_memory) && renderer) {
                const auto trimmed = renderer->trim_textures();
                std::cout << "lifecycle: low memory: " << trimmed.textures << " textures (" << (trimmed.bytes >> 10) << " KiB) let go\n";
            }
            // The display language between two steps (docs/L10N.md): a change
            // lays every text line out again; nothing in the game state moves.
            // The PAL import's end: its packs read again, the selection kept.
            if (auto outcome = pal_import.poll()) {
                for (const auto& note : outcome->notes) std::cout << "pal import: " << note << '\n';
                std::cout << "pal import: " << outcome->message << '\n';
                if (outcome->ok) {
                    const std::string kept = languages.selected();
                    languages.discover(pal_paths.lang_root, pal_paths.out_root);
                    std::string why;
                    if (kept != "en" && !languages.select(kept, &why)) std::cout << "language: " << why << '\n';
                    log_language_notes();
                }
                state_message = outcome->message;
                message_until = std::chrono::steady_clock::now() + std::chrono::seconds(outcome->ok ? 6 : 10);
            }
            languages.at_frame(frame);
            languages.sync(engine, renderer);
            log_language_notes();
            // Input: player 1 is the keyboard and the first gamepad, players 2-4
            // the further gamepads, each on its own controller slot. The main
            // stick, the D-pad and the C-stick stay separate inputs like on a
            // GameCube pad (controls.hpp): movement keys and a left stick walk,
            // D-pad keys and buttons only set D-pad bits, C-stick keys and a
            // right stick move the C-stick.
            std::array<dw4::HostPadInput, 4> live{};
            if (!mouse_available()) game_mouse = {};
            if (free_camera) {
                const bool* keys = SDL_GetKeyboardState(nullptr);
                const dw4::engine::Vec3f forward{std::sin(free_yaw) * std::cos(free_pitch), std::sin(free_pitch), std::cos(free_yaw) * std::cos(free_pitch)};
                const dw4::engine::Vec3f right = dw4::engine::normalize(dw4::engine::cross(forward, {0, 1, 0}));
                const float speed = keys[SDL_SCANCODE_LSHIFT] ? 8.0f : 2.0f;
                if (keys[SDL_SCANCODE_W]) free_eye = free_eye + forward * speed;
                if (keys[SDL_SCANCODE_S]) free_eye = free_eye - forward * speed;
                if (keys[SDL_SCANCODE_D]) free_eye = free_eye + right * speed;
                if (keys[SDL_SCANCODE_A]) free_eye = free_eye - right * speed;
                if (keys[SDL_SCANCODE_E]) free_eye.y += speed;
                if (keys[SDL_SCANCODE_Q]) free_eye.y -= speed;
                view.picture.view.debug_camera = make_camera(free_eye, free_eye + forward);
            } else if (!show_menu && !title_online.active && !chat_overlay.typing() && !field_typing) {
                // The keyboard and the controllers (host_view.hpp). (Typing in
                // the chat's line or a field of the second screen's panels:
                // the own pads stay neutral, through the normal sealed path,
                // as with the F1 menu open; chat design 4, plan 1.6.)
                live = dw4::game::read_live_input(view, game_mouse.buttons());
                if (touch_visible() && !view.pad_latch) touch.apply(live[0], follow.active());
                if (console_after_close > 0) {
                    --console_after_close;
                    char text[64];
                    std::snprintf(text, sizeof text, "menu: game pad after close: %08x", unsigned(live[0].buttons));
                    dw4::game::menu_log(text);
                }
            }
            // While another window has the focus the game pauses and goes
            // quiet when [menu] pause_unfocused says so (default on Android:
            // the notification shade or the quick settings, Android pauses the
            // app only when it leaves the screen and the controller's input
            // goes to that window meanwhile; the PC's default is off: Alt+Tab,
            // a minimized window). Never in a session (its steps are every
            // member's) or a test run.
            const bool focus_paused =
#ifdef DW4_STEAMVR
                !(view.steamvr && view.steamvr->input_focused()) &&
#endif
                view.unfocused && settings.pause_unfocused && !options.smoke_frames && !net.active() && !net.in_lobby() && !online;
#ifdef DW4_STEAMVR
            if (view.steamvr) {
                using dw4::game::VrPlace;
                auto place = VrPlace::blocked;
                if (!free_camera && !title_online.active && !title_driver.covering() && !show_menu && !field_typing &&
                    !chat_overlay.typing() && !gesture_wheel.open() && !view.pad_latch && !focus_paused && !net.in_lobby()) {
                    place = VrPlace::menu;
                    const int slot = own_slot();
                    const auto* title = engine.get<dw4::engine::Title2Manager>();
                    if (title && title->state() == 1 && title->sub() == 2 && title->step() == 1 && title->detail() == 0)
                        place = VrPlace::start_prompt;
                    if (const auto* panels = engine.get<dw4::engine::LoadIntf2Manager>()) {
                        const auto panel = panels->panel(std::clamp(slot, 0, 3));
                        if (panel && panel->state == 8 && panel->sub == 3 && panel->detail == 1)
                            place = VrPlace::start_prompt;
                    }
                    const auto player = dw4::game::gesture_standing(engine, slot);
                    if (player.present && player.alive && player.control && !view.results.open() && !engine.held() &&
                        !dw4::game::game_window_open(engine, slot) &&
                        !(online && (online->leave_prompt || online->session().prompt() || online->session().holding_press() ||
                                     online->session().boss_choice() || online->session().follow_prompt()))) {
                        if (player.panel) place = VrPlace::quick;
                        else if (view.steamvr->immersive() && follow.active())
                            place = engine.main_lobby() ? VrPlace::lobby : VrPlace::field;
                    }
                }
                dw4::merge(live[0], view.steamvr->read(place, steady_seconds(), settings.vr, engine, own_slot(),
                                                         lobby.get(), online ? &online->session() : nullptr, settings_changed));
                const auto yaw = view.steamvr->take_smooth_turn();
                if (pad_replay.empty() && !(live[0].buttons & dw4::pad_button::start))
                    follow.turn_continuously(yaw);
            }
#endif
            if (focus_paused != focus_paused_before) {
                std::cout << (focus_paused ? "focus: another window is in front: the game pauses\n" : "focus: back: the game goes on\n");
                focus_paused_before = focus_paused;
            }
            // ---- The gestures (gestures.hpp): where the game is, the wheel
            // (gesture_wheel.hpp), and what the wheel, the pages' buttons and
            // the chat's words asked for; before anything takes the pads. The
            // open wheel's player is neutral through `live`, as while typing
            // in the chat: never through show_menu (an open menu pauses the
            // game offline) or pad_latch (it silences every pad).
            {
                const double gesture_now = steady_seconds();
                const int own = std::clamp(own_slot(), 0, 3);
                const bool together = online || net.active();
                dw4::game::GesturePlace place;
                place.lobby = dw4::game::online::is_hub_stage(engine.stage_name());
                place.limited = together;
                // (Others see it: it starts some steps ahead, so that they miss less of the start.)
                place.lead = online ? dw4::game::gesture_lead(online->session()) : dw4::game::gesture_lead(net);
                place.local = together ? std::uint8_t(1u << own) : std::uint8_t(0xF);
                place.show_others = settings.gesture_show_others;
                if (online) place.access = online->session().gesture_access();
                gestures.set_place(place);
                // (A scripted test run reads no device here, but the menu script's pad.)
                const bool devices = !options.smoke_frames || menu_script.active();
                auto wheel_input = devices ? dw4::game::read_gesture_wheel_input(view, gesture_now, gesture_steps) : dw4::game::GestureWheelInput{};
                // Free look must not preselect a gesture on opening.
                if (!gesture_wheel.mouse()) wheel_input.mouse_x = wheel_input.mouse_y = 0.f;
                wheel_input.now = gesture_now;
                wheel_input.tick = gesture_steps;
                wheel_input.delay = online ? online->session().delay() : net.active() ? net.start().delay : 0;
                // Beside what the game decides (gesture_wheel_allowed): nothing
                // of the port's own is in front of it, and online a live step
                // runs and no question is open or on its way. (Nor in the pass
                // that closed the F1 menu: the button that did is held then and
                // opens nothing, also when it is the wheel's own.)
                const bool menu = std::exchange(gesture_menu, show_menu) || show_menu;
                bool wheel_free = devices && !menu && !title_online.active && !chat_overlay.typing() && !field_typing && !free_camera &&
                                  !view.pad_latch && !title_driver.covering() && !net.in_lobby() && !focus_paused && !engine.held();
                if (online) {
                    using Mode = dw4::game::online::Mode;
                    const auto& session = online->session();
                    const bool stepping = session.mode() == Mode::solo || session.mode() == Mode::sealed;
                    wheel_free = wheel_free && stepping && !online->leave_prompt && !session.prompt() && !session.holding_press() &&
                                 !session.boss_choice() && !session.follow_prompt();
                }
                bool own_stands = false, camera_control = false;
                for (int pad = 0; wheel_free && pad < 4; ++pad) {
                    const int slot = gesture_slot(pad);
                    if (slot < 0) continue;
                    const auto standing = dw4::game::gesture_standing(engine, slot);
                    wheel_input.allowed[std::size_t(pad)] = dw4::game::gesture_wheel_allowed(standing);
                    if (pad == 0) {
                        own_stands = wheel_input.allowed[0] && standing.sequence == "SQ_WAIT";
                        camera_control = standing.control && standing.present && standing.alive;
                    }
                }
                gesture_wheel.update(wheel_input); // (every pass: it closes when nobody may have it open)
                gesture_wheel.filter(live);
                if (gesture_wheel.open()) game_mouse = {};
                // The gesture wheel owns its own capture. Leave the pointer free
                // for interactive panels drawn over the game on the main screen.
                const bool panels = settings.screen2_overlay &&
                                    !(settings.screen2_mode == dw4::game::Screen2Mode::automatic && dw4::game::screen2_display().surface);
                const bool can_look = camera_control && !view.unfocused && !gesture_wheel.open() && !view.results.open() &&
                                      follow.active() && !panels &&
                                      !(ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse);
                const bool keyboard = view.pads.player_family(0) == dw4::game::PadFamily::keyboard;
                const bool look = look_pointer.capture(gesture_now, can_look, keyboard, pad_event, live[0], mouse_motion);
                if (can_look && recenter) follow.center();
#ifdef DW4_STEAMVR
                if (view.steamvr) mouse_motion.y = 0;
#endif
                if (look && view.wheel_mouse && view.window && SDL_GetWindowRelativeMouseMode(view.window))
                    follow.mouse(mouse_motion.x, mouse_motion.y);
                dw4::game::hold_gesture_mouse(view, gesture_wheel.mouse() || look);
                if (menu_script.active() && gesture_wheel_logged != gesture_wheel.open()) {
                    gesture_wheel_logged = gesture_wheel.open();
                    dw4::game::menu_log("[" + std::to_string(frame) + "] gesture wheel " + (gesture_wheel_logged ? "opens" : "closes") + ", player " +
                                        std::to_string(gesture_wheel.player() + 1));
                }
                if (const auto choice = gesture_wheel.take_choice()) {
                    const auto& button = gesture_ui.wheel[choice->place];
                    if (!button.grey.empty()) gesture_say(button.grey);
                    else if (button.id != 0) gesture_request(gesture_slot(choice->player), button.id);
                }
                if (const int id = std::exchange(gesture_ui.play, 0); id != 0) gesture_request(own, id);
                if (online)
                    if (const auto id = online->session().take_gesture_ask()) gesture_request(own, *id);
                if (const auto note = gestures.take_note()) gesture_say(*note);
                // The hint, once: the first time the own player stands in a
                // lobby with nothing in front of it and no other notice up.
                if (!settings.gesture_hint_seen && !view.test_run && own_stands && place.lobby && !gesture_wheel.open() && toasts.empty())
                    if (const auto hint = gesture_hint(view); !hint.empty()) {
                        toasts.push_back({dw4::game::kGesturesTitle, hint, std::chrono::steady_clock::now() + std::chrono::seconds(8)});
                        settings.gesture_hint_seen = true;
                        settings_changed = true;
                    }
            }
            // (Behind Play's loading screen the title is not heard either.)
            view.gain = title_driver.covering() || focus_paused ? 0.0f : 1.0f;
            // Fixed-step simulation at the NTSC field rate (59.94 Hz, one
            // original frame per field; Engine::step adds a field of time).
            const auto now = std::chrono::steady_clock::now();
            // (DW4_DEV_PRESENT: every pass is one present of the virtual refresh.)
            const double pass_seconds = dev.presenting() ? 1.0 / dev.hz : std::chrono::duration<double>(now - last).count();
            // With VSync the step clock counts a pass in the display's
            // refreshes (RefreshClock: the jitter of a pass's start no longer
            // decides between 0 and 2 steps); an online room's session paces
            // its steps from the measured time itself, test runs step once.
            // (DW4_DEV_MEASURED_CLOCK=1: the measured time as before, for a
            // comparison with DW4_FRAME_STATS.)
            static const bool measured_clock = std::getenv("DW4_DEV_MEASURED_CLOCK") && std::atoi(std::getenv("DW4_DEV_MEASURED_CLOCK")) != 0;
            const bool refresh_paced =
#ifdef DW4_STEAMVR
                !view.steamvr &&
#endif
                settings.vsync && !measured_clock && !dev.presenting() && !options.smoke_frames && !online && !net.active() && view.window;
            if (refresh_paced) {
                double refresh_hz = 0;
                if (const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(view.window)))
                    refresh_hz = mode->refresh_rate_numerator > 0 && mode->refresh_rate_denominator > 0
                                     ? double(mode->refresh_rate_numerator) / double(mode->refresh_rate_denominator)
                                     : double(mode->refresh_rate);
                accumulator += refresh_clock.pass(pass_seconds, refresh_hz);
            } else {
                refresh_clock.reset();
                accumulator += pass_seconds;
            }
            // (DW4_FRAME_STATS: when the step clock starts and stops counting
            // in refreshes; the first 20 changes.)
            static const bool pacing_trace = std::getenv("DW4_FRAME_STATS") != nullptr;
            static bool counting_before = false;
            static int counting_changes = 0;
            if (pacing_trace && refresh_clock.counting() != counting_before && counting_changes < 20) {
                counting_before = refresh_clock.counting();
                ++counting_changes;
                if (counting_before) std::printf("frames: the step clock counts in the display's refreshes (%.3f ms)\n", refresh_clock.period() * 1000.0);
                else std::printf("frames: the step clock takes the measured time (the passes do not come in whole refreshes)\n");
                std::fflush(stdout);
            }
            last = now;
            // (Online rooms keep real time in test runs too: the relay seals on its clock.)
            int steps = options.smoke_frames && !dev.presenting() && !online && !ui_script.loaded() ? (net.in_lobby() ? 0 : 1) : 0;
            if (options.smoke_frames && net.in_lobby()) std::this_thread::sleep_for(std::chrono::milliseconds(2));
            // DW4_MENU_HOST=port / DW4_MENU_JOIN=port (test runs): the LAN
            // page's Host / Join at frame 100, on loopback (the command line
            // keeps --host / --join).
            if (options.smoke_frames && frame == 100 && !net.active() && !net.in_lobby()) {
                if (const char* port = std::getenv("DW4_MENU_HOST")) {
                    lan_page.port = std::atoi(port);
                    lan_page.host(lan_facts());
                } else if (const char* join_port = std::getenv("DW4_MENU_JOIN")) {
                    lan_page.address = std::string("127.0.0.1:") + join_port;
                    lan_page.join(lan_facts());
                }
            }
            // The LAN page's requests (both F1 menus): Host listens (a test
            // run on loopback only: no firewall prompt, no other machine), Join
            // connects without blocking the game, Cancel ends the wait, Leave
            // the session (the own save goes back). The lobby below waits.
            if (auto request = lan_page.take_request()) {
                using LanKind = dw4::game::lan::Request::Kind;
                std::string error;
                std::vector<dw4::game::CardFile> my_card;
                if (request->kind == LanKind::host || request->kind == LanKind::join) my_card = session_card(player_store);
                if (request->kind == LanKind::host && !net.active() && !net.in_lobby()) {
                    const bool loopback = options.smoke_frames != 0;
                    if (net.host(request->port, request->players, dw4::game::lan::kDefaultDelay, data_hash(engine.resources()), error, loopback)) {
                        lan_host_gear = card_gear(my_card);
                        lan_host_card = std::move(my_card);
                        lan_page.addresses = loopback ? std::vector<std::string>{"127.0.0.1"} : dw4::game::local_addresses();
                        // (A test run hosts on loopback; it still asks for the machine's addresses and logs how many, not
                        // which: getifaddrs / GetAdaptersAddresses run on the device too.)
                        if (loopback) std::cout << "lan: " << dw4::game::local_addresses().size() << " network address(es) besides loopback\n";
                        lobby_status.clear();
                        if (settings.lan_port != request->port) {
                            settings.lan_port = request->port;
                            settings_changed = true;
                        }
                    } else {
                        lan_page.failed(error, false);
                    }
                } else if (request->kind == LanKind::join && !net.active() && !net.in_lobby()) {
                    // (The address is remembered as typed, also when nobody answers there: a typo is fixed in the field.)
                    if (settings.lan_address != request->address) {
                        settings.lan_address = request->address;
                        settings_changed = true;
                    }
                    if (net.join(request->target.host, request->target.port, data_hash(engine.resources()), my_card, error, card_gear(my_card)))
                        lobby_status.clear();
                    else
                        lan_page.failed(error, true);
                } else if (request->kind == LanKind::cancel && net.in_lobby()) {
                    net.close();
                    state_message.clear();
                } else if (request->kind == LanKind::leave && net.active()) {
                    // The session's game is not this machine's own: on alone a
                    // guest's pad would steer player 1, and an in-game save would
                    // write the session's players into the own slots A and B. The
                    // own save goes back (end_session), then the title with the own
                    // cards, as after an online session.
                    end_session();
                    offline_title();
                    show_menu = false;
                    dw4::game::menu_log("lan: left the LAN game: back to the title with your own save");
                }
            }
            if (net.in_lobby()) {
                dw4::game::SessionStart start;
                start.stage = "stagis10"; // everyone meets at the title
                start.cheats = std::uint8_t((engine.cheats().god ? 1 : 0) | (engine.cheats().infinite_mp ? 2 : 0) |
                                            (engine.cheats().one_hit ? 4 : 0));
                if (net.role() == dw4::game::NetSession::Role::host) {
                    start.card_a = lan_host_card;
                    start.gear_a = lan_host_gear;
                }
                start.exp_rate = engine.cheats().exp_rate;
                start.damage_dealt = engine.cheats().damage_dealt;
                start.damage_taken = engine.cheats().damage_taken;
                start.randomizer = engine.cheats().randomizer;
                start.fast_loading = engine.cheats().fast_loading;
                start.play_rules = engine.cheats().play_rules;
                std::string error;
                if (net.lobby(start, lobby_status, error)) {
                    begin_session();
                    // (Everyone starts at the title together: the menu closes.)
                    show_menu = false;
                } else if (!error.empty()) {
                    // (The page shows it under its button; over the game, the message.)
                    if (!show_menu) {
                        state_message = "LAN: " + error;
                        message_until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                    }
                    lan_page.failed(error, net.role() == dw4::game::NetSession::Role::guest);
                    net.close();
                } else if (!show_menu) {
                    state_message = "LAN: " + lobby_status;
                    message_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
                }
            }
            // (The LAN page's state changes as "lan: ..." lines: test runs wait for them.)
            if (const auto line = lan_page.trace(lan_facts()); !line.empty()) dw4::game::menu_log(line);
            // (Online play and LAN never together: the online screens over the
            // title close while a LAN game waits or runs, also when they were
            // open before F1's Host or Join; their Play would start a world
            // session beside it, and their pause would stop this machine's
            // steps for everyone.)
            if ((net.active() || net.in_lobby()) && title_online.active) {
                title_online.active = false;
                std::cout << "lan: the online screens over the title closed (a LAN game waits or runs)\n";
            }
            if (!net.active() && !net.in_lobby()) lan_host_card.clear();
            // (The online screens over an offline title wait while the title is
            // no menu, so no attract movie starts while the player types; over
            // the menu the title runs on: it waits for the player anyway.)
            const bool title_menu_open = [&] {
                const auto* title = engine.get<dw4::engine::Title2Manager>();
                return title && title->menu_open();
            }();
            const bool paused = f1.game_paused() || net.in_lobby() || focus_paused || (title_online.active && !online && !title_menu_open);
            if (net.active())
                if (auto message = net.take_message(); !message.empty()) {
                    std::cout << "online: " << message << '\n';
                    state_message = message;
                    message_until = std::chrono::steady_clock::now() + std::chrono::seconds(4);
                }
            if (paused) {
                accumulator = 0;
                follow.suspend();
            }
            if ((!options.smoke_frames || dev.presenting() || online || ui_script.loaded()) && !paused) {
                while (accumulator >= dw4::engine::kFieldSeconds && steps < 4) { accumulator -= dw4::engine::kFieldSeconds; ++steps; }
                if (steps == 4) accumulator = 0;
            }
            // Online rooms: the session decides (solo-led: this clock; sealed:
            // the sealed ticks at the server's pace; parked or catching up:
            // none).
            if (online) {
                // The AFK mark: everybody hears of a change with this pass
                // (PRESENCE2's away flag; presentation only).
                if (const double now_s = steady_seconds(); idle.away(now_s) != online->session().away()) {
                    const bool away = idle.away(now_s);
                    online->session().set_away(away);
                    if (away) std::printf("online: away (no input for %d s)\n", int(idle.idle_seconds(now_s)));
                    else std::printf("online: back (%s)\n", idle.last() ? dw4::game::idle_input_name(*idle.last()) : "start");
                    std::fflush(stdout);
                }
                // The preceding picture is restored by now, even on a pass
                // with no live steps. Poll itself can replace the whole state.
                check_integrity();
                online->session().set_direct(settings.direct_connection);
                online->pass(steady_seconds());
                // (A join's state or a catch-up's ticks came with this pass: one
                // commit for all of them, docs/ROLLBACK_D1.md.)
                if (online->link().take_engine_moved()) {
                    rollback_display.reset();
                    engine_home.commit();
                }
                integrity.begin(integrity_sample());
                {
                    // Use the ordinary HOME and its stage-change autosave. The
                    // host's departure would also send the whole group home.
                    using Action = dw4::game::PyramidIdle::Action;
                    auto& session = online->session();
                    const auto& info = session.instance();
                    auto* character = online->character();
                    const auto wid = engine.stage_active() && !engine.timed_run().active() ? session.wid() : 0u;
                    const bool known = wid && dw4::game::PyramidIdle::floor_id(engine.stage_name()) &&
                                       info && info->wid == wid && info->host == session.host() &&
                                       session.host() && !info->members.empty();
                    const bool guests = known && session.is_host() &&
                        (info->members.size() > 1 || info->taken > 1 || info->held || info->reserved);
                    const bool ready = known && session.can_leave_now() && !session.leave_pending() &&
                        !online->story_held() && (!character || (character->idle() && !character->blocked())) &&
                        engine.membership_safe();
                    const auto action = pyramid_idle.update(steady_seconds(), wid, engine.stage_name(), ready, guests);
                    const char* notice = nullptr;
                    if (action == Action::warn)
                        notice = "Walk your Digimon within one minute to stay in this dungeon.";
                    if (action == Action::wait_for_guests)
                        notice = "No movement for 15 minutes. Walk your Digimon or return when your guests leave.";
                    if (action == Action::leave && session.leave_instance(true))
                        notice = "Returning to the lobby after 15 minutes without moving your Digimon.";
                    if (notice) toasts.push_back({"Online", notice, std::chrono::steady_clock::now() + std::chrono::seconds(12)});
                }
                {
                    // Round I1b (19.5.7): the arrival prompt's keys, the own pad's and the keyboard's arrows, Enter
                    // and Backspace (read every pass, so a press held when it opens is no answer). JT4: the loading
                    // screen's boss question (A wait, B alone) too, never from the F1 menu's or the chat's presses.
                    std::uint32_t keys = dw4::game::prompt_buttons(live[0].buttons, live[0].stick_directions, live[0].stick.x, live[0].stick.y);
                    const bool boss_question = !online->session().prompt() && online->session().boss_choice();
                    // (The open gesture wheel's keys and buttons are no answer either.)
                    const bool typing = chat_overlay.typing() || field_typing || gesture_wheel.open();
                    // Protocol 58: the follow popup waits while anything of the port's own is in front of the lobby.
                    const bool elsewhere = show_menu || typing || view.pad_latch || title_online.active || title_driver.covering() || online->leave_prompt;
                    online->session().set_follow_popup(settings.follow_popup);
                    online->session().set_follow_blocked(elsewhere);
                    const bool follow_question = online->session().follow_prompt() != nullptr;
                    if ((boss_question || follow_question) && (show_menu || typing || view.pad_latch)) keys = 0;
                    if ((online->session().prompt() || boss_question || follow_question) && !show_menu && !typing && !view.pad_latch)
                        if (const bool* k = SDL_GetKeyboardState(nullptr)) {
                            if (k[SDL_SCANCODE_UP]) keys |= dw4::pad_button::up;
                            if (k[SDL_SCANCODE_DOWN]) keys |= dw4::pad_button::down;
                            if (k[SDL_SCANCODE_LEFT]) keys |= dw4::pad_button::left;
                            if (k[SDL_SCANCODE_RIGHT]) keys |= dw4::pad_button::right;
                            if (k[SDL_SCANCODE_RETURN] || k[SDL_SCANCODE_KP_ENTER]) keys |= dw4::pad_button::a;
                            if (k[SDL_SCANCODE_BACKSPACE]) keys |= dw4::pad_button::b;
                        }
                    online->session().prompt_input(keys, steady_seconds());
                }
                if (online_achievements) online_achievements->pass(steady_seconds());
                steps = online->session().steps_allowed(steps, pass_seconds);
                if (online->session().paces()) accumulator = 0;
                if (options.smoke_frames && steps == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            } else if (options.smoke_frames && ui_script.loaded() && steps == 0) {
                // (A UI test run keeps real time without a vsync of its own.)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            // The title menu's third entry "Online" (Engine::title_online_entry):
            // after a manual save the player can return to the title in the
            // same world. Online reopens its screens, just as F1 Online does.
            // DW4_TITLE_ONLINE=1 also shows the row in an offline picture test.
            static const bool title_online_test = options.smoke_frames && std::getenv("DW4_TITLE_ONLINE") != nullptr;
            // (Looked up here, not above: the online pass may have applied a join's state, which makes the managers
            // anew. A pointer kept over it crashed a joining game now and then; no other is kept over a step, a
            // restore or a replacement either.)
            const auto* title_menu = engine.get<dw4::engine::Title2Manager>();
            engine.set_title_online_entry(title_entry.enabled(title_menu ? title_menu->state() : -1, lobby && !title_driver.active(),
                                                              online != nullptr, net.active() || net.in_lobby(), title_online_test));
            // Only confirmed steps can send messages or publish results. Preserve
            // the ordering of the gestures, session, event log, sound and traces.
            if (online && online->session().rollback_active()) {
                view.rollback_display = &rollback_display;
            } else if (view.rollback_display) {
                rollback_display.reset();
                view.rollback_display = nullptr;
            }
            const auto finish_step = [&](const dw4::game::StepOutputs& out) {
                if (view.rollback_display && out.tick) rollback_display.effects.confirm(engine, *out.tick);
                // The gestures look at every step (a pass runs up to four), before
                // the session's after_step: its presence is this step's. The tick
                // is the one this step executed, the same on every machine of an
                // instance (after_step counts it on). The other machines' messages
                // come before it, this machine's go right after it.
                ++gesture_steps;
                if (online) dw4::game::gesture_news_in(gestures, online->session());
                else if (net.active()) dw4::game::gesture_news_in(gestures, net);
                gestures.after_step(engine,
                                    online         ? std::uint64_t(*out.tick)
                                    : net.active() ? frame_base + engine.frame()
                                                   : engine.frame(),
                                    out.now);
                gesture_test.step(engine, gestures, int(out.frame), std::clamp(own_slot(), 0, 3), out.now, out.tick);
                if (online) dw4::game::gesture_news_out(gestures, online->session());
                else if (net.active()) dw4::game::gesture_news_out(gestures, net);
                else (void)gestures.take_outgoing(); // (alone: nobody to tell)
                if (online) {
                    // This is the confirmed step, never a speculative VR pose,
                    // camera motion or a rollback replay. Read the same left
                    // stick the local character actually used on this tick.
                    if (pyramid_idle.active()) {
                        const int slot = online->session().own_slot();
                        const auto* models = engine.get<dw4::engine::ModelCtrlManager>();
                        const auto* actor = models && slot >= 0 && slot < 4 ? models->player(slot) : nullptr;
                        if (!actor || !actor->node || !actor->generated || actor->hp <= 0 ||
                            actor->frozen || actor->ride || !actor->on_ground || engine.held() ||
                            engine.loading() || engine.replay() || !pad_replay.empty() || online_script.active()) {
                            pyramid_idle.stop_walking();
                        } else {
                            const auto& m = actor->node->matrix;
                            const bool controlled = actor->control_enabled && engine.pad_input_enabled() &&
                                !engine.own_input_held(slot) && !engine.own_window_open(slot) &&
                                !engine.own_scene_running(slot) && !engine.demo().running_for(slot);
                            const bool direction = actor->key_input && engine.player_pad(slot).left_directions.held;
                            pyramid_idle.step(out.now, {engine.frame(), actor->life, m(3, 0), m(3, 2)},
                                              actor->seq_name, controlled, direction);
                        }
                    }
                    online->session().after_step(out.now);
                    online->after_live_step(out.now);
                    // Track every confirmed tick, including a short-lived
                    // deduction in a batch of several steps per display pass.
                    integrity.begin(integrity_sample());
                }
            };
            const auto publish_step = [&](dw4::game::StepOutputs& out, bool travel, const auto& step_run) {
                // DW4_TRACE_ONLINE (test runs of the seamless co-op exits):
                // forks, headings and the exit prompt's state as they happen.
                if (static const bool trace_online = std::getenv("DW4_TRACE_ONLINE") != nullptr; trace_online && !online) {
                    if (const auto split = engine.take_split())
                        std::printf("[%d] online split leavers %x%s, this copy %s; present %x\n", frame + 1, unsigned(split->leavers),
                                    split->in_stage ? " in stage" : "", split->local_leaves ? "leaves" : "stays", unsigned(engine.online().present));
                    if (const auto heading = engine.take_heading())
                        std::printf("[%d] online heading %s point %d leavers %x\n", frame + 1, heading->stage.c_str(), heading->point,
                                    unsigned(heading->leavers));
                    static std::string traced_prompt;
                    const auto& prompt = engine.exit_prompt();
                    char line[160];
                    std::snprintf(line, sizeof line, "active %d owner %d asking %d yes %x stays %x fade %x to %s%s", prompt.active ? 1 : 0, prompt.owner,
                                  prompt.asking, unsigned(prompt.yes), unsigned(prompt.stays), unsigned(prompt.sees_fade), prompt.stage.c_str(),
                                  prompt.boss_destination ? " (boss)" : "");
                    if (line != traced_prompt) {
                        std::printf("[%d] online exit prompt %s\n", frame + 1, line);
                        traced_prompt = line;
                    }
                }
                std::uint8_t form_page = 0;
                if (engine.port_events_enabled()) observe_step(out, form_page);
                if (refresh_options || previous_lan != net.active() || previous_world != bool(online)) {
                    if (auto* text = engine.get<dw4::engine::TextCtlManager>()) {
                        using Key = dw4::engine::game_options::Key;
                        std::vector<std::string> values;
                        values.reserve(std::size_t(Key::count));
                        for (int i = 0; i < int(Key::count); ++i) {
                            if (online && Key(i) == Key::form_sets) values.emplace_back();
                            else values.push_back(dw4::game::game_options_host::value(view, f1, Key(i)));
                        }
                        text->set_option_values(engine, std::move(values));
                        previous_lan = net.active();
                        previous_world = bool(online);
                        refresh_options = false;
                    }
                }
                if (!net.active() && !online) bind_randomizer();
                if (net.active() && (frame_base + engine.frame()) % 60 == 0) net.report_fingerprint(frame_base + engine.frame(), engine.fingerprint());
                // The input since the running stage's load, for save states.
                if (const auto* snapshot = engine.stage_snapshot(); snapshot && dw4::game::stage_mark(engine) != log_serial) {
                    log_serial = dw4::game::stage_mark(engine);
                    if (snapshot_dump) {
                        char name[64];
                        std::snprintf(name, sizeof name, "%03llu_%s", static_cast<unsigned long long>(snapshot->serial), snapshot->stage.c_str());
                        for (const auto form : {dw4::engine::SnapshotForm::raw, dw4::engine::SnapshotForm::canonical}) {
                            const auto bytes = engine.snapshot_bytes(form);
                            const auto file = std::filesystem::path(snapshot_dump) /
                                              (std::string(name) + (form == dw4::engine::SnapshotForm::raw ? ".raw" : ".canon"));
                            std::ofstream out(file, std::ios::binary | std::ios::trunc);
                            out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
                        }
                    }
                    input_log.clear();
                    run_log.changes.clear();
                    gear_log.clear();
                    load_step_drawn = false;
                    out.loaded = true;
                } else if (!online) {
                    // Local save states are disabled throughout a world session. Leaving it
                    // starts a fresh title, so a replay tape of its inputs is never consumed.
                    if (snapshot && !net.active())
                        run_log.observe(input_log.size(), snapshot->cheats.randomizer, step_run);
                    input_log.push_back({out.pads, false, false, travel});
                    input_log.back().form_page = form_page;
                }
                last_step_loaded = out.loaded;
                mix_audio(step_samples(frame_base + engine.frame()));
                // Test tool: DW4_AUDIO_TOPUP=FRAME:SAMPLES[,FRAME:SAMPLES...]
                // renders SAMPLES more after the step of FRAME, as the queue
                // top-up of interactive play does (smoke tests with a dump).
                static const auto topups = [] {
                    std::vector<std::pair<std::uint64_t, int>> list;
                    if (const char* spec = std::getenv("DW4_AUDIO_TOPUP"))
                        for (std::istringstream items(spec); items.good();) {
                            std::string item;
                            std::getline(items, item, ',');
                            unsigned long long at = 0;
                            int samples = 0;
                            if (std::sscanf(item.c_str(), "%llu:%d", &at, &samples) == 2 && samples > 0) list.emplace_back(at, samples);
                        }
                    return list;
                }();
                for (const auto& [at, samples] : topups)
                    if (options.smoke_frames && at == frame_base + engine.frame()) mix_audio(samples);
                ++frame;
                // DW4_TEST_CRASH=FRAME[:abort|:call] (test runs): the crash report's check.
                if (options.smoke_frames) dw4::game::test_crash_at(int(frame));
                if (state_test) {
                    if (state_pass == 1) {
                        if (frame == state_test) state_test_save = true;
                        if (frame > state_test) state_fingerprints.push_back(engine.fingerprint());
                    } else if (state_mismatch < 0) {
                        const auto at = std::size_t(frame - state_test - 1);
                        if (at < state_fingerprints.size() && state_fingerprints[at] != engine.fingerprint()) state_mismatch = frame;
                    }
                }
                if (trace_fingerprint > 0 && frame % trace_fingerprint == 0) {
                    // Show the rules the running engine actually latched, alongside
                    // the private choices used to build this machine's input.
                    std::printf("[%d] active rules=%u aim=%d area=%d form_sets=%d easy=%d heal=%d\n", frame,
                                unsigned(engine.play_rules()), int(engine.aim_help(0)),
                                int(own_play_choice(&dw4::game::PlayOptions::area_at_once, "DW4_AREA_QUESTION")),
                                int(gear_enabled()), int(own_play_choice(&dw4::game::PlayOptions::easy_specials, "DW4_EASY_SPECIALS")),
                                int(own_play_choice(&dw4::game::PlayOptions::heal_technique, "DW4_HEAL_TECHNIQUE")));
                    // With the system generator's state (not in the netplay
                    // fingerprint): a draw more or less shows up here first.
                    // The generator's text through FNV-1a 64 (the value MSVC's
                    // std::hash<std::string> gives on x64; libc++'s std::hash
                    // differs, and the line must be the same on every platform).
                    std::ostringstream random;
                    random << dw4::engine::fight::generator();
                    std::uint64_t random_hash = 0xcbf29ce484222325ull;
                    for (const unsigned char c : random.str()) random_hash = (random_hash ^ c) * 0x100000001b3ull;
                    std::printf("[%d] fingerprint %016llx random %016llx\n", frame, static_cast<unsigned long long>(engine.fingerprint()),
                                static_cast<unsigned long long>(random_hash));
                    // DW4_TRACE_FINGERPRINT_PARTS=FROM-TO: the fingerprint's
                    // parts in those frames (each generated model's hp,
                    // sequence, position and rotation bits, the players'
                    // values), to
                    // find what two platforms or builds compute differently.
                    static const auto parts = [] {
                        std::pair<int, int> range{1, 0};
                        if (const char* text = std::getenv("DW4_TRACE_FINGERPRINT_PARTS"))
                            if (std::sscanf(text, "%d-%d", &range.first, &range.second) != 2) range = {1, 0};
                        return range;
                    }();
                    if (frame >= parts.first && frame <= parts.second) {
                        if (const auto* sys = engine.get<dw4::engine::GameSystem>())
                            for (std::size_t p = 0; p < sys->players.size(); ++p) {
                                const auto& player = sys->players[p];
                                std::printf("[%d] part player%zu joined %d hp %d mp %d bits %d level %d exp %d\n", frame, p, int(player.joined),
                                            int(player.hp), int(player.mp), int(player.bits), int(player.stats.level), int(player.stats.exp));
                            }
                        if (const auto* models = engine.get<dw4::engine::ModelCtrlManager>())
                            for (const auto& ram : models->rams()) {
                                if (!ram->generated) continue;
                                std::printf("[%d] part %s#%d hp %d seq %s", frame, ram->info_name.c_str(), int(ram->index), int(ram->hp),
                                            ram->seq_name.c_str());
                                if (ram->node)
                                    for (int r = 3; r >= 0; --r) // (the position first, then the rotation rows the net fingerprint takes)
                                        for (int i = 0; i < 3; ++i) std::printf(" %08x", std::bit_cast<std::uint32_t>(ram->node->matrix(r, i)));
                                std::printf("\n");
                            }
                    }
                    // DW4_TRACE_NET=1: the net fingerprint (the generator, the models'
                    // turns, the sound's random value, ...) and the running stage's
                    // canonical snapshot as well.
                    if (static const bool trace_net = std::getenv("DW4_TRACE_NET") != nullptr; trace_net)
                        std::printf("[%d] net %016llx canon %016llx\n", frame, static_cast<unsigned long long>(engine.net_fingerprint()),
                                    static_cast<unsigned long long>(
                                        dw4::engine::online_hash(engine.snapshot_bytes(dw4::engine::SnapshotForm::canonical))));
                }
                // DW4_TRACE_CAMERAS=N (test runs, seamless co-op): every N
                // frames the per-slot camera state (the box hash the net
                // fingerprint takes), the online rules and the pictures' slot.
                if (static const int every = std::getenv("DW4_TRACE_CAMERAS") ? std::atoi(std::getenv("DW4_TRACE_CAMERAS")) : 0;
                    every > 0 && frame % every == 0)
                    if (auto* cameras = engine.get<dw4::engine::CameraManager>()) {
                        // (and the picture camera's view and projection, bit for bit)
                        dw4::engine::FrameCamera picture;
                        cameras->frame_camera(engine, picture, engine.picture_slot());
                        std::uint64_t view_hash = 0xcbf29ce484222325ull;
                        for (float v : picture.view.m) view_hash = (view_hash ^ std::bit_cast<std::uint32_t>(v)) * 0x100000001b3ull;
                        for (float v : picture.projection.m) view_hash = (view_hash ^ std::bit_cast<std::uint32_t>(v)) * 0x100000001b3ull;
                        std::printf("[%d] cameras %016llx mask %x present %x leash %s picture %d view %016llx\n", frame,
                                    static_cast<unsigned long long>(cameras->player_box_hash()), unsigned(engine.player_cameras()),
                                    unsigned(engine.online().present), engine.online().leash_off ? "off" : "on", engine.picture_slot(),
                                    static_cast<unsigned long long>(view_hash));
                    }
                // DW4_TRACE_PLAYERS=N (development) prints every player's position every N frames.
                if (static const int every = std::getenv("DW4_TRACE_PLAYERS") ? std::atoi(std::getenv("DW4_TRACE_PLAYERS")) : 0;
                    every > 0 && frame % every == 0)
                    if (auto* models = engine.get<dw4::engine::ModelCtrlManager>()) {
                        std::printf("[%d] players", frame);
                        for (int slot = 0; slot < 4; ++slot)
                            if (const auto* p = models->player(slot); p && p->node)
                                std::printf(" %d:(%.0f,%.0f,%.0f)%s", slot + 1, p->node->matrix(3, 0), p->node->matrix(3, 1),
                                            p->node->matrix(3, 2), p->control_enabled ? "" : "*");
                        // The players' limit circle: L on, l off, - none in this stage.
                        if (auto* hitland = engine.get<dw4::engine::HitLandManager>()) {
                            const auto circle = hitland->child_hit("limit_Circle");
                            std::printf(" %s", !circle ? "-" : *circle ? "L" : "l");
                        }
                        // Cumulative traversal ns / passes (render, traverse, union, picture).
                        std::printf(" | t");
                        for (int i = 0; i < 4; ++i)
                            std::printf(" %llu/%llu", (unsigned long long)engine.picture_cache().traversal_ns[std::size_t(i)],
                                        (unsigned long long)engine.picture_cache().traversal_count[std::size_t(i)]);
                        std::printf("\n");
                    }
                // DW4_TRACE_PLAYER=N prints player 1's sequence and position every N frames.
                if (trace_player > 0 && frame % trace_player == 0)
                    if (auto* models = engine.get<dw4::engine::ModelCtrlManager>())
                        if (const auto* p = models->player(0); p && p->node) {
                            std::printf("[%d] player0 %s hp=%d (%.2f, %.2f, %.2f)\n", frame, p->seq_name.c_str(), p->hp,
                                        p->node->matrix(3, 0), p->node->matrix(3, 1), p->node->matrix(3, 2));
                            for (const auto& e : models->rams())
                                if (e->generated && (e->category == "ENEMY" || e->category == "ITEM") && e->node)
                                    std::printf("      %s#%d %s hp=%d (%.1f, %.1f, %.1f)\n", e->info_name.c_str(), e->index,
                                                e->seq_name.c_str(), e->hp, e->node->matrix(3, 0), e->node->matrix(3, 1),
                                                e->node->matrix(3, 2));
                        }
                if (engine.reboot_due()) reboot_console();
            };
            auto local_view = settings.camera;
            bool camera_focus = options.smoke_frames || !view.unfocused;
#ifdef DW4_STEAMVR
            // The same local profile can also be started on a flat screen.
            if (view.steamvr) {
                local_view.view = dw4::game::CameraView::follow;
                camera_focus = true; // OpenVR gates input on compositor focus.
            }
#endif
            const auto local_camera = [&] {
                const bool split = local_view.split_screen && !net.active() && !online;
                return (split || local_view.view != dw4::game::CameraView::original) && !free_camera && !view.picture.view.debug_camera &&
                       !net.in_lobby() && !title_online.active && !title_driver.covering();
            };
            // Online: a step runs once every player's input for it is here.
            const auto prepare_local = [&](auto& local, bool one_pad, bool driven, auto& answers) {
                const bool advance = !online || !online->session().rollback_active() || online->session().rollback_pad_due();
                float look_yaw = 0.f, snap = 0.f;
#ifdef DW4_STEAMVR
                bool directed = false;
                if (view.steamvr && !driven && pad_replay.empty()) {
                    const auto player = dw4::game::gesture_standing(engine, own_slot());
                    const bool gameplay = player.present && player.alive && player.control && !player.panel &&
                                          !engine.main_lobby() && !engine.held() && !gesture_wheel.open() &&
                                          !dw4::game::game_window_open(engine, own_slot());
                    const auto motion = local[0].left;
                    snap = view.steamvr->sample(local[0], gameplay, advance);
                    look_yaw = view.steamvr->heading();
                    directed = advance && view.steamvr->immersive() && player.present && player.alive &&
                               !player.panel && !engine.main_lobby() && !engine.held() &&
                               !view.steamvr->device().open() && !dw4::game::game_window_open(engine, own_slot());
                    if (directed) local[0].left = motion;
                }
#endif
                // Every machine submits its own normal, stage-relative pad.
                // A sealed pad, prediction, bot or replay never turns twice.
                if (local_camera()) {
                    if (driven || !pad_replay.empty() || show_menu || field_typing || chat_overlay.typing() || gesture_wheel.open() ||
                        view.pad_latch || !camera_focus ||
                        (online && (online->leave_prompt || online->session().prompt() || online->session().holding_press() ||
                                    online->session().boss_choice() || online->session().follow_prompt())))
                        follow.suspend();
                    else {
#ifdef DW4_STEAMVR
                        // Vertical look comes from the headset. Raising the orbit arm
                        // with a stick would move the avatar out of the field of view.
                        if (view.steamvr && follow.active()) local[0].right.y = 0;
#endif
                        follow.sample(engine, local_view, own_slot(), one_pad, local, advance, look_yaw, snap);
#ifdef DW4_STEAMVR
                        if (directed) follow.strike_direction(local[0], view.steamvr->attack_heading(), view.steamvr->attack_pitch());
#endif
                    }
                }
                // Sample after the follow camera so that the wheel cannot
                // turn the view. This is the machine's own pad before send,
                // never a remote pad, a rollback replay or a panel mutation.
                if (!driven && pad_replay.empty()) {
                    if (game_mouse.browsing()) mouse_panel();
                    game_mouse.sample(local[0], advance);
                }
                // Track arrival and the current question even in Ask mode.
                // Enabling Go must not confirm a question already on screen.
                const bool go = !driven && own_play_choice(&dw4::game::PlayOptions::area_at_once, "DW4_AREA_QUESTION");
                for (std::size_t i = 0; i < (one_pad ? 1u : 4u); ++i)
                    if (local[i].connected) local[i].buttons |= answers.step(engine, one_pad ? own_slot() : int(i), go);
                // Run the helpers once on local input. LAN and online only
                // see the resulting presses. Idle detection uses live devices.
                const bool modern = (engine.play_rules() & dw4::engine::play_rule::kFightRules) != 0;
                const bool easy = modern && own_play_choice(&dw4::game::PlayOptions::easy_specials, "DW4_EASY_SPECIALS");
                const bool technique = modern && own_play_choice(&dw4::game::PlayOptions::heal_technique, "DW4_HEAL_TECHNIQUE");
                const int delay = online ? online->session().delay() : net.active() ? net.start().delay : 0;
                for (std::size_t i = 0; i < (one_pad ? 1u : 4u); ++i) {
                    auto& sample = local[i];
                    const bool rapid = (sample.buttons & dw4::game::kRapidHeld) != 0;
                    sample.buttons &= ~dw4::game::kRapidHeld;
                    if (!modern) {
                        sample.buttons &= ~(dw4::pad_button::buffs | dw4::pad_button::heal_technique);
                        combat_pads[i] = {};
                        continue;
                    }
                    if (technique && (sample.buttons & dw4::pad_button::y)) {
                        sample.buttons |= dw4::pad_button::heal_technique;
                    }
                    combat_pads[i].step(sample, engine, one_pad ? own_slot() : int(i), rapid, easy, delay, advance);
                }
                const bool aim_help = own_play_choice(&dw4::game::PlayOptions::aim_help, "DW4_AIM_HELP");
                return aim_help;
            };
            bool sampled = false;
            double rollback_work = 0;
            bool traversed = false;
            std::uint64_t net_frame = 0;
            for (int i = 0; i < steps; ++i) {
                // (An online room's barrier, a missing sealed tick or a restore ends the pass.)
                if (online && !online->session().step_ready()) break;
                // (A test run's LAN session ends at its last frame exactly: the
                // machines compare their final fingerprints there.)
                if (net.active() && options.smoke_frames && frame >= options.smoke_frames) break;
                if (net.active()) {
                    net_frame = frame_base + engine.frame() + 1;
                    net.poll();
                    if (options.smoke_frames) {
                        const auto wait_until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
                        while (!net.ready(net_frame) && std::chrono::steady_clock::now() < wait_until) {
                            std::this_thread::sleep_for(std::chrono::milliseconds(1));
                            net.poll();
                        }
                    }
                    if (!net.ready(net_frame)) {
                        if (options.smoke_frames) throw std::runtime_error("online: inputs stopped arriving");
                        accumulator = std::min(accumulator, 4.0 * dw4::engine::kFieldSeconds);
                        break;
                    }
                }
                // As on the original (one picture per 60 Hz step), the scene
                // is traversed once after every step: catching up several
                // steps traverses the skipped pictures without drawing them
                // (loading screens and route animations run on that clock).
                // A field the running update covers draws nothing new.
                if (i > 0 && !engine.held()) {
                    if (!traversed) engine.traverse_scene();
                    items_current = false;
                    if (last_step_loaded) load_step_drawn = true;
                    else if (!input_log.empty()) input_log.back().drawn = true;
                }
                for (const auto& send : scripted.sends) {
                    if (send.frame != frame) continue;
                    DW4_ENGINE_WRITE(engine); // (the packet and the messenger's row are the engine's)
                    dw4::engine::Packet packet;
                    if (!send.argument.empty()) dw4::engine::parse_packet_arguments(send.argument, packet);
                    // An input-script SEND has no counterpart in the original.
                    const dw4::engine::Messenger::PortOnly script_send(engine.messenger());
                    engine.messenger().send(engine, send.category, std::nullopt, send.row, send.command, packet);
                }
                // Player 1: the live devices, the script's presses and the
                // bots. stick_x / stick_y are the main stick in host units
                // (a live analog stick or movement keys, else a bot's
                // steering); the bots steer only while it is centred.
                const std::uint32_t script_buttons = scripted.held(frame);
                std::uint32_t input = live[0].buttons | script_buttons | fed_press.take();
                float stick_x = live[0].stick.x, stick_y = live[0].stick.y;
                if (stick_x == 0 && stick_y == 0) {
                    const auto keys = live[0].stick_directions;
                    if (keys & dw4::pad_direction::negative_x) stick_x = -1;
                    if (keys & dw4::pad_direction::positive_x) stick_x = 1;
                    if (keys & dw4::pad_direction::positive_y) stick_y = 1;
                    if (keys & dw4::pad_direction::negative_y) stick_y = -1;
                }
                const std::uint32_t before_bots = input;
                if (online_script.active() && stick_x == 0 && stick_y == 0) {
                    // The online test driver plays this member's slot with its
                    // own camera (online_script.hpp).
                    dw4::game::OnlineScriptFacts facts;
                    facts.frame = frame;
                    if (online) {
                        facts.own_slot = online->session().own_slot();
                        facts.present = online->session().present();
                        facts.mode = dw4::game::online::mode_name(online->session().mode());
                        facts.tick = online->session().tick();
                        if (const auto& story = online->session().confirmed_story()) facts.room_story = &*story;
                        if (const auto& info = online->session().instance(); info && online->session().in_instance())
                            facts.members = int(info->members.size());
                        // (Round I1b: the go-along view.)
                        go_facts(facts, online->session(), steady_seconds());
                    }
                    facts.ghosts = ghosts.shown();
                    facts.figures = ghosts.staying();
                    const auto out = online_script.update(engine, facts);
                    // (depart, shop, setflag: a host write, at the confirmed state this step starts from.)
                    if (out.write) out.write(engine);
                    if (!out.shot.empty() && !options.screenshot.empty()) ui_shot = out.shot;
                    if (online && (out.type_open || !out.type_text.empty() || out.type_enter)) {
                        // type LINE (CH4): the events a key press makes, through the
                        // chat box's own event path (the opening key's own character
                        // follows it, as SDL sends it; the box swallows it).
                        SDL_Event key{};
                        key.type = SDL_EVENT_KEY_DOWN;
                        key.key.down = true;
                        key.key.windowID = view.window ? SDL_GetWindowID(view.window) : 0;
                        auto& session = online->session();
                        if (out.type_open) {
                            key.key.scancode = settings.chat_key;
                            key.key.key = SDL_GetKeyFromScancode(settings.chat_key, SDL_KMOD_NONE, false);
                            const bool opened = chat_overlay.event(key, &session, chat_available(), settings, steady_seconds(), view.window);
                            SDL_Event own{};
                            own.type = SDL_EVENT_TEXT_INPUT;
                            own.text.text = "t";
                            if (opened) chat_overlay.event(own, &session, chat_available(), settings, steady_seconds(), view.window);
                            std::printf("online-script: the chat line %s (frame %d)\n", chat_overlay.typing() ? "is open" : "did not open", frame);
                            std::fflush(stdout);
                        }
                        if (!out.type_text.empty()) {
                            SDL_Event text{};
                            text.type = SDL_EVENT_TEXT_INPUT;
                            text.text.text = out.type_text.c_str();
                            chat_overlay.event(text, &session, chat_available(), settings, steady_seconds(), view.window);
                        }
                        if (out.type_enter) {
                            key.key.scancode = SDL_SCANCODE_RETURN;
                            key.key.key = SDLK_RETURN;
                            chat_overlay.event(key, &session, chat_available(), settings, steady_seconds(), view.window);
                            std::printf("online-script: Enter, the chat line %s (frame %d)\n", chat_overlay.typing() ? "stays open" : "closed", frame);
                            std::fflush(stdout);
                        }
                    }
                    if (out.op.rfind("chat ", 0) == 0 && online) {
                        // chat LINE (0.2.6's integration): the typed line through the session's Enter.
                        const auto action = online->session().chat_submit(std::string_view(out.op).substr(5), steady_seconds());
                        static constexpr const char* kAction[] = {"nothing", "sent", "channel", "local", "gesture"};
                        std::printf("online-script: chat %s (frame %d)\n", kAction[std::min<std::size_t>(std::size_t(action), 4)], frame);
                        std::fflush(stdout);
                    } else if (out.op.rfind("party ", 0) == 0 && online) {
                        // party OP [NAME] (release 0.2.6): the small party's calls through the session.
                        std::istringstream words(out.op.substr(6));
                        std::string verb, name;
                        words >> verb >> name;
                        auto& session = online->session();
                        const double now_s = steady_seconds();
                        const bool sent = verb == "invite"    ? session.party_invite_name(name, now_s)
                                          : verb == "card"    ? session.party_invite_member(session.member_by_name(name), now_s)
                                          : verb == "accept"  ? session.party_answer(true, now_s)
                                          : verb == "decline" ? session.party_answer(false, now_s)
                                          : verb == "leave"   ? session.party_leave()
                                          : verb == "promote" ? session.party_promote(session.member_by_name(name))
                                          : verb == "remove"  ? session.party_remove(session.member_by_name(name))
                                          : verb == "follow"  ? session.follow_click(true, now_s)
                                          : verb == "stay"    ? session.follow_click(false, now_s)
                                          : verb == "join"    ? (name.empty() ? session.follow_join_leader() : session.follow_join(session.member_by_name(name)))
                                          : verb == "cancelfollow" ? session.follow_cancel()
                                                              : false;
                        std::printf("online-script: party %s %s %s (frame %d)\n", verb.c_str(), name.c_str(), sent ? "sent" : "refused", frame);
                        std::fflush(stdout);
                    } else if (out.op.rfind("f1 ", 0) == 0) {
                        // f1 ROW CHOICE (FA2): F1's Loading row or preset, as a player's click, what it did to the running engine and
                        // the choice the preset row shows then (this player's own, whatever randomizer the host plays: FA3).
                        const auto rules = [&] {
                            const auto& c = engine.cheats();
                            char text[160];
                            std::snprintf(text, sizeof text, "fast %d, randomizer %u/%d/%d/%u, rates %d/%d/%d", c.fast_loading ? 1 : 0, c.randomizer.seed,
                                          c.randomizer.enemies(), c.randomizer.zones(), c.randomizer.drops() ? c.randomizer.seed : 0u, c.exp_rate, c.damage_dealt, c.damage_taken);
                            return std::string(text);
                        };
                        const auto before = rules();
                        if (out.op.rfind("f1 loading ", 0) == 0) f1.set_loading(out.op == "f1 loading fast");
                        else f1.apply_preset(out.op == "f1 preset modernized");
                        const auto after = rules();
                        std::printf("online-script: %s: the running engine %s (%s%s%s), the preset row shows %s (frame %d)\n", out.op.c_str(),
                                    before == after ? "keeps its rules" : "CHANGED", before.c_str(), before == after ? "" : " -> ",
                                    before == after ? "" : after.c_str(), dw4::game::menu::kPresetNames[f1.preset_index()], frame);
                        std::fflush(stdout);
                    } else if (!out.op.empty() && online) {
                        // remove NAME / report NAME REASON (round I1b): the player card's buttons through the session.
                        std::istringstream words(out.op);
                        std::string verb, name, why;
                        words >> verb >> name >> why;
                        auto& session = online->session();
                        const auto member = session.member_by_name(name);
                        static constexpr std::pair<const char*, dw4::game::online::wire::ReportReason> kWhy[] = {
                            {"griefing", dw4::game::online::wire::ReportReason::griefing}, {"cheating", dw4::game::online::wire::ReportReason::cheating},
                            {"name", dw4::game::online::wire::ReportReason::name}, {"other", dw4::game::online::wire::ReportReason::other},
                            {"chat", dw4::game::online::wire::ReportReason::chat}}; // (0.2.6: the card's "Offensive chat")
                        auto reason = dw4::game::online::wire::ReportReason::other;
                        for (const auto& [text, r] : kWhy)
                            if (why == text) reason = r;
                        const bool sent = verb == "remove" ? session.remove_member(member) : session.report(member, reason);
                        std::printf("online-script: %s %s member %u %s (frame %d)\n", verb.c_str(), name.c_str(), member, sent ? "sent" : "refused", frame);
                        std::fflush(stdout);
                    }
                    if (online && (out.go_along || out.go_cancel || out.go_close)) {
                        auto& session = online->session();
                        if (out.go_along && session.go_along(out.go_along)) std::cout << "online: go along (offer " << out.go_along << ") at frame " << frame << '\n';
                        if (out.go_cancel && session.cancel_go_along()) std::cout << "online: go along cancelled at frame " << frame << '\n';
                        if (out.go_close) session.close_go_notices(out.go_close);
                    }
                    if (online && out.go_along_raw && online->session().go_along_raw(out.go_along_raw))
                        std::cout << "online: go along (closed offer " << out.go_along_raw << ") at frame " << frame << '\n';
                    if (online && out.test_hook &&
                        !online->session().test_hook_request(dw4::game::online::wire::TestHook(out.test_hook), out.test_value))
                        std::cout << "online: the test hook could not be asked at frame " << frame << " (not sealed)\n";
                    if (online && out.go_back && online->session().go_back_to_lobby())
                        std::cout << "online: back to the lobby from a held go along at frame " << frame << '\n';
                    // The run ends once the script is done.
                    if (online_script.finished()) running = false;
                    input |= out.buttons;
                    if (out.push & dw4::pad_direction::negative_x) stick_x = -1;
                    if (out.push & dw4::pad_direction::positive_x) stick_x = 1;
                    if (out.push & dw4::pad_direction::positive_y) stick_y = 1;
                    if (out.push & dw4::pad_direction::negative_y) stick_y = -1;
                    auto* models = engine.get<dw4::engine::ModelCtrlManager>();
                    auto* cameras = engine.get<dw4::engine::CameraManager>();
                    const auto* p = models ? models->player(facts.own_slot) : nullptr;
                    if (out.walk && p && p->node && cameras) {
                        const float dx = out.x - p->node->matrix(3, 0), dz = out.z - p->node->matrix(3, 2);
                        if (dx * dx + dz * dz > out.reach) {
                            dw4::engine::FrameCamera camera;
                            cameras->frame_camera(engine, camera, facts.own_slot);
                            dw4::engine::Mat4 inverse;
                            if (dw4::engine::invert(camera.view, inverse)) {
                                // (The stick is the simulation's input: dw4::sim.)
                                const float relative = dw4::sim::atan2(dx, dz) - dw4::sim::atan2(inverse(2, 0), inverse(2, 2));
                                stick_x = dw4::sim::sin(relative);
                                stick_y = -dw4::sim::cos(relative);
                            }
                        }
                    }
                } else if (const auto* g = scripted.active_goto(frame); g && g->seek && g->target == "campaign" && stick_x == 0 && stick_y == 0) {
                    // SEEK campaign: the story from a new game (src/game/campaign.cpp).
                    static dw4::game::CampaignBot campaign;
                    auto* models = engine.get<dw4::engine::ModelCtrlManager>();
                    auto* cameras = engine.get<dw4::engine::CameraManager>();
                    const auto* p = models ? models->player(0) : nullptr;
                    const auto out = campaign.update(engine, p, frame);
                    // A segment run that has saved its checkpoint ends here
                    // (DW4_CAMPAIGN_STOP).
                    if (campaign.finished()) running = false;
                    input |= out.buttons;
                    if (out.walk && p && p->node && cameras) {
                        const float dx = out.x - p->node->matrix(3, 0), dz = out.z - p->node->matrix(3, 2);
                        if (dx * dx + dz * dz > out.reach) {
                            dw4::engine::FrameCamera camera;
                            cameras->frame_camera(engine, camera, 0); // the bot's player's own camera (per-slot cameras)
                            dw4::engine::Mat4 inverse;
                            if (dw4::engine::invert(camera.view, inverse)) {
                                // (The stick is the simulation's input: dw4::sim.)
                                const float relative = dw4::sim::atan2(dx, dz) - dw4::sim::atan2(inverse(2, 0), inverse(2, 2));
                                stick_x = dw4::sim::sin(relative);
                                stick_y = -dw4::sim::cos(relative);
                            }
                        }
                    }
                } else if (const auto* g = scripted.active_goto(frame); g && stick_x == 0 && stick_y == 0) {
                    auto* models = engine.get<dw4::engine::ModelCtrlManager>();
                    auto* cameras = engine.get<dw4::engine::CameraManager>();
                    if (const auto* p = models ? models->player(0) : nullptr; p && p->node && cameras) {
                        float tx = g->x, tz = g->z, reach = 4.0f;
                        // SEEK mat:<name> walks onto a floor mat (stage exits) and
                        // confirms its prompt.
                        if (g->seek && g->target.rfind("explore:", 0) == 0) {
                            // SEEK explore:<mat> plays through the stage towards a mat.
                            static dw4::game::ExploreBot explorer;
                            // A ride's targets on the way to the goal come first
                            // (the stag0103 boat, the stag0203 train: campaign.cpp
                            // kRideTargets).
                            std::string stage = engine.stage_name();
                            std::transform(stage.begin(), stage.end(), stage.begin(), [](unsigned char c) { return char(std::tolower(c)); });
                            dw4::game::CampaignBot::Output ride;
                            if (p->control_enabled && p->seq_name.rfind("SQ_DEMO", 0) != 0 &&
                                dw4::game::ride_targets_step(engine, *p, stage, g->target.substr(8), frame, ride)) {
                                input |= ride.buttons;
                                if (ride.walk) {
                                    tx = ride.x;
                                    tz = ride.z;
                                    reach = ride.reach;
                                } else {
                                    tx = p->node->matrix(3, 0);
                                    tz = p->node->matrix(3, 2);
                                }
                            } else {
                                const auto decision = explorer.update(engine, *p, g->target.substr(8), frame);
                                tx = decision.x;
                                tz = decision.z;
                                reach = decision.reach;
                                if (decision.attack) {
                                    if (decision.jump_attack) {
                                        if (frame % 40 < 3) input |= dw4::pad_button::x;
                                        else if (frame % 40 >= 10 && frame % 40 < 13) input |= dw4::pad_button::a;
                                    } else if (frame % (decision.fast_attack ? 10 : 20) < 3) {
                                        input |= dw4::pad_button::a;
                                    }
                                }
                                if ((decision.confirm && frame % 30 < 3) || (decision.pick_up && frame % 20 < 3) || decision.press_a)
                                    input |= dw4::pad_button::a;
                                if (decision.press_b) input |= dw4::pad_button::b;
                                if (decision.jump) input |= dw4::pad_button::x;
                                if (decision.press_r) input |= dw4::pad_button::r;
                            }
                        } else if (g->seek && g->target.rfind("mat:", 0) == 0) {
                            if (auto* mats = engine.get<dw4::engine::MatCtrlManager>())
                                if (const auto centre = mats->mat_centre(g->target.substr(4))) {
                                    tx = centre->x;
                                    tz = centre->z;
                                }
                            // A only on the mat (the stage change prompt); elsewhere
                            // it would attack instead of walking.
                            const float mx = tx - p->node->matrix(3, 0), mz = tz - p->node->matrix(3, 2);
                            if (mx * mx + mz * mz < 400.0f && frame % 30 < 3) input |= dw4::pad_button::a;
                        } else if (g->seek) {
                            // Named targets, then pickups, then the nearest live enemy.
                            float best = 1e12f, target_y = 0.0f;
                            const auto hash = g->target.find('#');
                            const std::string prefix = g->target.substr(0, hash);
                            const int index = hash == std::string::npos ? -1 : std::atoi(g->target.c_str() + hash + 1);
                            for (int pass = g->target.empty() ? 0 : -1; pass < 2 && best == 1e12f; ++pass)
                                for (const auto& e : models->rams()) {
                                    if (!e->generated || !e->node) continue;
                                    if (pass < 0 ? (e->info_name.rfind(prefix, 0) != 0 || (index >= 0 && e->index != index) || e->hp <= 0)
                                        : pass == 0 ? (e->category != "ITEM" || e->item_table < 0)
                                                    : (e->category != "ENEMY" || e->hp <= 0))
                                        continue;
                                    const float ex = e->node->matrix(3, 0) - p->node->matrix(3, 0);
                                    const float ez = e->node->matrix(3, 2) - p->node->matrix(3, 2);
                                    if (ex * ex + ez * ez < best) {
                                        best = ex * ex + ez * ez;
                                        tx = e->node->matrix(3, 0);
                                        tz = e->node->matrix(3, 2);
                                        target_y = e->node->matrix(3, 1);
                                        reach = pass < 0 ? 64.0f : pass == 0 ? 9.0f : 400.0f;
                                    }
                                }
                            // A large boss body keeps the player beyond the reach:
                            // attack anyway once the walk stalls nearby.
                            static float last_x = 0, last_z = 0;
                            static int stalled = 0;
                            const float mx = p->node->matrix(3, 0) - last_x, mz = p->node->matrix(3, 2) - last_z;
                            stalled = mx * mx + mz * mz < 0.01f ? stalled + 1 : 0;
                            last_x = p->node->matrix(3, 0);
                            last_z = p->node->matrix(3, 2);
                            if (best == 1e12f) { tx = p->node->matrix(3, 0); tz = p->node->matrix(3, 2); }
                            else if (best <= reach || (best <= 6400.0f && stalled > 20)) {
                                // A target floating above the player is attacked from jumps.
                                if (target_y > p->node->matrix(3, 1) + 8.0f) {
                                    if (frame % 40 < 3) input |= dw4::pad_button::x;
                                    else if (frame % 40 >= 10 && frame % 40 < 13) input |= dw4::pad_button::a;
                                } else if (frame % 20 < 3) {
                                    input |= dw4::pad_button::a;
                                }
                            }
                        }
                        // SEEK mat:<name> and SEEK <model>#N walk a route around walls
                        // (DW4_SEEK_DIRECT=1: a straight line).
                        if (g->seek && (g->target.rfind("mat:", 0) == 0 || g->target.find('#') != std::string::npos) &&
                            !std::getenv("DW4_SEEK_DIRECT")) {
                            static std::vector<dw4::engine::Vec3f> route;
                            static std::size_t route_next = 0;
                            static dw4::engine::Vec3f route_goal{1e9f, 0, 1e9f};
                            static int route_frame = -1000;
                            const dw4::engine::Vec3f me{p->node->matrix(3, 0), p->node->matrix(3, 1), p->node->matrix(3, 2)};
                            const dw4::engine::Vec3f goal{tx, me.y, tz};
                            auto flat = [](const dw4::engine::Vec3f& a, const dw4::engine::Vec3f& b) {
                                return dw4::sim::hypot(a.x - b.x, a.z - b.z);
                            };
                            // Routes lead to mats; enemies and pickups are walked at
                            // directly (a boss body is not a place to route to).
                            const float route_from = 20.0f;
                            if (auto* hitland = engine.get<dw4::engine::HitLandManager>();
                                hitland && flat(goal, me) > route_from &&
                                (flat(goal, route_goal) > 15.0f || frame - route_frame > 180 || route_next >= route.size())) {
                                const dw4::game::WithoutLimitCircle without_limit(*hitland);
                                route = dw4::game::find_walk_path(hitland->world(), me, goal, hitland->delivery_flags(p->info_name, p->index));
                                if (std::getenv("DW4_TRACE_ROUTE"))
                                    std::printf("[%d] route (%.0f,%.0f,%.0f) -> (%.0f,%.0f): %zu points%s\n", frame, me.x, me.y, me.z, goal.x,
                                                goal.z, route.size(),
                                                route.empty() ? "" : (" ending (" + std::to_string(int(route.back().x)) + "," +
                                                                      std::to_string(int(route.back().z)) + ")").c_str());
                                if (std::getenv("DW4_TRACE_ROUTE") && !route.empty())
                                    for (const auto& m : models->rams())
                                        if (m->generated && m->node && dw4::sim::hypot(m->node->matrix(3, 0) - route.back().x,
                                                                                  m->node->matrix(3, 2) - route.back().z) < 60.0f)
                                            std::printf("      near the end: %s#%d %s %s (%.0f,%.0f,%.0f)\n", m->info_name.c_str(), m->index,
                                                        m->category.c_str(), m->seq_name.c_str(), m->node->matrix(3, 0),
                                                        m->node->matrix(3, 1), m->node->matrix(3, 2));
                                route_next = 0;
                                route_goal = goal;
                                route_frame = frame;
                            }
                            while (route_next < route.size() && flat(route[route_next], me) < 5.0f) ++route_next;
                            if (flat(goal, me) > route_from && route_next < route.size()) {
                                tx = route[route_next].x;
                                tz = route[route_next].z;
                                // (A waypoint is walked through, not stopped short of:
                                // a named model's reach of 8 stalled 5-8 off each one.)
                                reach = std::min(reach, 16.0f);
                            }
                        }
                        const float dx = tx - p->node->matrix(3, 0), dz = tz - p->node->matrix(3, 2);
                        // No steering while the player has no control (an open
                        // prompt would take the stick as a cursor move).
                        const bool steer = !(g->seek && (g->target.rfind("mat:", 0) == 0 || g->target.rfind("explore:", 0) == 0)) ||
                                           (p->control_enabled && p->seq_name.rfind("SQ_DEMO", 0) != 0);
                        if (steer && dx * dx + dz * dz > reach) {
                            dw4::engine::FrameCamera camera;
                            cameras->frame_camera(engine, camera, 0); // the bot's player's own camera (per-slot cameras)
                            dw4::engine::Mat4 inverse;
                            if (dw4::engine::invert(camera.view, inverse)) {
                                // (The stick is the simulation's input: dw4::sim,
                                // so a bot run is the same on every platform.)
                                const float heading = dw4::sim::atan2(inverse(2, 0), inverse(2, 2));
                                const float relative = dw4::sim::atan2(dx, dz) - heading;
                                stick_x = dw4::sim::sin(relative);
                                stick_y = -dw4::sim::cos(relative);
                            }
                        }
                    }
                }
                // The scripts' combined directions (UP / DOWN / LEFT / RIGHT)
                // and the bots' direction presses push a centred main stick
                // as well as setting the D-pad bit; live D-pad input and the
                // scripts' DPAD_* never move the stick.
                // Play's title drive (19.5.1): behind the loading screen the own
                // pad is the driver's alone (D-pad bits); the difficulty dialog
                // is the player's.
                bool driven = false;
                if (title_driver.active() && !online && !title_drive_test) title_driver.stop(); // (the session ended: the title is the player's)
                if (title_driver.active()) {
                    const std::uint32_t pressed = title_driver.step(dw4::game::online::read_title(engine, own_slot()));
                    if (!online && title_drive_test && title_driver.changed())
                        std::printf("[%d] title drive (test run): %s (%s), %d steps, %d presses\n", frame,
                                    dw4::game::online::title_phase_name(title_driver.phase()), title_driver.note().c_str(), title_driver.steps(),
                                    title_driver.presses());
                    if (title_driver.covering() || pressed) {
                        driven = true;
                        input = pressed;
                        stick_x = stick_y = 0;
                    }
                }
                const std::uint32_t bot_bits = driven ? 0u : input & ~before_bots;
                std::uint32_t push = driven ? 0u : scripted.pushed(frame);
                if (bot_bits & dw4::pad_button::up) push |= dw4::pad_direction::positive_y;
                if (bot_bits & dw4::pad_button::down) push |= dw4::pad_direction::negative_y;
                if (bot_bits & dw4::pad_button::left) push |= dw4::pad_direction::negative_x;
                if (bot_bits & dw4::pad_button::right) push |= dw4::pad_direction::positive_x;
                // The original device's sample (host_pad_sample: full
                // deflection 72/74 main stick, 59/74 C-stick after the SDK
                // clamp); STICK / CSTICK hold raw device values.
                pads[0] = driven ? dw4::host_pad_sample({input, 0u, 0u, {0.0f, 0.0f}, {0.0f, 0.0f}})
                                 : dw4::host_pad_sample({input, push, live[0].c_stick_directions, {stick_x, stick_y}, live[0].c_stick});
                if (const auto stick = scripted.stick(frame)) pads[0].left = *stick;
                if (const auto stick = scripted.stick(frame, 0, true)) pads[0].right = *stick;
                for (std::size_t i = 1; i < 4; ++i) {
                    auto in = live[i];
                    in.buttons |= scripted.held(frame, int(i));
                    in.stick_directions |= scripted.pushed(frame, int(i));
                    pads[i] = dw4::host_pad_sample(in);
                    pads[i].connected = i < gamepads.size() || scripted.uses_slot(int(i));
                    if (const auto stick = scripted.stick(frame, int(i))) pads[i].left = *stick;
                    if (const auto stick = scripted.stick(frame, int(i), true)) pads[i].right = *stick;
                }
                // (The AFK mark in a test run: its scripts are the player, and
                // what they press or push is that player's controller.)
                if (options.smoke_frames && online && !driven &&
                    (pads[0].buttons || pads[0].left.x != 0 || pads[0].left.y != 0 || pads[0].right.x != 0 || pads[0].right.y != 0))
                    idle.input(dw4::game::IdleInput::pad, steady_seconds());
                // The Play rows that travel in the own pad: Area changes' A at
                // an exit's question and the aim help's bit, which is no button
                // (pad_button::aim), so it comes after every look at the pad.
                const bool one_pad = net.active() || online;
                // Backlog steps consume sealed pads. Keep the helpers on the
                // input clock instead of running their phases once per seal.
                const bool already_sampled = sampled && online && online->session().rollback_active();
                const bool aim_help = !already_sampled && prepare_local(pads, one_pad, driven, exit_answer);
                if (!online)
                    for (std::size_t i = 0; i < (one_pad ? 1u : 4u); ++i) dw4::game::set_aim_help(pads[i], aim_help);
                if (net.active()) {
                    // This machine's controller plays its slot; the others
                    // come from the session.
                    while (net_submitted < net_frame + std::uint64_t(net.start().delay)) {
                        ++net_submitted;
                        net.submit_local(net_submitted, pads[0]);
                    }
                    net.poll();
                    pads = net.take(net_frame);
                    if (const auto playing = net.playing_after_leave(net_frame)) engine.lan_players_left(*playing);
                }
                // (The local START, before the session hands out the sealed pads:
                // giving up counts the held button, not the sealed ticks, of
                // which a lagging member's are filled.)
                const bool local_start = (pads[0].buttons & dw4::pad_button::start) != 0;
                if (online) {
                    // One player per machine: this machine's pad, quantized as
                    // every machine executes it; the others come sealed. The
                    // local B + X + START hold asks "Leave room?" (7.4).
                    if (online->leave_combo(pads[0].buttons)) {
                        // The same hold again closes it ("stay").
                        online->leave_prompt = !online->leave_prompt;
                        std::cout << "online: leave prompt " << (online->leave_prompt ? "at" : "closed at") << " frame " << frame << '\n';
                    }
                    dw4::game::set_aim_help(pads[0], aim_help);
                    // The button helpers advance on real ticks only. A
                    // backlog sends one sample, never one per old tick.
                    if (!sampled && online->session().rollback_active()) {
                        rollback_display.scripted = pads[0];
                        online->session().sample_pass(pads[0], steady_seconds());
                        sampled = true;
                    }
                    // This tick's membership and staff events can already
                    // change the player's values before Engine::step.
                    check_integrity();
                    pads = online->session().before_step(pads[0], steady_seconds());
                }
                if (!pad_replay.empty())
                    if (const auto logged = pad_replay.find(frame); logged != pad_replay.end()) pads = logged->second;
                if (pad_log) {
                    const std::uint32_t at = std::uint32_t(frame);
                    std::fwrite(&at, sizeof at, 1, pad_log.get());
                    for (const auto& pad : pads) {
                        const std::uint8_t connected = pad.connected ? 1 : 0;
                        const float sticks[4] = {pad.left.x, pad.left.y, pad.right.x, pad.right.y};
                        std::fwrite(&connected, 1, 1, pad_log.get());
                        std::fwrite(sticks, sizeof(float), 4, pad_log.get());
                        std::fwrite(&pad.buttons, sizeof pad.buttons, 1, pad_log.get());
                    }
                }
                // Port events only while achievements, the event trace, the
                // randomizer's bond (new games), the online character
                // (card_written), the weapon window or the full-folder notice
                // (folder_notice.hpp), or the game options window want them.
                if (const bool collect = achievements_on() || trace_events || gear_enabled() || net.active() || (!net.active() && randomizer_settings().active()) ||
                                             online || window || !options.smoke_frames || settings.visibility.combat_meter ||
                                             view.comfort(&dw4::game::ComfortOptions::weapon_window);
                    engine.port_events_enabled() != collect)
                    engine.set_port_events(collect);
                // Seamless co-op, a defeated local member (SEAMLESS.md 4.1,
                // 5): START held for two seconds gives up (a fork into the
                // original game over). The engine takes the intent before a
                // step; an online client sends it as INTENT instead and the
                // server stamps it at a tick (the client lane), so only the
                // offline test runs (DW4_ONLINE) apply it here.
                if (engine.online_shared()) {
                    const int local = engine.view_slot();
                    // (Not while no player model is generated: loads, the entry, a departure's fade.)
                    const bool defeated = dw4::game::online_member_defeated(engine, local);
                    // Online the local START counts (a filled sealed tick, up to six repeats then neutral under lag,
                    // reset the count, so a member with a poor uplink could hardly give up).
                    const bool start_held = online ? local_start : (pads[std::size_t(local)].buttons & dw4::pad_button::start) != 0;
                    give_up_held = defeated && start_held ? give_up_held + 1 : 0;
                    // (An online client sends the choice as INTENT: the server stamps it at a tick every member applies.)
                    if (give_up_held == kGiveUpFrames && online) online->session().send_intent(dw4::game::online::wire::IntentKind::give_up, 0);
                    else if (give_up_held == kGiveUpFrames && !net.active()) engine.online_intent(local, dw4::engine::IntentKind::give_up, 0);
                } else {
                    give_up_held = 0;
                }
                // Test runs of the seamless co-op exits: DW4_TEST_GATEDISC=
                // frame:slot uses that member's gate disc at the frame (what
                // the quick panel does, panel.cpp row 8), DW4_TEST_GIVEUP=
                // frame:slot gives that member up.
                {
                    static const auto test_hook = [](const char* name) {
                        std::pair<int, int> hook{-1, -1};
                        if (const char* text = std::getenv(name)) std::sscanf(text, "%d:%d", &hook.first, &hook.second);
                        return hook;
                    };
                    static const auto gatedisc = test_hook("DW4_TEST_GATEDISC");
                    static const auto give_up = test_hook("DW4_TEST_GIVEUP");
                    if (frame + 1 == gatedisc.first)
                        if (auto* sys = engine.get<dw4::engine::GameSystem>()) {
                            DW4_ENGINE_WRITE(engine);
                            sys->gate_stage_name = "Player";
                            sys->gate_stage_no = std::clamp(gatedisc.second, 0, 3);
                            engine.run_script("gatedisc.lua");
                        }
                    if (frame + 1 == give_up.first) engine.online_intent(std::clamp(give_up.second, 0, 3), dw4::engine::IntentKind::give_up, 0);
                    // DW4_TEST_RULES=frame:cameras:present: a membership step at
                    // that frame (the camera mask and the present members; the
                    // leash goes off from two members).
                    static const auto rules_step = [] {
                        std::array<int, 3> step{-1, 0, 0};
                        if (const char* text = std::getenv("DW4_TEST_RULES")) std::sscanf(text, "%d:%i:%i", &step[0], &step[1], &step[2]);
                        return step;
                    }();
                    if (frame + 1 == rules_step[0]) {
                        auto rules = engine.online();
                        rules.player_cameras = std::uint8_t(rules_step[1] & 15);
                        rules.present = std::uint8_t(rules_step[2] & 15);
                        rules.enabled = rules.enabled || rules.present != 0;
                        rules.leash_off = rules.leash_off || std::popcount(unsigned(rules.present)) >= 2;
                        engine.set_online(rules);
                    }
                }
#ifdef DW4_ONLINE_DEV
                // DW4_ONLINE_TEST_DESYNC=TICK (development builds; the resync
                // scenarios of tools/online_test): before this member's first
                // live sealed tick at or after TICK, one draw of the system
                // generator that no other machine makes: a desync the relay's
                // fingerprint vote finds and a resync repairs (6.9).
                // DW4_ONLINE_TEST_DESYNC=join+N (scenario JS2): the same draw N
                // sealed ticks after this member's own JOIN in a visit (a
                // joiner whose engine came from a checkpoint drifts after its
                // READY passed: 6.13.4's rebuilt member).
                if (online) {
                    struct DesyncHook {
                        long long tick = -1; // TICK, or N after the own JOIN
                        bool after_join = false;
                    };
                    static const DesyncHook desync = [] {
                        DesyncHook hook;
                        const char* text = std::getenv("DW4_ONLINE_TEST_DESYNC");
                        if (!text || !*text) return hook;
                        hook.after_join = std::string_view(text).starts_with("join+");
                        hook.tick = std::max(-1LL, std::atoll(hook.after_join ? text + 5 : text));
                        return hook;
                    }();
                    const auto joined = online->session().joined_tick();
                    const long long desync_tick = !desync.after_join ? desync.tick : desync.tick >= 0 && joined ? *joined + desync.tick : -1LL;
                    // DW4_ONLINE_TEST_TICKSTATE_SKIP=1 (scenario JS): the tick
                    // state misses the model RAMs' HP and the system generator
                    // on this machine.
                    static const bool skip_hp = [] {
                        const char* text = std::getenv("DW4_ONLINE_TEST_TICKSTATE_SKIP");
                        const bool on = text && *text == '1';
                        dw4::engine::Engine::set_tick_state_skip_hp(on);
                        return on;
                    }();
                    (void)skip_hp;
                    static bool desynced = false;
                    if (!desynced && desync_tick >= 0 && online->session().mode() == dw4::game::online::Mode::sealed &&
                        online->session().tick() >= std::uint64_t(desync_tick)) {
                        desynced = true;
                        (void)dw4::engine::fight::random();
                        if (desync.after_join)
                            std::printf("online: test desync at tick %u (%lld ticks after the own join at %u%s)\n", online->session().tick(),
                                        desync.tick, *joined, online->session().from_checkpoint() ? ", engine from a checkpoint" : "");
                        else
                            std::printf("online: test desync at tick %u\n", online->session().tick());
                    }
                }
#endif
                const auto step_started = std::chrono::steady_clock::now();
                // (The lobby fast travel's permission for this step, logged with it.)
                const bool travel = dw4::game::travel_step(view.comfort(&dw4::game::ComfortOptions::lobby_travel), net.active(), engine.main_lobby(),
                                                           engine.online().enabled ? std::popcount(unsigned(engine.online().present)) : 1, pads);
                engine.set_lobby_options(play_rules_choice());
                engine.set_own_skip_film((play_rules_choice() & dw4::engine::play_rule::kSkipFilm) != 0);
                const auto step_run = engine.cheats().randomizer;
                engine.step(pads, false, travel);
                const double step_ms = dw4::game::RollbackPicture::ms(step_started);
                dw4::game::frame_stats_step(step_ms);
                dw4::game::confirmed_outputs(
                    engine_home, std::uint64_t(frame) + 1, online ? std::optional(online->session().tick()) : std::nullopt,
                    steady_seconds(), pads, finish_step, [&](dw4::game::StepOutputs& out) { publish_step(out, travel, step_run); });
                traversed = false;
                if (online) {
                    if (online->session().rollback_active()) {
                        // Keep the relay's fingerprint and event order. Traverse
                        // before the snapshot even on a skipped or last frame.
                        const auto traversal = std::chrono::steady_clock::now();
                        if (!engine.held()) engine.traverse_scene();
                        traversed = true;
                        const double cost = step_ms + dw4::game::RollbackPicture::ms(traversal);
                        rollback_work += cost;
                        online->session().rollback_cost().step(cost);
                    } else {
                        engine_home.commit();
                    }
                    // DW4_ROLLBACK_TORTURE: a few mispredicted steps now and then, and back. Play goes on after a
                    // mismatch: the others' desync check says what it means.
                    if (torture && !torture->after_step(engine_home)) {
                        const std::string text = "rollback torture: the state after the restore at frame " + std::to_string(frame) + " differs";
                        std::cout << "online: " << text << '\n';
                        online->note(text);
                    }
                }
            }
            if (online) {
                auto& session = online->session();
                const double online_now = steady_seconds();
                if (session.rollback_active() && !sampled) {
                    // Between sealed ticks read the devices again, with the
                    // same masks. Do not advance a bot, rapid fire or an
                    // automatic exit answer on a display refresh.
                    std::array<dw4::PadSample, 4> local{};
                    if (options.smoke_frames) {
                        local[0] = rollback_display.scripted;
                    } else {
                        local[0] = dw4::game::live_pad_sample(live[0]);
                        auto answers = exit_answer;
                        const bool aim = prepare_local(local, true, false, session.rollback_pad_due() ? exit_answer : answers);
                        dw4::game::set_aim_help(local[0], aim);
                    }
                    session.sample_pass(local[0], online_now);
                }
                // A catch-up or co-arrival restored another engine.
                if (session.take_engine_replaced()) {
                    follow.reset();
                    fed_press.clear();
                    exit_answer.clear();
                    game_mouse = {};
                    combat_pads = {};
                    gesture_wheel.close(); // (the gestures went with the engine: hooks.fresh_engine)
                    labels.reset();
                    input_log.clear();
                    run_log.changes.clear();
                    gear_log.clear();
                    log_serial = dw4::game::stage_mark(engine);
                    load_step_drawn = last_step_loaded = false;
                    movie_decoder.reset();
                    movie_serial = {};
                    movie_stage.clear();
                    if (renderer) renderer->clear_cache();
                    interpolator.reset();
                    rendered_stage.clear();
                }
                for (auto& notice : session.take_notices()) {
                    std::cout << "online: " << notice << '\n';
                    toasts.push_back({"Online", notice, std::chrono::steady_clock::now() + std::chrono::seconds(dw4::game::online::notice_seconds(notice))});
                }
                // Play's title drive (19.5.1): its end, and the lobby's welcome
                // ("Welcome back, Kim. 14 players online, 2 friends.") once GET
                // /world and GET /friends had a moment to answer.
                if (title_driver.changed()) {
                    using Phase = dw4::game::online::TitleDriver::Phase;
                    std::printf("[%d] online: Play's title drive: %s (%s), %d steps, %d presses\n", frame,
                                dw4::game::online::title_phase_name(title_driver.phase()), title_driver.note().c_str(), title_driver.steps(),
                                title_driver.presses());
                    std::fflush(stdout);
                    if (title_driver.phase() == Phase::done) {
                        if (lobby) {
                            lobby->refresh_world();
                            lobby->refresh_friends();
                        }
                        welcome_at = steady_seconds() + 1.5;
                    } else if (title_driver.phase() == Phase::gave_up) {
                        const auto* title = engine.get<dw4::engine::Title2Manager>();
                        if (title && title->state() == 1)
                            toasts.push_back({"Online", "Press {START} to play your online character.",
                                              std::chrono::steady_clock::now() + std::chrono::seconds(6)});
                    }
                }
                if (welcome_at >= 0 && steady_seconds() >= welcome_at) {
                    welcome_at = -1;
                    const std::string text = dw4::game::online::api::welcome_text(
                        online->room().account, lobby && lobby->world_counts() ? std::optional<int>(lobby->world_counts()->players) : std::nullopt,
                        lobby ? lobby->friends_online() : std::nullopt);
                    std::cout << "online: " << text << '\n';
                    toasts.push_back({"Online", text, std::chrono::steady_clock::now() + std::chrono::seconds(6)});
                }
                // (Round G-core: the guest's story at its Game Start, the closed call shop.)
                for (auto& notice : online->take_notices()) {
                    std::cout << "online: " << notice << '\n';
                    toasts.push_back({"Online", notice, std::chrono::steady_clock::now() + std::chrono::seconds(8)});
                }
                if (auto* character = online->character())
                    for (auto& notice : character->take_notices()) {
                        std::cout << "online: character: " << notice << '\n';
                        toasts.push_back({"Online character", notice, std::chrono::steady_clock::now() + std::chrono::seconds(10)});
                    }
                // The online account's achievements: new unlocks as toasts, refusals in the log.
                if (online_achievements)
                    for (auto& notice : online_achievements->take_notices()) {
                        std::cout << "online: " << notice.text << '\n';
                        if (notice.toast && (settings.achievement_popups || options.smoke_frames))
                            toasts.push_back({"Online", notice.text, std::chrono::steady_clock::now() + std::chrono::seconds(6)});
                    }
                // What the server added for deeds from before (an update's new
                // achievements): one line for the counters and the character.
                caught_up_notice();
                // The loading screen's line, the connection, the leave prompt.
                const auto overlay = session.overlay(online_now);
                std::string line = overlay.loading;
                if (line.empty() && overlay.waiting_for_server) line = "Waiting for the server...";
                if (line.empty()) line = overlay.status; // (19.5.5: "Kim lost the connection. Waiting for Kim... 52 s")
                if (line.empty() && overlay.slow_uplink) line = "Your connection is slow; the others see you lag.";
                // The online test driver while a barrier is held (no step runs, so the
                // step loop's update does not come): its conditions, and goback.
                if (online_script.active() && session.mode() == dw4::game::online::Mode::parked) {
                    dw4::game::OnlineScriptFacts facts;
                    facts.frame = frame;
                    facts.parked = true;
                    facts.own_slot = session.own_slot();
                    facts.present = session.present();
                    facts.mode = dw4::game::online::mode_name(session.mode());
                    facts.tick = session.tick();
                    go_facts(facts, session, online_now);
                    facts.ghosts = ghosts.shown();
                    facts.figures = ghosts.staying();
                    if (online_script.update(engine, facts).go_back && session.go_back_to_lobby())
                        std::cout << "online: back to the lobby from a held go along at frame " << frame << '\n';
                    if (online_script.finished()) running = false;
                }
                // Round I1b (19.30.7): a GO's barrier held over 10 s: B takes the member back to the lobby; the host's B asks
                // "End the instance for everyone?" first (A: Yes, B: No), as the F1 menu's *Leave instance*.
                if (overlay.go_back) {
                    line += "   " + overlay.go_back_line;
                    const bool a = (live[0].buttons & dw4::pad_button::a) != 0;
                    const bool b = (live[0].buttons & dw4::pad_button::b) != 0;
                    if (session.go_back_press(a && !go_back_a_held, b && !go_back_b_held))
                        std::cout << "online: back to the lobby from a held go along at frame " << frame << '\n';
                    go_back_a_held = a;
                    go_back_b_held = b;
                } else {
                    go_back_a_held = go_back_b_held = false;
                    session.go_back_press(false, false); // (the question ends with the hold)
                }
                if (online->leave_prompt) {
                    // After the loading or waiting line, never instead of it.
                    const std::string prompt = "Go offline?  F1 > Online > Go offline, or hold {B} + {X} + {START} again to stay.";
                    line = line.empty() ? prompt : line + "   " + prompt;
                }
                if (!line.empty()) {
                    state_message = line;
                    message_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
                }
                // Room members in this stage outside the own instance: name tags
                // (and in a hub stage ghost figures, below).
                present_remote = session.remote_tags(online_now);
                std::vector<dw4::game::OverheadLabels::RemotePlayer> remote;
                for (const auto& tag : present_remote)
                    remote.push_back({tag.member, tag.name, tag.stage, {tag.x, tag.y, tag.z}, tag.species, tag.level, tag.hp, tag.max_hp, tag.mp,
                                      tag.max_mp, tag.busy, session.member_flags(std::uint32_t(tag.member)), tag.away,
                                      dw4::game::online::look::visible(session.style(std::uint32_t(tag.member)), false, settings.other_looks),
                                      session.vr_pose(tag.member, online_now).has_value()});
                labels.set_remote_players(std::move(remote));
                // Release 0.2.6 (owner decision 19.12): the members in this engine's slots by their account
                // names and relation colours, as chat, the party page and the player card name them.
                std::array<dw4::game::SlotMember, 4> slot_members;
                for (int s = 0; s < 4; ++s)
                    if (const auto member = session.slot_member(s))
                        slot_members[std::size_t(s)] = {session.heard_name(*member), session.member_flags(*member), session.member_away(*member),
                                                        dw4::game::online::look::visible(session.style(*member), false, settings.other_looks),
                                                        session.vr_pose(*member, online_now).has_value()};
                labels.set_slot_members(slot_members);
                labels.set_own_name(session.own_name(), session.own_style()); // (the own tag: this account, whatever the slots say)
                labels.set_own_away(session.away());     // (the own AFK mark: this machine's devices, not the relay's word)
                // The audio device follows the simulation's pace (6.4).
                if (audio) {
                    const float ratio = float(session.audio_ratio());
                    if (ratio != online_audio_ratio && SDL_SetAudioStreamFrequencyRatio(audio, ratio)) online_audio_ratio = ratio;
                }
                if (session.closed()) {
                    // (Another PC of this account took the place: its game goes on from the server's character, so this
                    // PC's leaving save stays pending in the card cache instead of overwriting that.)
                    online->relay_closed();
                    online->save_on_leave(); // (the automatic save when leaving the room, SEAMLESS.md 9)
                    caught_up_notice();
                    // (What became of that save: a refused one names its backup file.)
                    if (auto* character = online->character())
                        for (auto& notice : character->take_notices()) {
                            std::cout << "online: character: " << notice << '\n';
                            toasts.push_back({"Online character", notice, std::chrono::steady_clock::now() + std::chrono::seconds(15)});
                        }
                    const auto reason = dw4::game::online::tidy_reason(session.close_reason());
                    std::cout << "online: " << reason << '\n';
                    toasts.push_back({"Online", reason, std::chrono::steady_clock::now() + std::chrono::seconds(8)});
                    // (Out of the room: open reports wait in the account's profile for the next one.)
                    if (online_achievements) online_achievements->save();
                    online_achievements.reset();
                    rollback_report();
                    online.reset();
                    if (audio) SDL_SetAudioStreamFrequencyRatio(audio, 1.0f);
                    online_audio_ratio = 1.0f;
                    labels.set_remote_players({});
                    labels.set_slot_members(std::nullopt);
                    labels.set_own_name({});
                    labels.set_own_away(false);
                    present_remote.clear();
                    ghosts.clear();
                    if (lobby) lobby->session_ended(reason);
                    // (A UI test run goes on at the offline title, as a player does.)
                    if (options.smoke_frames && !ui_script.loaded()) running = false;
                    else offline_title();
                }
            }
            // The travel window's page "Players" (online only, travel_players.hpp).
            if (auto missed = travel_players.update(engine, online ? &online->session() : nullptr, present_remote, steady_seconds()); !missed.empty())
                toasts.push_back({"Online", std::move(missed), std::chrono::steady_clock::now() + std::chrono::seconds(5)});
            if (auto figure = extra_forms.missing_model(engine); !figure.empty()) {
                std::cout << figure << '\n';
                toasts.push_back({"Digimon", std::move(figure), std::chrono::steady_clock::now() + std::chrono::seconds(8)});
            }
            // Ghost figures (SEAMLESS.md 12): in a hub stage (a solo hub
            // instance) the room members whose presence names this stage, while
            // the picture shows the stage (no load, scene or menu; a window of
            // this member's own keeps them). Members elsewhere are preloaded.
            // Presentation only: nothing here reaches the engine.
            const auto ghost_update_start = std::chrono::steady_clock::now();
            // (The players' gestures take their clips from the figures' packages,
            // offline too; in the towns the figures stand as relaxed as the game's own models.)
            if (engine.stage_active()) ghosts.set_resources(engine.resources());
            ghosts.set_relaxed(engine.main_lobby());
#ifdef DW4_GHOST_PROBE
            if (probe_ghosts > 0 && !online && ghosts_enabled) {
                ghosts.set_resources(engine.resources());
                static std::optional<dw4::engine::Vec3f> anchor;
                std::vector<dw4::game::GhostTarget> targets;
                const auto own = own_position();
                if (own && !anchor && engine.presenting() && !engine.loading()) anchor = own;
                // (Shown whatever hides the tags: a direct start into the lobby runs
                // its talk until a button ends it; the cost is the same.)
                if (anchor) {
                    static const char* const weapons[] = {"", "w_common05", "w_common07", "w_common03"};
                    const auto forms = dw4::game::forms();
                    const double t = steady_seconds();
                    for (int k = 0; k < probe_ghosts; ++k) {
                        // A spiral from 15 units out, 6 units a figure; every
                        // second figure walks a circle of 10 units.
                        const float angle = float(k) * 2.39996f, radius = 15.0f + probe_spread * float(k);
                        dw4::engine::Vec3f at{anchor->x + radius * std::cos(angle), anchor->y, anchor->z + radius * std::sin(angle)};
                        float yaw = angle, speed = 0;
                        if (k % 2 == 1) {
                            const float phase = float(t * 2.0) + float(k);
                            at.x += 10.0f * std::cos(phase);
                            at.z += 10.0f * std::sin(phase);
                            yaw = phase + 3.14159f;
                            speed = 20.0f;
                        }
                        targets.push_back({std::uint64_t(1000 + k), 0, at, yaw, forms[std::size_t(k) % forms.size()].species, "", true, speed,
                                           weapons[k % 4]});
                    }
                }
                ghosts.update(std::move(targets), own, steady_seconds());
                probe_update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - ghost_update_start).count();
            } else
#endif
            if (online && ghosts_enabled) {
                ghosts.set_resources(engine.resources());
                const bool show = online->session().hub() && !dw4::game::OverheadLabels::hidden(engine, false);
                std::vector<dw4::game::GhostTarget> targets;
                for (const auto& sample : present_remote) {
                    ghosts.preload(sample.species, sample.weapon);
                    if (!show || !dw4::game::same_stage(sample.stage, engine.stage_name())) continue;
                    targets.push_back({sample.member, sample.segment, {sample.x, sample.y, sample.z}, sample.yaw, sample.species, sample.clip,
                                       sample.loop, sample.speed, sample.weapon, settings.gesture_show_others ? sample.gesture : 0,
                                       sample.gesture_frame, sample.gesture_up,
                                       sample.busy ? std::nullopt : online->session().vr_pose(sample.member, steady_seconds())});
                    if (!settings.other_looks) continue;
                    auto& target = targets.back();
                    const auto look = online->session().style(sample.member, steady_seconds());
                    if (!look || look->form != sample.species) continue;
                    namespace ap = dw4::game::appearance;
                    if (look->tint) target.style.tint = ap::tint(ap::Tint(look->tint));
                    const int row = int(look->weapon) - 1;
                    const auto* tables = engine.get<dw4::engine::DatabaseManager>();
                    // Only local database entries can select a mesh. A late
                    // message for the previous weapon cannot style its replacement.
                    if (!tables || row < 0 || row >= tables->rows("weapon") || sample.weapon.empty() ||
                        tables->text("weapon", row, "MODEL") != sample.weapon) continue;
                    target.style.arms = ap::pose(*look);
                    if (look->finish) target.style.finish = ap::finish(ap::Finish(look->finish), engine.frame());
                    const int design = int(look->design) - 1;
                    if (design >= 0 && appearance_page.compatible(engine, row, design))
                        target.weapon = tables->text("weapon", design, "MODEL");
                }
                ghosts.update(std::move(targets), own_position(), steady_seconds());
            } else if (ghosts.drawn() || !present_remote.empty()) {
                present_remote.clear();
                ghosts.clear();
            }
            ghost_cost_max = std::max(ghost_cost_max, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - ghost_update_start).count());
            // (Every N frames, also when a pass of several steps jumps over the multiple.)
            if (trace_ghosts > 0 && steps > 0 && frame / trace_ghosts != ghost_trace_bucket) {
                ghost_trace_bucket = frame / trace_ghosts;
                std::printf("[%d] ghosts shown %d, forms %zu, stage %s, own cost at most %.2f ms a pass, longest present %.1f ms\n", frame,
                            ghosts.shown(), ghosts.loaded_forms(), engine.stage_name().c_str(), ghost_cost_max, present_max);
                // (The own player's placement against the figure's rebuild from
                // the presence's yaw: the rows must agree.)
                if (const auto* models = engine.get<dw4::engine::ModelCtrlManager>())
                    if (const auto* player = models->player(own_slot()); player && player->node) {
                        const auto& m = player->node->matrix;
                        const float yaw = std::atan2(m(2, 0), m(2, 2));
                        const auto g = dw4::game::ghost_matrix({m(3, 0), m(3, 1), m(3, 2)}, yaw);
                        float worst = 0;
                        for (int r = 0; r < 3; ++r)
                            for (int c = 0; c < 3; ++c) worst = std::max(worst, std::abs(g(r, c) - m(r, c)));
                        std::printf("[%d] ghost own at (%.1f, %.1f, %.1f) yaw %.2f, rebuilt rotation off by %.4f\n", frame, m(3, 0), m(3, 1), m(3, 2),
                                    yaw, worst);
                    }
                for (const auto& line : ghosts.describe()) std::printf("[%d] ghost %s\n", frame, line.c_str());
                ghost_cost_max = present_max = 0;
            }
            // The title menu's third entry was chosen: the online screens open
            // over the menu (which stays, its cursor on Online).
            if (engine.take_title_online_request()) {
                if (lobby) open_title_online();
                else std::cout << "title: Online chosen (this run has no online screens)\n";
            }
            // The account and room screens: the lobby's answers, the session it
            // prepared (over the title or in F1 Online), the leave it asks for,
            // and a UI test run's script.
            if (lobby) {
                const auto* sys = engine.get<dw4::engine::GameSystem>();
                lobby->set_offline_game(!online && ((sys && sys->game_started) || !dw4::game::is_menu_stage(engine.stage_name())));
                bool wrist_mail_open = false;
#ifdef DW4_STEAMVR
                wrist_mail_open = view.steamvr && view.steamvr->input_focused() && !show_menu && online &&
                                  view.steamvr->device().mail_open();
#endif
                lobby->update(steady_seconds(), title_online_shown || (show_menu && online_tab_shown) ||
                              ui_script.active() || screen2_online_shown, wrist_mail_open);
                if (online && lobby->take_leave_request()) {
                    online->leave_prompt = false;
                    leave_room();
                }
                if (auto ready = lobby->take_ready(); ready && (net.active() || net.in_lobby())) {
                    // (Online play and LAN never together: nothing starts beside a LAN game.)
                    lobby->session_failed("Leave the LAN game first: online play and a LAN game do not run at the same time.");
                } else if (ready) {
                    // Play (19.5.1): the world session, straight into the own lobby.
                    auto room = dw4::game::world_from_entry(ready->entry, ready->account, ready->token, ready->relay_port);
                    room.several = ready->several;
                    room.first = ready->first;
                    auto http = std::make_unique<dw4::game::online::HttpWorker>(dw4::game::online::server_endpoint(),
                                                                                 std::string("DW4_PC/") + DW4_PC_VERSION);
                    http->set_token(ready->token);
                    std::string error;
                    bool opened = false;
                    try {
                        opened = open_room(room, std::move(http), false, error);
                    } catch (const std::exception& e) {
                        error = e.what();
                    }
                    if (opened) {
                        // Every online session starts at the title, with the online character's card.
                        engine.request_stage("stagis10");
                        restart_presentation();
                        // (The screens over the title show the room: its Play
                        // closes them, B too.)
                        show_menu = false;
                        lobby->session_started();
                        std::cout << "online: the world session starts at the title\n";
                        // Play goes straight into the own lobby (19.5.1).
                        start_title_drive();
                        if (!title_driver.active() && !title_online.active)
                            toasts.push_back({"Online", "Press {START} to play your online character.",
                                              std::chrono::steady_clock::now() + std::chrono::seconds(6)});
                    } else {
                        std::cout << "online: the session did not start: " << error << '\n';
                        online.reset();
                        offline_title();
                        lobby->session_failed("The online game could not start: " + error);
                        for (auto& notice : failed_start_notices)
                            toasts.push_back({"Online", std::move(notice), std::chrono::steady_clock::now() + std::chrono::seconds(10)});
                        failed_start_notices.clear();
                    }
                }
                if (ui_script.active()) {
                    dw4::game::UiScriptHost host{*lobby, online_ui, title_online, show_menu, menu_tab};
                    host.online_active = online != nullptr;
                    host.live = online ? &last_room_live : nullptr;
                    host.lan = &lan_page;
                    host.lan_facts = lan_facts;
                    host.menu_section = &view.menu_section;
                    {
                        const std::string stage = engine.stage_name();
                        const auto* title = engine.get<dw4::engine::Title2Manager>();
                        host.title_shown = stage.size() == 8 && dw4::game::is_menu_stage(stage) && stage.substr(6) == "10" && engine.presenting() &&
                                           !engine.loading() && title && title->state() >= 1;
                        host.menu_open = host.title_shown && title->menu_open();
                        host.menu_waiting = host.title_shown && title->menu_waiting();
                        host.cursor = title ? title->cursor() : 0;
                        host.title_entry = engine.title_online_entry();
                    }
                    host.screens_shown = title_online_shown;
                    host.stage = engine.stage_name();
                    host.frame = frame;
                    host.now = steady_seconds();
                    ui_script.update(host);
                    if (!host.shot.empty()) ui_shot = host.shot;
                    if (host.view_button) view_button();
                    if (host.open_screens) open_title_online();
                    if (host.pad) fed_press.press(host.pad); // held for three steps, as an input script's "A 3"
                    ui_keys.insert(ui_keys.end(), host.keys.begin(), host.keys.end());
                    if (host.end) running = false;
                }
            }
            const bool predict = online && online->session().rollback_active();
            if (!predict && steps > 0 && draw) {
                interpolator.advance();
                if (view.picture.split) view.picture.other.motion.advance();
            }
#ifdef DW4_STEAMVR
            labels.set_own_vr(view.steamvr && view.steamvr->immersive());
#endif
            if (!online) { // (offline couch co-op and LAN: the saves' names)
                if (net.active()) {
                    std::array<dw4::game::SlotMember, 4> members{};
                    for (int slot = 0; slot < 4; ++slot) members[slot].vr = net.vr_pose(slot).has_value();
                    labels.set_slot_members(members);
                } else labels.set_slot_members(std::nullopt);
                labels.set_own_name({});
                labels.set_own_away(false);
            }
            // (Which slots play here: also in a pass without a step. The arrows
            // to team mates read the labels too, with the name tags off as well.)
            view.slots = dw4::game::local_slots(bool(online), net.active(), own_slot());
            // (Whose window of the game is open, for the controllers' own buttons in it.)
            if (settings.menu_buttons == dw4::game::MenuButtons::everywhere)
                for (std::size_t i = 0; i < view.window_pads.open.size(); ++i)
                    view.window_pads.open[i] = net.active() || online ? i == 0 && dw4::game::game_window_open(engine, own_slot())
                                                                      : dw4::game::game_window_open(engine, int(i));
            if (!predict && steps > 0 && (label_rule().mode != dw4::game::LabelMode::off || trace_labels || view.arrows_on())) labels.capture(engine, own_slot());
            if (discord) {
                discord->configure(options.smoke_frames ? true : settings.discord, settings.discord_client_id);
                const auto activity = presence_activity();
                if (trace_presence && activity != traced_activity) {
                    std::printf("[%d] presence details='%s' state='%s' large=%s small=%s (%s)\n", frame, activity.details.c_str(),
                                activity.state.c_str(), activity.large_image.c_str(), activity.small_image.c_str(), activity.small_text.c_str());
                    traced_activity = activity;
                }
                discord->set_activity(activity);
            }
            // DW4_TRACE_LABELS=N (test runs): the labels' screen positions for
            // the test window (1280x960 unless DW4_WINDOW, DW4_WIDESCREEN=1),
            // with the frame camera, every N frames.
            if (trace_labels > 0 && steps > 0 && frame % trace_labels == 0) {
                int width = 1280, height = 960;
                if (const char* size = std::getenv("DW4_WINDOW")) std::sscanf(size, "%dx%d", &width, &height);
                dw4::game::LabelView view;
                if (auto* cameras = engine.get<dw4::engine::CameraManager>()) cameras->frame_camera(engine, view.camera, engine.picture_slot());
                const bool wider = width * 3 > height * 4;
                const int screen_width = wider ? height * 4 / 3 : width;
                const int screen_height = wider ? height : width * 3 / 4;
                const bool wide = std::getenv("DW4_WIDESCREEN") && wider;
                view.wide_x = wide ? 0.0f : float((width - screen_width) / 2);
                view.wide_y = float((height - screen_height) / 2);
                view.wide_width = float(wide ? width : screen_width);
                view.wide_height = float(screen_height);
                view.widen = wide ? (float(screen_width) / float(screen_height)) / (float(width) / float(height)) : 1.0f;
                view.window_height = float(height);
                // (A window open here hides the tags, not the own AFK mark:
                // tag_shown and mark_shown, as draw_overhead_labels.)
                const bool hidden = dw4::game::OverheadLabels::hidden(engine, false);
                auto rule = label_rule();
                rule.window = dw4::game::OverheadLabels::window_open(engine);
                for (const auto& label : labels.current()) {
                    const auto point = dw4::game::project_label(label.head, view);
                    const bool shown = !hidden && point && dw4::game::tag_shown(rule, label, labels.players());
                    const bool marked = !hidden && point && dw4::game::mark_shown(rule, label);
                    std::printf("[%d] label slot=%d%s '%s'%s%s Lv %d HP %d/%d MP %d/%d head=(%.1f, %.1f, %.1f) %.1f above the feet ", frame,
                                label.slot, label.capsule ? " capsule" : "", label.name.c_str(),
                                label.relation ? (" relation=" + std::to_string(label.relation)).c_str() : "", label.away ? " away" : "",
                                label.level, label.hp, label.max_hp, label.mp, label.max_mp, label.head.x, label.head.y, label.head.z,
                                label.head.y - label.feet.y);
                    const auto feet = dw4::game::project_label(label.feet, view, 1.0f);
                    if (point)
                        std::printf("screen=(%.1f, %.1f) feet=(%.1f, %.1f) distance %.0f alpha %.2f%s%s%s\n", point->x, point->y,
                                    feet ? feet->x : -1.0f, feet ? feet->y : -1.0f, point->distance, dw4::game::label_fade(point->distance),
                                    shown ? "" : " (hidden)", traced_occlusion.contains(label.key) ? " (behind the scene)" : "",
                                    marked ? " (mark)" : "");
                    else
                        std::printf("off screen%s\n", hidden || rule.window ? " (hidden)" : "");
                }
            }
            // (Every stage load, also of the same stage: the texture cache is
            // keyed by document addresses, which a new load may reuse.)
            // (The story's ghost figures start over too: no figure fades across the load.)
            if (renderer) {
                // A pack the F1 menu's reload has read meanwhile (PackLoader).
                if (auto read = pack_loader.take()) {
                    use_pack(std::move(*read));
                    note_graphics();
                }
                // DW4_TEXTURE_QUALITY_AT=FRAME:QUALITY[,FRAME:QUALITY...]
                // (test runs): the texture quality changes at those frames as
                // the F1 menu changes it, on the running stage.
                static const auto quality_switches = [] {
                    std::vector<std::pair<int, dw4::game::TextureQuality>> list;
                    if (const char* spec = std::getenv("DW4_TEXTURE_QUALITY_AT"))
                        for (std::istringstream items(spec); items.good();) {
                            std::string item;
                            std::getline(items, item, ',');
                            const auto colon = item.find(':');
                            if (colon == std::string::npos) continue;
                            const auto quality = dw4::game::parse_texture_quality(item.substr(colon + 1));
                            if (quality) list.emplace_back(std::atoi(item.substr(0, colon).c_str()), *quality);
                        }
                    return list;
                }();
                static std::size_t next_switch = 0;
                while (options.smoke_frames && next_switch < quality_switches.size() && frame >= quality_switches[next_switch].first) {
                    auto g = renderer->graphics();
                    g.texture_quality = quality_switches[next_switch++].second;
                    renderer->set_graphics(g);
                    std::printf("[%d] texture quality %s (stage %s)\n", frame, dw4::game::texture_quality_name(g.texture_quality),
                                engine.stage_name().c_str());
                }
            }
            if (dw4::game::note_stage(view, engine, ghosts)) {
                save_profile();
                gesture_wheel.close();
            }
            // The gestures' buttons for this pass's pages and wheel (the open
            // wheel's player: his form's words, his gesture) and the poses for
            // its pictures: from the last step's engine, valid until the next
            // call; none while a stage change holds the picture.
            {
                const int slot = std::clamp(gesture_wheel.open() ? gesture_slot(gesture_wheel.player()) : own_slot(), 0, 3);
                const auto standing = engine.held() ? dw4::game::GestureStanding{} : dw4::game::gesture_standing(engine, slot);
                const std::string stage = engine.stage_name();
                dw4::game::fill_gesture_ui(gesture_ui, settings, standing.species,
                                           standing.present && engine.stage_active() && !engine.loading() && !dw4::game::is_menu_stage(stage) &&
                                               !title_driver.covering(),
                                           dw4::game::online::is_hub_stage(stage), gestures.wait_left(steady_seconds()), gestures.shown(slot),
                                           online ? online->session().gesture_access() : dw4::game::GestureAccess::local);
            }
            // A guessed menu or stage exit must not dismiss a confirmed HUD
            // notice. Only its placement in the draw list uses the preview.
            if (draw) {
                update_prompts();
                const auto hud_now = view.hud_clock(engine);
                if (view.comfort(&dw4::game::ComfortOptions::weapon_window)) view.weapon_window.update(engine, view.slots, hud_now);
                if (view.comfort(&dw4::game::ComfortOptions::results))
                    view.results.update(engine, view.slots, hud_now,
                                        view.zones.box(dw4::game::HudZone::group) || view.zones.box(dw4::game::HudZone::notice));
            }
            const bool step_drawn = steps > 0 && !engine.held();
            dw4::game::RollbackPicture prediction(engine_home, rollback_display);
            int picture_steps = steps;
            bool replace_picture = false;
            if (predict) {
                double hz = dev.presenting() ? dev.hz : 60.0;
                if (view.window && !dev.presenting())
                    if (const auto* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(view.window)); mode && mode->refresh_rate > 0)
                        hz = mode->refresh_rate;
#ifdef DW4_STEAMVR
                if (view.steamvr) hz = view.steamvr->refresh();
#endif
                const bool changed = online->session().rollback_redraw();
                picture_steps = prediction.begin(online->session(), draw, pass_seconds, 1000.0 / hz, rollback_work) ? 1 : 0;
                // A sealed pad can correct the *same* displayed tick between
                // two refreshes. Replace it, keeping the previous tick for
                // blending. The labels also follow the corrected frame.
                replace_picture = !picture_steps && changed;
                if (picture_steps && draw) interpolator.advance();
                if ((picture_steps || replace_picture) && (label_rule().mode != dw4::game::LabelMode::off || trace_labels || view.arrows_on()))
                    labels.capture(engine, own_slot(), &rollback_display.partners.offsets(), replace_picture);
            }
            const dw4::engine::PictureOverrides* gesture_poses = engine.held() ? nullptr : gestures.overrides(engine);
            dw4::engine::PictureOverrides local_picture, other_picture;
            bool first_person = false;
#ifdef DW4_STEAMVR
            const bool stereo = view.steamvr && view.steamvr->immersive() && !show_menu && !view.results.open() &&
                                !gesture_wheel.open() && !engine.held();
            first_person = stereo && view.steamvr->first_person();
#endif
            if (local_camera() && draw) {
                if (gesture_poses) local_picture = *gesture_poses;
                if (follow.picture(engine, local_view, own_slot(), net.active() || online, local_picture, other_picture, first_person))
                    gesture_poses = &local_picture;
            } else if (!local_camera()) {
                follow.reset();
            }
            if (follow.take_cut()) {
                interpolator.reset();
                view.picture.other.motion.reset();
            }
#ifdef DW4_STEAMVR
            if (stereo && gesture_poses == &local_picture && local_picture.camera && !other_picture.camera)
                view.steamvr->prepare(engine, own_slot(), local_picture);
            if (view.steamvr && (online || net.active())) {
                const auto& pose = view.steamvr->outgoing();
                const auto now = steady_seconds();
                const auto owner = pose.mask && !engine.held() && engine.presenting()
                    ? dw4::game::gesture_standing(engine, own_slot()) : dw4::game::GestureStanding{};
                const bool live = pose.mask && owner.present && owner.alive && !engine.own_scene_running(own_slot());
                if (live ? now >= vr_next : vr_shared) {
                    const auto send = live ? pose : dw4::game::VrPose{};
                    if (online) online->session().send_vr_pose(send);
                    else net.send_vr_pose(send);
                    vr_shared = live;
                    vr_next = now + dw4::game::kVrInterval;
                }
            } else vr_shared = false;
#endif
            // Apply after the game selected its normal animations and before
            // the display traversal. These copies cannot enter a rollback tick.
            view.tracked_extras = {};
            std::array<dw4::engine::ActorPose, 4> tracked_bones;
            if (draw && !engine.held() && engine.presenting()) {
                const auto now = steady_seconds();
                for (int s = 0; s < 4; ++s) {
                    std::optional<dw4::game::VrPose> pose;
                    if (s == own_slot()) {
#ifdef DW4_STEAMVR
                        if (view.steamvr && view.steamvr->outgoing().mask)
                            pose = view.steamvr->outgoing();
#endif
                    } else if (online) {
                        auto& session = online->session();
                        if (const auto member = session.slot_member(s)) pose = session.vr_pose(*member, now);
                    } else if (net.active()) pose = net.vr_pose(s);
                    if (!pose || gestures.shown(s).id) continue;
                    const auto body = dw4::game::gesture_standing(engine, s);
                    if (!body.present || !body.alive || engine.own_scene_running(s) || engine.own_window_open(s)) continue;
                    if (body.species == dw4::engine::extra_forms::kuzuhamon) {
                        if (body.sequence != "SQ_DDMG" && body.sequence != "SQ_LDMG" && body.sequence != "SQ_CMBK")
                            view.tracked_extras[s] = *pose;
                        continue;
                    }
                    if (gesture_poses != &local_picture)
                        local_picture = gesture_poses ? *gesture_poses : dw4::engine::PictureOverrides{};
                    if (dw4::game::vr_rig_player(engine, s, *pose, local_picture, tracked_bones[s]))
                        gesture_poses = &local_picture;
                }
            }
            // Smooth motion: the picture is drawn between the previous step
            // and this one (MotionInterpolator::blend below).
            const bool smooth_blending = view.smooth_blending();
            // The draw list of this pass, or its traversal without pictures
            // (a field the running update covers keeps the last one).
            if ((!predict || draw) && dw4::game::make_picture(view, engine, picture_steps, smooth_blending, gesture_poses,
                                                               gestures.extra_poses(), other_picture.camera ? &other_picture : nullptr) == dw4::game::PictureMade::drawn) {
#ifdef DW4_STEAMVR
                if (view.steamvr) view.steamvr->restore(camera);
#endif
                const bool social_play =
#ifdef DW4_STEAMVR
                    (!view.steamvr || !view.steamvr->device().open()) &&
#endif
                    !dw4::game::gesture_standing(engine,own_slot()).panel && !options.smoke_frames && social_focus && !show_menu && !field_typing &&
                    !engine.held() && !chat_overlay.typing() && !engine.loading() && !gesture_wheel.open() &&
                    !dw4::game::game_window_open(engine, own_slot()) && engine.stage_active();
                view.social.update(engine, online ? &online->session() : nullptr, camera,
                    settings.vr.voice_chat && settings.volume>0 && !options.mute, settings.vr.voice_party, social_play, steady_seconds()
#ifdef DW4_STEAMVR
                    , view.steamvr && view.steamvr->world() ? &view.steamvr->hands() : nullptr,
                    view.steamvr && view.steamvr->world() ? &view.steamvr->head() : nullptr,
                    view.steamvr && view.steamvr->world() ? &view.steamvr->outgoing() : nullptr
#endif
                );
                if (!net.active() && !net.in_lobby()) {
                    namespace ap = dw4::game::appearance;
                    ap::Seats seats{};
                    const auto* sys = engine.get<dw4::engine::GameSystem>();
                    if (online && sys && engine.stage_active() && !engine.loading() && !engine.replay()) {
                        select_gear_folder();
                        auto& session = online->session();
                        const auto now = steady_seconds();
                        for (int slot = 0; slot < 4; ++slot) {
                            if (slot == own_slot()) {
                                if (!dw4::game::gear_book::own_character(*online, sys->players[slot], slot)) continue;
                                seats[slot] = appearance_page.local_style(sys->players[slot]);
                                if (const auto& look = seats[slot]; look && now >= next_style) {
                                    const bool custom = look->tint || look->finish || look->design ||
                                                        look->idle || look->run || look->victory;
                                    if (custom || sent_style) session.send_style(*look);
                                    sent_style = custom;
                                    next_style = now + 1.;
                                }
                            } else if (settings.other_looks && !session.hub()) {
                                if (const auto member = session.slot_member(slot)) seats[slot] = session.style(*member, now);
                            }
                        }
                    } else if (!online) {
                        select_gear_folder();
                        sent_style = false;
                        next_style = 0;
                    }
                    auto style = [&](auto& scene) {
                        appearance_page.style(engine, scene.items, scene.shadow, online ? &seats : nullptr, gesture_poses);
                    };
                    style(view.picture);
                    if (view.picture.split) style(view.picture.other);
                }
                if (replace_picture) interpolator.capture(items, camera, shadow);
                // The title menu's third entry "Online" (title_entry.hpp).
                if (static const bool trace = std::getenv("DW4_TRACE_TITLE_ENTRY") != nullptr; trace && options.smoke_frames)
                    dw4::game::TitleEntry::trace(items, engine.frame());
                if (engine.title_online_entry()) {
                    const auto* title = engine.get<dw4::engine::Title2Manager>();
                    title_entry.apply(items, title && title->menu_open(), title && title->menu_open() && title->cursor() == 2, engine.frame());
                }
            }
            // The idempotence check of the pictures (docs/SEAMLESS.md 4.4, a
            // permanent check of test runs): DW4_EXTRA_RENDERS=n draws the
            // same world time n more times, as a machine presenting faster
            // than 60 Hz does between two steps (into a scratch list, headless
            // runs too); DW4_EXTRA_WIDEN=1 alternates the widescreen widening
            // between them and DW4_EXTRA_PREVIOUS=1 gives them the previous
            // step's picture camera as smooth motion's previous view (the
            // round 49 rule). The fingerprints must equal a run without.
            if (static const int extra_renders = std::getenv("DW4_EXTRA_RENDERS") ? std::atoi(std::getenv("DW4_EXTRA_RENDERS")) : 0;
                extra_renders > 0 && steps > 0 && !engine.held()) {
                static const bool extra_widen = std::getenv("DW4_EXTRA_WIDEN") != nullptr;
                static const bool extra_previous = std::getenv("DW4_EXTRA_PREVIOUS") != nullptr;
                static std::optional<dw4::engine::Mat4> previous_step_view;
                const float widen = engine.picture_widen();
                dw4::engine::PictureView scratch_view = view.picture.view;
                std::vector<dw4::engine::DrawItem> scratch_items;
                dw4::engine::FrameCamera scratch_camera;
                dw4::engine::Vec4f scratch_clear;
                dw4::engine::ShadowFrame scratch_shadow;
                for (int k = 0; k < extra_renders; ++k) {
                    if (extra_widen) engine.set_picture_widen((k & 1) ? 0.5f : 0.75f);
                    if (extra_previous) scratch_view.previous_view = previous_step_view;
                    engine.render(scratch_items, scratch_camera, scratch_clear, &scratch_shadow, scratch_view, gesture_poses);
                }
                if (!draw) engine.traverse_scene();
                engine.set_picture_widen(widen);
                if (extra_previous)
                    if (auto* cameras = engine.get<dw4::engine::CameraManager>()) {
                        dw4::engine::FrameCamera now;
                        cameras->frame_camera(engine, now, engine.picture_slot());
                        previous_step_view = now.view;
                    }
            }
            if (engine.home_heap()) {
                local_picture = {}; // release the current figure's roots before a restore
                gestures.drop_picture();
            }
            if (!draw) prediction.finish();
            // DW4_TRACE_ENEMIES=1 (test runs): enemies without a body in the picture.
            if (options.smoke_frames && steps > 0 && !engine.held() && dw4::engine::EnemyWatch::wanted()) enemy_watch.frame(engine, view.picture.view);
            if (step_drawn) {
                if (last_step_loaded) load_step_drawn = true;
                else if (!input_log.empty()) input_log.back().drawn = true;
            }
            if (state_test_save && engine_home.confirmed()) {
                if (auto problem = can_save(); !problem.empty()) state_test_refused = std::move(problem);
                save_state(0);
                state_test_save = false;
            }
            if (stage_states && engine_home.confirmed() && steps > 0 && last_step_loaded && can_save().empty()) {
                const auto state_file = std::filesystem::path(stage_states) / (std::to_string(frame) + "_" + engine.stage_name() + ".dw4state");
                write_state_file(state_file, SaveState{*engine.stage_snapshot(), load_step_drawn, input_log, engine.fingerprint(), frame, run_log, gear_log});
                // (The campaign driver's memory beside it, for resumed runs.)
                dw4::game::campaign_memory_save(std::filesystem::path(state_file).replace_extension(".mem"));
            }
            // The picture, the menu and the sound output.
            if (draw) {
                // (DW4_DEV_DUMP: what the blend did, for presents.csv.)
                // Blend details and the ID pass borrow live DrawItems.
                // A restore releases that list before the development dump.
                const bool report_blend = engine_home.confirmed() && dev_dumper && dev.dumping(frame);
                // The story's online presentation (round 60, host_view.hpp): the ghost
                // figures and the remote tags at this pass's presence samples.
                dw4::game::RemotePresentation remote_view;
                remote_view.ghosts = &ghosts;
                remote_view.samples = &present_remote;
                if ((online || ghosts.active()) && engine.presenting()) remote_view.own_position = own_position();
                const bool town_looks = online && online->session().hub() && dw4::game::online::look::town(engine.stage_name());
                if (online && (town_looks || dw4::game::online::look::adventure(engine.stage_name()))) {
                    const bool shown = !dw4::game::OverheadLabels::hidden(engine, false);
                    if (town_looks && shown && !look_hint && (online->session().own_style() & dw4::game::online::look::first_choice)) {
                        look_hint = true;
                        toasts.push_back({"Thank you for boosting!", "Choose your look on the website under Account > Look.",
                                          std::chrono::steady_clock::now() + std::chrono::seconds(9)});
                    }
                    remote_view.lobby_floor = [&, shown, town_looks] {
                        auto& s = online->session();
#if defined(SDL_PLATFORM_ANDROID)
                        constexpr bool handheld = true;
#else
                        constexpr bool handheld = false;
#endif
                        // Field and dungeon players are local actors of our
                        // instance. Hub ghosts can linger across a stage change.
                        using Figure = dw4::game::online::look::LobbyLooks::Figure;
                        std::array<Figure, 4> party;
                        std::span<const Figure> figures = ghosts.presented();
                        auto own = shown ? remote_view.own_position : std::nullopt;
                        if (!town_looks) {
                            std::size_t count = 0;
                            const auto* models = engine.get<dw4::engine::ModelCtrlManager>();
                            const auto* system = engine.get<dw4::engine::GameSystem>();
                            for (int slot = 0; shown && models && system && slot < 4; ++slot) {
                                const auto* player = models->player(slot);
                                if (!player || !player->generated || !player->node || player->hp <= 0 ||
                                    !system->players[std::size_t(slot)].joined) {
                                    if (slot == own_slot()) own.reset();
                                    continue;
                                }
                                if (slot == own_slot() || !settings.other_looks) continue;
                                if (const auto id = s.slot_member(slot)) {
                                    auto p = dw4::engine::transform_point({}, player->node->matrix);
                                    if (view.rollback_display) p = p + view.rollback_display->partners.offsets()[std::size_t(slot)];
                                    party[count++] = {*id, p};
                                }
                            }
                            figures = std::span<const Figure>(party.data(), count);
                        }
                        return lobby_looks.draw(engine.stage_name(), s.member_id(), own,
                                                figures, s.take_entrances(), [&](std::uint32_t id) { return s.style(id); },
                                                settings.other_looks, handheld, steady_seconds());
                    };
                } else {
                    lobby_looks.clear();
                    if (online) (void)online->session().take_entrances();
                    else look_hint = false;
                }
                remote_view.cost_max = &ghost_cost_max;
#ifdef DW4_GHOST_PROBE
                if (probe_report) ghost_cost_max = 0; // (this pass's figure draw alone, read after present_scene)
#endif
                // A Switch 2 Pro Controller that does not play (pad_usb.hpp:
                // its input or its interface 1 unavailable, Bluetooth, another
                // program holding it): said once rather than nothing
                // happening; F1 > Controls says what to do.
                if (const auto notice = view.switch2.current(); switch2_reader && !options.smoke_frames && switch2_noted.insert(notice).second)
                    if (const std::string text = dw4::game::switch2_toast_text(notice); !text.empty())
                        toasts.push_back({"Controllers", text, std::chrono::steady_clock::now() + std::chrono::seconds(10)});
                // Smooth motion's place between the last two steps: the host's
                // accumulator, or while an online session paces the steps
                // (sealed / observing; the host's accumulator stays 0 there)
                // the pace's own (release 0.2.7: a group's pictures stood at the
                // previous step before). Presentation only.
                const double present_accumulator = online ? online->session().present_accumulator(accumulator) : accumulator;
                const auto scene = dw4::game::present_scene(view, engine, present_accumulator, smooth_blending, report_blend, remote_view);
#ifdef DW4_STEAMVR
                if (view.steamvr) view.steamvr->release_weapons();
#endif
                prediction.finish();
#ifdef DW4_GHOST_PROBE
                const double probe_draw_ms = probe_report ? ghost_cost_max : 0.0;
#endif
                const int width = scene.width, height = scene.height;
                const float present_alpha = scene.present_alpha;
                pass_phase = smooth_blending ? std::clamp(present_alpha, 0.0f, 1.0f) : -1.0f;
                const auto& blend_report = scene.blend_report;
                const auto& screen = scene.screen;
                const auto& wide = scene.wide;

                // Keyboard and controller navigation of the menus while one takes
                // the input (the F1 menu, the active title panel); never while
                // the game reads the pad.
                // (Over the title the cursor always shows, as in the game's
                // own menus: A presses the highlighted button at once.)
                // (Not while the console menu shows F1: it reads the pad itself.)
                const bool console_shows = show_menu && view.console_menu;
                dw4::game::set_menu_navigation(!console_shows && ((show_menu && !view.menu_on_screen2) || title_online.active),
                                               title_online.active && !show_menu);
                // (A UI test run's keys: last frame's go up, this frame's go down.)
                for (const int key : ui_keys_down) ImGui::GetIO().AddKeyEvent(ImGuiKey(key), false);
                ui_keys_down.clear();
                for (const int key : ui_keys) ImGui::GetIO().AddKeyEvent(ImGuiKey(key), true);
                // (... and the console menu's: it reads the keyboard's keys itself, as SDL's.)
                if (console_shows)
                    for (const int key : ui_keys)
                        if (const SDL_Keycode code = dw4::game::console_key_of(key); code != SDLK_UNKNOWN && view.console_keys.size() < 64)
                            view.console_keys.push_back(code);
                ui_keys_down.swap(ui_keys);
                // (A UI test run's controller keys count as a controller's.)
                dw4::game::new_ui_frame(ui_script.loaded());
                // Every overlay reports the room it takes (hud_zones.hpp).
                view.zones.begin();
                const auto report_window = [&](dw4::game::HudZone zone) { // (between Begin and End)
                    const ImVec2 at = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
                    view.zones.report(zone, {at.x, at.y, at.x + size.x, at.y + size.y});
                };
                if (title_driver.covering()
#ifdef DW4_STEAMVR
                    || (view.steamvr && view.steamvr->mirrored()) // left eye already contains the map
#endif
                ) view.minimap.hide();
                else view.minimap.draw(engine, own_slot(), present_remote, settings.minimap, wide, height, dw4::game::results_part(view.results),
                                       settings.hud_layout(dw4::game::dual_hud(settings)).map);
                view.zones.report(dw4::game::HudZone::minimap, view.minimap.box());
#ifdef DW4_STEAMVR
                if (!view.steamvr || !view.steamvr->mirrored())
#endif
                if (!show_menu && !engine.held() && ImGui::GetCurrentContext()) {
                    auto dpi = ImGui::GetIO().DisplayFramebufferScale;
                    if (dpi.x > 0 && dpi.y > 0)
                        view.social.draw(*ImGui::GetBackgroundDrawList(), camera, wide.x/dpi.x, wide.y/dpi.y,
                                         wide.width/dpi.x, wide.height/dpi.y, dw4::game::view_x_scale(screen, wide));
                }
                // The way into the lobby fast travel, once after the update.
                if (!settings.travel_hint_shown && !view.test_run && dw4::engine::travel::offered() && !net.active() &&
                    view.comfort(&dw4::game::ComfortOptions::lobby_travel) && dw4::engine::travel::part_of(engine.stage_name()) &&
                    engine.presenting() && engine.stage_active() && !engine.loading() && !title_driver.covering() &&
                    !dw4::game::OverheadLabels::hidden(engine)) {
                    settings.travel_hint_shown = true;
                    settings_changed = true;
                    toasts.push_back({"Lobby",
                                      dw4::game::travel_hint(dw4::game::prompt_face(view.prompt_family(), settings, dw4::game::PromptControl::dpad_down),
                                                             view.console_menu),
                                      std::chrono::steady_clock::now() + std::chrono::seconds(10)});
                }
                // The way into the services at a Security Hole: on the pad, the
                // first times, once a stage.
                if (settings.hole_hints < dw4::game::Settings::kHoleHints && !view.test_run && engine.presenting() && engine.stage_active() &&
                    !engine.loading() && hole_hint_stage != engine.stage_name() &&
                    (engine.play_rules() & dw4::engine::play_rule::kHoleServices) && dw4::engine::hole::offered(engine, own_slot())) {
                    hole_hint_stage = engine.stage_name();
                    ++settings.hole_hints;
                    settings_changed = true;
                    toasts.push_back({"Security Hole",
                                      dw4::game::hole_hint(dw4::game::prompt_face(view.prompt_family(), settings, dw4::game::PromptControl::dpad_down)),
                                      std::chrono::steady_clock::now() + std::chrono::seconds(8)});
                }
                // Display only the rates the simulation actually adopted. The
                // relay owns the schedule, including during replay and travel.
                if (!online) last_bonus = {};
                else if (engine.presenting() && engine.stage_active() && !engine.loading() && !title_driver.covering() &&
                         !dw4::game::is_menu_stage(engine.stage_name()) && !dw4::game::online::is_hub_stage(engine.stage_name()) &&
                         last_bonus != engine.online().bonus) {
                    last_bonus = engine.online().bonus;
                    const auto text = dw4::game::event_notice(last_bonus);
                    if (options.smoke_frames) std::printf("[%d] event notice: %s\n", frame, text.c_str());
                    // (Never two of them: the older one no longer holds.)
                    std::erase_if(toasts, [](const Toast& toast) { return toast.title == "Online event"; });
                    toasts.push_back({"Online event", text, std::chrono::steady_clock::now() + std::chrono::seconds(12)});
                }
                if (!view.test_run) {
                    view.updates.enable(settings.auto_update);
                    view.updates.at_title = !online && !net.active() && !title_online.active && !title_driver.covering() &&
                                            engine.stage_name() == "stagis10" && engine.stage_active() && !engine.loading();
                    // (Reading the model takes a moment: at the title or behind a loading screen, never in play.)
                    if (view.updates.wants_figure && (view.updates.at_title || engine.loading())) {
                        if (const auto model = view.updates.take_figure(); !model.empty() && extra_forms.load(model)) {
                            view.updates.wants_figure = false;
                            ghosts.set_extra(extra_forms.ghost_playback(engine));
                        }
                    }
#ifdef SDL_PLATFORM_ANDROID
                    // Android presents its own update consent. Never start the
                    // installer over gameplay, another menu or an online session.
                    if (view.updates.at_title && !show_menu && view.updates.notify()) view.updates.install();
#else
                    if (view.updates.notify())
                        toasts.push_back({"Game update", view.updates.status(), std::chrono::steady_clock::now() + std::chrono::seconds(8)});
#endif
                }
                // The running room for the screens (the relay's roster).
                dw4::game::RoomLive room_live;
                if (online) {
                    auto& session = online->session();
                    room_live.active = true;
                    room_live.member = session.member_id();
                    room_live.own_style = session.own_style();
                    room_live.wid = session.wid();
                    room_live.host = session.host();
                    room_live.is_host = session.is_host();
                    room_live.may_remove = session.may_remove();
                    room_live.host_name = session.member_name(session.host());
                    if (session.mixed_world()) {
                        room_live.run_line = engine.cheats().randomizer.zones()
                            ? "Full rules. Loot, enemy waves and dungeon entrances are shuffled."
                            : "Light rules. Loot and enemy waves are shuffled.";
                    }
                    if (const auto& info = session.instance(); info && info->wid == session.wid()) {
                        room_live.visibility = int(info->visibility);
                        room_live.area = info->area;
                    }
                    room_live.own_slot = session.own_slot();
                    room_live.inst = session.inst();
                    room_live.mode = dw4::game::online::mode_name(session.mode());
                    room_live.delay = session.delay();
                    room_live.leave_prompt = online->leave_prompt;
                    room_live.in_game = online->link().game_started();
                    if (auto* character = online->character()) room_live.character = character->status_text();
                    room_live.story = online->story_line();
                    // Round I1b (19.30.6): the *Go along* box.
                    for (const auto& offer : session.go_offers()) {
                        dw4::game::RoomLive::GoRow row;
                        row.id = offer.id;
                        row.text = session.go_row_text(offer);
                        row.grey = session.go_grey(offer);
                        row.closing = !offer.open;
                        row.own = session.go_offer_id() == offer.id && session.go_state() != dw4::game::online::GoState::none;
                        {
                            using dw4::game::online::GoState;
                            const auto st = session.go_state();
                            row.cancellable = row.own && (st == GoState::asked || st == GoState::waiting || st == GoState::boss);
                        }
                        room_live.go_rows.push_back(std::move(row));
                    }
                    room_live.go_line = session.go_line();
                    // Release 0.2.6: the shown party invite (the *Party invite* box).
                    if (const auto* invite = session.party_invite(steady_seconds())) {
                        room_live.party_invite = invite->id;
                        room_live.party_invite_text = dw4::game::online::Session::party_invite_text(*invite);
                    }
                    room_live.follow_line = session.follow_line();
                    room_live.follow_cancellable = session.follow_request() && session.follow_request()->cancellable();
                    if (const auto& info = session.instance(); info && info->wid != 0)
                        for (const auto& e : info->members)
                            room_live.members.push_back({e.member, session.member_name(e.member), e.stage, 0, e.level, 0, 0,
                                                         (e.flags & dw4::game::online::wire::InstanceMember::connected) != 0,
                                                         (e.flags & dw4::game::online::wire::InstanceMember::lagging) != 0,
                                                         (e.flags & dw4::game::online::wire::InstanceMember::host) != 0,
                                                         dw4::game::online::look::member_style(session.style(e.member), e.member == session.member_id(),
                                                                                              settings.other_looks, session.member_flags(e.member),
                                                                                              (e.flags & dw4::game::online::wire::InstanceMember::connected) != 0)});
                }
                last_room_live = room_live;
                // CH4: what the chat pages asked for last frame (the F1 Online
                // tab's Chat section, the console menu's Chat page, the lower
                // screen's Chat tab), then their facts for this frame.
                // Presentation only: lines go out as typed lines do.
                if (online) {
                    namespace chat = dw4::game::online::chat;
                    auto& session = online->session();
                    auto& ask = online_ui.chat_ask;
                    const double now = steady_seconds();
                    if (ask.cycle) session.chat_cycle();
                    if (ask.channel) session.chat_set_channel(*ask.channel);
                    if (!ask.whisper.empty()) session.chat_whisper(ask.whisper);
                    if (!ask.block.empty() && session.chat_block(ask.block, now) == chat::Action::send)
                        std::cout << "online: chat block at frame " << frame << '\n';
                    for (const auto& line : ask.send) session.chat_submit(line, now);
                    ask = {};
                    auto& facts = online_ui.chat;
                    const auto& log = session.chat_log();
                    const chat::PageFilter filter{settings.chat_global, settings.chat_system_lines, true, settings.other_looks, settings.chat_name_colours};
                    const std::uint64_t last = log.size() ? log.lines().back().seq : 0;
                    if (!facts.active || facts.source != &log || facts.last_seq != last || facts.lines.size() != log.size() ||
                        facts.filter.global != filter.global || facts.filter.system_lines != filter.system_lines ||
                        facts.filter.other_looks != filter.other_looks || facts.filter.name_colours != filter.name_colours) {
                        facts.lines = chat::page_lines(log, filter);
                        facts.finder.clear();
                        // Only the relay's system replies can supply a board action. Always recheck
                        // the listing and the quest on a fresh request, including after a reconnect.
                        for (const auto& line : log.lines()) {
                            constexpr std::string_view prefix = "Quest board | ";
                            if (line.local || line.channel != dw4::game::online::wire::ChatChannel::system ||
                                !line.text.starts_with(prefix)) continue;
                            auto label = line.text.substr(prefix.size());
                            if (label.starts_with("Listings ") || label.starts_with("Each player")) facts.finder.clear();
                            std::string command;
                            if (label.starts_with("Host ") || label.starts_with("Request ")) {
                                const auto start = label.find(' ') + 1;
                                const auto name = label.substr(start, label.find(' ', start) - start);
                                if (chat::user_name(name)) command = (start == 5 ? "/lfg join " : "/invite ") + name;
                            } else if (label.starts_with("More | /lfg list ")) command = label.substr(7);
                            if (facts.finder.size() == 9) facts.finder.erase(facts.finder.begin());
                            facts.finder.push_back({std::move(label), std::move(command)});
                        }
                        facts.source = &log;
                        facts.filter = filter;
                        facts.last_seq = last;
                    }
                    facts.active = true;
                    if (online_ui.chat_card_member)
                        online_ui.chat_card_style = dw4::game::online::look::card_style(
                            session, online_ui.chat_card_member, online_ui.chat_card_name, settings.other_looks);
                    facts.current = session.chat_channel();
                    facts.label = session.chat_label("");
                    facts.channels = session.chat_channels();
                    facts.channel_labels.clear();
                    const auto context = session.chat_context();
                    for (const auto& c : facts.channels) facts.channel_labels.push_back(chat::label(context, c));
                    for (std::size_t i = 0; i < facts.phrases.size(); ++i) facts.phrases[i] = chat::phrase_or_default(settings.chat_phrases[i], i);
                    // P2: what the Party pages asked for last frame (the F1
                    // Online tab's Party section, the console menu's Party
                    // page, the lower screen's Chat tab, the cards' Invite to
                    // party), then their facts for this frame.
                    auto& pask = online_ui.party_ask;
                    if (pask.invite_member && session.party_invite_member(pask.invite_member, now))
                        std::cout << "online: party invite (card) at frame " << frame << '\n';
                    if (!pask.invite_name.empty() && session.party_invite_name(pask.invite_name, now))
                        std::cout << "online: party invite (name) at frame " << frame << '\n';
                    if (pask.answer) {
                        const auto* invite = session.party_invite(now);
                        if (invite && invite->id == pask.answer_id && session.party_answer(pask.answer == 1, now))
                            std::cout << "online: party invite " << (pask.answer == 1 ? "accepted" : "declined") << " at frame " << frame << '\n';
                    }
                    if (pask.leave && session.party_leave()) std::cout << "online: party leave at frame " << frame << '\n';
                    if (pask.promote && session.party_promote(pask.promote)) std::cout << "online: party promote at frame " << frame << '\n';
                    if (pask.remove && session.party_remove(pask.remove)) std::cout << "online: party remove at frame " << frame << '\n';
                    // Party travel, its offers and the rules question (Online, Party and the lower screen).
                    if (pask.join && session.follow_join(pask.join)) {
                        std::cout << "online: follow join at frame " << frame << '\n';
                        if (show_menu) online_ui.close_requested = true;
                    }
                    if (pask.join_cancel && session.follow_cancel()) std::cout << "online: follow cancel at frame " << frame << '\n';
                    if (pask.follow) {
                        const auto* prompt = session.follow_prompt();
                        if (prompt && session.connected() && pask.answers(prompt->id, prompt->shown_at)) {
                            // follow_click consumes the prompt. A gate's Back returns to its row;
                            // Join needs the menu closed before the party can depart.
                            const bool resume = prompt->rules && (prompt->arrival || pask.follow == 1);
                            if (session.follow_click(pask.follow == 1, now) && resume && show_menu) online_ui.close_requested = true;
                        }
                    }
                    pask = {};
                    namespace pw = dw4::game::online::wire;
                    auto& party = online_ui.party;
                    const auto& state = session.party();
                    party.active = true;
                    party.connected = session.connected();
                    party.party = state.party;
                    party.leader = session.party_leader();
                    party.rows.clear();
                    for (const auto& r : state.rows) {
                        dw4::game::PartyFacts::Row row;
                        row.member = r.member;
                        row.name = r.name;
                        row.connected = (r.flags & pw::PartyRow::connected) != 0;
                        row.leader = (r.flags & pw::PartyRow::leader) != 0;
                        row.you = (r.flags & pw::PartyRow::you) != 0;
                        row.style = dw4::game::online::look::member_style(session.style(r.member), row.you, settings.other_looks,
                                                                           session.member_flags(r.member), row.connected);
                        row.where = !row.connected ? std::string("Offline")
                                                   : dw4::game::area_line(r.stage) + (r.wid == 0 && !r.stage.empty() ? ", at home" : "");
                        row.level = r.level;
                        row.hp = r.hp;
                        row.hp_max = r.hp_max;
                        row.out = row.connected && !row.you && r.wid != 0;
                        const auto* request = session.follow_request();
                        row.following = request && request->member == r.member;
                        if (row.following) {
                            row.cancellable = request->cancellable();
                            row.line = session.follow_line();
                        }
                        if (row.out) row.join_grey = session.party_join_grey(r.member);
                        party.rows.push_back(std::move(row));
                    }
                    party.follow = 0;
                    party.rule_question = false;
                    if (const auto* prompt = session.follow_prompt()) {
                        party.rule_question = prompt->rules != 0;
                        party.follow = prompt->id;
                        party.follow_shown_at = prompt->shown_at;
                        party.follow_now = now;
                        party.follow_text = dw4::game::follow_prompt_text(*prompt);
                    }
                    party.invite = 0;
                    party.invite_text.clear();
                    if (const auto* invite = session.party_invite(now)) {
                        party.invite = invite->id;
                        party.invite_text = dw4::game::online::Session::party_invite_text(*invite);
                        party.invite_seconds = int(std::ceil(std::max(0.0, invite->until - now)));
                    }
                    party.sent.clear();
                    for (const auto& x : session.party_sent(now))
                        party.sent.push_back({x.name, x.taken ? int(std::ceil(std::max(0.0, x.until - now))) : 0});
                    // (The cards' greys: the instance's members and the chat card's sender.)
                    party.card_grey.clear();
                    const auto grey = [&](std::uint32_t member) {
                        if (member == 0 || party.grey_of(member)) return;
                        if (auto why = session.party_invite_grey(member, now); !why.empty()) party.card_grey.emplace_back(member, std::move(why));
                    };
                    for (const auto& m : last_room_live.members)
                        if (m.member != last_room_live.member) grey(m.member);
                    grey(online_ui.chat_card_member);
                }
#ifdef DW4_ONLINE_DEV
                // (Dev builds: DW4_CHAT_PREVIEW=page fills the chat pages with
                // sample lines without a session, for their hidden screenshots;
                // what they ask for goes nowhere. page_card: kim's card open,
                // page_keys: the on-screen keyboard, page_phrases: the phrases.)
                else if (const char* preview = std::getenv("DW4_CHAT_PREVIEW"); preview && std::string_view(preview).starts_with("page")) {
                    namespace chat = dw4::game::online::chat;
                    auto& facts = online_ui.chat;
                    if (!facts.active) {
                        static const chat::Log sample = chat::sample_log(0, std::int64_t(std::time(nullptr)));
                        facts.lines = chat::page_lines(sample, {});
                        facts.last_seq = sample.last_seq();
                        chat::Context context;
                        context.home = false;
                        context.in_instance = true;
                        context.stage = "Goblin Pass";
                        context.whisper_partner = "ann";
                        facts.channels = chat::channels(context);
                        for (const auto& c : facts.channels) facts.channel_labels.push_back(chat::label(context, c));
                        facts.label = facts.channel_labels.front();
                        for (std::size_t i = 0; i < facts.phrases.size(); ++i) facts.phrases[i] = chat::phrase_or_default(settings.chat_phrases[i], i);
                        facts.active = true;
                        const std::string_view mode(preview);
                        if (mode == "page_card") {
                            online_ui.chat_card_member = 5;
                            online_ui.chat_card_name = "kim";
                        } else if (mode == "page_keys") {
                            online_ui.chat_keys.open("See you at the gate");
                            online_ui.chat_keys_open = online_ui.chat_keys_focus = true;
                        } else if (mode == "page_phrases") {
                            online_ui.chat_phrases_open = true;
                        }
                        // (P2: page_party: a party of three led by this player,
                        // one offline, an open invite and one sent; page_card
                        // also greys kim's Invite to party.)
                        auto& party = online_ui.party;
                        party = {};
                        party.active = true;
                        party.connected = true;
                        if (mode == "page_party") {
                            party.party = 7;
                            party.leader = true;
                            party.rows.push_back({1, "lee", "Goblin Pass", 24, 310, 420, true, true, true});
                            party.rows.push_back({5, "kim", "Ancient Ruins B2", 31, 455, 455, false, true, false, true});
                            party.rows.push_back({9, "ann", "Offline", 12, 0, 260, false, false, false});
                            party.invite = 3;
                            party.invite_text = "max invites you to a party (2 members).";
                            party.invite_seconds = 42;
                            party.sent.push_back({"sam", 51});
                            party.follow = 1;
                            party.follow_text = "Follow kim to Dry Land?";
                        } else if (mode == "page_card") {
                            party.card_grey.emplace_back(5, "Invite sent: waiting for an answer.");
                        }
                    }
                    online_ui.chat_ask = {};
                    online_ui.party_ask = {};
                    online_ui.report_requested = 0;
                }
#endif
                else if (online_ui.chat.active || !online_ui.chat_ask.send.empty() || online_ui.party.active) {
                    online_ui.chat = {};
                    online_ui.chat_ask = {};
                    online_ui.party = {};
                    online_ui.party_ask = {};
                }
                bool online_tab_now = false;
                // (Round I1a, 19.5.4: the F1 menu opens on the Online tab while
                // a world session runs: its Instance page, the status line's View.
                // menu_tab is a one-shot request the tab bar consumes, so it is
                // empty at every opening by the player, whatever tab he chose
                // last; a tab a UI script or DW4_MENU_TAB named is kept.)
                if (show_menu && !menu_shown_before && online && (menu_tab.empty() || menu_tab == "Online")) {
                    menu_tab = "Online";
                    // (From the status window's line, "View: change": the
                    // Instance page with the visibility focused.)
                    online_ui.focus_visibility = instance_line_shown;
                    // (Round I1b, 19.30.6: View while a go-along notice has been
                    // up for half a second focuses its row; earlier the cursor
                    // stays below the box, so a reflexive A starts nothing.)
                    // While the own request waits ("... View: cancel") View
                    // focuses its row, where A cancels.
                    const auto& go_session = online->session();
                    const auto notices = go_session.go_notices(steady_seconds());
                    const auto go_state = go_session.go_state();
                    const bool go_waiting = go_state == dw4::game::online::GoState::asked || go_state == dw4::game::online::GoState::waiting ||
                                            go_state == dw4::game::online::GoState::boss;
                    online_ui.focus_go_id = 0;
                    online_ui.focus_go = false;
                    // (Release 0.2.6: the party invite's notice up for half a
                    // second: its row, A accepts; before that the cursor stays
                    // below, as with a go-along notice.)
                    const auto* party_invite = go_session.party_invite(steady_seconds());
                    online_ui.focus_party = party_invite && !go_waiting && steady_seconds() - party_invite->shown_at >= 0.5;
                    if (go_waiting) {
                        online_ui.focus_go = true;
                        online_ui.focus_go_id = go_session.go_offer_id();
                    } else if (!online_ui.focus_party && !notices.empty() && steady_seconds() - notices.front()->notice_at >= 0.5) {
                        online_ui.focus_go = true;
                        online_ui.focus_go_id = notices.front()->id;
                    }
                    online_ui.focus_below_go = !online_ui.focus_party && !online_ui.focus_go && !online_ui.focus_visibility &&
                                               (!go_session.go_offers().empty() || party_invite);
                    // Reopen on pending invitations and decisions even if a
                    // secondary online page was last visible.
                    if (lobby && (lobby->screen() == dw4::game::online::Screen::friends ||
                                  lobby->screen() == dw4::game::online::Screen::appearance ||
                                  lobby->screen() == dw4::game::online::Screen::quests) &&
                        (party_invite || !go_session.go_offers().empty() || instance_line_shown || online->leave_prompt))
                        lobby->go(dw4::game::online::Screen::playing);
                }
                if (!show_menu && menu_shown_before) {
                    dw4::game::online_menu_closed(online_ui);
                    refresh_options = true;
                }
                menu_shown_before = show_menu;
                // The console menu: opened (the one-shots), closed (its modals
                // lost), and once per pass player 1's buttons and the keys.
                if (show_menu && view.console_menu && !console_open) {
                    console.opened(view, menu_tab, view.menu_section, steady_seconds());
                    menu_tab.clear();
                    view.menu_section.clear();
                    console_open = true;
                } else if (!show_menu && console_open) {
                    console.closed(view);
                    console_open = false;
                    if (console_trace) console_after_close = 3;
                }
                if (!show_menu) view.console_menu = console_default; // (the next opening's style)
                if (show_menu && view.console_menu) {
                    dw4::game::ConsoleInput console_input{dw4::game::player1_menu_keys(view), view.console_keys, steady_seconds()};
                    view.console_keys.clear();
                    console.update(view, console_input);
                    // (Its Online page shows the lobby: its refreshes run, as for the PC's tab.)
                    if (console.page_path().rfind("online", 0) == 0) online_tab_now = true;
                    if (console.classic_requested()) {
                        // (Developer > Classic menu: the PC's F1 menu until it closes.)
                        console.closed(view);
                        console_open = false;
                        view.console_menu = false;
                    }
                } else {
                    view.console_keys.clear();
                }
                // Overhead name tags over the picture, under the menus, and
                // the arrows to team mates clear of every overlay.
                dw4::game::draw_tags(view, scene);
                const auto timed_view = dw4::game::draw_timed_hud(engine, own_slot(), achievements.profile(), timed_previous,
                    view.comfort(&dw4::game::ComfortOptions::lobby_travel),
                    online ? online->session().weekly_target(engine.timed_run().rules.id) : 0);
                dw4::game::report_game_zones(view.zones, engine, dw4::game::hud_frame(scene), view.weapon_window.open(), scene.status_layout);
                if (!title_driver.covering()) dw4::game::draw_attack_warnings(view, scene, engine);
                view.zones.report(dw4::game::HudZone::results, view.results.box(dw4::game::hud_frame(scene)).value_or(dw4::game::HudBox{}));
                if (!title_driver.covering()) dw4::game::draw_combat_meter(view, scene, engine, combat_meter.readout());
                // (Not beside an online question in the middle of the screen.)
                if (online && (online->session().prompt() || online->session().follow_prompt())) view.arrows.reset();
                else dw4::game::draw_team_arrows(view, scene, engine);
                if (trace_labels > 0 && frame % trace_labels == 0) std::printf("[%d] arrows %s\n", frame, view.arrows.trace().c_str());
                // The second screen's panels (screen2.hpp): this frame's facts
                // (read from the game after its step, presentation only), and
                // their overlay window over the game, the PC's form (Android's
                // while no second screen shows them), off unless [screen2]
                // overlay.
                const auto screen2_lower = dw4::game::screen2_display();
                const bool screen2_on_lower = screen2_lower.surface && settings.screen2_mode == dw4::game::Screen2Mode::automatic;
                dw4::game::Screen2Status screen2_facts;
                dw4::game::Screen2Online screen2_net;
                if (screen2_on_lower || settings.screen2_overlay || lower_panels_test) {
                    screen2_facts = dw4::game::screen2_status(engine, view.labels,
                        online ? online->session().own_slot() : net.active() ? net.local_slot() : 0,
                        view.comfort(&dw4::game::ComfortOptions::technique_values));
                    screen2_facts.gestures = &gesture_ui;
                    screen2_facts.challenge = &timed_view;
                    screen2_net.lobby = lobby.get();
                    screen2_net.live = online ? &room_live : nullptr;
                    screen2_net.chat = &online_ui;
                    if (net.active())
                        screen2_net.direct = "Player " + std::to_string(net.local_slot() + 1) + " of " + std::to_string(net.start().players) +
                                             " (input delay " + std::to_string(net.start().delay) + ")";
                    else if (net.in_lobby())
                        screen2_net.direct = lobby_status;
                }
                screen2_online_shown = false;
                // (Not over the console menu on this screen: it fills the
                // screen, and the panels' window would lie over its rows.)
                const bool console_on_top = show_menu && view.console_menu && !view.menu_on_screen2;
                if (!screen2_on_lower && !console_on_top)
                    screen2_online_shown = dw4::game::draw_screen2_overlay(settings, settings_changed, screen2_facts, screen2_net, view.zones);
                // The F1 menu: in the window, or on the second screen's Menu
                // tab when it was opened there (the same tabs either way).
                const auto draw_f1_menu = [&](bool on_screen2) {
                    if (view.console_menu) {
                        console.draw(view, on_screen2 ? dw4::game::ConsolePlace::lower : dw4::game::ConsolePlace::top);
                        return;
                    }
                    const float scroll_y = menu_scroll_px >= 0 ? menu_scroll_px
                        : menu_scroll_page >= 0 ? float(menu_scroll_page) * menu_scroll_page_height : -1.f;
                    if (!on_screen2) {
                        if (const float s = dw4::game::ui_scale(); s == 1.0f) {
                            const auto display = ImGui::GetIO().DisplaySize;
                            const float width = std::max(200.f, display.x - 16.f);
                            const float height = std::max(200.f, display.y - 16.f);
                            ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(300.f, width), 200.f), ImVec2(width, height));
                            ImGui::SetNextWindowSize(ImVec2(std::min(620.f, width), std::min(560.f, height)), ImGuiCond_FirstUseEver);
                        } else {
                            // (A larger menu size: the window as large as the
                            // display allows, centred, at every opening and when
                            // the size changes; it scrolls inside.)
                            static float sized_for = 0;
                            const ImGuiCond cond = sized_for != s ? ImGuiCond_Always : ImGuiCond_Appearing;
                            sized_for = s;
                            const ImVec2 display = ImGui::GetIO().DisplaySize;
                            const float margin = dw4::game::ui_px(8.0f);
                            const ImVec2 room(std::max(display.x - 2 * margin, 200.0f), std::max(display.y - 2 * margin, 200.0f));
                            ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(room.x, dw4::game::ui_px(300.0f)), std::min(room.y, dw4::game::ui_px(200.0f))), room);
                            ImGui::SetNextWindowSize(ImVec2(std::min(room.x, dw4::game::ui_px(620.0f)), std::min(room.y, dw4::game::ui_px(560.0f))), cond);
                            ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y * 0.5f), cond, ImVec2(0.5f, 0.5f));
                        }
                        if (scroll_y >= 0) ImGui::SetNextWindowScroll(ImVec2(0, scroll_y));
                        ImGui::Begin("DW4 PC (F1)");
                    }
                    // Settings scrolls in the page child. The other tabs still
                    // use the parent window for DW4_MENU_SCROLL.
                    const float window_height = ImGui::GetContentRegionAvail().y;
                    const auto report_scroll = [&](float height) {
                        if (on_screen2 || menu_scroll_page < 0) return;
                        menu_scroll_page_height = height;
                        const float max_y = ImGui::GetScrollMaxY();
                        const int last = menu_scroll_page_height > 0 ? int(std::ceil(max_y / menu_scroll_page_height - 1e-3f)) : 0;
                        const std::string line = "menu-scroll: page " + std::to_string(menu_scroll_page) + " of " + std::to_string(last);
                        if (line != menu_scroll_logged) {
                            menu_scroll_logged = line;
                            std::cout << line << std::endl;
                        }
                    };
                    if (ImGui::BeginTabBar("menu")) {
                    if (ImGui::BeginTabItem("Settings", nullptr, tab_flags("Settings"))) {
                        using Page = dw4::game::SettingsPage;
                        const auto page = dw4::game::begin_settings_page(view, scroll_y);
                        report_scroll(ImGui::GetWindowHeight() - 2 * ImGui::GetStyle().WindowPadding.y);
                        if (page == Page::general) {
                            int preset = f1.preset_index();
                            dw4::game::settings_label("Preset");
                            if (ImGui::Combo("##preset", &preset, dw4::game::menu::kPresetNames, 3) && preset < 2)
                                f1.apply_preset(preset == 1);
                            if (offline_blocked())
                                dw4::game::settings_help("Presets change graphics, the intro and available Play options. Locked settings are kept.");
                            else
                                dw4::game::settings_help("Original restores GameCube graphics, intro, loading times, EXP, damage and Play settings, and turns off randomization. "
                                                         "Modernized enables widescreen, smoother motion, fast loading and new play rules.");
                            for (const auto& note : f1.preset_notes()) ImGui::TextColored(ImVec4(1, 0.75f, 0.4f, 1), "%s", note.text.c_str());
                            int loading = f1.loading_fast() ? 1 : 0;
                            ImGui::BeginDisabled(network_game());
                            dw4::game::settings_label("Loading");
                            if (ImGui::Combo("##loading", &loading, dw4::game::menu::kLoadingNames, 2)) f1.set_loading(loading == 1);
                            ImGui::EndDisabled();
                            if (net.active()) ImGui::TextDisabled("On LAN, the host chooses loading times.");
                            else if (online) ImGui::TextDisabled("Online always loads fast.");
                            else dw4::game::settings_help("Fast skips the GameCube loading delays from the next stage change.");
                            bool skip = settings.skip_intro;
                            if (ImGui::Checkbox("Skip intro at startup", &skip))
                                dw4::game::ops::set_skip_intro(dw4::game::host_ops(view), skip);
                            ImGui::BeginDisabled(network_game());
                            bool pause = !network_game() && settings.pause_in_menu;
                            if (ImGui::Checkbox("Pause while this menu is open", &pause))
                                dw4::game::ops::set_pause_in_menu(dw4::game::host_ops(view), pause);
                            bool unfocused = !network_game() && settings.pause_unfocused;
                            if (ImGui::Checkbox("Pause when unfocused", &unfocused))
                                dw4::game::ops::set_pause_unfocused(dw4::game::host_ops(view), unfocused);
                            ImGui::EndDisabled();
                            if (network_game()) ImGui::TextDisabled("F1 and focus changes only pause offline games.");
                            ImGui::SeparatorText("Game text");
                            // The game text's language (docs/L10N.md): English and
                            // the language packs in lang/, each named in its own
                            // language; it changes at once (between two steps).
                            const auto& entries = languages.entries();
                            std::size_t current = 0;
                            for (std::size_t i = 0; i < entries.size(); ++i)
                                if (entries[i].code == languages.selected()) current = i;
                            // (A pack without its game.tsv swaps pictures only.)
                            ImGui::BeginDisabled(!languages.has_packs());
                            dw4::game::settings_label("Language");
                            if (ImGui::BeginCombo("##language", entries[current].menu_label().c_str())) {
                                for (std::size_t i = 0; i < entries.size(); ++i) {
                                    ImGui::PushID(int(i));
                                    if (ImGui::Selectable(entries[i].menu_label().c_str(), i == current) && i != current) f1.select_language(entries[i].code);
                                    ImGui::PopID();
                                }
                                ImGui::EndCombo();
                            }
                            ImGui::EndDisabled();
                            if (!languages.has_packs())
                                dw4::game::settings_help("Install language packs in lang/<code>/ next to the game.");
                            else if (languages.selected() != "en")
                                ImGui::TextDisabled(entries[current].texts ? "Port menus stay in English." : "Pictures only. Text stays in English.");
                            // The official German, Spanish and Italian text from the
                            // player's own PAL PlayStation 2 disc (docs/L10N_PS2.md 8).
                            if (f1.pal_import_running()) {
                                if (ImGui::Button("Cancel the import")) f1.pal_import_cancel();
                            } else if (ImGui::Button("Import from a PS2 PAL disc...")) {
                                f1.import_pal();
                            }
                            if (!f1.pal_import_running())
                                dw4::game::settings_help("Import German, Spanish and Italian text from your own European PS2 disc image "
                                                         "(SLES-53405) to data/lang/.");
                            bool import_failed = false;
                            const auto import_status = f1.pal_import_status(&import_failed);
                            const auto outdated = languages.outdated_imports();
                            if (!import_status.empty()) {
                                if (import_failed) ImGui::TextColored(ImVec4(1, 0.45f, 0.4f, 1), "%s", import_status.c_str());
                                else ImGui::TextDisabled("%s", import_status.c_str());
                            } else if (!outdated.empty() && !f1.pal_import_running()) {
                                ImGui::TextColored(ImVec4(1, 0.8f, 0.35f, 1), "%s", outdated.c_str());
                            }
                            if (dw4::engine::travel::offered()) {
                                ImGui::SeparatorText("Lobby");
                                dw4::game::settings_travel_section(view, f1.travel_refusal, f1.open_travel);
                            }
                        } else if (page == Page::play) {
                            dw4::game::settings_play_section(view, online != nullptr, f1.play_shown, f1.play_lock, f1.set_play);
                        } else if (page == Page::display) {
                            dw4::game::settings_display_section(view, offline_blocked());
                        } else if (page == Page::graphics) {
                            dw4::game::TexturePackPanel panel;
                            panel.pack = &texture_pack;
                            panel.folder = settings.texture_pack.empty() ? mods_folder("textures") : settings.texture_pack;
                            panel.reload = reload_pack;
                            panel.loading = pack_loader.busy();
                            dw4::game::settings_graphics_section(view, panel);
                        } else if (page == Page::hud) {
                            dw4::game::settings_hud_section(view);
                            if (view.menu_section == "Screen2") ImGui::SetNextItemOpen(true);
                            dw4::game::settings_screen2_section(settings, settings_changed, view.menu_section);
                        } else if (page == Page::minimap) {
                            dw4::game::settings_map_section(view);
                        } else if (page == Page::audio) {
                            dw4::game::settings_audio_section(view);
                        } else if (page == Page::players) {
                            dw4::game::settings_presence_section(view, discord ? discord->status().c_str() : "off");
                        } else if (page == Page::chat) {
                            dw4::game::settings_chat_section(view);
                        } else if (page == Page::updates) {
                            dw4::game::settings_updates_section(view);
                            ImGui::SeparatorText("Settings file");
                            ImGui::TextDisabled("%s", settings.file.string().c_str());
                        } else if (page == Page::states) {
#ifndef SDL_PLATFORM_ANDROID
                            ImGui::TextDisabled("F5 saves state 1. F9 loads it.");
#endif
                            const auto save_block = f1.can_save();
                            if (!save_block.empty()) ImGui::TextDisabled("%s", save_block.c_str());
                            for (std::size_t slot = 0; slot < f1.state_count; ++slot) {
                                ImGui::PushID(int(slot));
                                ImGui::AlignTextToFramePadding();
                                ImGui::Text("Slot %zu", slot + 1);
                                ImGui::SameLine();
                                ImGui::BeginDisabled(!save_block.empty());
                                if (ImGui::Button("Save")) f1.save_state(slot);
                                ImGui::EndDisabled();
                                ImGui::SameLine();
                                const auto load_block = f1.can_load(slot);
                                ImGui::BeginDisabled(!load_block.empty());
                                if (ImGui::Button("Load")) f1.load_state(slot);
                                ImGui::EndDisabled();
                                dw4::game::settings_help(load_block.c_str());
                                const auto text = f1.slot_text(slot);
                                if (text.empty()) {
                                    if (ImGui::GetContentRegionAvail().x > 14 * ImGui::GetFontSize()) ImGui::SameLine();
                                    ImGui::TextDisabled("Empty");
                                } else ImGui::TextDisabled("%s", text.c_str());
                                ImGui::PopID();
                            }
                            ImGui::SeparatorText("Files");
                            ImGui::TextDisabled("States: %s", state_dir.string().c_str());
                            ImGui::TextDisabled("Memory card A: %s", player_store.describe(0).c_str());
                            ImGui::TextDisabled("Use the Saves tab for card B, backups and GameCube imports.");
                        } else if (page == Page::mods) {
                            ImGui::TextDisabled("Mods in %s need a mod.ini. Changes apply at the next start.", mods_root.string().c_str());
                            if (mods.empty()) ImGui::TextDisabled("No mods found.");
                            for (auto& mod : mods) {
                                bool enabled = !settings.disabled_mods.count(mod.id);
                                if (ImGui::Checkbox(("##mod" + mod.id).c_str(), &enabled))
                                    dw4::game::ops::set_mod_enabled(dw4::game::host_ops(view), mod.id, enabled);
                                ImGui::SameLine();
                                ImGui::Text("%s %s%s%s (%zu files)", mod.name.c_str(), mod.version.c_str(), mod.author.empty() ? "" : " by ",
                                            mod.author.c_str(), mod.file_count);
                                if (!mod.problem.empty()) {
                                    ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "- %s", mod.problem.c_str());
                                }
                                if (!mod.description.empty()) ImGui::TextDisabled("    %s", mod.description.c_str());
                            }
                        }
                        dw4::game::end_settings_page();
                        ImGui::EndTabItem();
                    } else report_scroll(window_height);
                    // Controls: the detected controllers, the button prompts,
                    // the Nintendo / GameCube layouts and the bindings.
                    if (ImGui::BeginTabItem("Controls", nullptr, tab_flags("Controls"))) {
                        dw4::game::settings_controllers_section(view);
                        dw4::game::settings_keyboard_section(view);
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Gestures", nullptr, tab_flags("Gestures"))) {
                        // The gestures with Play, the wheel's places, the settings (gesture_page.cpp).
                        dw4::game::draw_gesture_page(view, gesture_ui, f1.game_paused());
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Gear", nullptr, tab_flags("Gear"))) {
                        const bool remote = online || net.active() || net.in_lobby();
                        select_gear_folder();
                        gear_page.draw(engine, remote, own_slot(), input_log.size(), gear_log, appearance_page, online.get());
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Saves", nullptr, tab_flags("Saves"))) {
                        auto& tab = saves_tab;
                        const auto now = std::chrono::steady_clock::now();
                        if (now - tab.read_at > std::chrono::seconds(2)) {
                            for (int slot = 0; slot < 2; ++slot) {
                                const auto gci = player_store.read(slot);
                                tab.has_file[std::size_t(slot)] = gci.has_value();
                                tab.boxes[std::size_t(slot)] = gci ? dw4::save::summarize_save(*gci) : std::nullopt;
                            }
                            tab.read_at = now;
                        }
                        ImGui::SeparatorText("Where the save lives");
                        const bool single = player_store.kind() == dw4::save::CardStore::Kind::single_file;
                        bool extra = false;
                        for (int slot = 0; slot < 2; ++slot) {
                            const bool card = slot == 0 || player_store.slot_exists(1) ||
                                              player_card_settings[1].mode == dw4::engine::CardSetting::Mode::inserted;
                            ImGui::TextWrapped("Slot %c: %s%s", slot == 0 ? 'A' : 'B', player_store.describe(slot).c_str(),
                                               !card ? " (no memory card in this slot)" : tab.has_file[std::size_t(slot)] ? "" : " (no save yet)");
                            if (const auto& boxes = tab.boxes[std::size_t(slot)])
                                for (std::size_t i = 0; i < boxes->size(); ++i) {
                                    ImGui::TextDisabled("    Box %zu: %s", i + 1, dw4::save::describe_box((*boxes)[i]).c_str());
                                    extra = extra || (*boxes)[i].extra;
                                }
                            else if (tab.has_file[std::size_t(slot)])
                                ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "    The save is damaged (neither data copy passes its check).");
                        }
                        if (extra) ImGui::TextWrapped("%s", dw4::save::kExtraFormNote);
                        ImGui::TextDisabled("Chosen by %s.", dw4::game::why_text(save_choice.why));
                        if (single)
                            ImGui::TextWrapped("Each save keeps the previous file as .bak beside it. The file holds the same bytes as "
                                               "Dolphin's B2-GDJE-NDMWSaveData.gci (rename it to use it there). settings.ini [data] "
                                               "save / save_b move the files; [data] cards = a GCI folder (e.g. Dolphin's GC/USA) "
                                               "plays from that folder instead. Slot B holds a card once its file exists.");
                        for (const auto& note : save_choice.notes) ImGui::TextWrapped("%s", note.c_str());
                        for (const auto& problem : save_choice.problems) {
                            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.6f, 0.4f, 1));
                            ImGui::TextWrapped("%s", problem.c_str());
                            ImGui::PopStyleColor();
                        }
                        if (offline_blocked()) ImGui::TextWrapped("%s", f1.import_refusal().c_str());

                        ImGui::SeparatorText("Import a GameCube save");
                        ImGui::TextWrapped("Dolphin / GCMM .gci, GameShark .gcs, MaxDrive / Action Replay .sav, memory card images "
                                           ".raw / .gcp (Dolphin, Nintendont, card dumps) or a GCI folder.");
                        if (tab.dialog_done.exchange(false)) {
                            std::lock_guard lock(tab.dialog_mutex);
                            std::snprintf(tab.path, sizeof tab.path, "%s", tab.dialog_path.c_str());
                            tab.source.reset();
                        }
                        ImGui::InputText("File or folder", tab.path, sizeof tab.path);
                        ImGui::SameLine();
                        if (ImGui::Button("Browse...")) {
                            static const SDL_DialogFileFilter filters[] = {{"GameCube saves", "gci;gcs;sav;raw;gcp"}, {"All files", "*"}};
                            const SDL_DialogFileCallback callback = [](void* user, const char* const* files, int) {
                                auto* t = static_cast<SavesTab*>(user);
                                if (files && files[0]) {
                                    std::lock_guard lock(t->dialog_mutex);
                                    t->dialog_path = files[0];
                                    t->dialog_done.store(true);
                                }
                            };
                            SDL_ShowOpenFileDialog(callback, &tab, window, filters, 2, nullptr, false);
                        }
                        // DW4_MENU_IMPORT=<file> (test runs): that file's preview at the first menu frame.
                        static bool preview_from_env = options.smoke_frames && std::getenv("DW4_MENU_IMPORT");
                        if (preview_from_env) std::snprintf(tab.path, sizeof tab.path, "%s", std::getenv("DW4_MENU_IMPORT"));
                        if (ImGui::Button("Preview") || std::exchange(preview_from_env, false)) {
                            std::string error;
                            tab.source = dw4::game::read_import_source(tab.path, error);
                            tab.message = tab.source ? std::string() : "Cannot import: " + error;
                            tab.chosen = {};
                            tab.into = {0, 1, 2, 3};
                            if (tab.source)
                                if (const auto boxes = dw4::save::summarize_save(tab.source->gci))
                                    for (std::size_t i = 0; i < boxes->size(); ++i) tab.chosen[i] = (*boxes)[i].used;
                        }
                        if (tab.source) {
                            const auto saved = dw4::save::save_time_text(tab.source->gci);
                            ImGui::TextWrapped("%s - %s%s%s", tab.source->container.c_str(), tab.source->detail.c_str(),
                                               saved.empty() ? "" : ", saved ", saved.c_str());
                            const auto boxes = dw4::save::summarize_save(tab.source->gci);
                            static const char* box_names[] = {"Box 1", "Box 2", "Box 3", "Box 4"};
                            for (std::size_t i = 0; boxes && i < boxes->size(); ++i) {
                                ImGui::PushID(int(i));
                                ImGui::Checkbox("##take", &tab.chosen[i]);
                                ImGui::SameLine();
                                ImGui::Text("Box %zu", i + 1);
                                ImGui::SameLine();
                                // The target box beside the box it takes.
                                ImGui::BeginDisabled(!tab.chosen[i]);
                                ImGui::SetNextItemWidth(dw4::game::ui_px(80));
                                ImGui::Combo("##into", &tab.into[i], box_names, 4);
                                ImGui::EndDisabled();
                                ImGui::SameLine();
                                ImGui::PushTextWrapPos(0.0f);
                                ImGui::TextUnformatted(dw4::save::describe_box((*boxes)[i]).c_str());
                                ImGui::PopTextWrapPos();
                                ImGui::PopID();
                            }
                            static const char* slots[] = {"Slot A", "Slot B"};
                            ImGui::SetNextItemWidth(dw4::game::ui_px(120));
                            ImGui::Combo("Into the save of", &tab.slot, slots, 2);
                            std::vector<dw4::save::BoxMove> moves;
                            bool clash = false;
                            for (int i = 0; i < 4; ++i)
                                if (tab.chosen[std::size_t(i)]) {
                                    for (const auto& m : moves) clash = clash || m.to == tab.into[std::size_t(i)];
                                    moves.push_back({i, tab.into[std::size_t(i)]});
                                }
                            if (clash) ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "Two boxes go into the same box.");
                            auto run_import = [&](const std::vector<dw4::save::BoxMove>& chosen) {
                                if (offline_blocked()) return;
                                const auto outcome = dw4::game::import_save(player_store, tab.slot, *tab.source, chosen);
                                tab.message = outcome.message;
                                engine.log(outcome.message);
                                tab.read_at = {};
                            };
                            ImGui::BeginDisabled(offline_blocked() || moves.empty() || clash);
                            if (ImGui::Button("Import the chosen boxes")) run_import(moves);
                            ImGui::EndDisabled();
                            ImGui::SameLine();
                            ImGui::BeginDisabled(offline_blocked());
                            if (ImGui::Button("Replace the whole save")) run_import({});
                            ImGui::EndDisabled();
                            ImGui::PushTextWrapPos(0.0f);
                            ImGui::TextDisabled("The current save is copied to %s first.",
                                                dw4::save::backup_folder(player_store).generic_string().c_str());
                            ImGui::TextDisabled("The game reads the card again at the next Call Digimon or save room visit.");
                            ImGui::PopTextWrapPos();
                        }
                        if (!tab.message.empty()) ImGui::TextWrapped("%s", tab.message.c_str());
                        cloud_panel.draw(player_store, f1.cloud_available());
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Online", nullptr, tab_flags("Online"))) {
                        // The account and room screens (online_ui.hpp); a LAN
                        // game (the LAN page below, --host / --join) shows the
                        // LAN page instead: online play and LAN never together.
                        online_tab_now = true;
                        const bool online_font = body_font && (lobby || online || online_ui.chat.active);
                        if (online_font) ImGui::PushFont(body_font, 16.0f);
                        const bool review_rules = online_ui.party.asking_rules();
                        if (review_rules) {
                            dw4::game::draw_party_section(online_ui);
                        } else if (net.active() || net.in_lobby()) {
                            ImGui::SeparatorText(dw4::game::lan::kTitle);
                            dw4::game::draw_lan_page(lan_page, lan_facts(), online_ui);
                        } else if (lobby) {
                            if (!lobby->opened()) lobby->open();
                            dw4::game::draw_online_screens(*lobby, online_ui, online ? &room_live : nullptr);
                        } else if (online) {
                            const auto& room = online->room();
                            ImGui::Text("The world as %s (instance %u)", room.account.c_str(), online->session().wid());
                            ImGui::Text("Instance %u, slot %d, %s, input delay %d", online->session().inst(), online->session().own_slot() + 1,
                                        dw4::game::online::mode_name(online->session().mode()), online->session().delay());
                            if (auto* character = online->character()) ImGui::TextDisabled("%s", character->status_text().c_str());
                            ImGui::TextDisabled("%s", online->story_line().c_str());
                            if (online->leave_prompt) ImGui::TextColored(ImVec4(1, 0.85f, 0.3f, 1), "Go offline?");
                            if (ImGui::Button("Go offline")) leave_room();
                            if (online->leave_prompt && ImGui::Button("Stay")) online->leave_prompt = false;
                        }
                        // CH4: the Chat section (the log, the card, the channel,
                        // Write, the quick phrases) while a world session runs.
                        // P2: the Party section above it (the chat design 6).
                        if (!review_rules) {
                            if (online_ui.party.active) dw4::game::draw_party_section(online_ui);
                            dw4::game::draw_chat_section(online_ui); // (without a session: closes what one left open)
                        }
                        if (online_font) ImGui::PopFont();
                        // The LAN page under the online screens (offline): a
                        // header, closed until opened (DW4_MENU_EXPAND opens it,
                        // DW4_MENU_SECTION=LAN opens it and scrolls to it).
                        if (!net.active() && !net.in_lobby() && !online) {
                            ImGui::Spacing();
                            const bool lan_section = view.menu_section == "LAN";
                            if (lan_section) ImGui::SetNextItemOpen(true);
                            if (ImGui::CollapsingHeader(dw4::game::lan::kTitle, dw4::game::f1_tree_flags(0))) {
                                if (lan_section) {
                                    ImGui::SetScrollHereY(0.0f);
                                    view.menu_section.clear();
                                }
                                dw4::game::draw_lan_page(lan_page, lan_facts(), online_ui);
                            }
                        }
                        // The connection of a room session (round 62): what the
                        // indicator shows, with the details to report a lag.
                        if (online) {
                            const auto& session = online->session();
                            const auto& net = session.net();
                            const auto& recent = session.stats().recent();
                            const auto& delayed = session.stats().delayed_total();
                            const bool playing = session.mode() == dw4::game::online::Mode::sealed;
                            const auto quality = dw4::game::online::link_quality(playing ? recent.input_ticks(session.delay()) : 0, net.network_rtt_ms(), recent.drop_rate(),
                                                                                 session.overlay(steady_seconds()).waiting_for_server);
                            ImGui::SeparatorText("Connection");
                            const ImVec4 colour = quality == dw4::game::online::LinkQuality::good   ? ImVec4(0.45f, 0.9f, 0.45f, 1)
                                                  : quality == dw4::game::online::LinkQuality::fair ? ImVec4(1.0f, 0.85f, 0.3f, 1)
                                                                                                    : ImVec4(1.0f, 0.4f, 0.4f, 1);
                            // (Wrapped: the lines are longer than the menu is wide; round 62 review.)
                            const auto dim = [](const char* format, auto... args) {
                                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                                ImGui::TextWrapped(format, args...);
                                ImGui::PopStyleColor();
                            };
                            ImGui::TextColored(colour, "Link: %s", dw4::game::online::link_quality_name(quality));
                            if (net.rtt_ms >= 0 && net.from_relay)
                                ImGui::TextWrapped("Ping (network round trip to the server): %.0f ms. The server measures %.0f ms (spread %d ms): that "
                                                   "includes about %.0f ms of waiting for this game's next picture.",
                                                   net.network_rtt_ms(), net.rtt_ms, int(net.rtt_spread_ms), std::max(0.0, net.pass_wait_ms));
                            else if (net.rtt_ms >= 0)
                                ImGui::TextWrapped("Ping (network round trip to the server): %.0f ms (TCP estimate)", net.rtt_ms);
                            else
                                dim("Ping: not measured yet");
                            ImGui::TextWrapped("%s", session.delay_details().c_str());
                            if (recent.samples)
                                ImGui::TextWrapped("Your inputs, last seconds: %.0f ms until they run (max %.0f); %.1f %% came too late for the server.",
                                                   recent.exec_avg() * 1000.0, recent.exec_max * 1000.0, recent.drop_rate() * 100.0);
                            if (net.from_relay && net.sealed)
                                ImGui::TextWrapped("Server: %llu of your inputs filled in, %llu late, of %llu in this stage.",
                                                   static_cast<unsigned long long>(net.filled), static_cast<unsigned long long>(net.late),
                                                   static_cast<unsigned long long>(net.sealed));
                            dim("Session: %llu inputs with others, latency avg %.0f ms; %d reconnects, %d resyncs, %zu stalls caught up.",
                                static_cast<unsigned long long>(delayed.samples), delayed.exec_avg() * 1000.0, net.reconnects, net.resyncs,
                                session.backlog_runs());
                            if (online->log().is_open()) {
                                const auto log_path = online->log().path();
                                dim("When online play lags, send this file (it holds no password):");
                                ImGui::TextWrapped("%s", log_path.string().c_str());
                                if (ImGui::Button("Copy path")) ImGui::SetClipboardText(log_path.string().c_str());
                                ImGui::SameLine();
                                if (ImGui::Button("Open folder")) {
                                    // A file:/// URL of the folder, UTF-8 percent-encoded (spaces, non-ASCII names).
                                    std::string url = "file:///";
                                    const auto folder = log_path.parent_path().generic_u8string();
                                    for (const auto c : folder) {
                                        const auto b = static_cast<unsigned char>(c);
                                        if (std::isalnum(b) || b == '/' || b == ':' || b == '.' || b == '_' || b == '-' || b == '~') {
                                            url += char(b);
                                        } else {
                                            char hex[4];
                                            std::snprintf(hex, sizeof hex, "%%%02X", unsigned(b));
                                            url += hex;
                                        }
                                    }
                                    SDL_OpenURL(url.c_str());
                                }
                            }
                        }
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Cheats", nullptr, tab_flags("Cheats"))) {
                        ImGui::TextWrapped("Optional cheats for this session. They change the original game; what they "
                                           "give (levels, bits) stays in saves.");
                        // (A copy for the boxes: only a change goes into the engine.)
                        auto cheats = engine.cheats();
                        // Online, the old direct connection or a room (SEAMLESS.md
                        // 9.1.10): the controls disabled, the player buttons hidden
                        // (the engine keeps the cheats off in a room, Engine::step).
                        const bool cheats_online = offline_blocked();
                        if (online) ImGui::TextColored(ImVec4(1, 0.75f, 0.4f, 1), "Cheats are off online.");
                        else if (cheats_online) ImGui::TextDisabled("Set gameplay modifiers before starting or joining a LAN game.");
                        ImGui::BeginDisabled(cheats_online);
                        bool cheats_changed = ImGui::Checkbox("God mode (players lose no HP)", &cheats.god);
                        cheats_changed |= ImGui::Checkbox("Infinite MP", &cheats.infinite_mp);
                        cheats_changed |= ImGui::Checkbox("One-hit defeats (player hits)", &cheats.one_hit);
                        if (cheats_changed) {
                            DW4_ENGINE_WRITE(engine);
                            engine.cheats() = cheats;
                        }
                        ImGui::SeparatorText("Rebalancing (saved; 100% is the original)");
                        bool gameplay_changed = false;
                        gameplay_changed |= ImGui::SliderInt("EXP from enemies", &settings.exp_rate, 10, 1000, "%d%%");
                        gameplay_changed |= ImGui::SliderInt("Damage of your hits", &settings.damage_dealt, 10, 1000, "%d%%");
                        gameplay_changed |= ImGui::SliderInt("Damage enemies do", &settings.damage_taken, 10, 1000, "%d%%");
                        ImGui::SeparatorText("Randomizer");
                        // What the running game plays (the bond of player 1's save,
                        // the host's online), then the settings new games bind.
                        {
                            const ImVec4 lit(1, 0.75f, 0.4f, 1);
                            ImGui::PushTextWrapPos(0.0f);
                            if (net.active()) {
                                ImGui::Text("This session: %s (the host's).",
                                            dw4::game::describe_randomizer(dw4::game::randomizer_from_cheats(engine.cheats())).c_str());
                            } else if (randomizer_unique != 0 && randomizer_bound) {
                                const std::string who = randomizer_name.empty() ? "This save" : "This save (" + randomizer_name + ")";
                                if (randomizer_bound->active())
                                    ImGui::TextColored(lit, "%s plays %s.", who.c_str(), dw4::game::describe_randomizer(*randomizer_bound).c_str());
                                else
                                    ImGui::Text("%s plays the original game.", who.c_str());
                            } else {
                                ImGui::TextDisabled("No save in play: a new game binds the settings below to its save.");
                            }
                            ImGui::PopTextWrapPos();
                            // (f1.randomizer_can_*: the console menu's rows ask the same.)
                            const bool can_unbind = f1.randomizer_can_unbind();
                            if (can_unbind && ImGui::Button("Play this save without the randomizer")) {
                                f1.randomizer_unbind();
                                gameplay_changed = true;
                            }
                            if (f1.randomizer_can_bind()) {
                                if (can_unbind) ImGui::SameLine();
                                if (ImGui::Button("Bind the settings below to this save")) {
                                    f1.randomizer_bind();
                                    gameplay_changed = true;
                                }
                            }
                        }
                        ImGui::SeparatorText("Settings for new games (saved; seed 0 is off)");
                        for (bool full : {false, true}) {
                            if (full) ImGui::SameLine();
                            if (ImGui::Button(full ? "Randomizer: Full" : "Randomizer: Light")) {
                                if (!settings.rand_seed) f1.randomizer_new_seed();
                                settings.randomizer_preset(full);
                                gameplay_changed = true;
                            }
                        }
                        ImGui::SameLine();
                        if (ImGui::Button("Randomizer: Chaos")) {
                            if (!settings.rand_seed) f1.randomizer_new_seed();
                            settings.randomizer_preset(true);
                            settings.rand_enemies = 1;
                            gameplay_changed = true;
                        }
                        static char random_code[16]{};
                        ImGui::InputText("Shared code", random_code, sizeof random_code);
                        ImGui::SameLine();
                        ImGui::BeginDisabled(!dw4::engine::randomizer::parse_code(random_code));
                        if (ImGui::Button("Apply code")) gameplay_changed |= settings.import_randomizer(random_code);
                        ImGui::EndDisabled();
                        if (const auto code = settings.randomizer_code(); !code.empty()) ImGui::Text("Share code: %s", code.c_str());
                        int seed = int(settings.rand_seed & 0x7FFFFFFF);
                        if (ImGui::InputInt("Seed", &seed)) {
                            settings.rand_seed = std::uint32_t(std::max(0, seed));
                            gameplay_changed = true;
                        }
                        ImGui::SameLine();
                        if (ImGui::Button("New seed")) {
                            f1.randomizer_new_seed();
                            gameplay_changed = true;
                        }
                        gameplay_changed |= ImGui::Checkbox("Loot per place", &settings.rand_drops);
                        gameplay_changed |= ImGui::Checkbox("Start weapons", &settings.rand_start_weapon);
                        gameplay_changed |= ImGui::Combo("Enemies", &settings.rand_enemies, dw4::game::menu::kEnemyModeNames, 3);
                        gameplay_changed |= ImGui::Combo("Loading zones", &settings.rand_zones, dw4::game::menu::kZoneModeNames, 2);
                        for (const auto& extra : dw4::game::kRandomizerExtras)
                            gameplay_changed |= ImGui::CheckboxFlags(extra.name, &settings.rand_extras, extra.mask);
                        ImGui::PushTextWrapPos(0.0f);
                        ImGui::TextDisabled("Light gives each place its own loot of equal strength, changes enemies by wave and rolls "
                                            "three start weapons for a new character. Full adds dungeon entrances. Enemies become other "
                                            "Digimon with the original enemy's strength, EXP and drops; bosses and story fights stay. "
                                            "The dungeon entrances of an area are shuffled among the area's dungeons (an entrance may "
                                            "keep its own). Only a new game binds these settings to its save (saves/randomizer.ini, "
                                            "spoiler log beside it); a save from before keeps playing the original game until you "
                                            "bind the settings to it above.");
                        ImGui::PopTextWrapPos();
                        if (gameplay_changed) f1.gameplay_changed(); // (offline only)
                        ImGui::EndDisabled();
                        if (net.active()) ImGui::TextDisabled("On LAN, the host's settings apply.");
                        if (auto* sys = engine.get<dw4::engine::GameSystem>(); sys && !cheats_online) {
                            for (int slot = 0; slot < 4; ++slot) {
                                auto& player = sys->players[std::size_t(slot)];
                                if (!player.joined || !player.stats.ready) continue;
                                ImGui::PushID(slot);
                                ImGui::SeparatorText(("Player " + std::to_string(slot + 1)).c_str());
                                ImGui::Text("Level %d  HP %d/%d  MP %d/%d  Bits %d", player.stats.level, player.hp, player.max_hp,
                                            player.mp, player.max_mp, player.bits);
                                if (ImGui::Button("Refill HP/MP")) f1.cheat_refill(slot);
                                ImGui::SameLine();
                                if (ImGui::Button("+1 level")) f1.cheat_levels(slot, 1);
                                ImGui::SameLine();
                                if (ImGui::Button("+10 levels")) f1.cheat_levels(slot, 10);
                                ImGui::SameLine();
                                if (ImGui::Button("+100,000 bits")) f1.cheat_bits(slot, 100000);
                                ImGui::PopID();
                            }
                        }
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Achievements", nullptr, tab_flags("Achievements"))) {
                        const auto& profile = achievements.profile();
                        const auto all = dw4::game::achievement_count(profile);
                        ImGui::Text("%zu of %zu unlocked", all.done, all.total);
                        if (const auto random = dw4::game::achievement_randomizer_count(profile)) {
                            ImGui::SameLine();
                            ImGui::TextDisabled("(randomizer runs: %zu)", random);
                        }
                        const std::int64_t minutes = dw4::game::menu_still() ? 0 : profile.stat("play_minutes");
                        ImGui::TextDisabled("In-game time %lld h %02lld min (without loading).", (long long)(minutes / 60), (long long)(minutes % 60));
                        if (!achievements_on()) ImGui::TextColored(ImVec4(1, 0.7f, 0.4f, 1), "Achievements are switched off (Settings).");
                        else if (last_gate != dw4::game::AchievementGate::open)
                            ImGui::TextColored(ImVec4(1, 0.7f, 0.4f, 1), "%s", dw4::game::achievement_gate_text(last_gate));
                        ImGui::PushTextWrapPos(0.0f);
                        ImGui::TextDisabled("Offline achievements stay on %s (%s). Cheats, rebalancing and a save state loaded in "
                                            "the running stage pause them; runs with the randomizer count separately. %s",
                                            dw4::game::kThisMachine, profile_path.empty() ? "not saved" : profile_path.string().c_str(),
                                            std::string(dw4::game::kOnlineAchievementAbout).c_str());
                        ImGui::PopTextWrapPos();
                        dw4::game::draw_results_list(view, f1);
                        for (int category = 0; category <= int(dw4::game::AchievementCategory::multiplayer); ++category) {
                            const auto cat = dw4::game::AchievementCategory(category);
                            const auto count = dw4::game::achievement_count(profile, cat);
                            const std::string header = std::string(dw4::game::achievement_category_name(cat)) + " (" + std::to_string(count.done) + "/" +
                                                       std::to_string(count.total) + ")###cat" + std::to_string(category);
                            if (!ImGui::CollapsingHeader(header.c_str(), dw4::game::f1_tree_flags())) continue;
                            const auto lines = dw4::game::achievement_lines(profile, cat);
                            // The right column takes what its widest words need ("750,000 / 1,000,000"), so no bar cuts its numbers.
                            float right_width = 0;
                            for (const auto& line : lines) {
                                float width = ImGui::CalcTextSize(line.right.c_str()).x;
                                if (!line.randomizer.empty()) width = std::max(width, ImGui::CalcTextSize(("(randomizer " + line.randomizer + ")").c_str()).x);
                                right_width = std::max(right_width, width);
                            }
                            right_width += ImGui::GetStyle().FramePadding.x * 2.0f + ImGui::GetStyle().ItemInnerSpacing.x * 2.0f;
                            if (!ImGui::BeginTable(("ach" + std::to_string(category)).c_str(), 3, ImGuiTableFlags_SizingStretchProp)) continue;
                            ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 2.0f);
                            ImGui::TableSetupColumn("text", ImGuiTableColumnFlags_WidthStretch, 3.0f);
                            ImGui::TableSetupColumn("state", ImGuiTableColumnFlags_WidthFixed, right_width);
                            for (const auto& line : lines) {
                                ImGui::TableNextRow();
                                ImGui::TableNextColumn();
                                ImGui::PushStyleColor(ImGuiCol_Text, line.unlocked ? ImVec4(1.0f, 0.85f, 0.3f, 1) : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                                ImGui::TextWrapped("%s", line.title.c_str());
                                ImGui::PopStyleColor();
                                ImGui::TableNextColumn();
                                if (line.online) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                                ImGui::TextWrapped("%s", line.text.c_str());
                                if (line.online) ImGui::PopStyleColor();
                                ImGui::TableNextColumn();
                                if (line.progress >= 0) ImGui::ProgressBar(line.progress, ImVec2(-1, 0), line.right.c_str());
                                else if (line.unlocked) ImGui::TextUnformatted(line.right.c_str());
                                else ImGui::TextDisabled("%s", line.right.c_str());
                                if (!line.randomizer.empty()) ImGui::TextDisabled("(randomizer %s)", line.randomizer.c_str());
                            }
                            ImGui::EndTable();
                        }
                        ImGui::EndTabItem();
                    }
                    dw4::game::draw_lexicon_tab(view, f1, tab_flags("Lexicon"));
                    if (ImGui::BeginTabItem("Debug", nullptr, tab_flags("Debug"))) {
                    ImGui::Text("Stage: %s  (%s)", engine.stage_name().c_str(), engine.loader_state().c_str());
                    ImGui::Text("Frame %llu  draws %zu  meshes %zu  textures %zu", (unsigned long long)(dw4::game::menu_still() ? 0 : engine.frame()),
                                items.size(), renderer->mesh_count(), dw4::game::menu_still() ? std::size_t(0) : renderer->texture_count());
                    if (!offline_blocked()) {
                        static char stage[64] = "stagis10";
                        ImGui::InputText("##stage", stage, sizeof stage);
                        ImGui::SameLine();
                        if (ImGui::Button("Load stage")) engine.request_stage(stage);
                    }
                    if (auto* models = engine.get<dw4::engine::ModelCtrlManager>()) {
                        if (const auto* p = models->player(0); p && p->node) {
                            const auto& m = p->node->matrix;
                            ImGui::Text("Player 0: %s seq=%s pos=(%.1f, %.1f, %.1f) ctrl=%d mode=%d ground=%d", p->info_name.c_str(),
                                        p->seq_name.c_str(), m(3, 0), m(3, 1), m(3, 2), p->control_enabled ? 1 : 0, p->ctrl_mode,
                                        p->on_ground ? 1 : 0);
                        }
                    }
                    if (ImGui::CollapsingHeader("Unimplemented original behavior", dw4::game::f1_tree_flags(ImGuiTreeNodeFlags_DefaultOpen))) {
                        for (const auto& note : engine.notes()) ImGui::BulletText("%s (x%zu)", note.text.c_str(), note.count);
                    }
                    if (ImGui::CollapsingHeader("Demo scripts", dw4::game::f1_tree_flags())) {
                        for (const auto& line : engine.demo().describe()) ImGui::TextUnformatted(line.c_str());
                    }
                    if (ImGui::CollapsingHeader("Log", dw4::game::f1_tree_flags())) {
                        for (const auto& line : engine.log_lines()) ImGui::TextUnformatted(line.c_str());
                    }
                    ImGui::EndTabItem();
                    }
                    ImGui::EndTabBar();
                    }
                    if (!on_screen2) ImGui::End();
                };
                if (show_menu && !view.menu_on_screen2) {
                    if (menu_lower_test && view.console_menu) {
                        // (DW4_MENU_LOWER: the lower screen's Menu panel in the window, over black.)
                        ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), ImGui::GetIO().DisplaySize, IM_COL32(0, 0, 0, 255));
                        dw4::game::Screen2Menu lower_menu;
                        lower_menu.open = lower_menu.here = lower_menu.own_chrome = true;
                        lower_menu.draw = [&] { console.draw(view, dw4::game::ConsolePlace::lower); };
                        dw4::game::draw_screen2_screen(settings, settings_changed, screen2_facts, screen2_net, lower_menu);
                        if (lower_menu.ask == dw4::game::Screen2Menu::Ask::close) dw4::game::toggle_menu_logged(view, "the second screen");
                    } else {
                        draw_f1_menu(false);
                    }
                } else if (lower_panels_test && !show_menu) {
                    dw4::game::Screen2Menu lower_menu;
                    dw4::game::draw_screen2_screen(settings, settings_changed, screen2_facts, screen2_net, lower_menu);
                    if (lower_menu.ask == dw4::game::Screen2Menu::Ask::open) dw4::game::toggle_menu_logged(view, "the second screen");
                    if (!lower_menu.tab.empty()) menu_tab = lower_menu.tab;
                }
                online_tab_shown = show_menu && online_tab_now;
                // The online screens over the title (its menu's third entry
                // opens them; a room started from them shows there until Play).
                if (online_ui.stay_requested) {
                    // ("Stay" answered B + X + START's "Leave room?".)
                    online_ui.stay_requested = false;
                    if (online && online->leave_prompt) {
                        online->leave_prompt = false;
                        std::cout << "online: leave prompt closed (Stay) at frame " << frame << '\n';
                    }
                }
                // The Instance page's choices (19.5.4): the host's visibility
                // (INSTANCE_OP) and *Leave instance* (INTENT leave).
                if (online_ui.visibility_requested >= 0) {
                    if (online) online->session().set_visibility(dw4::game::online::wire::Visibility(online_ui.visibility_requested));
                    online_ui.visibility_requested = -1;
                }
                // The player card's *Remove* and *Report* (round I1b, 19.6.6, 19.16).
                if (online_ui.remove_requested != 0) {
                    if (online && online->session().remove_member(online_ui.remove_requested))
                        std::cout << "online: remove member " << online_ui.remove_requested << " at frame " << frame << '\n';
                    online_ui.remove_requested = 0;
                }
                if (online_ui.report_requested != 0) {
                    if (online && online->session().report(online_ui.report_requested,
                                                           dw4::game::online::wire::ReportReason(std::clamp(online_ui.report_reason_requested, 1, 5))))
                        std::cout << "online: report member " << online_ui.report_requested << " at frame " << frame << '\n';
                    online_ui.report_requested = 0;
                    online_ui.report_reason_requested = 0;
                }
                if (online_ui.leave_instance_requested) {
                    online_ui.leave_instance_requested = false;
                    if (online && online->session().leave_instance())
                        std::cout << "online: leave instance at frame " << frame
                                  << (online->session().leave_pending() ? " (kept until the INTENT can go)" : "") << '\n';
                }
                // Round I1b (19.30.6): A on a *Go along* row (the menu closes:
                // nothing has left yet), A on the own waiting row, B in the box.
                if (online_ui.go_requested) {
                    if (online && online->session().go_along(std::uint16_t(online_ui.go_requested))) {
                        std::cout << "online: go along (offer " << online_ui.go_requested << ") at frame " << frame << '\n';
                        online_ui.close_requested = true;
                    }
                    online_ui.go_requested = 0;
                }
                if (online_ui.go_cancel_requested) {
                    online_ui.go_cancel_requested = false;
                    if (online && online->session().cancel_go_along()) std::cout << "online: go along cancelled at frame " << frame << '\n';
                }
                if (online_ui.go_closed) {
                    if (online) online->session().close_go_notices(std::uint16_t(online_ui.go_closed));
                    online_ui.go_closed = 0;
                }
                // Release 0.2.6: the *Party invite* box's A / B (the shown invite only).
                if (online_ui.party_answer) {
                    if (online) {
                        auto& session = online->session();
                        const auto* invite = session.party_invite(steady_seconds());
                        if (invite && invite->id == online_ui.party_answer_id && session.party_answer(online_ui.party_answer == 1, steady_seconds()))
                            std::cout << "online: party invite " << (online_ui.party_answer == 1 ? "accepted" : "declined") << " at frame " << frame << '\n';
                    }
                    online_ui.party_answer = 0;
                    online_ui.party_answer_id = 0;
                }
                if (online_ui.close_requested) {
                    // ("Play" on the playing screen, here or in F1 Online; A on a
                    // Go along row; B in the box.) The game's pad waits until
                    // every button is up: the A or B that closed the menu is
                    // still held, and the game (a swing, a talk) or an open
                    // arrival prompt took it as a press (round I1b's
                    // integration review).
                    online_ui.close_requested = false;
                    pad_latch = true;
                    title_online.active = false;
                    show_menu = false;
                }
                title_online_shown = false;
                if (title_online.active && lobby && !show_menu) {
                    if (!lobby->opened()) lobby->open();
                    dw4::game::draw_title_online(*lobby, online_ui, title_online, online ? &room_live : nullptr, tag_font, body_font);
                    title_online_shown = true;
                    if (title_online.close || online_ui.close_requested) {
                        title_online.active = title_online.close = online_ui.close_requested = false;
                        pad_latch = true;
                    }
                } else if (title_online.active && !lobby) {
                    title_online.active = false;
                }
                // (Under the console menu's header while it fills this screen:
                // 8 u margin, 48 u header, 8 u.)
                const float notice_y = show_menu && view.console_menu && !view.menu_on_screen2 ? dw4::game::ui_px(64) : dw4::game::ui_px(12);
                float state_bottom = -1.0f; // (the state notice's lower edge this frame; -1: none shown)
                if (!state_message.empty() && std::chrono::steady_clock::now() < message_until) {
                    ImGui::SetNextWindowPos(ImVec2(dw4::game::ui_px(12), notice_y));
                    ImGui::SetNextWindowBgAlpha(0.6f);
                    ImGui::Begin("##state", nullptr,
                                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
                    dw4::game::prompt_text(state_message); // ("{B} + {X} + {START}": the controller's pictures)
                    state_bottom = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y;
                    report_window(dw4::game::HudZone::state);
                    ImGui::End();
                }
                // The line under the own status window (19.5.4, presentation
                // only, it takes no game button): the instance's visibility;
                // View opens the F1 menu on the Online tab's Instance page.
                // Above it the level sync's line, also under the window of a
                // guest who is alone on a floor (the original's shared one).
                // Both stand below the menu's help strip, where a page of the
                // menu shows nothing: over the strip they covered button hints
                // and, with large menus, an item's description.
                instance_line_shown = false;
                ImVec2 foot_box(-1.0f, -1.0f); // (the box's upper left corner this frame; -1: none shown)
                if (online && online->session().in_instance() && !show_menu) {
                    const auto* windows = engine.get<dw4::engine::SubWindowManager>();
                    const auto& session = online->session();
                    const bool own_window = windows && windows->own_window_open(session.own_slot());
                    std::string level_line;
                    if (const auto* sys = engine.get<dw4::engine::GameSystem>(); sys && (own_window || (windows && windows->shared_window_open())))
                        level_line = dw4::game::level_sync_line(engine.get<dw4::engine::DatabaseManager>(), sys->players[std::size_t(std::clamp(session.own_slot(), 0, 3))]);
                    if (own_window || !level_line.empty()) {
                        static const char* kVisibility[] = {"Public", "Friends", "Private"};
                        int vis = 0;
                        if (const auto& info = session.instance(); info && info->wid == session.wid()) vis = std::clamp(int(info->visibility), 0, 2);
                        std::string line = session.is_host() ? std::string("Instance: ") + kVisibility[vis] + "   {MENU} change"
                                                                   : "Instance: " + session.member_name(session.host()) + "'s (" + kVisibility[vis] + ")";
                        if (session.mixed_world()) line += "   Randomizer";
                        const ImVec2 display = ImGui::GetIO().DisplaySize;
                        const auto& style = ImGui::GetStyle();
                        const std::string joined = level_line.empty() ? line : own_window ? level_line + "   " + line : level_line;
                        const float line_h = dw4::game::prompt_text_height();
                        dw4::game::TextSize two; // (none: there is one line only)
                        if (own_window && !level_line.empty())
                            two = {std::max(ImGui::CalcTextSize(level_line.c_str()).x, dw4::game::prompt_text_width(line)),
                                   ImGui::GetTextLineHeight() + style.ItemSpacing.y + line_h};
                        const auto fit = dw4::game::fit_menu_foot(dw4::game::menu_foot(display.x, display.y), style.WindowPadding.x, two,
                                                                  {dw4::game::prompt_text_width(joined), line_h});
                        ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, fit.top), ImGuiCond_Always, ImVec2(0.5f, 0));
                        ImGui::SetNextWindowBgAlpha(0.6f);
                        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(style.WindowPadding.x, fit.pad_y));
                        // (A box may be lower than the style's smallest window.)
                        ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
                        ImGui::Begin("##instance_line", nullptr,
                                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
                        if (fit.two_lines) {
                            ImGui::TextUnformatted(level_line.c_str());
                            dw4::game::prompt_text(line);
                        } else {
                            ImGui::PushFont(nullptr, style.FontSizeBase * fit.font);
                            dw4::game::prompt_text(joined);
                            ImGui::PopFont();
                        }
                        foot_box = ImGui::GetWindowPos();
                        report_window(dw4::game::HudZone::online_lines);
                        ImGui::End();
                        ImGui::PopStyleVar(2);
                        instance_line_shown = own_window;
                    }
                }
                // The host's exit prompt into a hub stage and his gate disk
                // (19.5.4): one more line while guests play in his instance. The
                // exit port's prompt (a stage group of two or more) names its
                // destination; a stage group of one runs the original prompt,
                // whose window (i_zzstchgwb) is up while the own player stands on
                // an exit mat whose script names only hub stages; the gate disk
                // (no prompt: it takes him home at once) while it is under the
                // own disk panel's cursor.
                if (online && online->session().is_host() && online->session().instance_players() > 1) {
                    const int own = engine.view_slot();
                    const auto& prompt = engine.exit_prompt();
                    bool home_line = prompt.active && prompt.owner == own && prompt.asking == prompt.owner &&
                                     dw4::game::online::is_hub_stage(prompt.stage);
                    if (!home_line && !prompt.active) {
                        auto* models = engine.get<dw4::engine::ModelCtrlManager>();
                        auto* mats = engine.get<dw4::engine::MatCtrlManager>();
                        bool window = false;
                        for (int i = 0; models && i < 4 && !window; ++i)
                            if (const auto* ram = models->find("i_zzstchgwb", i); ram && ram->node) window = true;
                        if (window && mats)
                            for (const auto& mat : mats->mat_boxes()) {
                                if (!(mats->players_on(mat.name) & (1u << own))) continue;
                                const std::string key = engine.stage_name() + "/" + mat.name;
                                auto known = exit_mats_home.find(key);
                                if (known == exit_mats_home.end()) {
                                    bool home = false;
                                    engine.for_each_script([&](std::string_view name, std::string_view chunk) {
                                        if (name == mat.name + ".lua" && chunk.find("funcStageChange") != std::string_view::npos &&
                                            dw4::game::online::chunk_leads_home(chunk))
                                            home = true;
                                    });
                                    known = exit_mats_home.emplace(key, home).first;
                                }
                                if (known->second) home_line = true;
                            }
                    }
                    if (!home_line)
                        if (const auto* panels = engine.get<dw4::engine::PanelManager>()) home_line = panels->disk_under_cursor(own) == 8;
                    if (home_line) {
                        const ImVec2 display = ImGui::GetIO().DisplaySize;
                        ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y - dw4::game::ui_px(96)), ImGuiCond_Always, ImVec2(0.5f, 1));
                        ImGui::SetNextWindowBgAlpha(0.6f);
                        ImGui::Begin("##host_exit", nullptr,
                                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
                        ImGui::TextUnformatted("Your guests will return to their lobbies.");
                        report_window(dw4::game::HudZone::online_lines);
                        ImGui::End();
                    }
                }
                // Seamless co-op notices, bottom centre (presentation only):
                // the defeated member's hint, the exit prompt's names.
                // Round I1b: the arrival prompt (19.5.3), in the gate form over the frozen game or on the loading screen.
                // (Its hint line: the keyboard's keys while the keyboard is the
                // device in use, as every other hint of the port; the pad's
                // pictures otherwise. Round I1b's integration review: it asked
                // whether a pad was plugged in.)
                if (online && online->session().prompt() && !online->session().follow_prompt()) {
                    const auto* prompts = dw4::game::ButtonPrompts::active_prompts();
                    const bool keyboard = prompts ? prompts->family() == dw4::game::PadFamily::keyboard : gamepads.empty();
                    dw4::game::draw_arrival_prompt(online->session(), keyboard, settings.other_looks);
                }
                // Protocol 58: "Follow Kim to Dry Land?" over the lobby.
                if (online && online->session().follow_prompt() && !show_menu) {
                    const auto* prompts = dw4::game::ButtonPrompts::active_prompts();
                    const bool keyboard = prompts ? prompts->family() == dw4::game::PadFamily::keyboard : gamepads.empty();
                    const double now_s = steady_seconds();
                    if (const int pressed = dw4::game::draw_follow_prompt(*online->session().follow_prompt(), keyboard, now_s); pressed != 0)
                        online->session().follow_click(pressed == 1, now_s);
                }
#ifdef DW4_ONLINE_DEV
                // (Dev builds: DW4_CHAT_PREVIEW=follow draws it without a session, for its hidden screenshots.)
                else if (const char* preview = std::getenv("DW4_CHAT_PREVIEW"); !online && preview && std::string_view(preview) == "follow") {
                    const dw4::game::online::Session::FollowPrompt sample{1, "kim", "stag0201", 0, 0.0, 12.0, 20.0, true};
                    (void)dw4::game::draw_follow_prompt(sample, false, 0.0);
                }
#endif
                // (Release 0.2.6: online the members by their account names, as their tags; offline and LAN the saves'.)
                const auto& notice_members = labels.slot_members();
                if (const auto lines = dw4::game::online_notices(engine, give_up_held, kGiveUpFrames, notice_members ? &*notice_members : nullptr);
                    !lines.empty()) {
                    const ImVec2 display = ImGui::GetIO().DisplaySize;
                    // (Above the status window's lines while those stand at the lower edge.)
                    const float notices_foot = foot_box.y >= 0.0f ? foot_box.y - dw4::game::ui_px(4) : display.y - dw4::game::ui_px(24);
                    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, notices_foot), ImGuiCond_Always, ImVec2(0.5f, 1));
                    ImGui::SetNextWindowBgAlpha(0.6f);
                    ImGui::Begin("##online", nullptr,
                                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
                    for (const auto& line : lines) dw4::game::prompt_text(line);
                    report_window(dw4::game::HudZone::online_lines);
                    ImGui::End();
                }
                // The network indicator of a room session (round 62), lower
                // left: ping and input delay, coloured by the link's quality.
                // Leave the full-screen menu's controller hints unobstructed.
                if (online && settings.net_indicator && !console_on_top && !online->session().closed()) {
                    const auto& session = online->session();
                    const auto& net = session.net();
                    const bool playing = session.mode() == dw4::game::online::Mode::sealed;
                    const auto overlay_now = session.overlay(steady_seconds());
                    const auto& recent = session.stats().recent();
                    const auto quality = dw4::game::online::link_quality(playing ? recent.input_ticks(session.delay()) : 0, net.network_rtt_ms(),
                                                                         recent.drop_rate(),
                                                                         overlay_now.waiting_for_server || overlay_now.connection_lost);
                    const ImVec4 colour = quality == dw4::game::online::LinkQuality::good   ? ImVec4(0.45f, 0.9f, 0.45f, 1)
                                          : quality == dw4::game::online::LinkQuality::fair ? ImVec4(1.0f, 0.85f, 0.3f, 1)
                                                                                            : ImVec4(1.0f, 0.4f, 0.4f, 1);
                    const ImVec2 display = ImGui::GetIO().DisplaySize;
                    // (The network's round trip: the relay's less the wait for this game's next pass.)
                    std::string text = net.rtt_ms >= 0 ? "Ping " + std::to_string(int(net.network_rtt_ms() + 0.5)) + " ms" : std::string("Ping -");
                    if (playing) {
                        text += recent.samples ? "  Input " + std::to_string(int(recent.exec_avg() * 1000.0 + 0.5)) + " ms" : "  Input -";
                        if (session.rollback_active())
                            text += "  RB " + std::to_string(session.prediction_ticks()) + "/" + std::to_string(session.delay());
                        if (session.direct_enabled() && session.instance_players() > 1)
                            text += session.direct_mask() ? "  Direct" : "  Relay";
                    }
                    // (Lower left, or upper left while the HUD shows the Next LV or
                    // Own LV lines: the first panel's stands there; under a state notice
                    // as tall as it is drawn, and below the quest timer's and
                    // name's column of the 4:3 picture unless the bar beside it
                    // holds the box. Lower left again while a window of the game
                    // fills the picture, unless its lines at the foot reach into
                    // that corner: large menus.)
                    const auto* game_windows = engine.get<dw4::engine::SubWindowManager>();
                    const bool window_open = game_windows && (game_windows->own_window_open(session.own_slot()) || game_windows->shared_window_open());
                    const float box_x = dw4::game::ui_px(12);
                    const float box_w = ImGui::CalcTextSize(text.c_str()).x + ImGui::GetStyle().WindowPadding.x * 2.0f;
                    if (dw4::game::net_indicator_on_top(view.next_level_mode(), engine.online().enabled, dw4::game::any_player_lowered(engine), window_open) ||
                        (foot_box.x >= 0.0f && foot_box.x < box_x + box_w)) {
                        const float wanted = state_bottom >= 0.0f ? state_bottom + dw4::game::ui_px(6) : notice_y;
                        const float box_h = ImGui::GetTextLineHeight() + ImGui::GetStyle().WindowPadding.y * 2.0f;
                        // (Nor on the results after a boss, which reach below the quest's column with three rows or more.)
                        const float top = dw4::game::net_indicator_top_y(display.x, display.y, box_x, box_w, wanted);
                        const float clear = dw4::game::clear_of_results({box_x, top, box_x + box_w, top + box_h}, view.zones.box(dw4::game::HudZone::results),
                                                                        dw4::game::ui_px(6));
                        ImGui::SetNextWindowPos(ImVec2(box_x, clear), ImGuiCond_Always, ImVec2(0, 0));
                    } else {
                        ImGui::SetNextWindowPos(ImVec2(dw4::game::ui_px(12), display.y - dw4::game::ui_px(12)), ImGuiCond_Always, ImVec2(0, 1));
                    }
                    ImGui::SetNextWindowBgAlpha(0.45f);
                    ImGui::Begin("##net", nullptr,
                                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
                    ImGui::TextColored(colour, "%s", text.c_str());
                    report_window(dw4::game::HudZone::connection);
                    ImGui::End();
                }
                // Play's loading screen (19.5.1): the title's Game Start and the
                // box's Call Digimon run behind it (the F1 menu and the toasts
                // stay above it).
                if (title_driver.covering()) {
                    const ImVec2 display = ImGui::GetIO().DisplaySize;
                    auto* backdrop = ImGui::GetBackgroundDrawList();
                    backdrop->AddRectFilled(ImVec2(0, 0), display, IM_COL32(0, 0, 0, 255));
                    const char* entering = "Entering the server...";
                    const ImVec2 size = ImGui::CalcTextSize(entering);
                    backdrop->AddText(ImVec2((display.x - size.x) * 0.5f, (display.y - size.y) * 0.5f), IM_COL32(230, 230, 230, 255), entering);
                }
                // Round I1b (19.30.6): the go-along notices, top centre (they
                // take no game button: View opens the F1 menu on the Instance
                // page), a bar shrinking over their 20 s; the own request's line
                // where the notice was. Also over the F1 menu.
                // Release 0.2.6: the party invite's notice in the same box, also
                // at home ("kim invites you to a party.  {MENU} answer", a bar
                // over its seconds; F1 > Online's *Party invite* answers it).
                if (online) {
                    const auto& session = online->session();
                    const double now_s = steady_seconds();
                    const bool in_instance = session.in_instance();
                    const auto notices = in_instance ? session.go_notices(now_s) : decltype(session.go_notices(now_s)){};
                    const std::string line = in_instance ? session.go_line() : std::string();
                    const auto* party_invite = session.party_invite(now_s);
                    // (Protocol 58: the way to a party member, also at home; F1 > Online's Party section cancels it.)
                    const std::string follow_line = session.follow_line();
                    if (!notices.empty() || !line.empty() || !follow_line.empty() || party_invite) {
                        const ImVec2 display = ImGui::GetIO().DisplaySize;
                        ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, 12), ImGuiCond_Always, ImVec2(0.5f, 0));
                        ImGui::SetNextWindowBgAlpha(0.75f);
                        ImGui::Begin("##go_along", nullptr,
                                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
                        if (!line.empty()) {
                            const auto state = session.go_state();
                            // (The boss fight's wait too: the box's row cancels it, 19.30.6.)
                            const bool cancellable = state == dw4::game::online::GoState::asked || state == dw4::game::online::GoState::waiting ||
                                                     state == dw4::game::online::GoState::boss;
                            // ({MENU}: the F1 menu's button as player 1's device shows it: View / Back / Share / Minus, F1 on
                            // the keyboard; round I1b's integration.)
                            dw4::game::prompt_text(line + (cancellable ? "  {MENU} cancel" : ""));
                        }
                        if (!follow_line.empty())
                            dw4::game::prompt_text(follow_line + (session.follow_request()->cancellable() ? "  {MENU} cancel" : ""));
                        for (const auto* notice : notices) {
                            ImGui::TextUnformatted(session.go_notice_text(*notice).c_str());
                            ImGui::SameLine(0, 24);
                            dw4::game::prompt_text_disabled("{MENU} answer");
                            const float left = float(std::clamp(1.0 - (now_s - notice->notice_at) / std::max(1.0, notice->notice_seconds), 0.0, 1.0));
                            ImGui::ProgressBar(left, ImVec2(-1, 3), "");
                        }
                        if (party_invite) {
                            ImGui::TextUnformatted(dw4::game::online::Session::party_invite_text(*party_invite).c_str());
                            ImGui::SameLine(0, 24);
                            dw4::game::prompt_text_disabled("{MENU} answer");
                            const double span = std::max(1.0, party_invite->until - party_invite->shown_at);
                            ImGui::ProgressBar(float(std::clamp((party_invite->until - now_s) / span, 0.0, 1.0)), ImVec2(-1, 3), "");
                        }
                        report_window(dw4::game::HudZone::group);
                        ImGui::End();
                    }
                }
                // The online chat's box and input line (left, above player 1's
                // status panel) and the /notice (centred, over everything), in
                // the online screens' font (chat_overlay.hpp). Presentation only.
                if (std::exchange(view.preview_chat_layout, false) && show_menu) {
                    view.zones.report(dw4::game::HudZone::chat,
                        dw4::game::ChatOverlay::layout_preview(body_font, settings, steady_seconds(), dw4::game::dual_hud(settings)));
                } else if (online) {
                    const auto& session = online->session();
                    const bool scene = dw4::game::OverheadLabels::hidden(engine, false) || title_driver.covering();
                    chat_overlay.set_lower_chat(dw4::game::screen2_chat_shown());
                    chat_overlay.set_dimmed(gesture_wheel.open());
                    chat_overlay.draw(session.chat_log(), session.chat_label(chat_overlay.line().text()), body_font, settings, scene, steady_seconds(),
                                      dw4::game::dual_hud(settings));
                    view.zones.report(dw4::game::HudZone::chat, chat_overlay.box());
                }
#ifdef DW4_ONLINE_DEV
                // (Dev builds: DW4_CHAT_PREVIEW=idle|typing|notice|faded draws the box
                // with sample lines without a session, for the placement's
                // hidden screenshots; the game state never sees it.)
                else if (const char* preview = std::getenv("DW4_CHAT_PREVIEW"))
                    chat_overlay.preview(preview, body_font, settings, steady_seconds());
#endif
                if (online) {
                    chat_overlay.draw_notice(online->session().chat_log(), body_font, steady_seconds());
                    view.zones.report(dw4::game::HudZone::notice, chat_overlay.notice_box());
                }
                if (touch_visible()) touch.draw(chat_available(), follow.active());
                // The gesture wheel over the chat's box, under the notices ("P2" in
                // its middle while several pads of this machine play).
                if (gesture_wheel.open()) {
                    int joined = 0;
                    if (const auto* sys = engine.get<dw4::engine::GameSystem>())
                        for (const auto& player : sys->players) joined += player.joined ? 1 : 0;
                    dw4::game::draw_gesture_wheel(gesture_wheel, gesture_ui, !online && !net.active() && joined > 1, body_font);
                }
                // Achievement notices, top right.
                // (Each by its own time: a short one does not wait for a long one before it.)
                std::erase_if(toasts, [now = std::chrono::steady_clock::now()](const Toast& toast) { return now > toast.until; });
                if (toasts.empty()) toasts_below = 0;
                if (!toasts.empty()) {
                    const ImVec2 display = ImGui::GetIO().DisplaySize;
                    // Long notices (a save path) wrap instead of running off
                    // the window's left edge.
                    const float wrap = std::min(display.x - dw4::game::ui_px(40.0f), std::max(dw4::game::ui_px(360.0f), display.x * 0.4f));
                    // Below the results after a boss where the two boxes would
                    // overlap, and it stays there until the last one is gone.
                    float toast_y = std::max(toasts_below, notice_y);
                    if (const auto results = view.zones.box(dw4::game::HudZone::results)) {
                        const ImVec2 pad = ImGui::GetStyle().WindowPadding;
                        ImVec2 size(0, -ImGui::GetStyle().ItemSpacing.y);
                        for (const auto& toast : toasts)
                            for (const auto& [text, wide] : {std::pair(&toast.title, 0.0f), std::pair(&toast.text, wrap - pad.x)}) {
                                const ImVec2 line = ImGui::CalcTextSize(text->c_str(), nullptr, false, wide);
                                size = ImVec2(std::max(size.x, line.x), size.y + line.y + ImGui::GetStyle().ItemSpacing.y);
                            }
                        const float right = display.x - dw4::game::ui_px(12);
                        const float top = dw4::game::clear_of_results({right - size.x - 2 * pad.x, toast_y, right, toast_y + size.y + 2 * pad.y}, results,
                                                                      dw4::game::ui_px(6));
                        if (top > toast_y) toasts_below = toast_y = top;
                    }
                    ImGui::SetNextWindowPos(ImVec2(display.x - dw4::game::ui_px(12), toast_y), ImGuiCond_Always, ImVec2(1, 0));
                    ImGui::SetNextWindowBgAlpha(0.75f);
                    ImGui::Begin("##achievements", nullptr,
                                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
                    ImGui::PushTextWrapPos(wrap);
                    for (const auto& toast : toasts) {
                        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1), "%s", toast.title.c_str());
                        // ("Press {START} ...": the controller's picture.)
                        if (toast.text.find('{') != std::string::npos) dw4::game::prompt_text(toast.text);
                        else ImGui::TextUnformatted(toast.text.c_str());
                    }
                    ImGui::PopTextWrapPos();
                    report_window(dw4::game::HudZone::messages);
                    ImGui::End();
                }
                // The menu button for touch (Android), over the fade too.
                const bool rapid_touch = view.touch_ui && (engine.play_rules() & dw4::engine::play_rule::kFightRules) &&
                                         !free_camera && !title_online.active && !chat_overlay.typing() && !field_typing &&
                                         !gesture_wheel.open() && dw4::game::PadHelper::ready_player(engine, own_slot());
                dw4::game::draw_touch_menu_button(view, rapid_touch, touch_visible() && touch.expanded());
                dw4::game::render_ui();

                const bool shoot = (!options.screenshot.empty() &&
                                    ((options.screenshot_frames.empty() && frame == options.smoke_frames) ||
                                     std::find(options.screenshot_frames.begin(), options.screenshot_frames.end(), frame) != options.screenshot_frames.end())) ||
                                   !ui_shot.empty();
                if (shoot) {
                    std::string path = options.screenshot;
                    // (A UI test run's "shot NAME": NAME.bmp beside --screenshot's file.)
                    if (!ui_shot.empty()) {
                        path = (std::filesystem::path(options.screenshot).parent_path() / (ui_shot + ".bmp")).string();
                        ui_shot.clear();
                    } else if (!options.screenshot_frames.empty()) {
                        const auto dot = path.rfind('.');
                        path = path.substr(0, dot) + "_" + std::to_string(frame) + (dot == std::string::npos ? ".bmp" : path.substr(dot));
                    }
                    dw4::game::write_screenshot(path, width, height);
                    std::cout << "screenshot " << path << " at frame " << frame << " stage " << engine.stage_name() << '\n';
                    if (screen2_on_lower) {
                        const auto dot = path.rfind('.');
                        dw4::game::screen2_request_shot(path.substr(0, dot) + "_screen2" + (dot == std::string::npos ? ".bmp" : path.substr(dot)));
                    }
                }
                // DW4_DEV_DUMP / DW4_DEV_IDS: every present of the window,
                // then the same draw list as item numbers (not presented).
                if (dev_dumper && dev.dumping(frame)) {
                    std::vector<std::uint8_t> pixels(dev.pictures ? std::size_t(width * height * 4) : 0);
                    if (dev.pictures) glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                    dev_dumper->picture(dev_present, frame, steps, present_alpha, report_blend && smooth_blending ? &blend_report : nullptr,
                                        engine.stage_name(), width, height, pixels);
                    if (report_blend && dev.ids && dev.pictures) {
                        // (The picture's own list: its own shadow, not the ghost figures'.)
                        renderer->set_shadow(&shadow);
                        renderer->set_id_pass(true);
                        renderer->render(items, camera, clear, screen, wide, width, height);
                        renderer->set_id_pass(false);
                        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                        std::unordered_map<const void*, std::string> files;
                        for (const auto& file : engine.loaded_files())
                            if (file.document) files[file.document.get()] = file.logical_path;
                        dev_dumper->ids(dev_present, width, height, pixels, items, files);
                    }
                }
                ++dev_present;
#ifdef DW4_GHOST_PROBE
                if (probe_report) glFinish(); // (the GPU's work of this pass counts in the pass time)
#endif
                // The sound queue, the swap (the online session notes the present
                // right after it), the frame time (host_view.hpp).
                dw4::game::finish_present(view, engine, [&] {
                    pass_presented = true;
                    if (online) online->session().presented(steady_seconds());
                });
                // The second screen (screen2.hpp): Android's lower screen shown
                // or not ([screen2] mode), then its own frame after the window's
                // swap (its panels, the F1 menu when it was opened there); what
                // its touches asked for. Nothing on the PC.
                dw4::game::screen2_request(settings.screen2_mode == dw4::game::Screen2Mode::automatic);
                if (screen2_on_lower) {
                    dw4::game::Screen2Menu screen2_menu;
                    screen2_menu.open = show_menu;
                    screen2_menu.here = view.menu_on_screen2;
                    screen2_menu.pauses = menu_pauses();
                    screen2_menu.own_chrome = view.console_menu;
                    screen2_menu.draw = [&] { draw_f1_menu(true); };
                    const bool menu_here = show_menu && view.menu_on_screen2;
                    // The F1 menu there draws every pass while the controller
                    // moves through it (and half a second after), else every
                    // other pass as the panels do (a touch draws at once):
                    // its live frame time graph alone would swap the lower
                    // screen every pass, on the game's thread.
                    static auto lower_menu_input = std::chrono::steady_clock::time_point{};
                    const auto lower_now = std::chrono::steady_clock::now();
                    if (menu_here && dw4::game::menu_pad_held(view)) lower_menu_input = lower_now;
                    const bool lower_menu_busy =
                        menu_here && (lower_now - lower_menu_input < std::chrono::milliseconds(500) || (view.console_menu && console.animating()));
                    bool lower_online = false;
                    const bool drawn = dw4::game::screen2_frame(
                        [&] {
                            // (The controller moves through the F1 menu where it shows.)
                            // (The console menu reads the pad itself: no navigation there.)
                            dw4::game::set_menu_navigation(menu_here && !view.console_menu, false);
                            if (menu_here && !view.console_menu) dw4::game::feed_menu_pad(view);
                        },
                        [&] { lower_online = dw4::game::draw_screen2_screen(settings, settings_changed, screen2_facts, screen2_net, screen2_menu); },
                        settings.ui_scale, lower_menu_busy, view.lexicon_pictures.turning());
                    if (drawn) {
                        screen2_online_shown = screen2_online_shown || lower_online;
                        if (menu_here) online_tab_shown = show_menu && online_tab_now;
                    }
                    switch (screen2_menu.ask) {
                    case dw4::game::Screen2Menu::Ask::open:
                        if (!show_menu) dw4::game::toggle_menu(view);
                        view.menu_on_screen2 = true;
                        std::cout << "menu: open (the second screen)\n";
                        break;
                    case dw4::game::Screen2Menu::Ask::move_here:
                        view.menu_on_screen2 = show_menu;
                        std::cout << "menu: moved to the second screen\n";
                        break;
                    case dw4::game::Screen2Menu::Ask::close:
                        // (With the pad's latch: a D-pad Down still held as the menu's cursor is
                        // no fresh press for the lobby, where it opens the fast travel.)
                        if (show_menu) dw4::game::toggle_menu_logged(view, "the second screen");
                        break;
                    case dw4::game::Screen2Menu::Ask::none: break;
                    }
                    if (!screen2_menu.tab.empty()) {
                        menu_tab = screen2_menu.tab;
                        if (view.console_menu && show_menu && console_open && screen2_menu.tab == "Online") console.request_focus("online", "", false);
                    }
                } else {
                    // (No lower screen now: a field of it lets go of the keyboard;
                    // its Chat tab no longer shows.)
                    dw4::game::screen2_release_input();
                    dw4::game::screen2_lower_gone();
                    if (view.menu_on_screen2) {
                        // (The second screen went: the F1 menu shows in the window.)
                        view.menu_on_screen2 = false;
                        std::cout << "menu: back in the window (no second screen)\n";
                    }
                }
                // The console menu's close (the menu's B, Start, Close, a loaded state).
                if (const auto close_input = console.take_close_request(); !close_input.empty() && show_menu)
                    dw4::game::toggle_menu_logged(view, close_input.c_str());
                present_max = std::max(present_max, view.last_present_seconds * 1000.0);
#ifdef DW4_GHOST_PROBE
                if (probe_report && ghosts.drawn() > 0) {
                    probe_pass_ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - pass_start).count());
                    probe_figures_ms.push_back(probe_update_ms + probe_draw_ms);
                    const auto costs = ghosts.probe_costs();
                    probe_pose_ms.push_back(costs.pose_ms);
                    probe_traverse_ms.push_back(costs.traverse_ms);
                    probe_items.push_back(double(costs.items));
                    probe_drawn = int(ghosts.drawn());
                    probe_reused += costs.reused;
                    if (int(probe_pass_ms.size()) >= probe_report) {
                        std::printf("[%d] ghost probe: %d figures drawn, %d poses reused in %zu passes, stage %s\n", frame, probe_drawn, probe_reused,
                                    probe_pass_ms.size(), engine.stage_name().c_str());
                        probe_print("pass", probe_pass_ms);
                        probe_print("figures", probe_figures_ms);
                        probe_print("pose", probe_pose_ms);
                        probe_print("traverse", probe_traverse_ms);
                        probe_print("items", probe_items);
                        probe_reused = 0;
                        std::fflush(stdout);
                    }
                } else if (probe_report && probe_ghosts == 0 && engine.presenting() && !engine.loading()) {
                    // (The same pass time without figures: DW4_PROBE_GHOSTS=0.)
                    probe_pass_ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - pass_start).count());
                    if (int(probe_pass_ms.size()) >= probe_report) {
                        std::printf("[%d] ghost probe: no figures, %zu passes, stage %s\n", frame, probe_pass_ms.size(), engine.stage_name().c_str());
                        probe_print("pass", probe_pass_ms);
                        std::fflush(stdout);
                    }
                }
#endif
            }
            // (A run without pictures: the pass's end stands for the present, for the input latency of online test runs.)
            if (!draw && online) online->session().presented(steady_seconds());
            if (trace_loadtime && steps > 0) {
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - pass_start).count();
                if (const auto* snapshot = engine.stage_snapshot(); snapshot && dw4::game::stage_mark(engine) != load_timing.serial) {
                    if (load_timing.serial.serial && !load_timing.control) print_load_timing();
                    if (load_timing.serial.serial && !load_timing.window_done) print_load_window();
                    load_timing = {snapshot->stage, dw4::game::stage_mark(engine), snapshot->frame};
                    load_timing.fast = engine.fast_loading();
                }
                const double texture_ms = renderer ? renderer->take_pass_texture_ms() : 0.0;
                if (load_timing.serial.serial && !load_timing.window_done) {
                    ++load_timing.window_passes;
                    load_timing.window_texture_max_ms = std::max(load_timing.window_texture_max_ms, texture_ms);
                    if (ms > load_timing.window_longest_ms) {
                        load_timing.window_longest_ms = ms;
                        load_timing.window_longest_texture_ms = texture_ms;
                        load_timing.window_longest_frame = engine.frame();
                    }
                    if (load_timing.started) {
                        load_timing.started_ms.push_back(ms);
                        if (ms > load_timing.started_longest_ms) {
                            load_timing.started_longest_ms = ms;
                            load_timing.started_longest_texture_ms = texture_ms;
                        }
                    }
                    if (load_timing.started && engine.frame() >= load_timing.started + 600) print_load_window();
                }
                if (load_timing.serial.serial && !load_timing.started) {
                    if (trace_loadtime > 1)
                        std::printf("[%llu] load pass %.2f ms (%s)\n", (unsigned long long)engine.frame(), ms, engine.loader_state().c_str());
                    load_timing.total_ms += ms;
                    load_timing.longest_ms = std::max(load_timing.longest_ms, ms);
                    // (The step the load ended in, not the pass's last: a busy machine takes several steps in a pass,
                    // and a joiner comes in long after it.)
                    if (!engine.loading()) load_timing.started = engine.load_end_frame() ? engine.load_end_frame() : engine.frame();
                }
                if (load_timing.started && !load_timing.control && engine.pad_input_enabled())
                    if (auto* models = engine.get<dw4::engine::ModelCtrlManager>())
                        if (const auto* p = models->player(0); p && p->control_enabled) {
                            load_timing.control = engine.frame();
                            print_load_timing();
                        }
            }
#ifdef DW4_ONLINE_DEV
            // DW4_ONLINE_TEST_STALL=PERIOD_MS:STALL_MS[:PASS_MS] (development
            // builds, the latency scenarios of tools/online_test): this client
            // behaves like a window Windows throttles in the background, its
            // host loop stalled for STALL_MS every PERIOD_MS and each pass
            // taking at least PASS_MS (SEAMLESS.md 6.4, round 62).
            if (online) {
                static const auto stall = [] {
                    std::array<int, 3> v{0, 0, 0};
                    if (const char* text = std::getenv("DW4_ONLINE_TEST_STALL")) std::sscanf(text, "%d:%d:%d", &v[0], &v[1], &v[2]);
                    return v;
                }();
                static auto next_stall = std::chrono::steady_clock::now() + std::chrono::milliseconds(stall[0]);
                if (stall[2] > 0) std::this_thread::sleep_for(std::chrono::milliseconds(stall[2]));
                if (stall[0] > 0 && stall[1] > 0 && std::chrono::steady_clock::now() >= next_stall) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(stall[1]));
                    next_stall = std::chrono::steady_clock::now() + std::chrono::milliseconds(stall[0]);
                }
            }
#endif
            // Frame limit (settings.ini fps_limit): presents are spaced out;
            // the simulation keeps its fixed 60 Hz steps.
#ifdef DW4_STEAMVR
            if (!view.steamvr)
#endif
                dw4::game::pace_presents(view, offline_blocked());
#ifdef DW4_ONLINE_DEV
            // DW4_ONLINE_TEST_PASS_HZ=HZ (development builds, the latency
            // scenarios of tools/online_test): each pass ends on a grid of HZ
            // per second, as a pass that waits for the vsync of a display at
            // HZ (a hidden test client has none; round 62 review: 60.000 Hz
            // beats against the relay's 59.94 Hz).
            if (online) {
                static const double pass_hz = [] {
                    const char* text = std::getenv("DW4_ONLINE_TEST_PASS_HZ");
                    return text ? std::max(0.0, std::atof(text)) : 0.0;
                }();
                if (pass_hz > 0) {
                    static const auto grid = std::chrono::steady_clock::now();
                    const double at = std::chrono::duration<double>(std::chrono::steady_clock::now() - grid).count();
                    const double next = (std::floor(at * pass_hz) + 1.0) / pass_hz;
                    SDL_DelayPrecise(Uint64((next - at) * 1e9));
                }
            }
#endif
            if (online) {
                // online.log: the rates of passes and pictures, vsync, the display, the window's state (round 62 review).
                dw4::game::OnlineRun::HostFacts facts;
                facts.presented = pass_presented;
                facts.phase = pass_presented ? pass_phase : -1.0f;
                if (window) {
                    const auto flags = SDL_GetWindowFlags(window);
                    facts.window = true;
                    facts.vsync = settings.vsync;
                    SDL_GL_GetSwapInterval(&facts.swap_interval);
                    facts.fps_limit = settings.fps_limit;
                    if (const auto* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window)))
                        facts.refresh_hz = mode->refresh_rate_numerator > 0 && mode->refresh_rate_denominator > 0
                                               ? double(mode->refresh_rate_numerator) / double(mode->refresh_rate_denominator)
                                               : double(mode->refresh_rate);
                    facts.focused = (flags & SDL_WINDOW_INPUT_FOCUS) != 0;
                    facts.minimized = (flags & SDL_WINDOW_MINIMIZED) != 0;
                    facts.occluded = (flags & SDL_WINDOW_OCCLUDED) != 0;
                    facts.hidden = (flags & SDL_WINDOW_HIDDEN) != 0;
                }
                online->host_pass(steady_seconds(), facts);
            }
            // DW4_SMOKE_STAGES=n: a test run also ends once the n-th stage has loaded.
            static const int smoke_stages = options.smoke_frames && std::getenv("DW4_SMOKE_STAGES") ? std::atoi(std::getenv("DW4_SMOKE_STAGES")) : 0;
            if (const auto* snapshot = engine.stage_snapshot(); smoke_stages && snapshot && snapshot->serial >= std::uint64_t(smoke_stages))
                running = false;
            if (options.smoke_frames && frame >= options.smoke_frames) {
                if (state_test && state_pass == 1 && state_slots[0]) {
                    // DW4_STATE_FILE=path: the state goes through a file first.
                    if (const char* file = std::getenv("DW4_STATE_FILE")) {
                        write_state_file(file, *state_slots[0]);
                        state_slots[0] = read_state_file(file);
                        std::cout << "state file: " << (state_slots[0] ? "read back" : "unreadable") << '\n';
                    }
                    if (state_slots[0]) load_state(0);
                    state_pass = 2;
                } else {
                    running = false;
                }
            }
        }
        // (The last load of the run, without player control so far.)
        if (trace_loadtime && load_timing.serial.serial && !load_timing.control) print_load_timing();
        if (trace_loadtime && load_timing.serial.serial && !load_timing.window_done) print_load_window();
        dw4::game::trace_textures(view, engine.stage_name());
        // (No state saved or loaded, e.g. can_save refused the title's stage:
        // nothing was compared, so the test fails instead of passing empty.)
        if (state_test && state_pass == 1) {
            std::cout << "state test: no state saved ("
                      << (!state_test_refused.empty() ? state_test_refused
                                                      : frame < state_test ? "the run ended before frame " + std::to_string(state_test)
                                                                           : std::string("the state was not loaded"))
                      << ")\n";
            exit_code = 1;
        } else if (state_test) {
            std::cout << "state test: " << (state_mismatch < 0 ? "identical after loading" : "differs from frame " + std::to_string(state_mismatch))
                      << " (" << state_fingerprints.size() << " frames compared)\n";
            if (state_mismatch >= 0) exit_code = 1;
        }
        if (settings_changed && !options.smoke_frames) settings.save();
        save_profile();
        if (options.smoke_frames && achievements_on())
            std::printf("achievements: %zu unlocked (%zu randomizer), kills %lld, in-game minutes %lld\n", achievements.profile().unlocked.size(),
                        achievements.profile().unlocked_randomizer.size(), (long long)achievements.profile().stat("kills"),
                        (long long)achievements.profile().stat("play_minutes"));
        if (options.smoke_frames && discord)
            std::printf("presence: %s, %llu activity updates sent\n", discord->status().c_str(), (unsigned long long)discord->sent_count());
        if (options.smoke_frames && dw4::engine::EnemyWatch::wanted()) enemy_watch.finish(engine);
        // Without pictures the last frame's draw list is collected once here
        // (a second traversal at the same time changes nothing), for the
        // draw count and DW4_DRAW_DUMP.
        if (!draw) engine.render(items, camera, clear, &shadow, view.picture.view, engine.held() ? nullptr : gestures.overrides(engine));
        std::cout << "stage " << engine.stage_name() << ", frame " << engine.frame() << ", draws " << items.size() << '\n';
        // DW4_TRACE_TRAVERSAL_TIME (development): traversal times; DW4_CAM_CHECK
        // (test runs): the one-player camera check of the per-slot cameras.
        if (std::getenv("DW4_TRACE_TRAVERSAL_TIME")) {
            static constexpr const char* kNames[4] = {"render (sim+picture)", "traverse_scene", "union sim pass", "picture-only pass"};
            for (int i = 0; i < 4; ++i)
                if (engine.picture_cache().traversal_count[std::size_t(i)])
                    std::printf("traversal %s: %llu passes, %.1f us each, %.3f s total\n", kNames[i],
                                (unsigned long long)engine.picture_cache().traversal_count[std::size_t(i)],
                                double(engine.picture_cache().traversal_ns[std::size_t(i)]) / 1000.0 / double(engine.picture_cache().traversal_count[std::size_t(i)]),
                                double(engine.picture_cache().traversal_ns[std::size_t(i)]) * 1e-9);
        }
        if (std::getenv("DW4_TRACE_TRAVERSAL_TIME"))
            if (auto* models = engine.get<dw4::engine::ModelCtrlManager>())
                for (int slot = 0; slot < 4; ++slot)
                    if (const auto* p = models->player(slot); p && p->node) {
                        dw4::engine::FrameCamera own;
                        if (auto* cameras = engine.get<dw4::engine::CameraManager>()) cameras->frame_camera(engine, own, slot);
                        dw4::engine::Mat4 inverse;
                        dw4::engine::invert(own.view, inverse);
                        std::printf("player %d at (%.1f, %.1f, %.1f), its camera at (%.1f, %.1f, %.1f)\n", slot + 1, p->node->matrix(3, 0),
                                    p->node->matrix(3, 1), p->node->matrix(3, 2), inverse(3, 0), inverse(3, 1), inverse(3, 2));
                    }
        if (std::getenv("DW4_CAM_CHECK"))
            if (auto* cameras = engine.get<dw4::engine::CameraManager>())
                std::printf("camera check: slot 0's own camera differed from the shared one in %llu of %llu frames\n",
                            (unsigned long long)cameras->check_mismatches(), (unsigned long long)cameras->check_frames());
        if (net.active()) {
            std::cout << "online: final fingerprint " << std::hex << engine.fingerprint() << std::dec
                      << (net.desync() ? " (desync at step " + std::to_string(*net.desync()) + ")" : "") << '\n';
            // The owner keeps what the session saved on its card.
            if (options.smoke_frames) own_card_name.clear();
            end_session();
        }
        if (online) {
            std::printf("online: final mode %s, instance %u visit %u tick %u, slot %d of %x, net fingerprint %016llx\n",
                        dw4::game::online::mode_name(online->session().mode()), online->session().inst(), online->session().visit(),
                        online->session().tick(), online->session().own_slot(), online->session().present(),
                        static_cast<unsigned long long>(online->link().net_fingerprint()));
            {
                const auto& t = online->session().stats().total();
                std::printf("online: final latency samples %llu dropped %llu exec avg %.1f ms p50 %.1f p95 %.1f max %.1f, present avg %.1f ms, "
                            "steps %.2f, delay %d, backlogs %zu, starved %zu\n",
                            static_cast<unsigned long long>(t.samples), static_cast<unsigned long long>(t.dropped), t.exec_avg() * 1000.0,
                            t.exec_quantile(0.5) * 1000.0, t.exec_quantile(0.95) * 1000.0, t.exec_max * 1000.0, t.present_avg() * 1000.0,
                            t.steps_avg(), online->session().delay(), online->session().backlog_runs(), online->session().starved_steps());
            }
            rollback_report();
            leave_room();
            online_achievements.reset();
            online.reset();
            std::error_code ignored;
            if (!session_cards.empty()) std::filesystem::remove_all(session_cards, ignored);
        }
        if (auto* models = engine.get<dw4::engine::ModelCtrlManager>())
            if (const auto* p = models->player(0); p && p->node)
                std::printf("player0 seq=%s pos=(%.2f, %.2f, %.2f) ctrl=%d mode=%d ground=%d\n", p->seq_name.c_str(), p->node->matrix(3, 0),
                            p->node->matrix(3, 1), p->node->matrix(3, 2), p->control_enabled ? 1 : 0, p->ctrl_mode, p->on_ground ? 1 : 0);
        for (const auto& line : engine.demo().describe()) std::cout << "demo " << line << '\n';
        if (std::getenv("DW4_SCENE_REPORT")) for (const auto& line : engine.scene_report()) std::cout << line << '\n';
        if (std::getenv("DW4_DRAW_DUMP")) {
            for (const auto& item : items) {
                const auto& s = item.state;
                const std::string image = s.texture && s.texture->image ? std::string(s.texture->image.str(22)) : "-";
                std::printf("draw node='%s' verts=%zu tris=%zu tex=%d img=%s blend=%d(%d,%d) alpha=%d(%d,%.2f) vcol=%d "
                            "color=(%.2f,%.2f,%.2f,%.2f) light=%d depth=%d/%d cull=%d fog=%d\n",
                            item.node ? item.node->name.c_str() : "?", item.geometry->positions.size(),
                            item.geometry->indices.size() / 3, s.texture_enabled ? 1 : 0, image.c_str(), s.blend_enabled ? 1 : 0,
                            s.blend_src, s.blend_dst, s.alpha_test ? 1 : 0, s.alpha_func, s.alpha_ref,
                            item.geometry->colors.empty() ? 0 : 1, s.color.x, s.color.y, s.color.z, s.color.w, s.lighting ? 1 : 0,
                            s.depth_test ? 1 : 0, s.depth_write ? 1 : 0, s.cull_enabled ? 1 : 0, s.fog ? 1 : 0);
                if (!item.geometry->positions.empty()) {
                    auto lo = item.geometry->positions[0], hi = lo;
                    for (const auto& p : item.geometry->positions) {
                        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
                        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
                    }
                    const auto& m = item.model;
                    std::printf("     layer=%u bounds=(%.2f,%.2f,%.2f)-(%.2f,%.2f,%.2f) model.t=(%.2f,%.2f,%.2f) diag=(%.2f,%.2f,%.2f)\n",
                                unsigned(item.layer), lo.x, lo.y, lo.z, hi.x, hi.y, hi.z, m(3, 0), m(3, 1), m(3, 2), m(0, 0), m(1, 1),
                                m(2, 2));
                }
                // (The HUD: the draw order, a runtime colour override, the first vertex colour.)
                std::printf("     order=%u modulate=", unsigned(item.order));
                if (s.modulate) std::printf("(%.3f,%.3f,%.3f,%.3f)", s.modulate->x, s.modulate->y, s.modulate->z, s.modulate->w);
                else std::printf("-");
                std::printf(" vcol0=%08x\n", item.geometry->colors.empty() ? 0u : unsigned(item.geometry->colors[0]));
            }
            if (auto* models = engine.get<dw4::engine::ModelCtrlManager>())
                for (int slot = 0; slot < 4; ++slot)
                    if (const auto* p = models->player(slot))
                        std::printf("draw player %d panel_open=%d\n", slot, p->panel_open ? 1 : 0);
        }
        // 16-bit stereo PCM WAV at the output rate.
        auto write_wav = [](const char* path, const std::vector<std::int16_t>& samples) {
            std::ofstream wav(path, std::ios::binary);
            const std::uint32_t rate = dw4::engine::SoundManager::kOutputRate;
            const std::uint32_t bytes = std::uint32_t(samples.size() * sizeof(std::int16_t));
            auto u32 = [&](std::uint32_t v) { wav.write(reinterpret_cast<const char*>(&v), 4); };
            auto u16 = [&](std::uint16_t v) { wav.write(reinterpret_cast<const char*>(&v), 2); };
            wav.write("RIFF", 4);
            u32(36 + bytes);
            wav.write("WAVEfmt ", 8);
            u32(16);
            u16(1);
            u16(2);
            u32(rate);
            u32(rate * 4);
            u16(4);
            u16(16);
            wav.write("data", 4);
            u32(bytes);
            wav.write(reinterpret_cast<const char*>(samples.data()), std::streamsize(bytes));
        };
        if (audio_dump_path) {
            // Everything mixed.
            write_wav(audio_dump_path, audio_dump);
            std::cout << "audio dump " << audio_dump_path << " (" << audio_dump.size() / 2 << " frames)\n";
            // Test tool: DW4_AUDIO_DUMP_STREAMS=FILE.wav, the streams' part of it (SoundManager::stream_part).
            if (const char* part_path = std::getenv("DW4_AUDIO_DUMP_STREAMS"))
                if (const auto* sound = engine.get<dw4::engine::SoundManager>()) write_wav(part_path, sound->stream_part());
        }
        // The session's notes of original behaviour the port lacks (none: no list).
        if (!engine.notes().empty()) std::cout << "unimplemented:\n";
        for (const auto& note : engine.notes()) std::cout << "  " << note.text << " x" << note.count << '\n';
        for (auto* pad : gamepads) SDL_CloseGamepad(pad);
        view.gc_adapter = nullptr;
        gc_adapter.reset();
        view.switch2_reader = nullptr;
        switch2_reader.reset();
        dw4::game::set_ui_view(nullptr);
        g_lifecycle_view = nullptr;
        if (!view.test_run && !exit_code) {
            view.updates.enable(settings.auto_update);
            view.updates.finish();
        }
        view.social.suspend();
        if (button_prompts) dw4::game::ButtonPrompts::set_active(nullptr);
    }
    if (draw && !g_game_window.gone) {
        dw4::game::screen2_shutdown();
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    }
    if (audio) SDL_DestroyAudioStream(audio);
    // (The window's current handle: Android may have replaced the context.)
    if (context && !g_game_window.gone) SDL_GL_DestroyContext(g_game_window.context ? g_game_window.context : context);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return exit_code;
}

// The running program's name for --help and the error lines: DW4_PC in the
// release folder, dw4_game in a build folder (argv[0]'s file name).
std::string program_name = "DW4_PC";

std::string name_of_program(const char* argv0) {
    try {
        if (argv0 && *argv0) {
            auto name = std::filesystem::path(argv0).stem().string();
            if (!name.empty()) return name;
        }
    } catch (const std::exception&) {
    }
    return "DW4_PC";
}

// --help: every option main() takes (keep it in step with the parser below).
void print_help() {
    std::cout << "Digimon World 4 PC " << DW4_PC_VERSION << "\n"
              << "Usage: " << program_name << " [OPTIONS]\n"
              << "Without options the game boots the logos and the title; the first start asks for the game data.\n"
                 "\n"
                 "Playing:\n"
#ifdef DW4_STEAMVR
                 "  --vr                         experimental SteamVR (or hold Shift at launch)\n"
#endif
                 "  --data PATH                  this disc image (.iso, .gcm, .rvz) or extracted folder for this run\n"
                 "                               (instead of settings.ini [data] path)\n"
                 "  --stage NAME                 start straight in a stage (stagml11: the Home lobby)\n"
                 "  --loading original|fast      this run's loading speed\n"
                 "  --card-dir GCI_ROOT          play on a GCI folder root (Card A / Card B) for this run\n"
                 "  --save-file FILE             this run's save file for slot A (slot B: <name>_b<ext>)\n"
                 "  --load-state FILE            start from a save state file\n"
                 "  --mute                       no sound this run (no audio device opened; settings.ini untouched)\n"
                 "\n"
                 "LAN and direct play:\n"
                 "  --host [--players N] [--port N] [--net-delay N]\n"
                 "                               host a session (2 players, port 52040, input delay 3 by default)\n"
                 "  --join HOST[:PORT]           join a session\n"
                 "\n"
                 "Tools (they print what they did and exit):\n"
                 "  --save-info FILE|FOLDER      the boxes of a GameCube save\n"
                 "  --import-save FILE|FOLDER[:all|BOXES] [--import-slot A|B] [--card-dir GCI_ROOT | --save-file FILE]\n"
                 "                               import a GameCube save (.gci .gcs .sav .raw .gcp) into slot A or B;\n"
                 "                               BOXES: 1,3 (the same boxes) or 1>2,4>1 (box 1 into box 2, ...)\n"
                 "  --convert-rvz IN.rvz OUT.iso convert an RVZ disc image to an ISO\n"
                 "  --export-presence-art FOLDER Discord art asset PNGs from your game data\n"
                 "  --export-web FOLDER          the online server's profile pictures and tables from your game data\n"
                 "  --help, -h                   this list\n"
                 "\n"
                 "Test runs (https://github.com/Dekirai/DW4_PC/blob/main/docs/DEVELOPMENT.md#test-runs):\n"
                 "  --smoke-test FRAMES          run FRAMES steps as fast as the machine runs them, no window, no sound\n"
                 "  --input SCRIPT               scripted pads (frame BUTTON [duration [player]], GOTO, SEEK, SEND)\n"
                 "  --screenshot FILE.bmp        a picture at the end (with --screenshot-frames N,M,...: at those frames)\n"
                 "  --screenshot-frames N,M,...\n"
                 "  --flag N[=V]                 set story flag N (default 1) at the start\n"
                 "  --debug-camera EX,EY,EZ,TX,TY,TZ\n"
                 "                               a fixed camera (eye, target)\n"
                 "  --env NAME=VALUE             set an environment variable before the run reads any\n"
                 "  --menu-script FILE           the F1 menus driven by a script (with --smoke-test)\n"
                 "  --import-disc PATH           Android debug builds: the first start's import of PATH\n"
                 "\n"
                 "Online test runs:\n"
                 "  --online-login NAME --online-play [BOX]\n"
                 "                               log in as NAME (remembered, or DW4_ONLINE_PASSWORD) and play box BOX (1-4)\n"
                 "  --online-camera 0|1, --online-light 0|1\n"
                 "                               the camera mode and light mode the session uses\n"
                 "  --online-difficulty 0|1|2|3  the Game Start's difficulty (development builds; others ignore it)\n"
                 "  --online-calibrate STEPS [--online-calibrate-stage NAME]\n"
                 "                               print this PC's replay rate (default stage stag0102) and exit\n"
#ifdef DW4_ONLINE_DEV
                 "  --online-script FILE         the scripted pad of an online test run\n"
                 "  --online-ui FILE             the account and world screens driven by a script\n"
#endif
                 "  --online-card FOLDER         the online card starts with these saves (development builds)\n"
                 "  --online-folder DIR          the remembered logins there instead of saves\\online\n";
}

// --save-info FILE / --import-save FILE[:BOXES]: the preview of a GC save
// (any container save_import.hpp reads), and the import into this run's
// store (--card-dir / --save-file / the player's save files, slot A or B),
// backing up the current save first. No game data, no window.
int save_command(const Options& options, dw4::game::Settings& settings) {
    const auto& path = options.save_info.empty() ? options.import_save : options.save_info;
    std::string error;
    const auto source = dw4::save::load_import(path, error);
    if (!source) {
        std::cerr << program_name << ": " << path.string() << ": " << error << '\n';
        return 1;
    }
    const auto saved = dw4::save::save_time_text(source->gci);
    std::cout << "save: " << source->container << " (" << source->detail << (saved.empty() ? "" : ", saved " + saved) << ") "
              << source->file.generic_string() << '\n';
    for (const auto& line : import_preview(*source)) std::cout << "  " << line << '\n';
    if (options.import_save.empty()) return 0;
    const auto moves = dw4::save::parse_box_moves(options.import_boxes);
    if (!moves) {
        std::cerr << program_name << ": unknown boxes '" << options.import_boxes << "'\n";
        return 1;
    }
    // A run without --smoke-test: the player's store (with the one-time
    // migration first, so an old save is not left behind).
    const auto choice = dw4::game::choose_save_store(options.card_dir, options.save_file, false, settings, program_dir());
    if (choice.settings_changed) settings.save();
    for (const auto& note : choice.notes) std::cout << "saves: " << note << '\n';
    for (const auto& problem : choice.problems) std::cout << "saves: " << problem << '\n';
    const auto outcome = dw4::game::import_save(choice.store, options.import_slot, *source, *moves);
    std::cout << (outcome.ok ? "import: " : "import failed: ") << outcome.message << '\n';
    if (!outcome.ok) return 1;
    if (const auto now = choice.store.read(options.import_slot))
        if (const auto boxes = dw4::save::summarize_save(*now))
            for (std::size_t i = 0; i < boxes->size(); ++i)
                std::cout << "  now box " << i + 1 << ": " << dw4::save::describe_box((*boxes)[i]) << '\n';
    return 0;
}

} // namespace

int main(int argc, char** argv) {
#if defined(SDL_PLATFORM_ANDROID) && defined(DW4_ANDROID_DET)
    // (No SDLActivity: the output stays on stdout / stderr. SDL_Init's log
    // of the app's name would ask Java for the package name without it.)
    SDL_SetMainReady();
    SDL_SetAppMetadataProperty(SDL_PROP_APP_METADATA_NAME_STRING, "dw4_det");
#elif defined(SDL_PLATFORM_ANDROID)
    dw4::game::route_output_to_logcat();
    // The online client's HTTPS transport and the remembered logins'
    // protection (Java through JNI; docs/ANDROID.md "The online transport"),
    // before anything asks online/cpu_gate.hpp or makes an HttpWorker.
    dw4::game::android_register_online_transport();
#else
    // The release game has no console window: its lines go to the pipe or the
    // console it was started with, else to saves/game.log (program_output.hpp).
    const auto game_log = (program_dir().empty() ? std::filesystem::path(".") : program_dir()) / "saves" / "game.log";
    const std::string output_goes_to = dw4::game::route_program_output(game_log);
#ifdef DW4_LOCAL_TEST_ONLY
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::printf("DW4_LOCAL_TEST_ONLY %s\n", DW4_PC_VERSION);
        return 0;
    }
#endif
#endif
    // The crash report (crash_report.hpp): a crash writes its report into
    // crash/ of the game's folder; the next start names it in a notice.
    {
        // (--env DW4_NO_CRASH_HANDLER=... counts already here: Android's test
        // runs have only arguments, and the options are read after this.)
        for (int i = 1; i + 1 < argc; ++i) {
            const std::string_view value = argv[i + 1];
            if (std::string_view(argv[i]) != "--env" || value.rfind("DW4_NO_CRASH_HANDLER=", 0) != 0) continue;
            const std::string text(value.substr(std::string_view("DW4_NO_CRASH_HANDLER=").size()));
#ifdef _WIN32
            _putenv_s("DW4_NO_CRASH_HANDLER", text.c_str());
#else
            setenv("DW4_NO_CRASH_HANDLER", text.c_str(), 1);
#endif
        }
        const auto root = program_dir();
#if defined(SDL_PLATFORM_ANDROID)
        dw4::game::install_crash_handler(root.empty() ? std::filesystem::path() : root / "crash", {});
#else
        const auto log_text = game_log.u8string();
        const bool to_log = !output_goes_to.empty() && output_goes_to == std::string(log_text.begin(), log_text.end());
        dw4::game::install_crash_handler((root.empty() ? std::filesystem::path(".") : root) / "crash",
                                         to_log ? game_log : std::filesystem::path());
#endif
    }
    program_name = name_of_program(argc > 0 ? argv[0] : nullptr);
    // Test runs and the converter never open dialogs (they run unattended).
    // (--env DW4_NO_ERROR_BOX=... counts wherever it stands, also behind a
    // mistyped option: the review of 0.2.1; Android's test runs have only
    // arguments.)
    bool interactive = !std::getenv("DW4_NO_ERROR_BOX");
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--smoke-test" || arg == "--convert-rvz" || arg == "--import-save" || arg == "--save-info" || arg == "--export-presence-art" ||
            arg == "--export-web")
            interactive = false;
        if (arg == "--env" && i + 1 < argc) {
            const std::string_view value = argv[i + 1];
            if (value.rfind("DW4_NO_ERROR_BOX=", 0) == 0 && value.size() > std::string_view("DW4_NO_ERROR_BOX=").size()) interactive = false;
        }
    }
    try {
#if defined(SDL_PLATFORM_ANDROID) && !defined(DW4_ANDROID_DET)
        if (const std::string problem = dw4::game::app_root_problem(); !problem.empty()) throw std::runtime_error(problem);
#endif
        Options options;
#ifdef DW4_STEAMVR
        // Explicit mode overrides (including a normal monitor) take precedence over Shift.
        if (argc == 1 && interactive && !std::getenv("DW4_VR_MODE") && dw4::game::steamvr_start_key())
            _putenv_s("DW4_VR_MODE", "steamvr");
#endif
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            auto next = [&]() -> std::string {
                if (i + 1 >= argc) throw std::runtime_error("missing value for " + arg);
                return argv[++i];
            };
            if (arg == "--data") options.data = next();
#ifdef DW4_STEAMVR
            else if (arg == "--vr") {
                if (_putenv_s("DW4_VR_MODE", "steamvr") != 0) throw std::runtime_error("Cannot enable SteamVR.");
            }
#endif
            else if (arg == "--card-dir") options.card_dir = next();
            else if (arg == "--save-file") options.save_file = next();
            else if (arg == "--save-info") options.save_info = next();
            else if (arg == "--import-save") {
                // FILE[:BOXES]: a trailing ":all" / ":1,3" / ":1>2" (not a drive letter's colon).
                std::string value = next();
                if (const auto colon = value.rfind(':'); colon != std::string::npos && colon > 1 &&
                                                         dw4::save::parse_box_moves(value.substr(colon + 1))) {
                    options.import_boxes = value.substr(colon + 1);
                    value.resize(colon);
                }
                options.import_save = value;
            } else if (arg == "--import-slot") {
                const std::string value = next();
                if (value != "A" && value != "B" && value != "a" && value != "b") throw std::runtime_error("--import-slot takes A or B");
                options.import_slot = (value == "B" || value == "b") ? 1 : 0;
            }
            else if (arg == "--host") options.net_host = true;
            else if (arg == "--join") {
                options.net_join = next();
                if (const auto colon = options.net_join.rfind(':'); colon != std::string::npos) {
                    options.net_port = std::stoi(options.net_join.substr(colon + 1));
                    options.net_join.resize(colon);
                }
            } else if (arg == "--online-login") options.online.user = next();
            else if (arg == "--online-play") {
                // (Round I1a: --online-play [BOX] replaces --online-create / --online-join.)
                options.online.play = true;
                if (i + 1 < argc && argv[i + 1][0] >= '1' && argv[i + 1][0] <= '4' && argv[i + 1][1] == 0) options.online.box = std::stoi(next());
            }
            else if (arg == "--online-camera") options.online.camera = std::clamp(std::stoi(next()), 0, 1);
            else if (arg == "--online-light") options.online.light = std::clamp(std::stoi(next()), 0, 1);
            else if (arg == "--online-difficulty") {
                // (Development builds only, W12's test runs: it answers the
                // Game Start's difficulty dialog. A release build ignores it.)
                const int difficulty = std::clamp(std::stoi(next()), 0, dw4::engine::kMaxDifficulty);
#ifdef DW4_ONLINE_DEV
                options.online.difficulty = difficulty;
#else
                (void)difficulty;
                std::cout << "--online-difficulty is for development builds; ignored\n";
#endif
            }
            else if (arg == "--online-calibrate") options.online_calibrate = std::max(60, std::stoi(next()));
            else if (arg == "--online-calibrate-stage") options.online_calibrate_stage = next();
            else if (arg == "--port") options.net_port = std::stoi(next());
            else if (arg == "--players") options.net_players = std::stoi(next());
            else if (arg == "--net-delay") options.net_delay = std::stoi(next());
            else if (arg == "--convert-rvz") {
                options.convert_from = next();
                options.convert_to = next();
            }
            else if (arg == "--stage") {
                options.stage = next();
                options.stage_given = true;
            }
            else if (arg == "--smoke-test") options.smoke_frames = std::stoi(next());
            else if (arg == "--screenshot") options.screenshot = next();
            else if (arg == "--screenshot-frames") {
                std::string list = next();
                std::size_t start = 0;
                while (start < list.size()) {
                    const auto comma = list.find(',', start);
                    options.screenshot_frames.push_back(std::stoi(list.substr(start, comma - start)));
                    if (comma == std::string::npos) break;
                    start = comma + 1;
                }
            } else if (arg == "--input") options.input_script = next();
#ifndef DW4_ONLINE_DEV
            // (They play the pad and the screens of an online game.)
            else if (arg == "--online-script" || arg == "--online-ui") throw std::runtime_error(arg + " is for development builds");
#endif
            else if (arg == "--online-script") options.online_script = next();
            else if (arg == "--online-card") options.online_card = next();
            else if (arg == "--online-ui") options.online_ui = next();
            else if (arg == "--online-folder") options.online_folder = next();
            else if (arg == "--menu-script") options.menu_script = next();
            else if (arg == "--load-state") options.load_state = next();
            else if (arg == "--import-disc") options.import_disc = next();
            else if (arg == "--mute") options.mute = true;
            else if (arg == "--env") {
                // --env NAME=VALUE: an environment variable set before the
                // run reads any (Android's test runs have only arguments,
                // the dw4args extra of a debug build).
                const std::string value = next();
                const auto eq = value.find('=');
                if (eq == std::string::npos || eq == 0) throw std::runtime_error("--env takes NAME=VALUE");
                const std::string name = value.substr(0, eq), text = value.substr(eq + 1);
#ifdef _WIN32
                _putenv_s(name.c_str(), text.c_str());
#else
                setenv(name.c_str(), text.c_str(), 1);
#endif
            }
            else if (arg == "--export-presence-art") options.export_art = next();
            else if (arg == "--export-web") options.export_web = next();
            else if (arg == "--loading") {
                const std::string value = next();
                if (value != "original" && value != "fast") throw std::runtime_error("--loading takes original or fast");
                options.fast_loading = value == "fast";
            }
            else if (arg == "--flag") {
                const std::string value = next();
                const auto eq = value.find('=');
                options.flags.emplace_back(std::stoi(value.substr(0, eq)), eq == std::string::npos ? 1 : std::stoi(value.substr(eq + 1)));
            }
            else if (arg == "--debug-camera") {
                std::string list = next();
                std::size_t start = 0;
                while (start < list.size()) {
                    const auto comma = list.find(',', start);
                    options.debug_camera.push_back(std::stof(list.substr(start, comma - start)));
                    if (comma == std::string::npos) break;
                    start = comma + 1;
                }
            }
            else if (arg == "--help" || arg == "-h") {
                print_help();
                return 0;
            } else throw std::runtime_error("unknown option " + arg + " (" + program_name + " --help lists them)");
        }
        // (A login later in the run: the Online screens refuse it the same way.)
        if (options.online.wanted())
            if (const auto refusal = dw4::game::online::scripted_pad_refusal(scripted_pad_option(options)))
                throw std::runtime_error("online: " + *refusal);
#ifndef SDL_PLATFORM_ANDROID
        // A run that plays the game leaves the console it was started from
        // (one line there names saves/game.log): its Ctrl+C and its closing
        // end it no more. --help and the tools print there and exit.
        if (options.convert_from.empty() && options.save_info.empty() && options.import_save.empty() && options.export_art.empty() &&
            options.export_web.empty() &&
            !options.online_calibrate)
            if (!dw4::game::leave_console(game_log, program_name).empty()) dw4::game::set_crash_game_log(game_log);
#endif
        if (!options.convert_from.empty()) {
            // --convert-rvz IN OUT: write the plain disc image and exit.
            std::atomic<double> progress{0.0};
            std::atomic<bool> done{false};
            std::string problem;
            std::thread worker([&] {
                problem = dw4::game::convert_rvz(options.convert_from, options.convert_to, &progress, nullptr);
                done.store(true);
            });
            int shown = -1;
            while (!done.load()) {
                const int percent = int(progress.load() * 100.0);
                if (percent / 10 != shown / 10) std::cout << percent << "%\n" << std::flush;
                shown = percent;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            worker.join();
            if (!problem.empty()) throw std::runtime_error(problem);
            std::cout << "wrote " << options.convert_to.string() << '\n';
            return 0;
        }
        auto settings = dw4::game::Settings::load();
        if (!options.save_info.empty() || !options.import_save.empty()) return save_command(options, settings);
        if (options.data.empty()) options.data = settings.data;
        // First start: pick and check the disc image or extraction, then
        // remember it.
#ifdef SDL_PLATFORM_ANDROID
        // (A debug build's --import-disc PATH: the first start's import of a
        // file the picker cannot be driven to in a test, docs/ANDROID.md.)
        if (!options.import_disc.empty()) {
            SDL_Init(SDL_INIT_VIDEO);
            std::string problem;
            auto imported = import_disc(options.import_disc, settings, problem);
            if (problem.empty()) problem = check_game_data(imported);
            if (!problem.empty()) throw std::runtime_error(problem);
            settings.data = imported;
            settings.save();
            options.data = imported;
        }
#endif
        if (options.data.empty() && !options.smoke_frames) {
            for (;;) {
                auto chosen = choose_game_data();
                if (chosen.empty()) return 1;
                // (A PS2 image of the game: its text can be imported; the picker asks again.)
                if (offer_pal_import(chosen, settings)) continue;
                std::string problem;
#ifdef SDL_PLATFORM_ANDROID
                chosen = import_disc(chosen.string(), settings, problem);
#else
                chosen = resolve_rvz(chosen, problem, &settings);
#endif
                if (problem.empty()) problem = check_game_data(chosen);
                if (problem.empty()) {
                    settings.data = chosen;
                    settings.save();
                    options.data = chosen;
                    break;
                }
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Digimon World 4 PC", problem.c_str(), nullptr);
            }
        }
        if (options.data.empty())
            throw std::runtime_error("no --data given and " + settings.file.string() + " has no [data] path");
        {
            std::string problem;
            options.data = resolve_rvz(options.data, problem, interactive ? &settings : nullptr);
            if (problem.empty()) problem = check_game_data(options.data);
            if (!problem.empty()) throw std::runtime_error(problem);
        }
        if (!options.export_art.empty()) return dw4::game::export_presence_art(options.data, options.export_art);
        if (!options.export_web.empty()) {
            const auto resources = dw4::MountedResources::open(options.data);
            const std::string commit = DW4_PC_COMMIT;
            return dw4::game::export_web(options.data, options.export_web,
                                         {data_hash(resources), std::string("DW4_PC ") + DW4_PC_VERSION + (commit.empty() ? "" : " " + commit)});
        }
#ifndef SDL_PLATFORM_ANDROID
        if (!options.smoke_frames) {
            const auto root = program_dir();
            g_run_mark.begin((root.empty() ? std::filesystem::path(".") : root) / "crash", dw4::game::crash_notice_waits());
            if (const auto& left = g_run_mark.left()) std::cout << "last run: it did not end normally; graphics: " << (left->empty() ? "unknown" : *left) << '\n';
            if (interactive) offer_safer_graphics(settings);
        }
#endif
        const int code = run(options, settings);
        g_run_mark.end();
        if (code == dw4::game::kGraphicsLostExit && interactive)
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Digimon World 4 PC", dw4::game::kResetEnd, nullptr);
        return code;
    } catch (const std::exception& error) {
        std::cerr << program_name << ": " << error.what() << '\n';
        // Without a console the reason shows in a message box.
        if (interactive) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Digimon World 4 PC", error.what(), nullptr);
        return 1;
    }
}
