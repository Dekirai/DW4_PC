#pragma once

// The F1 menu's one apply layer (docs/CONSOLE_MENU.md): every setting both
// menus change goes through one of these, so the PC's classic F1 menu and
// Android's console menu apply and save a setting the same way. Each is the
// code the classic menu ran inline (the settings.ini field, the side effect
// it had: the swap interval, the display's rate, the renderer's graphics,
// the Thor's controller style, the texture pack's reload) plus
// settings_changed; the file is written when the menu closes, as always
// (host_view.cpp toggle_menu). Nothing here writes a log line or draws.
//
// The side effects outside Settings go through Effects (host_view.cpp gives
// the window's; tests/menu_ops_tests.cpp a recording fake).
#include "next_level_mode.hpp"
#include "overhead_labels.hpp"
#include "pad_family.hpp"
#include "settings.hpp"
#include "weapon_preview_look.hpp"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace dw4::game::ops {

struct Effects {
    virtual ~Effects() = default;
    virtual void swap_interval(bool vsync) { (void)vsync; }             // SDL_GL_SetSwapInterval
    virtual void frame_rate(const Settings& settings) { (void)settings; } // request_frame_rate (Android's 60 / 120 Hz)
    virtual void graphics(const GraphicsOptions& options) { (void)options; } // GlRenderer::set_graphics
    virtual void thor_style() {}                                         // the Thor's pads read with the new style
};

// Ops without side effects beyond Settings (the second screen's section).
Effects& no_effects();

// What an op changes: the settings, their "changed" flag (HostView's
// settings_changed) and the side effects.
struct Target {
    Settings& settings;
    bool& changed;
    Effects& effects;
};

// ---- Display
void set_ui_scale(Target t, int percent); // 0 automatic, else kUiScaleChoices' percent
void set_widescreen(Target t, bool on);
void set_vsync(Target t, bool on);
void set_frame_limit(Target t, int fps);  // 0 off
void set_smooth_motion(Target t, bool on);
void set_camera(Target t, CameraSettings camera);
void set_vr(Target t, VrComfort vr);
void set_hud_layout(Target t, std::size_t index, HudLayout layout);
void set_visibility(Target t, Visibility options);
void set_msaa(Target t, int samples);     // at the next start
// ---- Graphics: the options clamped, the renderer's, settings.ini's
void set_graphics(Target t, GraphicsOptions options);
// The pack folder (empty: mods/textures beside the program), then `reload`.
void set_texture_pack_folder(Target t, const std::filesystem::path& folder, const std::function<void()>& reload);
void set_dump_textures(Target t, bool on, const std::function<void()>& reload);
// ---- Sound, name tags, achievements, the network indicator, Discord
void set_volume(Target t, int percent);
void set_music_volume(Target t, int percent);   // [audio] music
void set_effects_volume(Target t, int percent); // [audio] effects
void set_movie_volume(Target t, int percent);   // [audio] movies
void set_label_mode(Target t, LabelMode mode);
void set_own_label(Target t, bool on); // [hud] own_label
void set_label_scale(Target t, int percent);
void set_label_numbers(Target t, bool on);
void set_enemy_health(Target t, bool on);
void set_drop_mod_slots(Target t, int minimum);
void set_next_level(Target t, NextLevelMode mode); // [hud] next_level
void set_weapon_preview(Target t, WeaponLook look); // [hud] weapon_preview
void set_map_option(Target t, bool MapOptions::*field, bool on);
void set_comfort(Target t, bool ComfortOptions::*field, bool on); // the comfort update's switches (comfort_options.hpp)
void set_play(Target t, bool PlayOptions::*field, bool on);       // F1 > General > Play (play_options.hpp)
void set_map_scale(Target t, MapScale scale, int value);
void set_auto_update(Target t, bool on);
void set_achievements(Target t, bool on);
void set_achievement_popups(Target t, bool on);
void set_net_indicator(Target t, bool on);
void set_follow_popup(Target t, bool on);
inline constexpr char kRollbackLabel[] = "Rollback (experimental)";
inline constexpr char kRollbackHelp[] = "Predict other players' moves to reduce input delay online. Corrections can make them jump.";
inline constexpr char kDirectLabel[] = "Direct connection";
inline constexpr char kDirectHelp[] = "Shares your IP with the host or guests if both opt in. Enables rollback on restart.";
inline constexpr char kDirectLabelDe[] = "Direktverbindung";
inline constexpr char kDirectHelpDe[] = "Teilt deine IP mit Host oder Gästen, wenn beide zustimmen. Aktiviert Rollback nach Neustart.";
void set_direct(Target t, bool on);
void set_rollback(Target t, bool on); // next launch only
// ---- The online chat's [chat] (release 0.2.6, chat_overlay.hpp)
void set_chat_box(Target t, const std::string& word); // "on", "whispers", "off"
void set_chat_fade(Target t, int seconds);            // 5-30, 0: always
void set_chat_timestamps(Target t, bool on);
void set_other_looks(Target t, bool on);
void set_chat_name_colours(Target t, bool on);
void set_chat_hide_in_scenes(Target t, bool on);
void set_chat_system_lines(Target t, bool on);
void set_chat_scale(Target t, int percent);           // 100-200
void set_chat_global(Target t, bool on);
void set_chat_key(Target t, SDL_Scancode key);
// ---- The gestures' [gestures] (gesture_wheel.hpp)
// The wheel's key (SDL_SCANCODE_UNKNOWN: none); a place that had it as its own
// key loses it.
void set_gesture_key(Target t, SDL_Scancode key);
void set_gesture_pad(Target t, GesturePad pad);
void set_gesture_show_others(Target t, bool on);
// The gesture of a place (0-7, clockwise from the top). One that another place
// has swaps the two; an unknown id changes nothing.
void set_gesture_place(Target t, std::size_t place, int id);
// A place's own key (SDL_SCANCODE_UNKNOWN: none); another place that had it
// loses it.
void set_gesture_direct_key(Target t, std::size_t place, SDL_Scancode key);
void reset_gesture_wheel(Target t); // the places only: the first eight gestures again
void set_discord(Target t, bool on);
// ---- Controls
void set_prompts(Target t, std::optional<PadFamily> family); // nullopt: automatic
void set_thor_style(Target t, ThorStyle style);
void set_nintendo_layout(Target t, NintendoLayout layout);
void set_menu_buttons(Target t, MenuButtons buttons);
void set_gamecube_layout(Target t, GameCubeLayout layout);
void set_wii_driver(Target t, WiiDriver driver);
void set_gc_adapter(Target t, bool on);
void clear_pad_binding(Target t, PadKey key, std::size_t slot);
void reset_pad_bindings(Target t);
// ---- Second screen
void set_screen2_mode(Target t, Screen2Mode mode);
void set_screen2_overlay(Target t, bool on);
// ---- The menu, the start, mods
void set_pause_in_menu(Target t, bool on);
void set_pause_unfocused(Target t, bool on);
void set_skip_intro(Target t, bool on);
void set_mod_enabled(Target t, const std::string& id, bool on); // at the next start

} // namespace dw4::game::ops
