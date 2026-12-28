#pragma once

// Test driver (not part of the game): --online-script FILE plays this
// machine's pad in a scripted online room run (tools/online_test, the
// scenarios of docs/SEAMLESS.md 16). The file is a list of steps; each step
// is an action that runs until all of its conditions hold, then the next one
// starts:
//
//   ACTION [ARGS] [until COND[,COND...] [or COND[,COND...]]...] [fail COND[,COND...]]
//
// (the step ends when every condition of one group holds; a fail condition
// that holds while the step runs prints "online-script: FAIL ...", which
// tools/online_test counts as a failed check; '#' at a line's start or after
// a blank begins a comment, inside a word it is part of it: n_digilfm#1)
//
//   campaign            the story bot (src/game/campaign.cpp; it plays slot 0,
//                       so only while this member is slot 0)
//   errand ACTION [STAGE] one step of the story bot instead of its
//                       objectives (CampaignBot::set_errand; slot 0 too):
//                       "talk:n_digilfm#1" walks up to that model's talk box
//                       the way the campaign does, presses A, moves the
//                       messages on and answers choices with their first
//                       entry; in STAGE (default: the step's stage)
//   idle                no input
//   gate MAT N          onto a lobby gate mat, N times down in its menu, A
//   talk                A now and then while this member's player has no
//                       control (talk windows, messages)
//   goto X Z [R]        walk to within R (4) of (X, Z) over the stage collision
//   route X,Z X,Z ...   walk the waypoints one after the other, striking the
//                       enemies that come within 15 units
//   follow [D]          stay within D (40) of the nearest other present member
//   mat NAME [yes|no [N]] walk onto the mat and stay there; an exit prompt
//                       that asks this member is answered (default yes; with
//                       N the prompt's owner waits until N present members
//                       stand on the mat), other windows are confirmed
//   explore MAT [yes|no] play through the stage to the mat (ExploreBot,
//                       striking the enemies that come near), answering an
//                       exit prompt that asks this member as "mat"
//   fight [X Z R]       attack the nearest living enemy (within R of (X, Z))
//   fight X Z R ranged  shoot from further away, pointing the stick 5 degrees off target
//   wander X Z R        walk between points within R of (X, Z), fighting
//                       enemies that come near
//   loot X Z R          wander, and pick up what lies within 60 units: over
//                       a device A until it is in the Device Folder, Bits and
//                       X-Data by walking over them; a drop out of reach is
//                       left after 10 seconds
//   die                 walk into the nearest enemy without guarding or
//                       attacking
//   hold BUTTONS [N]    hold BUTTONS (A+B+X+START, '+'-joined) for N frames
//   press BUTTONS       one press (6 frames)
//   mash BUTTONS        BUTTONS down on every other frame (X: a jump again as
//                       soon as the player lands; TR4)
//   giveup              hold START while defeated (give up, SEAMLESS.md 5)
//   disk RECORD         use a disk of the L panel (8: the Gate Disk)
//   menu [close]        open the status window with START (this member's
//                       own, docs/SEAMLESS.md 5.3; in a hub stage START opens
//                       the original shared window: wait for it with
//                       window=1, menu=1 never holds there); "close": B until
//                       it is shut
//   browse              inside the status window: DOWN, A, B by turns every
//                       90 frames from the 60th on (its pages one after the other)
//   talkto MODEL[#N]    walk up to the NPC or map recorder (striking the
//                       enemies that come within 15 units on the way), strike
//                       it (A) and page through the talk this starts with A
//   log TEXT            one trace line
//   remove NAME         the Instance page's *Remove* (round I1b): INSTANCE_OP
//                       remove of the member called NAME (the host or staff;
//                       once, then the step ends)
//   report NAME REASON  the player card's *Report* about NAME with a reason of
//                       the fixed list (griefing, cheating, name, other, and
//                       since 0.2.6 chat: "Offensive chat"; once)
//   chat LINE           the rest of the line typed into the chat box and
//                       sent (Enter) through the session, once: a channel
//                       prefix, a whisper or a "/command" as a player types it
//   type LINE           the keys a player presses (CH4): the chat key, one
//                       character every 6 frames, Enter, through the chat
//                       box's own event path (the line is open meanwhile, so
//                       this machine's pads are neutral, as a typing player's;
//                       no pad of the script either); ends after the Enter
//   party OP [NAME]     release 0.2.6's small party through the session, once:
//                       invite NAME (PARTY_OP by name), card NAME (by member id,
//                       as the player card), accept / decline (the shown invite),
//                       leave, promote NAME, remove NAME (a row); protocol 58:
//                       follow / stay (the popup's answer, sent once it takes
//                       one), join [NAME] (the page's Join; without a name the
//                       leader), cancelfollow
//   f1 loading original|fast
//   f1 preset original|modernized
//                       F1's Loading row or preset as the menu applies it
//                       (F1Actions), once; the trace line says whether the
//                       running engine's rules (load timing, randomizer,
//                       rebalancing) changed (scenario FA2)
//   shop PROGRAM        (development builds) the shop window PROGRAM
//                       (CNOS: the Appraisal Keeper) for this member's
//                       player, as the shopkeeper's talk opens it, once,
//                       while it plays its stage alone; then the step ends
//   setflag N [V]       the engine's flag N set to V (1), once (development
//                       builds only: a story value the session then reports,
//                       W10c's removed client that keeps writing)
//   goalong [STAGE]     round I1b (19.30.6): A on the newest open go-along
//                       offer's row (with STAGE: the newest whose entrants
//                       are in STAGE), as the *Instance* page's box does,
//                       once the row is not greyed (right after a barrier
//                       the client may not go yet: the press waits)
//   cancelgo            A on the own waiting row (the withdraw)
//   closeoffer          B in the box on the newest offer (no further notice)
//   goalong closed      (development builds) INTENT 4 for the newest closed
//                       offer whose line still shows, as a request that
//                       crossed the close (the relay answers *go refused*)
//   goback              B on a held GO barrier's loading screen once its line
//                       offers it (*B: Back to the lobby*, round I1b)
//   testhook defeat     (development builds, a test relay) a
//   testhook busy N     TEST event in the own sealed stage group: this
//   testhook mat NAME   member's player falls / the group is neither
//                       membership-safe nor joinable for N ticks / this
//                       member's player stands on the mat NAME (matz02;
//                       asked while it has control), the stand-in for a
//                       floor the test characters do not survive (once)
//   shot NAME           a screenshot of this frame's picture, NAME.bmp beside
//                       --screenshot's file (the ghost figures' look,
//                       docs/SEAMLESS.md 12; a run without --screenshot
//                       takes none)
//
//   COND: stage=NAME  present=N  present>=N  present<=N  frames>=N  dead
//         alive  control  apart>D  near<D  asked  mode=NAME  partnerdead
//         slot=N  sealed>=N (ticks of this visit executed as sealed)
//         time>=S (seconds since the start)  prompt=0|1  asking=N (-1: none)
//         onmat:NAME>=N (present members on the mat)  onme:NAME  offme:NAME
//         stagechange (the stage differs from the one the step began in)
//         flag:N=V (the engine's flag N, an absent flag counts as 0)
//         epoch>=S (the system clock, seconds since 1970: tools/online_test
//         writes @N as its scenario start + N)  answered>=N (exit prompt
//         answers given in this step)  hp<=N (this member's HP)
//         level>=N (this member's own character's level)
//         found>=N (weapons, Cores and Boards this member picked up since
//         the step began, or the first of several loot steps in a row)
//         xdata>=N (this member's X-Data)
//         ghosts>=N (ghost figures this machine shows: other room members
//         in this hub stage, docs/SEAMLESS.md 12; a figure fading out
//         counts)  figures>=N (those of them that stay, without the ones
//         fading out: the relay's choice, 19.13's cap)
//         roomflag:N=V (flag N of the room story this machine holds as
//         confirmed, docs/SEAMLESS.md 8.3: the server's newest it was sent,
//         ahead of the engine until the next barrier; 0 without one)
//         key:N=V (the engine's key item N, the common flag folder; round
//         G-core)  difficulty=N (the engine's difficulty, 0-2)
//         menu=0|1 (this member's own status window is open, 5.3)
//         window=0|1 (the original shared window is open: a hub stage's
//         status window or a shop)
//         menus=N (present members with their own window open)
//         talking=0|1 (this member's own talk or map recorder runs)
//         scenes=N (present members in their own talk)
//         lost>=N (HP this member lost since the step began)
//         enemy<N (a living enemy within N units of this member)
//         offers>=N (open go-along offers on this member's page, round I1b)
//         notices>=N (go-along notices on screen now)
//         go=NAME (the own go-along request: none, asked, waiting, boss,
//         stamped, going)  offerstage=NAME (the newest open offer's stage)
//         goback=0|1 (a held GO barrier offers B: Back to the lobby)
//         follow=NAME (protocol 58: none; offer, the popup shows and takes an
//         answer; the own request: waiting, boss, menu, leaving, joining, full, defeated)
//         waited>=S (seconds since this step began, the wall clock: also
//         counts while a barrier is held, where frames do not)
//
// Without "until", hold / press / log / shot end by themselves, goto and route when
// the goal is reached, and the others never end. Every step start, exit prompt change and stage change is traced
// ("online-script: ..."). The driver only reads the engine (the instance's
// state, the same on every member's machine) and the session's facts, and
// writes only this machine's pad, which the session sends like any input; what
// depart, shop and setflag change besides is handed to the host (Output::write).
#include "address_key.hpp"
#include "campaign.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/online_story.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game {

struct OnlineScriptFacts {
    int frame = 0;               // the host's frame
    int own_slot = 0;            // this member's instance slot
    std::uint8_t present = 1;    // present slots of the instance
    std::string mode = "offline"; // the session mode (session.hpp mode_name)
    std::uint32_t tick = 0;      // the next tick of the visit
    const engine::RoomStory* room_story = nullptr; // the session's confirmed room story (none yet: nullptr)
    int ghosts = 0;              // ghost figures shown (GhostFigures::shown, presentation)
    int figures = 0;             // of them staying, not fading out (GhostFigures::staying)
    std::string follow = "none"; // party follow: the popup or the own request (the condition follow=)
    int members = 0;             // the members INSTANCE_INFO lists, oneself included (0 at home; round I1b)
    // Round I1b's go along (the session's view): open offers, notices on
    // screen, the newest open offer (0: none) and its stage, the own request.
    int offers = 0, notices = 0;
    std::uint16_t newest_offer = 0;
    std::string offer_stage;
    std::vector<std::pair<std::uint16_t, std::string>> open_offers; // newest first: id, stage
    std::string go = "none";
    std::uint16_t closing_offer = 0; // the newest closed offer whose line still shows (its 3 s)
    bool go_back = false;            // a held GO barrier offers B: Back to the lobby (its line after 10 s)
    bool go_ready = false;           // A on the newest open offer's row would go now (the row is not greyed)
    // The session holds a barrier (parked: no step runs). The host calls
    // update() once a frame then too: the conditions are checked, and of the
    // actions only goback acts (B on a held GO barrier's loading screen).
    bool parked = false;
};

// A scripted player that walks and does not get anywhere (its goal behind a
// wall with no way found, a ledge the route leads along) stood there until its
// scenario's time was over. After kStuckFrames within kStuckRange of one place
// it walks off to one side for a moment, to the other side the next time, and
// further each time it is held up near the same place.
class WalkDetour {
public:
    static constexpr int kStuckFrames = 240;
    static constexpr float kStuckRange = 5.0f;
    // Called for every frame that wants to walk: the turn off the goal's
    // direction in degrees while it takes a detour, 0 otherwise.
    float update(float x, float z, int frame);
    bool ended() const { return ended_; } // (this update's: the detour is over, a route is planned anew)

private:
    float at_x_ = 1e9f, at_z_ = 1e9f;     // the place it is timed at
    float held_x_ = 1e9f, held_z_ = 1e9f; // where it was held up the last time
    int since_ = 0, last_ = -1000, until_ = 0, tries_ = 0;
    float turn_ = 0;
    bool ended_ = false;
};

// The straight way between two places comes near an exit's mat. A detour never
// takes such a way: the exit's prompt or the next stage is none of its step's.
bool walk_meets_exit(std::span<const engine::MatCtrlManager::MatBox> mats, float x0, float z0, float x1, float z1);

class OnlineScript {
public:
    struct Output {
        std::uint32_t buttons{};
        std::uint32_t push{};  // pad_direction bits that push the main stick fully
        bool walk{};
        float x{}, z{};
        float reach{4.0f};
        std::string shot; // a "shot" step ended in this update: its name
        std::string op;   // an operation of this update: "remove NAME", "report NAME REASON", "chat LINE", "party OP [NAME]" (the session's) or "f1 ROW CHOICE"
        // Round I1b: the box's answers (applied by the host as the UI's).
        std::uint16_t go_along{};
        bool go_cancel{};
        std::uint16_t go_close{};
        // Development builds' hooks (the host sends them): INTENT 4 for a
        // closed offer ("goalong closed"), a TEST event asked of the relay
        // ("testhook": hook 1 defeat, 2 busy, value).
        std::uint16_t go_along_raw{};
        std::uint8_t test_hook{};
        int test_value{};
        bool go_back{}; // B on the held GO barrier's loading screen (goback)
        // type LINE: this update's key for the chat box (the host sends it as
        // the SDL event a key press makes): the chat key, a character, Enter.
        bool type_open{};
        std::string type_text;
        bool type_enter{};
        // What a depart, shop or setflag step changes in the engine outside
        // the pads (development builds only, once a step). The script itself
        // only reads: the host runs this where its other writes into the
        // engine go, at a confirmed state and before the next step (today
        // right after update(); docs/ROLLBACK_D1.md). It reads the engine's
        // time when it runs, not when the script asked for it.
        std::function<void(engine::Engine&)> write;
    };
    struct Condition {
        std::string key, op, text;
        double value{};
    };
    struct Step {
        std::string action;
        std::vector<std::string> args;
        std::vector<std::vector<Condition>> until; // groups joined by "or"
        std::vector<Condition> fail;                // "fail COND,...": none of them may hold while the step runs
        int line{};
    };
    // type LINE's keys (CH4): at the step's first update the chat key, then
    // one character every kTypeEvery updates, then Enter; the step ends at
    // type_frames (one update after the Enter).
    static constexpr int kTypeEvery = 6;
    struct TypeKey {
        bool open{};
        std::string text;
        bool enter{};
    };
    static TypeKey type_key(std::string_view line, int step_frame);
    static int type_frames(std::string_view line);
    bool load(const std::filesystem::path& file, std::string& error);
    bool active() const { return !steps_.empty(); }
    // Where the online character lies on its card (CampaignBot::set_card_place).
    void set_card_place(int place) { card_place_ = place; }
    bool finished() const { return cursor_ >= steps_.size(); }
    const std::vector<Step>& steps() const { return steps_; }
    // The names load() accepts (an unknown action or condition fails the load).
    static bool known_action(std::string_view name);
    static bool known_condition(std::string_view key);
    Output update(engine::Engine& engine, const OnlineScriptFacts& facts);

private:
    bool holds(engine::Engine& engine, const OnlineScriptFacts& facts, const Condition& c) const;
    Output act(engine::Engine& engine, const OnlineScriptFacts& facts, const Step& step);
    // `direct`: straight at (x, z) without a planned route (the route action's
    // waypoints are known walkable).
    bool walk_to(engine::Engine& engine, const engine::ModelCtrlManager::ModelRam& player, float x, float z, float close, int frame,
                 Output& out, bool direct = false, bool detours = true);
    void trace_prompt(engine::Engine& engine, const OnlineScriptFacts& facts);

    std::vector<Step> steps_;
    std::size_t cursor_ = 0;
    int step_frames_ = 0;       // live steps since the step began
    bool step_started_ = false;
    std::uint32_t sealed_ticks_ = 0;
    std::string last_stage_;
    std::string traced_prompt_;
    std::unique_ptr<CampaignBot> campaign_;
    int card_place_ = 0;
    std::unique_ptr<ExploreBot> explorer_;
    // The route of goto / mat / wander.
    std::vector<engine::Vec3f> route_;
    std::size_t route_next_ = 0;
    engine::Vec3f route_goal_{1e9f, 0, 1e9f};
    int route_frame_ = -100000;
    WalkDetour detour_;
    int wander_index_ = 0;
    AddressMark loot_; // loot: the drop it walks to, since when; the ones it gave up
    int loot_frame_{};
    std::vector<AddressMark> loot_left_;
    int step_equipment_{}; // weapons, Cores and Boards held when the step (or a row of loot steps) began
    std::size_t waypoint_ = 0;  // the route action's next waypoint
    bool departed_ = false;     // the depart action posted its departure
    bool shop_sent_ = false;    // shop: the window was posted (once per step)
    bool op_sent_ = false;      // remove / report: the request went (once per step)
    bool flag_set_ = false;     // setflag: the flag was set (once per step)
    bool step_reached_ = false; // goto / route: the goal reached (the step ends without "until")
    std::string step_stage_;    // the stage the step began in (stagechange)
    bool failed_ = false;       // a fail condition of this step held (traced once)
    int menu_at_ = -1;          // the gate action: the frame the menu came up
    int step_hp_ = 0;           // this member's HP when the step began (lost)
    // talkto: where this member stood when it first came within 12 units of
    // the model (the free side to back off to).
    engine::Vec3f talk_from_{};
    bool talk_from_set_ = false;
    // The route action: where this member stood 40 frames ago, held up.
    engine::Vec3f stuck_at_{};
    int stuck_frame_ = -1000;
    bool stuck_ = false;
    // Prompt answers: the frame the current press sequence began.
    int answer_at_ = -1000;
    int answers_ = 0;           // prompt answers given in this step
    // The disk action: the disk's row, the rows above it, its start.
    int disk_line_ = -1, disk_ups_ = 0, disk_at_ = 0, disk_dir_ = 1;
    std::chrono::steady_clock::time_point started_ = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point step_wall_ = std::chrono::steady_clock::now(); // (waited)
};

} // namespace dw4::game
