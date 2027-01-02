#include "host_view.hpp"
#ifdef DW4_STEAMVR
#include "steamvr.hpp"
#include "vr_labels.hpp"
#endif
#include "hud_challenge_clock.hpp"
#include "hud_display.hpp"
#include "hud_combat_meter.hpp"
#include "rollback_picture.hpp"
#include "dw4/engine/preview.hpp"
#include "extra_form_view.hpp"
#include "vr_rig.hpp"

#include "address_key.hpp"
#include "button_prompts.hpp"
#include "console_glyphs.hpp"
#include "console_menu.hpp"
#include "screen2.hpp"
#include "controls.hpp"
#include "gc_adapter.hpp"
#include "gesture_wheel.hpp"
#include "ghost_figures.hpp"
#include "online/presence.hpp"
#include "pad_host.hpp"
#include "switch2_pro.hpp"
#include "texture_pack.hpp"

#include "dw4/engine/lobby_travel.hpp"

#include <SDL3/SDL_hidapi.h>
#include <SDL3/SDL_opengl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>
#include <imgui_internal.h>

#include "app_paths.hpp"
#include "menu_choices.hpp"

#include <algorithm>
#include <utility>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>

// (Moved out of game_main.cpp's run() in round O1a: the statements are the
// loop's own, in their order; see host_view.hpp.)

namespace dw4::game {

void PictureState::reset() {
    items.clear();
    split = false;
    other.items.clear();
    other.shadow = {};
    other.motion.reset();
    view = {};
    items_current = false;
    at_eye = false;
    rendered_stage.clear();
    rendered_serial = {};
    movie_decoder.reset();
    movie_serial = {};
    movie_stage.clear();
    movie_drawn = 0;
    last_picture_slot = -1;
    ghost_items.clear();
    hud_items.clear();
    ghost_shadow = {};
    documents_digest = 0;
    documents_count = 0;
}

void drop_engine_pointers(HostView& view) {
    // (The labels and the interpolator keep keys only: they stay, or smooth
    // motion would start over after every restore. The film's decoder has its
    // own copy of the video. The lists go with their memory: a cleared one
    // keeps the old pointers in its buffer, which the root scan would find.)
    auto& picture = view.picture;
    release_list(picture.items);
    release_list(picture.other.items);
    picture.other.shadow = {};
    picture.split = false;
    picture.shadow = {};
    picture.items_current = false;
    release_list(picture.ghost_items);
    picture.ghost_shadow = {};
    release_list(picture.hud_items);
    release_list(picture.hud_inserts);
    view.weapon_preview.drop_picture();
    view.weapon_window.drop_picture();
    view.crowns.drop_picture();
    view.minimap.drop_picture();
#ifdef DW4_STEAMVR
    if (view.steamvr) view.steamvr->drop_picture();
#endif
}

LabelRule HostView::label_rule(bool online) const {
    LabelRule rule = parse_label_rule(settings.overhead_labels, settings.own_label);
    if (test_run) {
        const char* mode = std::getenv("DW4_LABELS");
        if (!mode || std::string_view(mode) != "settings") rule = parse_label_rule(mode ? mode : trace_labels ? "all" : "off");
    }
    rule.online = online;
    return rule;
}

NextLevelMode HostView::next_level_mode() const {
    if (test_run) {
        const char* mode = std::getenv("DW4_NEXT_LEVEL");
        return mode ? parse_next_level_mode(mode) : NextLevelMode::off;
    }
    return parse_next_level_mode(settings.next_level);
}

WeaponLook HostView::weapon_look() const { return weapon_look_now(settings.weapon_preview, test_run, std::getenv("DW4_WEAPON_PREVIEW")); }

double HostView::hud_clock(const engine::Engine& engine) const {
    if (test_run) return double(engine.frame()) * engine::kFieldSeconds;
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool HostView::smooth_blending() const {
    return (!test_run || dev.presenting()) && settings.smooth_motion && present_interval < 1.0 / 75.0;
}

PadFamily HostView::prompt_family(std::size_t player) const {
    if (!forced_prompts.empty()) return forced_prompts[std::min(player, forced_prompts.size() - 1)];
    // Test runs keep the original pictures (the reference comparisons).
    if (test_run) return PadFamily::gamecube;
    if (settings.prompts != "auto")
        if (const auto family = family_from_id(settings.prompts)) return *family;
    // A further player without a pad of his own: player 1's pictures.
    if (player > 0 && player >= pads.pads().size()) return pads.player_family(0);
    return pads.player_family(player);
}

PadFamily HostView::family_of(SDL_Gamepad* pad) const { return dw4::game::family_of(pads, pad); }

void controller_hints(const Settings& settings) {
    // (The reasons stand with the values: pad_usb.cpp.)
    for (const auto& hint : controller_hint_values(settings)) SDL_SetHint(hint.name, hint.value);
}

namespace {
HostView* g_ui_view = nullptr;

// The controller's View / Back button opens and closes the F1 menu, unless a
// binding gives it to a game button. While it opens the gesture wheel it opens
// no menu, but it closes one: without a keyboard nothing else does on the PC.
bool back_button_free(const Settings& settings, bool menu_open) {
    if (settings.gesture_pad == GesturePad::back && !menu_open) return false;
    for (const auto& inputs : settings.pad)
        for (const auto& input : inputs)
            if (input.kind == PadInput::Kind::button && input.code == SDL_GAMEPAD_BUTTON_BACK) return false;
    return true;
}
} // namespace

namespace {
// The window's side effects of the ops (menu_ops.hpp).
struct ViewEffects final : ops::Effects {
    HostView* view = nullptr;
    void swap_interval(bool vsync) override {
#ifdef DW4_STEAMVR
        if (view && view->steamvr) vsync = false;
#endif
        SDL_GL_SetSwapInterval(vsync ? 1 : 0);
    }
    void frame_rate(const Settings& settings) override { request_frame_rate(settings); }
    void graphics(const GraphicsOptions& options) override {
        if (view && view->renderer) view->renderer->set_graphics(options);
    }
    void thor_style() override; // (update_thor_style, below)
};
ViewEffects g_view_effects;
} // namespace

ops::Target host_ops(HostView& view) {
    g_view_effects.view = &view;
    return {view.settings, view.settings_changed, g_view_effects};
}

void toggle_menu(HostView& view) {
    view.show_menu = !view.show_menu;
    if (!view.show_menu) view.menu_on_screen2 = false;
    view.capture.reset();
    if (!view.show_menu && !view.test_run && view.settings_changed && view.settings.save()) view.settings_changed = false;
}

namespace {
// Any player's device holds the lobby fast travel's button now.
bool travel_button_held(const HostView& view) {
    std::uint32_t held = keyboard_input(view.settings, SDL_GetKeyboardState(nullptr)).buttons;
    for (std::size_t i = 0; i < view.gamepads.size() && i < 4; ++i) held |= pad_input(view, view.gamepads[i]).buttons;
    return (held & engine::travel::kButton) != 0;
}
} // namespace

// The F1 menu opened or closed by an input, with the input in the log (which
// control reached the game: a controller's View / Back button, Android's Back
// key, a touch, F1).
void toggle_menu_logged(HostView& view, const char* input) {
    // (A console menu closed by the window's own inputs: the button that
    // closed it must not reach the game either.)
    const bool console = view.console_menu && view.show_menu;
    toggle_menu(view);
    // (The same line as always; the menu script's "expect log" sees it too.)
    menu_log(std::string("menu: ") + (view.show_menu ? "open" : "closed") + " (" + input + ")");
    // (The classic menu lets a walk go on under it. Only the fast travel's
    // button, still down from the menu's own cursor, waits to be released: in
    // the lobby it would be a fresh press and open the window.)
    if (!view.show_menu && (console || travel_button_held(view))) view.pad_latch = true;
}

namespace {
void toggle_menu_by(HostView& view, const char* input) { toggle_menu_logged(view, input); }
} // namespace

void menu_back_key(HostView& view) {
    if (view.console_menu && view.show_menu && (view.capture || view.console_capturing)) {
        // (The console menu's capture, also while it waits for the button
        // that chose the slot: Back cancels it, F1 stays open; B, Start and
        // Select are bindable.)
        view.capture.reset();
        ++view.capture_cancels;
        menu_log("menu: capture cancelled (the Back key)");
        return;
    }
    toggle_menu_by(view, "the Back key");
}

void forget_graphics(HostView& view) {
    screen2_device_reset();
    if (view.renderer) view.renderer->forget_context();
    if (view.prompts) view.prompts->reset_context();
    view.minimap.reset_context();
    view.lexicon_pictures.context_lost(true);
    console_glyphs().reset(); // (the console menu's pictures)
    view.picture.items_current = false;
}

void restart_menu_graphics() {
    ImGui_ImplOpenGL3_Shutdown();
    // (It deletes its program by the lost context's name, which the new one
    // does not know: an error that means nothing.)
    for (int i = 0; i < 8 && glGetError() != GL_NO_ERROR; ++i) {
    }
    // (ImGui reads the version without looking whether there is one.)
    if (!glGetString(GL_VERSION)) throw std::runtime_error("the new context does not answer");
    if (!ImGui_ImplOpenGL3_Init(gl_is_es() ? "#version 300 es" : "#version 330")) throw std::runtime_error("the menus' graphics cannot start");
    console_glyphs().reset(); // (the console menu's pictures)
}

void rebuild_graphics(HostView& view) {
    // (The second screen's context first: the shared font texture is
    // then the window's to make again.)
    screen2_device_reset();
    restart_menu_graphics();
    if (view.renderer) view.renderer->reset_context();
    if (view.prompts) view.prompts->reset_context();
    view.minimap.reset_context();
    view.lexicon_pictures.context_lost(false);
    view.picture.items_current = false;
}

// The results after a boss (hud_results.hpp): a click or a tap on the panel
// closes it, {B} of any pad or key of this machine as well while nobody has
// the control (HudResults::cancel). The game sees the button all the same.
static void results_event(HostView& view, const SDL_Event& event) {
    if (!view.results.open() || !ImGui::GetCurrentContext()) return;
    const auto& settings = view.settings;
    const bool menu_takes = ImGui::GetIO().WantCaptureMouse;
    const auto box = view.zones.box(HudZone::results);
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT && !menu_takes) {
        (void)view.results.tap(event.button.x, event.button.y, box);
    } else if (event.type == SDL_EVENT_FINGER_DOWN && !menu_takes) {
        const ImVec2 size = ImGui::GetIO().DisplaySize;
        (void)view.results.tap(event.tfinger.x * size.x, event.tfinger.y * size.y, box);
    } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && !view.show_menu) {
        SDL_Gamepad* pad = pad_by_id(view.gamepads, event.gbutton.which);
        const PadInput input{PadInput::Kind::button,
                             binding_button(int(event.gbutton.button), pad ? view.family_of(pad) : PadFamily::generic, settings.nintendo_layout)};
        const auto& bound = settings.pad[std::size_t(PadKey::b)];
        if (std::find(bound.begin(), bound.end(), input) != bound.end()) view.results.cancel();
    } else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && !view.show_menu && !ImGui::GetIO().WantTextInput) {
        const auto& bound = settings.keys[std::size_t(PadKey::b)];
        if (std::find(bound.begin(), bound.end(), event.key.scancode) != bound.end()) view.results.cancel();
    }
}

bool host_event(HostView& view, const SDL_Event& event) {
    auto& settings = view.settings;
    auto& capture = view.capture;
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WILL_ENTER_BACKGROUND ||
        event.type == SDL_EVENT_RENDER_DEVICE_RESET || event.type == SDL_EVENT_WINDOW_RESIZED)
        view.touch_rapid = {};
    // Android: the OpenGL context was lost and SDL made a new one
    // (SDL_androidevents.c): every GL object again, ImGui's too.
    if (event.type == SDL_EVENT_RENDER_DEVICE_RESET && view.draw) {
        std::cout << "lifecycle: the OpenGL context was recreated\n";
        try {
            rebuild_graphics(view);
        } catch (const std::exception& error) {
            // (The loop ends the game with everything saved: game_main.cpp.)
            view.graphics_failure = error.what();
            std::cerr << "lifecycle: the graphics could not be made again: " << view.graphics_failure << '\n';
        }
        return false;
    }
    // The game window's focus ([menu] pause_unfocused, both platforms: the
    // loop pauses an offline game while another window has it). (Android: a
    // touch on the second screen's panels takes no focus, their window is
    // not focusable; should a device's focus rules move it all the same, the
    // game does not pause for it: the player looks at the panels. The PC's
    // panels are a window inside the game's.)
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        const double since = screen2_seconds_since_touch();
        view.unfocused = since >= 1.0;
        if (!view.unfocused) {
            std::printf("focus: lost %.0f ms after a touch on the second screen (the game goes on)\n", since * 1000.0);
            std::fflush(stdout);
        }
    }
    if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) view.unfocused = false;
#ifdef SDL_PLATFORM_ANDROID
    // Android only (a PC's browser Back key stays a bindable key, a Windows
    // touch screen's tap stays a click): the Back key
    // (SDL_HINT_ANDROID_TRAP_BACK_BUTTON) opens and closes the F1 menu; a
    // tap in the window's top right corner does too, unless it lands on an
    // open menu's window (then ImGui gets it).
    // (Typing for a text field of the second screen's panels: screen2.hpp.)
    if (screen2_take_event(event)) return true;
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_AC_BACK && !event.key.repeat) {
        menu_back_key(view);
        return false;
    }
#endif
    if (view.touch_ui) {
        const auto& finger = event.tfinger;
        if (event.type == SDL_EVENT_FINGER_DOWN) {
            view.last_touch = std::chrono::steady_clock::now();
            if (!view.show_menu && view.touch_rapid.down(finger.touchID, finger.fingerID, finger.x, finger.y)) return true;
        } else if (event.type == SDL_EVENT_FINGER_MOTION) {
            if (view.touch_rapid.move(finger.touchID, finger.fingerID, finger.x, finger.y)) return true;
        } else if (event.type == SDL_EVENT_FINGER_UP || event.type == SDL_EVENT_FINGER_CANCELED) {
            if (view.touch_rapid.up(finger.touchID, finger.fingerID)) return true;
        }
    }
#ifdef SDL_PLATFORM_ANDROID
    if (event.type == SDL_EVENT_SCREEN_KEYBOARD_SHOWN || event.type == SDL_EVENT_SCREEN_KEYBOARD_HIDDEN)
        note_screen_keyboard(event.type == SDL_EVENT_SCREEN_KEYBOARD_SHOWN);
    if (event.type == SDL_EVENT_FINGER_DOWN && view.window) {
        int width = 0, height = 0;
        SDL_GetWindowSizeInPixels(view.window, &width, &height);
        reopen_text_input(view.window, event.tfinger.x * float(width), event.tfinger.y * float(height));
    }
    bool on_button = false;
    if (event.type == SDL_EVENT_FINGER_DOWN && view.window) {
        int width = 0, height = 0;
        SDL_GetWindowSizeInPixels(view.window, &width, &height);
        const float below = view.show_menu ? 0.f : view.minimap.below();
        const auto button = view.touch_pad_shown && !view.show_menu ? pad_menu_rect(float(width), float(height))
                                                                    : touch_menu_rect(float(width), float(height), below);
        on_button = button.contains(event.tfinger.x * float(width), event.tfinger.y * float(height));
    }
    // The button is drawn over everything (ImGui's foreground draw list), so
    // a tap on it is the button's even where a large menu reaches under it
    // (the F1 window at a menu size of 300 % covers the button's place).
    if (event.type == SDL_EVENT_FINGER_DOWN && on_button) {
        toggle_menu_by(view, "the touch menu button");
        return false;
    }
    if (event.type == SDL_EVENT_FINGER_DOWN && event.tfinger.x >= 0.9f && event.tfinger.y <= 0.12f) {
        bool on_menu = false;
        if (view.show_menu && ImGui::GetCurrentContext()) {
            const ImVec2 size = ImGui::GetIO().DisplaySize;
            ImGuiWindow* hovered = nullptr;
            ImGuiWindow* under_moving = nullptr;
            ImGui::FindHoveredWindowEx(ImVec2(event.tfinger.x * size.x, event.tfinger.y * size.y), false, &hovered, &under_moving);
            on_menu = hovered != nullptr;
        }
        if (!on_menu) {
            toggle_menu_by(view, "a touch in the top right corner");
            return false;
        }
    }
#endif
    // Controllers coming and going (player pads only: pad_host.hpp) and
    // real input (the prompts follow player 1's last device).
    if (view.controller_log && event.type == SDL_EVENT_GAMEPAD_REMOVED)
        if (SDL_Gamepad* pad = pad_by_id(view.gamepads, event.gdevice.which))
            view.controller_log->write("- pad " + pad_log_line(pad, view.family_of(pad)));
    const bool slots_changed = pad_slots_event(view.gamepads, view.pads, event);
    if (slots_changed) {
        // Reset the old devices' button edges, not the current menu context.
        const auto open = view.window_pads.open;
        view.window_pads = {};
        view.window_pads.open = open;
    }
    if (view.controller_log && slots_changed && event.type == SDL_EVENT_GAMEPAD_ADDED)
        if (SDL_Gamepad* pad = pad_by_id(view.gamepads, event.gdevice.which))
            view.controller_log->write("+ pad " + pad_log_line(pad, view.family_of(pad)));
    // A key binding being edited takes the next key (F1 still closes the
    // menu). A controller binding being edited takes the next button or
    // trigger pull.
    if (capture && capture->gamepad &&
        (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
         (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && event.gaxis.value > 16000 &&
          (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)))) {
        // In the pad's binding space (a Nintendo pad by label: its A button
        // binds as "a"; a GameCube pad's trigger click as its trigger).
        SDL_Gamepad* source = pad_by_id(view.gamepads, event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? event.gbutton.which : event.gaxis.which);
        const PadFamily family = source ? view.family_of(source) : PadFamily::generic;
        PadInput input = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN
                             ? PadInput{PadInput::Kind::button, binding_button(int(event.gbutton.button), family, settings.nintendo_layout)}
                             : PadInput{PadInput::Kind::axis, int(event.gaxis.axis)};
        if (family == PadFamily::gamecube && input.kind == PadInput::Kind::button) {
            if (input.code == SDL_GAMEPAD_BUTTON_MISC3) input = {PadInput::Kind::axis, SDL_GAMEPAD_AXIS_LEFT_TRIGGER};
            if (input.code == SDL_GAMEPAD_BUTTON_MISC4) input = {PadInput::Kind::axis, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};
        }
        settings.pad[capture->button][capture->slot] = input;
        for (std::size_t b = 0; b < settings.pad.size(); ++b)
            for (std::size_t k = 0; k < settings.pad[b].size(); ++k)
                if ((b != capture->button || k != capture->slot) && settings.pad[b][k] == input) settings.pad[b][k] = {};
        capture.reset();
        view.settings_changed = true;
        return true;
    }
    if (capture && capture->gamepad && event.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN &&
        (event.jbutton.button == kThorL2Button || event.jbutton.button == kThorR2Button))
        if (SDL_Gamepad* source = pad_by_id(view.gamepads, event.jbutton.which); source && view.family_of(source) == PadFamily::thor) {
            // (The AYN Thor's L2 / R2 keys in its Digital trigger mode: its
            // trigger, as an analog pull binds.)
            const PadInput input{PadInput::Kind::axis,
                                 event.jbutton.button == kThorL2Button ? int(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) : int(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)};
            settings.pad[capture->button][capture->slot] = input;
            for (std::size_t b = 0; b < settings.pad.size(); ++b)
                for (std::size_t k = 0; k < settings.pad[b].size(); ++k)
                    if ((b != capture->button || k != capture->slot) && settings.pad[b][k] == input) settings.pad[b][k] = {};
            capture.reset();
            view.settings_changed = true;
            return true;
        }
    if (capture && !capture->gamepad) {
        KeyBinding binding;
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.scancode != SDL_SCANCODE_F1)
            binding = event.key.scancode;
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && view.window)
            binding = mouse_button(event.button, SDL_GetWindowID(view.window));
        if (binding != KeyBinding{}) {
            bind_key(settings, capture->button, capture->slot, binding);
            capture.reset();
            view.settings_changed = true;
            return true; // do not also click a control under the pointer
        }
    }
#ifndef SDL_PLATFORM_ANDROID
    // (A PC test run with Android's menu rules: the menu script's Back key.)
    if (view.test_run && event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_AC_BACK && !event.key.repeat &&
        menu_platform(view) == MenuPlatform::android) {
        menu_back_key(view);
        return false;
    }
#endif
    // The console menu's keys (arrows, Enter, Escape, ...; not while a text
    // field takes the typing). The system's key repeat is no new press (the
    // menu repeats held arrows itself: ConsoleMenu::update reads them held).
    if (view.console_menu && view.show_menu && event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && view.console_keys.size() < 64 &&
        !(ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput))
        view.console_keys.push_back(event.key.key);
    if (view.draw) ImGui_ImplSDL3_ProcessEvent(&event);
    results_event(view, event);
    if (event.type == SDL_EVENT_QUIT) view.quit_requested = true;
    if (event.type == SDL_EVENT_WINDOW_RESIZED && !view.test_run && !(SDL_GetWindowFlags(view.window) & SDL_WINDOW_FULLSCREEN)) {
        settings.width = event.window.data1;
        settings.height = event.window.data2;
        view.settings_changed = true;
    }
    // (Android with the AYN Thor: its Back key opens F1, its SELECT stays a
    // game button; console_menu.hpp back_toggles_menu.)
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_BACK && back_button_free(settings, view.show_menu) &&
        back_toggles_menu(menu_platform(view), view.family_of(pad_by_id(view.gamepads, event.gbutton.which))))
        toggle_menu_by(view, "the controller's View / Back button");
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F1) toggle_menu_by(view, "F1");
#ifndef SDL_PLATFORM_ANDROID
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F11 && !event.key.repeat) {
        settings.fullscreen = !settings.fullscreen;
        SDL_SetWindowFullscreen(view.window, settings.fullscreen);
        view.settings_changed = true;
    }
#endif
    return false;
}

namespace {
// The AYN Thor's controller style the Thor's pads are read with: settings.ini
// thor_style, or automatic: the device's setting (Android's
// persist.sys.gamepad.type, read again every second, so a switch in the
// quick settings takes effect while the game runs), Standard when unknown.
void update_thor_style(HostView& view) {
    const auto now = std::chrono::steady_clock::now();
#ifdef SDL_PLATFORM_ANDROID
    if (now >= view.thor_checked) {
        view.thor_checked = now + std::chrono::seconds(1);
        view.thor_device = thor_style_from_property(android_property("persist.sys.gamepad.type"));
    }
#else
    (void)now;
#endif
    ThorStyle style = view.settings.thor_style;
    if (style == ThorStyle::automatic) style = view.thor_device.value_or(ThorStyle::standard);
    if (style == view.thor_used && thor_codes() == style) return;
    view.thor_used = style;
    set_thor_codes(style);
    bool thor_pad = false;
    for (const auto& pad : view.pads.pads()) thor_pad = thor_pad || pad.family == PadFamily::thor;
    if (thor_pad || view.settings.thor_style != ThorStyle::automatic) {
        const std::string line = std::string("thor: controller style ") + (style == ThorStyle::xbox ? "Xbox" : "Standard") +
                                 (view.settings.thor_style != ThorStyle::automatic ? " (settings.ini)" : view.thor_device ? " (the device's setting)" : " (assumed)");
        std::printf("%s\n", line.c_str());
        std::fflush(stdout);
        if (view.controller_log) view.controller_log->write(line);
    }
}
} // namespace

void ViewEffects::thor_style() {
    if (view) update_thor_style(*view);
}

void update_controllers(HostView& view) {
    if (!view.draw) return;
    update_thor_style(view);
    if (!view.test_run) update_sdl_and_adapter(view);
    // The Switch 2 Pro Controller (switch2_pro.hpp; also in a test run with
    // DW4_TEST_SWITCH2=1): its pads, the reader's log lines, each pad's
    // player lights, and what F1 > Controls says about it.
    if (view.switch2_reader) {
        auto& reader = *view.switch2_reader;
        reader.update();
        const auto lines = reader.take_log();
        if (view.controller_log)
            for (const auto& line : lines) view.controller_log->write(line);
        view.switch2_devices = reader.status();
        for (std::size_t i = 0; i < view.gamepads.size(); ++i)
            if (const SDL_JoystickID id = SDL_GetGamepadID(view.gamepads[i]); reader.owns(id)) reader.set_player(id, int(i));
    }
    const Switch2Notice notice =
        view.switch2.update(std::chrono::steady_clock::now(), switch2_notice(view.findings, view.switch2_devices, view.switch2_reader != nullptr));
    if (view.controller_log && notice != view.logged_notice) {
        view.logged_notice = notice;
        view.controller_log->write(std::string("switch 2 pro notice: ") + switch2_notice_name(notice));
    }
}

void update_sdl_and_adapter(HostView& view) {
    // SDL's Wii driver, automatic: the device list is looked at only when
    // SDL counts a device change (a Bluetooth pairing, a plugged pad).
    if (const std::uint32_t changes = SDL_hid_device_change_count(); !view.hid_changes || changes != view.hid_changes) {
        view.hid_changes = changes ? changes : 1;
        bool found = false;
        if (view.settings.wii_driver == WiiDriver::automatic)
            if (SDL_hid_device_info* devices = SDL_hid_enumerate(kVendorNintendo, kProductWiiUPro)) {
                found = true;
                SDL_hid_free_enumeration(devices);
            }
        view.wii_u_ids = found;
    }
    if (const bool wanted = wii_driver_wanted(view.settings.wii_driver, view.wii_u_ids); wanted != view.wii_hint) {
        // (SDL takes the hint at its next device scan: the pad follows.)
        view.wii_hint = wanted;
        SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_WII, wanted ? "1" : "0");
    }
    if (view.gc_adapter) {
        // Released while the window is in the background (Dolphin can take
        // it then); its ports stay as idle pads meanwhile.
        const bool focused = view.window && (SDL_GetWindowFlags(view.window) & SDL_WINDOW_INPUT_FOCUS) != 0;
        view.gc_adapter->set_enabled(view.settings.gc_adapter && focused, view.settings.gc_adapter);
        view.gc_adapter->update();
        // What Windows lists of the adapter and of a Switch 2 Pro Controller
        // (the adapter reader's look: Bluetooth for the notice, every node
        // for the log). (Copied only after a new look: it lists nodes.)
        const std::uint32_t scans = view.gc_adapter->scans();
        if (scans != view.findings_scans) {
            view.findings_scans = scans;
            view.findings = view.gc_adapter->findings();
        }
        const UsbFindings& windows = view.findings;
        if (view.controller_log) {
            // (The first look, then every change.)
            if (scans != view.logged_scans && (view.logged_scans == 0 || windows != view.logged_findings)) {
                view.logged_findings = windows;
                view.controller_log->write(usb_findings_line(windows));
                for (const auto& line : usb_findings_node_lines(windows)) view.controller_log->write(line);
            }
            view.logged_scans = scans;
        }
    }
}

bool game_mouse_free(const HostView& view, const SDL_Event* event) {
    if (!view.window || view.unfocused || view.show_menu || view.pad_latch || view.results.open() || view.test_run ||
        (!view.wheel_mouse && SDL_GetMouseFocus() != view.window)) return false;
    if (!ImGui::GetCurrentContext()) return true;
    if (ImGui::GetIO().WantCaptureMouse) return false;
    // WantCaptureMouse describes the previous frame. Also check the point
    // of a click or scroll that moved onto a floating panel in this one.
    if (!event || view.wheel_mouse) return true;
    const auto at = event->type == SDL_EVENT_MOUSE_WHEEL ? ImVec2(event->wheel.mouse_x, event->wheel.mouse_y)
                                                        : ImVec2(event->button.x, event->button.y);
    ImGuiWindow *hovered = nullptr, *under_moving = nullptr;
    ImGui::FindHoveredWindowEx(at, false, &hovered, &under_moving);
    return !hovered;
}

std::array<HostPadInput, 4> read_live_input(HostView& view, SDL_MouseButtonFlags buttons) {
    update_controllers(view);
    std::array<HostPadInput, 4> live{};
    // Keyboard: the bound keys of settings.ini [keyboard]; controllers:
    // [gamepad] and the sticks.
    live[0] = keyboard_input(view.settings, SDL_GetKeyboardState(nullptr), buttons);
    if (view.touch_rapid.held()) live[0].buttons |= kRapidHeld;
    for (std::size_t i = 0; i < view.gamepads.size() && i < 4; ++i) {
        HostPadInput pad;
        if (view.settings.menu_buttons == MenuButtons::everywhere) {
            const PadFamily family = view.family_of(view.gamepads[i]);
            const bool clicks = family != PadFamily::gamecube || trigger_clicks(view.gamepads[i]);
            const auto layout = binding_state(read_pad(view.gamepads[i], family), family, view.settings.nintendo_layout, clicks);
            static const Settings defaults; // GameCube original, as in gamecube_input.
            pad = view.window_pads.apply(i, uses_bindings(view.settings, family) ? view.settings : defaults, layout);
        } else {
            pad = pad_input(view, view.gamepads[i]);
        }
        if (i == 0) merge(live[0], pad);
        else live[i] = pad;
    }
    if (view.pad_latch) {
        bool held = false;
#ifdef DW4_STEAMVR
        // Touch is merged later, outside read_live_input. Do not release
        // the latch while a menu gesture could still move the character.
        if (view.steamvr) {
            held = menu_pad_held(view);
            for (const auto& hand : view.steamvr->hands())
                held |= hand.connected && std::hypot(hand.stick_x, hand.stick_y) > .18f;
        }
#endif
        for (const auto& in : live) held = held || in.buttons || in.stick_directions || in.c_stick_directions || in.stick.x != 0 || in.stick.y != 0;
        if (held) live = {};
        else view.pad_latch = false;
    }
    return live;
}

// The gesture wheel's look at the devices, beside read_live_input and with its
// pads (view.gamepads in their order, so the menu script's virtual pad counts
// where SDL plugged it in). It only reads their states: no event is taken,
// pad_latch stays as it is.
GestureWheelInput read_gesture_wheel_input(HostView& view, double now, std::uint64_t tick) {
    GestureWheelInput input;
    input.now = now;
    input.tick = tick;
    if (!view.window) return input;
    const Settings& settings = view.settings;
    constexpr std::uint32_t kPanels = pad_button::l | pad_button::r | pad_button::z | pad_button::start;
    // (By its place on the pad: the binding spaces move only face buttons and
    // triggers. A game control on the same button wins, on the pads that play
    // through the bindings.)
    const PadInput wheel_button = gesture_pad_input(settings.gesture_pad);
    const bool clash = gesture_pad_clash(settings) != nullptr;
    for (std::size_t i = 0; i < view.gamepads.size() && i < input.pads.size(); ++i) {
        SDL_Gamepad* device = view.gamepads[i];
        const PadFamily family = view.family_of(device);
        const bool clicks = family != PadFamily::gamecube || trigger_clicks(device);
        const GamepadState state = read_pad(device, family);
        const MenuKeys menu = menu_keys(settings, family, state, clicks);
        auto& pad = input.pads[i];
        pad.button = wheel_button.kind == PadInput::Kind::button && !(clash && uses_bindings(settings, family)) &&
                     state.buttons[std::size_t(wheel_button.code)];
        pad.up = state.buttons[SDL_GAMEPAD_BUTTON_DPAD_UP];
        pad.left = state.buttons[SDL_GAMEPAD_BUTTON_DPAD_LEFT];
        pad.right = state.buttons[SDL_GAMEPAD_BUTTON_DPAD_RIGHT];
        pad.play = menu.face_down;
        pad.close = menu.face_right;
        const auto axis = [&](SDL_GamepadAxis a, float sign) {
            const float v = sign * state.axes[std::size_t(a)] / 32767.0f;
            return std::abs(v) > kStickDeadzone ? std::clamp(v, -1.0f, 1.0f) : 0.0f;
        };
        pad.aim_x = axis(SDL_GAMEPAD_AXIS_RIGHTX, 1.0f);
        pad.aim_y = axis(SDL_GAMEPAD_AXIS_RIGHTY, -1.0f);
        pad.panel = (pad_input(settings, family, state, clicks).buttons & kPanels) != 0;
    }
    // Player 1's keyboard: the game's A and B keys, its D-pad and panel keys,
    // the wheel's own key, the digits and the direct keys.
    const bool* keys = SDL_GetKeyboardState(nullptr);
    const auto down = [&](SDL_Scancode code) { return code > SDL_SCANCODE_UNKNOWN && code < SDL_SCANCODE_COUNT && keys[code]; };
    const std::uint32_t bound = keyboard_input(settings, keys).buttons;
    auto& first = input.pads[0];
    first.play = first.play || (bound & pad_button::a);
    first.close = first.close || (bound & pad_button::b);
    first.up = first.up || (bound & pad_button::up);
    first.left = first.left || (bound & pad_button::left);
    first.right = first.right || (bound & pad_button::right);
    first.panel = first.panel || (bound & kPanels);
    input.key = !gesture_key_clash(settings) && down(settings.gesture_key);
    for (std::size_t i = 0; i < input.digits.size(); ++i) {
        input.digits[i] = down(SDL_Scancode(SDL_SCANCODE_1 + int(i)));
        // (One that a game control or the chat has too stays theirs.)
        const SDL_Scancode direct = settings.gesture_keys[i];
        input.direct[i] = down(direct) && !gesture_key_clash(settings, direct);
    }
    // The mouse's way since the last pass, only while the wheel has the pointer
    // (the way before that is dropped, so the aim starts in the middle).
    int width = 0, height = 0;
    float x = 0, y = 0;
    SDL_GetWindowSize(view.window, &width, &height);
    SDL_GetRelativeMouseState(&x, &y);
    if (view.wheel_mouse && height > 0) {
        input.mouse_x = x / float(height);
        input.mouse_y = y / float(height);
    }
    return input;
}

void hold_gesture_mouse(HostView& view, bool on) {
    // (A test run never touches this machine's mouse. Without the focus SDL
    // lets go of the pointer by itself.)
    on = on && view.window && !view.test_run && (SDL_GetWindowFlags(view.window) & SDL_WINDOW_INPUT_FOCUS);
    if (on == view.wheel_mouse.has_value()) return;
    if (on) {
        std::array<float, 2> at{};
        SDL_GetGlobalMouseState(&at[0], &at[1]);
        if (!SDL_SetWindowRelativeMouseMode(view.window, true)) return;
        SDL_GetRelativeMouseState(nullptr, nullptr); // (no jump into the window)
        view.wheel_mouse = at;
        return;
    }
    const auto at = *std::exchange(view.wheel_mouse, std::nullopt);
    const bool focused = (SDL_GetWindowFlags(view.window) & SDL_WINDOW_INPUT_FOCUS) != 0;
    SDL_SetWindowRelativeMouseMode(view.window, false);
    // (Another window has the focus: the pointer is the player's there already.)
    if (focused) SDL_WarpMouseGlobal(at[0], at[1]);
}

const char* gesture_button_clash(const HostView& view) {
    return uses_bindings(view.settings, view.pads.player_family(0)) ? gesture_pad_clash(view.settings) : nullptr;
}

HostPadInput pad_input(const HostView& view, SDL_Gamepad* pad) { return pad_input(view.settings, view.family_of(pad), pad); }

engine::PadSample live_pad_sample(const HostPadInput& live) {
    float stick_x = live.stick.x, stick_y = live.stick.y;
    if (stick_x == 0 && stick_y == 0) {
        const auto keys = live.stick_directions;
        if (keys & pad_direction::negative_x) stick_x = -1;
        if (keys & pad_direction::positive_x) stick_x = 1;
        if (keys & pad_direction::positive_y) stick_y = 1;
        if (keys & pad_direction::negative_y) stick_y = -1;
    }
    return host_pad_sample({live.buttons, 0, live.c_stick_directions, {stick_x, stick_y}, live.c_stick});
}

void mix_audio(HostView& view, engine::Engine& engine, int frames) {
    auto* sound = engine.get<engine::SoundManager>();
    if (!sound || (!view.audio && !view.audio_dump_path && !view.audio_mix)) return;
    std::vector<std::int16_t> pcm(std::size_t(frames) * 2);
    // The groups' volumes (settings.ini [audio] music / effects / movies) in
    // the mix itself (SoundManager::set_mix_gains; 100 % each leaves it as it was).
    sound->set_mix_gains(float(view.settings.music_volume) / 100.0f, float(view.settings.effects_volume) / 100.0f,
                         float(view.settings.movie_volume) / 100.0f);
    // A rebooting console is silent (the reset stops the DSP).
    if (!engine.rebooting()) sound->render(pcm.data(), std::size_t(frames), view.rollback_display ? &view.rollback_display->effects : nullptr);
    // Master volume (settings.ini [audio] volume, percent).
    if (view.settings.volume < 100)
        for (auto& sample : pcm) sample = std::int16_t(int(sample) * view.settings.volume / 100);
    // The host's mute (HostView::gain: the title's cover, a focus pause).
    if (view.gain < 1.0f) {
        const float gain = std::max(view.gain, 0.0f);
        for (auto& sample : pcm) sample = std::int16_t(float(sample) * gain);
    }
    if (view.audio) SDL_PutAudioStreamData(view.audio, pcm.data(), int(pcm.size() * sizeof(std::int16_t)));
    if (view.audio_dump_path) view.audio_dump.insert(view.audio_dump.end(), pcm.begin(), pcm.end());
}

void trace_textures(HostView& view, const std::string& stage) {
    static const bool trace = std::getenv("DW4_TRACE_TEXTURES") && std::atoi(std::getenv("DW4_TRACE_TEXTURES")) != 0;
    if (!trace || !view.renderer) return;
    const auto s = view.renderer->texture_stats();
    constexpr double mib = 1024.0 * 1024.0;
    std::printf("textures %s: game %zu (%.1f MiB), pack %zu (%.1f MiB), peak %.1f MiB; uploads %zu (%.1f MiB, %.1f ms, longest pass %.2f ms); "
                "draws before their pack texture %zu; evicted %zu, failed %zu; scanned %zu images in %.0f ms, loaded %zu in %.0f ms, %zu queued%s%s\n",
                stage.empty() ? "-" : stage.c_str(), s.originals, double(s.original_bytes) / mib, s.replacements, double(s.replacement_bytes) / mib,
                double(s.peak_bytes) / mib, s.uploads, double(s.upload_bytes) / mib, s.upload_ms, s.longest_upload_pass_ms, s.missing_draws,
                s.evictions, s.failed, s.images_scanned, s.scan_ms, s.loads, s.load_ms, s.pending, s.last_error.empty() ? "" : "; last error: ",
                s.last_error.c_str());
    if (s.gpu_available_kb >= 0) std::printf("textures %s: GPU memory available %.0f MiB\n", stage.c_str(), double(s.gpu_available_kb) / 1024.0);
    std::fflush(stdout);
    view.renderer->reset_texture_stats();
}

bool note_stage(HostView& view, engine::Engine& engine, GhostFigures& ghosts) {
    auto& picture = view.picture;
    const SerialMark serial = stage_mark(engine);
    bool changed = false;
    if (picture.rendered_stage != engine.stage_name() || picture.rendered_serial != serial) {
        if (view.renderer) {
            trace_textures(view, picture.rendered_stage);
            view.renderer->clear_cache();
        }
        picture.rendered_stage = engine.stage_name();
        picture.rendered_serial = serial;
        view.interpolator.reset();
        view.labels.reset();
        view.minimap.new_stage();
        view.charge_bar.reset();
        view.weapon_window.reset();
        view.item_needs.reset();
        view.drop_mods.reset();
        view.results.new_stage();
        view.stat_icons.reset();
        view.arrows.reset();
        view.crowns.reset();
        ghosts.clear(); // (a new stage: no figure fades across the load)
        changed = true;
    }
    // Texture pack streaming: the documents the engine holds (handed over
    // when they change: a stage's are scanned and read ahead while it
    // loads), then this pass's uploads. The reader's thread gets pins of the
    // host's store (docs/ROLLBACK_D2.md): what a restore or a stage change does
    // to the state meanwhile takes no document away under it.
    if (view.renderer) {
        const auto& files = engine.loaded_files();
        // (The fonts' document is the text manager's own, not a loaded file.)
        const auto* text = engine.get<engine::TextCtlManager>();
        const engine::DocumentRef font(text ? text->font_document().get() : nullptr);
        std::uint64_t digest = 0xcbf29ce484222325ull;
        for (const auto& file : files) {
            digest ^= file.document ? file.document->serial() : 0;
            digest *= 0x100000001b3ull;
        }
        digest ^= font ? font->serial() : 0;
        // (The weapon preview's packages, which the engine does not hold.)
        const auto previews = view.weapon_preview.documents();
        for (const auto& document : previews) {
            digest *= 0x100000001b3ull;
            digest ^= document->serial();
        }
        const std::size_t count = files.size() + previews.size();
        if (digest != picture.documents_digest || count != picture.documents_count) {
            std::vector<std::shared_ptr<const IgbDocument>> documents;
            documents.reserve(count + 1);
            for (const auto& file : files)
                if (file.document) documents.push_back(engine::pin_document(file.document));
            if (font) documents.push_back(engine::pin_document(font));
            documents.insert(documents.end(), previews.begin(), previews.end());
            view.renderer->stream_textures(&documents);
            picture.documents_digest = digest;
            picture.documents_count = count;
        } else {
            view.renderer->stream_textures(nullptr);
        }
    }
    return changed;
}

PictureMade make_picture(HostView& view, engine::Engine& engine, int steps, bool smooth_blending, const engine::PictureOverrides* overrides,
                         std::span<const GestureSpot> extra_poses, const engine::PictureOverrides* second) {
    auto& picture = view.picture;
    // The module reload's held fields (a stage change's teardown, Engine::
    // step): the outgoing stage's managers are reset and its scene graph is
    // half gone until the next stage's load starts, and the screen keeps its
    // last picture (present_scene's kept picture). Nothing is traversed then,
    // also in a pass without a step (a display faster than the game, a pass
    // the step clock left without one) or after a catch-up. The draw list
    // goes too: its items point into what the resets freed (the texture
    // control's bindings; the managers' nodes, attributes and geometry), so
    // a pass whose kept picture cannot be drawn (Android's context loss, a
    // window that changed its size) draws an empty picture, never that list.
    // (Also in an update's held fields between the stage change and the
    // reload, where the list is still whole: the kept picture covers them.)
    if (engine.held() && !engine.presenting()) {
        picture.items.clear();
        picture.other.items.clear();
        picture.other.shadow = {};
        picture.split = false;
        picture.shadow = {};
        picture.items_current = false;
        return PictureMade::kept;
    }
    // A field the running update covers (Engine::held: the movie's 30 Hz
    // frames) shows the last update's picture again, without a traversal
    // (only a catch-up that left no draw list draws it).
    if (engine.held() && steps > 0 && (picture.items_current || !view.draw)) return PictureMade::kept;
    if (!view.draw) {
        engine.traverse_scene();
        return PictureMade::traversed;
    }
    // The picture's own frustum cull follows the renderer's widescreen
    // widening (GlRenderer::render, the viewports of present_scene): subtrees
    // the original's cull skips that lie in the wider picture are drawn
    // without their updates.
    int width = 0, height = 0;
    SDL_GetWindowSizeInPixels(view.window, &width, &height);
    float widen = 1.0f;
    if (view.settings.widescreen && width * 3 > height * 4 && height > 0) {
        const int screen_width = height * 4 / 3;
        widen = (float(screen_width) / float(height)) / (float(width) / float(height));
    }
    engine.set_picture_widen(widen);
    // Smooth motion draws between the previous step's camera and this one:
    // the picture's cull keeps what is inside either.
    picture.view.previous_view = smooth_blending ? view.interpolator.previous_view() : std::nullopt;
    // Seamless co-op: a new picture camera (a defeated member watches a
    // partner) starts its smooth motion anew.
    if (const int slot = engine.picture_slot(); slot != picture.last_picture_slot) {
        if (picture.last_picture_slot >= 0) view.interpolator.reset();
        picture.last_picture_slot = slot;
        picture.view.previous_view = std::nullopt;
    }
    engine.render(picture.items, picture.camera, picture.clear, &picture.shadow, picture.view, overrides);
    hide_quest_clock(engine, picture.items);
    picture.at_eye = overrides && overrides->camera && !overrides->eye_hidden.empty();
#ifdef DW4_STEAMVR
    // The local body can stay in the picture for clipping, mirrors and the
    // spectator view. Its name must still stay out of the headset.
    if (view.steamvr && view.steamvr->world() && view.steamvr->first_person()) picture.at_eye = true;
#endif
    view.crowns.add(engine, picture.items, picture.camera);
    if (view.extra_forms) {
        view.extra_forms->replace(engine, picture.items, picture.shadow, extra_poses);
        for (int slot = 0; slot < 4; ++slot) {
            const auto& tracking = view.tracked_extras[slot];
            if (!tracking || (std::size_t(slot) < extra_poses.size() && extra_poses[slot].id)) continue;
            const auto* system = engine.get<engine::GameSystem>();
            const auto* models = engine.get<engine::ModelCtrlManager>();
            const auto* player = models ? models->player(slot) : nullptr;
            if (!system || !player || !player->node) continue;
            const int skill = system->players[slot].stats.weapon_skill_no;
            vr_rig_extra(*tracking, player->node, skill, picture.items);
            vr_rig_extra(*tracking, player->node, skill, picture.shadow.casters);
        }
    }
    dev_hide(view.dev, picture.items, picture.shadow);
    if (view.rollback_display) view.rollback_display->place_partners(engine, picture.items, picture.shadow);
    auto& other = picture.other;
    if (second && second->camera) {
        // Engine::render with a local camera peeks after the single
        // simulating traversal. Each pass gets its own culling, billboards,
        // close-up hiding, shadows and smooth motion history.
        auto other_view = picture.view;
        other_view.previous_view = smooth_blending ? other.motion.previous_view() : std::nullopt;
        engine.render(other.items, other.camera, other.clear, &other.shadow, other_view, second);
        other.at_eye = !second->eye_hidden.empty();
        view.crowns.add(engine, other.items, other.camera);
        if (view.extra_forms) view.extra_forms->replace(engine, other.items, other.shadow, extra_poses);
        dev_hide(view.dev, other.items, other.shadow);
        picture.split = true;
    } else if (picture.split) {
        other.items.clear();
        other.shadow = {};
        other.motion.reset();
        picture.split = false;
    }
    picture.items_current = true;
    return PictureMade::drawn;
}

namespace {
// The window shows nothing (minimized): nothing is drawn into it.
// DW4_TEST_MINIMIZED=FROM-TO (test runs, whose hidden window cannot be
// minimized): as if it were in those presents.
bool window_minimized(const HostView& view) {
#ifdef DW4_STEAMVR
    if (view.steamvr) return false; // The headset has its own output surface.
#endif
    if (view.test_run) {
        static const auto range = [] {
            std::pair<std::size_t, std::size_t> r{1, 0};
            if (const char* text = std::getenv("DW4_TEST_MINIMIZED")) std::sscanf(text, "%zu-%zu", &r.first, &r.second);
            return r;
        }();
        return view.frame_time_at >= range.first && view.frame_time_at <= range.second;
    }
    return view.window && (SDL_GetWindowFlags(view.window) & SDL_WINDOW_MINIMIZED) != 0;
}
} // namespace

PresentedScene present_scene(HostView& view, engine::Engine& engine, double accumulator, bool smooth_blending, bool report_blend,
                             const RemotePresentation& remote) {
    auto& picture = view.picture;
    auto& items = picture.items;
    auto& camera = picture.camera;
    auto& shadow = picture.shadow;
    auto* renderer = view.renderer;
    PresentedScene scene;
    if (!view.interpolator.captured()) view.interpolator.capture(items, camera, shadow);
    const float present_alpha = float(accumulator / engine::kFieldSeconds);
    scene.present_alpha = present_alpha;
    // (DW4_DEV_DUMP: what the blend did, for presents.csv.)
    if (smooth_blending) view.interpolator.blend(items, camera, shadow, present_alpha, report_blend ? &scene.blend_report : nullptr);
#ifdef DW4_STEAMVR
    if (view.steamvr) view.steamvr->restore(camera);
#endif
    auto& other = picture.other;
    if (picture.split) {
        if (!other.motion.captured()) other.motion.capture(other.items, other.camera, other.shadow);
        if (smooth_blending) other.motion.blend(other.items, other.camera, other.shadow, present_alpha);
    }
    // Ghost figures (ghost_figures.hpp, the story loop online): at the
    // present's own time, into a copy of the picture's list and shadow (a held
    // field draws the list again as it is), never the simulation's.
    const std::vector<engine::DrawItem>* frame_items = &items;
    const engine::ShadowFrame* frame_shadow = &shadow;
    auto& ghost_items = picture.ghost_items;
    auto& ghost_shadow = picture.ghost_shadow;
    if (!ghost_items.empty()) {
        ghost_items.clear();
        ghost_shadow = {};
    }
    if (remote.ghosts && remote.ghosts->active() && engine.presenting()) {
        const auto ghost_draw_start = std::chrono::steady_clock::now();
        ghost_items = items;
        ghost_shadow = shadow;
        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        remote.ghosts->draw(ghost_items, &ghost_shadow, camera, remote.own_position, now);
        frame_items = &ghost_items;
        frame_shadow = &ghost_shadow;
        if (remote.cost_max)
            *remote.cost_max =
                std::max(*remote.cost_max, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - ghost_draw_start).count());
    }
    if (remote.lobby_floor && engine.presenting()) {
        if (auto effect = remote.lobby_floor()) {
            if (frame_items != &ghost_items) ghost_items = items;
            const auto at = ghost_insert_points(ghost_items);
            ghost_items.insert(ghost_items.begin() + std::ptrdiff_t(at.blended), std::move(*effect));
            frame_items = &ghost_items;
        }
    }
    // What the port adds to the HUD (hud_insert.hpp): the Next LV line, the
    // charge bar, the weapon window and an item's needs go into one copy of
    // the list this picture presents, each right after the item of the
    // game's own it belongs to; never the simulation's list. All off (or
    // nothing to add): the list as it is.
    // (The Next LV line's font check runs every picture, also with the line
    // off: the F1 row's lock; it costs nothing while the font stays.) A
    // player the level sync lowers has a line in every mode: the own level.
    if (view.settings.minimap.enabled && engine.presenting())
        frame_items = &view.minimap.replace_floor(engine, *frame_items);
    auto& hud_items = picture.hud_items;
    auto& inserts = picture.hud_inserts;
    hud_items.clear();
    inserts.clear();
#ifdef DW4_STEAMVR
    if (view.steamvr) view.steamvr->collect_weapons(*frame_items, inserts);
#endif
    (void)view.next_level.missing(engine);
    if (const bool next_lines = next_level_shown(view.next_level_mode(), engine.online().enabled); next_lines || any_player_lowered(engine))
        view.next_level.collect(engine, *frame_items, inserts, next_lines);
    const HudContext hud{engine, *frame_items, view.slots, view.hud_clock(engine),
                         smooth_blending ? (1.0 - double(present_alpha)) * engine::kFieldSeconds : 0.0};
    if (view.comfort(&ComfortOptions::charge_bar)) view.charge_bar.collect(hud, inserts);
    if (view.comfort(&ComfortOptions::weapon_window)) {
        view.weapon_window.collect(hud, inserts);
    } else if (view.weapon_window.open()) view.weapon_window.reset();
    if (view.comfort(&ComfortOptions::item_needs)) view.item_needs.collect(hud, inserts);
    if (view.comfort(&ComfortOptions::item_values)) view.item_values.collect(hud, inserts);
    else view.item_values.reset();
    view.drop_mods.collect(hud, view.settings.drop_mod_slots, inserts);
    if (view.comfort(&ComfortOptions::status_time)) view.status_time.collect(hud, view.comfort(&ComfortOptions::status_time_others), inserts);
    else view.status_time.reset();
    const engine::Node* technique_folder = nullptr;
    if (view.comfort(&ComfortOptions::technique_values)) technique_folder = view.technique_values.collect(hud, inserts);
    else view.technique_values.reset();
    // The results after a boss (a go-along offer and a staff message come first).
    if (view.comfort(&ComfortOptions::results)) {
        view.results.collect(hud, inserts);
    } else if (view.results.open() || view.results.waiting()) view.results.reset();
    if (!inserts.empty() && insert_after_anchors(*frame_items, inserts, hud_items) > 0) {
        if (technique_folder) fit_technique_folder(hud_items, technique_folder);
        frame_items = &hud_items;
    }
    // (The pictures in the game's own lines: at the renderer's split of a line.)
    view.stat_icons.update(&engine, view.comfort(&ComfortOptions::stat_icons));
    renderer->set_stat_icons(&view.stat_icons);
    renderer->set_shadow(frame_shadow);
    int width = 0, height = 0;
    SDL_GetWindowSizeInPixels(view.window, &width, &height);
    scene.width = width;
    scene.height = height;
    Viewport screen;
    if (width * 3 > height * 4) { screen.height = height; screen.width = height * 4 / 3; }
    else { screen.width = width; screen.height = width * 3 / 4; }
    screen.x = (width - screen.width) / 2;
    screen.y = (height - screen.height) / 2;
    // Widescreen: the 3D scene uses the whole window width.
    Viewport wide = screen;
    if (view.settings.widescreen && width * 3 > height * 4) {
        wide.x = 0;
        wide.width = width;
    }
    scene.screen = screen;
    scene.wide = wide;
    const auto& placement = view.settings.hud_layout(dual_hud(view.settings)).status;
    const auto& visibility = view.settings.visibility;
    if (engine.presenting() && (picture.split || placement != HudPlacement{} || visibility.own < 100 || visibility.team < 100 || visibility.reduce_flashes ||
                                std::any_of(frame_items->begin(), frame_items->end(), status_backdrop))) {
        if (frame_items != &hud_items) hud_items = *frame_items;
        const int side = int(std::lround(320.0f * float(wide.width - screen.width) / float(std::max(screen.width, 1))));
        scene.status_layout = adjust_picture(engine, view.slots, placement, visibility, hud_items, side, picture.split);
        frame_items = &hud_items;
    }
    // The 3D weapon preview (weapon_preview.hpp): its panel into a copy of
    // the list this picture presents, at the picture's own game time.
    if (engine.presenting()) {
        const double seconds = (double(engine.frame()) + (smooth_blending ? double(present_alpha) : 0.0)) * engine::kFieldSeconds;
        const float half_width = wide.width > screen.width ? 320.0f * float(wide.width) / float(std::max(screen.width, 1)) : 320.0f;
        view.weapon_preview.textures_wait = [renderer](const IgbDocument* document) { return renderer->waits_for_scan(document); };
        frame_items = &view.weapon_preview.add(engine, *frame_items, seconds, half_width, view.weapon_look());
        for (const auto document : view.weapon_preview.take_released()) renderer->forget_document(document);
    }
    // From the step that took a stage change on, the original presents
    // nothing new: the last picture stays until the loader draws.
    // Overhead name tags: where they stand on this picture and whether it
    // hides their players (its depth buffer, read right after the scene is
    // drawn). A window of this member's own hides the tags and the others'
    // AFK marks, not the own mark (tag_shown, mark_shown).
    LabelRule tag_rule = view.label_rule(engine.online().enabled);
    tag_rule.window = OverheadLabels::window_open(engine);
    auto& labels = view.labels;
    const bool minimized = window_minimized(view);
    if (minimized) renderer->end_picture(); // (what else went on, the textures read ahead, counts by pictures)
    // The Digimon Lexicon's own pictures, before the scene is drawn over them.
    if (!minimized) view.lexicon_pictures.pass(*renderer, engine, hud.now);
    if (engine.presenting() || (!minimized && !renderer->draw_kept_picture(width, height))) {
        const auto halves = split_views(wide);
        const auto collect_tags = [&] {
            // Share one set of world anchors between the two VR eyes. Remote
            // tags follow the presence sample of the figures on this picture.
            auto tags = labels.blended(smooth_blending ? present_alpha : 1.0f);
            if (remote.samples)
                for (auto& tag : tags)
                    if (tag.key >= 0x100)
                        for (const auto& sample : *remote.samples)
                            if (sample.member == tag.key - 0x100) {
                                tag.feet = {sample.x, sample.y, sample.z};
                                tag.head = remote_head(tag.feet, sample.species);
                            }
            return tags;
        };
        bool mirrored = false;
        const bool split = picture.split && !minimized && wide.width >= 2;
        if (split) {
            renderer->render(*frame_items, camera, picture.clear, screen, halves[0], width, height, GlRenderer::Pass::left);
            renderer->set_shadow(&other.shadow);
            const bool dim = visibility.own < 100 || visibility.team < 100 || visibility.reduce_flashes;
            if (dim) {
                ghost_items = other.items; // shared scratch, no remote ghosts in local co-op
                adjust_picture(engine, view.slots, {}, visibility, ghost_items);
            }
            renderer->render(dim ? ghost_items : other.items, other.camera, other.clear, screen, halves[1], width, height, GlRenderer::Pass::right);
            renderer->set_shadow(frame_shadow);
            renderer->render(*frame_items, camera, picture.clear, screen, wide, width, height, GlRenderer::Pass::shared_hud);
        } else if (!minimized) {
#ifdef DW4_STEAMVR
            if (view.steamvr) {
                VrLabels overlay;
                overlay.device = &view.steamvr->device();
                overlay.social = &view.social;
                overlay.font = view.tag_font;
                if (view.steamvr->world() && !tag_rule.window && overlay.font && ImGui::GetCurrentContext() && ImGui::GetFrameCount()) {
                    const auto& hands = view.steamvr->wrists();
                    if (view.settings.vr.wrist_status) overlay.left = hands[0];
                    if (view.settings.vr.wrist_map) overlay.right = hands[1];
                    // Prepare once, even when overhead player labels are off.
                    // A missing controller restores that side's fixed display.
                    const auto& opts = view.settings.minimap;
                    if (opts.enabled && (!overlay.right.tracked || overlay.right.visible || overlay.device->map_open())) {
                        std::span<const online::RemoteSample> samples;
                        if (remote.samples) samples = *remote.samples;
                        const auto layout = view.settings.hud_layout(dual_hud(view.settings)).map;
                        if (view.minimap.prepare_vr(engine, view.slots.own, samples, opts, layout)) {
                            overlay.map = &view.minimap;
                            overlay.map_scale = opts.size * .01f;
                        }
                    }
                    if (overlay.left.tracked && placement.opacity > 0) {
                        if (frame_items != &hud_items) hud_items = *frame_items;
                        overlay.move_status(hud, hud_items, next_level_shown(view.next_level_mode(), engine.online().enabled));
                        frame_items = &hud_items;
                    }
                }
                if (view.steamvr->immersive() && tag_rule.mode != LabelMode::off && !tag_rule.window &&
                    !(view.show_menu && !view.menu_on_screen2) && !OverheadLabels::hidden(engine, false)) {
                    overlay.tags = collect_tags();
                    overlay.rule = tag_rule;
                    if (view.steamvr->first_person())
                        std::erase_if(overlay.tags, [](const OverheadLabel& tag) { return tag.own; });
                    overlay.players = labels.players();
                    overlay.scale_percent = view.settings.label_scale;
                    overlay.numbers = view.settings.label_numbers;
                    overlay.seconds = hud.now;
                }
                mirrored = view.steamvr->draw(*renderer, *frame_items, picture.clear, width, height, std::move(overlay));
            }
#endif
            if (!mirrored) renderer->render(*frame_items, camera, picture.clear, screen, wide, width, height);
        }
        // (The arrows to team mates read the same labels, also with the tags
        // off. None while a window of this member's own is open, where of the
        // tags only the own AFK mark is left, and none beside the F1 menu
        // while it fills this picture.)
        const bool tags_on = !minimized && tag_rule.mode != LabelMode::off;
        const bool arrows_on = !minimized && view.arrows_on() && !tag_rule.window && !(view.show_menu && !view.menu_on_screen2);
        const bool health_on = !minimized && view.settings.enemy_health && !tag_rule.window && !(view.show_menu && !view.menu_on_screen2);
        // The mirrored eye has no matching desktop depth buffer or projection.
        const bool tags_visible = !mirrored && !minimized && !OverheadLabels::hidden(engine, false);
        if (tags_visible && !tag_rule.window && !(view.show_menu && !view.menu_on_screen2))
            scene.battle_marks = battle_marks(engine);
        const auto place_tags = [&](PresentedTags& layer, const engine::FrameCamera& eye, Viewport area, bool at_eye, int slot) {
            auto& tags = layer.tags;
            auto& tag_view = layer.tag_view;
            layer.tag_rule = tag_rule;
            if (at_eye) layer.tag_rule.own = false;
            layer.tags_shown = tags_on;
            layer.arrows_shown = arrows_on;
            tag_view.camera = eye;
            tag_view.widen = view_x_scale(screen, area);
            tag_view.wide_x = float(area.x);
            tag_view.wide_y = float(area.y);
            tag_view.wide_width = float(area.width);
            tag_view.wide_height = float(area.height);
            tag_view.window_height = float(height);
            // (Last frame's scale: ImGui sets it with the next NewFrame.)
            const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
            tag_view.scale_x = scale.x > 0 ? scale.x : 1.0f;
            tag_view.scale_y = scale.y > 0 ? scale.y : 1.0f;
            tags = collect_tags();
            if (split)
                for (auto& tag : tags) tag.own = tag.slot == slot;
            // Every shown tag's and mark's probes read in one go (on OpenGL ES
            // one pass and one read-back, GlRenderer::read_depths). None with
            // a window open: its panels may stand in the depth buffer, in
            // front of the own mark, the only one that shows then.
            struct Probed {
                OverheadLabel* tag{};
                std::size_t first{};
                std::vector<OcclusionProbe> probes;
            };
            std::vector<Probed> probed;
            std::vector<std::array<int, 2>> pixels;
            const auto probe_tag = [&](OverheadLabel& tag) {
                if (tag_rule.window || (!tag_shown(layer.tag_rule, tag, labels.players()) && !mark_shown(layer.tag_rule, tag))) return;
                auto probes = occlusion_probes(tag.head, tag_view);
                // One central sample per enemy. Desktop reads each pixel
                // separately. Player tags keep their three-point fade.
                if (tag.enemy && probes.size() > 1) probes.resize(1);
                const std::size_t first = pixels.size();
                for (const auto& probe : probes) pixels.push_back({int(probe.x), height - 1 - int(probe.y)});
                probed.push_back({&tag, first, std::move(probes)});
            };
            if (tags_on)
                for (auto& tag : tags) probe_tag(tag);
            if (health_on) {
                layer.enemies = enemy_labels(engine, tag_view);
                for (auto& tag : layer.enemies) probe_tag(tag);
            }
            const auto depths = !pixels.empty() ? renderer->read_depths(pixels, width, height) : std::vector<std::optional<float>>{};
            for (const auto& entry : probed) {
                auto& tag = *entry.tag;
                const bool hidden_now = occluded_in_picture(
                    entry.probes,
                    [&](float x, float y) -> std::optional<float> {
                        for (std::size_t k = 0; k < entry.probes.size(); ++k)
                            if (entry.probes[k].x == x && entry.probes[k].y == y) return depths[entry.first + k];
                        return std::nullopt;
                    },
                    tag_view.camera.projection);
                if (tag.enemy) {
                    const bool sampled = !entry.probes.empty() && depths[entry.first].has_value();
                    tag.occlusion = sampled && !hidden_now ? 0.0f : 1.0f;
                    continue;
                }
                tag.occlusion = split ? float(hidden_now) : labels.ease_occlusion(tag.key, hidden_now);
                if (hidden_now) view.traced_occlusion.insert(tag.key);
            }
        };
        if (tags_visible && (tags_on || arrows_on || health_on || !scene.battle_marks.empty())) {
            view.traced_occlusion.clear();
            if (split) {
                const auto& players = engine.get<engine::GameSystem>()->players;
                int left = -1, right = -1;
                for (int i = 0; i < 4; ++i)
                    if (players[std::size_t(i)].joined) (left < 0 ? left : right) = i;
                scene.second.emplace().battle_marks = scene.battle_marks;
                place_tags(scene, camera, halves[0], picture.at_eye, left);
                place_tags(*scene.second, other.camera, halves[1], other.at_eye, right);
            } else place_tags(scene, camera, wide, picture.at_eye, -1);
        }
        // A playing movie covers the screen with its current picture.
        // After its end Sofdec's last picture stays up until the stage
        // changes (the opening's end script switches a frame later).
        // A prediction can request a movie just before reaching its
        // hold. Leave the host decoder alone until that tick is sealed.
        if (!engine::previewing) {
            auto& movie_decoder = picture.movie_decoder;
            if (const auto* sound = engine.get<engine::SoundManager>(); sound && sound->movie() && !engine.rebooting()) {
                const auto* movie = sound->movie();
                if (const auto mark = movie_mark(movie->serial); !movie_decoder || picture.movie_serial != mark) {
                    movie_decoder = std::make_unique<MovieDecoder>(movie->video);
                    picture.movie_serial = mark;
                    picture.movie_stage = engine.stage_name();
                }
                // The picture the player's last frame took, from that frame's
                // second field on (none before the first).
                if (movie->visible >= 0 && movie_decoder->seek(std::size_t(movie->visible)) && !minimized) {
                    const bool fresh = movie_decoder->picture_id() != picture.movie_drawn;
                    const auto upload_start = std::chrono::steady_clock::now();
                    renderer->draw_movie(movie_decoder->rgba().data(), movie_decoder->width(), movie_decoder->height(), movie_decoder->picture_id(),
                                         screen, width, height);
                    if (fresh) {
                        picture.movie_drawn = movie_decoder->picture_id();
                        const auto& costs = movie_decoder->costs();
                        frame_stats_movie(costs.decode_ms, costs.convert_ms, costs.waited_ms,
                                          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - upload_start).count());
                    }
                }
            } else if (movie_decoder && picture.movie_stage == engine.stage_name()) {
                // A movie that stopped (a skip, the teardown) leaves the picture
                // its codec took last on the layer.
                if (sound && movie_mark(sound->movie_still().serial) == picture.movie_serial && sound->movie_still().picture >= 0)
                    movie_decoder->seek(std::size_t(sound->movie_still().picture));
                if (movie_decoder->rgba().empty())
                    movie_decoder.reset();
                else if (!minimized)
                    renderer->draw_movie(movie_decoder->rgba().data(), movie_decoder->width(), movie_decoder->height(), movie_decoder->picture_id(),
                                         screen, width, height);
            } else {
                movie_decoder.reset();
            }
        }
        if (!minimized) renderer->keep_picture(width, height);
    }
    return scene;
}

void set_menu_navigation(bool menus_take_input, bool cursor_always) {
    constexpr ImGuiConfigFlags nav = ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    auto& io = ImGui::GetIO();
    if (menus_take_input) io.ConfigFlags |= nav;
    else io.ConfigFlags &= ~nav;
    io.ConfigNavCursorVisibleAlways = cursor_always;
}

void set_ui_view(HostView* view) {
    g_ui_view = view;
    // (The backend reads no pad itself: menu_pad below gives ImGui player
    // 1's pad through pad_host.hpp's menu_keys.)
    if (view && view->draw) ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, nullptr, 0);
}

namespace {
// ImGui's gamepad keys from player 1's pad (pad_host.hpp menu_keys): with
// menu_buttons=layout (the default) the pad's own A / Cross activates and
// B / Circle goes back on every family (a Nintendo pad as its Nintendo
// layout reads it, a GameCube pad's A and B), whatever the game's bindings;
// with menu_buttons=bindings the game's A and B do.
void menu_pad(HostView& view) {
    const auto read = player1_menu_keys(view);
    if (!read) return; // (no pad: a UI test run's keys stay its own)
    const MenuKeys keys = *read;
    auto& io = ImGui::GetIO();
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    io.AddKeyEvent(ImGuiKey_GamepadFaceDown, keys.face_down);
    io.AddKeyEvent(ImGuiKey_GamepadFaceRight, keys.face_right);
    io.AddKeyEvent(ImGuiKey_GamepadFaceLeft, keys.face_left);
    io.AddKeyEvent(ImGuiKey_GamepadFaceUp, keys.face_up);
    io.AddKeyEvent(ImGuiKey_GamepadStart, keys.start);
    io.AddKeyEvent(ImGuiKey_GamepadBack, keys.back);
    io.AddKeyEvent(ImGuiKey_GamepadDpadUp, keys.up);
    io.AddKeyEvent(ImGuiKey_GamepadDpadDown, keys.down);
    io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, keys.left);
    io.AddKeyEvent(ImGuiKey_GamepadDpadRight, keys.right);
    io.AddKeyEvent(ImGuiKey_GamepadL1, keys.l1);
    io.AddKeyEvent(ImGuiKey_GamepadR1, keys.r1);
    io.AddKeyAnalogEvent(ImGuiKey_GamepadL2, keys.l2 > 0.1f, keys.l2);
    io.AddKeyAnalogEvent(ImGuiKey_GamepadR2, keys.r2 > 0.1f, keys.r2);
    const auto analog = [&](ImGuiKey k, float v) {
        const float value = std::clamp((v - 0.25f) / 0.75f, 0.0f, 1.0f);
        io.AddKeyAnalogEvent(k, value > 0.1f, value);
    };
    analog(ImGuiKey_GamepadLStickLeft, -keys.left_x);
    analog(ImGuiKey_GamepadLStickRight, keys.left_x);
    analog(ImGuiKey_GamepadLStickUp, keys.left_y);
    analog(ImGuiKey_GamepadLStickDown, -keys.left_y);
    analog(ImGuiKey_GamepadRStickLeft, -keys.right_x);
    analog(ImGuiKey_GamepadRStickRight, keys.right_x);
    analog(ImGuiKey_GamepadRStickUp, keys.right_y);
    analog(ImGuiKey_GamepadRStickDown, -keys.right_y);
}
} // namespace

void feed_menu_pad(HostView& view) { menu_pad(view); }

std::optional<MenuKeys> player1_menu_keys(HostView& view) {
    SDL_Gamepad* pad = view.menu_pad_override ? view.menu_pad_override : view.gamepads.empty() ? nullptr : view.gamepads.front();
    std::optional<MenuKeys> result;
    if (pad) {
        const PadFamily family = view.family_of(pad);
        result = menu_keys(view.settings, family, read_pad(pad, family), family != PadFamily::gamecube || trigger_clicks(pad));
    }
#ifdef DW4_STEAMVR
    // Title login and host panels read these keys separately from the game.
    // Return a neutral pad on disconnect so a menu cannot keep scrolling.
    if (view.steamvr && !view.menu_pad_override) {
        if (!result) result.emplace();
        const auto& [left, right] = view.steamvr->hands();
        if (left.connected) {
            result->face_left |= left.primary;
            result->face_up |= left.secondary;
            result->start |= left.click;
            result->l1 |= left.grip > .6f;
            result->face_right |= left.trigger > .55f;
            // ImGui uses the D-pad for focus and the analog stick for
            // scrolling. Give both Touch sticks the same navigation.
            if (std::abs(left.stick_y) >= std::abs(left.stick_x)) {
                result->up |= left.stick_y > .5f;
                result->down |= left.stick_y < -.5f;
            } else {
                result->right |= left.stick_x > .5f;
                result->left |= left.stick_x < -.5f;
            }
        }
        if (right.connected) {
            result->face_down |= right.primary || right.trigger > .55f;
            result->face_right |= right.secondary;
            result->r1 |= right.grip > .6f;
            result->up |= right.stick_y > .65f;
            result->down |= right.stick_y < -.65f;
            result->right |= right.stick_x > .65f;
            result->left |= right.stick_x < -.65f;
        }
    }
#endif
    return result;
}

bool menu_pad_held(HostView& view) {
    const auto read = player1_menu_keys(view);
    if (!read) return false;
    const MenuKeys k = *read;
    const auto off = [](float v) { return std::abs(v) > 0.25f; };
    return k.face_down || k.face_right || k.face_left || k.face_up || k.start || k.back || k.up || k.down || k.left || k.right || k.l1 ||
           k.r1 || k.l2 > 0.1f || k.r2 > 0.1f || off(k.left_x) || off(k.left_y) || off(k.right_x) || off(k.right_y);
}

void new_ui_frame(bool test_gamepad) {
    if (g_ui_view && g_ui_view->window) update_ui_scale(g_ui_view->window, g_ui_view->settings, g_ui_view->test_run);
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    // (The adapter's ports and the Wii driver also while the menus take the input.)
    if (g_ui_view) update_controllers(*g_ui_view);
    if (g_ui_view) menu_pad(*g_ui_view);
    if (test_gamepad) ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_HasGamepad;
    ImGui::NewFrame();
}

// The tags' size on this window.
static float tag_scale(const HostView& view, const PresentedScene& scene) {
    return std::max(float(scene.height) / scene.tag_view.scale_y / 960.0f * float(view.settings.label_scale) / 100.0f, 0.5f);
}

static void draw_tag_layer(HostView& view, const PresentedTags& scene, float size, bool split) {
    draw_battle_marks(ImGui::GetBackgroundDrawList(), scene.tag_view, scene.battle_marks);
    if (!scene.tags_shown && scene.enemies.empty()) return;
    const auto draw = [&](const std::vector<OverheadLabel>& tags) {
        draw_overhead_labels(ImGui::GetBackgroundDrawList(), tags, scene.tag_view, scene.tag_rule, view.labels.players(), size,
                             view.settings.label_numbers, view.tag_font,
                             std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(),
                             split ? nullptr : &view.labels.stacking());
    };
    // (A mark takes over from the name tag of its member, the AFK mark too.)
    if (!scene.tags_shown) draw(scene.enemies);
    else if (!scene.enemies.empty()) {
        auto all = scene.arrows_shown ? view.arrows.unmarked(scene.tags) : scene.tags;
        all.insert(all.end(), scene.enemies.begin(), scene.enemies.end());
        draw(all);
    } else if (scene.arrows_shown) draw(view.arrows.unmarked(scene.tags));
    else draw(scene.tags);
}

void draw_tags(HostView& view, const PresentedScene& scene) {
    if (!scene.second) return draw_tag_layer(view, scene, tag_scale(view, scene), false);
    auto* list = ImGui::GetBackgroundDrawList();
    const auto draw = [&](const PresentedTags& layer) {
        const auto& v = layer.tag_view;
        const float bottom = v.window_height - v.wide_y;
        list->PushClipRect({v.wide_x / v.scale_x, (bottom - v.wide_height) / v.scale_y},
                           {(v.wide_x + v.wide_width) / v.scale_x, bottom / v.scale_y}, true);
        draw_tag_layer(view, layer, tag_scale(view, scene), true);
        list->PopClipRect();
    };
    draw(scene);
    draw(*scene.second);
}

HudFrame hud_frame(const PresentedScene& scene) {
    const ImVec2 dpi = ImGui::GetIO().DisplayFramebufferScale;
    const auto box = [&](const Viewport& v) { return viewport_box(v.x, v.y, v.width, v.height, scene.height, dpi.x, dpi.y); };
    return {box(scene.wide), box(scene.screen)};
}

void draw_combat_meter(HostView& view, const PresentedScene& scene, engine::Engine& engine, CombatReadout readout) {
    view.zones.report(HudZone::combat_meter, {});
    if (!view.settings.visibility.combat_meter || !readout.player || (view.show_menu && !view.menu_on_screen2) ||
        OverheadLabels::hidden(engine) || engine.timed_run().summary()) return;
    const auto area = hud_frame(scene).wide;
    if (area.empty()) return;
    const float unit = std::clamp(area.height() / 640.0f, 0.6f, 3.0f);
    auto* const font = ImGui::GetFont();
    const float size = 16 * unit;
    const auto width = [&](const char* text) { return font->CalcTextSizeA(size, 10000, 0, text).x; };
    const std::string player = "P" + std::to_string(readout.player);
    const std::string period = std::to_string(readout.seconds) + " / 60 s";
    const auto dps = std::to_string(readout.dps), exp = std::to_string(readout.exp_per_minute);
    const float w = std::max(176 * unit, width("EXP/min") + std::max(width(dps.c_str()), width(exp.c_str())) + 36 * unit);
    const float h = 74 * unit, gap = 10 * unit;
    if (w + 2 * gap > area.width()) return;
    // Let the ping, boss bar, map and chat choose first. Leave the centre
    // free for combat, even if neither edge has room this frame.
    const auto occupied = view.zones.boxes();
    for (const float x : {area.left + gap, area.right - gap - w}) {
        const float top = area.top + (engine.timed_run().active() ? 94 * unit : gap);
        for (float y = top; y + h < area.top + area.height() * 0.65f; y += 12 * unit) {
            const HudBox box{x, y, x + w, y + h};
            if (std::any_of(occupied.begin(), occupied.end(), [&](const HudBox& used) { return box.overlaps(used); })) continue;
            auto* const draw = ImGui::GetBackgroundDrawList();
            const auto ink = IM_COL32(241, 247, 255, 255), cyan = IM_COL32(111, 226, 255, 255);
            draw->AddRectFilled({x, y}, {x + w, y + h}, IM_COL32(6, 15, 37, 218), 5 * unit);
            draw->AddRectFilled({x, y + h - 2 * unit}, {x + w * float(readout.seconds) / 60, y + h}, cyan);
            const auto row = [&](int line, const char* label, const char* value, ImU32 colour) {
                const float ty = y + (6 + 21 * line) * unit;
                draw->AddText(font, size, {x + gap, ty}, colour, label);
                draw->AddText(font, size, {x + w - gap - width(value), ty}, colour, value);
            };
            row(0, player.c_str(), period.c_str(), cyan);
            row(1, "DPS", dps.c_str(), ink);
            row(2, "EXP/min", exp.c_str(), ink);
            view.zones.report(HudZone::combat_meter, box);
            return;
        }
    }
}

void draw_attack_warnings(HostView& view, const PresentedScene& scene, engine::Engine& engine) {
    view.zones.report(HudZone::warning, {});
    if (!view.settings.visibility.warnings || (view.show_menu && !view.menu_on_screen2) || OverheadLabels::hidden(engine)) return;
    const auto area = hud_frame(scene).wide;
    if (area.empty()) return;
    const float unit = std::clamp(area.height() / 640.0f, 0.6f, 3.0f);
    auto* const draw = ImGui::GetBackgroundDrawList();
    const float cx = (area.left + area.right) * 0.5f;
    float cy = area.top + 0.21f * area.height();
    const auto hints = attack_hints(engine, view.slots);
    for (std::size_t slot = 0; slot < hints.size(); ++slot) {
        const auto& hint = hints[slot];
        if (!hint.ticks) continue;
        const char* text = "Incoming attack";
        ImU32 ink = IM_COL32(255, 206, 93, 255);
        int duration = 36;
        switch (hint.kind) {
        case Danger::strike: break;
        case Danger::area: text = "Area attack"; duration = 72; break;
        case Danger::poison: text = "Poison"; ink = IM_COL32(168, 255, 128, 255); break;
        case Danger::explosion: text = "Explosion"; ink = IM_COL32(255, 133, 87, 255); duration = 48; break;
        case Danger::ring: text = "Ring attack"; duration = 72; break;
        case Danger::cross: text = "Cross attack"; duration = 72; break;
        }
        const std::string label = "P" + std::to_string(slot + 1) + "   " + text;
        const float font = 16 * unit;
        const float w = ImGui::GetFont()->CalcTextSizeA(font, 1000, 0, label.c_str()).x;
        const float half = 0.5f * w + 23 * unit;
        const float x = cx - half, y = cy - 14 * unit;
        const auto point = [=](float dx, float dy) { return ImVec2(x + (16 + dx) * unit, cy + dy * unit); };
        draw->AddRectFilled({x, y}, {cx + half, cy + 14 * unit}, IM_COL32(5, 12, 32, 235), 5 * unit);
        // Shape and words both distinguish the threats without colour.
        if (hint.kind == Danger::poison) {
            draw->AddTriangleFilled(point(0, -9), point(-5, 0), point(5, 0), ink);
            draw->AddCircleFilled(point(0, 1), 5 * unit, ink);
        } else if (hint.kind == Danger::explosion) {
            for (int j = 0; j < 4; ++j) {
                const float a = float(j) * 0.78539816f;
                draw->AddLine(point(-8 * std::cos(a), -8 * std::sin(a)), point(8 * std::cos(a), 8 * std::sin(a)), ink, 2 * unit);
            }
        } else if (hint.kind == Danger::cross) {
            draw->AddLine(point(-7, 0), point(7, 0), ink, 3 * unit);
            draw->AddLine(point(0, -7), point(0, 7), ink, 3 * unit);
        } else if (hint.kind == Danger::strike) {
            draw->AddTriangle(point(0, -8), point(-8, 6), point(8, 6), ink, 2 * unit);
        } else {
            draw->AddCircle(point(0, 0), 7 * unit, ink, 16, 2 * unit);
            if (hint.kind == Danger::area) draw->AddCircleFilled(point(0, 0), 3 * unit, ink);
        }
        draw->AddText(ImGui::GetFont(), font, point(13, -9), ink, label.c_str());
        const float time = std::min(1.0f, float(hint.ticks) / float(duration));
        draw->AddLine({x + 4 * unit, cy + 11 * unit}, {x + 4 * unit + time * (2 * half - 8 * unit), cy + 11 * unit}, ink, 2 * unit);
        view.zones.report(HudZone::warning, {x, y, cx + half, cy + 14 * unit});
        cy += 31 * unit;
    }
}

void draw_team_arrows(HostView& view, const PresentedScene& scene, const engine::Engine& engine) {
    if (!scene.arrows_shown) {
        view.arrows.reset();
        return;
    }
    TeamArrows::Input input;
    input.labels = scene.tags;
    input.view = &scene.tag_view;
    input.picture = hud_frame(scene).wide;
    input.taken = view.zones.boxes();
    input.own_slot = view.slots.own;
    input.picture_slot = engine.picture_slot();
    input.lobby = engine.main_lobby();
    input.scale = tag_scale(view, scene);
    input.numbers = view.settings.label_numbers;
    input.now = view.hud_clock(engine);
    input.font = view.tag_font;
    view.arrows.draw(ImGui::GetBackgroundDrawList(), input);
}

void render_ui() {
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void write_bmp(const std::string& path, int width, int height, const std::vector<std::uint8_t>& rgba) {
    std::ofstream out(path, std::ios::binary);
    const int row = width * 3;
    const int pad = (4 - row % 4) % 4;
    const std::uint32_t size = 54 + std::uint32_t((row + pad) * height);
    auto u32 = [&](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](std::uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    out.write("BM", 2);
    u32(size); u32(0); u32(54); u32(40); u32(std::uint32_t(width)); u32(std::uint32_t(height));
    u16(1); u16(24); u32(0); u32(size - 54); u32(2835); u32(2835); u32(0); u32(0);
    const char zeros[3]{};
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto* p = &rgba[std::size_t((y * width + x) * 4)];
            const char bgr[3]{char(p[2]), char(p[1]), char(p[0])};
            out.write(bgr, 3);
        }
        out.write(zeros, pad);
    }
}

void write_screenshot(const std::string& path, int width, int height) {
    std::vector<std::uint8_t> pixels(std::size_t(width * height * 4));
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    write_bmp(path, width, height, pixels);
}

namespace {
// DW4_FRAME_STATS=SECONDS (any platform; on Android --env in dw4args): every
// SECONDS a line with the presents per second and the percentiles of the
// present interval, of the pass's own work up to the swap (input, the
// steps, drawing the scene and the menus) and of the swap's wait (vsync, the
// GPU), and the frame rate the display runs at: frame pacing on a device.
// It also counts the presents by the engine steps since the one before (0:
// the picture repeats, 1, 2 or more: a step skipped on the screen) and how
// often a 0 and a 2+ follow each other (the jitter of a 59.94 Hz game on a
// 60 Hz panel shows as a lone 0 every ~16.7 s; pairs in a row are judder).
struct FrameStats {
    double period = 0;
    std::chrono::steady_clock::time_point started, last_swap;
    std::vector<float> interval, work, swap, step;
    std::vector<float> screen2; // the second screen's frames (screen2.hpp)
    std::size_t screen2_swaps = 0;
    std::vector<float> movie_decode, movie_convert, movie_waited, movie_upload; // a movie's new pictures (frame_stats_movie)
    std::size_t steps_at_present = 0;           // s.step.size() at the last present
    std::array<std::size_t, 3> by_steps{};      // presents after 0, 1, 2+ steps
    std::size_t flips = 0;                      // a 0 next to a 2+
    int previous_bucket = 1;
};
FrameStats& frame_stats_state() {
    static FrameStats stats = [] {
        FrameStats s;
        if (const char* text = std::getenv("DW4_FRAME_STATS")) s.period = std::atof(text);
        return s;
    }();
    return stats;
}
void frame_stats_step_into(FrameStats& s, double ms) {
    if (s.period > 0) s.step.push_back(float(ms));
}

float percentile(std::vector<float>& values, double p) {
    if (values.empty()) return 0;
    const auto at = std::size_t(std::clamp(p, 0.0, 1.0) * double(values.size() - 1) + 0.5);
    std::nth_element(values.begin(), values.begin() + std::ptrdiff_t(at), values.end());
    return values[at];
}
void frame_stats(HostView& view, std::chrono::steady_clock::time_point before_swap) {
    auto& s = frame_stats_state();
    if (s.period <= 0) return;
    const auto now = std::chrono::steady_clock::now();
    if (s.started == std::chrono::steady_clock::time_point{}) {
        s.started = s.last_swap = now;
        return;
    }
    const auto ms = [](auto a, auto b) { return float(std::chrono::duration<double, std::milli>(b - a).count()); };
    s.interval.push_back(ms(s.last_swap, now));
    if (view.pass_started != std::chrono::steady_clock::time_point{} && view.pass_started <= before_swap) s.work.push_back(ms(view.pass_started, before_swap));
    s.swap.push_back(ms(before_swap, now));
    s.last_swap = now;
    {
        const std::size_t since = s.step.size() - s.steps_at_present;
        s.steps_at_present = s.step.size();
        const int bucket = since >= 2 ? 2 : int(since);
        ++s.by_steps[std::size_t(bucket)];
        if ((bucket == 0 && s.previous_bucket == 2) || (bucket == 2 && s.previous_bucket == 0)) ++s.flips;
        s.previous_bucket = bucket;
    }
    const double elapsed = std::chrono::duration<double>(now - s.started).count();
    if (elapsed < s.period) return;
    const std::size_t presents = s.interval.size();
    float display_hz = 0;
    if (view.window)
        if (const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(view.window))) display_hz = mode->refresh_rate;
    const std::size_t steps = s.step.size();
    std::printf("frames: %.1f presents/s over %.1f s (display %.0f Hz); interval p50 %.2f p90 %.2f p99 %.2f max %.2f ms; "
                "work p50 %.2f p90 %.2f p99 %.2f max %.2f ms; swap p50 %.2f p99 %.2f ms; %.1f steps/s, step p50 %.2f p90 %.2f p99 %.2f max %.2f ms\n",
                double(presents) / elapsed, elapsed, double(display_hz), double(percentile(s.interval, 0.5)), double(percentile(s.interval, 0.9)),
                double(percentile(s.interval, 0.99)), double(percentile(s.interval, 1.0)), double(percentile(s.work, 0.5)),
                double(percentile(s.work, 0.9)), double(percentile(s.work, 0.99)), double(percentile(s.work, 1.0)),
                double(percentile(s.swap, 0.5)), double(percentile(s.swap, 0.99)), double(steps) / elapsed, double(percentile(s.step, 0.5)),
                double(percentile(s.step, 0.9)), double(percentile(s.step, 0.99)), double(percentile(s.step, 1.0)));
    std::printf("frames: presents after 0 / 1 / 2+ steps: %zu / %zu / %zu, a 0 next to a 2+: %zu\n", s.by_steps[0], s.by_steps[1], s.by_steps[2],
                s.flips);
    if (!s.screen2.empty())
        std::printf("frames: second screen %.1f frames/s (%.1f drawn and swapped), p50 %.2f p90 %.2f p99 %.2f max %.2f ms\n",
                    double(s.screen2.size()) / elapsed, double(s.screen2_swaps) / elapsed, double(percentile(s.screen2, 0.5)),
                    double(percentile(s.screen2, 0.9)), double(percentile(s.screen2, 0.99)), double(percentile(s.screen2, 1.0)));
    if (!s.movie_upload.empty())
        std::printf("frames: movie %.1f pictures/s; decoding p50 %.2f p99 %.2f max %.2f ms, RGBA p50 %.2f p99 %.2f ms (the worker); "
                    "waited p50 %.2f p99 %.2f max %.2f ms, upload and draw p50 %.2f p99 %.2f max %.2f ms (the pass)\n",
                    double(s.movie_upload.size()) / elapsed, double(percentile(s.movie_decode, 0.5)), double(percentile(s.movie_decode, 0.99)),
                    double(percentile(s.movie_decode, 1.0)), double(percentile(s.movie_convert, 0.5)), double(percentile(s.movie_convert, 0.99)),
                    double(percentile(s.movie_waited, 0.5)), double(percentile(s.movie_waited, 0.99)), double(percentile(s.movie_waited, 1.0)),
                    double(percentile(s.movie_upload, 0.5)), double(percentile(s.movie_upload, 0.99)), double(percentile(s.movie_upload, 1.0)));
    std::fflush(stdout);
    s.screen2.clear();
    s.screen2_swaps = 0;
    s.movie_decode.clear();
    s.movie_convert.clear();
    s.movie_waited.clear();
    s.movie_upload.clear();
    s.interval.clear();
    s.work.clear();
    s.swap.clear();
    s.step.clear();
    s.steps_at_present = 0;
    s.by_steps = {};
    s.flips = 0;
    s.started = now;
}
} // namespace

void frame_stats_step(double ms) { frame_stats_step_into(frame_stats_state(), ms); }

void frame_stats_screen2(double ms, bool swapped) {
    if (auto& s = frame_stats_state(); s.period > 0) {
        s.screen2.push_back(float(ms));
        s.screen2_swaps += swapped ? 1 : 0;
    }
}

void frame_stats_movie(double decode_ms, double convert_ms, double waited_ms, double upload_ms) {
    if (auto& s = frame_stats_state(); s.period > 0) {
        s.movie_decode.push_back(float(decode_ms));
        s.movie_convert.push_back(float(convert_ms));
        s.movie_waited.push_back(float(waited_ms));
        s.movie_upload.push_back(float(upload_ms));
    }
}

void finish_present(HostView& view, engine::Engine& engine, const std::function<void()>& swapped) {
    // Keep about three frames of audio queued across frame hitches.
    if (view.audio) {
        const int queued = SDL_GetAudioStreamQueued(view.audio) / int(2 * sizeof(std::int16_t));
        if (queued < kAudioFrameSamples * 2) mix_audio(view, engine, kAudioFrameSamples * 3 - queued);
    }
    // (The frame's GL errors, the scene's and the menus': DW4_GL_CHECK.)
    if (view.renderer && view.renderer->checking_gl()) view.renderer->check_gl_errors("in the frame");
#ifdef DW4_STEAMVR
    if (view.steamvr) {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(view.window, &w, &h);
        view.steamvr->finish(w, h);
    }
#endif
    const auto before_swap = std::chrono::steady_clock::now();
    if (!SDL_GL_SwapWindow(view.window) && !std::exchange(view.swap_failed, true)) std::cerr << "renderer: no swap: " << SDL_GetError() << '\n';
#ifdef DW4_STEAMVR
    if (view.steamvr) view.steamvr->after_swap();
#endif
    if (swapped) swapped();
    frame_stats(view, before_swap);
    // (About once per second: glGetError may wait for the driver's thread.)
    if (view.renderer && before_swap - view.gl_checked >= std::chrono::seconds(1)) {
        view.gl_checked = before_swap;
        view.renderer->check_gl_errors("in the last second");
    }
    // A minimized window's swap does not wait for the display: the loop
    // would spin and take the CPU from a second game on this PC (two games
    // for one online room, round 62). Its passes are spaced 4 ms apart (the
    // steps keep their own clock).
    if (
#ifdef DW4_STEAMVR
        !view.steamvr && // WaitGetPoses already paces the headset.
#endif
        (SDL_GetWindowFlags(view.window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED))) SDL_DelayPrecise(4'000'000);
    {
        const auto now = std::chrono::steady_clock::now();
        const double seconds = std::chrono::duration<double>(now - view.last_present).count();
        view.last_present = now;
        view.present_interval += (std::min(seconds, 0.1) - view.present_interval) * 0.1;
        if (view.dev.presenting()) view.present_interval = 1.0 / view.dev.hz;
        view.frame_times[view.frame_time_at++ % view.frame_times.size()] = float(seconds * 1000.0);
        view.last_present_seconds = seconds;
    }
}

void pace_presents(HostView& view, bool network) {
    if (!view.test_run) {
        if (view.window && view.last_present - view.display_asked >= std::chrono::seconds(1)) {
            view.display_asked = view.last_present;
            const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(view.window));
            view.display_hz = mode ? double(mode->refresh_rate) : 0.0;
        }
        const auto interval = std::chrono::nanoseconds(1'000'000'000LL / held_rate(view.settings.fps_limit, view.display_hz, network));
        view.next_present += interval;
        const auto now = std::chrono::steady_clock::now();
        if (view.next_present > now)
            SDL_DelayPrecise(Uint64(std::chrono::duration_cast<std::chrono::nanoseconds>(view.next_present - now).count()));
        else if (now - view.next_present > interval * 4)
            view.next_present = now;
    }
}

namespace {
bool g_menu_expand = false, g_menu_still = false;
} // namespace

void set_menu_picture_hooks(bool expand, bool still) {
    g_menu_expand = expand;
    g_menu_still = still;
}

bool menu_still() { return g_menu_still; }

int f1_tree_flags(int flags) { return g_menu_expand ? flags | ImGuiTreeNodeFlags_DefaultOpen : flags; }

int msaa_levels_offered() {
    // Only the levels the GPU has (GL_MAX_SAMPLES: 4 on the AYN Thor's
    // Adreno 740; a PC's GPU has 8 or more).
    static const int offered = [] {
        GLint most = 0;
        glGetIntegerv(GL_MAX_SAMPLES, &most);
        int count = 1;
        while (count < 4 && (most <= 0 || menu::kMsaaValues[count] <= most)) ++count;
        return count;
    }();
    return offered;
}

int texture_filters_offered(const GlRenderer::Caps& caps) {
    int count = 6;
    if (!caps.anisotropic) count = 2;
    else
        while (count > 2 && float(anisotropy(TextureFilter(count - 1))) > caps.max_anisotropy) --count;
    return count;
}

namespace {
struct PageChoice {
    SettingsPage page;
    const char* key;   // DW4_MENU_SECTION
    const char* title;
    const char* group; // first page of each group
};
constexpr PageChoice pages[] = {
    {SettingsPage::general,  "General",  "General",     "GAME"},
    {SettingsPage::play,     "Play",     "Play",        nullptr},
    {SettingsPage::states,   "States",   "Save states", nullptr},
    {SettingsPage::display,  "Display",  "Display",     "PICTURE & SOUND"},
    {SettingsPage::graphics, "Graphics", "Graphics",    nullptr},
    {SettingsPage::hud,      "HUD",      "HUD",         nullptr},
    {SettingsPage::minimap,  "Minimap",  "Minimap",     nullptr},
    {SettingsPage::audio,    "Audio",    "Audio",       nullptr},
    {SettingsPage::players,  "Players",  "Players",     "SOCIAL"},
    {SettingsPage::chat,     "Chat",     "Chat",        nullptr},
    {SettingsPage::updates,  "Updates",  "Updates",     "SYSTEM"},
    {SettingsPage::mods,     "Mods",     "Mods",        nullptr},
};

const PageChoice& current_page(const HostView& view) {
    for (const auto& page : pages)
        if (page.page == view.settings_page) return page;
    return pages[0];
}

// Keep enough room for both the label and the current value. On narrow
// displays a label goes above the control, offered at the full column width.
void field_label(const char* label, float value_width) {
    const float width = ImGui::GetContentRegionAvail().x;
    const float label_width = ImGui::CalcTextSize(label).x + ImGui::GetStyle().ItemSpacing.x;
    value_width = std::max(value_width, 10 * ImGui::GetFontSize());
    const float split = std::max(label_width, std::min(width * .50f, width - value_width));
    const bool beside = label_width + value_width <= width;
    const float start = ImGui::GetCursorPosX();
    if (beside) ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    if (beside) ImGui::SameLine(start + split);
    ImGui::SetNextItemWidth(-1);
}

bool settings_choice(const char* label, int& value, const char* const* names, int count) {
    float widest = 0;
    for (int i = 0; i < count; ++i) widest = std::max(widest, ImGui::CalcTextSize(names[i]).x);
    field_label(label, widest + ImGui::GetFrameHeight() + 2 * ImGui::GetStyle().FramePadding.x);
    ImGui::PushID(label);
    const bool changed = ImGui::Combo("##choice", &value, names, count);
    ImGui::PopID();
    return changed;
}

bool settings_slider(const char* label, int& value, int lo, int hi, const char* format) {
    settings_label(label);
    ImGui::PushID(label);
    const bool changed = ImGui::SliderInt("##slider", &value, lo, hi, format);
    ImGui::PopID();
    return changed;
}

bool settings_toggle(const char* label, bool& on) {
    if (ImGui::CalcTextSize(label).x + ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x <= ImGui::GetContentRegionAvail().x)
        return ImGui::Checkbox(label, &on);
    ImGui::PushID(label);
    ImGui::BeginGroup();
    bool changed = ImGui::Checkbox("##check", &on);
    ImGui::SameLine();
    ImGui::TextWrapped("%s", label);
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        on = !on;
        changed = true;
    }
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}
} // namespace

SettingsPage begin_settings_page(HostView& view, float scroll_y) {
    auto& request = view.menu_section;
    if (request == "Screen2") view.settings_page = SettingsPage::hud;
    else if (!request.empty()) {
        for (const auto& page : pages)
            if (request == page.key || request == page.title) {
                view.settings_page = page.page;
                request.clear();
                break;
            }
    }

    // The full index must fit without its own scrollbar. Keep the content
    // column wide enough for a two-column form on the default PC window.
    const auto& style = ImGui::GetStyle();
    const float em = ImGui::GetFontSize();
    const auto room = ImGui::GetContentRegionAvail();
    const float side = std::max(9.8f * em, ImGui::CalcTextSize("PICTURE & SOUND").x + 2 * style.WindowPadding.x);
    const float height = 2 * style.WindowPadding.y + float(std::size(pages)) * ImGui::GetFrameHeightWithSpacing()
                       + 4 * ImGui::GetTextLineHeightWithSpacing() + 3 * ImGui::GetFrameHeight() * .5f;
    if (room.x >= side + 26 * em + style.ItemSpacing.x && room.y >= height) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(.065f, .094f, .14f, 1));
        ImGui::BeginChild("##categories", ImVec2(side, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(.10f, .50f));
        ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(.10f, .34f, .47f, 1));
        for (const auto& page : pages) {
            if (page.group) {
                if (page.page != pages[0].page) ImGui::Dummy(ImVec2(0, ImGui::GetFrameHeight() * .5f - style.ItemSpacing.y));
                ImGui::TextColored(ImVec4(.52f, .8f, .9f, 1), "%s", page.group);
            }
            const bool active = view.settings_page == page.page;
            if (ImGui::Selectable(page.title, active, 0, ImVec2(0, ImGui::GetFrameHeight()))) view.settings_page = page.page;
            if (active) {
                const auto top = ImGui::GetItemRectMin();
                ImGui::GetWindowDrawList()->AddRectFilled(top, ImVec2(top.x + ui_px(3), ImGui::GetItemRectMax().y),
                                                          IM_COL32(88, 224, 240, 255));
            }
        }
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::SameLine();
    } else {
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##category", current_page(view).title, ImGuiComboFlags_HeightLargest)) {
            for (const auto& page : pages) {
                const bool active = page.page == view.settings_page;
                if (ImGui::Selectable(page.title, active)) view.settings_page = page.page;
                if (active) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
    }

    const auto& page = current_page(view);
    if (scroll_y >= 0) ImGui::SetNextWindowScroll(ImVec2(0, scroll_y));
    ImGui::BeginChild(page.key, ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PushTextWrapPos(0);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(style.ItemSpacing.x, style.ItemSpacing.y + ui_px(3)));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ui_px(3));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.52f, .9f, 1, 1));
    ImGui::SeparatorText(page.title);
    ImGui::PopStyleColor();
    return page.page;
}

void end_settings_page() {
    ImGui::PopStyleVar(2);
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
}

void settings_label(const char* label) { field_label(label, 0); }

void settings_help(const char* text) {
    if (!text || !*text) return;
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort)) {
        if (!ImGui::BeginTooltip()) return;
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 25);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

void settings_map_section(HostView& view) {
    auto& map = view.settings.minimap;
    ImGui::PushID("global_map");
    if (bool on = map.enabled; ImGui::Checkbox("Global minimap", &on))
        ops::set_map_option(host_ops(view), &MapOptions::enabled, on);
    ImGui::TextWrapped("Off restores the original dungeon map after you use its map recorder.");
    ImGui::BeginDisabled(!map.enabled);
    if (bool fit = map.fit; ImGui::Checkbox("Fit whole area", &fit))
        ops::set_map_option(host_ops(view), &MapOptions::fit, fit);
    for (const auto& scale : kMapScales) {
        ImGui::BeginDisabled(map.fit && scale.value == &MapOptions::zoom);
        int value = map.*scale.value;
        if (settings_slider(scale.label, value, scale.low, scale.high, "%d%%"))
            ops::set_map_scale(host_ops(view), scale, value);
        ImGui::EndDisabled();
    }
    ImGui::SeparatorText("Markers");
    float label_width = 0;
    for (const auto& layer : kMapLayers) label_width = std::max(label_width, ImGui::CalcTextSize(layer.label).x);
    const auto& style = ImGui::GetStyle();
    const float cell = label_width + 2 * ImGui::GetFrameHeight() + style.ItemSpacing.x + style.ItemInnerSpacing.x + 2 * style.CellPadding.x;
    if (ImGui::BeginTable("layers", ImGui::GetContentRegionAvail().x >= 2 * cell ? 2 : 1)) {
        for (const auto& layer : kMapLayers) {
            ImGui::TableNextColumn();
            GlobalMap::legend(layer);
            bool visible = map.*layer.visible;
            if (settings_toggle(layer.label, visible)) ops::set_map_option(host_ops(view), layer.visible, visible);
        }
        ImGui::EndTable();
    }
    ImGui::EndDisabled();
    ImGui::PopID();
}

std::string missing_model_text(const HostView& view) {
#ifdef _WIN32
    if (view.extra_forms && !view.extra_forms->loaded())
        return std::string(kKuzuhamonFile.name) + ", the model of Kuzuhamon MM, is not here: she looks like Agumon. The check for updates "
               "downloads it, or put the file from the release page beside DW4_PC.exe.";
#else
    (void)view;
#endif
    return {};
}

void settings_updates_section(HostView& view) {
    bool enabled = view.settings.auto_update;
    if (ImGui::Checkbox("Automatic updates", &enabled)) ops::set_auto_update(host_ops(view), enabled);
    ImGui::TextWrapped("Check GitHub at startup. Verified updates install when you close the game.");
    ImGui::BeginDisabled(!enabled || view.test_run);
    if (ImGui::Button("Check now")) view.updates.check();
    ImGui::EndDisabled();
    if (!view.test_run) ImGui::TextWrapped("%s", view.updates.status().c_str());
    if (const auto text = missing_model_text(view); !text.empty()) ImGui::TextWrapped("%s", text.c_str());
}

// The comfort update's switches of one section (the table in comfort_options.hpp).
static void comfort_checkboxes(HostView& view, ComfortPage page) {
    for (const auto& s : kComfortSwitches) {
        if (s.page != page) continue;
        if (bool on = view.settings.comfort.*s.on; settings_toggle(s.label, on)) ops::set_comfort(host_ops(view), s.on, on);
        settings_help(s.note);
    }
}

void settings_play_section(HostView&, bool online, const std::function<bool(const PlayRow&)>& shown, const std::function<const char*(const PlayRow&)>& lock,
                           const std::function<void(const PlayRow&, bool)>& set) {
    if (!shown || !lock || !set) return;
    // Use the shared play table for every control, including future rows.
    enum class Group { combat, travel, inventory };
    const auto category = [](const PlayRow& row) {
        if (row.on == &PlayOptions::fight_rules || row.on == &PlayOptions::aim_help ||
            row.on == &PlayOptions::easy_specials || row.on == &PlayOptions::heal_technique) return Group::combat;
        if (row.on == &PlayOptions::area_at_once || row.on == &PlayOptions::hole_services ||
            row.on == &PlayOptions::lobby_digivolve || row.on == &PlayOptions::skip_film) return Group::travel;
        return Group::inventory;
    };
    if (const char* reason = lock(kPlayRows[0])) ImGui::TextDisabled("%s", reason);
    for (auto group : {Group::combat, Group::travel, Group::inventory}) {
        if (group == Group::travel) ImGui::SeparatorText("Travel & digivolution");
        if (group == Group::inventory) ImGui::SeparatorText("Menus & storage");
        for (const auto& row : kPlayRows) {
            if (category(row) != group || !play_visible(row, online)) continue;
            const char* why = lock(row);
            int choice = shown(row) ? 1 : 0;
            ImGui::BeginDisabled(why != nullptr);
            if (settings_choice(row.label, choice, row.names, 2)) set(row, choice == 1);
            ImGui::EndDisabled();
            if (why) settings_help((std::string(row.note) + " " + why).c_str());
            else if (row.rule && !online) settings_help((std::string(row.note) + " From the next stage change.").c_str());
            else settings_help(row.note);
        }
    }
}

void settings_travel_section(HostView& view, const std::function<std::string()>& refusal, const std::function<void()>& open) {
    if (!engine::travel::offered()) return;
    ImGui::PushTextWrapPos(0.0f);
    comfort_checkboxes(view, ComfortPage::general);
    const std::string why = refusal ? refusal() : std::string("Not now.");
    ImGui::BeginDisabled(!open || !why.empty());
    if (ImGui::Button(kOpenTravel) && open) open();
    ImGui::EndDisabled();
    if (!why.empty()) ImGui::TextDisabled("%s", why.c_str());
    ImGui::PopTextWrapPos();
}

void settings_hud_section(HostView& view) {
    auto& settings = view.settings;
    if (ImGui::CollapsingHeader("HUD layout and effects", f1_tree_flags(0))) {
        const auto index = layout_index(settings.camera.view, dual_hud(settings));
        auto layout = settings.layouts[index];
        ImGui::TextWrapped("Layout for %s. Auto keeps the usual position. 0%% is left or top, 100%% right or bottom.", kHudProfiles[index]);
        for (const auto& c : kHudComponents) {
            ImGui::PushID(c.key);
            ImGui::SeparatorText(c.name);
            for (const auto& f : kHudFields) {
                int& v = (layout.*c.part).*f.value;
                if (f.low < 0) {
                    int step = v < 0 ? -1 : v;
                    if (settings_slider(f.name, step, -1, 100, step < 0 ? "Auto" : "%d%%")) v = step < 0 ? HudPlacement::automatic : step;
                } else settings_slider(f.name, v, f.low, f.high, "%d%%");
                if (c.part == &HudLayout::chat && (ImGui::IsItemActive() || ImGui::IsItemFocused() || ImGui::IsItemHovered()))
                    view.preview_chat_layout = true;
            }
            ImGui::PopID();
        }
        if (ImGui::Button("Reset this layout")) layout = {};
        if (layout != settings.layouts[index]) ops::set_hud_layout(host_ops(view), index, layout);
        ImGui::SeparatorText("Combat visibility");
        auto options = settings.visibility;
        constexpr const char* levels[]{"25%", "50%", "75%", "100%"};
        int own = options.own / 25 - 1, team = options.team / 25 - 1;
        if (settings_choice("My effects", own, levels, 4)) options.own = (own + 1) * 25;
        if (settings_choice("Team effects", team, levels, 4)) options.team = (team + 1) * 25;
        settings_toggle("Reduce flashes", options.reduce_flashes);
        settings_help("Soften hit flashes and bright full-screen overlays.");
        settings_toggle("Attack warnings", options.warnings);
        settings_help("Warn about incoming hits near you. Instant and moving attacks can evade detection.");
        settings_toggle("DPS and EXP per minute", options.combat_meter);
        settings_help("Your damage per second and EXP per minute over the last 60 seconds of play in this area.");
        if (options != settings.visibility) ops::set_visibility(host_ops(view), options);
        ImGui::Separator();
    }
    {
        // The HUD's Next LV line (hud_next_level.hpp; this machine's picture only).
        const bool locked = view.next_level.known_missing().has_value();
        ImGui::BeginDisabled(locked);
        int mode = int(parse_next_level_mode(settings.next_level));
        if (settings_choice("Next level", mode, menu::kNextLevelNames, 3)) ops::set_next_level(host_ops(view), NextLevelMode(mode));
        ImGui::EndDisabled();
        if (locked) ImGui::TextDisabled("%s", menu::kNextLevelLocked);
        else settings_help("Show Next LV under each level. Online shows it only while playing online.");
    }
    if (int look = int(parse_weapon_look(settings.weapon_preview)); settings_choice(menu::kWeaponPreview, look, menu::kWeaponLookNames, 3))
        ops::set_weapon_preview(host_ops(view), WeaponLook(look));
    settings_help(menu::kWeaponPreviewNote);
    int drops = settings.drop_mod_slots + 1;
    if (settings_choice(menu::kDropModSlots, drops, menu::kDropModNames, int(std::size(menu::kDropModNames))))
        ops::set_drop_mod_slots(host_ops(view), drops - 1);
    settings_help(menu::kDropModNote);
    comfort_checkboxes(view, ComfortPage::screen);
}

void settings_display_section(HostView& view, bool network) {
    auto& settings = view.settings;
#ifndef SDL_PLATFORM_ANDROID
    // (Android: always the whole screen.)
    if (ImGui::Checkbox("Fullscreen (F11)", &settings.fullscreen)) {
        SDL_SetWindowFullscreen(view.window, settings.fullscreen);
        view.settings_changed = true;
    }
#endif
    {
        // The menus' size (settings.ini ui_scale).
        int choice = 0;
        for (int i = 0; i < int(std::size(kUiScaleChoices)); ++i)
            if (settings.ui_scale == kUiScaleChoices[i]) choice = i;
        const float display_scale = view.window ? SDL_GetWindowDisplayScale(view.window) : 1.0f;
#ifdef SDL_PLATFORM_ANDROID
        const bool follow = true;
#else
        const bool follow = false;
#endif
        const std::string automatic =
            "Automatic (" + std::to_string(int(std::lround(ui_scale_factor(0, display_scale, follow) * 100.0f))) + " %)";
        settings_label("Menu size");
        if (ImGui::BeginCombo("##scale", choice == 0 ? automatic.c_str() : (std::to_string(settings.ui_scale) + " %").c_str())) {
            for (int i = 0; i < int(std::size(kUiScaleChoices)); ++i) {
                const std::string name = i == 0 ? automatic : std::to_string(kUiScaleChoices[i]) + " %";
                if (ImGui::Selectable(name.c_str(), i == choice) && i != choice) ops::set_ui_scale(host_ops(view), kUiScaleChoices[i]);
            }
            ImGui::EndCombo();
        }
    }
    // (Every change through the ops: menu_ops.hpp, the console menu's too.)
    if (bool on = settings.widescreen; ImGui::Checkbox("Widescreen", &on))
        ops::set_widescreen(host_ops(view), on);
    settings_help("Fill wide windows with the 3D view. The 2D picture stays 4:3.");
#ifdef DW4_STEAMVR
    if (view.steamvr) {
        ImGui::SeparatorText("VR comfort");
        auto cfg = settings.vr;
        int turn = int(cfg.turn);
        if (settings_choice("Right stick turning", turn, kVrTurnLabels, int(std::size(kVrTurnLabels)))) cfg.turn = VrTurn(turn);
        settings_help("Snap turns once per flick. Smooth turns faster as you push the stick farther.");
        for (const auto& slider : kVrSliders) {
            if (!slider.visible(cfg.turn)) continue;
            auto& current = cfg.*slider.value;
            const auto name = [slider](int value) { return std::to_string(value) + slider.unit(); };
            settings_label(slider.label);
            ImGui::PushID(slider.key);
            if (ImGui::BeginCombo("##vr", name(current).c_str())) {
                for (int i = slider.low; i <= slider.high; i += slider.step) {
                    if (ImGui::Selectable(name(i).c_str(), i == current)) current = i;
                    if (i == current) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            ImGui::PopID();
        }
        settings_help("Positive values move the HUD up.");
        for (const auto& toggle : kVrToggles) {
            settings_toggle(toggle.label, cfg.*toggle.value);
            settings_help(toggle.help);
        }
        if (ImGui::Button("Reset VR comfort")) cfg = {};
        if (cfg != settings.vr) ops::set_vr(host_ops(view), cfg);
    }
#endif
    ImGui::SeparatorText("Camera");
    {
        auto cfg = settings.camera;
        int mode = int(cfg.view);
        const bool on_android = menu_platform(view) == MenuPlatform::android;
        if (settings_choice(on_android ? "View" : "View (F3)", mode, kCameraViews, int(std::size(kCameraViews)))) cfg.view = CameraView(mode);
        settings_help(on_android ? "For one local player, including LAN and online."
                                 : "For one local player, including LAN and online. F3 switches views unless already assigned.");
        settings_toggle("Split screen for two local players", cfg.split_screen);
        settings_help("Side by side in third person. Each player controls their camera with the right stick.");
        if (cfg.view != CameraView::original || cfg.split_screen) {
            ImGui::TextWrapped(on_android ? "Look with the right stick."
                                          : "Look with the right stick or mouse. Middle-click centers unless bound. F1 releases the pointer.");
            for (const auto& slider : kCameraSliders) {
                if (on_android && slider.value == &CameraSettings::mouse) continue;
                settings_slider(slider.label, cfg.*slider.value, slider.low, slider.high,
                                slider.value == &CameraSettings::fov ? "%d deg" : "%d%%");
            }
            settings_toggle("Invert vertical look", cfg.invert_y);
            if (ImGui::Button("Reset camera adjustments")) {
                const bool split = cfg.split_screen;
                cfg = {};
                cfg.view = CameraView(mode);
                cfg.split_screen = split;
            }
        }
        if (cfg != settings.camera) ops::set_camera(host_ops(view), cfg);
    }
    ImGui::SeparatorText("Motion");
    if (bool on = settings.vsync; ImGui::Checkbox("VSync", &on)) ops::set_vsync(host_ops(view), on);
    if (int fps = settings.fps_limit; settings_slider("Frame limit", fps, 0, 300, settings.fps_limit ? "%d fps" : "off"))
        ops::set_frame_limit(host_ops(view), fps);
    if (network && settings.fps_limit > 0 && settings.fps_limit < 30)
        settings_help("The network session uses a 30 fps limit. Your lower limit applies offline.");
    if (bool on = settings.smooth_motion; ImGui::Checkbox("Smooth motion above 60 fps", &on)) ops::set_smooth_motion(host_ops(view), on);
    settings_help("The game itself always runs at 60 updates per second.");
    ImGui::TextDisabled("Frame time (%.0f fps)", g_menu_still ? 60.0 : view.present_interval > 0 ? 1.0 / view.present_interval : 0.0);
    {
        // (DW4_MENU_STILL: a fixed graph, test runs' pictures.)
        static std::array<float, 240> still{};
        if (g_menu_still) still.fill(1000.0f / 60.0f);
        const auto& frame_times = g_menu_still ? still : view.frame_times;
        float worst = 0, total = 0;
        for (const float t : frame_times) {
            worst = std::max(worst, t);
            total += t;
        }
        char overlay[96];
        std::snprintf(overlay, sizeof overlay, "avg %.2f ms  worst %.2f ms", total / float(frame_times.size()), worst);
        ImGui::SetNextItemWidth(-1);
        ImGui::PlotLines("##frame_time", frame_times.data(), int(frame_times.size()), g_menu_still ? 0 : int(view.frame_time_at % frame_times.size()),
                         overlay, 0.0f, std::max(33.4f, worst), ImVec2(0, ui_px(48)));
    }
    const auto& sample_choices = menu::kMsaaValues;
    const int offered = msaa_levels_offered();
    int choice = 0;
    for (int i = 0; i < offered; ++i)
        if (settings.msaa >= sample_choices[i]) choice = i;
    if (settings_choice("Anti-aliasing (MSAA)", choice, menu::kMsaaNames, offered)) ops::set_msaa(host_ops(view), sample_choices[choice]);
    ImGui::TextDisabled("Anti-aliasing applies at the next start (now %dx).", view.samples > 1 ? view.samples : 0);
#ifndef SDL_PLATFORM_ANDROID
    static const int sizes[][2] = {{1280, 960}, {1440, 1080}, {1920, 1440}, {1280, 720}, {1920, 1080}, {2560, 1440}};
    if (!settings.fullscreen) {
        // The buttons wrap onto the next line instead of running past
        // the window's edge.
        const float line_end = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        ImGui::TextUnformatted("Window size");
        for (const auto& size : sizes) {
            const std::string label = std::to_string(size[0]) + "x" + std::to_string(size[1]);
            const float button = ImGui::CalcTextSize(label.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f;
            if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + button <= line_end) ImGui::SameLine();
            if (ImGui::SmallButton(label.c_str())) {
                SDL_SetWindowSize(view.window, size[0], size[1]);
                settings.width = size[0];
                settings.height = size[1];
                view.settings_changed = true;
            }
        }
    }
#endif
}

namespace {
// A path as UTF-8 for ImGui, and back.
std::string utf8(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}
std::filesystem::path from_utf8(const char* text) {
    const std::string bytes(text);
    return std::filesystem::path(std::u8string(bytes.begin(), bytes.end()));
}
} // namespace

void settings_graphics_section(HostView& view, const TexturePackPanel& panel) {
    auto& settings = view.settings;
    auto& g = settings.graphics;
    bool changed = false;
    const GlRenderer::Caps caps = view.renderer ? view.renderer->caps() : GlRenderer::Caps{};
    ImGui::PushTextWrapPos(0.0f);
    {
        static const char* names[] = {texture_quality_label(TextureQuality::original), texture_quality_label(TextureQuality::high),
                                      texture_quality_label(TextureQuality::ultra)};
        int value = int(g.texture_quality);
        if (settings_choice("Texture quality", value, names, 3)) {
            g.texture_quality = TextureQuality(value);
            changed = true;
        }
        settings_help("Original uses the game's textures. High and Ultra use a pack's 2x and 4x textures when available.");
        if (panel.loading) {
            ImGui::TextDisabled("Reading the texture pack folder %s ...", utf8(panel.folder).c_str());
        } else if (panel.pack) {
            const auto& index = panel.pack->index();
            if (!index.error.empty())
                ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "The texture pack is not used: %s", index.error.c_str());
            else if (index.textures.empty())
                ImGui::TextDisabled("No texture pack in %s.", utf8(panel.folder).c_str());
            else
                ImGui::TextDisabled("%s%s%zu pack textures (%s).",
                                    index.name.c_str(), index.name.empty() ? "" : ": ", index.textures.size(),
                                    index.format == 2 ? "pack format 2" : "loose PNG / DDS files");
            // (Files for other devices, such as ASTC for phones: a note, not a fault.)
            if (!index.other_encodings.empty()) {
                std::string names;
                for (const auto& name : index.other_encodings) names += (names.empty() ? "" : ", ") + name;
                ImGui::TextDisabled("The pack also holds files for other devices (%s); %s uses its own.", names.c_str(), kThisMachine);
            }
            if (!index.warnings.empty() && ImGui::TreeNodeEx("pack_warnings", f1_tree_flags(), "%zu manifest warnings", index.warnings.size())) {
                for (const auto& w : index.warnings) ImGui::BulletText("%s", w.c_str());
                ImGui::TreePop();
            }
        }
    }
    {
        static const char* names[] = {texture_filter_label(TextureFilter::bilinear), texture_filter_label(TextureFilter::trilinear),
                                      texture_filter_label(TextureFilter::aniso2),   texture_filter_label(TextureFilter::aniso4),
                                      texture_filter_label(TextureFilter::aniso8),   texture_filter_label(TextureFilter::aniso16)};
        const int count = texture_filters_offered(caps);
        int value = std::min(int(g.texture_filter), count - 1);
        if (settings_choice("Texture filtering", value, names, count)) {
            g.texture_filter = TextureFilter(value);
            changed = true;
        }
        settings_help("Bilinear uses the original GameCube filter. Trilinear reduces shimmer. Anisotropic filtering keeps slanted surfaces sharp.");
        if (!caps.anisotropic) ImGui::TextDisabled("Anisotropic filtering is unavailable on this GPU.");
    }
    settings_label("Mip LOD bias");
    if (ImGui::SliderFloat("##lod_bias", &g.lod_bias, GraphicsOptions::kLodBiasMin, GraphicsOptions::kLodBiasMax, "%+.2f")) changed = true;
    settings_help("Below zero sharpens mipmapped textures and may cause shimmer. Above zero softens them.");
    {
        static const char* names[] = {sharpening_label(Sharpening::off), sharpening_label(Sharpening::low), sharpening_label(Sharpening::high)};
        int value = int(g.sharpening);
        if (settings_choice("Sharpening", value, names, 3)) {
            g.sharpening = Sharpening(value);
            changed = true;
        }
        settings_help("Apply contrast adaptive sharpening to the game picture only.");
    }
    {
        static const char* names[] = {shadow_quality_label(ShadowQuality::original), shadow_quality_label(ShadowQuality::high),
                                      shadow_quality_label(ShadowQuality::ultra), shadow_quality_label(ShadowQuality::soft)};
        int value = int(g.shadow_quality);
        if (settings_choice("Shadow quality", value, names, int(std::size(names)))) {
            g.shadow_quality = ShadowQuality(value);
            changed = true;
        }
        settings_help("Original uses a 128 x 128 shadow map. Soft smooths the edges of character shadows at Ultra resolution.");
    }
    {
        const auto& sizes = menu::kTextureMemoryValues;
        // (A value settings.ini set that is none of these shows as itself,
        // as a fifth entry, until another one is chosen.)
        std::string other;
        int value = -1;
        for (int i = 0; i < 4; ++i)
            if (g.texture_memory_mb == sizes[i]) value = i;
        if (value < 0) other = std::to_string(g.texture_memory_mb) + " MiB (settings.ini)";
        const char* names[] = {menu::kTextureMemoryNames[0], menu::kTextureMemoryNames[1], menu::kTextureMemoryNames[2], menu::kTextureMemoryNames[3],
                               other.c_str()};
        const int count = value < 0 ? 5 : 4;
        if (value < 0) value = 4;
        if (settings_choice("Texture memory", value, names, count) && value < 4) {
            g.texture_memory_mb = sizes[value];
            changed = true;
        }
        settings_help("When texture memory fills up, the least recently drawn textures make room.");
        if (view.renderer) {
            const auto s = g_menu_still ? GlRenderer::TextureStats{} : view.renderer->texture_stats();
            constexpr double mib = 1024.0 * 1024.0;
            ImGui::TextDisabled("In use: %zu game textures (%.0f MiB), %zu pack textures (%.0f MiB)%s.",
                                s.originals, double(s.original_bytes) / mib, s.replacements, double(s.replacement_bytes) / mib,
                                s.pending ? ", more loading" : "");
        }
    }
    if (changed) ops::set_graphics(host_ops(view), g); // (clamped, the renderer's, settings.ini's)
    ImGui::SeparatorText("Texture pack");
    // The pack folder (empty: mods/textures beside the program).
    {
        static char folder[1024]{};
        static bool editing = false;
        if (!editing) {
            const std::string text = utf8(settings.texture_pack);
            std::snprintf(folder, sizeof folder, "%s", text.c_str());
        }
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##texture_folder", "mods/textures", folder, sizeof folder);
        editing = ImGui::IsItemActive();
        if (ImGui::IsItemDeactivatedAfterEdit()) ops::set_texture_pack_folder(host_ops(view), from_utf8(folder), panel.reload);
        settings_help("Pack folder with a dw4pack.tsv manifest and DDS files, or loose PNG / DDS files. See docs/TEXTURES.md.");
    }
    if (ImGui::Button("Reload texture pack") && panel.reload) panel.reload();
    if (bool on = settings.dump_textures; settings_toggle("Dump textures (to mods/dump/textures)", on))
        ops::set_dump_textures(host_ops(view), on, panel.reload);
    ImGui::PopTextWrapPos();
}

void settings_audio_section(HostView& view) {
    if (int volume = view.settings.volume; settings_slider("Master volume", volume, 0, 100, "%d%%")) ops::set_volume(host_ops(view), volume);
    // (Under the master volume: the BGM, the sound effects and voices, the movies' sound.)
    if (int volume = view.settings.music_volume; settings_slider("Music", volume, 0, 100, "%d%%"))
        ops::set_music_volume(host_ops(view), volume);
    if (int volume = view.settings.effects_volume; settings_slider("Effects and voices", volume, 0, 100, "%d%%"))
        ops::set_effects_volume(host_ops(view), volume);
    if (int volume = view.settings.movie_volume; settings_slider("Movies", volume, 0, 100, "%d%%"))
        ops::set_movie_volume(host_ops(view), volume);
}

void settings_presence_section(HostView& view, const char* discord_status) {
    auto& settings = view.settings;
    // (LabelMode order: automatic, all, off.)
    int mode = int(parse_label_mode(settings.overhead_labels));
    if (settings_choice("Name tags", mode, menu::kLabelModeNames, IM_ARRAYSIZE(menu::kLabelModeNames)))
        ops::set_label_mode(host_ops(view), LabelMode(mode));
    const bool tags_off = LabelMode(mode) == LabelMode::off;
    ImGui::BeginDisabled(tags_off);
    if (bool on = settings.own_label; settings_toggle(menu::kOwnLabel, on)) ops::set_own_label(host_ops(view), on);
    ImGui::EndDisabled();
    if (tags_off) ImGui::TextDisabled("%s", menu::kOwnLabelLocked);
    else settings_help(menu::kOwnLabelNote);
    if (int size = settings.label_scale; settings_slider("Name tag size", size, 50, 200, "%d%%")) ops::set_label_scale(host_ops(view), size);
    if (bool on = settings.label_numbers; settings_toggle("HP / MP numbers on name tags", on)) ops::set_label_numbers(host_ops(view), on);
    settings_help("Display numbers during play, hidden in cutscenes, menus and loading screens.");
    if (bool on = settings.enemy_health; settings_toggle("Enemy HP bars and numbers", on)) ops::set_enemy_health(host_ops(view), on);
    comfort_checkboxes(view, ComfortPage::name_tags);
    ImGui::SeparatorText("Activity");
#ifndef SDL_PLATFORM_ANDROID
    if (bool on = settings.discord; settings_toggle("Discord Rich Presence", on)) ops::set_discord(host_ops(view), on);
    settings_help("Share your form, level, area and difficulty while the Discord app runs.");
    ImGui::TextDisabled("%s", discord_status);
#else
    (void)discord_status;
#endif
    if (bool on = settings.achievements; settings_toggle("Achievements", on)) ops::set_achievements(host_ops(view), on);
    if (bool on = settings.achievement_popups; settings_toggle("Unlock notices", on)) ops::set_achievement_popups(host_ops(view), on);
    ImGui::SeparatorText("Online");
    if (bool on = settings.net_indicator; settings_toggle("Network indicator", on)) ops::set_net_indicator(host_ops(view), on);
    settings_help("Show ping and input delay in the lower left corner. See F1 > Online for details.");
    if (bool on = settings.follow_popup; settings_toggle("Ask to follow the party leader", on)) ops::set_follow_popup(host_ops(view), on);
    settings_help("Ask when the party leader leaves the lobby. If disabled, join on the Party page or use /follow.");
    if (rollback_available()) {
        if (bool on = settings.rollback; settings_toggle(ops::kRollbackLabel, on)) ops::set_rollback(host_ops(view), on);
        settings_help(ops::kRollbackHelp);
        const bool german = settings.language == "de";
        if (bool on = settings.direct_connection; settings_toggle(german ? ops::kDirectLabelDe : ops::kDirectLabel, on))
            ops::set_direct(host_ops(view), on);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(german ? ops::kDirectHelpDe : ops::kDirectHelp);
        ImGui::TextDisabled("Restart the game to apply changes to rollback.");
        ImGui::PopTextWrapPos();
    }
}

void settings_chat_section(HostView& view) {
    auto& settings = view.settings;
    ImGui::PushTextWrapPos(0.0f);
    int box = 0;
    for (int i = 0; i < 4; ++i)
        if (settings.chat_box == menu::kChatBoxWords[i]) box = i;
    if (settings_choice("Chat box", box, menu::kChatBoxNames, 4)) ops::set_chat_box(host_ops(view), menu::kChatBoxWords[box]);
    settings_help("When the box is hidden, messages still appear in the chat log.");
    {
        int fade = 0;
        const int n = int(std::size(menu::kChatFadeValues));
        for (int i = 0; i < n; ++i)
            if (menu::kChatFadeValues[i] == settings.chat_fade) fade = i;
        const char* names[] = {"5 s", "10 s", "15 s", "20 s", "30 s", "Always"};
        static_assert(std::size(names) == std::size(menu::kChatFadeValues));
        if (settings_choice("Line time", fade, names, n)) ops::set_chat_fade(host_ops(view), menu::kChatFadeValues[fade]);
    }
    if (bool on = settings.chat_timestamps; settings_toggle("Timestamps", on)) ops::set_chat_timestamps(host_ops(view), on);
    if (bool on = settings.other_looks; settings_toggle("Looks of other players", on)) ops::set_other_looks(host_ops(view), on);
    if (bool on = settings.chat_name_colours; settings_toggle("Name colours", on)) ops::set_chat_name_colours(host_ops(view), on);
    if (bool on = settings.chat_hide_in_scenes; settings_toggle("Hide in scenes", on)) ops::set_chat_hide_in_scenes(host_ops(view), on);
    if (bool on = settings.chat_system_lines; settings_toggle("Join and leave lines", on)) ops::set_chat_system_lines(host_ops(view), on);
    if (bool on = settings.chat_global; settings_toggle("Global chat", on)) ops::set_chat_global(host_ops(view), on);
    settings_help("Everyone online can read global messages (/g). Turning this off disables sending and receiving them.");
    if (int size = settings.chat_scale; settings_slider("Chat text size", size, 100, 200, "%d%%")) ops::set_chat_scale(host_ops(view), size);
#ifndef SDL_PLATFORM_ANDROID
    {
        const int n = int(std::size(menu::kChatKeyNames));
        int key = -1;
        for (int i = 0; i < n; ++i)
            if (SDL_GetScancodeFromName(menu::kChatKeyNames[i]) == settings.chat_key) key = i;
        const char* own = SDL_GetScancodeName(settings.chat_key);
        settings_label("Chat key");
        if (ImGui::BeginCombo("##chat_key", key >= 0 ? menu::kChatKeyNames[key] : (own && *own ? own : "?"))) {
            for (int i = 0; i < n; ++i)
                if (ImGui::Selectable(menu::kChatKeyNames[i], i == key)) ops::set_chat_key(host_ops(view), SDL_GetScancodeFromName(menu::kChatKeyNames[i]));
            ImGui::EndCombo();
        }
        if (const char* clash = chat_key_clash(settings))
            ImGui::TextDisabled("%s is also %s's key in the keyboard bindings: online it opens the chat instead.", own ? own : "?", clash);
        else
            ImGui::TextDisabled("Opens the chat line online. Enter sends, Esc closes.");
    }
#endif
    ImGui::PopTextWrapPos();
}

namespace {
// A finger held 0.6 s on the last item (touch only: a mouse's held button
// stays a click): true once, and the item lets go of the finger, so its
// release is no tap.
bool touch_long_press() {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.MouseSource != ImGuiMouseSource_TouchScreen || !ImGui::IsItemActive()) return false;
    if (io.MouseDownDuration[ImGuiMouseButton_Left] < 0.6f) return false;
    ImGui::ClearActiveID();
    return true;
}
} // namespace

void settings_keyboard_section(HostView& view) {
#ifdef SDL_PLATFORM_ANDROID
    // (A keyboard is the PC's controller: Android plays with the device's.)
    (void)view;
    return;
#endif
    auto& settings = view.settings;
    auto& capture = view.capture;
    if (ImGui::CollapsingHeader("Keyboard and mouse (player 1)", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextDisabled("Click a slot, then press a key or mouse button. Right-click a slot to clear it.");
        ImGui::TextDisabled("Scroll the mouse wheel to browse your disk or technique panel.");
        ImGui::TextDisabled("As on the GameCube the main stick walks, the D-pad and the C-stick move the");
        ImGui::TextDisabled("quick panels' cursor (L / R), the main stick and the D-pad move menu cursors.");
        ImGui::PushTextWrapPos(0.0f);
        for (const char* note : {kWeaponBindHelp, kBuffBindHelp, kRapidBindHelp}) ImGui::TextDisabled("%s", note);
        ImGui::PopTextWrapPos();
        if (const char* clash = chat_key_clash(settings)) {
            const char* key = SDL_GetScancodeName(settings.chat_key);
            ImGui::TextDisabled("Online, %s opens the chat line, not %s (Settings > Online chat).", key ? key : "?", clash);
        }
        for (int group = 0; group < 4; ++group) {
            ImGui::SeparatorText(pad_group_name(PadGroup(group)));
            if (!ImGui::BeginTable(("keys" + std::to_string(group)).c_str(), 4, ImGuiTableFlags_SizingStretchSame)) continue;
            for (std::size_t b = 0; b < settings.keys.size(); ++b) {
                if (pad_key_group(PadKey(b)) != PadGroup(group)) continue;
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(pad_key_name(PadKey(b)));
                for (std::size_t k = 0; k < settings.keys[b].size(); ++k) {
                    ImGui::TableNextColumn();
                    const bool waiting = capture && !capture->gamepad && capture->button == b && capture->slot == k;
                    const auto code = settings.keys[b][k];
                    std::string label = waiting ? "key / mouse..." : code == KeyBinding{} ? "-" : binding_name(code);
                    label += "##" + std::to_string(b * 8 + k);
                    if (ImGui::Button(label.c_str(), ImVec2(-1, 0))) capture = KeyCapture{b, k};
                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                        settings.keys[b][k] = SDL_SCANCODE_UNKNOWN;
                        capture.reset();
                        view.settings_changed = true;
                    }
                }
            }
            ImGui::EndTable();
        }
        if (ImGui::Button("Default keys")) {
            settings.reset_keys();
            capture.reset();
            view.settings_changed = true;
        }
    }
}

void settings_controllers_section(HostView& view) {
    auto& settings = view.settings;
    auto& capture = view.capture;
    if (ImGui::CollapsingHeader("Controllers", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::PushTextWrapPos(0.0f); // (the notes wrap at the window's edge)
        // The detected controllers, player by player (player 1 is also the
        // keyboard).
        const auto& known = view.pads.pads();
        ImGui::BulletText("Player 1: %s%s", known.empty() ? "Keyboard" : known.front().name.c_str(),
                          known.empty() ? "" : (std::string(" (") + family_name(known.front().family) + ") and the keyboard").c_str());
        for (std::size_t i = 1; i < known.size() && i < 4; ++i)
            ImGui::BulletText("Player %zu: %s (%s)", i + 1, known[i].name.c_str(), family_name(known[i].family));
        if (known.size() > 4) ImGui::TextDisabled("(%zu more controllers are not used: four players at most.)", known.size() - 4);
        // What is connected but not (yet) a player's pad.
        if (view.gc_adapter) {
            switch (view.gc_adapter->state()) {
            case GcAdapter::State::no_driver:
                ImGui::TextWrapped("GameCube adapter (Wii U mode) found, but it needs the WinUSB driver: install it on \"WUP-028\" with Zadig, "
                                   "as for Dolphin, then plug the adapter in again.");
                break;
            case GcAdapter::State::busy:
                ImGui::TextWrapped("GameCube adapter (Wii U mode) found, but another program (Dolphin?) is using it. Close that program; "
                                   "the game tries again every two seconds.");
                break;
            default: break;
            }
        }
        // The Switch 2 Pro Controller (switch2_pro.hpp): each one's state, and
        // why one does not play and what to do.
        for (const auto& device : view.switch2_devices) ImGui::TextDisabled("%s", switch2_status_line(device).c_str());
        const Switch2Notice switch2_now = view.switch2.current();
        if (const std::string text = switch2_notice_text(switch2_now, switch2_notice_device(switch2_now, view.switch2_devices)); !text.empty())
            ImGui::TextWrapped("%s", text.c_str());
        if (view.controller_log) ImGui::TextDisabled("Controller log: %s", view.controller_log->path().string().c_str());
        // Button prompts: automatic (player 1's last device) or one family.
        {
            const auto& kChoices = menu::kPromptFamilies;
            int choice = 0;
            for (int i = 0; i < int(std::size(kChoices)); ++i)
                if (settings.prompts == family_id(kChoices[i])) choice = i + 1;
            if (ImGui::Combo("Button prompts", &choice, menu::kPromptNames, int(std::size(menu::kPromptNames))))
                ops::set_prompts(host_ops(view), choice == 0 ? std::nullopt : std::optional<PadFamily>(kChoices[choice - 1]));
            ImGui::TextDisabled("Automatic: every player's own controller; player 1's is the controller or keyboard used last.");
            // What the game's button pictures show now.
            prompt_text_disabled(std::string("Now: ") + family_name(view.prompt_family()) +
                                 "   {A} {B} {X} {Y} {START} {L} {R} {Z} {STICK} {CSTICK} {DPAD}");
            for (std::size_t p = 1; p < known.size() && p < 4; ++p)
                if (view.prompt_family(p) != view.prompt_family())
                    ImGui::TextDisabled("Player %zu: %s (the character select's prompts of that player)", p + 1, family_name(view.prompt_family(p)));
        }
        {
            int layout = settings.nintendo_layout == NintendoLayout::by_position ? 1 : 0;
            if (ImGui::Combo("Nintendo layout", &layout, menu::kLayoutNames, 2))
                ops::set_nintendo_layout(host_ops(view), layout ? NintendoLayout::by_position : NintendoLayout::by_label);
            ImGui::TextDisabled("Switch Pro, Switch 2 Pro, Wii U Pro controllers and the AYN Thor.");
            bool thor_pad = false;
            for (const auto& pad : known) thor_pad = thor_pad || pad.family == PadFamily::thor;
            if (thor_pad || settings.thor_style != ThorStyle::automatic) {
                // The Thor's own "Controller style" decides its face buttons'
                // codes; automatic follows it.
                int style = settings.thor_style == ThorStyle::standard ? 1 : settings.thor_style == ThorStyle::xbox ? 2 : 0;
                const std::string automatic = std::string("As the Thor's setting (") +
                                              (view.thor_device ? (*view.thor_device == ThorStyle::xbox ? "Xbox" : "Standard") : "unknown") + ")";
                const char* kStyles[] = {automatic.c_str(), menu::kThorStyleNames[0], menu::kThorStyleNames[1]};
                if (ImGui::Combo("AYN Thor controller style", &style, kStyles, 3))
                    ops::set_thor_style(host_ops(view), style == 1 ? ThorStyle::standard : style == 2 ? ThorStyle::xbox : ThorStyle::automatic);
                ImGui::TextDisabled("Thor Settings > Controller style (Standard: the A button sends A; Xbox: the bottom button sends A).");
            }
            int gc = settings.gamecube_layout == GameCubeLayout::bindings ? 1 : 0;
            if (ImGui::Combo("GameCube controller", &gc, menu::kGameCubeNames, 2))
                ops::set_gamecube_layout(host_ops(view), gc ? GameCubeLayout::bindings : GameCubeLayout::original);
            int menu = int(settings.menu_buttons);
            if (ImGui::Combo("Menu buttons", &menu, menu::kMenuButtonNames, int(std::size(menu::kMenuButtonNames))))
                ops::set_menu_buttons(host_ops(view), MenuButtons(menu));
            prompt_text_disabled("This menu and the online screens: {OK} confirms, {BACK} goes back.");
#ifndef SDL_PLATFORM_ANDROID
            int wii = settings.wii_driver == WiiDriver::on ? 1 : settings.wii_driver == WiiDriver::off ? 2 : 0;
            if (ImGui::Combo("Wii U Pro support", &wii, menu::kWiiNames, 3))
                ops::set_wii_driver(host_ops(view), wii == 1 ? WiiDriver::on : wii == 2 ? WiiDriver::off : WiiDriver::automatic);
            ImGui::TextDisabled("(SDL's Wii driver, now %s. Wii remotes, also on a DolphinBar, never take a player's place.)",
                                view.wii_hint ? "on" : "off");
            if (bool on = settings.gc_adapter; ImGui::Checkbox("GameCube adapter in Wii U mode (WinUSB)", &on)) ops::set_gc_adapter(host_ops(view), on);
            ImGui::TextDisabled("(released while the game is in the background, so Dolphin can use it then)");
#endif
        }
        ImGui::Spacing();
#ifdef SDL_PLATFORM_ANDROID
        ImGui::TextDisabled("Tap an input and press a controller button or trigger; a long press on it clears it.");
#else
        ImGui::TextDisabled("Click an input and press a controller button or trigger; right-click clears.");
#endif
        ImGui::TextDisabled("The left stick is the main stick (walks), the right stick the C-stick.");
        ImGui::PushTextWrapPos(0.0f);
        for (const char* note : {kWeaponBindHelp, kBuffBindHelp, kRapidBindHelp}) ImGui::TextDisabled("%s", note);
        ImGui::PopTextWrapPos();
        // The names of the inputs: the prompts' family when it is a pad,
        // else the first pad's.
        PadFamily binding_family = view.prompt_family();
        if (binding_family == PadFamily::keyboard) binding_family = known.empty() ? PadFamily::xbox_one : known.front().family;
        if (binding_family == PadFamily::gamecube && settings.gamecube_layout == GameCubeLayout::original)
            ImGui::TextDisabled("A GameCube controller plays 1:1 and does not use these bindings.");
        ImGui::TextDisabled("Shown as on: %s", family_name(binding_family));
        for (int group = 0; group < 4; ++group) {
            ImGui::SeparatorText(pad_group_name(PadGroup(group)));
            if (!ImGui::BeginTable(("pad" + std::to_string(group)).c_str(), 4, ImGuiTableFlags_SizingStretchSame)) continue;
            for (std::size_t b = 0; b < settings.pad.size(); ++b) {
                if (pad_key_group(PadKey(b)) != PadGroup(group)) continue;
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(pad_key_name(PadKey(b)));
                for (std::size_t k = 0; k < settings.pad[b].size(); ++k) {
                    ImGui::TableNextColumn();
                    const bool waiting = capture && capture->gamepad && capture->button == b && capture->slot == k;
                    // (Named as on the controller the bindings are shown for.)
                    std::string label = waiting ? "press..." : pad_input_label(binding_family, settings, settings.pad[b][k]);
                    if (label.empty()) label = "-";
                    label += "##pad" + std::to_string(b * 8 + k);
                    if (ImGui::Button(label.c_str(), ImVec2(-1, 0))) capture = KeyCapture{b, k, true};
                    // (A right-click clears it; on a touch screen a long press, which
                    // then is no tap: the button lets go of the finger.)
                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right) || touch_long_press()) {
                        ops::clear_pad_binding(host_ops(view), PadKey(b), k);
                        capture.reset();
                    }
                }
            }
            ImGui::EndTable();
        }
        if (ImGui::Button("Default controller layout")) {
            ops::reset_pad_bindings(host_ops(view));
            capture.reset();
        }
        ImGui::PopTextWrapPos();
    }
}

// ---------------------------------------------------------------- the menus' size

namespace {
float g_ui_scale = 1.0f;
bool g_ui_style_kept = false;
ImGuiStyle g_ui_base_style; // the dark style at 1x (sizes are scaled from it, never from a scaled one)
ImFont* g_pixel_font = nullptr;
ImFont* g_scalable_font = nullptr;
} // namespace

void set_ui_fonts(ImFont* pixel, ImFont* scalable) {
    g_pixel_font = pixel;
    g_scalable_font = scalable;
}

float ui_scale() { return g_ui_scale; }

ImFont* ui_scalable_font() { return g_scalable_font; }

void apply_ui_style(float scale) {
    if (!ImGui::GetCurrentContext()) return;
    auto& style = ImGui::GetStyle();
    // (The window's dark style at 1x, kept by update_ui_scale; before it ran,
    // ImGui's dark style.)
    if (g_ui_style_kept) style = g_ui_base_style;
    else ImGui::StyleColorsDark(&style);
    if (scale != 1.0f) style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    ImGui::GetIO().FontDefault = scale != 1.0f && g_scalable_font ? g_scalable_font : g_pixel_font;
}

float exchange_ui_scale(float scale) { return std::exchange(g_ui_scale, scale); }

float update_ui_scale(SDL_Window* window, const Settings& settings, bool test_run) {
    if (!ImGui::GetCurrentContext()) return g_ui_scale;
#ifdef SDL_PLATFORM_ANDROID
    const bool follow = true;
#else
    const bool follow = false;
#endif
    int percent = settings.ui_scale;
    // (Test runs read no settings.ini: DW4_UI_SCALE=percent shows a scale,
    // e.g. the Thor's 231 on the PC.)
    if (test_run)
        if (const char* text = std::getenv("DW4_UI_SCALE")) percent = std::atoi(text);
    const float display_scale = window ? SDL_GetWindowDisplayScale(window) : 1.0f;
    const float scale = ui_scale_factor(percent, display_scale, follow);
    if (g_ui_style_kept && scale == g_ui_scale) return g_ui_scale;
    auto& style = ImGui::GetStyle();
    if (!g_ui_style_kept) {
        g_ui_base_style = style;
        g_ui_style_kept = true;
    }
    style = g_ui_base_style;
    if (scale != 1.0f) style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    // ImGui's pixel font is made for 13 px; scaled, its scalable one reads
    // better.
    ImGui::GetIO().FontDefault = scale != 1.0f && g_scalable_font ? g_scalable_font : g_pixel_font;
    g_ui_scale = scale;
    int width = 0, height = 0;
    if (window) SDL_GetWindowSizeInPixels(window, &width, &height);
    std::printf("ui: menus at %d %% (display scale %.2f, ui_scale %s), window %dx%d\n", int(std::lround(scale * 100.0f)), double(display_scale),
                percent > 0 ? std::to_string(percent).c_str() : "auto", width, height);
    std::fflush(stdout);
    return g_ui_scale;
}

// ---------------------------------------------------------------- touch

TouchRect touch_menu_rect(float width, float height, float below) {
    const float side = ui_px(44.0f), margin = ui_px(10.0f);
    TouchRect r;
    r.x1 = width - margin;
    r.x0 = r.x1 - side;
    r.y0 = std::min(height - side, height * below + margin);
    r.y1 = r.y0 + side;
    // The bar right of the 4:3 picture: the button stands in its middle when
    // it fits there.
    const float bar = (width - height * 4.0f / 3.0f) * 0.5f;
    if (bar >= side + margin * 2.0f) {
        r.x0 = width - bar * 0.5f - side * 0.5f;
        r.x1 = r.x0 + side;
    }
    (void)height;
    return r;
}

void draw_touch_menu_button(HostView& view, bool rapid, bool pad) {
    view.touch_pad_shown = pad && !view.show_menu;
    if (!view.touch_ui || !view.window) {
        view.touch_rapid = {};
        return;
    }
    if (!rapid || view.show_menu || view.unfocused || view.results.open()) {
        rapid = false;
        view.touch_rapid = {};
    }
    const auto now = std::chrono::steady_clock::now();
    const double since = std::chrono::duration<double>(now - view.last_touch).count();
    float alpha = 1.0f;
    if (!view.show_menu && !view.touch_rapid.held()) {
        if (since >= kTouchButtonSeconds + 0.5) {
            view.touch_rapid = {};
            return;
        }
        if (since > kTouchButtonSeconds) alpha = float(1.0 - (since - kTouchButtonSeconds) / 0.5);
    }
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const TouchRect r = view.touch_pad_shown ? pad_menu_rect(size.x, size.y)
                                            : touch_menu_rect(size.x, size.y, view.show_menu ? 0.f : view.minimap.below());
    view.zones.report(HudZone::touch_menu, {r.x0, r.y0, r.x1, r.y1});
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const auto a = [&](float value) { return int(std::lround(std::clamp(value * alpha, 0.0f, 1.0f) * 255.0f)); };
    const float side = r.x1 - r.x0;
    draw->AddRectFilled(ImVec2(r.x0, r.y0), ImVec2(r.x1, r.y1), IM_COL32(20, 22, 30, a(0.62f)), side * 0.18f);
    draw->AddRect(ImVec2(r.x0, r.y0), ImVec2(r.x1, r.y1), IM_COL32(220, 224, 236, a(0.75f)), side * 0.18f, 0, std::max(1.0f, side * 0.04f));
    // Three lines (the menu).
    const float cx = (r.x0 + r.x1) * 0.5f, cy = (r.y0 + r.y1) * 0.5f, w = side * 0.5f, gap = side * 0.17f, thick = std::max(2.0f, side * 0.07f);
    for (int i = -1; i <= 1; ++i)
        draw->AddLine(ImVec2(cx - w * 0.5f, cy + gap * float(i)), ImVec2(cx + w * 0.5f, cy + gap * float(i)), IM_COL32(240, 242, 248, a(0.95f)), thick);

    // A held button stays visible. Its only effect is the same local flag
    // as the bound key, so all weapon timings and panel checks still apply.
    if (!rapid) return;
    const auto box = view.touch_rapid.position(size.x, size.y, r, pad);
    if (!box) return;
    view.zones.report(HudZone::touch_menu, {box->x0, box->y0, box->x1, box->y1});
    const float d = box->x1 - box->x0;
    const bool held = view.touch_rapid.held();
    const ImVec2 tl(box->x0, box->y0), br(box->x1, box->y1);
    const auto ink = IM_COL32(175, 242, 255, a(0.98f));
    draw->AddRectFilled(tl, br, held ? IM_COL32(9, 94, 128, a(.95f)) : IM_COL32(13, 26, 39, a(.80f)), .18f * d);
    draw->AddRect(tl, br, ink, .18f * d, 0, std::max(1.f, .035f * d));
    for (float dx : {.27f, .52f}) {
        const float x = tl.x + d * dx;
        draw->AddTriangleFilled({x, tl.y + d * .16f}, {x + d * .21f, tl.y + d * .32f}, {x, tl.y + d * .48f}, ink);
    }
    const float font = .27f * d;
    const float label = ImGui::GetFont()->CalcTextSizeA(font, d, 0.f, "Rapid").x;
    draw->AddText(ImGui::GetFont(), font, {tl.x + (d - label) * .5f, tl.y + .56f * d}, ink, "Rapid");
}

// ---------------------------------------------------------------- display rate, lifecycle

// ---------------------------------------------------------------- text input

namespace {
#ifdef SDL_PLATFORM_ANDROID
using ImeDataFn = void (*)(ImGuiContext*, ImGuiViewport*, ImGuiPlatformImeData*);
ImeDataFn g_backend_ime = nullptr;
bool g_secret_input = false;
bool g_numeric_input = false;
bool g_plain_input = false;
// The system keyboard on the screen (SDL's SHOWN / HIDDEN events, from the
// window's insets; SDL_ScreenKeyboardShown stays true while the input
// connection lives, also after the player put the keyboard away).
bool g_keyboard_visible = false;

// Before the backend: a password field's text input starts with SDL's
// password type and without autocorrection (Android's keyboard then offers
// no suggestions and learns nothing); the backend sees it active and only
// places it.
void ime_data(ImGuiContext* context, ImGuiViewport* viewport, ImGuiPlatformImeData* data) {
    const ImGuiContext& g = *context;
    const bool wants = data->WantVisible || data->WantTextInput;
    const bool secret = wants && password_field_active(g);
    const bool numeric = wants && numeric_field_active(g);
    const bool plain = wants && plain_field_active(g);
    if (std::getenv("DW4_TRACE_IME"))
        std::printf("text input: ime visible %d text %d, field %08x active %08x flags %x focus %p\n", int(data->WantVisible), int(data->WantTextInput),
                    unsigned(g.InputTextState.ID), unsigned(g.ActiveId), unsigned(g.InputTextState.Flags), static_cast<void*>(SDL_GetKeyboardFocus()));
    if (SDL_Window* window = SDL_GetKeyboardFocus(); window && wants && (secret != g_secret_input || numeric != g_numeric_input || plain != g_plain_input)) {
        const bool was_active = SDL_TextInputActive(window);
        // The new field's place first, as the backend sets it only after this
        // hook: Android takes SDL's text input area only when the keyboard
        // shows (SDL places its text edit there and the picture pans to it),
        // so with the last field's area the keyboard covered the new field.
        const SDL_Rect area{int(data->InputPos.x), int(data->InputPos.y), 1, int(data->InputLineHeight)};
        SDL_SetTextInputArea(window, &area, 0);
        start_text_input(window, secret, numeric, plain);
        std::printf("text input: %s field, the system keyboard%s\n", secret ? "a password" : numeric ? "a number" : plain ? "a plain text" : "a text",
                    was_active ? " restarted" : "");
        std::fflush(stdout);
        g_secret_input = secret;
        g_numeric_input = numeric;
        g_plain_input = plain;
    }
    if (!wants) g_secret_input = g_numeric_input = g_plain_input = false;
    if (g_backend_ime) g_backend_ime(context, viewport, data);
}
#endif
} // namespace

bool password_field_active(const ImGuiContext& g) {
    return g.InputTextState.ID != 0 && g.InputTextState.ID == g.ActiveId && (g.InputTextState.Flags & ImGuiInputTextFlags_Password) != 0;
}

bool numeric_field_active(const ImGuiContext& g) {
    return g.InputTextState.ID != 0 && g.InputTextState.ID == g.ActiveId && (g.InputTextState.Flags & ImGuiInputTextFlags_CharsDecimal) != 0;
}

namespace {
unsigned g_plain_field = 0;
#ifdef SDL_PLATFORM_ANDROID
// Android's EditorInfo input type of a plain field: TYPE_CLASS_TEXT |
// TYPE_TEXT_VARIATION_VISIBLE_PASSWORD (0x90: the text shows, but no
// keyboard suggests, corrects or capitalizes it; Gboard ignored
// TYPE_TEXT_FLAG_NO_SUGGESTIONS alone and turned "uxtest" into "I test" on
// the Thor) | TYPE_TEXT_FLAG_MULTI_LINE (Enter reaches the game, as with
// SDL's text field's 0x3c001) | TYPE_TEXT_FLAG_NO_SUGGESTIONS; no
// CAP_SENTENCES, AUTO_CORRECT or AUTO_COMPLETE.
constexpr int kAndroidPlainText = 0x00001 | 0x00090 | 0x20000 | 0x80000;
#endif
} // namespace

void set_plain_text_field(unsigned id) { g_plain_field = id; }

bool plain_field_active(const ImGuiContext& g) {
    return g_plain_field != 0 && g.InputTextState.ID == g_plain_field && g.InputTextState.ID == g.ActiveId;
}

void start_text_input(SDL_Window* window, bool secret, bool numeric, bool plain) {
    if (!window) return;
#ifdef SDL_PLATFORM_ANDROID
    const SDL_PropertiesID props = SDL_CreateProperties();
    if (secret) {
        SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_TYPE_NUMBER, SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_HIDDEN);
        SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
    } else if (numeric) {
        SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_TYPE_NUMBER, SDL_TEXTINPUT_TYPE_NUMBER);
    } else if (plain) {
        SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
        SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER, SDL_CAPITALIZE_NONE);
        SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER, kAndroidPlainText);
    }
    if (SDL_TextInputActive(window) && SDL_ScreenKeyboardShown(window)) {
        // The keyboard is up: it takes the new field's kind and place where
        // it is. A stop and a start would hide it for good: SDL's hide runs
        // later on Android's main thread while its "shown" flag still says
        // shown, so the start shows nothing (seen on the emulator: Tab from a
        // text field to a password field, and back). SDL keeps the new
        // properties; SDL's own show task, called again, puts its text edit at
        // the field's area with the field's input type (as SDL 3.4's
        // Android_ShowScreenKeyboard makes it for these properties: a text
        // field 0x3c001, a password field 0x20081), and the input restarts.
        SDL_StartTextInputWithProperties(window, props);
        SDL_Rect area{};
        int cursor = 0;
        SDL_GetTextInputArea(window, &area, &cursor);
        // (A number field: TYPE_CLASS_NUMBER.)
        android_show_text_input(secret ? 0x20081 : numeric ? 0x2 : plain ? kAndroidPlainText : 0x3c001, area.x, area.y, area.w, area.h);
    } else {
        if (SDL_TextInputActive(window)) SDL_StopTextInput(window);
        SDL_StartTextInputWithProperties(window, props);
        // (The keyboard keeps the last field's kind until its input restarts.)
        android_restart_text_input();
    }
    SDL_DestroyProperties(props);
#else
    (void)secret, (void)numeric, (void)plain;
    SDL_StartTextInput(window);
#endif
}

bool screen_keyboard_visible() {
#ifdef SDL_PLATFORM_ANDROID
    return g_keyboard_visible;
#else
    return false;
#endif
}

void note_screen_keyboard(bool shown) {
#ifdef SDL_PLATFORM_ANDROID
    if (std::getenv("DW4_TRACE_IME")) std::printf("text input: the screen keyboard %s\n", shown ? "shown" : "hidden");
    g_keyboard_visible = shown;
#else
    (void)shown;
#endif
}

void reopen_text_input(SDL_Window* window, float x, float y) {
#ifdef SDL_PLATFORM_ANDROID
    // (Back on the keyboard also stops SDL's text input: SDLDummyEdit's
    // onKeyPreIme. ImGui's field stays active, and its backend starts the
    // input only when the field's IME data change.)
    if (!ImGui::GetCurrentContext() || !ImGui::GetIO().WantTextInput) return;
    if (SDL_TextInputActive(window) && g_keyboard_visible) return;
    // Only a tap on the active field's line (a tap elsewhere leaves it, and
    // the keyboard would only flash up).
    const ImGuiPlatformImeData& ime = GImGui->PlatformImeData;
    const float line = std::max(ime.InputLineHeight, 1.0f);
    if (y < ime.InputPos.y - line * 0.75f || y > ime.InputPos.y + line * 1.75f) return;
    (void)x;
    start_text_input(window, g_secret_input, g_numeric_input, g_plain_input);
    std::printf("text input: the system keyboard again (a tap on the field after the keyboard was put away)\n");
    std::fflush(stdout);
#else
    (void)window, (void)x, (void)y;
#endif
}

void install_text_input_hook() {
#ifdef SDL_PLATFORM_ANDROID
    auto& platform = ImGui::GetPlatformIO();
    if (platform.Platform_SetImeDataFn == ime_data) return;
    g_backend_ime = platform.Platform_SetImeDataFn;
    platform.Platform_SetImeDataFn = ime_data;
#endif
}

void request_frame_rate(const Settings& settings) {
#ifdef SDL_PLATFORM_ANDROID
    const float hz = settings.fps_limit > 60 ? float(std::min(settings.fps_limit, 120)) : 60.0f;
    static float asked = 0;
    if (hz == asked) return;
    asked = hz;
    android_set_frame_rate(hz);
#else
    (void)settings;
#endif
}

namespace {
std::atomic<unsigned> g_lifecycle_notes{0};
}

void note_lifecycle(LifecycleNote note) { g_lifecycle_notes.fetch_or(unsigned(note)); }

bool take_lifecycle(LifecycleNote note) { return (g_lifecycle_notes.fetch_and(~unsigned(note)) & unsigned(note)) != 0; }

} // namespace dw4::game
