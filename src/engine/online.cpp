// Seamless online co-op, the engine side (docs/SEAMLESS.md 3.7, 6.5-6.9, 7):
// the online rules, input masking, transition pads, membership (join,
// remove, carry), forks, the barrier's application in the load step, the
// predicates, the session context, the pad redirect, the net fingerprint and
// the process-wide guards. Nothing here runs while Engine::online().enabled
// is off (the MXCSR guard is a no-op with the default MXCSR).
#include "dw4/engine/trip_bank.hpp"
#include "dw4/engine/weapon_medals.hpp"
#include "online_detail.hpp"
#include "dread_bridge.hpp"
#include "menu_text.hpp"
#include "playable_forms.hpp"

#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/host_alloc.hpp"
#include "dw4/sim_math.hpp"
#include "dw4/engine/online_membership.hpp"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdlib>
#include <sstream>
#include <stdexcept>
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
#include <xmmintrin.h>
#define DW4_HAVE_MXCSR 1
#elif defined(__aarch64__) && (defined(__clang__) || defined(__GNUC__))
#define DW4_HAVE_FPCR 1
#endif

namespace dw4::engine {

// ---------------------------------------------------------------------------
// Process-wide guards
// ---------------------------------------------------------------------------
namespace detail {
namespace {
int g_live_engines = 0;
int g_online_engines = 0;
std::atomic<std::uint64_t> g_mxcsr_repairs{0};
} // namespace

void engine_constructed() {
    if (g_online_engines > 0)
        throw std::logic_error("a second engine while an online engine runs (one deterministic engine per process)");
    ++g_live_engines;
}
void engine_destroyed(bool online) {
    --g_live_engines;
    if (online) --g_online_engines;
}

// Round to nearest, no flush to zero, no denormals are zero, every exception
// masked: the MXCSR of a fresh Windows x64 thread. Only the control bits
// (6-15) count; bits 0-5 are the sticky exception flags any arithmetic sets.
constexpr unsigned kMxcsr = 0x1F80u;

#ifdef DW4_HAVE_MXCSR
constexpr unsigned kMxcsrControl = 0xFFC0u;

FpEnvGuard::FpEnvGuard() : saved_(_mm_getcsr()) {
    if ((saved_ & kMxcsrControl) != kMxcsr) {
        g_mxcsr_repairs.fetch_add(1, std::memory_order_relaxed);
        _mm_setcsr(kMxcsr | unsigned(saved_ & 0x3Fu));
    }
}
FpEnvGuard::~FpEnvGuard() {
    if ((saved_ & kMxcsrControl) != kMxcsr) _mm_setcsr(unsigned(saved_));
}
#elif defined(DW4_HAVE_FPCR)
// FPCR bits the simulation depends on: FIZ (0), AH (1), NEP (2), the trap
// enables IOE..IXE (8-12) and IDE (15), RMode (22-23), FZ (24), DN (25). All
// zero is the Linux / Android default (round to nearest, IEEE behaviour,
// exceptions masked); the others (AHP, FZ16, Len, Stride) stay as found.
// (FIZ, AH and NEP read as zero on cores without FEAT_AFP.)
constexpr unsigned long long kFpcrControl = (1ull << 0) | (1ull << 1) | (1ull << 2) | (0x1Full << 8) | (1ull << 15) |
                                            (3ull << 22) | (1ull << 24) | (1ull << 25);

namespace {
unsigned long long read_fpcr() {
    unsigned long long value;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(value));
    return value;
}
void write_fpcr(unsigned long long value) { __asm__ __volatile__("msr fpcr, %0" : : "r"(value)); }
} // namespace

FpEnvGuard::FpEnvGuard() : saved_(read_fpcr()) {
    if (saved_ & kFpcrControl) {
        g_mxcsr_repairs.fetch_add(1, std::memory_order_relaxed);
        write_fpcr(saved_ & ~kFpcrControl);
    }
}
FpEnvGuard::~FpEnvGuard() {
    if (saved_ & kFpcrControl) write_fpcr(saved_);
}
#else
// Neither MXCSR nor FPCR (another architecture): the guard does nothing and
// the thread keeps the process default.
FpEnvGuard::FpEnvGuard() : saved_(kMxcsr) {}
FpEnvGuard::~FpEnvGuard() = default;
#endif
} // namespace detail

int Engine::live_engines() { return detail::g_live_engines; }
std::uint64_t Engine::mxcsr_repairs() { return detail::g_mxcsr_repairs.load(std::memory_order_relaxed); }

// ---------------------------------------------------------------------------
// Tables
// ---------------------------------------------------------------------------
// data/online/session_values.txt (tools/online/session_census.py); the
// online tests compare both.
const SessionValueTables& session_value_tables() {
    static const SessionValueTables tables = [] {
        DW4_HOST_HEAP_SCOPE(); // (process-wide: host memory in a rollback build)
        SessionValueTables t;
        t.context_flags = {376, 377, 378, 379, 380, 381, 384, 385, 386, 387, 388, 389};
        t.personal_flags = {24,  25,  26,  27,  28,  29,  30,  31,  32,  33,  34,  63,  64,  85,  328, 336, 352, 364,
                            374, 375, 415, 416, 417, 418, 419, 420, 475, 477, 478, 480, 508, 572, 573, 574, 575,
                            594, 611, 908, 909, 910, 912, 913, 914, 915, 916, 917, 918, 919, 920, 921, 922,
                            923, 924, 925, 926, 927, 928, 929, 930, 931, 932, 933, 934, 935, 936, 937};
        return t;
    }();
    return tables;
}

namespace {
// The board quests' flags and, eight on, their own steps (3.7).
constexpr std::int32_t kQuestFlag = 376;
constexpr std::int32_t kQuestStep = 384;
constexpr int kQuests = 6;
// Personal values a joinable stage reads and writes too: the two errands of
// the lobby's Digi-Elves (stag0202, stag0302) and the first game over's
// explanation.
constexpr std::array<std::int32_t, 3> kFieldPersonal{63, 64, 508};
// The dungeon a world was in last (3.7): COUNTER 2 names it ("dng101b2": 101,
// quest 1's: 901), the flags 100-299 are its doors, chests and bosses.
constexpr std::int32_t kDungeonCounter = 2;
constexpr std::int32_t kDungeonFlags = 100, kDungeonFlagsEnd = 300;
constexpr std::int32_t kQuestDungeons = 900;

// The number of a story dungeon's stage; 0 for every other stage.
std::int32_t dungeon_number(std::string_view stage) {
    if (stage.size() < 6 || !stage.starts_with("dng")) return 0;
    std::int32_t number = 0;
    for (const char c : stage.substr(3, 3)) {
        if (c < '0' || c > '9') return 0;
        number = number * 10 + (c - '0');
    }
    return number;
}
} // namespace

const std::vector<std::string_view>& online_forbidden_env() {
    DW4_HOST_HEAP_SCOPE(); // (process-wide: host memory in a rollback build)
    static const std::vector<std::string_view> names = {
        // cheats and rebalancing (the engine constructor, the host's test switches)
        "DW4_GOD", "DW4_ONE_HIT", "DW4_INFINITE_MP", "DW4_CHEATS_FROM_ENV", "DW4_GAMEPLAY",
        // the world clock, the disc and the AX phase
        "DW4_FIXED_RANDOM", "DW4_CLOCK_FILE", "DW4_DISC_CLOCK", "DW4_AX_PHASE",
        // test characters and their values
        "DW4_LEVEL", "DW4_BITS", "DW4_DEVICES", "DW4_DISKS", "DW4_FORMS", "DW4_XDATA", "DW4_FLAG_FOLDER",
        "DW4_CARD_RECORD", "DW4_LEVEL_ON_LOAD", "DW4_DISKS_ON_LOAD", "DW4_BOXES",
        // test run starts
        "DW4_COUNTERS", "DW4_DIFFICULTY", "DW4_ENTRY", "DW4_PLAYERS",
        // the randomizer, load timing, data and cards (the room's settings decide them online)
        "DW4_RANDOMIZER", "DW4_RANDOMIZER_SWEEP", "DW4_FAST_LOADING", "DW4_PLAY_RULES", "DW4_MODS", "DW4_CARD_DIR", "DW4_CARD_A",
        "DW4_CARD_B",
        // the cameras-exits test switches (game_main.cpp: rules, forks and intents of offline test runs)
        "DW4_CAMERAS", "DW4_CAM_LOCAL", "DW4_LEASH_OFF", "DW4_ONLINE", "DW4_TEST_RULES", "DW4_TEST_GATEDISC",
        "DW4_TEST_GIVEUP", "DW4_TEST_TITLE_DRIVE",
        // state tests, the randomizer's save bond of test runs and the direct netplay menus (the client lane's list)
        "DW4_STATE_FILE", "DW4_STATE_TEST", "DW4_RANDOMIZER_BIND", "DW4_MENU_HOST", "DW4_MENU_IMPORT", "DW4_MENU_JOIN",
        // the cloud backup panel's test login and action (F1 Saves, outside rooms only)
        "DW4_MENU_CLOUD",
        // the pad replay of the test tools replaces the sealed pads before the step (game_main.cpp)
        "DW4_PAD_REPLAY",
        // the title menu's third entry in a test run without the online screens (game_main.cpp; it lets
        // TITLE2's cursor reach it)
        "DW4_TITLE_ONLINE",
        // round 63's analysis switch: parts of the status window's pause left out (subwnd.cpp)
        "DW4_TEST_SUBWND_SKIP"};
    return names;
}

const std::vector<std::string_view>& online_presentation_env() {
    DW4_HOST_HEAP_SCOPE(); // (process-wide: host memory in a rollback build)
    // An entry ending in '*' is a prefix.
    static const std::vector<std::string_view> names = {
        "DW4_TRACE_*", "DW4_DEV_*", "DW4_AUDIO_*", "DW4_CAMPAIGN_*", "DW4_MENU_TAB", "DW4_MENU_SECTION", "DW4_FARM_*",
        "DW4_ACHIEVEMENTS", "DW4_AX_COMPRESSOR", "DW4_AVOID_MATS", "DW4_CHAT_PREVIEW", "DW4_DISCORD_PIPE", "DW4_DRAW_DUMP", "DW4_DUMP_SEQ",
        "DW4_DUMP_TEXTURES", "DW4_LABELS", "DW4_NEXT_LEVEL", "DW4_MAT_SEQUENCE", "DW4_MAT_SWITCH", "DW4_MIGRATE_FROM", "DW4_MSAA",
        "DW4_NO_ERROR_BOX", "DW4_OPEN_MENU", "DW4_PRESENCE_ART_ALL", "DW4_PROFILE", "DW4_RENDER",
        "DW4_SCENE_REPORT", "DW4_SEEK_DIRECT", "DW4_SMOKE_STAGES", "DW4_STAGE_STATES",
        "DW4_TEXTURE_PACK", "DW4_WIDESCREEN", "DW4_WINDOW",
        // the comfort update's pictures in a test run (comfort_options.hpp's table: this machine's HUD and text lines only)
        "DW4_CHARGE_BAR", "DW4_WEAPON_WINDOW", "DW4_STAT_ICONS", "DW4_ITEM_NEEDS", "DW4_TEAM_ARROWS",
        "DW4_ITEM_VALUES", "DW4_STATUS_TIME", "DW4_STATUS_TIME_OTHERS", "DW4_TECHNIQUE_VALUES",
        // Personal Play options in a test run. DW4_FORM_SETS has no effect online.
        "DW4_AIM_HELP", "DW4_AREA_QUESTION", "DW4_FORM_SETS", "DW4_EASY_SPECIALS", "DW4_HEAL_TECHNIQUE",
        // the panel with the results after a boss, and invented ones for its pictures (hud_results.hpp)
        "DW4_RESULTS", "DW4_RESULTS_PREVIEW", "DW4_TEST_BEST_TIMES",
        // the lobby fast travel in a test run (lobby_travel.hpp: a window in the member's own private lobby, never in a
        // step others compute)
        "DW4_LOBBY_TRAVEL",
        // --export-web's source probe (web_export.cpp; a tool mode that writes files and ends before a game starts)
        "DW4_WEB_EXPORT_PROBE",
        // a test run's Graphics options and texture streaming switches (graphics_options.hpp, gl_renderer.cpp:
        // texture quality, filtering, LOD bias, sharpening, shadow map size, texture memory, the CPU decode of
        // block formats, the upload time per pass, quality changes at given frames and a pack texture's upload
        // refused as by a driver; presentation only)
        "DW4_TEXTURE_QUALITY", "DW4_TEXTURE_FILTER", "DW4_LOD_BIAS", "DW4_SHARPEN", "DW4_SHADOW_QUALITY", "DW4_TEXTURE_MEMORY",
        "DW4_TEXTURE_CPU_DECODE", "DW4_TEXTURE_UPLOAD_MS", "DW4_TEXTURE_QUALITY_AT", "DW4_TEXTURE_TEST_REFUSE",
        // the renderer's check of the depth clamp emulation (gl_renderer.cpp, docs/ANDROID.md: a CPU count of
        // crossing orthographic triangles, logged; presentation only) and of the GL errors (logged and counted)
        "DW4_CHECK_DEPTH_CLAMP", "DW4_GL_CHECK",
        // the Android det executable's folder (app_paths.hpp, DW4_ANDROID_DET builds only, docs/ANDROID.md: where
        // the program reads and writes its files; never online, and that build has no online at all)
        "DW4_APP_ROOT",
        // the menus' size in a test run, the touch menu button shown on the PC, and the frame statistics' lines
        // (host_view.hpp: ImGui's sizes, a picture over the game, a log line; presentation only)
        "DW4_UI_SCALE", "DW4_TOUCH_UI", "DW4_FRAME_STATS",
        // a test run's controller prompt family (button_prompts.hpp: which pictures are drawn, nothing else)
        "DW4_PROMPTS",
        // the 3D weapon preview in a test run and how long its worker takes per package at least
        // (weapon_preview.hpp: a panel in the presented picture, nothing else)
        "DW4_WEAPON_PREVIEW", "DW4_WEAPON_PREVIEW_DELAY",
        // the F1 menu's picture proofs and the console menu's test switches (docs/CONSOLE_MENU.md: the PC menu's
        // headers open, its live values fixed, its scroll; the console menu's style, platform rules, start page,
        // dialog, input mode, virtual pad, the lower screen's form on the PC, the Developer category, its trace
        // and layout lines, and the menu script, whose virtual pad is a controller like a real one; presentation
        // and the menus' input only, the cheats stay off online as always)
        "DW4_MENU_EXPAND", "DW4_MENU_STILL", "DW4_MENU_SCROLL", "DW4_MENU_STYLE", "DW4_MENU_PLATFORM", "DW4_MENU_PAGE",
        "DW4_MENU_DIALOG", "DW4_MENU_INPUT", "DW4_MENU_PAD", "DW4_MENU_LOWER", "DW4_MENU_DEVELOPER", "DW4_MENU_TRACE",
        "DW4_MENU_LAYOUT_LOG", "DW4_MENU_SCRIPT",
        // a test run's window taken for minimized in a range of pictures (host_view.cpp: nothing is drawn then)
        "DW4_TEST_MINIMIZED",
        // the second screen's panels in a test run (screen2.hpp: the overlay window, its tab, the F1 menu there;
        // presentation only) and a provoked loss of the OpenGL context (game_main.cpp, context_loss_test: at given
        // frames, or Android's EGL context destroyed in the background; every GL object made again, presentation
        // only)
        "DW4_SCREEN2_*", "DW4_TEST_CONTEXT_LOSS",
        // Synthetic poses and controller input are exclusive to the VR smoke preview.
        // scripted_pad_option keeps this mode offline in release builds.
        "DW4_VR_MODE", "DW4_VR_VIEW", "DW4_VR_DUMP", "DW4_VR_DUMP_FRAME", "DW4_VR_RESOLUTION", "DW4_VR_UNITS_PER_METRE",
        "DW4_VR_TEST_X", "DW4_VR_TEST_Y", "DW4_VR_TEST_Z", "DW4_VR_TEST_ROLL", "DW4_VR_TEST_YAW", "DW4_VR_TEST_PITCH",
        "DW4_VR_TEST_HANDS", "DW4_VR_TEST_MOVE_X", "DW4_VR_TEST_MOVE_Y", "DW4_VR_TEST_TURN", "DW4_VR_TEST_SWING",
        "DW4_VR_TEST_WRIST", "DW4_VR_TEST_MENU", "DW4_VR_TEST_DEVICE", "DW4_VR_TEST_ITEM", "DW4_VR_TEST_MIRROR", "DW4_VR_TEST_LABEL",
        // a made-up reset of the graphics driver at given frames of a test run, and a context that does not tell
        // about resets (gl_reset.hpp, game_main.cpp: the OpenGL context and its objects, presentation only)
        "DW4_TEST_GL_RESET", "DW4_NO_RESET_NOTIFICATION",
        // A test run's local tint and weapon finish, applied to draw items only.
        "DW4_TEST_APPEARANCE",
        // a test run's controller log and the Switch 2 Pro reader in a test run (pad_usb.hpp: a file about the
        // controllers, and a look at Windows' device list; a test run's pads are its script's)
        "DW4_CONTROLLER_LOG", "DW4_TEST_SWITCH2",
        // the online client's own switches (src/game/online: development server, pin and password, the
        // calibration, the rate override, its trace, the test driver's position interval)
        "DW4_ONLINE_CALIBRATION", "DW4_ONLINE_PASSWORD", "DW4_ONLINE_PIN", "DW4_ONLINE_RATE", "DW4_ONLINE_SERVER",
        "DW4_ONLINE_TRACE", "DW4_ONLINE_SCRIPT_EVERY",
        // the online account's achievement profile of a test run (online_achievements.hpp, round S2)
        "DW4_ONLINE_PROFILE",
        // the resync scenarios' injected desync (DW4_ONLINE_DEV builds only, game_main.cpp: it is the point of the test)
        "DW4_ONLINE_TEST_DESYNC",
        // round J's damaged checkpoint and the tick state that misses a field (DW4_ONLINE_DEV builds only, session.cpp,
        // game_main.cpp: scenarios JB and JS)
        "DW4_ONLINE_TEST_BAD_CHECKPOINT", "DW4_ONLINE_TEST_TICKSTATE_SKIP",
        // the ghost figures (round 60, presentation only): off, and the form and old-client tests of the scenarios
        // (DW4_ONLINE_DEV builds only, session.cpp: the form PRESENCE2 names cycles, the engine's stays; PRESENCE
        // instead of PRESENCE2)
        "DW4_GHOSTS", "DW4_ONLINE_TEST_FORM", "DW4_ONLINE_TEST_PRESENCE1",
        // round 62: the online log's file, the latency scenarios' proxy port and their host-loop throttle (the
        // relay seals by its clock: a throttled member's own pads come late, the simulation is the same)
        "DW4_ONLINE_LOG", "DW4_ONLINE_RELAY_PORT", "DW4_ONLINE_TEST_STALL",
        // the round 62 review's vsync grid of the latency scenarios (a pass ends on a grid of HZ, like a display's vsync)
        "DW4_ONLINE_TEST_PASS_HZ",
        // round G-core's G7: the room story ignored for N seconds after the first Game Start (DW4_ONLINE_DEV builds only, online_run.cpp:
        // the Game Start's hold until the confirmed story is the point of the test)
        "DW4_ONLINE_TEST_STORY_DELAY",
        // round I1a: the automatic choice of the scenarios (DW4_ONLINE_DEV builds only, online_run.cpp: first = the
        // relay's automatic join, new = a new instance; the relay decides, the simulation is the same)
        "DW4_ONLINE_AUTOCHOICE",
        // Scripted answers to the host rules question, next to autochoice in the development client.
        "DW4_ONLINE_TEST_RULES",
        // round I1a's counter-proof of W1 and W30: the replace switched off (DW4_ONLINE_DEV builds only, engine_adapter.cpp:
        // it is the point of the test)
        "DW4_ONLINE_TEST_NO_REPLACE",
        // round I1a's integration: W7e's link cut at the barrier (DW4_ONLINE_DEV builds only, online_run.cpp: the
        // relay decides the barrier without the lost member, the simulation is the same)
        "DW4_ONLINE_TEST_CUT_AT_PARK",
        // round I1b's integration: W7f's link cut as the barrier's answer comes, the answer lost with it (DW4_ONLINE_DEV builds
        // only, online_run.cpp, session.cpp: the relay decides the barrier with the member, which never hears it; the
        // simulation is the same)
        "DW4_ONLINE_TEST_CUT_AT_ANSWER",
        // round I1b's W10c: a removed member's client that never answers JOIN_REQ home (DW4_ONLINE_DEV builds only,
        // session.cpp: the relay detaches its stage group; the point of the test)
        "DW4_ONLINE_TEST_IGNORE_HOME",
        // round I1b: the arrival prompt's automatic answer delayed (a picture of it) and the gate form switched off (W11b's
        // loading-screen form); DW4_ONLINE_DEV builds only, online_run.cpp: the answer is the player's, the simulation is the same
        "DW4_ONLINE_AUTOCHOICE_DELAY_MS", "DW4_ONLINE_TEST_GATE_FORM",
        // 0.2.1's W4bs / W4bsx: a stall of the client at a held barrier with the relay's holds of those seconds dropped,
        // and the part of a long pass that counts as the relay's silence (DW4_ONLINE_DEV builds only, online_run.cpp,
        // session.cpp: when the client gives up waiting for the relay; the relay decides, the simulation is the same)
        "DW4_ONLINE_TEST_BARRIER_STALL", "DW4_ONLINE_TEST_BARRIER_LIMIT",
        // 0.2.6 GM4b's G4H: an upload names an id the server never sent (DW4_ONLINE_DEV builds only, online_run.cpp: the
        // 422 staff_op_unknown path; what an upload names, the simulation is the same)
        "DW4_ONLINE_TEST_STAFF_UNKNOWN",
        // 0.2.10's PF6c: a lone member's START window does not make way for a join (DW4_ONLINE_DEV builds only,
        // online_run.cpp: the own pad stays the player's, recorded as always; the simulation is the same)
        "DW4_ONLINE_TEST_NO_YIELD",
        // 0.3.0's AFK mark: away after N seconds instead of five minutes (DW4_ONLINE_DEV builds only, game_main.cpp:
        // when a "zzZ" shows; presentation only)
        "DW4_AFK_SECONDS",
        // the crash report (crash_report.hpp): no handler at all, and a test run's crash on purpose (it ends the
        // program; the simulation never sees either)
        "DW4_NO_CRASH_HANDLER", "DW4_TEST_CRASH",
        // a gesture of a test run (game_main.cpp, gestures.hpp: the picture's poses alone; the simulation's Digimon
        // stands, and that the fingerprints stay the same is the point of the test): ID[:FRAME[:SLOT]],...
        "DW4_GESTURE",
        // round S1 test tools (game_main.cpp; DW4_PAD_LOG also records a normal online game, SEAMLESS.md 6.13.9)
        "DW4_SNAPSHOT_DUMP", "DW4_PAD_LOG", "DW4_EXTRA_RENDERS", "DW4_EXTRA_WIDEN", "DW4_EXTRA_PREVIOUS",
        "DW4_CAM_CHECK",
        // round I1a's ghost figure measurement (DW4_GHOST_PROBE test builds only, game_main.cpp, ghost_figures.cpp)
        "DW4_PROBE_GHOSTS*",
        // the rollback arena (DW4_ROLLBACK builds only, docs/ROLLBACK_D1.md: engine_home.cpp, rollback_torture.cpp,
        // arena_guard.cpp): where an online session's engine has its memory, the detectors, and the torture mode, whose
        // made-up steps are taken back; made for online sessions, the simulation is the same
        "DW4_ROLLBACK", "DW4_ROLLBACK_*",
        // the documents' store reads what it finds again and compares (docs/ROLLBACK_D2.md, document_store.cpp): other
        // bytes end the program, equal ones change nothing
        "DW4_STORE_CHECK",
        // the display language of a test run (docs/L10N.md: the game text's presentation; the simulation and the
        // wire keep the English text): the language, the packs' folder, its switches, picture dumps and misses log;
        // the PAL import's image and its packs' folder (docs/L10N_PS2.md 8: language packs, presentation only)
        "DW4_LANGUAGE", "DW4_LANG_DIR", "DW4_L10N_*", "DW4_PAL_IMPORT", "DW4_PAL_DIR"};
    return names;
}

std::vector<std::string> online_forbidden_env_set() {
    std::vector<std::string> set;
    for (const auto name : online_forbidden_env())
        if (std::getenv(std::string(name).c_str())) set.emplace_back(name);
    return set;
}

Cheats online_cheats(const Cheats& room) {
    Cheats cheats = room;
    cheats.god = cheats.infinite_mp = cheats.one_hit = false;
    cheats.exp_rate = cheats.damage_dealt = cheats.damage_taken = 100;
    cheats.fast_loading = true;
    // Absolute online policy, independent of the offline preset. Film and
    // stowing stay local to each lobby. Gear sets have no online bit.
    cheats.play_rules = play_rule::kOnline;
    return cheats;
}

std::uint64_t online_hash(std::span<const std::uint8_t> bytes) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (const auto b : bytes) {
        h ^= b;
        h *= 0x100000001b3ull;
    }
    return h;
}

// Every slot's PlayerBox state (6.9; the shared camera's state is in the
// scene nodes Engine::fingerprint already covers).
std::uint64_t net_fingerprint_cameras(const Engine& engine) {
    const auto* cameras = engine.get<CameraManager>();
    return cameras ? cameras->player_box_hash() : 0;
}

namespace {
constexpr std::uint8_t bit(int slot) { return std::uint8_t(1u << slot); }
int lowest(std::uint8_t mask) { return mask ? std::countr_zero(unsigned(mask)) : -1; }

struct Fnv {
    std::uint64_t h = 0xcbf29ce484222325ull;
    void bytes(const void* data, std::size_t size) {
        const auto* p = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < size; ++i) {
            h ^= p[i];
            h *= 0x100000001b3ull;
        }
    }
    // (A NaN as the canonical quiet NaN, dw4/sim_math.hpp.)
    template <class T> void value(const T& v) {
        if constexpr (std::is_floating_point_v<T>) {
            const T c = sim::canonical(v);
            bytes(&c, sizeof c);
        } else {
            bytes(&v, sizeof v);
        }
    }
    void text(std::string_view s) {
        value(std::uint32_t(s.size()));
        bytes(s.data(), s.size());
    }
};

// The HUD panel positions of funcPlayerStatusGenerate.
constexpr const char* kPanelAt[4] = {"V<-260,-160,0>", "V<-110,-160,0>", "V<40,-160,0>", "V<190,-160,0>"};
} // namespace

// ---------------------------------------------------------------------------
// Rules and predicates
// ---------------------------------------------------------------------------
void Engine::set_equip_any(int slot, bool enabled) {
    DW4_ENGINE_ENTRY(write);
    if (!online_.enabled || slot < 0 || slot > 3 || !(online_.present & bit(slot))) return;
    if (enabled) online_.equip_any |= bit(slot);
    else online_.equip_any &= std::uint8_t(~bit(slot));
}

void Engine::set_kuzuhamon(int slot, bool enabled) {
    DW4_ENGINE_ENTRY(write);
    if (!online_.enabled || slot < 0 || slot > 3 || !(online_.present & bit(slot))) return;
    if (enabled) online_.kuzuhamon |= bit(slot);
    else online_.kuzuhamon &= std::uint8_t(~bit(slot));
    sync_online_forms();
}

// Called only on entry or a change of membership/rules. A server grant
// initializes a missing row. A departure or revocation forgets even a
// dormant row so reusing a slot cannot confer progression or permission.
void Engine::sync_online_forms() {
    // All entry paths, including a restored tick, arrive here before play.
    if (online_.enabled) {
        cheats_ = online_cheats(cheats_);
        play_rules_ = cheats_.play_rules;
    }
    online_.kuzuhamon &= online_.enabled ? std::uint8_t(online_.present & 15u) : std::uint8_t(0);
    auto* sys = get<GameSystem>();
    if (!sys) return;
    for (int s = 0; s < 4; ++s) {
        auto& p = sys->players[std::size_t(s)];
        if (online_.enabled) p.clear_form_sets();
        const bool allowed = (online_.kuzuhamon & bit(s)) && p.joined;
        if (allowed && playable_forms::granted(p)) continue;
        drop_extra_form(s);
        if (allowed) p.base_isuse[extra_forms::kuzuhamon] = 1;
    }
}

void Engine::drop_extra_form(int slot) {
    constexpr int form = extra_forms::kuzuhamon;
    auto* sys = get<GameSystem>();
    auto& p = sys->players[std::size_t(slot)];
    p.base_isuse.erase(form);
    p.base_level[form] = 1;
    p.base_exp[form] = 0;
    p.base_skill[form].fill(1);
    p.base_upcnt[form] = {};
    auto& chip = sys->bit_chips[std::size_t(slot)];
    if (chip.digimon == playable_forms::extra_capsule) chip = {};
    if (p.stats.species != form) return;
    // The grant may disappear on reconnect. Keep the character's
    // original form progress, never copy the extra level onto it.
    int fallback = extra_forms::actor_source;
    for (const auto& [id, used] : p.base_isuse) {
        if (id < 0 || id >= extra_forms::first || !used) continue;
        fallback = id;
        break;
    }
    // Before the stage tables load, boot.lua already needs the actor.
    p.digimon = menu::kPartnerRows[fallback].model;
    sys->load_species(*this, slot, fallback);
    p.wazalist.clear();
    p.real_wazalist.clear();
    if (auto* db = get<DatabaseManager>(); db && db->rows("shinka") > 0) {
        const bool dead = p.hp == 0;
        sys->recalc_player(*this, slot);
        if (dead) p.hp = 0;
    }
}

bool Engine::extra_forms_enabled(int slot) const {
    if (slot < 0 || slot > 3) return false;
    if (online_.enabled) return (online_.kuzuhamon & online_.present & bit(slot)) != 0;
    const auto* sys = get<GameSystem>();
    return sys && playable_forms::granted(sys->players[std::size_t(slot)]);
}

bool Engine::extra_forms_enabled() const {
    if (online_.enabled) return online_.kuzuhamon != 0;
    for (int s = 0; s < 4; ++s)
        if (extra_forms_enabled(s)) return true;
    return false;
}

// (find, not operator[]: a read must not add entries.)
bool Engine::story_finished(int slot) const {
    const auto* sys = get<GameSystem>();
    if (!sys) return false;
    const auto& flags = slot == 0 ? flags_ : sys->players[std::size_t(slot)].base_flags; // player 1's are the common ones
    const auto found = flags.find(extra_forms::normal_finished_flag);
    return found != flags.end() && found->second != 0;
}

void Engine::grant_story_forms() {
    auto* sys = get<GameSystem>();
    if (online_.enabled || !sys) return;
    for (int s = 0; s < 4; ++s) {
        auto& p = sys->players[std::size_t(s)];
        if (!p.joined || playable_forms::granted(p) || !story_finished(s)) continue;
        drop_extra_form(s); // (a clean row)
        p.base_isuse[extra_forms::kuzuhamon] = 1;
        port_event({PortEvent::Kind::extra_form_unlocked, s, std::int32_t(p.unique), 0, {}}); // observe-only
    }
}

void Engine::check_story_forms() {
    const auto* sys = get<GameSystem>();
    if (!sys) return;
    for (int s = 0; s < 4; ++s) {
        const auto& p = sys->players[std::size_t(s)];
        const bool active = p.stats.species == extra_forms::kuzuhamon;
        if (!playable_forms::granted(p) && !active) continue;
        if (!story_finished(s) || (active && (!playable_forms::granted(p) || p.digimon != extra_forms::actor))) drop_extra_form(s);
    }
}

void Engine::set_bonus_rates(BonusRates rates) {
    DW4_ENGINE_ENTRY(write);
    online_.bonus = online_.enabled && rates.valid() && !timed_run_.active() ? rates : BonusRates{};
}

void Engine::set_online(const OnlineRules& rules) {
    DW4_ENGINE_ENTRY(write);
    if (rules.enabled && !counted_online_) {
        if (detail::g_live_engines > 1)
            throw std::logic_error("an online engine must be the only engine of the process");
        counted_online_ = true;
        ++detail::g_online_engines;
    } else if (!rules.enabled && counted_online_) {
        counted_online_ = false;
        --detail::g_online_engines;
    }
    const OnlineRules before = online_;
    online_ = rules;
    online_.equip_any &= online_.enabled ? online_.present : std::uint8_t(0);
    if (before.enabled || online_.enabled) sync_online_forms();
    set_bonus_rates(rules.bonus);
    set_guest_level(rules.guest_level);
    // (Round J's review: the Lua collector counts strings per content online
    // only; offline it stays as before, the rule "offline bit-identical".)
    if (lua_) lua_->set_strings_by_content(online_.enabled);
    // (The sound output plays the own windows' sound effects of this
    // machine's member alone, SEAMLESS.md 5.3.)
    if (auto* sound = get<SoundManager>()) sound->set_listener_slot(online_.enabled ? view_slot_ : -1);
    if (!online_.enabled) {
        personal_ = {};
        barrier_pads_.reset();
        barrier_.reset();
        pending_fork_.reset();
        // (No step does it offline: the players get their own values back here,
        // or at their next GENERATE.)
        apply_level_sync();
        online_rules_changed(before);
        return;
    }
    console_reset_.set_enabled(false);
    if (std::popcount(unsigned(online_.present)) >= 2)
        for (int s = 0; s < 4; ++s)
            if ((online_.present & bit(s)) && !personal_[std::size_t(s)]) personal_[std::size_t(s)] = personal_session(s);
    online_rules_changed(before);
}

// The camera mask's box hand-over (4.1), the leash ring (4.6) and the
// funcStageChange port, which exists while two or more members are present
// (5.2): after set_online and after every membership step.
void Engine::online_rules_changed(const OnlineRules& before) {
    apply_online_cameras(before);
    apply_leash_rule();
    const bool shared_before = before.enabled && std::popcount(unsigned(before.present)) >= 2;
    if (before.enabled != online_.enabled || shared_before != online_shared()) install_online_lua();
}

bool Engine::hub_stage(std::string_view stage) {
    std::string s(stage);
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s == "stagml02" || s == "stagml11" || s == "stagml12" || s == "stagml13" || s == "stagml14" || s.rfind("stagis", 0) == 0;
}

bool Engine::membership_safe() const {
    if (rebooting_ || !presenting() || loading() || !pending_stage_.empty() || !stage_active_) return false;
    if (!pad_input_enabled_) return false;
    // (A member's own window or scene pauses nothing and holds up nothing:
    // a member joins or leaves while another has its menu open, 5.3.)
    if (demo_.running_unscoped() != 0) return false;
    if (const auto* windows = get<SubWindowManager>(); windows && windows->shared_window_open()) return false;
    if (pending_fork_) return false;
    // (Round I1b's busy test hook, development scenarios only: 0 otherwise.)
    if (online_test_busy_ > 0) return false;
    return true;
}

bool Engine::joinable() const { return !timed_run_.active() && membership_safe() && !hub_stage(stage_name_) && !online_.boss_lock; }

int Engine::leader() const {
    if (!online_.enabled) return 0;
    if (const int l = lowest(online_.present & std::uint8_t(~online_.leaving)); l >= 0) return l;
    if (const int l = lowest(online_.present); l >= 0) return l;
    return 0;
}

int Engine::pad_reader_slot(int index, int trigger) const {
    const int i = std::clamp(index, 0, 3);
    if (!online_.enabled) return i;
    const std::uint8_t usable = online_.present & std::uint8_t(~online_.leaving);
    if (i == 0) return trigger >= 0 && trigger < 4 && (usable & bit(trigger)) ? trigger : leader();
    return (usable & bit(i)) ? i : leader();
}

std::uint64_t Engine::session_context_hash() const {
    // Only what a board quest changes in a stage keeps members
    // apart. The dungeon last visited (COUNTER 2), a lobby errand or a first
    // game over still to come do not, and neither does anything a finished
    // quest left behind.
    const auto on = [&](std::int32_t flag) {
        const auto found = flags_.find(flag);
        return found != flags_.end() && found->second != 0;
    };
    for (int quest = 0; quest < kQuests; ++quest)
        if (on(kQuestFlag + quest)) return std::uint64_t(2 * (quest + 1) + (on(kQuestStep + quest) ? 1 : 0));
    return 0;
}

PersonalSession Engine::personal_session(int slot) const {
    if (online_.enabled && slot >= 0 && slot < 4 && personal_[std::size_t(slot)]) return *personal_[std::size_t(slot)];
    PersonalSession personal;
    if (const auto* sys = get<GameSystem>()) {
        personal.gate_stage_name = sys->gate_stage_name;
        personal.gate_stage_no = sys->gate_stage_no;
    }
    for (const auto flag : session_value_tables().personal_flags)
        if (const auto found = flags_.find(flag); found != flags_.end()) personal.flags[flag] = found->second;
    return personal;
}

void Engine::online_gate_stage_set() {
    DW4_ENGINE_ENTRY(write);
    if (!online_.enabled) return;
    const auto* sys = get<GameSystem>();
    if (!sys) return;
    for (int s = 0; s < 4; ++s)
        if ((online_.present & bit(s)) && personal_[std::size_t(s)]) {
            personal_[std::size_t(s)]->gate_stage_name = sys->gate_stage_name;
            personal_[std::size_t(s)]->gate_stage_no = sys->gate_stage_no;
        }
}

void Engine::online_personal_flag_set(std::int32_t flag, std::uint8_t value) {
    DW4_ENGINE_ENTRY(write);
    if (!online_.enabled || std::find(kFieldPersonal.begin(), kFieldPersonal.end(), flag) == kFieldPersonal.end()) return;
    for (int s = 0; s < 4; ++s)
        if ((online_.present & bit(s)) && personal_[std::size_t(s)]) personal_[std::size_t(s)]->flags[flag] = value;
}

void Engine::take_personal(const PersonalSession& own) {
    if (auto* sys = get<GameSystem>()) {
        sys->gate_stage_name = own.gate_stage_name;
        sys->gate_stage_no = own.gate_stage_no;
    }
    for (const auto flag : session_value_tables().personal_flags) {
        if (const auto found = own.flags.find(flag); found != own.flags.end()) flags_[flag] = found->second;
        else flags_.erase(flag);
    }
}

DungeonState Engine::dungeon_state() const {
    DungeonState state;
    if (const auto found = counters_.find(kDungeonCounter); found != counters_.end()) state.number = found->second;
    state.flags.insert(flags_.lower_bound(kDungeonFlags), flags_.lower_bound(kDungeonFlagsEnd));
    if (const auto* sys = get<GameSystem>()) {
        state.gate_stage_name = sys->gate_stage_name;
        state.gate_stage_no = sys->gate_stage_no;
    }
    return state;
}

void Engine::take_dungeon(std::int32_t number, const std::map<std::int32_t, std::uint8_t>& flags) {
    flags_.erase(flags_.lower_bound(kDungeonFlags), flags_.lower_bound(kDungeonFlagsEnd));
    flags_.insert(flags.begin(), flags.end());
    if (number || counters_.count(kDungeonCounter)) counters_[kDungeonCounter] = number;
}

std::uint32_t bridge_progress(const Engine& game) {
    const auto floor = bridge_floor_mask(game.stage_name());
    if (!floor || game.counter(kDungeonCounter) != 310) return 0;
    std::uint32_t result = 0;
    for (std::size_t n = 0; n < kBridgeFlags.size(); ++n)
        if ((floor & (1u << n)) && game.flag_on(kBridgeFlags[n])) result |= 1u << n;
    return result;
}

static std::uint32_t merge_bridge_flags(Engine& game, std::uint32_t mask) {
    std::uint32_t added = 0;
    for (std::size_t n = 0; n < kBridgeFlags.size(); ++n) {
        if (!(mask & (1u << n)) || game.flag_on(kBridgeFlags[n])) continue;
        game.flags()[kBridgeFlags[n]] = 1;
        added |= 1u << n;
    }
    return added;
}

void apply_bridge_progress(Engine& game, std::uint32_t mask) {
    const auto floor = bridge_floor_mask(game.stage_name());
    if (!floor || game.counter(kDungeonCounter) != 310 || (mask & ~kBridgeMask)) return;
    restore_dread_bridge(game, merge_bridge_flags(game, mask) & floor);
}

void Engine::take_own_dungeon(const DungeonState& own) {
    // A gate disc used out there leads to a later floor, which clears nothing
    // itself: that dungeon starts anew when the own last one is another.
    const auto* sys = get<GameSystem>();
    const bool gate_kept = !sys || (sys->gate_stage_name == own.gate_stage_name && sys->gate_stage_no == own.gate_stage_no);
    const auto gate = gate_kept || !sys->gate_stage_name ? 0 : dungeon_number(*sys->gate_stage_name);
    if (gate && gate != own.number) take_dungeon(gate, {});
    else take_dungeon(own.number, own.flags);
}

bool Engine::on_quest_dungeon() const {
    const auto quest = std::int32_t(session_context_hash() / 2);
    const auto found = counters_.find(kDungeonCounter);
    return quest && found != counters_.end() && found->second == kQuestDungeons + quest;
}

void Engine::settle_personal() {
    if (std::popcount(unsigned(online_.present)) < 2) {
        // (One member goes on alone: the engine-wide values may still be
        // those of the group it joined.)
        for (int s = 0; s < 4; ++s)
            if ((online_.present & bit(s)) && personal_[std::size_t(s)]) take_personal(PersonalSession(*personal_[std::size_t(s)]));
        personal_ = {};
        return;
    }
    // (Members who enter a stage together: an errand one of them took is on
    // for all, so it is not lost by playing it with friends.)
    for (const auto flag : kFieldPersonal) {
        std::uint8_t any = 0;
        for (const auto& personal : personal_)
            if (personal)
                if (const auto found = personal->flags.find(flag); found != personal->flags.end()) any |= found->second;
        if (any || flags_.count(flag)) flags_[flag] = any;
    }
}

void Engine::online_forget_gate_stage(int slot) {
    DW4_ENGINE_ENTRY(write);
    if (auto* sys = get<GameSystem>()) {
        sys->gate_stage_name.reset();
        sys->gate_stage_no = 0;
    }
    if (slot >= 0 && slot < 4)
        if (auto& personal = personal_[std::size_t(slot)]) {
            personal->gate_stage_name.reset();
            personal->gate_stage_no = 0;
        }
}

// ---------------------------------------------------------------------------
// Steps
// ---------------------------------------------------------------------------
std::array<PadSample, 4> Engine::online_samples(const std::array<PadSample, 4>& samples) const {
    std::array<PadSample, 4> out = samples;
    // 6.7: the transition steps (the module reload, its held fields, the
    // load step) take the pads of the barrier tick; without one (the
    // session's first stage) the neutral pads.
    if (!pending_stage_.empty()) {
        if (barrier_pads_) out = *barrier_pads_;
        else out = {};
    }
    // 6.5: absent slots neutral and disconnected, leaving ones neutral and
    // connected, whatever the tick holds.
    for (int s = 0; s < 4; ++s) {
        if (!(online_.present & bit(s))) out[std::size_t(s)] = PadSample{};
        else if (online_.leaving & bit(s)) {
            out[std::size_t(s)] = PadSample{};
            out[std::size_t(s)].connected = true;
        } else if (!pending_stage_.empty() && !barrier_pads_) {
            out[std::size_t(s)].connected = true;
        }
    }
    return out;
}

void Engine::apply_pending_fork() {
    if (!pending_fork_) return;
    const auto fork = *pending_fork_;
    pending_fork_.reset();
    // online_split narrowed `present` to this copy's side at once.
    const std::uint8_t other = fork.other;
    OnlineRules before = online_;
    before.present = std::uint8_t(online_.present | other);
    for (int s = 0; s < 4; ++s)
        if (other & bit(s)) despawn_player(s);
    split_ = SplitResult{frame_, fork.leavers, fork.kept, fork.in_stage, fork.take_leavers, fork.child};
    membership_changed(before);
}

void Engine::finish_online_step(const std::array<PadSample, 4>& samples) {
    apply_pending_fork();
    if (!pending_stage_.empty()) {
        if (!barrier_pads_) barrier_pads_ = samples;
    } else {
        barrier_pads_.reset();
    }
    // (The leash ring that loads with the stage goes in every step's
    // apply_leash_rule.)
    if (online_test_busy_ > 0) --online_test_busy_;
}

std::optional<SplitResult> Engine::take_split() {
    if (!split_) return {};
    DW4_ENGINE_ENTRY(write);
    return cross_out(split_);
}

// ---------------------------------------------------------------------------
// Membership
// ---------------------------------------------------------------------------
void Engine::membership_changed(const OnlineRules& before) {
    sync_online_forms();
    if (auto* sys = get<GameSystem>()) {
        int ninzu = 0;
        for (const auto& p : sys->players) ninzu += p.joined ? 1 : 0;
        sys->ninzu = ninzu;
    }
    const int count = std::popcount(unsigned(online_.present));
    if (count >= 2) {
        // 4.1 / 4.6: every present slot has its own box camera, the leash
        // ring is off until the next stage load.
        online_.player_cameras = online_.present;
        online_.leash_off = true;
        // Personal values for every present slot (the base member's from the
        // engine-wide ones, before another member's line can touch them).
        for (int s = 0; s < 4; ++s)
            if ((online_.present & bit(s)) && !personal_[std::size_t(s)]) personal_[std::size_t(s)] = personal_session(s);
    } else if (online_.player_cameras != 0) {
        // 4.4: back to one member keeps the mask {its slot} until the next load.
        online_.player_cameras = online_.present;
    }
    online_rules_changed(before);
    // (After a LEAVE and on either side of a fork; a barrier starts a stage,
    // whose script counts anew.)
    if (count < std::popcount(unsigned(before.present)) && lua_ && stage_active_) detail::release_floor_switches(*this, *lua_, count);
}

void Engine::lan_players_left(std::uint8_t playing) {
    DW4_ENGINE_ENTRY(write);
    const auto* sys = get<GameSystem>();
    if (online_.enabled || !sys || !lua_ || !membership_safe()) return;
    int count = 0;
    for (int s = 0; s < 4; ++s) count += (playing & bit(s)) && sys->players[std::size_t(s)].joined ? 1 : 0;
    const detail::MxcsrGuard mxcsr;
    detail::release_floor_switches(*this, *lua_, count);
}

PlayerCarry Engine::carry_player(int slot) const {
    PlayerCarry carry;
    const int s = std::clamp(slot, 0, 3);
    if (const auto* sys = get<GameSystem>()) {
        carry.slot = sys->players[std::size_t(s)];
        carry.slot.joined = true;
        carry.slot.clear_form_sets();
        // A trip to the terminal can be redirected to a friend's floor
        // after the barrier has captured the player. Carry the choice, so
        // every machine makes the same transfer when it receives the JOIN.
        carry.slot.stow_if_redirected = lobby_rule(play_rule::kStowBits) && hub_stage(pending_stage_);
        carry.chip = sys->bit_chips[std::size_t(s)];
    }
    carry.personal = personal_session(s);
    // (No staff state: 026_SECURITY_carry.md. The session hands the slot's
    // waiting ops back as moved when a JOIN or co-arrival replaces this
    // engine, Engine::staff_hand_back.)
    return carry;
}

bool Engine::online_join_player(int slot, const PlayerCarry& carry, int entrance_point, int spawn, bool kuzuhamon) {
    DW4_ENGINE_ENTRY(write);
    const detail::MxcsrGuard mxcsr; // (spawns between steps: 6.12)
    if (!online_.enabled || slot < 0 || slot > 3 || (online_.present & bit(slot))) return false;
    if (!playable_forms::admissible(carry.slot, kuzuhamon)) return false;
    auto* sys = get<GameSystem>();
    if (!sys) return false;
    // A travel (0.2.6): the spot next to a ready member, decided from the
    // state before this JOIN changes anything (online_travel.cpp).
    std::optional<Mat4> beside;
    if (const int anchor = join_anchor(spawn); anchor >= 0) beside = place_next_to(slot, anchor);
    const OnlineRules before = online_;
    auto& player = sys->players[std::size_t(slot)];
    player = carry.slot;
    player.joined = true;
    if (player.stow_if_redirected && !hub_stage(stage_name_)) trip_bank::depart(*this, player, slot);
    sys->bit_chips[std::size_t(slot)] = carry.chip;
    personal_[std::size_t(slot)] = carry.personal;
    // (0.2.6 security round, relay-1: the JOIN clears whatever staff state
    // its slot still has, on every engine at the JOIN's step.)
    staff_join_purge(slot);
    online_.present |= bit(slot);
    online_.equip_any &= std::uint8_t(~bit(slot));
    if (kuzuhamon) online_.kuzuhamon |= bit(slot);
    else online_.kuzuhamon &= std::uint8_t(~bit(slot));
    online_.leaving &= std::uint8_t(~bit(slot));
    membership_changed(before);
    if (player.digimon.empty()) player.digimon = "p_agumon";
    // The species package (boot.lua: _common/p_<x>.igb for up to two
    // players, the q_ variants for more), loaded now unless the stage has
    // it; then the weapon packages, as for a direct start's players.
    bool quarter = false;
    for (const auto& file : files_)
        if (file.logical_path.rfind("_common/q_", 0) == 0) quarter = true;
    const std::string plain = "_common/" + player.digimon + ".igb";
    std::string reduced = player.digimon;
    if (reduced.rfind("p_", 0) == 0) reduced.replace(0, 2, "q_");
    reduced = "_common/" + reduced + ".igb";
    if (!quarter || !load_common_now(reduced)) load_common_now(plain);
    if (auto* weapons = get<WeaponManager>())
        for (const auto& weapon : player.weapons)
            if (!weapon.empty() && !weapons->labels(weapon)) load_common_now("_common/" + weapon + ".igb");
    // The spawn has no counterpart in the original: the message objects keep
    // their state.
    const Messenger::PortOnly port_only(messenger_);
    Packet generate;
    if (beside) {
        generate.matrices.push_back(*beside);
    } else if (auto* points = get<PlayerPointManager>()) {
        if (const auto m = points->point_matrix(entrance_point, slot)) generate.matrices.push_back(*m);
    }
    messenger_.send(*this, "PLAYER", player.digimon, slot, "GENERATE", generate);
    Packet capsule;
    messenger_.send(*this, "PLAYER2", std::nullopt, slot, "GENESTAGE", capsule);
    Packet entry;
    messenger_.send(*this, "PLAYER", player.digimon, slot, "SQ_ENTR", entry);
    // funcPlayerStatusGenerate and funcPlayerStatusSet for this slot.
    for (const char* panel : {"i_stpnl01", "i_stpnl02", "i_stpnl03", "i_stpnl04", "i_stpnl05"}) {
        Packet at;
        parse_packet_arguments(kPanelAt[slot], at);
        messenger_.send(*this, "MODELCTRL", std::string_view(panel), slot, "GENERATE", at);
    }
    const std::pair<const char*, std::string> open[] = {
        {"i_stpnl01", "SQ_OPEN"}, {"i_stpnl02", player.digimon}, {"i_stpnl03", "SQ_OPENWN"}, {"i_stpnl04", "SQ_OPENWN"}, {"i_stpnl05", "SQ_WAIT"}};
    for (const auto& [panel, command] : open) {
        Packet none;
        messenger_.send(*this, "MODELCTRL", std::string_view(panel), slot, command, none);
    }
    // Its cursor on every floor map here (start.lua and the map recorder's
    // hit script, which give one to every joined player, do not run again).
    join_floor_maps(slot);
    return true;
}

void Engine::despawn_player(int slot) {
    // (0.2.6: its waiting staff ops end as moved; the relay sends them to
    // the engine the member is on.)
    drop_staff(slot);
    auto* sys = get<GameSystem>();
    auto* models = get<ModelCtrlManager>();
    const Messenger::PortOnly port_only(messenger_);
    // Its own window and scenes go with it (5.3).
    end_own_scenes(slot);
    // As the pits' PLAYER REMOVE (the player class hook closes an open quick
    // panel, the model releases its action, subcommands and timers).
    if (models)
        if (const auto* player = models->player(slot); player && player->generated) {
            Packet remove;
            messenger_.send(*this, "PLAYER", player->info_name, slot, "REMOVE", remove);
        }
    Packet arms;
    messenger_.send(*this, "PLAYERARMS", std::nullopt, slot, "REMOVE", arms);
    Packet panel;
    messenger_.send(*this, "NDMWPANEL", std::nullopt, slot, "REMOVE", panel);
    for (const char* hud : {"i_stpnl01", "i_stpnl02", "i_stpnl03", "i_stpnl04", "i_stpnl05"}) {
        Packet remove;
        messenger_.send(*this, "MODELCTRL", std::string_view(hud), slot, "REMOVE", remove);
    }
    Packet capsule;
    messenger_.send(*this, "MODELCTRL", "g_000bcaps", slot, "REMOVE", capsule);
    // (An item label of this player goes by itself: its owner no longer
    // answers, ModelCtrlManager::update_item_label.)
    if (sys) {
        sys->players[std::size_t(slot)].joined = false;
        sys->bit_chips[std::size_t(slot)] = {};
    }
    personal_[std::size_t(slot)].reset();
    online_.present &= std::uint8_t(~bit(slot));
    online_.equip_any &= online_.present;
    online_.kuzuhamon &= online_.present;
    online_.leaving &= std::uint8_t(~bit(slot));
}

void Engine::online_remove_player(int slot) {
    DW4_ENGINE_ENTRY(write);
    if (!online_.enabled || slot < 0 || slot > 3 || !(online_.present & bit(slot))) return;
    const detail::MxcsrGuard mxcsr;
    const OnlineRules before = online_;
    despawn_player(slot);
    membership_changed(before);
}

void Engine::online_mark_leaving(int slot) {
    DW4_ENGINE_ENTRY(write);
    // 6.5: from the LEAVE's tick until it applies, the slot plays the
    // neutral, connected pad, and pad_reader_slot hands its readers (an exit
    // prompt it owns, a window) the leader's pad, so the instance reaches the
    // membership-safe step the LEAVE waits for.
    if (!online_.enabled || slot < 0 || slot > 3 || !(online_.present & bit(slot)) || (online_.leaving & bit(slot))) return;
    online_.leaving |= bit(slot);
}

void Engine::online_intent(int slot, IntentKind kind, int argument) {
    DW4_ENGINE_ENTRY(write);
    (void)argument;
    if (!online_.enabled || slot < 0 || slot > 3 || !(online_.present & bit(slot))) return;
    const detail::MxcsrGuard mxcsr;
    if (kind == IntentKind::give_up) {
        // The defeated member forks off alone; in that copy nobody lives and
        // the stage's game over (end_g_000bcaps.lua) runs as in the original.
        online_split(bit(slot), ForkKind::give_up);
        apply_pending_fork();
        return;
    }
    // go_without: round S3 (boss and story mats).
}

bool Engine::online_split(std::uint8_t mask, ForkKind kind) {
    DW4_ENGINE_ENTRY(write);
    if (!online_.enabled) return true;
    const std::uint8_t present = online_.present;
    std::uint8_t leavers = mask & present;
    std::uint8_t stayers = present & std::uint8_t(~leavers);
    std::uint8_t alive = 0;
    if (const auto* models = get<ModelCtrlManager>())
        for (int s = 0; s < 4; ++s)
            if (const auto* player = models->player(s); player && player->generated && player->hp > 0) alive |= bit(s);
    // 6.7, the side rule: the dead travel with the living (not for HOME,
    // a server decision about accounts: exactly the mask leaves, 19.6.5).
    if (kind == ForkKind::give_up) {
        leavers &= std::uint8_t(~alive);
        stayers = present & std::uint8_t(~leavers);
    } else if (kind == ForkKind::home) {
    } else if (!(stayers & alive)) {
        leavers |= stayers;
        stayers = 0;
    } else if (!(leavers & alive)) {
        stayers |= leavers;
        leavers = 0;
    } else {
        stayers |= leavers & std::uint8_t(~alive);
        leavers &= alive;
    }
    if (!leavers) return false; // nobody continues the run
    if (!stayers) return true;  // everyone does: the original group move, no fork
    const std::uint8_t kept = kind == ForkKind::in_stage ? leavers : stayers;
    bool take = kept == leavers;
    bool decided = false;
    // The recorded side: named by the continuing side or by the side that
    // leaves the instance id (the relay's fork lists).
    const std::uint8_t child = kept == leavers ? stayers : leavers;
    // ForkSide::frame is the frame after the fork tick's step; a give-up, a
    // HOME and a GO fork between two steps (online_intent / online_home /
    // online_go before the step), one frame earlier than a fork inside the
    // step.
    const std::uint64_t at = kind == ForkKind::give_up || kind == ForkKind::home || kind == ForkKind::go ? frame_ + 1 : frame_;
    for (const auto& side : fork_sides_)
        if (side.frame == at && (side.leavers == leavers || side.leavers == child)) {
            take = side.leavers == leavers ? side.take_leavers : !side.take_leavers;
            decided = true;
            break;
        }
    if (!decided && split_identity_ >= 0 && split_identity_ < 4 && (present & bit(split_identity_)))
        take = (leavers & bit(split_identity_)) != 0;
    // This copy's side from now on; the other side's players are despawned
    // at the end of the step (finish_online_step).
    // (A second fork in the same step forks the side this copy took; the
    // despawns of both happen at the end of the step.)
    const std::uint8_t earlier = pending_fork_ ? pending_fork_->other : std::uint8_t(0);
    pending_fork_ = PendingFork{leavers, kept, std::uint8_t((take ? stayers : leavers) | earlier), child, kind == ForkKind::in_stage, take};
    online_.present = take ? leavers : stayers;
    online_.equip_any &= online_.present;
    online_.kuzuhamon &= online_.present;
    return take;
}

void Engine::set_barrier(const BarrierResult& barrier) {
    DW4_ENGINE_ENTRY(write);
    barrier_ = std::make_unique<BarrierResult>(barrier); // (values throughout: nothing shared with the caller)
}

bool Engine::redirect_pending_stage(std::string stage, int point, bool join_redirect) {
    DW4_ENGINE_ENTRY(write);
    // (M2, measured r71: anywhere from BARRIER_OK to the top of apply_barrier
    // this equals a NEXTSTAGE to that stage and point, bit for bit, solo and
    // for a parked guest of a group; the point is part of it. The target is
    // taken as named: the zone remap belongs to NEXTSTAGE.)
    if (!online_.enabled || pending_stage_.empty() || !barrier_ || stage.empty()) return false;
    if (join_redirect) {
        if (barrier_->decision != Decision::new_instance || pending_stage_ != "stagml11" || hub_stage(stage)) return false;
    } else if (barrier_->decision != Decision::dissolve) return false;
    request_stage(cross_in(stage));
    if (auto* points = get<PlayerPointManager>()) points->set_point_no(point);
    return true;
}

void Engine::apply_barrier() {
    if (!barrier_) return;
    const BarrierResult b = std::move(*barrier_);
    barrier_.reset();
    auto* sys = get<GameSystem>();
    if (!sys) return;
    // The room story first (8.5, 8.6): its merge into the engine's story and
    // the removal of the values the server dropped while the room owner was
    // away. Every member of the group applies the same bytes in this load
    // step, before the stage's load scripts read the flags and before the
    // snapshot, so a joiner gets the same state. (JOIN and CO_ARRIVE merge it
    // into the member's own fallback load.)
    // (pending_stage_ holds the barrier's target: a barrier into the training
    // field leaves flag 503 alone, 8.8.)
    // Round I1a (19.8.3, 19.30.4): the return home and a guest's NEW replace
    // the story subset instead (the own story, the host's), here at the top,
    // before the stage's scripts and the snapshot read it.
    if (b.story && !timed_run_.active()) {
        if (b.story_mode == StoryMode::replace) story::replace(flags_, sys->flag_folder, counters_, *b.story);
        else story::apply(flags_, sys->flag_folder, counters_, *b.story, b.dropped, pending_stage_);
    }
    auto rules = b.rules;
    rules.enabled = true;
    rules.leaving = 0;
    rules.boss_lock = false;
    // (0.2.6: the staff state follows the players, `origin` the old slot of
    // each new slot.)
    std::array<int, 4> origin{-1, -1, -1, -1};
    // (A co-arrival brings no staff state: 026_SECURITY_carry.md.)
    switch (b.decision) {
    case Decision::dissolve: {
        const int own = std::clamp(b.own_slot, 0, 3);
        const PersonalSession personal = personal_session(own);
        // Undead Yard records the killer's slot (COUNTER 3..6). In ML11
        // treasure02.lua adds only joined slots, and after DISSOLVE each
        // participant is alone in slot 0. Keep the whole floor's work,
        // including kills by members who left. The script still decides
        // the time, score, form and repeat reward for this character.
        if (stage_name_.starts_with("dngq2b") && pending_stage_ == "stagml11" && flag_on(377) &&
            flag_on(385) && counter(kDungeonCounter) == kQuestDungeons + 2) {
            std::int64_t kills = 0;
            for (int s = 0; s < 4; ++s) {
                const auto n = counter(3 + s);
                if (n < 0) {
                    kills = 0;
                    break;
                }
                kills += n;
            }
            counters_[3] = kills <= INT32_MAX ? std::int32_t(kills) : 0;
            for (int s = 1; s < 4; ++s) counters_[3 + s] = 0;
        }
        for (int s = 0; s < 4; ++s)
            if (s != own) {
                sys->players[std::size_t(s)] = GameSystem::PlayerSlot{};
                sys->bit_chips[std::size_t(s)] = {};
            }
        if (own != 0) {
            sys->players[0] = std::move(sys->players[std::size_t(own)]);
            sys->players[std::size_t(own)] = GameSystem::PlayerSlot{};
            sys->bit_chips[0] = std::move(sys->bit_chips[std::size_t(own)]);
            sys->bit_chips[std::size_t(own)] = {};
        }
        sys->players[0].joined = true;
        if (hub_stage(pending_stage_)) weapon_medals::release_orphans(sys->players[0]);
        take_personal(personal); // the member's own come back (3.7)
        // (A board quest comes home with the member, and its dungeon with it.)
        if (b.own_dungeon && !on_quest_dungeon()) take_own_dungeon(*b.own_dungeon);
        personal_ = {};
        split_identity_ = 0;
        rules.present = 1;
        origin[0] = own;
        break;
    }
    case Decision::new_instance: {
        std::array<GameSystem::PlayerSlot, 4> players{};
        std::array<GameSystem::BitChip, 4> chips{};
        std::array<std::optional<PersonalSession>, 4> personal{};
        for (int s = 0; s < 4; ++s) {
            const int to = b.slot_map[std::size_t(s)];
            if (to < 0 || to > 3 || !sys->players[std::size_t(s)].joined) continue;
            players[std::size_t(to)] = std::move(sys->players[std::size_t(s)]);
            chips[std::size_t(to)] = std::move(sys->bit_chips[std::size_t(s)]);
            personal[std::size_t(to)] = personal_[std::size_t(s)];
            origin[std::size_t(to)] = s;
        }
        for (const auto& [slot, carry] : b.co_arrivals) {
            if (slot < 0 || slot > 3) continue;
            if (players[std::size_t(slot)].joined ||
                !playable_forms::admissible(carry.slot, (rules.kuzuhamon & bit(slot)) != 0)) continue;
            players[std::size_t(slot)] = carry.slot;
            players[std::size_t(slot)].joined = true;
            chips[std::size_t(slot)] = carry.chip;
            personal[std::size_t(slot)] = carry.personal;
            origin[std::size_t(slot)] = -1;
        }
        // 3.6: slot 0 is occupied at a stage load.
        if (!players[0].joined)
            for (int s = 1; s < 4; ++s)
                if (players[std::size_t(s)].joined) {
                    std::swap(players[0], players[std::size_t(s)]);
                    std::swap(chips[0], chips[std::size_t(s)]);
                    std::swap(personal[0], personal[std::size_t(s)]);
                    std::swap(origin[0], origin[std::size_t(s)]);
                    // A missing co-arrival in slot 0 must never give its
                    // permission to the player moved into that slot.
                    const bool granted = (rules.kuzuhamon & bit(s)) != 0;
                    rules.kuzuhamon &= std::uint8_t(~(bit(0) | bit(s)));
                    if (granted) rules.kuzuhamon |= bit(0);
                    break;
                }
        sys->players = std::move(players);
        sys->bit_chips = std::move(chips);
        personal_ = std::move(personal);
        split_identity_ = std::clamp(b.own_slot, 0, 3);
        rules.present = 0;
        for (int s = 0; s < 4; ++s)
            if (sys->players[std::size_t(s)].joined) rules.present |= bit(s);
        // A guest enters the host's world: the dungeon of its own does not come
        // along, no more than its story does (3.7).
        if (b.story_mode == StoryMode::replace && !on_quest_dungeon()) take_dungeon(dungeon_number(pending_stage_), {});
        // The destination's start script builds its geometry from the merged
        // flags. Do not send model messages to the floor being unloaded.
        if (b.bridge && bridge_floor_mask(pending_stage_) && !(b.bridge & ~kBridgeMask)) {
            if (counter(kDungeonCounter) != 310) take_dungeon(310, {});
            merge_bridge_flags(*this, b.bridge);
        }
        break;
    }
    case Decision::join:
    case Decision::co_arrive:
        // The client drops this engine after the load step.
        return;
    }
    // 4.4 / 4.6: a new visit starts with the shared camera and the leash
    // when it has one member, with its own cameras and no leash otherwise.
    rules.player_cameras = 0;
    rules.leash_off = false;
    // (A co-arrival, origin -1, starts with no staff state: its waiting ops
    // came back to the relay as moved, 026_SECURITY_carry.md.)
    rules.staff = barrier_staff(origin, rules.present, b.story_mode == StoryMode::replace);
    online_ = rules;
    set_bonus_rates(rules.bonus);
    set_guest_level(rules.guest_level); // (the slots follow at the stage's GENERATE)
    end_exact_teleports(-1); // the old visit's target slots are no longer valid
    online_.equip_any &= online_.present;
    // (The stage's boxes were cleared with the module reset: every member's
    // box camera starts with SETBOXCAMERA's first run.)
    membership_changed(OnlineRules{});
    settle_personal();
}

void Engine::apply_room_story(const RoomStory& story) {
    DW4_ENGINE_ENTRY(write);
    flags_.clear();
    for (std::int32_t i = 0; i < std::int32_t(story.flags.size()); ++i)
        if (story.flags[std::size_t(i)]) flags_[i] = story.flags[std::size_t(i)];
    counters_.clear();
    for (std::int32_t i = 0; i < std::int32_t(story.counters.size()); ++i)
        if (story.counters[std::size_t(i)]) counters_[i] = story.counters[std::size_t(i)];
    if (auto* sys = get<GameSystem>()) {
        sys->flag_folder.clear();
        for (int i = 0; i < int(story.folder.size()); ++i)
            if (story.folder[std::size_t(i)]) sys->flag_folder[i] = story.folder[std::size_t(i)];
    }
}

// ---------------------------------------------------------------------------
// Bytes, replays, fingerprints
// ---------------------------------------------------------------------------
std::vector<std::uint8_t> Engine::snapshot_bytes(SnapshotForm form) const {
    if (!snapshot_) return {};
    return encode_snapshot(*snapshot_, form);
}

void Engine::set_replay(bool on) {
    DW4_ENGINE_ENTRY(write);
    replay_ = on;
    if (on) set_port_events(false);
}

std::uint64_t Engine::net_fingerprint() {
    Fnv h;
    h.value(fingerprint());
    if (!spawn_scripts_loaded_.empty()) {
        h.text("staff donors");
        for (const auto& name : spawn_scripts_loaded_) h.text(name);
        for (const auto& name : spawn_donors_) h.text(name);
    }
    {
        std::ostringstream random;
        random << fight::generator();
        h.text(random.str());
    }
    if (const auto* models = get<ModelCtrlManager>())
        for (std::uint32_t next = 0; const auto& ram : models->rams()) {
            const std::uint32_t place = next++;
            if (!ram->generated || !ram->node) continue;
            if (ram->item_table == 1 && ram->item_record <= 3 && ram->item_bits_rate != 100) h.value(ram->item_bits_rate);
            // (/spawn: only a marked monster, so a game without one hashes as before.)
            if (ram->staff_spawned) {
                h.value(place);
                h.value(ram->staff_spawned);
            }
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c) h.value(ram->node->matrix(r, c));
        }
    if (const auto* sound = get<SoundManager>()) h.value(sound->random_state());
    h.value(online_.enabled);
    h.value(online_.player_cameras);
    h.value(online_.leash_off);
    h.value(online_.scoped_scenes);
    h.value(online_.near_share);
    h.value(online_.present);
    h.value(online_.leaving);
    h.value(online_.boss_lock);
    if (online_.equip_any) h.value(online_.equip_any);
    if (online_.kuzuhamon) {
        h.value(online_.kuzuhamon);
        if (const auto* sys = get<GameSystem>()) {
            constexpr int form = extra_forms::kuzuhamon;
            for (const auto& p : sys->players) {
                h.value(playable_forms::granted(p));
                h.value(p.stats.species);
                h.value(p.base_level[form]);
                h.value(p.base_exp[form]);
                h.value(p.base_skill[form]);
                h.value(p.base_upcnt[form]);
            }
        }
    }
    if (const auto& rates = online_.bonus; rates != BonusRates{}) {
        h.value(rates.exp);
        h.value(rates.bits);
        h.value(rates.drop);
        h.value(rates.xdata);
        for (const auto chance : rates.color) h.value(chance);
        h.value(rates.mods);
        h.value(rates.mods_min);
        h.value(rates.party);
        h.value(rates.boss);
        h.value(rates.flags);
    }
    // (The level sync, only once there is an order or a capped slot, so a
    // session without one hashes as before. fingerprint() has HP, MP and the
    // own level alone: another scale would show only at the next hit.)
    if (const auto* sys = get<GameSystem>();
        !online_.guest_level.none() ||
        (sys && std::any_of(sys->players.begin(), sys->players.end(), [](const auto& p) { return p.stats.level_cap != 0; }))) {
        const auto& order = online_.guest_level;
        h.value(order.cap);
        h.value(order.grade);
        h.value(order.host);
        h.value(order.flags);
        if (sys)
            for (const auto& p : sys->players)
                for (const int v : {p.stats.level_cap, p.stats.grade_cap, p.max_hp, p.max_mp, p.stats.real_max_hp, p.stats.real_max_mp,
                                    p.stats.tsuyosa, p.stats.mamori})
                    h.value(v);
    }
    // (0.2.6, the GM tools: the staff state, only once there is one, so a
    // session without staff ops hashes as before.)
    if (const auto& staff = online_.staff; !staff.empty()) {
        h.value(staff.one_hit);
        h.value(staff.hp_switches());
        h.value(std::uint32_t(staff.pending.size()));
        for (const auto& op : staff.pending) {
            h.value(op.id);
            h.value(op.slot);
            h.value(op.op);
            for (const auto v : {op.a, op.b, op.c, op.d}) h.value(v);
            h.value(op.waited);
        }
        for (const auto& ring : staff.done) {
            h.value(std::uint32_t(ring.size()));
            for (const auto& d : ring) {
                h.value(d.id);
                h.value(d.op);
                h.value(d.result);
                h.value(d.where);
                h.value(d.value);
            }
        }
    }
    for (const auto& personal : personal_) {
        h.value(personal.has_value());
        if (!personal) continue;
        h.value(personal->gate_stage_name.has_value());
        if (personal->gate_stage_name) h.text(*personal->gate_stage_name);
        h.value(personal->gate_stage_no);
        for (const auto& [flag, value] : personal->flags) {
            h.value(flag);
            h.value(value);
        }
    }
    h.value(net_fingerprint_cameras(*this));
    h.value(session_context_hash());
    if (const auto& r = timed_run_; r.active()) {
        h.value(r.rules.id);
        h.value(r.rules.week);
        h.value(r.rules.seed);
        h.value(r.rules.enemies);
        h.value(std::uint8_t(r.rules.kind));
        h.value(r.rules.course);
        h.value(r.rules.cap);
        h.value(r.rules.players);
        h.value(r.rules.difficulty);
        h.value(std::uint8_t(r.phase));
        h.value(r.index);
        h.value(r.won);
        h.value(r.fallen);
        h.value(r.defeats);
        h.value(std::uint8_t(r.placed));
        h.value(std::uint8_t(r.invalid));
        h.value(std::uint8_t(r.cleared));
        h.value(r.falls);
        h.value(r.wait);
        for (const auto t : r.ticks) h.value(t);
        for (const auto t : r.leave) h.value(t);
    }
    if (const auto* sys = get<GameSystem>())
        if (const auto item = sys->flag_folder.find(11); item != sys->flag_folder.end()) h.value(item->second); // (the quest's item)
    // The members' own windows and scenes (5.3): their programs, pad and
    // layer switches, the copies made and the scoped demo works.
    if (const auto* windows = get<SubWindowManager>()) h.value(windows->own_windows_hash());
    h.value(scoped_pads_off_);
    h.value(own_window_hold_);
    h.value(own_scene_hold_);
    for (const auto& layers : scoped_layers_off_) {
        h.value(std::uint32_t(layers.size()));
        for (const auto& layer : layers) h.text(layer);
    }
    h.value(std::uint32_t(copies_made_.size()));
    h.value(std::uint32_t(demo_.running_unscoped()));
    h.value(std::uint32_t(demo_.running()));
    return h.h;
}

} // namespace dw4::engine
