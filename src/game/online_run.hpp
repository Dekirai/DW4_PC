#pragma once

// The game's online room session (docs/SEAMLESS.md 10, round S1): the
// command-line development login and room create / join, the relay
// connection with reconnects, and the session the main loop drives. The
// account and room UI of the title and F1 menu come in round S2; this is the
// path both build on.
//
//   --online-login NAME        the account (password: the remembered DPAPI token,
//                              else DW4_ONLINE_PASSWORD)
//   --online-create "NAME"     open a room (--online-max N, --online-difficulty N,
//                              --online-camera N, --online-light N)
//   --online-join CODE         join a room
// Release builds talk to the hard-coded server only; DW4_ONLINE_DEV builds
// may point at a loopback test server (server_config.hpp).
#include "online/api.hpp"
#include "online/character.hpp"
#include "online/engine_adapter.hpp"
#include "online/http.hpp"
#include "online/leave_combo.hpp"
#include "online/session.hpp"

#include "dw4/engine/port_events.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace dw4::game {

// DW4R2, the seamless protocol (the REST "protocol" too): 44 round S1, 45
// round S2 (the room story in BARRIER_OK, STORY / STORY_ACK, the story at
// game start; an S1 client in an S2 room would desynchronize at its first
// barrier, so the rooms of the two never mix), 46 round 63 (a member's
// status window, NPC talks and map recorders are its own and pause nothing,
// docs/SEAMLESS.md 5.3; a 45 client would pause its instance for them and
// desynchronize at the first menu), 47 rounds G-core and J, shipped together
// (G-core: flag 503 is story and merged at barriers, left alone at one into
// stag0001; the STORY_ACK reason queued; docs/SEAMLESS.md 8.8: a 46 client
// would not add 503 at a barrier where 47 clients do, and the instance would
// desynchronize. J: checkpoints - STATEHASH, CHECKPOINT, CHECKPOINT_BAD,
// CHECKPOINT_ASK, STATE_DATA codec 2, docs/SEAMLESS.md 6.13.7), 48 the READY
// check of a join from a checkpoint at its check tick (the donor's NETFP of
// T + 14 after an upload of T, wire::kReadyCheckTicks; a 47 joiner names the
// next multiple of 60 and a 47 donor never sends that NETFP, docs/SEAMLESS.md
// 6.13.5).
// 49 round I1a: the world without rooms (docs/SEAMLESS.md 19.18: member ids
// as u32, the settings block, BARRIER_OK's world part, HOME, INSTANCE_INFO,
// WORLD_NOTICE, MEMBER_INFO, INSTANCE_OP; ROOM and ROSTER retired). The
// world relay speaks only 49 (its floor is this number, 19.17.3).
// 50 round I1b (docs/SEAMLESS.md 19.25): the arrival prompt (PLAN, CHOICE,
// OPTIONS, BARRIER_WAIT 5), go along (OFFER, INTENT 4, JOIN_REQ kind go, the
// tick event GO, STATE's flag 16, HEADING's asked byte), REPORT and
// WORLD_NOTICE 13 / 14, and the snapshot version 44 (the stage snapshot keeps
// ActionManager's random WAITCHECK minimum: a 49 engine restored from a 50
// snapshot, or the reverse, would play its waits differently). The relay's
// floor is 50.
// 51 round det51 (docs/ANDROID.md "Determinism across platforms"): the
// simulation's math is dw4::sim on every platform (the original's MSL
// routines, the Gekko arithmetic, no contraction; the math self-test is the
// gate, online/cpu_gate.hpp) instead of the host's libm, so a PC and an
// Android device play the same instance. Nothing on the wire changed, but a
// 50 client (the host libm) and a 51 client part within a session (r25c's
// p5 at frame 38,540), so they never meet: the server's version gate and the
// relay's floor are 51, and a 50 client gets "Update required".
// 52 round pause loadout (the owner's decision 5a, with LAN protocol 45):
// START > Equipment > Weapon Slot is the Digi-Lab's loadout (SlotWindow in
// mode 0: "Equip Weapon Unit." / "Edit Slot" / "Remove Equipment", the
// Device Folder list with the swap between sockets, the weapon package
// loaded at once and journaled), in a member's own status window too; its
// later stages add the disks' Break and the Device Folder's quick equip.
// Nothing on the wire changed, but a 51 client walks the original's pause
// Weapon Slot (the reorder cursor) on the same sealed pads and would part
// from a 52 client at the first such menu: the server's version gate and
// the relay's floor are 52 (WorldProtocol.Version), and a 51 client gets
// "Update required". Release 0.2.3 (int-023) ships 52 together with tick
// layout 3 (tick_state.cpp): the checkpoint's models' section without the
// constant bytes the removed Data Overflow hitbox fields left in layout 2;
// a 51 client's checkpoint (layout 2) is refused in the header anyway.
// 53 release 0.2.4 (round fix-ows, docs/ROUND_FIX_OWS_NOTES.md): a member's
// own windows (the START menu's status window, NPC talks, map recorders)
// start their sounds again, as that member's own sounds, and SOUND PLAY's
// 50 ms repeat lock is one per member for them (`CURSOR_MOVE@0`). Nothing on
// the wire, in the tick layout (3) or in the snapshot changed, but the tick
// state of a 52 client (its own windows silent, one lock for the instance)
// differs from a 53 client's after the first own-window sound, which the
// relay counts as statehash mismatches and suspect checkpoints: the server's
// version gate and the relay's floor are 53, and a 52 client (0.2.3) gets
// "Update required". LAN keeps 45: no LAN session has own windows.
// 54 release 0.2.5 (int-025), with LAN protocol 46: two changes of what the
// simulation does with the same sealed pads; nothing on the wire, in the tick
// layout (3) or in the snapshot (44) changed. (1) The dungeon floor map
// (round fix-map, docs/ROUND_FIX_MAP_NOTES.md 8.2): the original's two map
// classes move `j_map<floor>` and open, place and close the `j_mapcur`
// cursors, a joiner gets his cursors and a leaver takes his own map along;
// a 53 client keeps the map at its origin and the cursors in SQ_WAIT, so the
// two part at the first floor map. (2) The start weapons (round weapon,
// docs/ROUND_WEAPON_NOTES.md 3): Break, Sell, Give and the bank's deposit
// ask GameSystem::device_may_leave; a 53 client refuses a start weapon's
// Break and Sell on the same presses. The server's version gate and the
// relay's floor are 54, and a 53 client (0.2.4) gets "Update required".
// 55 release 0.2.6 (int-026, step I-2: the numbers pinned before the lanes
// build on them; docs/SEAMLESS.md 6.3 "Round 026"): the in-game chat
// (CHAT_SEND 0x1F, CHAT 0x9D, CHAT_RESULT 0x9E; never in the sealed record),
// the GM tools (STAFF_OP 0x9F, STAFF_DONE 0x20, the tick event STAFF 8,
// JOIN_REQ kind 4), the join teleport (JOIN's spawn byte, OPTIONS' travel
// byte) and the snapshot 45 (the staff state and the applied-op ring). A 54
// client (0.2.5) gets "Update required". LAN 47 with it (weapon fusion and
// the loot boxes at the Appraisal Keeper, FUSION_LOOTBOX design 6.1; the
// snapshot 45 also carries each player slot's box number).
// 56: solo START, Power Socket cycling and the server-owned equipment override.
// 57 (0.2.9): admin teleport in STAFF and JOIN, timed bonuses in fresh
// BARRIER_OK and sealed ticks. Snapshot 47 also preserves active rates.
// 58 (0.2.10): party follow (PARTY_OP 7 and 9-12, FOLLOW 0xA0) and
// BARRIER_WAIT's flag 2. Nothing in the ticks changed: a 57 client still plays
// with a 58 one, and the relay admits both.
// 59 (0.3.0): the event rates of BARRIER_OK and the tick event BONUS have 24
// bytes (engine::BonusRates) and belong to the difficulty and the area of the
// stage group; the simulation follows them (snapshot 48). Item drops are never
// shuffled online (room_settings.hpp). Also the staff op 18 spawn (/spawn) with
// its result 9 not_here: an engine without it answers invalid and spawns
// nothing, so a group must never mix the two. And the level sync: the tick
// event LEVEL_CAP 10 and six bytes at the end of BARRIER_OK's world part
// (engine::GuestLevel). A 58 client gets "Update required".
// Protocol 60 adds independent per-seat form grants and progression.
// Protocol 59 cannot restore a checkpoint with the extra form.
// 61 (0.3.2): the frames of 60, another simulation (Engine::repairs): status
// effects end with their model, the last boss's mechas find the place they
// merge at, and no drop lies behind a barrier that only stops players. A 60
// client would part at the first of them and gets "Update required".
// 63 (0.4.0): up to four online characters per account, gestures
// (GESTURE 0x21, GESTURE_OF 0xA1), dungeon results (RUN_TOTALS 0x22,
// RUN_TOTALS_OF 0xA5) and a new simulation with shared play rules
// (Cheats::play_rules, the same for everybody online: the new fights, the
// game's windows at double speed, the services at a Security Hole) and the aim
// help's bit in a pad (pad_button::aim). Snapshot 49. An earlier client gets
// "Update required".
// 64 (0.5.0): the server chooses a character's run. A guest knows and accepts the host's rules before taking a seat.
// 65 (0.6.0): Ultimate and timed runs.
// 66: Randomizer quest counters and Ultimate boss and rare enemy state (snapshot 52).
// 67: repeat boat and train trips can lead straight to the destination.
// 68: shared Chaos and Custom rules, weekly modifiers and the public pace target.
inline constexpr std::uint32_t kOnlineProtocol = 68;

// The command line's world session (round I1a, docs/SEAMLESS.md 19.21):
// --online-login NAME --online-play [BOX] logs in from the test profile and
// presses Play; --online-camera / --online-light override the online
// preferences' settings for this run (test runs).
struct OnlineOptions {
    std::string user;
    bool play = false;
    int box = 1;
    std::optional<int> camera, light;
    std::optional<int> difficulty; // --online-difficulty N (development builds: every Game Start plays it)
    bool wanted() const { return !user.empty() && play; }
};

// The world session the game plays (the name stays from the rooms): the
// server, the login, the relay ticket of POST /world/enter, the own settings
// (the online preferences; the difficulty is chosen at the Game Start), the
// bound box. Every member's card keeps the own story (round G-core's net,
// 19.8.9): an engine in an instance holds the host's.
struct OnlineRoom {
    online::ServerEndpoint endpoint;
    std::string account, token, ticket;
    std::uint32_t member_id = 0;
    int relay_port = 52041;
    online::RoomSettings settings;
    int box = 1;                   // the box on the server (1-4) that is played, never a place of the card (0-3)
    std::int64_t character = 0;    // the number of its character (0: box 1 has none yet; its first save makes it)
    bool several = false;          // the account shows its boxes (characters_api::shows_boxes)
    std::int64_t first = 0;        // the number of box 1's character: an unsent save of 0.3.2 names none (0: nobody)
    std::optional<int> difficulty; // a test run's (OnlineOptions::difficulty)
    std::string role = "player";
    std::string default_visibility = "public";
};
// The blocking part before the game loop: gates, status, login, POST
// /world/enter. Nothing on failure (error says why, for the player).
std::optional<OnlineRoom> online_enter_world(online::HttpWorker& http, const OnlineOptions& options, std::uint64_t data_hash,
                                             const std::string& client_version, const std::filesystem::path& token_folder, std::string& error);
// The room of a lobby's Play (the title's online screens).
OnlineRoom world_from_entry(const online::api::WorldEntry& entry, const std::string& account, const std::string& token, int relay_port);

class OnlineRun {
public:
    OnlineRun(std::unique_ptr<online::HttpWorker> http, OnlineRoom room, online::EngineHooks hooks, std::uint64_t data_hash,
              std::uint32_t rate);
    // The online character (docs/SEAMLESS.md 9), blocking, before the
    // engine starts: GET /online-character into the virtual card in memory
    // (its crash-recovery copy `online_folder`/<account>/online_card.dat is
    // never read for play). The engine plays from character_card() (card B
    // absent). False with `error` when the server gave neither the character
    // nor 404, or a recovered save could not be settled (CharacterSync::settle).
    // Before it the other boxes' unsent saves get a few seconds to go up
    // (online/unsent_saves.hpp); what does not get through waits, and the
    // load goes on.
    bool load_character(const std::filesystem::path& online_folder, const std::string& client_version, std::string& error);
    online::CharacterSync* character() { return character_.get(); }
    bool take_earned_kuzuhamon() { return std::exchange(earned_kuzuhamon_, false); }
    // The card store of the online character (slot A the cache file). A
    // guest's store writes the account's own story into every used box (round
    // G-core: the save room's write never puts the owner's story on the card).
    save::CardStore character_card() const;
    // Called by pass() when a guest's own story changed since the last
    // character_card() (a 409's reload): the host gives the engine a new store.
    std::function<void()> card_story_changed;
    // Connects to the relay (blocking up to five seconds for the connection
    // and up to ten for the relay's answer: a newer connection of the same
    // account replaces one another PC holds in the room when the relay
    // answers, so the character loaded after it is the newest; round 59).
    bool connect(double now, std::string& error);
    // Every loop pass: network, catch-up, reconnects, the character's uploads.
    void pass(double now);
    // Own confirmed anomalies only. Never participates in saving or simulation.
    void report_integrity(int kind, std::int64_t expected, std::int64_t observed);
    // After every live step (instead of link().after_live_step()): the room's
    // modes and story at game_started (the session's confirmed room story,
    // handed to the link on the step that set game_started, SEAMLESS.md 8.5),
    // the character's play time, and its
    // automatic save at the barrier tick (the step that executed NEXTSTAGE:
    // the state the member carries into the next stage).
    // Round G-core (docs/SEAMLESS.md 8.8): no Game Start without the confirmed
    // room story. A Game Start (or Engine::common_rebuilt) that finds none holds
    // the next live step (Session::hold_for_story, "Loading the room story...")
    // until it comes; after 15 s without it the room is left ("The room story
    // did not arrive. Join the room again.").
    void after_live_step(double now);
    // Messages for the player (toasts): the closed call shop.
    std::vector<std::string> take_notices();
    // "Story: yours" / "Story: <host>'s, phase n, k key items" for the F1
    // Online tab (the visit's story owner, 19.8.4).
    std::string story_line() const;
    // The Game Start waits for the room story.
    bool story_held() const { return story_hold_since_ >= 0; }
    // The step's port events: card_written of the own slot on card A uploads
    // the box the save room wrote; new_character and character_called tell
    // the character the title's last choice before its Game Start.
    void port_events(const std::vector<engine::PortEvent>& events);
    // The session was closed by the relay, before the leaving save. When a
    // newer connection of this account (another PC) took its place, that save
    // stays pending in the card cache instead of overwriting what the other PC
    // goes on from - except when the server says that the other PC plays another
    // box: then nobody else writes this character, and it goes up. When the
    // relay opened another box than the one entered, nothing goes up.
    void relay_closed();
    // No upload of this run any more: another connection of the account plays this character, or its forms changed.
    void replaced();
    // The automatic save when the member leaves the room (also when the
    // server closed the session): the current state's record, then up to
    // `seconds` for the uploads to finish (what does not arrive stays pending
    // in the card cache for the next room entry). Once.
    void save_on_leave(double seconds = 8.0);
    online::Session& session() { return *session_; }
    online::GameEngineLink& link() { return link_; }
    const OnlineRoom& room() const { return room_; }
    // The local pad of each live step: true when B + X + START completed its hold.
    bool leave_combo(std::uint32_t buttons) { return combo_.update(buttons); }
    bool leave_prompt = false;
    // Leaves the room: the character's automatic save (waiting up to
    // `save_seconds` for the uploads), then BYE and the REST leave.
    void leave(double save_seconds = 8.0, const std::string& reason = {});
    // saves/online.log (online/net_log.hpp, round 62): opened for the
    // session, its first lines are the versions and protocols (the server's
    // come with its status); the session logs into it from here.
    void open_log(const std::filesystem::path& path, const std::string& client_version);
    const online::OnlineLog& log() const { return log_; }
    // One line of the host's for online.log (the rollback arena's figures).
    void note(const std::string& text) { log_.line("%s", text.c_str()); }
    // What the host loop did in one pass, for online.log (round 62 review:
    // with two games on one PC the rates of passes and pictures, vsync, the
    // display's rate, the frame limit and which window was in front decide
    // what each game's pads cost; none of it was in the log).
    struct HostFacts {
        bool window = false;    // a window exists (test runs without pictures have none)
        bool presented = false; // this pass swapped a picture
        float phase = -1;       // that picture's smooth motion place between two steps (0..1; -1: none, or smooth motion off)
        bool vsync = false;     // settings.ini vsync
        int swap_interval = 0;  // what the GL context reports (-1: adaptive)
        int fps_limit = 0;      // settings.ini fps_limit (0: off)
        double refresh_hz = 0;  // the window's display (0: unknown)
        bool focused = false, minimized = false, occluded = false, hidden = false;
    };
    // Once per pass of the host loop: a line when the settings or the window's
    // state change, and every ten seconds the rates of passes and pictures
    // (release 0.2.7: with smooth motion also the pictures' mean place between
    // two steps and the share drawn at a step's own time, which was all of a
    // group's before).
    void host_pass(double now, const HostFacts& facts);

private:
    void dispatch(std::uint64_t id, const online::HttpResponse& response, double now);
    online::api::IntegrityReports::Source integrity_source() const;
    void send_integrity();
    // The Game Start with the confirmed story (or the hold without one).
    void begin_game(double now);
    std::optional<engine::RoomStory> story_for_start(double now);
    void save_character(online::CharacterSync::Why why);
    // GM4b: the session's applied data ops of the own slot into the online character's named list (before every save).
    void take_staff_applied();
    void test_cut_at_park(double now); // DW4_ONLINE_TEST_CUT_AT_PARK (development builds, W7e)
    online::character_api::Context character_context() const;
    void send_other_boxes(const std::filesystem::path& online_folder);

    std::unique_ptr<online::HttpWorker> http_;
    std::unique_ptr<online::HttpWorker> unsent_http_; // send_other_boxes' own: a request that hangs holds up nothing else
    std::unique_ptr<online::HttpWorker> integrity_http_; // only created on a report, separate from saves and tickets
    online::api::IntegrityReports integrity_;
    std::int64_t integrity_character_ = 0; // the server's binding at entry or a later reconnect
    bool integrity_busy_ = false;
    online::api::IntegrityReports::Clock::time_point link_sample_at_{};
    OnlineRoom room_;
    std::uint64_t data_hash_ = 0;
    std::function<engine::Engine&()> engine_;
    online::GameEngineLink link_;
    std::unique_ptr<online::Session> session_;
    std::unique_ptr<online::CharacterSync> character_;
    std::string client_version_;
    online::LeaveCombo combo_;
    std::uint64_t ticket_request_ = 0;
    std::uint64_t status_request_ = 0; // the server's status for the log
    online::OnlineLog log_;
    struct HostWindow {
        double since = -1, last = -1, longest = 0;
        std::uint64_t passes = 0, presents = 0;
        std::uint64_t phased = 0, at_step = 0; // pictures with smooth motion; those at a step's own time (phase 0)
        double phase_sum = 0;
    } host_window_;
    std::optional<HostFacts> host_logged_; // the settings and window state of the last lines
    double next_reconnect_ = 0;
    std::string visit_end_;       // why the server wants no reconnect ("": it does): the next pass leaves
    bool close_judged_ = false;   // relay_closed has decided about this end
    double story_hold_since_ = -1;     // the Game Start waits for the room story since then (-1: no hold)
    double story_ignore_until_ = 0;    // DW4_ONLINE_TEST_STORY_DELAY (dev builds, G7): the story counts from then (set at the first Game Start)
    int callshop_seen_ = 0;            // Engine::callshop_refused already told
    mutable std::optional<save::StoryBytes> handed_story_; // the own story of the last character_card() (a guest's)
    std::optional<std::uint32_t> own_story_fed_;           // the session's own confirmed revision given to the character
    std::vector<std::string> notices_;
    void save_at_barrier();       // the stage change's save, once per NEXTSTAGE
    bool pending_before_ = false; // the last live step (or the parked session) had a NEXTSTAGE pending
    bool saved_on_leave_ = false;
    bool earned_kuzuhamon_ = false;
    bool left_ = false;
    double test_cut_park_ = 0;    // DW4_ONLINE_TEST_CUT_AT_PARK (development builds, W7e): seconds the link stays cut
    bool test_cut_done_ = false;
    bool test_cut_at_answer_ = false; // DW4_ONLINE_TEST_CUT_AT_ANSWER: the cut waits for the barrier's answer and loses it (W7f)
};

} // namespace dw4::game
