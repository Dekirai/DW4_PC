#pragma once

// Gestures: the players of the running engine. Who shows which gesture since
// when, when it ends, and the poses the picture shows instead of the
// simulated ones.
//
// Drawing only: the simulation's Digimon stands (SQ_WAIT) all the while. This
// class reads the engine after a step and gives Engine::render the poses as a
// parameter; it never writes the engine, and nothing of it is in a save, a
// snapshot, a tick state, a hash or a sealed input. A run with gestures must
// have the same fingerprints as the same run without.
//
// The end is the simulation's: every machine looks at the figure after every
// step, so in a field the gesture ends at the same tick everywhere without a
// message.
//
// Sending and receiving the instance's gestures is not here: take_outgoing()
// and apply_remote() are the two ends for it (gesture_link.hpp ties them to
// the online session and to a LAN game).
#include "gesture_table.hpp"

#include "dw4/engine/engine.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace dw4::game {

class GhostFigures;

// Where the game is; the host sets it every pass before the steps.
struct GesturePlace {
    bool lobby = false;       // a hub stage (is_hub_stage): the lobby-only rows are allowed
    bool limited = false;     // online or LAN: 3 at once, then one every 3 seconds
    int lead = 0;             // a start lies this many steps ahead (kGestureLead while others are in the instance)
    std::uint8_t local = 0xF; // a bit per slot played at this machine
    bool show_others = true;  // [gestures] show_others (the other slots only)
    bool online = false;      // relay messages can carry another player's extras
    bool extras = false;      // the relay grants permission to start extras here
    bool operator==(const GesturePlace&) const = default;
};

enum class GestureAnswer : std::uint8_t {
    accepted,   // it starts once the figure stands
    stopped,    // the same staying gesture again: it ends
    unknown,    // no such gesture
    locked,     // online boosters only
    lobby_only,
    wait,       // too many in a short time (wait_left)
    no_figure,  // no player of this machine in that slot
    extra_form, // the extra form is active: it has a playback of its own and no gestures
};

// One player's figure after a step, read from the engine.
struct GestureStanding {
    bool present = false;            // joined, generated and shown by its action switch
    std::string sequence;            // ModelRam::seq_name
    std::uint32_t serial = 0;        // ModelRam::sequence_serial
    std::uint32_t life = 0;          // ModelRam::life
    std::uint64_t load = 0;          // the stage load's serial
    std::uint64_t frame = 0;         // Engine::frame (it jumps when a state is loaded)
    bool control = false;            // control given, no talk, scene or window of this player
    bool panel = false;              // a quick panel is open
    bool alive = false;
    int species = -1;
    std::string weapon;              // POWERSOCKETNAME[0]: a D-pad weapon change starts no sequence
    std::string idle_clip;           // the clip the simulation plays (the weapon's class)
};
GestureStanding gesture_standing(engine::Engine& engine, int slot);
// Whether that player may open the wheel now, as far as the game decides it:
// he stands or walks, is alive, has control, no panel, window, scene or
// question is up and no stage loads. (Menus, typing, the free camera and a
// catch-up are the host's to add.)
bool gesture_wheel_allowed(const GestureStanding& standing);

class Gestures {
public:
    static constexpr int kRequestSteps = 60;       // a request waits this long for the figure to stand
    static constexpr int kBurst = 3;               // GesturePlace::limited: this many at once ...
    static constexpr double kRefillSeconds = 3.0;  // ... then one more each time these are over

    // `figures` reads and keeps the forms' packages (GhostFigures::gesture_form).
    explicit Gestures(GhostFigures& figures);
    ~Gestures();
    Gestures(const Gestures&) = delete;
    Gestures& operator=(const Gestures&) = delete;

    void set_place(const GesturePlace& place);

    // ---- This machine's players
    GestureAnswer request(int slot, int id, double now);
    void stop(int slot);
    // Seconds until the next one may start (0: now).
    double wait_left(double now) const;
    // A line for the player, once ("Stand still to use a gesture.").
    std::optional<std::string> take_note();

    // ---- The other members of the instance
    std::vector<GestureMessage> take_outgoing(); // starts and stops of the local players since the last call
    // A member's message. A step still to come is waited for (only the newest
    // message of a slot is kept); a past one starts in its middle, unless the
    // figure left SQ_WAIT since then or the gesture is over already. The same
    // start again (after a lost connection, a lifted block) leaves what it
    // shows as it is.
    void apply_remote(const GestureMessage& message);

    // ---- After every simulation step
    // `tick`: the step's number, the same on every machine of an instance
    // (offline: Engine::frame()). Every step, also of a catch-up, or a short
    // walk is missed; a frame() that does not follow the last one drops what
    // shows. With rollback only confirmed steps may come here: a predicted
    // one would end a gesture that goes on.
    void after_step(engine::Engine& engine, std::uint64_t tick, double now);
    // ... one slot from a given standing (after_step calls it for all four; tests).
    void step(int slot, const GestureStanding& standing, std::uint64_t tick, double now);
    // Everything goes at once: a loaded state, another engine, a new session.
    // Nobody is told (the online session tells the others itself when its
    // engine is replaced).
    void clear();

    // ---- The picture
    // The poses for Engine::render at the last step's tick; nullptr while no
    // gesture shows (render then takes its usual way). Valid until the next
    // call. Asks for the forms' packages and works on their floor curves, a
    // few poses a call.
    const engine::PictureOverrides* overrides(engine::Engine& engine);
    // Ends the picture before a possible restore. The next one must find
    // the engine's skeletons and hidden weapon parts again.
    void drop_picture();
    // What the slot's figure shows (the lobby's presence, the pages); nothing
    // any more once it is on its way back to the idle.
    GestureShown shown(int slot) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dw4::game
