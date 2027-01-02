#pragma once

// Seamless online co-op, the engine side (docs/SEAMLESS.md sections 3.7, 6.5,
// 6.7, 7). Everything here only acts while Engine::online().enabled (or a
// nonzero camera mask): with the defaults below the engine is the original
// game, bit for bit (det.sh, the story runs and the save state suite prove it
// in every round).
//
// This header holds the plain value types the engine keeps (it is included by
// engine.hpp). The types that carry a GameSystem player slot (PlayerCarry,
// BarrierResult) and their byte layouts are in online_membership.hpp.

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::engine {

class Engine;

// Release 0.2.6, the GM tools (026_GM_design.md 3.1, 4, 5; 026_PLAN.md 1.2):
// a staff operation as the STAFF tick event (8) carries it: the server's op
// id (gm_ops.id), the target slot, the op and four arguments.
//   1 give device    a kind (0 weapon, 1 Core = armor1, 2 Board = armor2,
//                    3 chip = abChip; ItemDevice::type), b record, c +N (the
//                    value, 0-1000, kinds 0-2), d Mods (the rank, 0-5, kinds
//                    0-1): into the Device Folder (< 36), else the bank
//                    (< 96), else full
//   2 give disk      a record (conItem 0-11), b count (1-9): the count + b,
//                    at most 9 (already 9: full)
//   3 give key item  a record (impItem): its FLAGFOLDER entry in the
//                    target's own story, the one its record carries: slot
//                    0's is the common FLAGFOLDER (as the pickup sets it;
//                    online the instance's story), a slot 1-3 (a guest)
//                    its BASE_FLAGFOLDER, never the host's story
//   4 set bits       a amount, b which (0 bits, 1 bank bits, 2 X-Data), c 0
//                    set to a, 1 add a (signed): within 0-9,999,999 (X-Data
//                    0-9,999)
//   5 set level      a level 1-999, b form (0-15, 16 the extra form, -1 the
//                    current one; a form not reached: invalid), c 0 the owner's rule, 1 now: the
//                    EXP set to the level's start; lower: the level at once,
//                    skills down to its limit, the status again; higher: the
//                    level-up at the next K.O. (now: at once, the game's
//                    panel). Waits on the current form while the player is
//                    not ready or at 0 HP
//   6 heal           HP and MP full (cheat_refill); presence op
//   7 card           a card 0-49: owned (cheat_all_cards for one row)
//   8 form           a species 0-15: reached (cheat_form, SETSHINKA); never
//                    the extra form, which only the server's grant brings
//   9 drop           a table id (GameSystem::item_tables: 0 conItem ..
//                    6 abChip), b record, c count 1-5: an enemy drop's
//                    FIND_SPACE + GENERATE in front of the slot's player
//                    (place_next_to, front first); no free item: no_space;
//                    presence op
//   10 teleport      a target slot: the slot's player next to the target's
//                    (place_next_to, SETMATRIX); the target not present:
//                    gone; waits while either is not join_spawn_ready;
//                    presence op
//   11 one-hit       a 1 on, 0 off: the slot's bit (026_GM_design.md 4); on
//   12 God           only while the slot's player is alone (present or
//                    leaving: one slot), else not_alone; a second member
//                    clears both masks in that step (staff_alone_rule), a
//                    barrier keeps them while the player stays alone, the
//                    return home clears them; "on" is a presence op
//                    without the player-model check; "off" never expires
//                    and needs no staff-safe moment (it only clears the
//                    bit; it keeps its place in the slot's queue)
//   13 skill         a form (0-16, -1 the current one; reached), b skill 0-8
//                    (Blunt .. Force), c value >= 1 (the game starts
//                    skills at 1 and never lowers one), at most the limit of
//                    the form's level; the current form's status again;
//                    waits on the current form like set level
//   14 boost         a form (as 13), b boost 0-10 (UPCNT: MHP, MMP, STR,
//                    DEF, WIS, SPI, SPD, fire, ice, thunder, dark), c value
//                    0-99,999; the current form's status again; waits like 13
//   15 remove device a 0 the Device Folder, 1 the bank; b the packed word
//                    (the equipped bit 10 ignored): the first such device
//                    that is not equipped goes (value: its word, where:
//                    folder / bank); only equipped ones, or a folder weapon
//                    device_may_leave keeps: invalid; none: gone
//   16 HP / MP       a HP (-1 unchanged; 1 to the maximum), b MP (-1
//                    unchanged; 0 to the maximum), of the player's own
//                    maxima also while the level sync lowers him; both -1:
//                    invalid; value: the HP on that scale; waits while the
//                    player is not ready or at 0 HP
//   17 disk set      a record (conItem 0-11), b count 0-9 (absolute)
//   18 spawn         (release 0.3.0, /spawn) c what (StaffSpawnMode), d 0;
//                    spawn_op_valid has the allowed numbers.
//                    spawn: a the monster (an index of kSpawnModels), b count
//                    1-5 ordinary monsters or 1 guest boss in front of the
//                    slot's player, never more than its free models and the
//                    free spots; value: how many.
//                    clear (a -1, b 0): every spawned monster goes; value:
//                    how many (0 is fine).
//                    list (a -1, b 0): value: the monsters the stage can
//                    show, bit i for index i.
//                    Refused: not_here (value: the list's bits, or
//                    kSpawnBossHere alone while a boss stands), full
//                    (kSpawnMaxAlive or more are alive; value: how many),
//                    no_space (0: no ground, 1: all models in use,
//                    2: four extra families loaded, 3: a guest boss lives,
//                    4: installation failed). Presence op.
//   19 best_equip    protocol 66. Self-only live loadout, a = weapon skill
//                    (0..5, -1 across all), b..d zero. Either all skills,
//                    devices and sockets change together or none do. Value
//                    on success is the wearer's current skill limit.
enum class StaffOpKind : std::uint8_t {
    give_device = 1, give_disk = 2, give_key_item = 3, set_bits = 4, set_level = 5, heal = 6, card = 7, form = 8,
    drop = 9, teleport = 10, one_hit = 11, god = 12, skill = 13, boost = 14, remove_device = 15, hp_mp = 16, disk_set = 17,
    spawn = 18, best_equip = 19,
    auto_revive = 20, // solo practice. a=1 enables lethal-hit HP refill, a=0 clears it
};
// What became of an op (STAFF_DONE's result; the same on every engine).
// moved: its slot is not (or no longer) present on this engine: a LEAVE, the
// other side of a fork, an op for a slot whose JOIN has not applied (the
// relay queues it again).
// not_here: the stage does not have what the op asks for (op 18).
enum class StaffResult : std::uint8_t {
    applied = 1, full = 2, invalid = 3, expired = 4, moved = 5, no_space = 6, not_alone = 7, gone = 8, not_here = 9,
};
// Where a given device went (STAFF_DONE's where).
enum class StaffWhere : std::uint8_t { none = 0, folder = 1, bank = 2 };
struct StaffOp {
    std::uint32_t id{};
    std::uint8_t slot{}, op{};
    std::int32_t a{}, b{}, c{}, d{};
    std::uint32_t waited{}; // steps since the event's tick (the presence ops expire at kStaffExpiryTicks)
    bool operator==(const StaffOp&) const = default;
};
// A finished op: its id, op, result, where and value (give device: the
// device's packed word; give disk: the new count; give key item, card, form:
// 1 when set now, 0 when set already; bits: the new amount; level: the
// form's level after it; heal: the HP; drop: the items placed; teleport: the
// target slot; one-hit / God: the bit; skill, boost, disk set: the value
// stored; remove device: its packed word; HP / MP: the HP; spawn: see op 18,
// also when it is refused).
struct StaffDone {
    std::uint32_t id{};
    std::uint8_t op{}, result{}, where{};
    std::int32_t value{};
    bool operator==(const StaffDone&) const = default;
};
// Presence ops (heal, drop, teleport, one-hit / God on, spawn, best equip) expire this many
// steps after their tick; data ops and one-hit / God off wait without a limit.
inline constexpr std::uint32_t kStaffExpiryTicks = 600;
// The applied-op ring: the last ops finished for each slot (every result but
// moved); an upload names the ids of its slot's applied ones (026_PLAN.md
// 1.2 point 4).
inline constexpr std::size_t kStaffRing = 16;
constexpr bool staff_presence_op(std::uint8_t op) {
    return op == std::uint8_t(StaffOpKind::heal) || op == std::uint8_t(StaffOpKind::drop) || op == std::uint8_t(StaffOpKind::teleport) ||
           op == std::uint8_t(StaffOpKind::one_hit) || op == std::uint8_t(StaffOpKind::god) || op == std::uint8_t(StaffOpKind::spawn) ||
           op == std::uint8_t(StaffOpKind::best_equip) || op == std::uint8_t(StaffOpKind::auto_revive);
}
// One-hit / God "off" (a 0): only clears the slot's bit, so it never expires
// and needs no staff-safe moment (GM design 3.1: "one-hit / god on" expire).
constexpr bool staff_switch_off(const StaffOp& op) {
    return op.a == 0 && (op.op == std::uint8_t(StaffOpKind::one_hit) || op.op == std::uint8_t(StaffOpKind::god) ||
                         op.op == std::uint8_t(StaffOpKind::auto_revive));
}
// Op 18, the staff command /spawn. The ordinary families of the shuffle,
// eight guest bosses and Imperialdramon. The index is the wire value:
// within a protocol the order never changes. The server has the same list with
// the names (DW4Online.Domain/Gm/SpawnMonsters.cs); a test on each side
// compares its own with data/online/spawn_monsters.txt.
inline constexpr std::array<std::string_view, 30> kSpawnModels{
    "e_nume", "e_goburi", "e_ogre", "e_scum", "e_cockatri", "e_mecha1", "e_mummy",
    "e_minotaru", "e_pharaoh", "e_mecha2", "e_tyrano", "e_otama", "e_geko", "e_mecha3",
    "e_maridevi", "e_torta", "e_mecha4", "e_infermo", "e_megadra", "e_rare", "e_mecha5",
    "e_blosso", "e_mammos", "e_skulgrey", "e_arachne", "e_anomalo", "e_tonogeko",
    "e_diabolo", "e_ldknight", "e_impdra",
};
constexpr bool spawn_boss(int kind) { return kind >= 21 && kind <= 28; }
inline constexpr int kSpawnMaxBorrowed = 4;
enum class SpawnRead : std::uint8_t { ready, present, failed, pending };
// The op's argument c.
enum class StaffSpawnMode : std::int32_t { spawn = 0, clear = 1, list = 2 };
// The most of one command, and the number alive from which no new ones come.
// (Infermon copies itself, so more than that can be alive.) Simulation: every
// engine of a stage group needs the same numbers.
inline constexpr int kSpawnMaxCount = 5, kSpawnMaxAlive = 10;
// not_here's value while a boss stands (above the monsters' 30 bits).
inline constexpr std::int32_t kSpawnBossHere = 1 << 30;
// The mark of a spawned monster (ModelRam::staff_spawned): 0 not spawned by
// staff, 1 alive on the ground, 1 + n airborne or at zero HP for n steps.
// After kSpawnAirborneTicks of them the monster goes, so its model is free for
// the stage's own waves; the mark never passes kSpawnMarkMax.
inline constexpr std::uint16_t kSpawnAirborneTicks = 360, kSpawnMarkMax = 1 + kSpawnAirborneTicks;
// Whether an op 18 has one of the allowed sets of numbers (any other set is
// invalid): spawn a 0-29, b 1-5 (boss 1), c 0; clear a -1, b 0, c 1; list a -1, b 0,
// c 2; d always 0.
constexpr bool spawn_op_valid(const StaffOp& op) {
    if (op.op != std::uint8_t(StaffOpKind::spawn) || op.d != 0) return false;
    if (op.c == std::int32_t(StaffSpawnMode::spawn))
        return op.a >= 0 && op.a < std::int32_t(kSpawnModels.size()) && op.b >= 1 && op.b <= (spawn_boss(op.a) ? 1 : kSpawnMaxCount);
    return (op.c == std::int32_t(StaffSpawnMode::clear) || op.c == std::int32_t(StaffSpawnMode::list)) && op.a == -1 && op.b == 0;
}
// The staff state of an online engine (OnlineRules::staff): simulation state,
// in the snapshot from version 45 (a 44 state reads it empty), the tick state
// and the net fingerprint. `pending` keeps the event order; an op waits while
// its slot is not staff-safe or an earlier op of its slot waits (one queue per
// slot; other events never wait behind it). one_hit / god: a bit per slot,
// only ever set for a player alone in the instance (026_GM_design.md 4).
struct StaffState {
    std::uint8_t one_hit = 0, god = 0, auto_revive = 0;
    // Four slots per mask. Keep the existing snapshot layout and hashes of ordinary sessions.
    std::uint8_t hp_switches() const { return std::uint8_t(god | (auto_revive << 4)); }
    std::vector<StaffOp> pending;
    std::array<std::vector<StaffDone>, 4> done;
    bool empty() const {
        if (one_hit || god || auto_revive || !pending.empty()) return false;
        for (const auto& ring : done)
            if (!ring.empty()) return false;
        return true;
    }
    bool operator==(const StaffState&) const = default;
};

// The event rates of one stage group (protocol 59; 24 bytes on the wire).
// The relay applies them at the same tick for every peer and has already
// picked the row of the instance's difficulty and area: the engine tests
// neither. Equal rates mean equal behaviour, so valid() also refuses a second
// form of the same thing (a flag or a minimum without its chance).
struct BonusRates {
    std::uint16_t exp = 100, bits = 100, drop = 100, xdata = 100; // percent, 100 to 1000
    std::array<std::uint16_t, 5> color{}; // blue, green, yellow, orange, purple per found item: basis points, 10000 in all
    std::uint16_t mods = 0;               // the chance of at least mods_min Mods per found weapon or Core, basis points
    std::uint8_t mods_min = 0;            // 1 to 5, 0 without a chance
    std::uint8_t party = 0;               // more EXP for each further player in the stage, percent, up to 100
    std::uint8_t boss = 0;                // the highest colour of a boss's extra weapon (boss_reward.hpp): 0 none, 1 blue to 5 purple
    std::uint8_t flags = 0;
    // The colours count for weapons, for armour (Cores and Boards); they
    // follow the level player 1 plays at, as the game's own.
    static constexpr std::uint8_t weapons = 1, armor = 2, level_bound = 4;

    constexpr int colors() const {
        int sum = 0;
        for (const int chance : color) sum += chance;
        return sum;
    }
    constexpr bool valid() const {
        for (const int rate : {exp, bits, drop, xdata})
            if (rate < 100 || rate > 1000) return false;
        const int sum = colors();
        return sum <= 10000 && (flags & (weapons | armor) ? sum > 0 : sum == 0) && flags <= (weapons | armor | level_bound) &&
               (!(flags & level_bound) || sum || boss) && (mods ? mods <= 10000 && mods_min >= 1 && mods_min <= 5 : mods_min == 0) &&
               party <= 100 && boss <= 5;
    }
    bool operator==(const BonusRates&) const = default;
};

// The level sync's order for one stage group (protocol 59; 6 bytes on the
// wire): a guest above the host plays at the host's level. The relay works
// the numbers out and applies them at the same tick for every peer; the
// engine never derives them from a player's level. Items count by two numbers
// so that the choice between them is the relay's alone (it may send
// grade = cap): `cap` for level, skills, weapon, +N and X-Data boosts,
// `grade` for the grades of Core, Board and Mods.
// valid() refuses a second form of the same thing: "none" is GuestLevel{}.
struct GuestLevel {
    static constexpr std::uint8_t no_slot = 0xFF;
    static constexpr std::uint8_t gear_for_all = 1; // flags: the item caps count for every guest, not only for one above the cap
    static constexpr int max_level = 999;

    std::uint16_t cap = 0;       // 0 none, else 1 to 999
    std::uint16_t grade = 0;     // 1 to cap; 0 only without a cap
    std::uint8_t host = no_slot; // the slot that is never lowered; no_slot: the host is not in this stage group
    std::uint8_t flags = 0;

    constexpr bool none() const { return cap == 0; }
    constexpr bool valid() const {
        if (cap == 0) return grade == 0 && host == no_slot && flags == 0;
        return cap <= max_level && grade >= 1 && grade <= cap && (host <= 3 || host == no_slot) && flags <= gear_for_all;
    }
    // The same order with another exempt slot (no_slot: nobody); none stays none.
    constexpr GuestLevel exempting(std::uint8_t slot) const {
        GuestLevel out = *this;
        if (!none()) out.host = slot;
        return out;
    }
    bool operator==(const GuestLevel&) const = default;
};

// The scale a slot's derived values, HP and MP belong to (GameSystem::Stats::
// level_cap, grade_cap): what the order asks for one slot. 0, 0: own values.
struct LevelCap {
    int cap = 0, grade = 0;
    bool operator==(const LevelCap&) const = default;
};

// The switches that turn the online-only behaviour on (7.2). Simulation
// state: part of the stage snapshot (a joiner restores it) and of the net
// fingerprint, not of Engine::fingerprint. Defaults are all off. Changed only
// between steps (Engine::set_online and the membership calls), at a tick every
// member applies.
struct OnlineRules {
    bool enabled = false;            // overrides, despawn, pad redirect, input masking
    std::uint8_t player_cameras = 0; // bit per slot with its own box camera; 0 = shared camera (original)
    bool leash_off = false;          // limit_Circle child hit off
    bool scoped_scenes = false;      // proximity rule for local scenes and the status window (round S3)
    bool near_share = false;         // EXP shared by members near the kill (round S3, question 7)
    std::uint8_t present = 0;        // instance members (bit per slot)
    std::uint8_t leaving = 0;        // members with a pending LEAVE (bit per slot)
    bool boss_lock = false;          // a boss fight runs: never set in a game in 0.2.6 (SEAMLESS 19.9.3), unit tests only; cleared at barriers
    // 0.2.6 (GM tools): the staff state. Not in a barrier's rules (the
    // engine keeps it across a barrier, the slots remapped; a joining or
    // co-arriving member brings none: its own engine hands its waiting ops
    // back as moved, a JOIN clears its slot's, 026_SECURITY_carry.md); the
    // snapshot writes it after the version 45 point.
    StaffState staff;
    // Protocol 56. One bit per admitted admin. The relay supplies this on entry,
    // outside the opaque character carry and any persistent character data.
    std::uint8_t equip_any = 0;
    // Independent form permissions for present slots, supplied by the relay.
    // Character progression and carried data never grant this permission.
    std::uint8_t kuzuhamon = 0;
    BonusRates bonus;
    // Protocol 59: the level sync's order (Engine::set_guest_level). An order
    // can wait: Stats::level_cap says which one a slot plays with.
    GuestLevel guest_level;
    bool operator==(const OnlineRules&) const = default;
};

// The personal session values of one member (3.7, data/online/session_values.txt):
// GATESTAGE and the flags only hub stages write and no joinable stage reads.
// They travel with the member: kept aside at a join (PlayerCarry), written
// back into the member's engine at DISSOLVE. A flag absent from `flags` was
// absent from the engine's FLAG table (FLGisOn creates zero entries, so
// absent and 0 are told apart to restore exactly).
struct PersonalSession {
    std::optional<std::string> gate_stage_name;
    std::int32_t gate_stage_no = 0;
    std::map<std::int32_t, std::uint8_t> flags;
    bool operator==(const PersonalSession&) const = default;
};

// The dungeon a member was in last, in its own world (3.7): its number
// (COUNTER 2), the dungeon flags 100-299 (doors, chests, bosses) and the
// GATESTAGE of that moment. Only a dungeon's first floor clears the flags, and
// only when COUNTER 2 names another dungeon. Set aside while the member is a
// guest in somebody else's world, given back at the DISSOLVE home.
struct DungeonState {
    std::int32_t number = 0;
    std::map<std::int32_t, std::uint8_t> flags;
    std::optional<std::string> gate_stage_name;
    std::int32_t gate_stage_no = 0;
    bool operator==(const DungeonState&) const = default;
};

// The kinds of a fork (6.7). `mask` in Engine::online_split names the side
// that continues the script run:
//   exit     - the leavers through an exit or the gate disc; the stayers keep
//              the instance (the leavers become a departing child);
//   in_stage - the participants of a story trigger or a "Go without them";
//              they keep the instance, the others become a new joinable one;
//   give_up  - a defeated member gives up; the only fork that makes a side
//              of defeated members on purpose; the others keep the instance.
//   home     - round I1a (docs/SEAMLESS.md 19.6.5): HOME, a server decision
//              about accounts: exactly the mask leaves, defeated or not (no
//              side rule); like give_up applied before a step, so its
//              recorded side is one frame later than an exit's.
//   go       - round I1b (19.30.7): GO, a member's go along: the exit's side
//              rule (the leavers are the living of the mask; the defeated go
//              along when no living member stays), applied before a step like
//              give_up and HOME, so its recorded side is one frame later than
//              an exit's.
enum class ForkKind : std::uint8_t { exit = 0, in_stage = 1, give_up = 2, home = 3, go = 4 };

// How a barrier's story reaches the engine (round I1a, 19.8.3 / 19.30.4):
// merge (rounds S2-G: the story's values added to the engine's) or replace
// (the return home and a guest's NEW: the story subset becomes the story's).
enum class StoryMode : std::uint8_t { merge = 0, replace = 1 };

// A fork in a replayed history (STATE_DATA): at the step of `frame` (the
// engine's frame() after that step), take the side named by `leavers` when
// `take_leavers`, else the other one. `leavers` may name either side: the
// continuing side of online_split (SplitResult::leavers) or the side that
// leaves the instance id (SplitResult::child, the relay's leaver mask).
struct ForkSide {
    std::uint64_t frame{};
    std::uint8_t leavers{};
    bool take_leavers{};
    bool operator==(const ForkSide&) const = default;
};

// The fork of the last step (Engine::take_split). `leavers` is the side that
// continued the script run, after the side rule for defeated members;
// `kept` the side that keeps the instance id; `local_leaves` whether this
// copy took the leavers' side; `child` the side that leaves the instance id
// (exit and give up: the leavers; in-stage: the others), which the relay's
// SPLIT and fork lists name. The copy's side is already applied (the other
// side's players are despawned at the end of the step).
struct SplitResult {
    std::uint64_t frame{};
    std::uint8_t leavers{};
    std::uint8_t kept{};
    bool in_stage{};
    bool local_leaves{};
    std::uint8_t child{};
    bool operator==(const SplitResult&) const = default;
};

// A member's port choice that enters the simulation (INTENT, 6.3).
enum class IntentKind : std::uint8_t { go_without = 0, give_up = 1 };

// The server's barrier decision (3.4).
enum class Decision : std::uint8_t { new_instance = 0, join = 1, dissolve = 2, co_arrive = 3 };

// Engine::snapshot_bytes: the raw bytes (what a save state file and the
// uploaded instance snapshot keep) or the canonical form for hashes and
// comparisons, with every presentation-only field zeroed (today the music
// streams' decoding position, SoundManager's frames_read: it advances only
// where the host renders audio; 6.8).
enum class SnapshotForm : std::uint8_t { raw = 0, canonical = 1 };

// An exit the local copy takes (the funcStageChange port or the gate disc,
// 5.2): the client sends HEADING with it, one to two seconds before the
// barrier.
struct ExitHeading {
    std::uint64_t frame{};
    std::string stage;
    int point{};
    std::uint8_t leavers{}; // the members that go (everyone present: the original group move)
    // Round I1b (19.30.5, 19.18 HEADING): the slots the exit port asked on the
    // mat for this departure that stay (ExitPort::asked without the leavers):
    // the relay sends them no go-along notice. 0 for every other heading.
    std::uint8_t asked{};
};

// What the exit port shows right now (presentation: the client's texts, the
// draw filter of the prompt). Slots are instance slots, -1 none.
struct ExitPromptView {
    bool active{};            // an exit prompt or its departure runs
    int owner = -1;           // the member who stepped on and answered first
    int asking = -1;          // the member whose prompt is open (the owner first)
    std::uint8_t yes{};       // members who said yes so far (the owner included)
    std::uint8_t stays{};     // present members who would stay if the owner alone went
    std::uint8_t sees_fade{}; // members whose picture shows the exit's fade (i_fadewn01)
    std::string stage;        // the destination
    bool boss_destination{};  // a boss stage (warning text)
};

// The exit port's prompt owner (5.2): the lowest present, living member whose
// bit is in current & ~previous of the mat (it stepped on in this update); -1
// for none: a mask change by a step off, a death or a despawn asks nobody
// (never MATgetPlayerNo's slot-0 fallback).
constexpr int exit_prompt_owner(std::uint32_t current, std::uint32_t previous, std::uint32_t living, std::uint8_t present) {
    const std::uint32_t stepped = current & ~previous & living & present & 0xFu;
    for (int slot = 0; slot < 4; ++slot)
        if (stepped & (1u << slot)) return slot;
    return -1;
}

// The side rule of an exit-type departure (6.7): the living members among
// `going` leave; defeated members stay with the living ones who stay; when no
// living member stays, every present member goes (the original group move,
// no fork). 0 when no living member goes. Engine::online_split applies the
// same rule.
constexpr std::uint8_t exit_leavers(std::uint8_t present, std::uint8_t living, std::uint8_t going) {
    living &= present;
    const auto leaving = std::uint8_t(going & living);
    if (!leaving) return 0;
    if ((living & ~leaving) == 0) return present;
    return leaving;
}

// Round I1b (19.30.7): a GO tick event not applied within this many ticks
// after its tick expires on every engine alike (a constant of the event:
// every engine must agree), and the membership events behind it go on.
inline constexpr std::uint32_t kGoExpiryTicks = 300;

// 0.2.6 travel (join design 1.6): a JOIN's spawn. kJoinSpawnEntrance (and any
// value above 3) = the entrance point, as every join before 0.2.6; 0-3 = next
// to that slot's player. A travel JOIN waits while no present member is ready
// to stand next to, at most this many ticks after its tick (three seconds),
// then applies at the entrance point (a constant of the event: every engine
// must agree).
inline constexpr int kJoinSpawnEntrance = 0xFF;
inline constexpr std::uint32_t kJoinSpawnWaitTicks = 180;

// The engine's view of the room's settings that reach the simulation online
// (6.12: cheats and rebalancing are refused; the randomizer comes from the
// room). An online world always loads fast (0.3.0): this is the one place of
// that rule. It runs in Engine::set_online, at the start of every online step
// and in a restore before the load latches its timing, so no saved
// preference, no relay's settings block and no menu can give one member
// another load length than the others. LAN play has no online rules: there
// the host's choice counts.
struct Cheats;
Cheats online_cheats(const Cheats& room);

// Session value tables (3.7), generated by tools/online/session_census.py
// into data/online/session_values.txt; a ctest keeps them equal.
struct SessionValueTables {
    std::vector<std::int32_t> context_flags;  // the board quests and their own steps
    std::vector<std::int32_t> personal_flags; // GATESTAGE is personal as well
};
const SessionValueTables& session_value_tables();

// The engine's environment variables that would change the simulation (6.12).
// An online session refuses to start while any of them is set (the message
// names it); a ctest greps getenv("DW4_..") in src and fails for a variable
// that is neither here nor in online_presentation_env().
const std::vector<std::string_view>& online_forbidden_env();
// Variables of test tools and the presentation that never change the
// simulated state (or only in test runs the online session never uses).
const std::vector<std::string_view>& online_presentation_env();
// The forbidden variables that are set in this process.
std::vector<std::string> online_forbidden_env_set();

// The hash of bytes on the wire (FNV-1a, 64 bit): SNAPHASH is
// online_hash(Engine::snapshot_bytes(SnapshotForm::canonical)) (6.8).
std::uint64_t online_hash(std::span<const std::uint8_t> bytes);

// The net fingerprint's camera part (6.9): every slot's PlayerBox state
// (CameraManager::player_box_hash; 0 without per-slot cameras).
std::uint64_t net_fingerprint_cameras(const Engine& engine);

} // namespace dw4::engine
