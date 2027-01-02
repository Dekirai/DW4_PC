#pragma once

#include "dw4/engine/document_store.hpp"
#include "dw4/engine/igb_view.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/online_departure.hpp"
#include "dw4/engine/play_rule.hpp"
#include "dw4/engine/randomizer_options.hpp"
#include "dw4/engine/port_events.hpp"
#include "dw4/engine/scene_graph.hpp"
#include "dw4/engine/store_roots.hpp"
#include "dw4/engine/tick_state.hpp"
#include "dw4/engine/timed_run.hpp"
#include "dw4/card_store.hpp"
#include "dw4/console_reset.hpp"
#include "dw4/host_store.hpp"
#include "dw4/igb_document.hpp"
#include "dw4/lua4.hpp"
#include "dw4/packages.hpp"
#include "dw4/pad.hpp"
#include "dw4/resources.hpp"
#include "dw4/state_scope.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <random>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace dw4::i18n {
class GameTextCatalog;
}

namespace dw4::engine {

class Engine;
class Manager;
// What the pictures keep between them (picture_cache.hpp); its end opens the
// host heap.
class PictureCache;
struct PictureCacheEnd {
    void operator()(PictureCache* cache) const noexcept;
};
// online_membership.hpp
struct PlayerCarry;
struct BarrierResult;
struct RoomStory;
namespace travel {
struct PlayersLink; // lobby_travel.hpp
}

// The messenger's delay unit: one nominal frame is 16,666,666 ns (802ECA74 /
// 803061BC). Delays and frame counts in the data use this constant.
constexpr std::int64_t kFrameNs = 16666666;

// The world clock is not a frame counter: igInsightCore 8028AF84 adds the
// sampled OSGetTime delta (timer 8007734C, ticks * 8000 / 324) every frame,
// and the game runs one frame per NTSC field. A field is 675,675 timebase
// ticks = 1001/60000 s, so the clock advances 16,683,333 or 16,683,334 ns
// (50,050,000 ns every three fields), and an n-frame WAIT ends after exactly
// n fields.
constexpr std::int64_t kFieldNsPer3 = 50050000;
constexpr double kFieldSeconds = 1001.0 / 60000.0;
// World time after `frame` fields.
constexpr std::int64_t field_time(std::uint64_t frame) {
    return static_cast<std::int64_t>(frame / 3) * kFieldNsPer3 + static_cast<std::int64_t>(frame % 3) * kFieldNsPer3 / 3;
}

// Shared messenger argument/result buffer (typed lists, as 80306xxx).
struct Packet {
    std::vector<std::uint8_t> bools;
    std::vector<std::int32_t> ints;
    std::vector<float> floats;
    std::vector<std::int64_t> longs;
    std::vector<Vec3f> vectors;
    std::vector<std::optional<std::string>> strings;
    std::vector<Mat4> matrices;
    std::vector<void*> objects;
    void clear() { *this = Packet{}; }
    std::string_view string(std::size_t index) const {
        return index < strings.size() && strings[index] ? std::string_view(*strings[index]) : std::string_view{};
    }
    bool has_string(std::size_t index) const { return index < strings.size() && strings[index].has_value(); }
    std::int32_t integer(std::size_t index, std::int32_t fallback = 0) const { return index < ints.size() ? ints[index] : fallback; }
    float real(std::size_t index, float fallback = 0) const { return index < floats.size() ? floats[index] : fallback; }
    bool boolean(std::size_t index) const { return index < bools.size() && bools[index] != 0; }
    bool has_results() const { return !bools.empty() || !ints.empty() || !floats.empty() || !longs.empty(); }
};

// Parse the original compact string argument form: '/' separates entries;
// "F<x>", "I<n>", "L<n>", "V< x , y , z >" are typed, everything else a string.
void parse_packet_arguments(std::string_view text, Packet& packet);

// Base runtime record for one serialized beBaseInfoRam occurrence.
struct Ram {
    Manager* manager{};
    ObjectView info;          // owning be*Info
    ObjectView ram;           // serialized RAM record
    std::string info_name;
    std::int32_t index{};
    bool active{};
    virtual ~Ram() = default;
};

struct MessengerRow {
    std::string category;
    std::optional<std::string> name;
    std::int32_t index{};
    Ram* recipient{};
};

// beMessenger's message objects: +0x10 the current one, which every select
// (80305344) and post preparation (80305F9C) resets and fills and every
// dispatch (80305A28) answers into, and one in each deferred record (+0x28).
// 80303C0C makes them at the first select or post of a stage (made flag
// +0x30): the current object and 32 records with their objects. A post's
// commit (803061BC, 0x803062A0..0x8030632C) swaps the current object with the
// record's: the record takes the arguments, the record's old object becomes
// current. The delivery pass (80304C58) selects (resetting the current
// object's counts), swaps the delivered object in for the dispatch
// (0x80304DCC..0x80304E58) and never swaps back: the record (80304A04 resets
// its counts) goes to the end of the record list with the previous current
// object, and the next post takes the last record. Each pass ends with
// 80304618 on the current object; a stage change releases them all (803040C0).
// A select only resets the counts and the shrink to four entries keeps the
// data (8004155C), so the first bool entry an unchecked read sees (80306A1C
// without 8030690C: the soft reset 0x80347DA4 / 0x80347E54) is the one the
// last bool written at index 0 of the current object left - possibly by
// another message. Only the bool counts and that entry are modelled.
class MessageObjects {
public:
    void clear();                        // 803040C0
    void select();                       // make (80303C0C), else 80304618 on the current object
    void append(std::uint8_t value);     // 80306964: data[count] = value, count + 1
    // 80305F9C + 803061BC after select() and the arguments: the record's
    // object (a new record's when none is idle) becomes current; returns the
    // object now holding the arguments.
    std::size_t commit();
    // 80304C58 for a due record holding `object`: select, swap; returns the
    // previous current object, which the record now holds.
    std::size_t deliver(std::size_t object);
    // 80304A04 and 0x80304EC8..0x80304EF0 after the dispatch: the record's
    // object counts reset, the record to the end of the list.
    void retire(std::size_t previous);
    void end_pass();                     // 0x80304F8C: 80304618 on the current object
    bool made() const { return made_; }
    bool holds(std::size_t object) const { return made_ && object < objects_.size(); }
    std::uint8_t first_bool() const { return made_ ? objects_[current_].first_bool : 0; }
    struct State {
        std::size_t current = 0;
        std::int32_t bools = 0;
        std::uint8_t first_bool = 0;
    };
    State state() const { return made_ ? State{current_, objects_[current_].bools, objects_[current_].first_bool} : State{}; }
    State state(std::size_t object) const { return holds(object) ? State{object, objects_[object].bools, objects_[object].first_bool} : State{}; }
    std::size_t objects() const { return objects_.size(); }
    void tick_state(TickArchive& a); // tick_state.cpp

    static constexpr std::size_t kRecords = 32;

private:
    struct Object {
        std::int32_t bools = 0;          // the bool list's count (+0x10 +8)
        std::uint8_t first_bool = 0;     // its data[0]
    };
    std::vector<Object> objects_;
    std::size_t current_ = 0;
    std::vector<std::size_t> idle_;      // the idle records' objects in record list order
    bool made_ = false;
};

// Where the sounds started now come from and whose they are, for the output
// of one machine (online, docs/SEAMLESS.md 5.3 "Far sounds"; SoundManager::
// follow_sounds reads it). Presentation only: it goes along with the script
// runs, demo works and posts of a step, but it is in no snapshot, tick state
// or fingerprint and nothing in the simulation reads it. Empty (`own` false,
// no place): the instance's, heard everywhere.
struct SoundOrigin {
    std::uint8_t members{}; // bit per member: it caused the sound, or the sound happens to it; its machine always plays it
    bool own{};             // `members`' own window: no other machine plays it
    bool self{};            // the update of `model` itself (Engine::OriginScope in ModelCtrlManager::update_slot)
    int member = -1;        // the place: that member's Digimon, whichever it is now
    std::string model;      // the place: this model (MODELCTRL info name and row)
    int index = -1;
    bool placed() const { return member >= 0 || !model.empty(); }
};

struct DeferredMessage {
    std::int64_t time{};
    std::string category;
    std::optional<std::string> name;
    std::int32_t index{};
    std::string command;
    Packet arguments;
    // The message object the record holds (a MessageObjects index: the one
    // the post filled, swapped into the record at the commit); kPortOnly for
    // a message posted inside a Messenger::PortOnly scope, which has no
    // record of the original.
    static constexpr std::size_t kPortOnly = static_cast<std::size_t>(-1);
    std::size_t object = kPortOnly;
    // Online co-op: the trigger slot of the script run that posted it
    // (Engine::trigger_slot; read only online).
    int trigger = -1;
    // Online co-op: the member whose own window or scene posted it
    // (Engine::scene_scope, docs/SEAMLESS.md 5.3; -1 none, always offline).
    int scope = -1;
    SoundOrigin origin; // presentation: whose sounds the delivery starts (not in the tick state)
};

class Messenger {
public:
    void add_row(std::string category, std::optional<std::string> name, std::int32_t index, Ram* recipient);
    void remove_rows(Manager* manager);
    void clear();
    // Select + send. Results are left in the packet.
    std::size_t send(Engine& engine, std::string_view category, std::optional<std::string_view> name,
                     std::int32_t index, std::string_view command, Packet& packet);
    // Files a message for delivery at `time` (803061BC: behind the messages
    // of the same or an earlier time). A time that is already due still
    // waits for the next delivery pass (update).
    void post(std::int64_t time, std::string category, std::optional<std::string> name, std::int32_t index,
              std::string command, Packet arguments);
    // The delivery pass of the frame (80304C58), after the camera viewer and
    // before the demo and the managers.
    void update(Engine& engine);
    // 80304FA8: holds the posted messages while on (SUBWND programs, the soft
    // reset); their times move on with the world clock until it is off.
    void pause(const Engine& engine, bool on);
    std::size_t count(std::string_view category, std::optional<std::string_view> name, std::int32_t index) const;
    const std::vector<MessengerRow>& rows() const { return rows_; }
    void clear_deferred() { deferred_.clear(); }
    // The first entry of the current message object's bool list as 80306A1C
    // reads it, without the count check 8030690C (the soft reset 0x80347DA4 /
    // 0x80347E54): a select only resets the counts (80304618) and the shrink
    // to four entries keeps the data (8004155C), so after a send or a
    // delivery without a bool the entry is the one an earlier message left in
    // that object - see MessageObjects. 0 before the first bool of a stage.
    std::uint8_t stale_bool() const { return objects_.first_bool(); }
    // A send of the port alone (the campaign bot's queries, input-script
    // SEND lines) has no counterpart in the original: while a scope is open
    // the message objects keep their state.
    class PortOnly {
    public:
        explicit PortOnly(Messenger& messenger) : messenger_(messenger) { ++messenger_.port_only_; }
        ~PortOnly() { --messenger_.port_only_; }
        PortOnly(const PortOnly&) = delete;
        PortOnly& operator=(const PortOnly&) = delete;

    private:
        Messenger& messenger_;
    };
    const MessageObjects& message_objects() const { return objects_; }
    // The trigger slot posts take (Engine::TriggerScope).
    void set_trigger(int slot) { trigger_ = slot; }
    // The scene scope posts take (Engine::SceneScope).
    void set_scope(int slot) { scope_ = slot; }
    // The sound origin posts take (Engine::OriginScope; presentation).
    void follow_origin(const SoundOrigin* origin) { origin_ = origin; }
    // The tick state (tick_state.cpp): the deferred messages, the message
    // objects and the pause (the rows are topology).
    void tick_state(TickArchive& a);
    bool between_steps() const { return port_only_ == 0 && trigger_ == -1 && scope_ == -1; }

private:
    int trigger_ = -1;
    int scope_ = -1;
    const SoundOrigin* origin_{};
    bool modelling() const { return port_only_ == 0; }
    std::size_t dispatch(Engine& engine, std::string_view category, std::optional<std::string_view> name,
                         std::int32_t index, std::string_view command, Packet& packet, bool model);
    void end_pass(const Engine& engine);
    MessageObjects objects_;
    int port_only_ = 0;
    // 80303C0C makes 32 deferred records; preparing a post grows the pool by
    // one record while all are in use. A delivery pass covers at most the
    // records the pool had when it began. Port-only messages (no record)
    // neither count as records in use nor spend a pass's deliveries.
    static constexpr std::size_t kDeferredRecords = 32;
    std::vector<MessengerRow> rows_;
    std::vector<DeferredMessage> deferred_;
    std::size_t deferred_records_ = kDeferredRecords;
    // beMessenger +0x28: the world time of the pause or of the last paused
    // pass; 0 = running (also when paused at time 0, as the original).
    std::int64_t paused_at_ = 0;
    // The rows of each category, all and by name, as row numbers in row
    // order (selection reads only these; rebuilt after the rows change).
    struct TextHash {
        using is_transparent = void;
        std::size_t operator()(std::string_view text) const { return std::hash<std::string_view>{}(text); }
    };
    struct CategoryRows {
        std::vector<std::uint32_t> all, unnamed;
        std::unordered_map<std::string, std::vector<std::uint32_t>, TextHash, std::equal_to<>> named;
    };
    mutable std::unordered_map<std::string, CategoryRows, TextHash, std::equal_to<>> by_category_;
    mutable bool by_category_stale_ = true;
    // DW4_TRACE_NO_RECIPIENT: the (category, command, name) of the stage's
    // messages that found no row, each logged once per stage (diagnostics
    // only, not part of the simulated state).
    std::set<std::string> traced_no_recipient_;
#if defined(DW4_ROLLBACK_ARENA)
    // The arena the messenger was made in (as Engine::home_heap()).
    rollback::ArenaHeap* home_ = rollback::current_heap();
#endif
    // Calls `visit(row)` for the rows of `category` that a selection by
    // `name` (any when empty) can take, in row order, until it returns false.
    // (A caller outside the engine's entries, the host between two steps,
    // never rebuilds the index: docs/ROLLBACK_D1.md.)
    template <class Visit>
    void candidates(std::string_view category, std::optional<std::string_view> name, Visit&& visit) const;
};

// beDemoManager record types (802F7580 / 802F7EC0).
struct DemoRecord {
    int type{};                 // 0 set, 1 wait-while-false, 2 wait-while-true, 3 switch, 4 case, 5 end, 7 lua
                                // port only (seamless co-op, never in an offline game): 8 wait while `port`
                                // returns nonzero, 9 switch on `port`'s value
    std::string category;
    std::optional<std::string> name;
    std::int32_t index{};
    std::string command;
    std::optional<std::string> argument;
    std::int64_t delay_frames{};
    std::int32_t case_value{};
    std::function<int(Engine&)> port;
};
struct DemoWork {
    std::vector<DemoRecord> records;
    std::size_t cursor{};
    int trigger = -1; // the trigger slot of the script run that started it (Engine::trigger_slot)
    int scope = -1;   // online: the member whose own scene started it (Engine::scene_scope, -1 none)
    SoundOrigin origin; // presentation: whose sounds its records start (not in the tick state)
};

class DemoManager {
public:
    void add(DemoRecord record);
    void begin_switch(DemoRecord record);
    void add_case(std::int32_t value);
    void end_switch();
    void run();
    // A work built elsewhere starts at once (the seamless co-op exit port;
    // a script's unfinished work stays as it is). It runs from the next
    // update on.
    void start(std::unique_ptr<DemoWork> work) { running_.push_back(std::move(work)); }
    void update(Engine& engine);
    void clear();
    std::size_t running() const { return running_.size(); }
    // The running works, read only (round I1b's departure census, 19.7.4).
    const std::vector<std::unique_ptr<DemoWork>>& works() const { return running_; }
    // Online (docs/SEAMLESS.md 5.3): the works that are no member's own
    // scene, and those plus the own scenes of `slot` (what DMgetCount counts
    // for a script run of that trigger; -1: the unscoped works alone).
    // Offline every work is unscoped: both equal running().
    std::size_t running_unscoped() const;
    std::size_t running_for(int slot) const;
    // The own scenes of `slot` end at once (the member left the instance).
    void drop_scope(int slot);
    std::vector<std::string> describe() const;
    // The trigger slot new works take (Engine::TriggerScope).
    void set_trigger(int slot) { trigger_ = slot; }
    // The scene scope new works take (Engine::SceneScope).
    void set_scope(int slot) { scope_ = slot; }
    // The sound origin new works take (Engine::OriginScope; presentation).
    void follow_origin(const SoundOrigin* origin) { origin_ = origin; }
    // The tick state (tick_state.cpp): the running works. Between steps no
    // work is under construction; a work with a port record (the exit
    // port's) is not state-safe yet (has_port).
    void tick_state(TickArchive& a);
    bool between_steps() const { return !current_ && !in_switch_ && trigger_ == -1 && scope_ == -1; }
    bool has_port() const;

private:
    int trigger_ = -1;
    int scope_ = -1;
    const SoundOrigin* origin_{};
    std::unique_ptr<DemoWork> current_;
    bool in_switch_{};
    std::vector<std::unique_ptr<DemoWork>> running_;
};

// Host input for one controller slot: logical GDJEB2 buttons (dw4::pad_button)
// and sticks in the original normalized range. The engine runs the recovered
// bePadData logic (dw4::OriginalPads) once per simulation frame.
using PadSample = dw4::PadSample;
using PadState = dw4::PadState;

struct LoadedFile {
    std::string logical_path;
    DocumentRef document; // the host store's (docs/ROLLBACK_D2.md)
    bool stage_member{};
};

struct DiagnosticCounter {
    std::string text;
    std::size_t count{};
};

// Model-script context (8030B6EC): the model a hit/LUACALL script runs for.
// Context-free MDL* methods and BLT* bullet queries read it.
struct ModelScriptContext {
    std::string category = "MODELCTRL";
    std::string name;
    std::int32_t index = -1;
    std::int32_t shooter = -1;     // BLTgetShootRamNo
    std::string shooter_name;
    std::int32_t bullet_kind{};
    bool turn = true;              // cleared by MDLsetDMGTurn(0)
    std::string call_name;         // MDLisCallName
    std::int32_t bullet_box{};     // MDLgetBulletBoxNo: the body box a bullet reached (80535934)
    Vec3f* world_target{};         // MDLsetWorldPosTarget's destination (AIMAP WPOS, 8053594C)
    // Last FIGHTCALC results of this hit (80535A54..5C): damage, attribute, flag.
    std::int32_t damage{}, attribute = -1, damage_flag{};
    bool crowned_on_hit{}; // port event only, before the death sequence clears status
    bool assisted_pistol{}; // this synchronous CHKBULLET came from the player's actual gun projectile
};

// What is in a memory card slot (Engine::card_setting). The card keeps its
// files where Engine::card_store says (save::CardStore): a GCI folder
// (<card root>/Card A|B) as Dolphin's GCI folder cards, or the single save
// file of the slot. Its free blocks are the card's blocks minus the block
// counts of the card's files (GCI header +0x38), its free files 127 minus
// their number.
struct CardSetting {
    enum class Mode : std::uint8_t {
        automatic,   // slot A holds a card, slot B when its folder (or save file) exists
        none,        // an empty slot (CARDProbeEx: no card)
        inserted,    // a card, also without a folder
        unformatted, // a card without a file system (CARDMount: broken)
    };
    Mode mode = Mode::automatic;
    std::uint32_t blocks = 2043; // user blocks (59, 123, 251, 507, 1019 or Dolphin's 2043)
};
// "auto", "none", "inserted", "unformatted" and/or a block count, comma
// separated ("unformatted,251"); DW4_CARD_A / DW4_CARD_B, settings.ini
// [data] card_a / card_b. Nothing for an unknown word.
std::optional<CardSetting> parse_card_setting(std::string_view text);

// Optional PC cheats (F1 menu); all off is the original game.
struct Cheats {
    bool god{};         // players lose no HP (also DW4_GOD for test runs)
    bool infinite_mp{}; // techniques cost no MP
    bool one_hit{};     // a damaging player hit defeats the target
    // Optional rebalancing and randomizer (settings.ini [gameplay]).
    int exp_rate = 100;          // percent of the EXP enemies give
    int damage_dealt = 100;      // percent of the damage player hits do
    int damage_taken = 100;      // percent of the damage enemies do
    // PC loading (settings.ini [gameplay] loading): off is the original's
    // load timing (the simulated disc drive and loading thread), on takes
    // none of it (Engine::fast_loading). A stage load latches it.
    bool fast_loading{};
    // A whole run offline and on LAN. Online only the host's world.
    randomizer::Run randomizer;
    // The play rules (play_rule bits) of the next stage load. They are no
    // cheat: original() does not ask for them.
    std::uint8_t play_rules = 0;
    bool enemy_shuffle() const { return randomizer.enemies() != 0; }
    bool zone_shuffle() const { return randomizer.zones() != 0; }
    bool original() const {
        return !god && !infinite_mp && !one_hit && exp_rate == 100 && damage_dealt == 100 && damage_taken == 100 &&
               !fast_loading && !randomizer.active();
    }
};

// The state that survives a stage load, taken when one starts (everything
// else is rebuilt by the load). With the controller input of every step since
// then it reproduces the session exactly: save states restore it into a new
// engine and replay the steps.
struct SnapshotValues {
    bool extra_forms_enabled{};
    std::string stage;
    std::int64_t time{};
    std::int64_t clock_lateness{};       // the lateness in that update's world clock sample (Engine::set_clock_lateness)
    std::uint64_t frame{};
    std::map<std::int32_t, std::uint8_t> flags;
    std::map<std::int32_t, std::int32_t> counters;
    bool pad_input_enabled{};
    Cheats cheats;
    timed::State timed_run;
    OriginalPads pads;
    std::string random;                  // system generator state (fight::generator)
    std::int32_t point_no{};             // PLAYERPOINT's generate point (it survives stage loads)
    std::int32_t loader_teardown{};      // milli-fields the module reload before this load took (Engine::step, loader_teardown_cost)
    bool loader_common{};                // this load still reads BecText.igb and _common/sbiallse.igb (the first of a session)
    bool stage_active{};                 // beSystem +0x2C at the change (cleared by the loader's state 0)
    std::uint64_t serial{};                   // counts the snapshots of an engine
    // ActionManager's minimum of the random WAITCHECKs (80535A60): a global
    // of the original that a stage load keeps (WAITCHECK 'R' with 'S' sets
    // it, a later 'R' reads it in any stage). Snapshot version 44 (round
    // I1b's integration); a version 43 state loads it as 0.
    float random_wait_min{};
    ConsoleReset console_reset;               // the reset button and the controller's combination
    // Online co-op (online.hpp): the rules of the visit and the present
    // slots' personal session values (all off / empty offline).
    OnlineRules online;
    std::array<std::optional<PersonalSession>, 4> personal;
    // The loot boxes (0.2.6, FUSION_LOOTBOX D14): the Appraisal Keeper offers
    // his old list (no new menu) until the next stage load. Set only by a
    // restored 43 / 44 state, whose recorded presses met that list; a stage
    // load clears it. Snapshot 45, at the end.
    bool classic_keeper{};
    // The X-Data shop (0.3.0, dw4/engine/boost_price.hpp): it asks the prices
    // of 0.2.10 and before, in their windows, until the next stage load. Set
    // only by a restored state of version 47 or older, whose recorded presses
    // bought there; a stage load clears it. Snapshot 48, behind classic_keeper.
    bool classic_xdata{};
};
// (Its own values, and the two objects every copy of it shares: apart, so that
// encode_snapshot can copy the one without a share in the other.)
struct StageSnapshot : SnapshotValues {
    std::shared_ptr<const void> system;  // GameSystem copy
    std::shared_ptr<const void> sound;   // SoundManager streams
};

// Save state files: a snapshot as bytes and back (throws on damaged or
// foreign data). The canonical form zeroes the presentation-only fields
// (SnapshotForm); it is for hashes and comparisons and is not meant to be
// decoded into a running engine.
std::vector<std::uint8_t> encode_snapshot(const StageSnapshot& snapshot, SnapshotForm form = SnapshotForm::raw);
StageSnapshot decode_snapshot(std::span<const std::uint8_t> bytes);
// The bytes an older release wrote (43 to the current version; tests).
std::vector<std::uint8_t> encode_snapshot_as(const StageSnapshot& snapshot, std::uint32_t version);
// The snapshot layout version (kSnapshotVersion; protocols follow it).
std::uint32_t snapshot_version();
inline constexpr const char* kNewerState = "This state needs a newer version of the game.";

// What a host shows instead of the simulated picture (the gestures and
// the local camera): a parameter of Engine::render, never kept in the
// engine and never given to a simulating pass, so the run with one has the
// same states as the run without. While one is given, the picture is a pass
// of its own that changes nothing (every node on its peek path), after the
// step's traversal.
struct PictureOverrides {
    std::array<const ActorPose*, 4> poses{}; // a player slot's pose (its skeleton is the slot's model's); nullptr: the engine's
    std::vector<const Node*> hidden;         // subtrees this picture leaves out, their shadows too (WeaponManager::picture_parts)
    std::optional<FrameCamera> camera;       // local view and cull, only after the step's original traversal
    std::vector<const Node*> eye_hidden;     // too close to the eye, still visible to the light
    bool any() const { return camera || poses[0] || poses[1] || poses[2] || poses[3] || !hidden.empty() || !eye_hidden.empty(); }
};

// What the host asks of one picture (Engine::render). Presentation only.
struct PictureView {
    // Optional host inspection camera replacing the game camera (debug only).
    // It moves only the picture: the frustum cull and the view-dependent
    // choices of the traversal stay with the game camera.
    std::optional<FrameCamera> debug_camera;
    // Smooth motion: the previous step's picture camera view while the host
    // blends the picture between two steps (TraversalContext::
    // picture_previous_view).
    std::optional<Mat4> previous_view;
};

// The host changes an engine only through functions that open its heap first
// (DW4_ENGINE_ENTRY, dw4/state_scope.hpp) or, for a rare plain write, under
// DW4_ENGINE_WRITE (docs/ROLLBACK_D1.md).
class Engine {
    // (The first member: made before and gone after everything that names an
    // object of the host stores.)
    StoreMembership stores_;

public:
    explicit Engine(const std::filesystem::path& data_root);
    // An engine on resources already mounted (the tests: empty ones).
    explicit Engine(MountedResources resources);
    // The snapshot of the running stage's load (null before the first).
    const StageSnapshot* stage_snapshot() const { return snapshot_ ? &*snapshot_ : nullptr; }
    // On a new engine: the state of the snapshot, then the rest of the step
    // that started that stage load.
    void restore(const StageSnapshot& snapshot, std::uint8_t authorized_kuzuhamon = 0);
    // The same from the snapshot's bytes (encode_snapshot), decoded inside the
    // engine's own heap: the session's way (docs/ROLLBACK_D1.md; no part of a
    // decoded snapshot is shared with the host). Throws as decode_snapshot
    // does; the engine is then unchanged.
    void restore_bytes(std::span<const std::uint8_t> snapshot, std::uint8_t authorized_kuzuhamon = 0);
    // A hash of the simulated state (frame, stage, flags, players, models)
    // to check that a replay arrived where the session was.
    std::uint64_t fingerprint();
    Cheats& cheats() { return cheats_; }
    const Cheats& cheats() const { return cheats_; }
    // Online character creation is private. A guest never brings these
    // options into the host's world, nor into a checkpoint or a replay.
    bool set_creation_run(randomizer::Run run) {
        DW4_ENGINE_ENTRY(write);
        if (!randomizer::online_run(run, true)) return false;
        creation_run_ = run;
        return true;
    }
    randomizer::Run creation_run() const { return online_.enabled ? creation_run_ : cheats_.randomizer; }
    // Load failures must terminate a shared game rather than shrink the
    // randomizer pool on one peer. No effect on a successful load.
    bool lan_session() const { return lan_session_; }
    void set_lan_session(bool on) {
        DW4_ENGINE_ENTRY(write);
        lan_session_ = on;
    }
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    // One deterministic engine per process (6.12): the system generator is a
    // process-wide static that every construction reseeds, so an engine
    // constructed while an online engine runs would change that engine's
    // stream. Constructing an engine while an online one lives, or turning
    // an engine online while another lives, throws std::logic_error.
    static int live_engines();

    // ---- Seamless online co-op (docs/SEAMLESS.md 7; online.hpp,
    // online_membership.hpp). Nothing below acts while online().enabled is
    // off and the camera mask is 0.
    const OnlineRules& online() const { return online_; }
    // The additional form, by player. Asset availability is local and never
    // asked here. Online, every engine simulates exactly the slots admitted by
    // the relay, including clients using the fallback model. Offline and on
    // LAN a slot has her from its own story (grant_story_forms), which every
    // machine of a LAN game reads from the same cards.
    bool extra_forms_enabled() const; // any slot
    bool extra_forms_enabled(int slot) const;
    void set_kuzuhamon(int slot, bool enabled);
    void set_equip_any(int slot, bool enabled);
    void set_bonus_rates(BonusRates rates);
    // The level sync (online_level.cpp). The relay's order for this stage
    // group; none offline or for an invalid one. It only sets the order: the
    // slots follow at GENERATE (GameSystem::set_level_cap) or in
    // apply_level_sync, at a step where nothing holds them back.
    void set_guest_level(const GuestLevel& level);
    // What the order asks for `slot` now: 0, 0 for the exempt slot, a slot
    // that is not present and, without GuestLevel::gear_for_all, a player
    // whose own level is not above the cap.
    LevelCap wanted_level_cap(int slot) const;
    const timed::State& timed_run() const { return timed_run_; }
    // The party votes by holding Down together during a completed ride.
    // A stage snapshot starts before voting. Tick checkpoints can be mid-vote.
    static constexpr int kRideHold = 60;
    struct RideVote {
        int riders{}, holding{}, progress{};
    };
    RideVote ride_vote() const;
    void ride_arrival(std::string_view target, int point);
    randomizer::Run enemy_run() const {
        if (timed_run_.active() && timed_run_.rules.enemies)
            return {timed_run_.rules.enemies, randomizer::kRulesPlaces, randomizer::option::enemies_wave};
        return cheats_.randomizer;
    }
    const timed::Lobby& timed_lobby() const { return timed_lobby_; }
    void timed_notice(const timed::Rules& rules, std::uint8_t notice);
    void timed_clock(std::uint32_t minutes, std::uint32_t seconds);
    void timed_choice(int choice);
    timed::Lobby take_timed_choice();
    bool begin_timed_run(const timed::Rules& rules, timed::Home* private_home = nullptr);
    void timed_dissolve(const timed::Home& private_home);
    void timed_boss(int record, std::string_view model);
    // Round G-core: the call shop's run under the online rules (SYSgetPlayerNinzu
    // answers 4 for it; docs/SEAMLESS.md 8.8).
    bool online_callshop_closed() const { return callshop_closed_; }
    // Only between steps, at a tick every member applies. Turning online on
    // fixes the cheats to the room's (online_cheats: fast loading always on),
    // switches the console
    // reset off and records the present slots' personal session values.
    void set_online(const OnlineRules& rules);
    // The slots with their own box camera (OnlineRules::player_cameras); 0:
    // the one shared camera and the original single traversal.
    std::uint8_t player_cameras() const { return online_.player_cameras; }
    // A multi-member instance: online with two or more present members (the
    // exit port, the gate disc fork and the draw filters act only then).
    bool online_shared() const;
    // Presentation only: whose camera this machine's picture uses (the local
    // member's slot, 0..3). picture_slot() is the camera render() draws: the
    // view slot, or while its player is defeated the nearest living member's
    // (4.1); the view slot itself without per-slot cameras.
    // (It also tells the sound output whose own windows' sound effects this
    // machine plays, SEAMLESS.md 5.3.)
    void set_view_slot(int slot);
    int view_slot() const { return view_slot_; }
    int picture_slot() const;
    // Replays (catch-up, resync, resume): the side to take at each fork.
    void set_fork_sides(std::span<const ForkSide> sides) {
        DW4_ENGINE_ENTRY(write);
        fork_sides_.assign(sides.begin(), sides.end());
    }
    // Live play: this machine's slot, which decides its side at a fork
    // (NETsplit); -1 = none (the side that keeps the instance id).
    void set_split_identity(int slot) {
        DW4_ENGINE_ENTRY(write);
        split_identity_ = slot;
    }
    int split_identity() const { return split_identity_; }
    // A NEXTSTAGE waits for its load step (read-only).
    std::optional<std::string_view> pending_stage() const {
        return pending_stage_.empty() ? std::nullopt : std::optional<std::string_view>(pending_stage_);
    }
    // 6.5: LEAVE and INTENT wait for a membership-safe step, JOIN for a
    // joinable one (pad input enabled, no demo record, no SUBWND program,
    // not loading, presenting, no fork pending; joinable adds: not a hub or
    // UI stage, no boss lock).
    bool membership_safe() const;
    bool joinable() const;
    // A hub or UI stage (stagML02, stagML11-14, stagIS*): solo instances.
    static bool hub_stage(std::string_view stage);
    // The session context (3.7): what must be equal for two members to play
    // in one stage. 0 without a running board quest, else twice the quest's
    // number (1-6) plus 1 once that quest's own step is done.
    std::uint64_t session_context_hash() const;
    // The personal session values of a slot (online: the slot's own; the
    // only present member, or offline: the engine-wide values).
    PersonalSession personal_session(int slot) const;
    // The dungeon this engine's world was in last (3.7).
    DungeonState dungeon_state() const;
    // A slot's player data for a join, a co-arrival or keeping aside.
    PlayerCarry carry_player(int slot) const;
    // Before a step (at the JOIN's tick, when joinable()): the member enters
    // the running stage at `entrance_point`'s point group (any species: its
    // packages load now), with SQ_ENTR, its HUD panels and its capsule.
    // `spawn` 0-3 (a 0.2.6 travel): next to join_anchor(spawn)'s player at
    // place_next_to, decided from the state before this JOIN; no anchor (or
    // kJoinSpawnEntrance): the entrance point.
    bool online_join_player(int slot, const PlayerCarry& carry, int entrance_point, int spawn = kJoinSpawnEntrance,
                            bool kuzuhamon = false);
    // The member a travel JOIN appears next to: slot `spawn` when ready,
    // else the lowest present slot that is ready; -1 for none or an entrance
    // spawn.
    int join_anchor(int spawn) const;
    // Session::apply_events' hold of a travel JOIN `waited` ticks after its
    // tick: while no member is ready, up to kJoinSpawnWaitTicks.
    bool join_spawn_waits(int spawn, std::uint32_t waited) const;
    // 0.2.6 travel (online_travel.cpp; nothing here changes the state): a
    // present member a travelling joiner may appear next to: not leaving,
    // alive with its model, on the ground (no jump, no fall), under its own
    // control (no OFCTRL) and in no scene of its own.
    bool join_spawn_ready(int slot) const;
    // The stage's own spacing of its four players (entrance group 0: the
    // first point's distance to its nearest other one), within a sane band.
    float join_spacing() const;
    static constexpr float kJoinSpacingMin = 4.0f, kJoinSpacingMax = 20.0f, kJoinSpacingFallback = 10.0f;
    // Where `slot`'s player appears next to `anchor`'s: behind, at either
    // side, then in front of it at join_spacing(), the first spot with no wall
    // on the way out from the anchor, ground in the anchor's own floor window
    // (CHECKLAND as its cylinder) within half the spacing of its height, no
    // other player on it and off every mat (MATCTRL box, grown by the
    // joiner's half-width) the anchor does not stand on: an exit, a floor
    // portal, a pit, an event's trigger; else the anchor's exact spot.
    // Facing the way the anchor faces. Nullopt without the anchor's model.
    // The same result on every machine (shared state, no trigonometry).
    // `front_first` (a staff drop, slot -1): in front of the anchor first,
    // then its -X side, its +X side, behind it.
    std::optional<Mat4> place_next_to(int slot, int anchor, bool front_first = false) const;
    // The floor `slot`'s player gets at `at`, none where it cannot stand: no
    // floor within `step` of that height, a wall at its cylinder, or a mat
    // (MATCTRL box, grown by its half-width). What the GM's /tp in a hub
    // stage asks. `travel`, the lobby fast travel (0.3.2): the walls are
    // asked at the floor found, the signs of the places (matf*) are allowed
    // and the players' ring (limit_Circle) is left out, which stands round
    // the old spot and follows the players. Offline too; reads only.
    std::optional<float> standing_floor(int slot, const Vec3f& at, float step, bool travel = false) const;
    // The lobby fast travel's way to another part (lobby_travel.cpp): every
    // player here leaves as through an exit, NEXTSTAGE as named.
    void lobby_depart(const std::string& stage, int point);
    // The staff command /spawn: up to `count` spots in front of `slot`'s
    // player for monsters with the collision cylinder of that model: 30 units
    // ahead and to 60 degrees either side, then 45, then beside the player.
    // Each has a way on the ground without a wall, room for the monster, a
    // floor within half the distance of the player's height, no mat, and no
    // player, enemy or other spot near. Facing the player. Fewer spots than
    // asked for when there is no room (never the player's own spot). The
    // same on every machine, as place_next_to.
    std::vector<Mat4> spawn_spots(int slot, std::string_view model, int index, int count) const;
    // Before a step (LEAVE, when membership_safe()): the slot's player, HUD
    // panels, quick panel, item label, capsule and weapon go; joined off.
    void online_remove_player(int slot);
    // Before a step (a LEAVE that waits for a membership-safe step, 6.5):
    // the slot plays the neutral, connected pad and its prompts and windows
    // take the leader's pad until the LEAVE applies.
    void online_mark_leaving(int slot);
    // A LAN game (no online rules), before every step from the one on at which
    // a player is gone, on every machine alike: the slot stays joined and its
    // Digimon stands where it was, so every script still counts it. The slots
    // `playing` (a bit each) are left; floor switches that wait for more
    // players go on by themselves (floor_switches.hpp).
    void lan_players_left(std::uint8_t playing);
    // Before a step: a port choice of a present slot (round S3 uses
    // go_without; give_up forks the defeated member off alone).
    void online_intent(int slot, IntentKind kind, int argument);
    // Release 0.2.6, the GM tools (online_staff.cpp, 026_GM_design.md 3.1):
    // before a step, a STAFF event at its tick (op.waited: the steps since
    // that tick). It joins OnlineRules::staff.pending; every online step
    // applies, before its simulation, the waiting ops whose slot is
    // staff-safe, in their order, one queue per slot. An op for a slot that is
    // not present ends at once as moved; so do the waiting ops of a slot that
    // leaves this engine (a LEAVE, the other side of a fork). An id that
    // waits or is in a ring already is dropped (a faulty relay's second).
    void online_staff(const StaffOp& op);
    // Staff-safe for `slot` (026_GM_design.md 3.1): present and not leaving,
    // the engine membership-safe (not loading, no demo record, no shared
    // window, no fork pending), no own window or scene of the slot; for a
    // presence op also its player generated and alive.
    bool staff_safe(int slot, bool presence) const;
    // An op whose slot is staff-safe but that still waits for its own reason:
    // a data op in a UI stage (stagIS*); a level, skill, boost or HP / MP op
    // on the current form while the player is not ready or at 0 HP; a
    // teleport while the slot's or the target's player is not where a
    // traveller could appear (join_spawn_ready); a spawn while the slot's
    // player is not (its list and clear do not wait).
    bool staff_op_waits(const StaffOp& op) const;
    // The ops finished since the last call, with their slots (the client's
    // STAFF_DONE). Not simulation state: a restore starts with none.
    std::vector<std::pair<int, StaffDone>> take_staff_results();
    // 0.2.6 security round (relay-1, 026_SECURITY_carry.md): the client hands
    // a slot's waiting ops back when a JOIN or a co-arrival replaces this
    // engine (the carry holds no staff part): they end as moved, in queue
    // order (take_staff_results gives them), the ring and the one-hit / God
    // bits stay. Callable while parked. Returns the count.
    int staff_hand_back(int slot);
    // The GM tools' one-hit and God for a slot (026_GM_design.md 4): the
    // offline cheat, or online the slot's staff bit (OnlineRules::staff,
    // set only while the slot's player is alone; 0 offline). Read at the
    // four places: the damage a player's shot deals (one-hit), change_hp,
    // MDLaddHp and poison (God).
    bool one_hit_for(int slot) const;
    bool god_for(int slot) const;
    // The staff command /spawn (op 18, online_spawn.cpp), from shared state
    // only: the same on every engine of a stage group. The monsters this
    // stage can show, bit i for kSpawnModels[i] (0: none, also in a hub or UI
    // stage and in the stages /spawn refuses).
    std::uint32_t spawnable_monsters() const;
    // The enemy row a spawned one gets here (its strength), -1 for none.
    int spawn_record(int monster) const;
    // The prefetch is an optimization. A checkpoint and the sealed op work
    // from the same immutable disc data without a running worker.
    SpawnRead prepare_spawn(int monster);
    bool spawn_donor(std::string_view name) const { return spawn_donors_.contains(name); }
    bool staff_caller();
    // Whether a boss of the stage stands: no new ones, the spawned ones go.
    bool spawn_boss_here() const;
    // The spawned monsters that are generated, their copies included.
    int spawned_monsters() const;
    // Round I1a (docs/SEAMLESS.md 19.6.5): HOME, before a step (a stamped
    // event, at a membership-safe step): exactly the present slots of `mask`
    // take the home departure, defeated or not: the gate disc's records
    // without SYSsetGateStage (the windows closed, SQ_EXIT, the fade,
    // NEXTSTAGE stagML11 point 3). Every present slot: the original group
    // move; part of them: a fork of ForkKind::home (no side rule). Returns
    // whether this copy departs.
    bool online_home(std::uint8_t mask);
    // 19.6.10: the same departure for this engine alone, the local way home of
    // a solo engine whose instance the relay no longer knows (no relay
    // instance holds it, nobody joins or logs it). False (nothing done) unless
    // online, solo and membership-safe.
    bool online_depart_home();
    // Round I1b (docs/SEAMLESS.md 19.30.7): GO, before a step (stamped events
    // at a membership-safe step, every GO of the step together): the slots of
    // `mask` that are present, not leaving and alive go along to `stage` and
    // `point` (the stage group they join is already there: the target is taken
    // as named, the zone shuffle's remap is skipped). The leavers follow the
    // exit's side rule (exit_leavers: the defeated go along when no living
    // member stays); every present slot: the original group move; part of
    // them: a fork of ForkKind::go. In the leavers' copy the exit port's
    // departure runs (the controls off, the fade, SQ_EXIT, SETGENERATEPOS,
    // NEXTSTAGE) with a HEADING. Returns whether this copy departs (false when
    // the mask drops to nothing: the GO does nothing on every engine alike).
    bool online_go(std::uint8_t mask, const std::string& stage, int point);
    // Round I1b's scenario hooks (the client's development builds only, the
    // TEST event of docs/ROUND_I1B_GO_NOTES.md), before a step at a tick
    // every member applies: hook 1 defeats the slot's player (0 HP and
    // SQ_DEAD, as poison's last tick does); hook 2 keeps the engine neither
    // membership-safe nor joinable for `argument` steps (a shared scene's
    // stand-in); hook 3 puts the slot's player onto the mat "mat" + letter
    // (bits 8-15) + number (bits 0-7) (a walk through a floor the test
    // characters do not survive; the mat's script runs as for a walk-on).
    // Online only; nothing of hook 2 is in the snapshot or the fingerprint
    // (it is never set offline, and no join or resync happens while it
    // holds: joins wait for joinable()); hooks 1 and 3 change the world as a
    // step would.
    void online_test_hook(int slot, int hook, int argument);
    int online_test_busy() const { return online_test_busy_; }
    // 19.8.3 (M2): a parked DISSOLVE redirected: the pending stage and the
    // generate point (PlayerPointManager's point) replaced, as a NEXTSTAGE to
    // that stage and point would have set them. Only between set_barrier
    // (BARRIER_OK) and the load step's apply_barrier. Protocol 57 also
    // redirects the solo fallback of a staff JOIN after a HOME departure.
    bool redirect_pending_stage(std::string stage, int point, bool join_redirect = false);
    // Inside a step (the online overrides, Lua NETsplit): a fork of the
    // present members; `mask` is the side that continues the script run
    // (ForkKind). The side rule for defeated members applies. Returns whether
    // this copy is on that side. The other side's players are despawned at
    // the end of the step; take_split() reports it once.
    bool online_split(std::uint8_t mask, ForkKind kind);
    std::optional<SplitResult> take_split();
    // An exit the local copy takes (the funcStageChange port or the gate
    // disc, 5.2), once, for the client's HEADING.
    std::optional<ExitHeading> take_heading();
    // A demo record posted STAGECTL NEXTSTAGE `delay` frames ahead (the
    // lobby gate's menu, a solo instance's funcStageChange): online, in a
    // one-member instance, this announces the departure as a heading (3.4:
    // members who take the same gate within seconds arrive together).
    // Observe-only (nothing of it is in the fingerprint or the snapshot).
    void note_departure(std::string_view stage, int point, std::int64_t delay);
    // Round I1b (docs/SEAMLESS.md 19.7.4): in a hub stage, the stage and
    // point the own player's next confirming press (A on the open cursor
    // menu) would start, when that press leads out of the hub stages: the
    // lobby gate's destination select and the return mat (the census in
    // online_departure.hpp). Read-only; nothing while no such menu takes
    // input. `own_slot` is the slot whose pad must be the menu's reader.
    std::optional<DepartureChoice> pending_departure_choice(int own_slot) const;
    // The exit port's state for this machine's texts and draw filter.
    const ExitPromptView& exit_prompt() const { return exit_view_; }
    // The subtrees this machine's picture leaves out in a multi-member
    // instance (4.3, 5.2): other members' item name lines and exit prompts.
    // Presentation only; render()'s picture pass skips them.
    void picture_hidden_roots(std::vector<const Node*>& out);
    // The floor map in a picture with per-slot cameras (round fix-map's
    // review): the offsets (parent space) that centre every floor map this
    // machine draws, and the cursors on it, on its picture slot's player
    // instead of on all players. Presentation only; render()'s picture pass
    // moves those nodes by them.
    void picture_map_shifts(std::vector<std::pair<const Node*, Vec3f>>& out) const;
    // While parked after the barrier tick: BARRIER_OK, applied in the load
    // step right before begin_stage_load.
    void set_barrier(const BarrierResult& barrier);
    bool barrier_set() const { return barrier_ != nullptr; }
    // At game_started only (barriers go through set_barrier): FLAG,
    // FLAGFOLDER and COUNTER become the room story's.
    void apply_room_story(const RoomStory& story);
    // The running stage's load snapshot as bytes (empty before the first).
    std::vector<std::uint8_t> snapshot_bytes(SnapshotForm form) const;
    // Catch-up replays: no port events (the host renders no audio).
    void set_replay(bool on);
    bool replay() const { return replay_; }
    // The net fingerprint (6.9): fingerprint() plus the generator state,
    // the models' rotations, the sound manager's random value, the online
    // rules, the personal values, the cameras' state and the session context.
    std::uint64_t net_fingerprint();
    // boss_lock (6.5): no caller in release 0.2.6 (the owner's decision: a
    // boss fight stays joinable, docs/SEAMLESS.md 5.1 / 19.9.3); unit tests
    // set it. Cleared at every barrier.
    void set_boss_lock(bool on) {
        DW4_ENGINE_ENTRY(write);
        online_.boss_lock = on;
    }
    // The lowest present slot (0 offline).
    int leader() const;
    // SYSsetGateStage ran: the present slots' personal GATESTAGE follows the
    // engine-wide one (online; 3.7).
    void online_gate_stage_set();
    // FLGset ran: a personal value that joinable stages use as well (63, 64,
    // 508) follows in every present slot (online; 3.7).
    void online_personal_flag_set(std::int32_t flag, std::uint8_t value);
    // Protocol 58: the return home of a guest who leaves with a gate stage its
    // own story has not opened (GameEngineLink::set_barrier): the engine-wide
    // GATESTAGE and the slot's personal one go back to none, so the lobby's
    // return mat stays off. Before the own DISSOLVE only.
    void online_forget_gate_stage(int slot);
    // The trigger slot of the running script (5.1): the member that stepped
    // on a mat, the player that shot a hit, -1 none. Demo works keep the
    // trigger of the script run that started them.
    int trigger_slot() const { return trigger_slot_; }
    class TriggerScope {
    public:
        TriggerScope(Engine& engine, int slot) : engine_(engine), saved_(engine.trigger_slot_) { engine.set_trigger(slot); }
        ~TriggerScope() { engine_.set_trigger(saved_); }
        TriggerScope(const TriggerScope&) = delete;
        TriggerScope& operator=(const TriggerScope&) = delete;

    private:
        Engine& engine_;
        int saved_;
    };
    // 7.4: the pad a reader of RAM index `index` gets (SelectCtrl windows,
    // the film skip): offline and in a one-member instance `index` itself;
    // online, index 0 of a window with a present trigger reads the trigger's
    // pad, an absent or leaving index or one without a trigger the leader's.
    int pad_reader_slot(int index, int trigger) const;

    // ---- Own windows and scenes online (docs/SEAMLESS.md 5.3, round 63;
    // online_scenes.cpp). Online in a stage that is not a hub or UI stage, a
    // member's status window (START in a group) and the scenes of the class
    // local_scene (NPC talks and map recorders, the hit_n_* scripts) belong
    // to that member alone. Solo START uses the original pause. Own windows
    // and scenes run in the
    // simulation like everything else (every engine of the instance runs them
    // with that member's sealed pads), but they never pause the instance:
    // inside their scope the instance-wide commands are narrowed to the
    // member's slot (PLAYER -1 OFCTRL / ONCTRL, STAGECTL PADINPUT, LAYERCTL)
    // or left out (ENEMY -1 OFCTRL / ONCTRL, GENERATER and category freezes,
    // the quest timer's stop), and their window models, cursors and text lines
    // are the member's own copies, which only its machine draws and whose
    // sound effects only it hears. Offline, in a hub stage and in the replay
    // of an offline save state nothing of it acts.
    bool scenes_scoped() const;
    // The slot whose own window or scene runs right now (-1: none).
    int scene_scope() const { return scene_scope_; }
    // The member whose own copy a window model's, cursor's or action's RAM
    // name is ("name@slot", make_window_copy; -1: an original's name).
    static int own_copy_slot(std::string_view name);
    // The original's name of a copy's ("name@slot" -> "name"); an original's
    // name as it is.
    static std::string_view own_copy_source(std::string_view name);
    class SceneScope {
    public:
        // `slot` -1 leaves the scope (an unscoped delivery inside a scoped one).
        SceneScope(Engine& engine, int slot);
        ~SceneScope();
        SceneScope(const SceneScope&) = delete;
        SceneScope& operator=(const SceneScope&) = delete;

    private:
        Engine& engine_;
        int saved_scope_;
        int saved_trigger_;
    };
    // ---- Far sounds (sound_origins.cpp, docs/SEAMLESS.md 5.3): where a sound
    // started now comes from and whose it is, so that each machine's output
    // plays it only while its source is in that machine's picture. Online
    // outside the hub stages only; presentation, read by nothing in the
    // simulation.
    const SoundOrigin& sound_origin() const { return sound_origin_; }
    // A script the member `slot` triggered: its sounds are that member's, at
    // its Digimon. Empty for -1.
    static SoundOrigin member_origin(int slot);
    // The quick panel or an exit prompt of the member `slot`.
    static SoundOrigin own_window_origin(int slot);
    // The exit prompt's models (i_zzstchgwb, i_zzstchgwn): row N is the member
    // N's, left out of the other members' pictures (picture_hidden_roots).
    static bool prompt_window(std::string_view model) { return model == "i_zzstchgwb" || model == "i_zzstchgwn"; }
    // What a delivery or a demo work goes on with: the origin it took, or its
    // trigger's when it has none (after a restore: the state keeps triggers).
    static SoundOrigin origin_or_trigger(const SoundOrigin& origin, int trigger);
    class OriginScope {
    public:
        OriginScope(Engine& engine, SoundOrigin origin) : engine_(engine), on_(engine.scenes_scoped()) {
            if (on_) {
                saved_ = std::move(engine.sound_origin_);
                engine.sound_origin_ = std::move(origin);
            }
        }
        ~OriginScope() {
            if (on_) engine_.sound_origin_ = std::move(saved_);
        }
        OriginScope(const OriginScope&) = delete;
        OriginScope& operator=(const OriginScope&) = delete;

    private:
        Engine& engine_;
        bool on_;
        SoundOrigin saved_;
    };
    // The messenger's hook for a message inside a scene scope: rewrites the
    // target (a window model to the member's own copy, made on first use; the
    // index of PLAYER -1 to the member's slot) or keeps the message from the
    // instance (false). `storage` holds a rewritten name.
    bool scope_message(std::string_view category, std::optional<std::string_view>& name, std::int32_t& index,
                       std::string_view command, Packet& packet, std::string& storage);
    // The member's own copy of a window text line: TextCtlManager asks for it
    // inside a scope. `child` is the line switch's child that holds the line
    // node `line`; its copy becomes a new child of `parent` (hidden, `index`
    // its place), the line node's copy is returned (nullptr: none).
    Node* scene_copy_line(const Node* child, const Node* line, Node* parent, std::size_t& index);
    // A slot's own status window or own scene (presentation, the exit port's
    // busy rule, the name tags); busy_slots(): a bit per such slot.
    bool own_window_open(int slot) const;
    bool own_scene_running(int slot) const;
    std::uint8_t busy_slots() const;
    // The slot's own windows and scenes end at once (a LEAVE, the other side
    // of a fork): the window closes without its close sequence, the scene's
    // works stop, its copies hide and its layer filter goes.
    void end_own_scenes(int slot);
    // A talk (a hit_n_* script) in the talking member's own scope. While
    // another member's own talk runs, the script's DMgetCount answers 1 (its
    // busy path): talks wait for each other, as the original's one talk at a
    // time; status windows and exits do not wait for them.
    void run_own_talk(int slot, const std::string& script);
    // STAGECTL PADINPUT inside a slot's scope: that slot alone reads the
    // neutral pad (pads()).
    std::uint8_t scoped_pads_off() const { return scoped_pads_off_; }
    // A member's player in its own window or scene stands without its input
    // (the window's or the talk's cursors read the pad) but keeps its control:
    // it can be hit, which the original's OFCTRL would prevent (hit_check
    // takes no hit while _isOnCtrl is clear). `window`: the status window's
    // hold, else the scene's (its PLAYER OFCTRL / ONCTRL); the player stands
    // while either holds. player_pad: the pad the player model reads.
    void hold_own_input(int slot, bool window, bool on);
    // The scene holds of the members without an own scene left (the demo
    // manager, after its works ran).
    void release_scene_holds();
    bool own_input_held(int slot) const {
        return slot >= 0 && slot < 4 && ((own_window_hold_ | own_scene_hold_) & (1u << slot)) != 0;
    }
    const PadState& player_pad(int slot) const {
        const int s = slot < 0 ? 0 : slot > 3 ? 3 : slot;
        return own_input_held(s) ? kFifthPads[std::size_t(s)] : pads()[std::size_t(s)];
    }
    // Simulation entries that found another MXCSR than 0x1F80 and repaired
    // it for their duration (diagnostics, 6.12).
    static std::uint64_t mxcsr_repairs();

    // ---- Round J: the tick state (tick_state.hpp, docs/SEAMLESS.md 6.13.2).
    // Online only. A state-safe tick: online in a joinable kind of stage (no
    // hub or UI stage), the stage active and loaded, no stage pending, no
    // teardown, reboot, held field, barrier or fork, the transient fields
    // empty between steps (script depth 0, no trigger or scene scope, no demo
    // under construction, no model script context) and, until the later
    // lanes cover them, no SUBWND program and no exit port running.
    bool state_safe() const;
    // Why not (diagnostics; "" when state_safe()).
    std::string state_unsafe_reason() const;
    // A window can be rewound in memory even while a portable tick state
    // cannot describe it. A transition, movie or card request cannot.
    enum class PreviewHold { none, gate, loading, fork, movie, card };
    PreviewHold preview_hold();
    // Between steps at a state-safe tick (throws std::logic_error otherwise).
    std::vector<std::uint8_t> save_tick_state(TickForm form = TickForm::raw);
    // Between steps, into an engine whose topology equals the taker's (the
    // same visit rebuilt to the state's frame, or the taker itself): every
    // section overwrites the mutable fields it names. Throws TickStateError
    // (the section) on a damaged or foreign state; the engine is then
    // unusable for the instance (the caller falls back).
    void apply_tick_state(std::span<const std::uint8_t> bytes, std::optional<std::uint8_t> authorized_kuzuhamon = std::nullopt);
    // XXH64 of the canonical form.
    std::uint64_t tick_state_hash();
    // A demo record's port in the tick state (online_exits.cpp).
    void tick_port(TickArchive& a, std::function<int(Engine&)>& port);
    // The visit's load end: the frame after the first step of this stage's
    // load whose end found the stage active and the loader idle (0 before).
    std::uint64_t load_end_frame() const { return load_end_frame_; }
    // A test of the checkpoint path's suspicion rule (scenario JS, the host
    // of a development build sets it): the tick state leaves the model RAMs'
    // HP out, so a rebuild keeps the values of its load end and drifts.
    // Never read by the simulation.
    static void set_tick_state_skip_hp(bool on);
    static bool tick_state_skip_hp();
    // The topology hash (files in order, every manager's RAM count, the
    // messenger rows, the schedule order, the owned nodes).
    std::uint64_t topology_hash() const;
    // The topology journal (6.13.2 step 3; online only, read by nothing in
    // the simulation): the operations that change the topology after the
    // stage's load began, in their order with their frames, at the level
    // where they act: a package load (load_common_now), a member's own copy
    // of a window model (make_window_copy) and of a window's text lines
    // (TextCtlManager's copies). apply_tick_state re-runs the entries the
    // reader lacks before it checks the topology hash.
    struct TopologyEntry {
        enum Kind : std::uint8_t { package = 1, window_copy = 2, line_copies = 3, spawn_donor = 4 };
        std::uint64_t frame{};
        std::uint8_t kind{};
        std::string text, text2;
        std::int32_t a{}, b{};
        bool operator==(const TopologyEntry&) const = default;
    };
    void journal(TopologyEntry entry) {
        if (!online_.enabled) return;
        entry.frame = frame_;
        journal_.push_back(std::move(entry));
    }
    const std::vector<TopologyEntry>& topology_journal() const { return journal_; }

    // One fixed 60 Hz simulation step.
    // Pre-0.2.8 offline save states recorded the D-pad before weapon cycling.
    // `travel` (0.3.2): the lobby fast travel's window may open in this step
    // (lobby_travel.hpp). Like legacy_controls a property of the step, kept in
    // the save state's pad log; a caller that names none leaves it closed.
    // `repairs` is false only for a step of a save state a game up to 0.56.0
    // made: it replays as that game computed it (repairs()).
    void step(const std::array<PadSample, 4>& samples, bool legacy_controls = false, bool travel = false, bool repairs = true,
              bool rules_071 = true);
    bool rules_071() const { return rules_071_; }
    bool legacy_controls() const { return legacy_controls_; }
    // The simulation's repairs of 0.3.2 hold in every step played: the status
    // effects end with their model, the last boss's mechas find their merge
    // point, no drop lies behind a barrier that only stops players.
    bool repairs() const { return repairs_; }
    bool travel_allowed() const { return travel_allowed_; }
    // The player of `slot` has the aim help on in this step (pad_button::aim in
    // its sample; an absent or leaving slot has not) and the stage runs with the
    // new fight rules.
    PadStick strike_vector(int slot) const {
        return slot >= 0 && slot < 4 ? strike_vector_[std::size_t(slot)] : PadStick{};
    }
    bool aim_help(int slot) const {
        return slot >= 0 && slot < 4 && aim_help_[std::size_t(slot)] && (play_rules_ & play_rule::kFightRules) != 0;
    }
    // The travel window's page "Players": the host's own list (online, in the
    // private lobby only), null for no such page. The host keeps it alive
    // while it is set. Never in a snapshot, a tick state or a fingerprint.
    void set_travel_players(travel::PlayersLink* link);
    travel::PlayersLink* travel_players() const;
    // Collect the draw list for the current state. The original's picture is
    // the step's scene traversal itself; in the rollback arena and with a
    // camera per member it is a pass of its own behind traverse_scene(), which
    // render() runs first where this step has none yet. That pass writes
    // nothing into the engine (docs/ROLLBACK_D2.md).
    // `shadow` (optional) receives the projected-shadow light and casters.
    // The lists the caller gives are host memory and stay it: whatever the
    // engine puts into them (light lists, skin palettes) is made on the host
    // heap, and they are cleared there. Their pointers (nodes, geometry,
    // textures) are the engine's: good until its next step or restore.
    void render(std::vector<DrawItem>& out, FrameCamera& camera, Vec4f& clear_color, ShadowFrame* shadow = nullptr,
                const PictureView& view = {}, const PictureOverrides* overrides = nullptr);
    // Gestures affect only the host's picture, never the step's traversal.
    void render(std::vector<DrawItem>& out, FrameCamera& camera, Vec4f& clear_color, ShadowFrame* shadow, const PictureOverrides* overrides) {
        render(out, camera, clear_color, shadow, {}, overrides);
    }
    // The scene traversal of render(..., shadow) without the draw lists, for
    // pictures that are not shown (test runs, catch-up steps, save state
    // replays). The traversal advances animation clocks, motion combiners,
    // LOD choices and recorded matrices, which the simulation reads, so a
    // picture the original draws must be traversed either way.
    void traverse_scene();
    // Test tool (EnemyWatch): the draw list of the current state on a pass
    // that changes nothing, as the picture `view` culls it or without any cull.
    void watch_items(std::vector<DrawItem>& out, FrameCamera& camera, bool culled, const PictureView& view = {});
    // The renderer's widescreen widening of perspective projections (the x
    // scale it applies, 1 for 4:3): render() draws the subtrees the
    // original's cull skips that lie inside the wider picture, without
    // their updates. Presentation only; simulation never reads it. (Not a
    // parameter of render(): the far sounds of a step ask for it too,
    // SoundManager::follow_sounds.) The host sets it every picture.
    // (Kept beside the state, in the PictureCache.)
    float picture_widen() const;
    void set_picture_widen(float widen);
    // The PC's third title menu entry "Online" below Game Start and Option
    // (TITLE2, title.cpp): while the host sets it, the cursor goes down from
    // Option to it, and A there sets the request for the host (which
    // opens its online screens over the menu; the menu stays). Off in every
    // new engine. The host can also show it after a return to the title
    // with an online session still running. Neither field is in a snapshot
    // or the fingerprint. (The host sets the entry every pass; only a change
    // writes.)
    bool title_online_entry() const { return title_online_entry_; }
    void set_title_online_entry(bool shown) {
        if (title_online_entry_ == shown) return;
        DW4_ENGINE_ENTRY(write);
        title_online_entry_ = shown;
    }
    bool title_online_request() const { return title_online_request_; }
    void request_title_online() { title_online_request_ = true; } // (TITLE2, inside a step)
    // Whether the request stood; it is then gone.
    bool take_title_online_request() {
        if (!title_online_request_) return false;
        DW4_ENGINE_ENTRY(write);
        title_online_request_ = false;
        return true;
    }
    // TITLE2 GAMESTART sets it (the title's Game Start, every time: Game
    // System::game_started stays set once a game ran, and the option menu's
    // reload sets that too); an online host applies the room's story and
    // modes on that step and clears it (clear_game_start). Like the two above:
    // not in a snapshot or the fingerprint, read by nothing in the simulation.
    // This and the two fields below: only the engine sets them, inside a step;
    // the host reads them.
    bool title_game_start = false;
    // Round G-core (docs/SEAMLESS.md 8.8): player 1 made or called a character
    // while LOADCTRL2 is not in title mode and the online rules are on
    // (reset_common and link_common put that box's own story into the common
    // FLAG / FLAGFOLDER / COUNTER and the modes to 0, outside the title's Game
    // Start). The online host treats it as the title's Game Start: the
    // confirmed room story and the room's modes replace them in that step.
    // Only the call shop reaches it, and that is closed online; this is the
    // net. Never raised offline. Like title_game_start: not in a snapshot or
    // the fingerprint, read by nothing in the simulation.
    bool common_rebuilt = false;
    // Local title selector only. The relay checks its own account role on
    // admission. Never save this on a card or send it in a checkpoint.
    bool title_test_account = false;
    // The host has taken note of title_game_start and common_rebuilt.
    void clear_game_start() {
        if (!title_game_start && !common_rebuilt) return;
        DW4_ENGINE_ENTRY(write);
        title_game_start = false;
        common_rebuilt = false;
    }
    // Round G-core: the call shop (stagML11's callshop.lua) was refused under
    // the online rules (its own NINZU = 4 branch ran instead of the call); the
    // online host shows the hint when the count rose. Host field like the above.
    int callshop_refused = 0;
    // What the pictures keep between them, outside the state
    // (dw4/engine/picture_cache.hpp).
    PictureCache& picture_cache() const { return *picture_; }
    // Per-scene draw statistics for diagnostics.
    std::vector<std::string> scene_report();

    void request_stage(std::string name);
    // False after the step that took a stage change (NEXTSTAGE, 80347F2C)
    // and in the step that tears the stage down: the original presents no
    // new picture from then on, the screen keeps the last one until the
    // loader draws (Dolphin: the XFB of the teardown's frame still holds the
    // opening's last picture, after its end and after a skip; black from the
    // frame after it). A reboot presents black.
    bool presenting() const { return rebooting_ || (pending_stage_.empty() && !torn_down_); }
    // The console reboots (ConsoleReset): from the step beSystem saw the reset
    // button's release on, the picture is black and nothing runs; after
    // kRebootFields more steps the host starts a new engine on the boot stage
    // (the disc's apploader has loaded the game again).
    bool rebooting() const { return rebooting_; }
    bool reboot_due() const { return rebooting_ && reboot_fields_ >= kRebootFields; }
    // The steps the reboot stays black before the new engine starts: Dolphin
    // shows "Licensed by Nintendo" 258 fields after the latched release
    // (work/dref/r29reset d_reset3s: release at dframe ~5700, license
    // dframes 5958-6115, the memory card window from 6122, the cold boot's
    // pictures 78-235 / 242 shifted by 5880), the port's own start shows it
    // at its frame 77 (d_boot / p_boot): the reset, the apploader loading the
    // game from the disc again and the OS start before the first picture
    // take the other 181. The new engine then boots as at power-on.
    static constexpr int kRebootFields = 258 - 77;
    // beSystem +0x5F (ConsoleReset::set_enabled).
    void set_reset_enabled(bool enabled) {
        DW4_ENGINE_ENTRY(write);
        console_reset_.set_enabled(enabled);
    }
    const ConsoleReset& console_reset() const { return console_reset_; }
    const std::string& stage_name() const { return stage_name_; }
    // The world clock as the last update sampled it (8028AF84 at the start of
    // each frame): it stays while the update covers more fields (held()).
    std::int64_t time() const { return time_; }
    std::uint64_t frame() const { return frame_; }
    // An update that waits for retraces inside it (VIWaitForRetrace: Sofdec's
    // open 802ADC8C reads the movie's header, the movie codec 802AE8B8 waits
    // once in every frame of a movie) covers more fields: the next `fields`
    // steps run no update, the game's picture and input stay, only the
    // per-field work goes on (the CRI servers, Manager::update_held).
    void hold_update(int fields) { hold_fields_ = std::max(hold_fields_, fields); }
    // The last step was such a covered field (no update ran in it).
    bool held() const { return held_; }
    // The frame starts late (ns after its retrace; 0 by default) from the next
    // update on: a higher-priority thread's work on every retrace, Sofdec's
    // decoder while a movie plays (SoundManager), takes the CPU first, so
    // the update samples the world clock later (Dolphin: 0.005..0.022
    // field, 0.011 on average, on time again from the frame after the codec
    // took the last but one picture); the stage change's module reload
    // (Engine::step) makes the update after it late by its fraction of a
    // field.
    void set_clock_lateness(std::int64_t ns) { clock_lateness_ = ns; }
    // The retrace of the last update plus the fields since: the VI clock of
    // the per-field work (time() without the frame's lateness).
    std::int64_t vi_time() const { return time_ - applied_lateness_ + field_time(frame_) - field_time(update_frame_); }
    // World time added by the last step (one NTSC field).
    std::int64_t frame_delta() const { return field_time(frame_) - field_time(frame_ ? frame_ - 1 : 0); }
    // beSystem's frame step (80316258, 0x80316320..0x8031635C): the world
    // time the last step really added (after a DW4_CLOCK_FILE replay, unlike
    // frame_delta) as a float of frames, (float)delta / 16666667.0f
    // (flt_804271BC), unquantised. The model subcommands count their delays
    // with it (80310754) and the player's Slam double-tap timer runs down by
    // it (8034C78C).
    float system_step() const { return float(world_delta_) / 16666667.0f; }

    Messenger& messenger() { return messenger_; }
    DemoManager& demo() { return demo_; }
    SceneCache& scenes() { return scenes_; }
    const MountedResources& resources() const { return resources_; }
    // Translations (docs/L10N.md): the catalog text lines are shown in
    // (null: the game's own English text). Host presentation state only:
    // never in a fingerprint, the tick state, a save state or a snapshot.
    // Setting it lays every text line out again (call it between steps).
    void set_display_text(std::shared_ptr<const i18n::GameTextCatalog> catalog);
    const i18n::GameTextCatalog* display_text() const { return display_text_.get(); }
    // Mods (folders replacing logical paths, first wins); before the first stage.
    void set_resource_overrides(std::vector<std::filesystem::path> roots) {
        DW4_ENGINE_ENTRY(write);
        resources_.set_overrides(cross_in(roots));
    }
    // Where the memory cards keep their files: GCI folders (Dolphin's layout:
    // <root>/Card A, <root>/Card B) or one save file per slot.
    // (A memory card stays the host's object, shared by every copy of its store.)
    void set_card_store(save::CardStore store) {
        DW4_ENGINE_ENTRY(write);
        card_store_ = cross_in(store);
    }
    const save::CardStore& card_store() const { return card_store_; }
    // GCI folders at `root` (the folder store).
    void set_card_root(std::filesystem::path root) {
        DW4_ENGINE_ENTRY(write);
        card_store_ = save::CardStore::folder(cross_in(root));
    }
    const std::filesystem::path& card_root() const { return card_store_.root(); }
    // What the slots hold (0 = A, 1 = B).
    void set_card_setting(int slot, const CardSetting& setting) {
        DW4_ENGINE_ENTRY(write);
        card_settings_[std::size_t(slot & 1)] = setting;
    }
    const CardSetting& card_setting(int slot) const { return card_settings_[std::size_t(slot & 1)]; }
    // The pads as the game's readers get them (bePadManager's getter
    // 80312138): while STAGECTL PADINPUT DISABLE has set the manager's
    // redirect byte (+0x1D, 0x80348108..0x803481A8) every reader gets the
    // fifth pad, which the update 80311F84 never touches (it serves devices
    // 0..3 only: no input, its connected byte +8 never set). The getter
    // checks the byte at each read, so an ENABLE from this frame's demo
    // already counts for the managers that read after it; the four slots
    // update every frame meanwhile and keep their own history, so a press
    // read in the frame of the ENABLE counts and a button held across it
    // gives no trigger.
    const std::array<PadState, 4>& pads() const {
        if (!pad_input_enabled_) return kFifthPads;
        if (!scoped_pads_off_) return pads_.states();
        // Online: a member's own scene turned its pad input off (SEAMLESS.md 5.3).
        refresh_scoped_pads();
        return scoped_pads_;
    }

    // Script execution (beLua::call 80301FA4): first matching name per info.
    bool run_script(std::string_view name);
    // The stage packages hold a script of that name.
    bool has_script(std::string_view name) const;
    // That script's compiled chunk contains `text` (a string constant; test bot).
    bool script_mentions(std::string_view name, std::string_view text) const;
    // The randomizer's enemy pool of the running stage as the loader made it
    // (its own families and the donor families it loaded), empty without.
    const std::vector<std::string>& randomizer_pool() const { return randomizer_pool_; }
    // A family the loader brought from a donor stage for that pool (not one
    // of the stage's own).
    bool randomizer_donor(std::string_view family) const { return randomizer_donors_.contains(family); }
    // Every stage script (name, compiled chunk bytes), stage scripts first
    // (randomizer: the generators a script starts next to a model name).
    void for_each_script(const std::function<void(std::string_view name, std::string_view chunk)>& visit) const;
    // Scene graph root management.
    Node* global_root() { return &global_root_; }
    bool soft_reset_allowed() const { return soft_reset_allowed_; }
    void set_soft_reset_allowed(bool allowed) {
        DW4_ENGINE_ENTRY(write);
        soft_reset_allowed_ = allowed;
    }
    void attach_scene_root(Node* root);
    Node* find_named_node(Node* from, std::string_view name);

    // Manager access.
    Manager* manager(std::string_view type_name) const;
    // The first manager that is a T (looked up once per type, then kept
    // until managers are added).
    template <class T> T* get() const {
        const std::size_t id = manager_type_id<T>();
        if (id < found_managers_.size() && found_managers_[id].known) return static_cast<T*>(found_managers_[id].manager);
        T* found = nullptr;
        for (const auto& m : managers_)
            if ((found = dynamic_cast<T*>(m.get()))) break;
#if defined(DW4_ROLLBACK_ARENA)
        // A lookup from outside the engine's arena scope (the host between
        // steps) must not write the arena: the answer is not kept (the
        // contract's C2, docs/SEAMLESS.md 6.13.6).
        if (dw4::rollback::current_heap() != home_heap_) return found;
#endif
        if (id >= found_managers_.size()) found_managers_.resize(id + 1);
        found_managers_[id] = {found, true};
        return found;
    }
    // (The manager becomes a part of the state as it is: outside a step make
    // it under DW4_ENGINE_WRITE.)
    void add_manager(std::unique_ptr<Manager> manager);

    // Diagnostics for unimplemented original behavior (shown in the overlay).
    void note(std::string text);
    const std::vector<DiagnosticCounter>& notes() const { return notes_; }
    void log(std::string text);
    const std::deque<std::string>& log_lines() const { return log_; }
    // Observe-only events for the PC host (port_events.hpp): collected only
    // while enabled (off by default, and on a new engine), never read by the
    // simulation, not in fingerprint() and not in a snapshot. At most
    // kMaxPortEvents wait for the host; more are dropped.
    static constexpr std::size_t kMaxPortEvents = 4096;
    // (The host sets it before every step; only a change writes.)
    void set_port_events(bool enabled) {
        // (Never while replaying: Engine::set_replay.)
        const bool on = enabled && !replay_;
        if (on == port_events_enabled_ && (on || port_events_.empty())) return;
        DW4_ENGINE_ENTRY(write);
        port_events_enabled_ = on;
        if (!port_events_enabled_) port_events_.clear();
    }
    bool port_events_enabled() const { return port_events_enabled_; }
    int pending_ride_fields() const { return skipped_ride_fields(port_events_); }
    void port_event(PortEvent event) {
        if (port_events_enabled_ && port_events_.size() < kMaxPortEvents) port_events_.push_back(std::move(event));
    }
    void record_bits_earned(int player, int credited) {
        if (credited > 0 && player >= 0 && player < 4)
            port_event({PortEvent::Kind::bits_earned, player, credited, 0, {}});
    }
    std::vector<PortEvent> take_port_events() {
        if (port_events_.empty()) return {};
        DW4_ENGINE_ENTRY(write);
        return cross_out(port_events_);
    }
    // (port_events.cpp) The boss death scripts running now, innermost last;
    // an entry is cleared once its boss was reported.
    std::vector<std::string>& port_boss_scripts() { return port_boss_scripts_; }

    // Global game state used by the script bindings.
    std::map<std::int32_t, std::uint8_t>& flags() { return flags_; }
    // FLGisOn without making the entry.
    bool flag_on(std::int32_t flag) const {
        const auto found = flags_.find(flag);
        return found != flags_.end() && found->second != 0;
    }
    std::map<std::int32_t, std::int32_t>& counters() { return counters_; }
    // COUNTERget without making the entry.
    std::int32_t counter(std::int32_t index) const {
        const auto found = counters_.find(index);
        return found == counters_.end() ? 0 : found->second;
    }
    bool pad_input_enabled() const { return pad_input_enabled_; }
    void set_pad_input_enabled(bool value) {
        DW4_ENGINE_ENTRY(write);
        pad_input_enabled_ = value;
    }
    std::int32_t area() const { return 1; }     // USA disc: AUS assets (SYSgetArea)
    std::int32_t country() const { return 1; }  // USA text (SYSgetCountry)

    // Model-script context stack for hit and LUACALL scripts.
    void push_model_context(ModelScriptContext context) { model_contexts_.push_back(std::move(context)); }
    ModelScriptContext pop_model_context() {
        auto context = std::move(model_contexts_.back());
        model_contexts_.pop_back();
        return context;
    }
    ModelScriptContext* model_context() { return model_contexts_.empty() ? nullptr : &model_contexts_.back(); }
    // Main lobby stages (80457128): A checks for talk partners instead of attacking.
    bool main_lobby() const;

    // Stage loader view.
    std::string loader_state() const;
    // beSystem +0x2C (_isActive): cleared by the loader's state 0
    // (0x802F8B54), set by its state 8, the step after start.lua
    // (0x802F9B68). The managers' updates run only while it is set.
    bool stage_active() const { return stage_active_; }
    // The Appraisal Keeper's old list (StageSnapshot::classic_keeper): kept
    // from a restored snapshot until the next stage load.
    bool classic_keeper() const { return classic_keeper_; }
    // The X-Data shop's old prices and windows (StageSnapshot::classic_xdata),
    // kept the same way. Only the shop's windows read it.
    bool classic_xdata() const { return classic_xdata_; }
    // A stage load is running (NEXTSTAGE to first.lua).
    bool loading() const { return loader_state_ != -1; }
    // Fast loading (a PC option, Cheats::fast_loading as it was when the
    // running stage's load started, so a change applies from the next load
    // on): the loader runs the same states in the same order without the
    // simulated disc and the original's loading-thread time (no chunk reads,
    // no teardown / routing / registration / start.lua updates that cover
    // retraces, no minimum time of the loading screen), and the sound
    // driver's disc reads end at its next tick (DiscDrive::instant), so ADX
    // streams are ready a few fields after they start.
    bool fast_loading() const { return loader_fast_; }
    // The play rules of the running stage (play_rule bits): Cheats::play_rules
    // as it was when the stage's load started, so a change applies from the
    // next load on.
    std::uint8_t play_rules() const { return play_rules_; }
    // No digivolution film after the Digi-Lab: offline and on LAN the stage's
    // rule, online this device's own choice while its player is alone in the
    // lobby (set_own_skip_film, the host's; kept out of every state, because
    // the members' states must stay equal).
    bool skip_film() const;
    void set_own_skip_film(bool skip) {
        DW4_ENGINE_ENTRY(write);
        own_skip_film_ = skip;
    }
    void set_lobby_options(std::uint8_t rules) {
        DW4_ENGINE_ENTRY(write);
        own_lobby_rules_ = rules;
    }
    bool lobby_rule(std::uint8_t bit) const {
        // The online lobby always offers Digivolve. Only banking on
        // departure is personal, and neither choice opens a field menu.
        const auto rules = online_.enabled ? play_rule::kOnline | (own_lobby_rules_ & play_rule::kStowBits) : play_rules_;
        return (rules & bit) != 0 && hub_stage(stage_name_);
    }
    const std::vector<LoadedFile>& loaded_files() const { return files_; }
    std::vector<std::string>& common_file_queue() { return common_queue_; }
    // Loads a common package now and registers its infos (a direct stage
    // start's weapon packages); false if it cannot be read.
    bool load_common_now(const std::string& logical_path);
    std::string folder_name() const { return stage_folder_; }

    // ---- The host stores (docs/ROLLBACK_D2.md, dw4/host_store.hpp): the
    // documents belong to them, the state names them. A load of the engine: the
    // file by its logical path (a mod's file first) or a package's member; what
    // is wrong with it is thrown as std::runtime_error.
    DocumentRef acquire_document(std::string_view path);
    DocumentRef acquire_member(const PackageMember& member);
    StoreClient store_client() const { return stores_.client(); }
    // What the state names now. Outside every entry.
    void store_roots(StoreRoots& roots) const;
    // Lets go of what the state names no more: for an engine in the state
    // arena only at its home's commit, where the state is the confirmed one
    // (EngineHome::commit); any other engine does it itself (settle_stores).
    // `before_release` runs before something goes.
    void sweep_stores(SweepRule rule, const std::function<void()>& before_release);

    // The heap the engine's state lives in: the arena's while it was made
    // inside an arena scope (EngineHome, src/game/engine_home.hpp), nullptr on
    // the CRT heap (always so outside a rollback build).
#if defined(DW4_ROLLBACK_ARENA)
    rollback::ArenaHeap* home_heap() const { return home_heap_; }
#else
    rollback::ArenaHeap* home_heap() const { return nullptr; }
#endif

private:
    void process_stage_loader();
    void loader_update();
    // `restoring`: a save state's snapshot (its loader values instead of the
    // outgoing stage's).
    void begin_stage_load(const StageSnapshot* restoring = nullptr);
    // The module resets of the application loop's module reload (8028A87C:
    // every module's +0x70, then every info of the application's list
    // deleted), at the reload's start (Engine::step).
    void reset_modules();
    // What the module reload deletes (loader_teardown_cost): all objects
    // and those the beDBManagerInfos reach, the beFontInfos, the model RAMs,
    // all memory blocks and those outside the DB / font infos.
    struct TeardownLoad {
        std::size_t objects{}, db_objects{}, fonts{}, rams{}, memories{}, rest{};
    };
    TeardownLoad teardown_load() const;
    std::int32_t loader_teardown_cost() const;
    std::int64_t loader_register_cost(const std::vector<ObjectView>& infos) const;
    std::int64_t loader_start_cost() const;
    static constexpr int kLoaderDescriptor = 30; // port-only: beSystem's descriptor request (80316258)
    static constexpr int kLoaderBoot = 31;       // port-only: the boot's reads before the first descriptor
    // The loader's reads (process_stage_loader): one file at a time.
    struct LoaderItem {
        std::string name;        // logical path or member specifier
        int member{-1};          // index into loader_members_, -1 for a logical path
        bool timing_only{};      // read, not loaded (BecText / sbiallse: the port has its own)
    };
    // `start`: nano-fields after the frame's retrace at which the loading
    // thread takes the request up (the main thread's update ends; see
    // Engine::loader_request).
    void loader_request(const LoaderItem& item, std::int64_t start);
    bool loader_ready() const;
    bool loader_queue_step(int kind);
    // Fast loading: several files of the queue per update (loader_queue_step).
    bool loader_queue_fast(int kind);
    std::size_t loader_item_bytes(const LoaderItem& item) const;
    // Fast loading takes further files into an update while those it took
    // stay within this many bytes (the first file is always taken): a
    // frame's parsing stays near that of the largest single file, which the
    // original timing parses in one update as well.
    static constexpr std::size_t kFastLoadBytes = 1u << 20;
    void loader_route(const LoaderItem& item, int kind);
    void load_file(const std::string& logical_path, bool member, std::vector<ObjectView>& deferred_infos);
    void register_info(const ObjectView& info);
    void update_managers();
    // The frame's camera, clear colour and traversal context (render,
    // traverse_scene); `out` null: no draw items.
    TraversalContext frame_context(std::vector<DrawItem>* out, FrameCamera& camera, Vec4f& clear_color, const PictureView& view = {},
                                   const PictureOverrides* overrides = nullptr);
    // Per-slot cameras (OnlineRules::player_cameras): the simulation pass
    // culled against the union of the member cameras (no draw items), once
    // per step, and the frame and world time it last ran on.
    void traverse_union();
    std::uint64_t union_frame_ = ~0ull;
    std::int64_t union_time_ = -1;
    // The same note for the shared camera's pass (traverse_scene), so that a
    // picture of its own runs it only when the step has not. Not in the tick
    // state: an applied one forgets it, and the pass runs once more at the same
    // world time, which changes nothing.
    std::uint64_t scene_frame_ = ~0ull;
    std::int64_t scene_time_ = -1;
    bool scene_traversed() const {
        return online_.player_cameras ? union_frame_ == frame_ && union_time_ == time_ : scene_frame_ == frame_ && scene_time_ == time_;
    }
    // Whether a picture is a pass of its own, which changes nothing, after the
    // step's traversal: in the rollback arena always, elsewhere where it shows
    // something else than that traversal sees.
    bool picture_apart() const { return online_.player_cameras || home_heap() || (online_.enabled && scoped_picture_filter()); }
    void install_lua();
    std::vector<Lua4Value> lua_call(const Lua4HostCall& call);

    // Whether a file of the state has this source (the `instance` of a load).
    bool document_named(const SourceKey& key) const;
    DocumentRef acquire_entry(const ResourceLocation& location);
    // An engine outside the arena never goes back: it lets go at a stage
    // change, and at the end of a step while the stores have something of it
    // left (a document a thread of the host still read at the stage change, a
    // sound of the stage before, a stream that stopped).
    void settle_stores();

    // Host memory: nothing a step reads.
    std::unique_ptr<PictureCache, PictureCacheEnd> picture_;
    // (The host's: title_online_entry() and its request.)
    bool title_online_entry_ = false;
    bool title_online_request_ = false;

    MountedResources resources_;
    save::CardStore card_store_ = save::CardStore::folder("saves/GC/USA");
    std::array<CardSetting, 2> card_settings_{};
    Messenger messenger_;
    DemoManager demo_;
    SceneCache scenes_;
    std::vector<std::unique_ptr<Manager>> managers_;
    // get<T>() results by manager_type_id<T>() (the T* as void*).
    struct FoundManager {
        void* manager{};
        bool known{};
    };
    mutable std::vector<FoundManager> found_managers_;
#if defined(DW4_ROLLBACK_ARENA)
    // The arena the engine was made in (nullptr: the CRT heap).
    dw4::rollback::ArenaHeap* home_heap_ = dw4::rollback::current_heap();
#endif
    static std::size_t next_manager_type_id() {
        static std::size_t next = 0;
        return next++;
    }
    template <class T> static std::size_t manager_type_id() {
        static const std::size_t id = next_manager_type_id();
        return id;
    }
    // igSerialScheduler's active list (8028B7B0): the managers in the order
    // their first info of the stage was accepted (802F251C -> 8028A398 ->
    // 80041E40 append-unique); every stage clear unschedules them (802F2628).
    // One entry per original manager: a port manager that stands for several
    // (the beNDMWMdl* model classes) is scheduled once per slot.
    struct Scheduled {
        Manager* manager{};
        int slot{};
        bool operator==(const Scheduled&) const = default;
    };
    std::vector<Scheduled> schedule_;
    std::vector<Scheduled> schedule_run_; // the copy one run walks (8028B7B0 -> +0x0C)
    std::vector<LoadedFile> files_;
    std::vector<ObjectView> deferred_infos_;
    std::vector<ObjectView> lua_infos_;
    std::vector<std::string> common_queue_;
    // Randomizer enemy pool loads (load_enemy_donors): the stage's pool, the
    // donor families' infos (registered after the stage's in state 5), their
    // action starters with the targets they may serve, and their scripts
    // (consulted after the stage's own).
    std::vector<std::string> randomizer_pool_;
    std::set<std::string, std::less<>> randomizer_donors_;
    std::vector<ObjectView> donor_infos_;
    std::vector<std::pair<ObjectView, std::set<std::string, std::less<>>>> donor_starters_;
    std::vector<ObjectView> donor_scripts_;
    void load_enemy_donors();
    // External services keep one address for this engine's entire lifetime.
    // Neither a pending host read nor the private lobby's list is rewound.
    struct HostServices;
    struct EndServices { void operator()(HostServices* services) const; };
    static std::unique_ptr<HostServices, EndServices> make_services();
    std::unique_ptr<HostServices, EndServices> services_;
    void clear_spawn_cache();
    std::set<std::string, std::less<>> spawn_donors_;
    std::set<std::string, std::less<>> spawn_scripts_loaded_;
    std::vector<ObjectView> spawn_scripts_;
    std::set<std::pair<std::string, std::string>> registered_infos_;
    std::set<std::pair<const void*, std::uint32_t>> registered_parts_;
    bool spawn_registering_{}, spawn_generating_{};
    bool needs_spawn_donor(int monster) const;
    bool load_spawn_donor(int monster);
    // The targets (families and the effects they start) it registered.
    std::set<std::string, std::less<>> route_donor(const IgbDocument& document, const std::vector<std::string>& families);
    std::unique_ptr<Lua4Vm> lua_;
    std::map<std::pair<const void*, std::uint32_t>, Lua4Program> lua_programs_;
    // The label of every chunk compiled in this visit (the cache's key: two
    // script names may share one chunk object, and the name that ran it first
    // labels it for the visit, its closures' site and its GC size). Part of
    // the tick state (Engine::tick_lua): a rebuilt engine compiles a chunk
    // only when a script runs it, and labels it as the donor did (lane
    // jready's review: with the running name, a rebuilt joiner's STATEHASH
    // differed after the first such run).
    std::map<std::pair<const void*, std::uint32_t>, std::string> lua_program_labels_;
    int script_depth_{};
    dw4::OriginalPads pads_;
    static inline const std::array<PadState, 4> kFifthPads{};
    Node global_root_;
    std::vector<Node*> attached_roots_;

    std::shared_ptr<const i18n::GameTextCatalog> display_text_; // presentation only (set_display_text)
    std::string stage_name_;
    std::string stage_folder_;
    std::string pending_stage_;
    // Round G-core: the call shop's script runs under the online rules (its
    // run, run_script): SYSgetPlayerNinzu reads 4, so the original refusal
    // branch runs (its two lines and the talk's close, never NEXTSTAGE
    // stagIS13). Never set offline.
    bool callshop_closed_ = false;
    int loader_state_ = -1;
    // The file on its way (802F9E98's pending directory): requested, its
    // reads issued on the simulated drive chunk by chunk as the loading
    // thread asks for them (Engine::process_stage_loader, loader_work), the
    // frame whose update sees it done.
    struct LoaderFile {
        LoaderItem item;
        bool active{}, issued{};
        unsigned archive{}, entry{};
        std::uint32_t sectors{};
        std::uint32_t read{};      // sectors read so far (requests of up to 64)
        std::int64_t booked{-1};   // the frame that saw the chunk on its way booked
        int parse{};               // the boot reads: fields from the booking to the next request
        std::vector<std::int64_t> work; // nano-fields the loading thread works after each chunk arrives (the last: until done)
        std::int64_t request_time{};    // nano-fields from frame 0: the loading thread's last request
        std::int64_t issue_frame{-1};   // the frame whose server pass issues the next chunk's read
        std::int64_t ready_frame{-1};   // the frame whose update sees the file done (80070130)
        std::int64_t route_cost{}; // milli-fields of the update that routes the file
        DocumentRef document; // parsed at the request, routed when ready
        std::optional<std::uint64_t> raw_offset;      // a read of `sectors` at a disc offset (the boot reads)
    } loader_file_;
    int loader_boot_step_{};                 // the boot reads (kLoaderBoot) done so far
    std::vector<LoaderItem> loader_queue_;   // the queue the current state reads (+0x24 / system +0x34)
    std::size_t loader_index_{};             // its ordinal (+0x38)
    std::vector<PackageMember> loader_members_;
    std::vector<ObjectView> loader_preliminary_; // infos of the /s members, registered when state 100 ends
    std::int64_t loader_cost_{};             // milli-fields the current loader update takes
    int loader_skip_{};                      // retraces the original's current update still covers
    std::int32_t loader_teardown_{};         // see StageSnapshot::loader_teardown
    bool reloading_{};                       // the module reload before the pending stage's teardown has begun (Engine::step)
    bool loader_common_{true};               // see StageSnapshot::loader_common
    bool loader_fast_{};                     // see fast_loading()
    std::uint8_t play_rules_{};              // see play_rules()
    std::uint8_t own_lobby_rules_{}; // private lobby choices only, never consulted on a shared floor
    bool own_skip_film_{};                   // see skip_film(); the host's, in no state
    bool stage_active_{}; // beSystem +0x2C, see stage_active()
    bool classic_keeper_{}; // see classic_keeper()
    bool classic_xdata_{}; // see classic_xdata()
    bool soft_reset_allowed_{}; // stage data +63, set after first.lua outside the title stages
    ConsoleReset console_reset_;   // beSystem +0x5F..0x62 and the controllers' reset combination
    bool rebooting_{};             // the reset button restarted the console (rebooting())
    bool torn_down_{};             // this step tore the stage down (presenting(); the host's picture only)
    int reboot_fields_{};          // steps since then
    Cheats cheats_;
    timed::State timed_run_;
    timed::Lobby timed_lobby_;
    void timed_stage();
    void timed_step(const std::array<PadSample, 4>& samples);
    void ride_step();
    void ride_rescue();
    bool rules_071_ = true; // old input logs keep the previous rides, Daemon transfers and starter draw
    std::uint8_t ride_hold_{};
    void timed_clean();
    randomizer::Run creation_run_;
    bool lan_session_{};
    std::optional<StageSnapshot> snapshot_;
    std::uint64_t snapshot_serial_{};
    Node* loading_node_{}; // the loading screen's beLoadingNode
    std::int64_t time_{};
    std::uint64_t frame_{};
    std::uint64_t update_frame_{};        // frame_ of the last step that updated (vi_time)
    int hold_fields_{};                   // fields the running update still covers (hold_update)
    bool held_{};                         // the last step was one of them (held())
    std::int64_t clock_lateness_{};       // set_clock_lateness: for the next updates
    std::int64_t applied_lateness_{};     // ... and in time_ now
    std::int64_t world_delta_ = 16683333; // world time added by the last step (system_step)
    bool pad_input_enabled_{};
    bool port_events_enabled_{};          // see set_port_events (host only)
    std::vector<PortEvent> port_events_;
    std::vector<std::string> port_boss_scripts_;
    std::map<std::int32_t, std::uint8_t> flags_;
    std::map<std::int32_t, std::int32_t> counters_;
    std::vector<DiagnosticCounter> notes_;
    std::vector<ModelScriptContext> model_contexts_;
    std::deque<std::string> log_;

    // ---- Online co-op (online.cpp).
    OnlineRules online_;
    int online_test_busy_ = 0; // (round I1b's busy test hook: steps left)
    std::array<std::optional<PersonalSession>, 4> personal_;
    // The engine-wide personal values become these (DISSOLVE, a NEW of one).
    void take_personal(const PersonalSession& own);
    // COUNTER 2 and the dungeon flags become these.
    void take_dungeon(std::int32_t number, const std::map<std::int32_t, std::uint8_t>& flags);
    // A guest at home again: its own last dungeon (3.7).
    void take_own_dungeon(const DungeonState& own);
    // The engine's dungeon is that of the board quest in play.
    bool on_quest_dungeon() const;
    // The personal values at a NEW (3.7), once its members stand.
    void settle_personal();
    // The pads of the barrier tick, which every transition step takes (6.7).
    std::optional<std::array<PadSample, 4>> barrier_pads_;
    std::unique_ptr<BarrierResult> barrier_;
    std::vector<ForkSide> fork_sides_;
    int split_identity_ = -1;
    struct PendingFork {
        std::uint8_t leavers{}, kept{}, other{}, child{}; // other: the side this copy despawns; child: the side that leaves the id
        bool in_stage{}, take_leavers{};
    };
    std::optional<PendingFork> pending_fork_;
    std::optional<SplitResult> split_;
    bool replay_{};
    bool legacy_controls_{}; // an input property of this step only
    bool travel_allowed_{};  // the same
    bool repairs_ = true;    // the same
    std::array<PadStick, 4> strike_vector_{}; // only the current pad step, including replays
    std::array<bool, 4> aim_help_{}; // the same (aim_help)
    int view_slot_ = 0;
    int trigger_slot_ = -1;
    bool counted_online_{};
    // The online step's input: absent slots neutral and disconnected,
    // leaving ones neutral and connected, the transition steps the pads of
    // the barrier tick.
    std::array<PadSample, 4> online_samples(const std::array<PadSample, 4>& samples) const;
    // The end of an online step: a pending fork's despawns, the barrier
    // tick's pads.
    void finish_online_step(const std::array<PadSample, 4>& samples);
    void apply_pending_fork();
    // The load step: BARRIER_OK's membership and rules (before begin_stage_load).
    void apply_barrier();
    // After a membership step: NINZU, the camera mask, the leash, the
    // personal values (`before`: the rules before the step).
    void membership_changed(const OnlineRules& before);
    void sync_online_forms();
    // Takes the additional form from a slot: its progress goes, and a player
    // who is her becomes one of the original forms again.
    void drop_extra_form(int slot);
    // Offline and LAN, at a live stage load: a player whose own story has
    // finished Normal has her from here on.
    void grant_story_forms();
    // Offline, after a save state: whoever has her without that loses her.
    void check_story_forms();
    bool story_finished(int slot) const;
    void despawn_player(int slot);
    // The GM tools (online_staff.cpp): the step's pass over the waiting ops,
    // one op's effect, an op's end (into the slot's ring unless moved, and
    // into staff_results_), the waiting ops of a slot that leaves (moved),
    // the staff state across a barrier (the slots as the players move).
    void apply_staff_ops();
    // The invariant of one-hit / God (026_GM_design.md 4), at the start of
    // every online step: with more than one slot present or leaving both
    // masks become 0 (a JOIN in the step it applies, a co-arrival in its
    // first step), on every engine alike.
    void staff_alone_rule();
    StaffDone run_staff_op(const StaffOp& op);
    // /spawn (online_spawn.cpp): op 18's effect, and at the start of every
    // online step, before the ops, the end of the spawned monsters that must
    // not stay (a boss stands; too long in the air).
    StaffDone run_spawn_op(const StaffOp& op);
    void staff_monster_rule();
    // The level sync (online_level.cpp): in every online step after the staff
    // ops, before the simulation: a slot whose cap is not the wanted one and
    // that nothing holds back (staff_safe with presence: no shared scene, no
    // own window, its player there and alive) gets it.
    void apply_level_sync();
    void finish_staff(int slot, const StaffDone& done);
    void drop_staff(int slot);
    void end_exact_teleports(int target);
    // The slot's waiting ops end as moved, in queue order; the count.
    int end_slot_ops_moved(int slot);
    // A JOIN (online_join_player, every engine at its step): the slot's
    // waiting ops are erased without a result, its ring and its one-hit /
    // God bits cleared (relay-1: an absent slot never holds a legal op).
    void staff_join_purge(int slot);
    StaffState barrier_staff(const std::array<int, 4>& origin, std::uint8_t present, bool home) const;
    std::vector<std::pair<int, StaffDone>> staff_results_;
    void install_online_lua();
    // The camera, leash and Lua side of a rules change (set_online and every
    // membership step): the camera mask's box hand-over, the leash ring, the
    // funcStageChange port while two or more members are present.
    void online_rules_changed(const OnlineRules& before);
    void apply_online_cameras(const OnlineRules& before);
    void apply_leash_rule();
    // The exit port (online_exits.cpp).
    std::optional<ExitHeading> heading_;
    ExitPromptView exit_view_;
    struct ExitPort;
    std::shared_ptr<ExitPort> exit_port_;     // the running exit prompt (shared with its demo records)
    // The exit port's demo record (a named type, so the tick state can find
    // the port it steps).
    struct ExitStep {
        std::shared_ptr<ExitPort> exit;
        int operator()(Engine& engine) const;
    };
    void tick_exit(TickArchive& a);
    std::vector<Lua4Value> stage_change_port(std::span<const Lua4Value> args);
    bool gatedisc_fork();
    // 6.5: the exit prompt of a leaving member closes as No (before each online step).
    void close_leaving_prompt();
    friend struct ExitPortAccess;
    friend void restore_dread_bridge(Engine&, std::uint32_t);
    void set_trigger(int slot) {
        trigger_slot_ = slot;
        messenger_.set_trigger(slot);
        demo_.set_trigger(slot);
    }
    SoundOrigin sound_origin_; // OriginScope (presentation)
    // Own windows and scenes (online_scenes.cpp, SEAMLESS.md 5.3).
    int scene_scope_ = -1;
    std::uint8_t scoped_pads_off_{};                  // STAGECTL PADINPUT DISABLE inside a slot's scope
    std::uint8_t own_window_hold_{}, own_scene_hold_{}; // hold_own_input
    mutable std::array<PadState, 4> scoped_pads_{};   // pads() with those slots neutral
    // scoped_pads_ from the pads and the switches of now. A step, a restore
    // and whatever turns a switch between two steps leave it up to date, and
    // an equal slot is not written again, so a host that reads pads() or
    // player_pad() between two steps never writes the state.
    void refresh_scoped_pads() const;
    // LAYERCTL inside a slot's scope: the layer groups that slot's picture
    // leaves out (its own screen only; the simulation's layers stay).
    std::array<std::vector<std::string>, 4> scoped_layers_off_;
    // The members' own copies of window models and text lines: the cloned
    // subtrees (owned here, hung under the original's parent), their parents,
    // the colour attributes of copied lines, the copies made (name@slot#index).
    struct SceneCopy {
        Node* parent{};
        Node* root{};
        int slot{};
    };
    std::vector<std::unique_ptr<Node>> copy_nodes_;
    std::vector<std::unique_ptr<Attribute>> copy_attributes_;
    std::vector<SceneCopy> copies_;
    std::set<std::string, std::less<>> copies_made_;
    // The talk globals of the own scenes: func.lua's message helpers and the
    // NPC scripts keep a talk's state in stage globals (g_npcRamNo,
    // g_messPlayerNo, g_talk, an exchange's g_SItem* / g_TItem*) from the hit
    // script to the scripts its DMsetLua records load later - the original
    // never runs two talks at once. Online every member's own scenes keep
    // their own values ([slot]) and the rest of the instance its own ([4]);
    // the VM holds the values of talk_globals_side_ (-1: the instance), and
    // run_script switches to the running scope's side and back (never
    // offline: there is no scope).
    static constexpr std::size_t kTalkGlobals = 7;
    std::array<std::array<std::optional<Lua4Value>, kTalkGlobals>, 5> talk_globals_{};
    int talk_globals_side_ = -1;
    void switch_talk_globals(int side);
    // A talk's hit script while another member's own talk runs
    // (run_own_talk: its DMgetCount answers 1).
    bool talk_waits_ = false;
    Node* clone_subtree(const Node* root, std::unordered_map<const Node*, Node*>& map);
    bool make_window_copy(std::string_view name, int index, int slot);
    void clear_scene_copies();
    // The floor map at a membership step (online, docs/ROUND_FIX_MAP_NOTES.md
    // section 8): a member who joins mid-floor gets a cursor on every floor
    // map generated here; a member who leaves takes his own copies of the map
    // and its cursors with him.
    void join_floor_maps(int slot);
    void leave_floor_maps(int slot);
    // The picture filter's part of the own windows and scenes: every slot's
    // copies but the viewed one's, and the layers the viewed slot's own
    // window or scene hides.
    void scoped_picture_hidden(std::vector<const Node*>& out);
    bool scoped_picture_filter() const;
    void step_impl(const std::array<PadSample, 4>& samples);
    // Round J (tick_state.cpp).
    std::uint64_t load_end_frame_{};
    std::vector<TopologyEntry> journal_;
    void rerun(const TopologyEntry& entry);
    void tick_engine(TickArchive& a, std::optional<std::uint8_t> authorized_kuzuhamon = std::nullopt);
    void tick_nodes(TickArchive& a);
    void tick_lua(TickArchive& a);
    void tick_attributes(TickArchive& a);
    friend class DemoManager;
    friend class TickIds;
};

// Base class for original be* managers. Registration follows the original
// virtual +6C info handlers; commands follow structured hook +90 / fallback +8C.
class Manager {
public:
    explicit Manager(std::string type_name) : type_name_(std::move(type_name)) {}
    virtual ~Manager() = default;
    const std::string& type_name() const { return type_name_; }
    virtual bool accepts(const ObjectView& info) const = 0;
    virtual void add_info(Engine& engine, const ObjectView& info) = 0;
    // The module's reset at the start of a stage change's module reload
    // (8028A87C, Engine::reset_modules): the stage's RAMs and infos go.
    virtual void clear_stage(Engine& engine) { (void)engine; }
    virtual void update(Engine& engine) { (void)engine; }
    // The frame's update while the stage is not active (Engine::stage_active):
    // the original skips every manager's RAM updates then (802F28F8); only
    // what it runs outside them goes on (the sound driver).
    virtual void update_inactive(Engine& engine) { (void)engine; }
    // A field the running update covers (Engine::hold_update): only what runs
    // on the retraces themselves goes on (the CRI servers).
    virtual void update_held(Engine& engine) { (void)engine; }
    // Scheduled when the plugin registers it (+5C -> 8028A398), so it runs
    // before every manager an info schedules and stays scheduled across
    // stage clears (beSystem, bePadManager, beMessenger, ...).
    virtual bool scheduled_at_registration() const { return false; }
    // The original manager among those this one stands for that accepts the
    // info (its schedule slot), and the update of that manager alone.
    virtual int schedule_slot(const ObjectView& info) const { (void)info; return 0; }
    virtual void update_slot(Engine& engine, int slot) { (void)slot; update(engine); }
    virtual std::string slot_name(int slot) const { (void)slot; return type_name_; }
    virtual bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) {
        (void)engine; (void)ram; (void)command; (void)packet;
        return false;
    }
    virtual void fallback(Engine& engine, Ram& ram, std::string_view command, Packet& packet);
    // Round J (tick_state.hpp): the manager's mutable state in the tick state
    // (none by default), the scene nodes it made itself (not the SceneCache's)
    // in a fixed order, and its RAMs in a fixed order (RAM ids).
    virtual void tick_state(TickArchive& archive) { (void)archive; }
    // The structure a manager makes during play and can make again from the
    // state (its owned nodes), applied before the topology check; the
    // archive's ids name the SceneCache's nodes only.
    virtual void tick_structure(TickArchive& archive) { (void)archive; }
    virtual void owned_nodes(std::vector<Node*>& out) const { (void)out; }
    virtual void tick_rams(std::vector<const Ram*>& out) const { (void)out; }

protected:
    std::string type_name_;
};

// The three round J hooks of a manager class (tick_state_managers.cpp).
#define DW4_TICK_STATE_HOOKS                                                                                       void tick_state(TickArchive& archive) override;                                                              void owned_nodes(std::vector<Node*>& out) const override;                                                    void tick_rams(std::vector<const Ram*>& out) const override;

} // namespace dw4::engine
