cmake_minimum_required(VERSION 3.24)
project(DW4_PC VERSION 0.62.0 LANGUAGES C CXX)
# The release number (docs/RELEASE.md): the tag v<release>, the packages and the notes docs/changelog/<release>.txt.
# The game's own version above is what the online server and LAN compare; the updater compares this one with the newest
# tag on GitHub. scripts/release.ps1 reads both lines.
set(DW4_PC_RELEASE "0.8.0")
if(NOT DW4_PC_RELEASE MATCHES "^[0-9]+[.][0-9]+[.][0-9]+$")
  message(FATAL_ERROR "DW4_PC_RELEASE must be x.y.z: ${DW4_PC_RELEASE}")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# No path of the build machine in the binaries: __FILE__ of every target from
# here on, the fetched dependencies' included, is relative
# (cmake/trim_build_paths.cmake).
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/trim_build_paths.cmake)
dw4_trim_build_paths()
option(DW4_BUILD_APP "Build the native game runtime (SDL3/OpenGL/ImGui)" ${WIN32})
option(DW4_STEAMVR "Enable experimental SteamVR on Windows (OpenVR SDK required)" OFF)
option(DW4_VR_ADDON "Bundle the OpenVR runtime and Touch bindings in the Windows executable" OFF)
# One self-contained EXE: the C++ runtime linked in, so a clean Windows needs
# no Visual C++ redistributable (applies to the dependencies built here too).
if(MSVC)
  option(DW4_STATIC_RUNTIME "Link the C++ runtime statically" ON)
  if(DW4_STATIC_RUNTIME)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  endif()
endif()
include(CTest)

# Portable core: original file formats (IGB, packages, textures, meshes),
# Lua 4 bytecode, Enbaya animation, pad and motion primitives.
add_library(dw4_core
  src/assets.cpp src/igb.cpp src/igb_document.cpp src/resources.cpp src/packages.cpp src/scripts.cpp
  src/lua4.cpp src/pad.cpp src/textures.cpp src/meshes.cpp src/skinning.cpp src/animation_math.cpp
  src/enbaya.cpp src/motion.cpp src/motion_timer.cpp src/adx.cpp src/axfx.cpp src/axmix.cpp src/save_data.cpp src/save_forms.cpp src/card_store.cpp src/save_import.cpp src/sfp.cpp src/sndf.cpp src/sfd.cpp src/ini.cpp src/disc.cpp src/disc_timing.cpp src/card_timing.cpp src/msl_math.cpp
  src/i18n/game_text.cpp src/i18n/language_pack.cpp)
target_include_directories(dw4_core PUBLIC include)
# Recovered scalar operations round separately; explicit std::fma remains
# fused. Preserve IEEE zero-frame infinity/NaN behavior.
if(MSVC)
  set_source_files_properties(src/motion.cpp src/motion_timer.cpp src/animation_math.cpp src/msl_math.cpp PROPERTIES COMPILE_OPTIONS /fp:strict)
  target_compile_options(dw4_core PRIVATE /W4 /permissive- /utf-8)
  add_compile_options(/utf-8)
else()
  set_source_files_properties(src/motion.cpp src/motion_timer.cpp src/animation_math.cpp src/msl_math.cpp PROPERTIES COMPILE_OPTIONS "-fno-fast-math;-ffp-contract=off")
  target_compile_options(dw4_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Native engine runtime: reconstructed original managers, scene graph and
# stage flow on top of dw4_core. No SDL/ImGui dependency.
add_library(dw4_engine src/engine/math.cpp src/engine/gekko_math.cpp src/engine/igb_view.cpp src/engine/scene_graph.cpp
  src/engine/engine.cpp src/engine/engine_picture.cpp src/engine/picture_cache.cpp src/engine/lua_host.cpp src/engine/managers_core.cpp src/engine/model_ctrl.cpp
  src/engine/actor.cpp src/engine/collision.cpp src/engine/ui.cpp src/engine/text_l10n.cpp src/engine/title.cpp src/engine/load_intf.cpp
  src/engine/mat_ctrl.cpp src/engine/generater.cpp src/engine/enemy_watch.cpp src/engine/randomizer.cpp src/engine/randomizer_loot.cpp src/engine/combat.cpp src/engine/battle_variant.cpp src/engine/status.cpp src/engine/save_game.cpp src/engine/save_util.cpp src/engine/save_menu.cpp src/engine/menu_text.cpp src/engine/shadow.cpp src/engine/particles.cpp src/engine/water.cpp src/engine/change_pos.cpp
  src/engine/hud.cpp src/engine/items.cpp src/engine/panel.cpp src/engine/weapon_fusion.cpp src/engine/loot_box.cpp
  src/engine/subwnd.cpp src/engine/subwnd_folder.cpp src/engine/subwnd_skill.cpp
  src/engine/subwnd_shop.cpp src/engine/save_state.cpp src/engine/port_events.cpp src/engine/online.cpp
  src/engine/online_cameras.cpp src/engine/online_exits.cpp src/engine/online_scenes.cpp src/engine/online_story.cpp src/engine/sound_origins.cpp src/engine/sound_output.cpp src/engine/effect_lane.cpp
  src/engine/online_departure.cpp src/engine/online_travel.cpp src/engine/online_staff.cpp src/engine/online_spawn.cpp src/engine/spawn_donor.cpp src/engine/floor_switches.cpp
  src/engine/tick_state.cpp src/engine/tick_state_managers.cpp)
# The start-up self-test of the simulation's math (dw4::sim, docs/ANDROID.md
# "Determinism across platforms"): its own line, so branches that add engine
# sources above do not meet it.
target_sources(dw4_engine PRIVATE src/engine/sim_selftest.cpp)
# The level sync (dw4/engine/level_sync.hpp): a guest above the host's level
# plays at the host's level.
target_sources(dw4_engine PRIVATE src/engine/level_sync.cpp src/engine/online_level.cpp)
# The import of the official PAL PlayStation 2 text from the player's own
# disc (docs/L10N_PS2.md 8; the game's Shift-JIS table is the engine's).
target_sources(dw4_engine PRIVATE src/i18n/pal_import.cpp)
# The comfort update (0.3.2): the lobby fast travel with its window, and what
# an item asks of a player (read only, for the picture).
target_sources(dw4_engine PRIVATE src/engine/lobby_travel.cpp src/engine/timed_run.cpp src/engine/ride_skip.cpp src/engine/subwnd_travel.cpp src/engine/subwnd_travel_players.cpp
  src/engine/equipment_needs.cpp
  src/engine/text_fixes.cpp)
# The play rules (0.4.0, Cheats::play_rules): the new fights, the game's
# windows at double speed and the services at a Security Hole.
target_sources(dw4_engine PRIVATE src/engine/gear.cpp src/engine/fight_rules.cpp src/engine/quick_menus.cpp src/engine/security_hole.cpp
  src/engine/subwnd_hole.cpp src/engine/form_change.cpp)
# The host stores (docs/ROLLBACK_D2.md): what the disc alone decides, outside the state. In the engine library, not
# in the core: the heap scopes of dw4/host_alloc.hpp do nothing there.
target_sources(dw4_engine PRIVATE src/host_store.cpp src/engine/document_store.cpp src/engine/scene_cache.cpp)
target_sources(dw4_engine PRIVATE src/engine/sound_store.cpp)
target_link_libraries(dw4_engine PUBLIC dw4_core)
# The Gekko arithmetic rounds only where the original rounds (no contraction).
if(MSVC)
  target_compile_options(dw4_engine PRIVATE /W3 /permissive- /utf-8)
  set_source_files_properties(src/engine/gekko_math.cpp PROPERTIES COMPILE_OPTIONS /fp:strict)
else()
  set_source_files_properties(src/engine/gekko_math.cpp PROPERTIES COMPILE_OPTIONS "-fno-fast-math;-ffp-contract=off")
endif()

# Rollback for the own player (docs/ROLLBACK_D1.md, docs/SEAMLESS.md 6.13.6).
# Both options make the arena library (src/rollback), give the engine's
# process-wide statics host memory (include/dw4/host_alloc.hpp) and open the
# engine's heap at its entries (include/dw4/state_scope.hpp):
# - DW4_ROLLBACK: the contract in the game itself (src/game/engine_home.hpp);
#   dw4_game replaces operator new. Windows x64 and Android players can opt into
#   the arena for online sessions in F1. Development clients also read
#   DW4_ROLLBACK=1, including unattended runs.
# - DW4_ROLLBACK_PROBE: the prototype's measurement probe
#   (tests/rollback_probe.cpp). Test builds only.
# Without either no source compiles differently.
option(DW4_ROLLBACK "Enable optional rollback in the game on Windows x64 or Android" OFF)
option(DW4_ROLLBACK_PROBE "Rollback arena prototype and probe (test builds only)" OFF)
if(DW4_ROLLBACK OR DW4_ROLLBACK_PROBE)
  target_compile_definitions(dw4_engine PUBLIC DW4_ROLLBACK_ARENA=1)
  if(DW4_ROLLBACK)
    target_compile_definitions(dw4_engine PUBLIC DW4_ROLLBACK=1)
  endif()
  if(DW4_ROLLBACK_PROBE)
    target_compile_definitions(dw4_engine PUBLIC DW4_ROLLBACK_PROBE=1)
  endif()
  target_sources(dw4_engine PRIVATE src/rollback/host_alloc.cpp)
  if(WIN32)
    add_library(dw4_rollback STATIC src/rollback/arena_heap.cpp src/rollback/state_arena.cpp src/rollback/state_arena_win.cpp src/rollback/escape_scan.cpp src/rollback/arena_guard.cpp)
    target_include_directories(dw4_rollback PUBLIC src/rollback)
    target_link_libraries(dw4_rollback PUBLIC dw4_engine PRIVATE dbghelp)
    if(MSVC)
      # (Names for the escape detectors' reports; no effect on the code.)
      target_compile_options(dw4_core PRIVATE /Z7)
      target_compile_options(dw4_engine PRIVATE /Z7)
      target_compile_options(dw4_rollback PRIVATE /Z7)
    endif()
  elseif(ANDROID)
    # The memfd backend; cmake/android.cmake puts the probe into the debug
    # APK's libmain.so (its --rollback-probe mode).
    add_library(dw4_rollback STATIC src/rollback/arena_heap.cpp src/rollback/state_arena.cpp src/rollback/state_arena_android.cpp src/rollback/escape_scan.cpp src/rollback/arena_guard.cpp)
    target_include_directories(dw4_rollback PUBLIC src/rollback)
    target_link_libraries(dw4_rollback PUBLIC dw4_engine)
  else()
    message(FATAL_ERROR "DW4_ROLLBACK and DW4_ROLLBACK_PROBE need a StateArena backend: Windows or Android only")
  endif()
endif()

# Seamless online co-op client (docs/SEAMLESS.md): the DW4R2 relay protocol,
# pads on the wire, pacing, the WinHTTP worker with certificate pinning, the
# DPAPI token, the session state machine and the online gates. No SDL / ImGui.
# DW4_ONLINE_DEV: a development build may talk to a loopback test server
# (DW4_ONLINE_SERVER / DW4_ONLINE_PIN); release builds never do.
option(DW4_ONLINE_DEV "Online client development build (loopback test server allowed)" OFF)
add_library(dw4_online STATIC
  src/game/online/cpu_gate.cpp src/game/online/env_check.cpp src/game/online/pad_wire.cpp src/game/online/pad_stream.cpp src/game/online/wire.cpp
  src/game/online/pacing.cpp src/game/online/frontier.cpp src/game/online/net_stats.cpp src/game/online/net_log.cpp src/game/online/host_priority.cpp src/game/online/server_config.cpp src/game/online/http.cpp src/game/online/token_store.cpp
  src/game/online/json.cpp src/game/online/room_settings.cpp src/game/online/api.cpp src/game/online/characters_api.cpp src/game/online/character_texts.cpp src/game/online/transport.cpp
  src/game/online/direct.cpp src/game/online/session.cpp src/game/online/session_go.cpp src/game/online/session_timed.cpp
  src/game/online/presence.cpp src/game/online/engine_adapter.cpp src/game/online/lobby_api.cpp
  src/game/online/lobby.cpp src/game/online/achievement_api.cpp src/game/online/title_driver.cpp
  src/game/online/prompt_wire.cpp src/game/online/session_prompt.cpp src/game/online/chat.cpp src/game/online/chat_ui.cpp src/game/online/chat_page.cpp src/game/online/session_chat.cpp src/game/online/session_party.cpp src/game/online/session_follow.cpp
  src/game/online/session_gestures.cpp
  src/game/online/website.cpp)
# The gestures' table (the chat's words) and their name in the lobby's presence.
target_sources(dw4_online PRIVATE src/game/gesture_table.cpp src/game/online/gesture_name.cpp)
# The forms' names (the texts of the online characters).
target_sources(dw4_online PRIVATE src/game/presence_data.cpp)
target_include_directories(dw4_online PUBLIC src/game)
target_link_libraries(dw4_online PUBLIC dw4_engine)
option(DW4_LOCAL_TEST_ONLY "Private loopback build without public services" OFF)
if(DW4_LOCAL_TEST_ONLY)
  if(NOT DW4_ONLINE_DEV OR NOT WIN32 OR DW4_PC_COMMIT)
    message(FATAL_ERROR "The private test client requires a Windows development build without a release commit")
  endif()
  target_compile_definitions(dw4_online PUBLIC DW4_LOCAL_TEST_ONLY=1)
endif()
if(DW4_ONLINE_DEV)
  target_compile_definitions(dw4_online PUBLIC DW4_ONLINE_DEV=1)
endif()
if(MSVC)
  target_compile_options(dw4_online PRIVATE /W4 /permissive- /utf-8)
  if(DW4_STATIC_RUNTIME)
    target_compile_definitions(dw4_online PRIVATE DW4_CRT_STATIC=1)
  endif()
endif()
if(WIN32)
  target_link_libraries(dw4_online PUBLIC winhttp crypt32 bcrypt ws2_32)
elseif(NOT ANDROID AND NOT APPLE)
  find_package(OpenSSL REQUIRED COMPONENTS Crypto)
  target_link_libraries(dw4_online PRIVATE OpenSSL::Crypto)
endif()
# The online character (docs/SEAMLESS.md 9): the virtual card, the uploads
# with If-Match, the automatic saves; the cloud backup of the local save.
target_sources(dw4_online PRIVATE src/game/online/character.cpp src/game/online/unsent_saves.cpp src/game/online/cloud_save.cpp)
# The SPKI pins of the DW4Online server's certificate (docs/SEAMLESS.md 10,
# docs/DEVELOPMENT.md "Release builds and the server pins"), a build step: never a key in the
# repository. DW4_ONLINE_PINS="<in use>,<spare>" or, when it is empty, the
# pins in DW4_ONLINE_PINS_FILE (default local/online_pins.txt, gitignored:
# one pin per line, # comments). A pin
# is the base64 SHA-256 of the certificate's SubjectPublicKeyInfo (44
# characters). Without pins the client refuses the server (fail closed);
# DW4_ONLINE_REQUIRE_PINS=ON makes that a configure error (release packages).
set(DW4_ONLINE_PINS "" CACHE STRING "SPKI pins of the DW4Online server: in use[,spare] (docs/DEVELOPMENT.md)")
set(DW4_ONLINE_PINS_FILE "${CMAKE_CURRENT_SOURCE_DIR}/local/online_pins.txt" CACHE FILEPATH "SPKI pins of the DW4Online server, one per line (docs/DEVELOPMENT.md)")
option(DW4_ONLINE_REQUIRE_PINS "Fail the configure step without DW4Online server pins (release packages)" OFF)
set(DW4_PIN_LIST "")
set(dw4_pins_source "DW4_ONLINE_PINS")
# The pins file's presence is a configure input even while it is missing (the
# review of det51): a build folder configured without it (a worktree, Gradle's
# .cxx folder) configures again once the file appears or goes, and its content
# below once it is there. CMake's glob check runs before every build; the path
# is a glob pattern here, so it must not contain [ ] * or ?.
file(GLOB dw4_pins_file_seen CONFIGURE_DEPENDS "${DW4_ONLINE_PINS_FILE}")
if(NOT DW4_ONLINE_PINS STREQUAL "")
  string(REPLACE "," ";" DW4_PIN_LIST "${DW4_ONLINE_PINS}")
elseif(EXISTS "${DW4_ONLINE_PINS_FILE}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${DW4_ONLINE_PINS_FILE}")
  file(STRINGS "${DW4_ONLINE_PINS_FILE}" dw4_pin_lines)
  foreach(line IN LISTS dw4_pin_lines)
    if(NOT line MATCHES "^[ \t]*#")
      list(APPEND DW4_PIN_LIST "${line}")
    endif()
  endforeach()
  set(dw4_pins_source "${DW4_ONLINE_PINS_FILE}")
endif()
list(TRANSFORM DW4_PIN_LIST STRIP)
list(REMOVE_ITEM DW4_PIN_LIST "")
list(LENGTH DW4_PIN_LIST dw4_pin_count)
if(dw4_pin_count GREATER 2)
  message(FATAL_ERROR "DW4Online server pins: at most two (in use, spare), ${dw4_pin_count} in ${dw4_pins_source}")
endif()
foreach(pin IN LISTS DW4_PIN_LIST)
  string(LENGTH "${pin}" pin_length)
  if(NOT pin MATCHES "^[A-Za-z0-9+/]+=$" OR NOT pin_length EQUAL 44)
    message(FATAL_ERROR "DW4Online server pin '${pin}' (${dw4_pins_source}) is not a base64 SHA-256 (44 characters ending in '=')")
  endif()
endforeach()
if(dw4_pin_count GREATER 0)
  list(GET DW4_PIN_LIST 0 dw4_pin_in_use)
  target_compile_definitions(dw4_online PRIVATE "DW4_SERVER_PIN_IN_USE=\"${dw4_pin_in_use}\"")
  if(dw4_pin_count GREATER 1)
    list(GET DW4_PIN_LIST 1 dw4_pin_spare)
    target_compile_definitions(dw4_online PRIVATE "DW4_SERVER_PIN_SPARE=\"${dw4_pin_spare}\"")
  endif()
  message(STATUS "DW4Online server pins: ${dw4_pin_count} (${dw4_pins_source})")
elseif(DW4_ONLINE_REQUIRE_PINS)
  message(FATAL_ERROR "DW4Online server pins missing: set DW4_ONLINE_PINS or write ${DW4_ONLINE_PINS_FILE} (docs/DEVELOPMENT.md, Release builds and the server pins)")
else()
  message(STATUS "DW4Online server pins: none (the online client refuses the server until they are set, docs/DEVELOPMENT.md)")
endif()
string(REPLACE ";" "," DW4_PINS_JOINED "${DW4_PIN_LIST}")

# Android (docs/ANDROID.md): android/ is only the Gradle wrapper around this
# file. cmake/android.cmake turns the game below into the app's native
# library libmain.so with SDL3 as libSDL3.so (DW4_BUILD_APP on, no tests;
# Gradle builds only dw4_game). Its DW4_ANDROID_APP=OFF builds only the
# portable libraries above (android/ndk-core-check.cmd).
if(ANDROID)
  include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/android.cmake)
  if(DW4_ANDROID_APP AND NOT DW4_ANDROID_PROBE AND NOT DW4_ANDROID_DET)
    target_compile_definitions(dw4_online PRIVATE DW4_DIRECT_JNI=1)
    target_link_libraries(dw4_online PRIVATE SDL3::SDL3)
  endif()
endif()
# The simulation's floating-point flags on every compiler and the configure
# check that they hold (docs/ANDROID.md, "Determinism across platforms").
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/sim_flags.cmake)

# Development tools: IGB inspection and logical resource catalog.
add_executable(dw4_inspect tools/dw4_inspect.cpp)
target_link_libraries(dw4_inspect PRIVATE dw4_core)
add_executable(dw4_catalog tools/dw4_catalog.cpp)
target_link_libraries(dw4_catalog PRIVATE dw4_core)
# Round I1a's first tasks (docs/SEAMLESS.md 19.25): headless engine probes for
# the world without rooms (settings at a restore, the stage redirect, HOME and
# the game over). A development tool, never part of the game.
add_executable(dw4_world_probe tools/world_probe.cpp)
target_link_libraries(dw4_world_probe PRIVATE dw4_engine dw4_online)
# Translation tools (docs/L10N.md 4): the English corpus for translators and
# the lint of a translated game.tsv with the engine's font layout.
add_library(dw4_l10n_tools STATIC tools/l10n/l10n.cpp)
target_link_libraries(dw4_l10n_tools PUBLIC dw4_engine)
add_executable(dw4_l10n tools/l10n/dw4_l10n.cpp)
target_link_libraries(dw4_l10n PRIVATE dw4_l10n_tools)

if(BUILD_TESTING)
  foreach(suite assets igb igb_document resources packages scripts lua4 textures meshes skinning animation_math enbaya adx save_data save_import card_store sfp sfd ini disc)
    add_executable(dw4_${suite}_tests tests/${suite}_tests.cpp)
    target_link_libraries(dw4_${suite}_tests PRIVATE dw4_core)
    add_test(NAME ${suite} COMMAND dw4_${suite}_tests)
  endforeach()
  add_executable(dw4_extra_form_tests tests/extra_form_tests.cpp)
  target_link_libraries(dw4_extra_form_tests PRIVATE dw4_engine)
  add_test(NAME extra_form COMMAND dw4_extra_form_tests "${DW4_TEST_DATA}")
  add_executable(dw4_story_form_tests tests/story_form_tests.cpp)
  target_link_libraries(dw4_story_form_tests PRIVATE dw4_engine)
  add_test(NAME story_form COMMAND dw4_story_form_tests)
  add_executable(dw4_scene_tests tests/scene_tests.cpp)
  target_link_libraries(dw4_scene_tests PRIVATE dw4_engine)
  add_test(NAME scene COMMAND dw4_scene_tests)
  # (pad: the PADINPUT redirect of Engine::pads too; online_cameras: the
  # seamless co-op cameras and exits, docs/SEAMLESS.md 4 and 5.2; i18n: the
  # translation catalog, language packs and font additions, docs/L10N.md)
  # (msl_math: the MSL routines against the DOL's results, dw4::sim's rules and
  # the start-up self-test, docs/ANDROID.md "Determinism across platforms")
  foreach(suite gekko_math msl_math messenger pad online_cameras i18n pal_import)
    add_executable(dw4_${suite}_tests tests/${suite}_tests.cpp)
    target_link_libraries(dw4_${suite}_tests PRIVATE dw4_engine)
    add_test(NAME ${suite} COMMAND dw4_${suite}_tests)
  endforeach()
  # (i18n also reads the committed fan translation, data/lang/de/game.tsv.)
  target_compile_definitions(dw4_i18n_tests PRIVATE DW4_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  # (The DOL's results at the MSL routines' edges and the exact fmaf ties.)
  add_test(NAME msl_math_vectors COMMAND dw4_msl_math_tests --vectors "${CMAKE_CURRENT_SOURCE_DIR}/tests/msl_edge_vectors.txt"
                                         "${CMAKE_CURRENT_SOURCE_DIR}/tests/fmaf_vectors.txt")
  # The translation lint and the shipped form's converter on synthetic fonts and texts (tools/l10n).
  add_executable(dw4_l10n_lint_tests tests/l10n_lint_tests.cpp)
  target_link_libraries(dw4_l10n_lint_tests PRIVATE dw4_l10n_tools)
  add_test(NAME l10n_lint COMMAND dw4_l10n_lint_tests)
  # Randomizer: seeds, pools, the loading zone table, the save bond (sidecar) and spoiler.
  add_executable(dw4_randomizer_tests tests/randomizer_tests.cpp src/game/randomizer_save.cpp)
  target_link_libraries(dw4_randomizer_tests PRIVATE dw4_engine)
  add_test(NAME randomizer COMMAND dw4_randomizer_tests "${DW4_TEST_DATA}")
  include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/randomizer_tests.cmake) # (rules 2: loot per place, options, the solver)
  add_executable(dw4_interpolation_tests tests/interpolation_tests.cpp src/game/interpolation.cpp)
  target_link_libraries(dw4_interpolation_tests PRIVATE dw4_engine)
  add_test(NAME interpolation COMMAND dw4_interpolation_tests)
  # Presence features (no SDL / ImGui): the engine's observe-only port events,
  # the Discord IPC framing with a fake discord-ipc pipe server, the area /
  # form tables, the name tags' projection and the achievement rules.
  add_executable(dw4_port_events_tests tests/port_events_tests.cpp)
  target_include_directories(dw4_port_events_tests PRIVATE src/game) # (folder_notice.hpp, header only)
  target_link_libraries(dw4_port_events_tests PRIVATE dw4_engine)
  add_test(NAME port_events COMMAND dw4_port_events_tests)
  # The way to the Dread Note: the notice that names Gekomon's talk, and with
  # the game data the talk itself on every difficulty, alone and by a guest.
  add_executable(dw4_story_notice_tests tests/story_notice_tests.cpp)
  target_include_directories(dw4_story_notice_tests PRIVATE src/game)
  target_link_libraries(dw4_story_notice_tests PRIVATE dw4_engine)
  add_test(NAME story_notice COMMAND dw4_story_notice_tests "${DW4_TEST_DATA}")
  # The four floor switches before a gate (floor_switches.hpp): their notices,
  # and with the game data the Dread Note's gate alone, with other players and
  # after one of them has left.
  add_executable(dw4_floor_switches_tests tests/floor_switches_tests.cpp)
  target_include_directories(dw4_floor_switches_tests PRIVATE src/game)
  target_link_libraries(dw4_floor_switches_tests PRIVATE dw4_engine)
  add_test(NAME floor_switches COMMAND dw4_floor_switches_tests "${DW4_TEST_DATA}")
  add_executable(dw4_presence_tests tests/presence_tests.cpp src/game/discord_ipc.cpp src/game/discord_presence.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_presence_tests PRIVATE src/game include)
  add_test(NAME presence COMMAND dw4_presence_tests "${CMAKE_CURRENT_SOURCE_DIR}/data/online/areas.json")
  add_executable(dw4_labels_tests tests/labels_tests.cpp src/game/overhead_labels.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_labels_tests PRIVATE src/game)
  target_link_libraries(dw4_labels_tests PRIVATE dw4_engine)
  add_test(NAME labels COMMAND dw4_labels_tests)
  # The HUD's Next LV line (0.2.6): the amount's rule, the insertion into the
  # presented list, the mode; with DW4_TEST_DATA the real NORMAL font's glyphs
  # and the longest line's width.
  add_executable(dw4_hud_next_level_tests tests/hud_next_level_tests.cpp src/game/hud_next_level.cpp src/game/game_font.cpp)
  target_include_directories(dw4_hud_next_level_tests PRIVATE src/game)
  target_link_libraries(dw4_hud_next_level_tests PRIVATE dw4_engine)
  add_test(NAME hud_next_level COMMAND dw4_hud_next_level_tests "${DW4_TEST_DATA}" "${CMAKE_CURRENT_SOURCE_DIR}/data/online/chat_charset.txt")
  # The comfort update (0.3.2), one program per part, each without a window.
  # With DW4_TEST_DATA the icons' needs are held against the simulation's own
  # rule, and "observe" plays with and without all of the parts (the same
  # fingerprints).
  add_executable(dw4_comfort_charge_tests tests/comfort_charge_tests.cpp src/game/hud_charge_bar.cpp src/game/hud_panel_items.cpp
    src/game/stat_art.cpp)
  target_include_directories(dw4_comfort_charge_tests PRIVATE src/game)
  target_link_libraries(dw4_comfort_charge_tests PRIVATE dw4_engine)
  add_test(NAME comfort_charge COMMAND dw4_comfort_charge_tests)
  add_executable(dw4_comfort_arrows_tests tests/comfort_arrows_tests.cpp src/game/team_arrows.cpp src/game/hud_zones.cpp
    src/game/overhead_labels.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_comfort_arrows_tests PRIVATE src/game)
  target_link_libraries(dw4_comfort_arrows_tests PRIVATE dw4_engine)
  add_test(NAME comfort_arrows COMMAND dw4_comfort_arrows_tests)
  add_executable(dw4_comfort_icons_tests tests/comfort_icons_tests.cpp src/game/stat_icons.cpp src/game/item_needs.cpp
    src/game/hud_panel_items.cpp src/game/stat_art.cpp src/game/game_font.cpp)
  target_include_directories(dw4_comfort_icons_tests PRIVATE src/game src/engine)
  target_link_libraries(dw4_comfort_icons_tests PRIVATE dw4_engine)
  add_test(NAME comfort_icons COMMAND dw4_comfort_icons_tests "${DW4_TEST_DATA}")
  # The disc's wrong English texts as they are shown (text_fixes.hpp); with the game data every weapon's description.
  add_executable(dw4_text_fixes_tests tests/text_fixes_tests.cpp)
  target_include_directories(dw4_text_fixes_tests PRIVATE src/engine)
  target_compile_definitions(dw4_text_fixes_tests PRIVATE DW4_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(dw4_text_fixes_tests PRIVATE dw4_engine)
  add_test(NAME text_fixes COMMAND dw4_text_fixes_tests "${DW4_TEST_DATA}")
  add_executable(dw4_comfort_weapons_tests tests/comfort_weapons_tests.cpp src/game/hud_weapon_window.cpp src/game/hud_panel_items.cpp
    src/game/hud_zones.cpp src/game/stat_art.cpp src/game/game_font.cpp)
  target_include_directories(dw4_comfort_weapons_tests PRIVATE src/game)
  target_link_libraries(dw4_comfort_weapons_tests PRIVATE dw4_engine)
  add_test(NAME comfort_weapons COMMAND dw4_comfort_weapons_tests)
  add_executable(dw4_comfort_observe_tests tests/comfort_observe_tests.cpp src/game/hud_charge_bar.cpp src/game/hud_weapon_window.cpp src/game/hud_display.cpp
    src/game/stat_icons.cpp src/game/item_needs.cpp src/game/team_arrows.cpp src/game/hud_zones.cpp src/game/overhead_labels.cpp
    src/game/presence_data.cpp src/game/hud_panel_items.cpp src/game/stat_art.cpp src/game/game_font.cpp)
  target_include_directories(dw4_comfort_observe_tests PRIVATE src/game)
  target_link_libraries(dw4_comfort_observe_tests PRIVATE dw4_engine)
  add_test(NAME comfort_observe COMMAND dw4_comfort_observe_tests "${DW4_TEST_DATA}")
  add_executable(dw4_comfort_players_tests tests/comfort_players_tests.cpp src/game/travel_players.cpp)
  target_include_directories(dw4_comfort_players_tests PRIVATE src/game src/engine)
  target_link_libraries(dw4_comfort_players_tests PRIVATE dw4_engine dw4_online)
  add_test(NAME comfort_players COMMAND dw4_comfort_players_tests)
  # The ghost figures of the hub stages (docs/SEAMLESS.md 12): placement,
  # draw list order, camera fade; with the game data also a form's figure.
  add_executable(dw4_map_markers_tests tests/map_markers_tests.cpp src/game/map_markers.cpp src/game/map_floor.cpp
    src/game/overhead_labels.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_map_markers_tests PRIVATE src/game)
  target_link_libraries(dw4_map_markers_tests PRIVATE dw4_engine)
  add_test(NAME map_markers COMMAND dw4_map_markers_tests "${DW4_TEST_DATA}")
  add_executable(dw4_map_floor_tests tests/map_floor_tests.cpp src/game/map_floor.cpp)
  target_include_directories(dw4_map_floor_tests PRIVATE src/game)
  target_link_libraries(dw4_map_floor_tests PRIVATE dw4_engine)
  add_test(NAME map_floor COMMAND dw4_map_floor_tests)
  # All clients render tracked peers, even without the headset SDK.
  add_executable(dw4_vr_rig_tests tests/vr_rig_tests.cpp src/game/vr_rig.cpp)
  target_include_directories(dw4_vr_rig_tests PRIVATE src/game)
  target_link_libraries(dw4_vr_rig_tests PRIVATE dw4_engine)
  add_test(NAME vr_rig COMMAND dw4_vr_rig_tests "${DW4_TEST_DATA}")
  add_executable(dw4_ghosts_tests tests/ghosts_tests.cpp src/game/ghost_figures.cpp src/game/carry_pose.cpp src/game/vr_rig.cpp src/game/overhead_labels.cpp src/game/presence_data.cpp
    src/game/gesture_pose.cpp src/game/gesture_table.cpp)
  target_include_directories(dw4_ghosts_tests PRIVATE src/game)
  target_link_libraries(dw4_ghosts_tests PRIVATE dw4_engine)
  add_test(NAME ghosts COMMAND dw4_ghosts_tests "${DW4_TEST_DATA}")
  # The crown beside a crowned enemy, with the game data only: against the icon
  # the simulation itself makes from SETRAREICON, and that the picture leaves the
  # simulation alone.
  add_executable(dw4_crown_icons_tests tests/crown_icons_tests.cpp src/game/crown_icons.cpp src/game/interpolation.cpp)
  target_include_directories(dw4_crown_icons_tests PRIVATE src/game)
  target_link_libraries(dw4_crown_icons_tests PRIVATE dw4_engine)
  add_test(NAME crown_icons COMMAND dw4_crown_icons_tests "${DW4_TEST_DATA}")
  # The 3D weapon preview. Without game data its places and layout only. With
  # it: what the panel shows beside the real buy list (a level 50 Agumon's
  # stock, then every weapon of the table put into it), the name's size and
  # colour, all 74 weapon packages and every form with every weapon it can hold
  # inside the panel at sampled moments, damaged packages, and the Device
  # Folder, sockets, bank, sell list and Appraiser with packages that come late.
  add_executable(dw4_weapon_preview_tests tests/weapon_preview_tests.cpp src/game/weapon_preview.cpp src/game/turning_figure.cpp src/game/game_font.cpp
    src/game/presence_data.cpp)
  target_include_directories(dw4_weapon_preview_tests PRIVATE src/game)
  target_link_libraries(dw4_weapon_preview_tests PRIVATE dw4_engine)
  add_test(NAME weapon_preview COMMAND dw4_weapon_preview_tests "${DW4_TEST_DATA}")
  # Gestures. gesture_pose: the table, the timelines, and (game data) every row's pictures on every form's models.
  add_executable(dw4_gesture_pose_tests tests/gesture_pose_tests.cpp src/game/gesture_pose.cpp src/game/gesture_table.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_gesture_pose_tests PRIVATE src/game)
  target_link_libraries(dw4_gesture_pose_tests PRIVATE dw4_engine)
  add_test(NAME gesture_pose COMMAND dw4_gesture_pose_tests "${DW4_TEST_DATA}")
  # gestures: starts, ends and limits, and (game data) the run with gestures against the run without: the same
  # fingerprints and states at every step, the same pictures without one.
  add_executable(dw4_gestures_tests tests/gestures_tests.cpp src/game/gestures.cpp src/game/gesture_pose.cpp src/game/gesture_table.cpp
    src/game/ghost_figures.cpp src/game/carry_pose.cpp src/game/vr_rig.cpp src/game/overhead_labels.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_gestures_tests PRIVATE src/game)
  target_link_libraries(dw4_gestures_tests PRIVATE dw4_engine)
  add_test(NAME gestures COMMAND dw4_gestures_tests "${DW4_TEST_DATA}")
  # online_gestures: sessions and gestures of several machines against the fake hub, tied as in the game's loop
  # (gesture_link.hpp): the same steps on all of them, joiners, leavers, lost connections, nothing in the simulation.
  add_executable(dw4_online_gestures_tests tests/online_gestures_tests.cpp src/game/gestures.cpp src/game/gesture_pose.cpp
    src/game/ghost_figures.cpp src/game/carry_pose.cpp src/game/vr_rig.cpp src/game/overhead_labels.cpp src/game/presence_data.cpp src/game/netplay.cpp)
  target_link_libraries(dw4_online_gestures_tests PRIVATE dw4_online)
  if(WIN32)
    target_link_libraries(dw4_online_gestures_tests PRIVATE ws2_32 iphlpapi)
  endif()
  add_test(NAME online_gestures COMMAND dw4_online_gestures_tests)
  add_executable(dw4_online_direct_tests tests/online_direct_tests.cpp)
  target_link_libraries(dw4_online_direct_tests PRIVATE dw4_online)
  add_test(NAME online_direct COMMAND dw4_online_direct_tests)
  # gesture_wheel: sectors, hold and tap, the closing's release rule (no window, no device).
  add_executable(dw4_gesture_wheel_tests tests/gesture_wheel_tests.cpp src/game/gesture_wheel.cpp)
  target_include_directories(dw4_gesture_wheel_tests PRIVATE src/game)
  target_link_libraries(dw4_gesture_wheel_tests PRIVATE dw4_core)
  add_test(NAME gesture_wheel COMMAND dw4_gesture_wheel_tests)
  # Seamless online co-op, the engine side. With the game data (a disc image
  # or an extracted folder, never in the repository) it also plays membership
  # scenarios in real stages; without, those are skipped.
  set(DW4_TEST_DATA "" CACHE PATH "Game data for the online engine scenarios (optional)")
  add_executable(dw4_online_tests tests/online_tests.cpp)
  target_link_libraries(dw4_online_tests PRIVATE dw4_engine dw4_online) # (dw4_online: the GameEngineLink checks)
  target_compile_definitions(dw4_online_tests PRIVATE DW4_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME online COMMAND dw4_online_tests "${DW4_TEST_DATA}")
  # Release 0.2.6, the GM tools inside the engine (026_GM_design.md 11): the staff state's bytes, the queue, and with the
  # game data the ops in stag0101 on the host and an engine restored from its load snapshot.
  add_executable(dw4_online_staff_tests tests/online_staff_tests.cpp)
  target_link_libraries(dw4_online_staff_tests PRIVATE dw4_engine)
  add_test(NAME online_staff COMMAND dw4_online_staff_tests "${DW4_TEST_DATA}")
  # The staff ops' golden vectors the server's applier is held to (data/online/staff_golden.txt), run in the engine again.
  add_executable(dw4_staff_golden_tests tests/staff_golden_tests.cpp)
  target_link_libraries(dw4_staff_golden_tests PRIVATE dw4_engine)
  target_compile_definitions(dw4_staff_golden_tests PRIVATE DW4_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  add_test(NAME staff_golden COMMAND dw4_staff_golden_tests "${DW4_TEST_DATA}")
  set_tests_properties(staff_golden PROPERTIES SKIP_REGULAR_EXPRESSION "staff_golden: skipped")
  # The same ops on the extra form's row, in use and not, and what they refuse.
  add_executable(dw4_extra_form_staff_tests tests/extra_form_staff_tests.cpp)
  target_link_libraries(dw4_extra_form_staff_tests PRIVATE dw4_engine)
  add_test(NAME extra_form_staff COMMAND dw4_extra_form_staff_tests "${DW4_TEST_DATA}")
  set_tests_properties(extra_form_staff PROPERTIES SKIP_REGULAR_EXPRESSION "extra_form_staff: skipped")
  # The staff command /spawn (op 18): its monster list against data/online/spawn_monsters.txt and the numbers of the op;
  # with the game data the refusals, the mark, the reward, two engines side by side and every monster of every stage.
  add_executable(dw4_online_spawn_tests tests/online_spawn_tests.cpp)
  target_link_libraries(dw4_online_spawn_tests PRIVATE dw4_engine)
  target_compile_definitions(dw4_online_spawn_tests PRIVATE DW4_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME online_spawn COMMAND dw4_online_spawn_tests "${DW4_TEST_DATA}")
  # The end of the status effects (status.cpp): with the game data, every way in which a model leaves with its icons, the
  # values a stage leaves on a player, a stage group, and an older game's save state.
  add_executable(dw4_status_end_tests tests/status_end_tests.cpp)
  target_link_libraries(dw4_status_end_tests PRIVATE dw4_engine)
  add_test(NAME status_end COMMAND dw4_status_end_tests "${DW4_TEST_DATA}")
  # The rates of an online event inside the engine (BonusRates): finds, drops, pickups and EXP in stag0101 (game data).
  add_executable(dw4_online_event_tests tests/online_event_tests.cpp)
  target_link_libraries(dw4_online_event_tests PRIVATE dw4_engine)
  add_test(NAME online_event COMMAND dw4_online_event_tests "${DW4_TEST_DATA}")
  # The extra weapon of a boss during an online event: its table, and with the game data every row on every
  # difficulty in its own stage (about 60 stage loads; a second argument plays only the stages of that name).
  add_executable(dw4_online_boss_tests tests/online_boss_tests.cpp)
  target_link_libraries(dw4_online_boss_tests PRIVATE dw4_engine)
  add_test(NAME online_boss COMMAND dw4_online_boss_tests "${DW4_TEST_DATA}")
  # The level sync (docs/SEAMLESS.md 6.3 "Round 030"): its values, the save, several engines in lockstep (game data).
  foreach(suite level_sync level_sync_save online_level)
    add_executable(dw4_${suite}_tests tests/${suite}_tests.cpp)
    target_link_libraries(dw4_${suite}_tests PRIVATE dw4_engine)
    add_test(NAME ${suite} COMMAND dw4_${suite}_tests "${DW4_TEST_DATA}")
  endforeach()
  # Round J's tick state (docs/SEAMLESS.md 6.13.3): idempotence, divergence
  # trials and the rebuild from the visit's load in real stages (game data).
  add_executable(dw4_tick_state_tests tests/tick_state_tests.cpp)
  target_link_libraries(dw4_tick_state_tests PRIVATE dw4_engine)
  add_test(NAME tick_state COMMAND dw4_tick_state_tests "${DW4_TEST_DATA}")
  # The rollback arena probe (DW4_ROLLBACK_PROBE): the ctest runs only its allocator and arena checks; the
  # measurement with the game data is run by hand (tests/rollback_probe.cpp).
  if(DW4_ROLLBACK_PROBE AND WIN32)
    add_executable(dw4_rollback_probe tests/rollback_probe.cpp src/rollback/arena_new.cpp)
    target_link_libraries(dw4_rollback_probe PRIVATE dw4_rollback)
    if(MSVC)
      target_compile_options(dw4_rollback_probe PRIVATE /Z7)
      target_link_options(dw4_rollback_probe PRIVATE /DEBUG /OPT:REF /OPT:ICF)
    endif()
    add_test(NAME rollback_probe COMMAND dw4_rollback_probe --unit)
  endif()
  # The host stores (docs/ROLLBACK_D2.md): the store itself, without game data.
  add_executable(dw4_host_store_tests tests/host_store_tests.cpp)
  target_link_libraries(dw4_host_store_tests PRIVATE dw4_engine)
  add_test(NAME host_store COMMAND dw4_host_store_tests)
  # The documents in it: the engine's loads, a mod's file, a stage again and again, a reading thread (game data).
  add_executable(dw4_document_store_tests tests/document_store_tests.cpp)
  target_link_libraries(dw4_document_store_tests PRIVATE dw4_engine)
  add_test(NAME document_store COMMAND dw4_document_store_tests "${DW4_TEST_DATA}")
  # The sound banks and stream files in it (game data: DW4_TEST_DATA).
  add_executable(dw4_sound_store_tests tests/sound_store_tests.cpp)
  target_link_libraries(dw4_sound_store_tests PRIVATE dw4_engine)
  add_test(NAME sound_store COMMAND dw4_sound_store_tests "${DW4_TEST_DATA}")
  # The rollback contract (docs/ROLLBACK_D1.md). In every build: its rules as far as the sources show them (no
  # static of the engine that takes arena memory, no plain host write into the engine, no engine pointer a host cache
  # follows).
  add_executable(dw4_rollback_contract_tests tests/rollback_contract_tests.cpp)
  target_compile_definitions(dw4_rollback_contract_tests PRIVATE DW4_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(dw4_rollback_contract_tests PRIVATE dw4_core)
  add_test(NAME rollback_contract COMMAND dw4_rollback_contract_tests)
  # The host's keys and marks (address_key.hpp, rollback_counts.hpp) and the caches that use them, without a window.
  add_executable(dw4_rollback_host_tests tests/rollback_host_tests.cpp src/game/interpolation.cpp src/game/map_markers.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_rollback_host_tests PRIVATE src/game)
  target_link_libraries(dw4_rollback_host_tests PRIVATE dw4_engine)
  add_test(NAME rollback_host COMMAND dw4_rollback_host_tests "${DW4_TEST_DATA}")
  add_executable(dw4_rollback_effect_tests tests/rollback_effect_tests.cpp)
  target_link_libraries(dw4_rollback_effect_tests PRIVATE dw4_engine)
  add_test(NAME rollback_effect COMMAND dw4_rollback_effect_tests "${DW4_TEST_DATA}")
  if(DW4_ROLLBACK AND WIN32)
    # With the replaced operator new: the engine's home and the arena's reset, the engine's entries and what crosses
    # them, the detectors and the torture mode (game data: DW4_TEST_DATA).
    foreach(part home entry guard store picture sound frontier)
      add_executable(dw4_rollback_${part}_tests tests/rollback_${part}_tests.cpp src/game/engine_home.cpp src/game/rollback_torture.cpp src/rollback/arena_new.cpp)
      target_include_directories(dw4_rollback_${part}_tests PRIVATE src/game)
      target_link_libraries(dw4_rollback_${part}_tests PRIVATE dw4_rollback)
      if(MSVC)
        target_compile_options(dw4_rollback_${part}_tests PRIVATE /Z7)
        target_link_options(dw4_rollback_${part}_tests PRIVATE /DEBUG /OPT:REF /OPT:ICF)
      endif()
      add_test(NAME rollback_${part} COMMAND dw4_rollback_${part}_tests "${DW4_TEST_DATA}")
    endforeach()
    target_link_libraries(dw4_rollback_frontier_tests PRIVATE dw4_online)
    set_tests_properties(rollback_frontier PROPERTIES SKIP_RETURN_CODE 77)
  endif()
  # The pause menu's loadout (docs/ROUND_PAUSE_LOADOUT_NOTES.md): the Weapon Slot page of the START menu
  # with scripted pads (game data), and the Digi-Lab's page unchanged; the Device Folder's quick equip also
  # reads the committed fan translation (data/lang/de/game.tsv).
  add_executable(dw4_pause_loadout_tests tests/pause_loadout_tests.cpp)
  target_link_libraries(dw4_pause_loadout_tests PRIVATE dw4_engine)
  target_compile_definitions(dw4_pause_loadout_tests PRIVATE DW4_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME pause_loadout COMMAND dw4_pause_loadout_tests "${DW4_TEST_DATA}")
  # The weapon of the open list's row, which the host's 3D preview asks for: every window that shows weapons,
  # step by step against its own text lines, and the same presses with and without the questions (game data).
  # The play rules' contract (release 0.4.0): the byte, its latch, the save states, the aim help's bit in a pad.
  add_executable(dw4_play_rules_tests tests/play_rules_tests.cpp)
  target_link_libraries(dw4_play_rules_tests PRIVATE dw4_engine)
  add_test(NAME play_rules COMMAND dw4_play_rules_tests "${DW4_TEST_DATA}")
  add_executable(dw4_security_hole_tests tests/security_hole_tests.cpp)
  target_link_libraries(dw4_security_hole_tests PRIVATE dw4_engine)
  add_test(NAME security_hole COMMAND dw4_security_hole_tests "${DW4_TEST_DATA}")
  add_executable(dw4_form_gear_tests tests/form_gear_tests.cpp)
  target_link_libraries(dw4_form_gear_tests PRIVATE dw4_engine)
  target_include_directories(dw4_form_gear_tests PRIVATE src/game)
  add_test(NAME form_gear COMMAND dw4_form_gear_tests "${DW4_TEST_DATA}")
  add_executable(dw4_gear_presets_tests tests/gear_presets_tests.cpp src/game/gear_book.cpp)
  target_include_directories(dw4_gear_presets_tests PRIVATE src/game)
  target_link_libraries(dw4_gear_presets_tests PRIVATE dw4_engine)
  add_test(NAME gear_presets COMMAND dw4_gear_presets_tests "${DW4_TEST_DATA}")
  foreach(feature IN ITEMS appearance carry_pose)
    add_executable(dw4_${feature}_tests tests/${feature}_tests.cpp src/game/${feature}.cpp)
    target_include_directories(dw4_${feature}_tests PRIVATE src/game)
    target_link_libraries(dw4_${feature}_tests PRIVATE dw4_engine)
    add_test(NAME ${feature} COMMAND dw4_${feature}_tests "${DW4_TEST_DATA}")
  endforeach()
  add_executable(dw4_directed_attack_tests tests/directed_attack_tests.cpp)
  target_link_libraries(dw4_directed_attack_tests PRIVATE dw4_engine)
  add_test(NAME directed_attack COMMAND dw4_directed_attack_tests "${DW4_TEST_DATA}")
  add_executable(dw4_fight_rules_tests tests/fight_rules_tests.cpp)
  target_link_libraries(dw4_fight_rules_tests PRIVATE dw4_engine)
  target_include_directories(dw4_fight_rules_tests PRIVATE src/game)
  add_test(NAME fight_rules COMMAND dw4_fight_rules_tests "${DW4_TEST_DATA}")
  add_executable(dw4_quick_menus_tests tests/quick_menus_tests.cpp)
  target_link_libraries(dw4_quick_menus_tests PRIVATE dw4_engine)
  add_test(NAME quick_menus COMMAND dw4_quick_menus_tests "${DW4_TEST_DATA}")
  add_executable(dw4_weapon_row_tests tests/weapon_row_tests.cpp)
  target_link_libraries(dw4_weapon_row_tests PRIVATE dw4_engine)
  add_test(NAME weapon_row COMMAND dw4_weapon_row_tests "${DW4_TEST_DATA}")
  # The start weapons' sale and discard (docs/ROUND_WEAPON_NOTES.md): the rule on made-up folders and the
  # Device Folder's Break and Give, the weapon shop's Sell and the bank's deposit with scripted pads (game data).
  add_executable(dw4_weapon_discard_tests tests/weapon_discard_tests.cpp)
  target_link_libraries(dw4_weapon_discard_tests PRIVATE dw4_engine)
  add_test(NAME weapon_discard COMMAND dw4_weapon_discard_tests "${DW4_TEST_DATA}")
  add_executable(dw4_weapon_fusion_tests tests/weapon_fusion_tests.cpp)
  target_include_directories(dw4_weapon_fusion_tests PRIVATE src/game) # (the signature weapons' table, achievements.hpp)
  target_link_libraries(dw4_weapon_fusion_tests PRIVATE dw4_engine)
  add_test(NAME weapon_fusion COMMAND dw4_weapon_fusion_tests "${DW4_TEST_DATA}")
  add_executable(dw4_loot_box_tests tests/loot_box_tests.cpp)
  target_link_libraries(dw4_loot_box_tests PRIVATE dw4_engine)
  add_test(NAME loot_box COMMAND dw4_loot_box_tests "${DW4_TEST_DATA}")
  # The X-Data shop's prices (0.3.0): the numbers alone, a header without an engine.
  add_executable(dw4_boost_price_tests tests/boost_price_tests.cpp)
  target_include_directories(dw4_boost_price_tests PRIVATE include)
  add_test(NAME boost_price COMMAND dw4_boost_price_tests)
  # The X-Data shop's windows with scripted pads (game data): offline, under the online rules, two players on
  # one machine, and the save states of older releases with their old prices.
  add_executable(dw4_xdata_shop_tests tests/xdata_shop_tests.cpp)
  target_link_libraries(dw4_xdata_shop_tests PRIVATE dw4_engine)
  add_test(NAME xdata_shop COMMAND dw4_xdata_shop_tests "${DW4_TEST_DATA}")
  # The online test driver's script language (src/game/online_script.hpp) and the scripts of tests/online_scripts. The
  # scenario scripts themselves live with the online server's tests: with their folder in DW4_ONLINE_SCENARIOS the test
  # loads every one of them too.
  set(DW4_ONLINE_SCENARIOS "" CACHE PATH "Folder of the online test scenarios, loaded by the ctest online_script too (empty: none)")
  add_executable(dw4_online_script_tests tests/online_script_tests.cpp src/game/online_script.cpp src/game/test_path.cpp src/game/campaign.cpp)
  target_include_directories(dw4_online_script_tests PRIVATE src/game)
  target_link_libraries(dw4_online_script_tests PRIVATE dw4_engine)
  target_compile_definitions(dw4_online_script_tests PRIVATE DW4_ONLINE_DEV=1) # (the driver's own copy, with the steps only a development build takes)
  add_test(NAME online_script COMMAND dw4_online_script_tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/online_scripts" ${DW4_ONLINE_SCENARIOS})
  add_executable(dw4_achievements_tests tests/achievements_tests.cpp src/game/achievements.cpp)
  target_include_directories(dw4_achievements_tests PRIVATE src/game)
  target_link_libraries(dw4_achievements_tests PRIVATE dw4_engine)
  add_test(NAME achievements COMMAND dw4_achievements_tests "${CMAKE_CURRENT_SOURCE_DIR}/data/online/achievements.json")
  # What the menus and the notices show of them (hidden and online entries, the totals, many unlocks at once).
  add_executable(dw4_achievement_view_tests tests/achievement_view_tests.cpp src/game/achievement_view.cpp src/game/achievements.cpp)
  target_include_directories(dw4_achievement_view_tests PRIVATE src/game)
  target_link_libraries(dw4_achievement_view_tests PRIVATE dw4_engine)
  add_test(NAME achievement_view COMMAND dw4_achievement_view_tests)
  # The online account's achievements (docs/SEAMLESS.md 11) against a fake request queue.
  add_executable(dw4_online_achievements_tests tests/online_achievements_tests.cpp src/game/online_achievements.cpp src/game/achievement_view.cpp src/game/achievements.cpp
    src/game/lexicon.cpp src/game/lexicon_data.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_online_achievements_tests PRIVATE src/game)
  target_link_libraries(dw4_online_achievements_tests PRIVATE dw4_online)
  add_test(NAME online_achievements COMMAND dw4_online_achievements_tests)
  # The Digimon Lexicon (src/game/lexicon*.cpp): the list against data/online/lexicon.json, the book's rules, the counting,
  # the report to the server against data/online/lexicon_stats.json. --export FILE writes lexicon.json.
  add_executable(dw4_lexicon_tests tests/lexicon_tests.cpp src/game/lexicon.cpp src/game/lexicon_data.cpp src/game/achievements.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_lexicon_tests PRIVATE src/game)
  target_link_libraries(dw4_lexicon_tests PRIVATE dw4_online)
  add_test(NAME lexicon COMMAND dw4_lexicon_tests "${CMAKE_CURRENT_SOURCE_DIR}/data/online/lexicon.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/data/online/lexicon_stats.json")
  # What the menus show of it, and the notice at a first meeting. The introduction cards: with DW4_TEST_DATA all 26 of
  # the disc in English and in German, without it only their characters and the choice of the language.
  add_executable(dw4_lexicon_view_tests tests/lexicon_view_tests.cpp src/game/lexicon_view.cpp src/game/lexicon.cpp src/game/lexicon_data.cpp
    src/game/achievement_view.cpp src/game/achievements.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_lexicon_view_tests PRIVATE src/game)
  target_link_libraries(dw4_lexicon_view_tests PRIVATE dw4_engine)
  add_test(NAME lexicon_view COMMAND dw4_lexicon_view_tests)
  add_executable(dw4_lexicon_texts_tests tests/lexicon_texts_tests.cpp src/game/lexicon_texts.cpp src/game/lexicon_loot.cpp
    src/game/lexicon_data.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_lexicon_texts_tests PRIVATE src/game)
  target_link_libraries(dw4_lexicon_texts_tests PRIVATE dw4_engine)
  add_test(NAME lexicon_texts COMMAND dw4_lexicon_texts_tests "${DW4_TEST_DATA}" "${CMAKE_CURRENT_SOURCE_DIR}/data/lang/de/game.tsv")
  # The results after a boss: what is counted for whom (src/game/run_tracker.cpp).
  add_executable(dw4_run_tracker_tests tests/run_tracker_tests.cpp src/game/run_tracker.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_run_tracker_tests PRIVATE src/game)
  target_link_libraries(dw4_run_tracker_tests PRIVATE dw4_engine)
  add_test(NAME run_tracker COMMAND dw4_run_tracker_tests)
  # Their panel: its rows, its moments, its box (src/game/hud_results.cpp).
  add_executable(dw4_hud_results_tests tests/hud_results_tests.cpp src/game/hud_results.cpp src/game/run_tracker.cpp src/game/hud_panel_items.cpp
    src/game/hud_zones.cpp src/game/stat_art.cpp src/game/game_font.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_hud_results_tests PRIVATE src/game)
  target_link_libraries(dw4_hud_results_tests PRIVATE dw4_engine)
  add_test(NAME hud_results COMMAND dw4_hud_results_tests)
  # The best times on this device: their lines of the profile, which runs set one, the menus' list (src/game/best_times.cpp).
  add_executable(dw4_best_times_tests tests/best_times_tests.cpp src/game/best_times.cpp src/game/achievements.cpp src/game/hud_results.cpp
    src/game/run_tracker.cpp src/game/hud_panel_items.cpp src/game/hud_zones.cpp src/game/stat_art.cpp src/game/game_font.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_best_times_tests PRIVATE src/game)
  target_link_libraries(dw4_best_times_tests PRIVATE dw4_engine)
  add_test(NAME best_times COMMAND dw4_best_times_tests)
  # The same on the real game: what it reads of the engine, its place in the draw list, the same fingerprints with and without it.
  add_executable(dw4_hud_results_scene_tests tests/hud_results_scene_tests.cpp src/game/hud_results.cpp src/game/run_tracker.cpp
    src/game/hud_panel_items.cpp src/game/hud_zones.cpp src/game/stat_art.cpp src/game/game_font.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_hud_results_scene_tests PRIVATE src/game)
  target_link_libraries(dw4_hud_results_scene_tests PRIVATE dw4_engine)
  add_test(NAME hud_results_scene COMMAND dw4_hud_results_scene_tests "${DW4_TEST_DATA}")
  # What they read of the engine and the online session after a step (src/game/run_step.cpp), against the fake hub.
  add_executable(dw4_run_step_tests tests/run_step_tests.cpp src/game/run_step.cpp src/game/run_totals_link.cpp src/game/run_tracker.cpp src/game/overhead_labels.cpp src/game/presence_data.cpp
    src/game/online_achievements.cpp src/game/achievement_view.cpp src/game/achievements.cpp src/game/lexicon.cpp src/game/lexicon_data.cpp)
  target_link_libraries(dw4_run_step_tests PRIVATE dw4_online)
  add_test(NAME run_step COMMAND dw4_run_step_tests)
  # The hits' own port event and the lexicon's look at the picture in a real stage (game data).
  add_executable(dw4_enemy_counts_tests tests/enemy_counts_tests.cpp src/game/lexicon_sight.cpp src/game/lexicon_data.cpp src/game/map_markers.cpp
    src/game/overhead_labels.cpp src/game/presence_data.cpp src/game/run_tracker.cpp)
  target_include_directories(dw4_enemy_counts_tests PRIVATE src/game)
  target_link_libraries(dw4_enemy_counts_tests PRIVATE dw4_engine)
  add_test(NAME enemy_counts COMMAND dw4_enemy_counts_tests "${DW4_TEST_DATA}")
  set_tests_properties(enemy_counts PROPERTIES SKIP_REGULAR_EXPRESSION "enemy_counts: skipped")
  # Every boss once through its own scripts: what the lexicon and the results count of it (game data).
  add_executable(dw4_boss_counts_tests tests/boss_counts_tests.cpp src/game/lexicon.cpp src/game/lexicon_data.cpp src/game/achievements.cpp
    src/game/run_tracker.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_boss_counts_tests PRIVATE src/game)
  target_link_libraries(dw4_boss_counts_tests PRIVATE dw4_engine)
  add_test(NAME boss_counts COMMAND dw4_boss_counts_tests "${DW4_TEST_DATA}")
  set_tests_properties(boss_counts PROPERTIES SKIP_REGULAR_EXPRESSION "boss_counts: skipped")
  # Enemies, with the game data: the last boss's three mechas merge under its saucer, Mummymon climbs out of the
  # ground, and no drop lies behind a barrier that only stops players.
  add_executable(dw4_enemy_repairs_tests tests/enemy_repairs_tests.cpp)
  target_link_libraries(dw4_enemy_repairs_tests PRIVATE dw4_engine)
  add_test(NAME enemy_repairs COMMAND dw4_enemy_repairs_tests "${DW4_TEST_DATA}")
  set_tests_properties(enemy_repairs PROPERTIES SKIP_REGULAR_EXPRESSION "enemy_repairs: skipped")
  # The lexicon's pictures (src/game/lexicon_pictures.cpp, gl_renderer.cpp draw_figure): with the game data and a hidden
  # window all 34 kinds, the cache folder, the turning figure, the renderer's state before and after, a lost context, the
  # time of one picture; once more with an OpenGL ES 3.0 context (Android's). --pictures FOLDER writes them as files.
  # (stb's folder is known only further below.)
  if(DW4_BUILD_APP AND NOT ANDROID)
    add_executable(dw4_lexicon_pictures_tests tests/lexicon_pictures_tests.cpp src/game/lexicon_pictures.cpp src/game/lexicon_data.cpp
      src/game/turning_figure.cpp src/game/gl_renderer.cpp src/game/gl_reset.cpp src/game/graphics_options.cpp src/game/graphics_facts.cpp
      src/game/stream_geometry.cpp src/game/texture_pack.cpp src/game/texture_codec.cpp src/game/texture_stream.cpp src/game/stat_art.cpp
      src/game/stat_icons.cpp src/game/prompt_layout.cpp src/game/button_art.cpp src/game/pad_family.cpp src/game/controls.cpp
      src/game/settings.cpp src/game/presence_data.cpp)
    target_include_directories(dw4_lexicon_pictures_tests PRIVATE src/game $<TARGET_PROPERTY:dw4_game,INCLUDE_DIRECTORIES>)
    target_link_libraries(dw4_lexicon_pictures_tests PRIVATE dw4_engine dw4_core zstd_decoder SDL3::SDL3 OpenGL::GL)
    add_test(NAME lexicon_pictures COMMAND dw4_lexicon_pictures_tests "${DW4_TEST_DATA}")
    add_test(NAME lexicon_pictures_gles COMMAND dw4_lexicon_pictures_tests "${DW4_TEST_DATA}" --gles)
  endif()
  add_executable(dw4_online_achievements_boxes_tests tests/online_achievements_boxes_tests.cpp src/game/online_achievements.cpp src/game/achievement_view.cpp src/game/achievements.cpp
    src/game/lexicon.cpp src/game/lexicon_data.cpp src/game/presence_data.cpp)
  target_include_directories(dw4_online_achievements_boxes_tests PRIVATE src/game)
  target_link_libraries(dw4_online_achievements_boxes_tests PRIVATE dw4_online)
  add_test(NAME online_achievements_boxes COMMAND dw4_online_achievements_boxes_tests)
  # The online client (asset free; the env test reads the sources).
  # (online_story: the story sets and golden vectors of data/online, SEAMLESS.md 8.)
  # (online_transport: what a platform backend gets and the token file formats, docs/ANDROID.md "The online transport".)
  # (online_frontier: the clock of a session with rollback, docs/ROLLBACK_E.md.)
  foreach(suite online_cpu_gate online_env online_wire online_session online_session_box online_input online_api online_story online_lobby online_lobby_boxes online_transport online_frontier online_confirmed_facts online_integrity)
    add_executable(dw4_${suite}_tests tests/${suite}_tests.cpp)
    target_link_libraries(dw4_${suite}_tests PRIVATE dw4_online)
    add_test(NAME ${suite} COMMAND dw4_${suite}_tests)
  endforeach()
  target_compile_definitions(dw4_online_env_tests PRIVATE DW4_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  # (online_wire: the numbers and golden bytes of data/online/wire.json, which the server's tests read too.)
  target_compile_definitions(dw4_online_wire_tests PRIVATE DW4_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  # The files of data/online shared with the server are the manifest's, and the server's checkout has the same manifest
  # (docs/DEVELOPMENT.md "The contract with the server"; the second one is skipped without DW4_SERVER_DIR).
  add_test(NAME contract COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/contract_check.cmake)
  add_test(NAME contract_peer COMMAND ${CMAKE_COMMAND} -DPEER=1 -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/contract_check.cmake)
  set_tests_properties(contract_peer PROPERTIES SKIP_REGULAR_EXPRESSION "contract_peer: skipped")
  # The online chat's client rules (release 0.2.6): the character list against the relay's file, the parser and labels,
  # Tab, the log ring, the system lines' texts.
  # (gesture_name: a gesture in the lobby's presence, there and back, and the receiver's samples of it.)
  add_executable(dw4_gesture_name_tests tests/gesture_name_tests.cpp)
  target_link_libraries(dw4_gesture_name_tests PRIVATE dw4_online)
  add_test(NAME gesture_name COMMAND dw4_gesture_name_tests)
  add_executable(dw4_chat_tests tests/chat_tests.cpp)
  target_link_libraries(dw4_chat_tests PRIVATE dw4_online)
  add_test(NAME chat COMMAND dw4_chat_tests "${CMAKE_CURRENT_SOURCE_DIR}/data/online/chat_charset.txt")
  # The LAN hello over loopback (netplay.cpp, docs/ANDROID.md): one tag on every platform since protocol 51, the update
  # texts in both host directions against the earlier releases' bytes, two games of this build starting a session.
  add_executable(dw4_netplay_tests tests/netplay_tests.cpp src/game/netplay.cpp)
  target_link_libraries(dw4_netplay_tests PRIVATE dw4_online)
  if(WIN32)
    target_link_libraries(dw4_netplay_tests PRIVATE ws2_32 iphlpapi)
  endif()
  add_test(NAME netplay COMMAND dw4_netplay_tests)
  target_compile_definitions(dw4_online_story_tests PRIVATE DW4_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  # The character tables' golden vectors (data/online/record_golden.json, 0.2.6 database lane): the client's save code
  # (save::encode / decode, ItemDevice, kPartnerRows) against the server's mapping of the record into the tables.
  add_executable(dw4_record_golden_tests tests/record_golden_tests.cpp)
  target_link_libraries(dw4_record_golden_tests PRIVATE dw4_online)
  target_include_directories(dw4_record_golden_tests PRIVATE src/engine)
  target_compile_definitions(dw4_record_golden_tests PRIVATE DW4_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  add_test(NAME record_golden COMMAND dw4_record_golden_tests)
  # The up to four online characters' addresses, held to the bodies in data/online/characters.json (the server's too).
  add_executable(dw4_online_characters_tests tests/online_characters_tests.cpp)
  target_link_libraries(dw4_online_characters_tests PRIVATE dw4_online)
  target_compile_definitions(dw4_online_characters_tests PRIVATE DW4_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  add_test(NAME online_characters COMMAND dw4_online_characters_tests)
  # The online character and the cloud backup (asset free, no server).
  add_executable(dw4_online_character_tests tests/online_character_tests.cpp)
  target_link_libraries(dw4_online_character_tests PRIVATE dw4_online)
  add_test(NAME online_character COMMAND dw4_online_character_tests)
  # One of up to four online characters in the same state machine: box, number, place, what an ended one does.
  add_executable(dw4_online_character_boxes_tests tests/online_character_boxes_tests.cpp)
  target_link_libraries(dw4_online_character_boxes_tests PRIVATE dw4_online)
  add_test(NAME online_character_boxes COMMAND dw4_online_character_boxes_tests)
  # The unsent saves of the other boxes before Play.
  add_executable(dw4_online_unsent_tests tests/online_unsent_tests.cpp)
  target_link_libraries(dw4_online_unsent_tests PRIVATE dw4_online)
  add_test(NAME online_unsent COMMAND dw4_online_unsent_tests)
  # F1 > Online's website buttons (0.2.6 W9): the URL builder and an injected opener (never a browser).
  add_executable(dw4_online_website_tests tests/online_website_tests.cpp)
  target_link_libraries(dw4_online_website_tests PRIVATE dw4_online)
  add_test(NAME online_website COMMAND dw4_online_website_tests)
  # Round I1a's Play (docs/SEAMLESS.md 19.5.1): the title driver's decisions, and with the game data the real
  # title and character select driven into the lobby.
  add_executable(dw4_online_title_tests tests/online_title_tests.cpp)
  target_link_libraries(dw4_online_title_tests PRIVATE dw4_online)
  add_test(NAME online_title COMMAND dw4_online_title_tests "${DW4_TEST_DATA}")
  # (The server pins this build carries, for the endpoint check.)
  target_compile_definitions(dw4_online_api_tests PRIVATE "DW4_EXPECTED_PINS=\"${DW4_PINS_JOINED}\"")
  # Tests that check nothing without the game data: CTest names them as skipped, not as passed.
  set_tests_properties(online_event pause_loadout weapon_discard weapon_fusion loot_box xdata_shop comfort_observe hud_results_scene PROPERTIES
    SKIP_REGULAR_EXPRESSION "no game data, skipped|online event tests skipped")
endif()

if(DW4_BUILD_APP)
  # Exact upstream commits and SHA-256 archives (cmake/third_party.cmake, the
  # same list as the Android build). No prebuilt game binaries.
  if(NOT ANDROID) # (Android: libSDL3.so, cmake/android.cmake)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  endif()
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  set(SDL_TESTS OFF CACHE BOOL "" FORCE)
  set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
  include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/third_party.cmake)
  # SDL without libusb (docs/ROUND_SW2WIN_NOTES.md): the port reads the
  # controllers SDL 3.4.16 reaches only through libusb itself, the Switch 2
  # Pro Controller (switch2_pro.cpp: Windows' own HID driver for its input,
  # WinUSB on its interface 1 for the start commands, no driver install) and
  # the GameCube adapter in Wii U mode (gc_adapter.cpp). Set off explicitly,
  # also over a cache of the earlier libusb builds, so SDL takes no libusb
  # found elsewhere on the build machine either.
  set(SDL_HIDAPI_LIBUSB OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(SDL3 imgui_src pl_mpeg_src stb_src zstd_src)
  dw4_check_trimmed_paths(SDL3 imgui_src pl_mpeg_src stb_src zstd_src)
  set(ZSTD_LIB ${zstd_src_SOURCE_DIR}/lib)
  add_library(zstd_decoder STATIC
    ${ZSTD_LIB}/common/debug.c ${ZSTD_LIB}/common/entropy_common.c ${ZSTD_LIB}/common/error_private.c
    ${ZSTD_LIB}/common/fse_decompress.c ${ZSTD_LIB}/common/xxhash.c ${ZSTD_LIB}/common/zstd_common.c
    ${ZSTD_LIB}/decompress/huf_decompress.c ${ZSTD_LIB}/decompress/zstd_ddict.c
    ${ZSTD_LIB}/decompress/zstd_decompress.c ${ZSTD_LIB}/decompress/zstd_decompress_block.c)
  target_include_directories(zstd_decoder PUBLIC ${ZSTD_LIB})
  target_compile_definitions(zstd_decoder PRIVATE ZSTD_DISABLE_ASM)
  # Round J: the checkpoints' compression (docs/SEAMLESS.md 6.13.2), the
  # single-threaded encoder of the same release.
  add_library(zstd_encoder STATIC
    ${ZSTD_LIB}/common/fse_decompress.c ${ZSTD_LIB}/compress/fse_compress.c ${ZSTD_LIB}/compress/hist.c ${ZSTD_LIB}/compress/huf_compress.c
    ${ZSTD_LIB}/compress/zstd_compress.c ${ZSTD_LIB}/compress/zstd_compress_literals.c ${ZSTD_LIB}/compress/zstd_compress_sequences.c
    ${ZSTD_LIB}/compress/zstd_compress_superblock.c ${ZSTD_LIB}/compress/zstd_double_fast.c ${ZSTD_LIB}/compress/zstd_fast.c
    ${ZSTD_LIB}/compress/zstd_lazy.c ${ZSTD_LIB}/compress/zstd_ldm.c ${ZSTD_LIB}/compress/zstd_opt.c)
  target_include_directories(zstd_encoder PUBLIC ${ZSTD_LIB})
  target_compile_definitions(zstd_encoder PRIVATE ZSTD_DISABLE_ASM)
  target_link_libraries(zstd_encoder PUBLIC zstd_decoder)
  if(NOT ANDROID) # (Android: OpenGL::GL is GLESv3 and EGL, cmake/android.cmake)
  find_package(OpenGL REQUIRED)
  endif()
  add_library(imgui STATIC
    ${imgui_src_SOURCE_DIR}/imgui.cpp
    ${imgui_src_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_src_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_src_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_src_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    ${imgui_src_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
  target_include_directories(imgui PUBLIC ${imgui_src_SOURCE_DIR} ${imgui_src_SOURCE_DIR}/backends)
  target_link_libraries(imgui PUBLIC SDL3::SDL3 OpenGL::GL)
  add_executable(dw4_game src/game/game_main.cpp src/game/gl_renderer.cpp src/game/gl_reset.cpp src/game/pad_family.cpp src/game/pad_host.cpp src/game/prompt_layout.cpp src/game/button_art.cpp src/game/button_prompts.cpp src/game/gc_adapter.cpp src/game/pad_usb.cpp src/game/switch2_pro.cpp src/game/movie_decoder.cpp src/game/settings.cpp src/game/graphics_options.cpp src/game/graphics_facts.cpp src/game/stream_geometry.cpp src/game/controls.cpp src/game/interpolation.cpp src/game/texture_pack.cpp src/game/texture_codec.cpp src/game/texture_stream.cpp src/game/language.cpp src/game/pal_import_job.cpp src/game/rvz.cpp src/game/netplay.cpp src/game/save_store.cpp src/game/mods.cpp src/game/test_path.cpp src/game/campaign.cpp src/game/online_script.cpp
    src/game/discord_ipc.cpp src/game/discord_presence.cpp src/game/presence_data.cpp src/game/presence_art.cpp src/game/web_export.cpp src/game/web_stat_check.cpp
    src/game/vr_social.cpp src/game/overhead_labels.cpp src/game/overhead_labels_draw.cpp src/game/ghost_figures.cpp src/game/vr_rig.cpp src/game/achievements.cpp src/game/achievement_view.cpp
    src/game/randomizer_save.cpp src/game/randomizer_table.cpp src/game/dev_present.cpp src/game/online_run.cpp src/game/online_ui.cpp src/game/online_ui_script.cpp src/game/title_entry.cpp
    src/game/online_achievements.cpp src/game/host_view.cpp src/game/hud_display.cpp src/game/online_prompt_ui.cpp src/game/lan_page.cpp
    src/game/game_font.cpp src/game/hud_next_level.cpp src/game/weapon_preview.cpp src/game/turning_figure.cpp src/game/chat_overlay.cpp src/game/idle_tracker.cpp
    src/game/map_markers.cpp src/game/map_floor.cpp src/game/global_map.cpp src/game/game_updates.cpp)
  target_sources(dw4_game PRIVATE src/game/extra_form_view.cpp src/game/form_portrait.cpp src/game/form_file.cpp src/game/crown_icons.cpp)
  target_sources(dw4_game PRIVATE src/game/touch_controls.cpp src/game/touch_controls_draw.cpp)
  target_sources(dw4_game PRIVATE src/game/gear_book.cpp src/game/gear_page.cpp
                 src/game/appearance.cpp src/game/appearance_page.cpp
                 src/game/carry_pose.cpp src/game/carry_pose_page.cpp)
  include(cmake/kuzuhamon.cmake)
  if(DW4_STEAMVR)
    if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
      message(FATAL_ERROR "SteamVR requires a 64-bit Windows build")
    endif()
    set(DW4_OPENVR_SDK "${CMAKE_CURRENT_SOURCE_DIR}/build/openvr" CACHE PATH "Valve OpenVR SDK checkout")
    foreach(part headers/openvr.h lib/win64/openvr_api.lib bin/win64/openvr_api.dll LICENSE)
      if(NOT EXISTS "${DW4_OPENVR_SDK}/${part}")
        message(FATAL_ERROR "OpenVR SDK missing ${part}. Set DW4_OPENVR_SDK to the Valve OpenVR SDK folder.")
      endif()
    endforeach()
    target_compile_definitions(dw4_game PRIVATE DW4_STEAMVR=1)
    target_sources(dw4_game PRIVATE src/game/steamvr.cpp src/game/vr_scene.cpp src/game/vr_device.cpp src/game/vr_targets.cpp src/game/vr_avatar.cpp src/game/vr_labels.cpp)
    set(vr_bindings scripts/steamvr/input/actions.json scripts/steamvr/input/bindings_oculus_touch.json)
    if(BUILD_TESTING)
      foreach(part camera swing avatar social)
        add_executable(dw4_vr_${part}_tests tests/vr_${part}_tests.cpp)
        target_include_directories(dw4_vr_${part}_tests PRIVATE src/game)
        target_link_libraries(dw4_vr_${part}_tests PRIVATE dw4_engine)
        add_test(NAME vr_${part} COMMAND dw4_vr_${part}_tests)
      endforeach()
    endif()
    target_include_directories(dw4_game SYSTEM PRIVATE "${DW4_OPENVR_SDK}/headers")
    target_link_libraries(dw4_game PRIVATE "${DW4_OPENVR_SDK}/lib/win64/openvr_api.lib")
    if(MSVC)
      # The base game and synthetic previews must start without the optional DLL.
      target_link_options(dw4_game PRIVATE /DELAYLOAD:openvr_api.dll)
      target_link_libraries(dw4_game PRIVATE delayimp)
    elseif(DW4_VR_ADDON)
      message(FATAL_ERROR "Bundling SteamVR requires MSVC delay loading")
    endif()
    # Older Windows updaters require the exact original ZIP layout.
    if(DW4_VR_ADDON)
      set(vr_dll "${DW4_OPENVR_SDK}/bin/win64/openvr_api.dll")
      file(SHA256 "${vr_dll}" vr_dll_hash)
      if(NOT vr_dll_hash STREQUAL "5d2ab20db40a68d5042ae52b1caaeabe55e9df09ffe9445ae07e1a3969ef7135")
        message(FATAL_ERROR "Bundled SteamVR requires Valve's unmodified OpenVR v2.18.4 win64 DLL")
      endif()
      set(vr_inputs "${vr_dll}")
      set(vr_identity "${DW4_PC_COMMIT}:${vr_dll_hash}")
      foreach(binding IN LISTS vr_bindings)
        list(APPEND vr_inputs "${CMAKE_CURRENT_SOURCE_DIR}/${binding}")
        file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/${binding}" binding_hash)
        string(APPEND vr_identity ":${binding_hash}")
      endforeach()
      string(SHA256 vr_cache "${vr_identity}")
      string(SUBSTRING "${vr_cache}" 0 24 vr_cache)
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${vr_inputs})
      set(vr_rc "${CMAKE_CURRENT_BINARY_DIR}/steamvr.rc")
      configure_file(src/game/res/steamvr.rc.in "${vr_rc}" @ONLY)
      set_source_files_properties("${vr_rc}" PROPERTIES OBJECT_DEPENDS "${vr_inputs}")
      target_sources(dw4_game PRIVATE "${vr_rc}")
      target_compile_definitions(dw4_game PRIVATE DW4_VR_ADDON=1 DW4_VR_CACHE_ID="${DW4_PC_RELEASE}-${vr_cache}")
      target_link_libraries(dw4_game PRIVATE shell32 ole32 uuid)
    else()
      foreach(binding IN LISTS vr_bindings)
        configure_file("${binding}" "${CMAKE_CURRENT_BINARY_DIR}/${binding}" COPYONLY)
      endforeach()
      install(FILES "${DW4_OPENVR_SDK}/bin/win64/openvr_api.dll" DESTINATION .)
      install(FILES "${DW4_OPENVR_SDK}/LICENSE" DESTINATION licenses RENAME OpenVR.txt)
      install(FILES docs/STEAMVR.md DESTINATION docs)
      install(FILES ${vr_bindings} DESTINATION input)
      install(FILES scripts/steamvr/Start-VR.cmd scripts/steamvr/VR-Quicktest.cmd DESTINATION .)
      add_custom_command(TARGET dw4_game POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_BINARY_DIR}/scripts/steamvr/input" "$<TARGET_FILE_DIR:dw4_game>/input"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${DW4_OPENVR_SDK}/bin/win64/openvr_api.dll" "$<TARGET_FILE_DIR:dw4_game>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${DW4_OPENVR_SDK}/LICENSE" "$<TARGET_FILE_DIR:dw4_game>/OpenVR-LICENSE.txt")
    endif()
  endif()
  target_compile_definitions(dw4_game PRIVATE DW4_RELEASE_VERSION="${DW4_PC_RELEASE}")
  if(WIN32)
    target_sources(dw4_game PRIVATE src/game/windows_update.cpp)
    if(BUILD_TESTING)
      add_executable(dw4_windows_update_tests tests/windows_update_tests.cpp)
      target_include_directories(dw4_windows_update_tests PRIVATE ${stb_src_SOURCE_DIR})
      target_link_libraries(dw4_windows_update_tests PRIVATE dw4_online)
      add_test(NAME windows_update COMMAND dw4_windows_update_tests)
    endif()
  endif()
  target_include_directories(dw4_game PRIVATE ${pl_mpeg_src_SOURCE_DIR} ${stb_src_SOURCE_DIR})
  target_compile_definitions(dw4_game PRIVATE DW4_PC_VERSION="${PROJECT_VERSION}")
  # The commit a release is built from (scripts/release.ps1 passes the full
  # hash to the Windows build, Gradle and the det builds alike, docs/RELEASE.md);
  # the game prints it at start. Empty in every other build.
  set(DW4_PC_COMMIT "" CACHE STRING "The git commit a release build is made from (40 hex digits; empty: not a release build)")
  if(NOT DW4_PC_COMMIT STREQUAL "")
    if(NOT DW4_PC_COMMIT MATCHES "^[0-9a-f]+$")
      message(FATAL_ERROR "DW4_PC_COMMIT '${DW4_PC_COMMIT}' is not a full git commit hash (40 lower-case hex digits)")
    endif()
    string(LENGTH "${DW4_PC_COMMIT}" dw4_commit_length)
    if(NOT dw4_commit_length EQUAL 40)
      message(FATAL_ERROR "DW4_PC_COMMIT '${DW4_PC_COMMIT}' is not a full git commit hash (40 lower-case hex digits)")
    endif()
    target_compile_definitions(dw4_game PRIVATE DW4_PC_COMMIT="${DW4_PC_COMMIT}")
  endif()
  target_link_libraries(dw4_game PRIVATE dw4_engine dw4_online imgui zstd_decoder zstd_encoder SDL3::SDL3 OpenGL::GL)
  # Where the engine lives and the torture mode (docs/ROLLBACK_D1.md); without DW4_ROLLBACK both are empty and the
  # program keeps the CRT's operator new. (Android: cmake/android.cmake adds the arena.)
  target_sources(dw4_game PRIVATE src/game/engine_home.cpp src/game/rollback_torture.cpp src/game/rollback_picture.cpp)
  if(DW4_ROLLBACK AND WIN32)
    target_sources(dw4_game PRIVATE src/rollback/arena_new.cpp)
    target_link_libraries(dw4_game PRIVATE dw4_rollback)
    if(MSVC AND DW4_ONLINE_DEV)
      # Keep full symbols for the test client's detectors out of the player package.
      target_compile_options(dw4_game PRIVATE /Z7)
      target_compile_options(dw4_online PRIVATE /Z7)
      target_link_options(dw4_game PRIVATE /DEBUG /OPT:REF /OPT:ICF)
    endif()
  endif()
  # The language packs next to the program (docs/L10N.md): data/lang (with
  # the shipped fan translation's game.tsv) and a translator's local/lang
  # game.tsv over it (the full form: never installed, never committed).
  # (Android has no program folder: the APK carries data/lang as assets,
  # android/app/build.gradle.)
  if(NOT ANDROID)
  add_custom_command(TARGET dw4_game POST_BUILD
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR} -DTARGET=$<TARGET_FILE_DIR:dw4_game> -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_lang.cmake
    VERBATIM)
  endif()
  # F1 Saves > Cloud backup (the online character's lane, docs/SEAMLESS.md 9).
  target_sources(dw4_game PRIVATE src/game/cloud_backup_panel.cpp src/game/secret_clipboard.cpp)
  # The release game is a Windows program: a double click opens no console
  # window; its lines go to the starter's pipe or console, else to
  # saves/game.log (src/game/program_output.hpp). Development builds
  # (DW4_ONLINE_DEV) keep the console unless DW4_GAME_CONSOLE says otherwise.
  option(DW4_GAME_CONSOLE "dw4_game as a console program (a console window opens with it)" ${DW4_ONLINE_DEV})
  target_sources(dw4_game PRIVATE src/game/program_output.cpp)
  # The crash report (src/game/crash_report.hpp): a minidump and a crash.log
  # entry on Windows, a signal report on Android, the next start's notice.
  target_sources(dw4_game PRIVATE src/game/crash_report.cpp)
  # F1 > Saves > Import a GameCube save in the console menu (Android's picker:
  # a content:// URI read through SDL, src/game/save_import_page.hpp).
  target_sources(dw4_game PRIVATE src/game/save_import_page.cpp)
  if(WIN32 AND NOT DW4_GAME_CONSOLE)
    set_target_properties(dw4_game PROPERTIES WIN32_EXECUTABLE ON)
    target_compile_definitions(dw4_game PRIVATE DW4_GAME_WINDOWED=1)
    if(MSVC)
      # (main() stays the entry point of the Windows program.)
      target_link_options(dw4_game PRIVATE /ENTRY:mainCRTStartup)
    endif()
  endif()
  # The second screen's panels (docs/ANDROID.md phase E): the PC's overlay,
  # Android's lower screen (cmake/android.cmake adds its own frame).
  target_sources(dw4_game PRIVATE src/game/screen2.cpp)
  # The F1 menu's one apply layer and option tables (docs/CONSOLE_MENU.md).
  target_sources(dw4_game PRIVATE src/game/menu_choices.cpp src/game/menu_ops.cpp)
  # The gestures: the players' poses, the wheel, the pages (the table: dw4_online).
  target_sources(dw4_game PRIVATE src/game/gestures.cpp src/game/gesture_pose.cpp src/game/gesture_wheel.cpp src/game/gesture_wheel_draw.cpp
    src/game/gesture_ui.cpp src/game/gesture_page.cpp)
  # Android's console F1 menu (docs/CONSOLE_MENU.md; on the PC only in test runs).
  target_sources(dw4_game PRIVATE src/game/console_nav.cpp src/game/console_menu.cpp src/game/console_pages.cpp src/game/console_glyphs.cpp)
  # The menu script and its virtual pad (test runs: PC, emulator, AYN Thor).
  target_sources(dw4_game PRIVATE src/game/menu_script.cpp src/game/menu_script_parse.cpp)
  # The comfort update (0.3.2): the HUD's own parts, the pictures in the
  # game's lines, the arrows to team mates, the travel window's players.
  target_sources(dw4_game PRIVATE src/game/hud_zones.cpp src/game/stat_art.cpp src/game/hud_panel_items.cpp
    src/game/hud_charge_bar.cpp src/game/hud_weapon_window.cpp src/game/stat_icons.cpp src/game/item_needs.cpp
    src/game/team_arrows.cpp src/game/team_arrows_draw.cpp src/game/travel_players.cpp src/game/timed_hud.cpp)
  # The comfort of 0.4.0: values in lists and at icons, the controllers' own
  # buttons in the game's windows.
  target_sources(dw4_game PRIVATE src/game/hud_item_values.cpp src/game/hud_status_time.cpp src/game/hud_technique.cpp src/game/window_pads.cpp)
  # The Digimon Lexicon and the results after a boss (0.3.2): the list, the
  # counting, the kinds' pictures and texts, the panel, both menus' pages.
  target_sources(dw4_game PRIVATE src/game/lexicon_data.cpp src/game/lexicon.cpp src/game/lexicon_sight.cpp
    src/game/lexicon_pictures.cpp src/game/lexicon_view.cpp src/game/lexicon_texts.cpp src/game/lexicon_loot.cpp src/game/f1_lexicon.cpp src/game/console_lexicon.cpp
    src/game/run_tracker.cpp src/game/run_step.cpp src/game/run_totals_link.cpp src/game/hud_results.cpp src/game/f1_results.cpp src/game/console_results.cpp
    src/game/best_times.cpp)
  if(WIN32)
    # (setupapi, winusb: the GameCube adapter in Wii U mode, gc_adapter.cpp;
    # with hid, cfgmgr32 also the Switch 2 Pro Controller, switch2_pro.cpp;
    # iphlpapi: the LAN page's addresses, netplay.cpp local_addresses;
    # dbghelp: the crash report's minidump, crash_report.cpp)
    target_link_libraries(dw4_game PRIVATE ws2_32 iphlpapi setupapi winusb hid cfgmgr32 dbghelp)
  endif()
  if(WIN32)
    # The program's icon (src/game/res/dw4_pc.rc; tools/icon/make_icon.py draws it).
    target_sources(dw4_game PRIVATE src/game/res/dw4_pc.rc)
  endif()
  # Texture pack authoring (docs/TEXTURES.md): dw4_texpack export writes every
  # texture of the game data once under the renderer's pack hash, which it
  # takes from the renderer's own code (src/game/texture_pack.cpp). A
  # development tool, not part of the release.
  add_executable(dw4_texpack tools/dw4_texpack/main.cpp tools/dw4_texpack/texpack_export.cpp src/game/texture_pack.cpp src/game/texture_codec.cpp)
  target_include_directories(dw4_texpack PRIVATE ${stb_src_SOURCE_DIR})
  target_link_libraries(dw4_texpack PRIVATE dw4_engine)
  # Round I1a's ghost figure measurement (docs/SEAMLESS.md 19.13): a test
  # build's DW4_PROBE_GHOSTS* switches (ghost_figures.hpp, game_main.cpp).
  # Never in a player build.
  option(DW4_GHOST_PROBE "Ghost figure measurement switches (test builds only)" OFF)
  if(DW4_GHOST_PROBE)
    target_compile_definitions(dw4_game PRIVATE DW4_GHOST_PROBE=1)
  endif()
  if(BUILD_TESTING)
    # --export-web (WEB_PROFILE stage 3): the game exe's export of the website's pictures and tables on the
    # extracted disc (DW4_TEST_DATA; skipped without), checked by a CMake script; nothing leaves the build tree.
    add_test(NAME web_export COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:dw4_game> "-DDATA=${DW4_TEST_DATA}"
      -DWORK=${CMAKE_CURRENT_BINARY_DIR}/web_export_test -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/web_export_check.cmake)
    set_tests_properties(web_export PROPERTIES SKIP_REGULAR_EXPRESSION "web_export: skipped" ENVIRONMENT "DW4_NO_ERROR_BOX=1")
    # A build without DW4_ONLINE_DEV takes no scripted pad into an online game (the options of the game exe, no data).
    add_test(NAME scripted_pads COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:dw4_game> -DDEV=${DW4_ONLINE_DEV}
      -DWORK=${CMAKE_CURRENT_BINARY_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/scripted_pads_check.cmake)
    set_tests_properties(scripted_pads PROPERTIES ENVIRONMENT "DW4_NO_ERROR_BOX=1")
    # Keyboard / controller bindings -> GameCube pad input, settings.ini migration (SDL, no device or window).
    add_executable(dw4_controls_tests tests/controls_tests.cpp src/game/controls.cpp src/game/touch_controls.cpp src/game/settings.cpp src/game/graphics_options.cpp)
    target_link_libraries(dw4_controls_tests PRIVATE dw4_core SDL3::SDL3)
    add_test(NAME controls COMMAND dw4_controls_tests)
    add_executable(dw4_comfort_hud_tests tests/comfort_hud_tests.cpp src/game/hud_item_values.cpp
      src/game/hud_status_time.cpp src/game/hud_technique.cpp src/game/window_pads.cpp
      src/game/game_font.cpp src/game/hud_panel_items.cpp src/game/stat_art.cpp src/game/item_needs.cpp
      src/game/controls.cpp src/game/settings.cpp src/game/graphics_options.cpp)
    target_include_directories(dw4_comfort_hud_tests PRIVATE src/game src/engine)
    target_link_libraries(dw4_comfort_hud_tests PRIVATE dw4_engine SDL3::SDL3)
    add_test(NAME comfort_hud COMMAND dw4_comfort_hud_tests "${DW4_TEST_DATA}")
    # The AFK mark's clock (idle_tracker.hpp): what counts as input, from made-up SDL events and controller
    # states (no device, no window), its dead zone against gamepad_input's.
    add_executable(dw4_idle_tracker_tests tests/idle_tracker_tests.cpp src/game/idle_tracker.cpp src/game/controls.cpp
      src/game/settings.cpp src/game/graphics_options.cpp)
    target_link_libraries(dw4_idle_tracker_tests PRIVATE dw4_core SDL3::SDL3)
    add_test(NAME idle_tracker COMMAND dw4_idle_tracker_tests)
    # The PAL import's host side (pal_import_job.cpp, docs/L10N_PS2.md 8): a UTF-8 path with an umlaut opens
    # through SDL, a folder is named, the outcome's sentence (no disc needed).
    add_executable(dw4_pal_import_job_tests tests/pal_import_job_tests.cpp src/game/pal_import_job.cpp)
    target_include_directories(dw4_pal_import_job_tests PRIVATE src/game)
    target_link_libraries(dw4_pal_import_job_tests PRIVATE dw4_engine SDL3::SDL3)
    add_test(NAME pal_import_job COMMAND dw4_pal_import_job_tests)
    # The F1 menu's apply layer: every op against the direct assignment the
    # PC's menu made (settings.ini bytes, side effects), the option tables,
    # the choice and stepper arithmetic (docs/CONSOLE_MENU.md).
    add_executable(dw4_menu_ops_tests tests/menu_ops_tests.cpp src/game/menu_ops.cpp src/game/menu_choices.cpp src/game/settings.cpp
      src/game/graphics_options.cpp src/game/controls.cpp src/game/pad_family.cpp src/game/overhead_labels.cpp src/game/presence_data.cpp
      src/game/gesture_ui.cpp src/game/gesture_table.cpp)
    target_include_directories(dw4_menu_ops_tests PRIVATE src/game)
    target_link_libraries(dw4_menu_ops_tests PRIVATE dw4_engine dw4_core SDL3::SDL3)
    add_test(NAME menu_ops COMMAND dw4_menu_ops_tests)
    # The comfort update's shared pieces (0.3.2): the overlays' boxes, our own
    # pictures, the HUD's one insert list, the travel's host rules.
    add_executable(dw4_comfort_shared_tests tests/comfort_shared_tests.cpp src/game/hud_zones.cpp src/game/stat_art.cpp
      src/game/hud_panel_items.cpp)
    target_include_directories(dw4_comfort_shared_tests PRIVATE src/game)
    target_link_libraries(dw4_comfort_shared_tests PRIVATE dw4_engine SDL3::SDL3)
    add_test(NAME comfort_shared COMMAND dw4_comfort_shared_tests)
    foreach(mode ultimate timed_run weekly_seed battle_variant ride_skip)
      add_executable(dw4_${mode}_tests tests/${mode}_tests.cpp)
      target_link_libraries(dw4_${mode}_tests PRIVATE dw4_engine)
      add_test(NAME ${mode} COMMAND dw4_${mode}_tests "${DW4_TEST_DATA}")
    endforeach()
    set_tests_properties(weekly_seed ride_skip PROPERTIES SKIP_RETURN_CODE 77)
    # The lobby fast travel (0.3.2): its numbers; with DW4_TEST_DATA every
    # place in every story state, the arrivals, the button and the window by
    # pad, save states and couch co-op (one test per section: "places" and
    # "arrive" load many stages).
    add_executable(dw4_lobby_travel_tests tests/lobby_travel_tests.cpp src/game/test_path.cpp src/game/overhead_labels.cpp
      src/game/presence_data.cpp)
    target_include_directories(dw4_lobby_travel_tests PRIVATE src/game)
    target_link_libraries(dw4_lobby_travel_tests PRIVATE dw4_engine SDL3::SDL3)
    foreach(section rules places arrive keeper buttons window signs ways quick states couch)
      add_test(NAME lobby_travel_${section} COMMAND dw4_lobby_travel_tests "${DW4_TEST_DATA}" ${section})
    endforeach()
    # The LAN page of both F1 menus (lan_page.hpp): the address and port rules,
    # the locks, the question before a running game ends, the requests, each
    # phase's lines and the trace lines test runs wait for.
    add_executable(dw4_lan_page_tests tests/lan_page_tests.cpp src/game/lan_page.cpp)
    target_include_directories(dw4_lan_page_tests PRIVATE src/game)
    target_link_libraries(dw4_lan_page_tests PRIVATE dw4_core SDL3::SDL3)
    add_test(NAME lan_page COMMAND dw4_lan_page_tests)
    # The console F1 menu's navigation model (focus, pages, buttons, touch).
    add_executable(dw4_console_nav_tests tests/console_nav_tests.cpp src/game/console_nav.cpp)
    add_test(NAME console_nav COMMAND dw4_console_nav_tests)
    # The console menu's button pictures (every family, both menu_buttons
    # modes, both platforms), the Back / Select rule, the menu script's parser.
    add_executable(dw4_console_glyph_tests tests/console_glyph_tests.cpp src/game/console_glyphs.cpp src/game/menu_script_parse.cpp
      src/game/pad_family.cpp src/game/button_art.cpp src/game/prompt_layout.cpp src/game/controls.cpp src/game/settings.cpp
      src/game/graphics_options.cpp src/game/gc_adapter.cpp)
    target_link_libraries(dw4_console_glyph_tests PRIVATE dw4_engine dw4_core imgui SDL3::SDL3 OpenGL::GL)
    if(WIN32)
      target_link_libraries(dw4_console_glyph_tests PRIVATE setupapi winusb)
    endif()
    add_test(NAME console_glyphs COMMAND dw4_console_glyph_tests)
    # Whether a picture of the lower screen is a new one (Android draws and swaps it only then).
    add_executable(dw4_draw_digest_tests tests/draw_digest_tests.cpp src/game/draw_digest.cpp)
    target_include_directories(dw4_draw_digest_tests PRIVATE src/game)
    target_link_libraries(dw4_draw_digest_tests PRIVATE imgui)
    add_test(NAME draw_digest COMMAND dw4_draw_digest_tests)
    # The chat in the F1 menu and in the panels over the game through ImGui: every way to open and leave its
    # Write field and its on-screen keyboard, and who has the keys and the mouse afterwards (no window, no server).
    add_executable(dw4_chat_window_tests tests/chat_window_tests.cpp src/game/online_ui.cpp src/game/chat_overlay.cpp src/game/screen2.cpp
      src/game/menu_ops.cpp src/game/menu_choices.cpp src/game/settings.cpp src/game/graphics_options.cpp src/game/controls.cpp
      src/game/pad_family.cpp src/game/overhead_labels.cpp src/game/presence_data.cpp src/game/hud_zones.cpp src/game/lan_page.cpp)
    target_include_directories(dw4_chat_window_tests PRIVATE src/game)
    target_link_libraries(dw4_chat_window_tests PRIVATE dw4_engine dw4_online imgui SDL3::SDL3)
    add_test(NAME chat_window COMMAND dw4_chat_window_tests)
    # Controller families: classification, binding spaces, prompt pictures,
    # the prompts in the game's text lines (laid out by the engine's
    # layout_text), settings migration (no device), and detection through
    # SDL's virtual joysticks with every real backend off, through the
    # host's own pad code (docs/ROUND_PADS_NOTES.md).
    add_executable(dw4_pad_family_tests tests/pad_family_tests.cpp src/game/pad_family.cpp src/game/button_art.cpp src/game/prompt_layout.cpp
      src/game/controls.cpp src/game/settings.cpp src/game/graphics_options.cpp src/game/gc_adapter.cpp)
    target_link_libraries(dw4_pad_family_tests PRIVATE dw4_engine dw4_core SDL3::SDL3)
    if(WIN32)
      target_link_libraries(dw4_pad_family_tests PRIVATE setupapi winusb)
    endif()
    add_test(NAME pad_family COMMAND dw4_pad_family_tests)
    add_executable(dw4_pad_detect_tests tests/pad_detect_tests.cpp src/game/pad_family.cpp src/game/pad_host.cpp src/game/controls.cpp
      src/game/settings.cpp src/game/graphics_options.cpp src/game/gc_adapter.cpp)
    target_link_libraries(dw4_pad_detect_tests PRIVATE dw4_core SDL3::SDL3)
    if(WIN32)
      target_link_libraries(dw4_pad_detect_tests PRIVATE setupapi winusb)
    endif()
    add_test(NAME pad_detect COMMAND dw4_pad_detect_tests)
    # Who opens which USB controller (SDL's own device filter with the game's
    # hints: no libusb, the GameCube adapter and the Switch 2 Pro Controller
    # are the port's own readers'), the Switch 2 Pro Controller's notices and
    # the controller log's lines (docs/ROUND_SW2WIN_NOTES.md).
    add_executable(dw4_pad_usb_tests tests/pad_usb_tests.cpp src/game/pad_usb.cpp src/game/pad_family.cpp src/game/pad_host.cpp
      src/game/controls.cpp src/game/settings.cpp src/game/graphics_options.cpp src/game/gc_adapter.cpp src/game/switch2_pro.cpp)
    target_link_libraries(dw4_pad_usb_tests PRIVATE dw4_core SDL3::SDL3)
    if(WIN32)
      target_link_libraries(dw4_pad_usb_tests PRIVATE setupapi winusb hid cfgmgr32)
    endif()
    add_test(NAME pad_usb COMMAND dw4_pad_usb_tests)
    # The Switch 2 Pro Controller reader (docs/ROUND_SW2WIN_NOTES.md): its
    # start commands, replies, calibration and input reports from the
    # documented format, its state machine on a fake transport (open, start,
    # read, unplug, replug, the window in the background), and its SDL
    # virtual pad through the host's own pad code (no device, no window).
    add_executable(dw4_switch2_tests tests/switch2_tests.cpp src/game/switch2_pro.cpp src/game/gc_adapter.cpp src/game/pad_family.cpp src/game/pad_host.cpp
      src/game/controls.cpp src/game/settings.cpp src/game/graphics_options.cpp)
    target_link_libraries(dw4_switch2_tests PRIVATE dw4_core SDL3::SDL3)
    if(WIN32)
      target_link_libraries(dw4_switch2_tests PRIVATE setupapi winusb hid cfgmgr32)
    endif()
    add_test(NAME switch2 COMMAND dw4_switch2_tests)
    # The texture export's pack hashes are the renderer's: synthetic C8 and
    # CMPR images, the exported names read back as replacements; with
    # DW4_TEST_DATA the original documents through the engine's bindings and
    # the hashes the renderer dumped on the dng101b1 route.
    add_executable(dw4_form_view_tests tests/form_view_tests.cpp src/game/extra_form_view.cpp src/game/form_portrait.cpp src/game/form_file.cpp
      src/game/ghost_figures.cpp src/game/carry_pose.cpp src/game/vr_rig.cpp src/game/gesture_pose.cpp src/game/gesture_table.cpp src/game/overhead_labels.cpp src/game/presence_data.cpp)
    target_include_directories(dw4_form_view_tests PRIVATE ${stb_src_SOURCE_DIR})
    target_link_libraries(dw4_form_view_tests PRIVATE dw4_engine dw4_online dw4_form_data)
    add_test(NAME form_view COMMAND dw4_form_view_tests "${DW4_TEST_DATA}")
    add_executable(dw4_texpack_tests tests/texpack_tests.cpp tools/dw4_texpack/texpack_export.cpp src/game/texture_pack.cpp src/game/texture_codec.cpp)
    target_include_directories(dw4_texpack_tests PRIVATE ${stb_src_SOURCE_DIR})
    target_link_libraries(dw4_texpack_tests PRIVATE dw4_engine)
    add_test(NAME texpack COMMAND dw4_texpack_tests "${DW4_TEST_DATA}")
    # Texture pack format 2 and the Graphics options (docs/TEXTURES.md): the
    # manifest (valid, malformed, newer, unsafe paths), DDS headers, the BC7
    # decoder against DirectXTex's decode of every mode and partition, BC1 /
    # BC3, mip chains, the file choice per quality, the loader, the
    # streaming thread (scan, read-ahead, requests, reconfiguration), the
    # memory budget's evictions, the options' settings.ini round trip and the
    # log's graphics line.
    add_executable(dw4_graphics_tests tests/graphics_tests.cpp src/game/texture_stream.cpp src/game/texture_pack.cpp src/game/texture_codec.cpp
      src/game/settings.cpp src/game/graphics_options.cpp src/game/graphics_facts.cpp src/game/stream_geometry.cpp src/game/controls.cpp)
    target_include_directories(dw4_graphics_tests PRIVATE ${stb_src_SOURCE_DIR})
    target_link_libraries(dw4_graphics_tests PRIVATE dw4_engine dw4_core SDL3::SDL3)
    foreach(part manifest dds codec mips choice loader budget options facts pack)
      add_test(NAME graphics_${part} COMMAND dw4_graphics_tests ${part})
    endforeach()
    add_test(NAME graphics_stream COMMAND dw4_graphics_tests stream "${DW4_TEST_DATA}")
    # The guard of a graphics driver's reset (src/game/gl_reset.hpp) with a
    # made-up driver and clock.
    add_executable(dw4_gl_reset_tests tests/gl_reset_tests.cpp src/game/gl_reset.cpp)
    add_test(NAME gl_reset COMMAND dw4_gl_reset_tests)
    # The run's save store: store choice, migration, imports, online session card.
    add_executable(dw4_save_store_tests tests/save_store_tests.cpp src/game/save_store.cpp src/game/settings.cpp src/game/graphics_options.cpp src/game/controls.cpp)
    target_link_libraries(dw4_save_store_tests PRIVATE dw4_core SDL3::SDL3)
    add_test(NAME save_store COMMAND dw4_save_store_tests)
    # The GC save import read through SDL (a stream, a file, a GCI folder, the
    # page's box choice; src/game/save_import_page.hpp). --write-sample FILE
    # writes its synthetic save for the menu check.
    add_executable(dw4_save_import_page_tests tests/save_import_page_tests.cpp src/game/save_import_page.cpp)
    target_link_libraries(dw4_save_import_page_tests PRIVATE dw4_core SDL3::SDL3)
    add_test(NAME save_import_page COMMAND dw4_save_import_page_tests)
    # The crash report's names, notice and clean-up (src/game/crash_report.hpp),
    # on Windows also the handler in child processes that crash on purpose
    # (the game's own crash: a test run's DW4_TEST_CRASH).
    add_executable(dw4_crash_report_tests tests/crash_report_tests.cpp src/game/crash_report.cpp)
    if(WIN32)
      target_link_libraries(dw4_crash_report_tests PRIVATE dbghelp)
    endif()
    add_test(NAME crash_report COMMAND dw4_crash_report_tests)
  endif()
endif()
# The release zip's layout, exactly (docs/DEVELOPMENT.md "Release packages";
# scripts/package_windows.ps1 builds, installs, checks and zips it): the game
# as DW4_PC.exe (dw4_game in the build), dw4_catalog (the mod authors' path
# finder of the player guide), the player docs only (README, docs/PLAYER_GUIDE.md; the
# developer docs stay on GitHub), the licenses, tools/verify_game.py and of
# every committed language pack its language.ini, textures.tsv and game.tsv
# (the DW4_PC fan translation in the shipped form, without English text;
# scripts/package_windows.ps1 refuses any other game.tsv, docs/L10N.md 2).
# No dw4_inspect, no PDB.
# (Android's game is the app's libmain.so in the APK, android/: no DW4_PC.)
if(DW4_BUILD_APP AND NOT ANDROID)
  install(PROGRAMS $<TARGET_FILE:dw4_game> DESTINATION . RENAME DW4_PC${CMAKE_EXECUTABLE_SUFFIX})
endif()
install(TARGETS dw4_catalog RUNTIME DESTINATION .)
install(FILES README.md LICENSE THIRD_PARTY_NOTICES.md DESTINATION .)
if(DW4_BUILD_APP)
  install(FILES ${SDL3_SOURCE_DIR}/LICENSE.txt DESTINATION licenses RENAME SDL.txt)
  install(FILES ${imgui_src_SOURCE_DIR}/LICENSE.txt DESTINATION licenses RENAME imgui.txt)
  install(FILES ${stb_src_SOURCE_DIR}/LICENSE DESTINATION licenses RENAME stb.txt)
  install(FILES ${zstd_src_SOURCE_DIR}/LICENSE DESTINATION licenses RENAME zstd.txt)
endif()
install(FILES licenses/enbrip-MIT.txt DESTINATION licenses)
if(DW4_BUILD_APP)
  install(FILES licenses/pl_mpeg-MIT.txt DESTINATION licenses)
endif()
install(FILES docs/PLAYER_GUIDE.md DESTINATION docs)
install(FILES tools/verify_game.py DESTINATION tools)
if(DW4_BUILD_APP)
  # (Never a pack of the PAL import, <code>-pal: the official text of a player's own disc, docs/L10N_PS2.md 8.)
  install(DIRECTORY data/lang/ DESTINATION lang FILES_MATCHING PATTERN "language.ini" PATTERN "textures.tsv" PATTERN "game.tsv" PATTERN "pal_map.tsv"
          PATTERN "*-pal" EXCLUDE)
endif()
