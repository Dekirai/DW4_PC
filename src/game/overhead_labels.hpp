#pragma once

// Overhead name tags: name, level and HP / MP bars above the players'
// Digimon, drawn by the host on top of the game picture (ImGui's background
// draw list, after the scene and before the F1 menu). Nothing here enters
// the simulation: the labels read GameSystem::players and the player models
// after a step, the camera the renderer drew with, and the renderer's
// widescreen widening, so lockstep sessions, save states and the Dolphin
// comparisons see no difference. Remote players of the coming seamless
// co-op (more than the four GameSystem slots) are handed in by the netcode
// (set_remote_players) and drawn the same way when they are in this stage.
#include "dw4/engine/math.hpp"
#include "dw4/engine/scene_graph.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::engine {
class Engine;
struct Node;
}

namespace dw4::game {

// Where the 3D picture lies: the renderer's `wide` viewport (GL window
// pixels, origin bottom left), its widescreen x scale of the projection
// (GlRenderer::render's widen), the window's pixel height, and the window
// pixels per ImGui unit (ImGuiIO::DisplayFramebufferScale).
struct LabelView {
    engine::FrameCamera camera;
    float widen = 1.0f;
    float wide_x{}, wide_y{}, wide_width{}, wide_height{};
    float window_height{};
    float scale_x = 1.0f, scale_y = 1.0f;
};

struct ScreenPoint {
    float x{}, y{};    // ImGui units, origin top left
    float distance{};  // from the camera eye, world units
};

// The world point on the screen; nullopt behind the camera (clip w <= 1e-4,
// as the item name labels' projection, items.cpp) or outside the picture by
// more than `margin` (a fraction of its size).
std::optional<ScreenPoint> project_label(const engine::Vec3f& world, const LabelView& view, float margin = 0.1f);
// The camera eye of a view matrix (row-vector layout).
engine::Vec3f camera_eye(const engine::Mat4& view);

// Label opacity by distance: 1 up to `near`, 0 from `far`, linear between.
float label_fade(float distance, float near_distance = 350.0f, float far_distance = 700.0f);

// The head of each of the 16 forms (`species`, the "shinka" row), world
// units above the model's origin, measured in round 54 from the skinned
// figure the renderer draws (hidden 4-player runs in dng101b1 and the
// lobby, the initial weapons). The head's top: the highest point within 2
// units (horizontally) of the head joint, which takes horns, ears, a collar
// or wings close to the head and leaves out weapons, raised arms and wing
// tips further out.
struct FormHead {
    // The head's top the tag rests on: the higher of the field's stance and
    // the lobby's, or the lower one where the head joint's rise (`reach`)
    // covers the other (WereGarurumon stands up in the lobby).
    float height;
    float reach; // how far the head's top stands above the head joint (the more of the two stances)
    float joint; // the head joint's highest standing height (the higher stance)
};
const FormHead* form_head(int species); // nullptr for another species
// The head's top without a pose to follow (remote players): the higher
// stance's, the larger of `height` and `joint + reach`. 30 for another
// species.
float form_label_height(int species);
// How far a form's head rises above its height with the head joint at
// `joint_height` above the model's origin (a jump, the leap of a charged
// attack, a run's bounce, the upright stance of a form whose height is
// the other's): `joint_height + reach - height`, at least 0.
float form_head_rise(int species, float joint_height);
// A remote player's head point over its feet (the tag's anchor, the ghost
// figure's too): form_label_height and the tags' gap.
engine::Vec3f remote_head(const engine::Vec3f& feet, int species);
// The form a player's tag measures: the drawn model's first (a Digi-Lab
// digivolution changes the player's form at once, the model only with the
// next stage load), else the stats' species (-1: none), else the player's
// model name's; -1 for none.
int label_species(std::string_view drawn_model, std::string_view player_model, int stats_species);
// The head point: for a form of the table its height, the head's rise as
// followed (`head`'s y) and a gap above the model's origin, moved
// horizontally by `head`'s x and z (the head joint's offset as followed;
// OverheadLabels::follow_head), so the tag keeps still whatever arms and
// weapons do and moves with the head when it rises; without `head` (no
// pose) form_label_height. A model of no known form: the highest joint of
// its last traversed pose (`pose_top`, world y) plus a margin, else part of
// its actors' bounding box (the bind pose's box is about twice the height
// the figure shows), else 30 units.
engine::Vec3f head_point(const engine::Node& node, int species, std::optional<float> pose_top = std::nullopt,
                         std::optional<engine::Vec3f> head = std::nullopt);
// The head point's follow of the head, per label: the head joint's
// horizontal offset from the model's origin and the head's rise, both as
// shown.
struct HeadFollow {
    engine::Vec3f offset{}; // y 0
    float lift{};
    int hold{};   // steps the lift keeps its height before it eases down
    float rise{}; // the last capture's rise
};
// One capture of the follow after `steps` simulation steps towards the head
// joint's `offset` from the model's origin (y ignored, cut to 3.5 units;
// each step moves a twentieth of the way) and the head's `rise`
// (form_head_rise): a higher rise is taken at once and held for 30 steps,
// as again by a rise of three quarters of the held one or more (a run's
// stride takes some 20 steps, its tops differ a little), then the lift
// eases down a tenth of the way per step. A rise faster than half a unit
// per step is led by the excess (the pose a capture reads is a step old).
// No `current`: the target itself.
HeadFollow advance_head_follow(std::optional<HeadFollow> current, engine::Vec3f offset, float rise, int steps = 1);
// The world position of a player's head joint in its last traversed pose
// ("Head" in the rookies' skeletons, "Head01" in the others'); nullopt
// without one.
std::optional<engine::Vec3f> player_head_joint(const engine::Engine& engine, std::string_view model, int index, const engine::Node& node);
// Whether the picture hides a label's player: read from the depth buffer the
// renderer just drew (the stage's own collision holds invisible walls, so it
// cannot tell). The probes sit a little above the head point, at its centre
// and to either side: each has its framebuffer pixel (origin top left) and
// its distance along the view axis (the projection's w).
struct OcclusionProbe {
    float x{}, y{};
    float depth{};
};
std::vector<OcclusionProbe> occlusion_probes(const engine::Vec3f& head, const LabelView& view);
// The distance along the view axis of a window depth (0..1) a perspective
// projection (row-vector layout, GL depth range) wrote; nullopt for an
// orthographic one or the far plane's clear value.
std::optional<float> view_distance(float window_depth, const engine::Mat4& projection);
// Hidden when the picture is nearer than every probe by more than `margin`
// (world units) at each probe's pixel; a probe without a depth (off the
// window) counts as seen. `depth_at(x, y)`: the window depth at a
// framebuffer pixel (origin top left).
bool occluded_in_picture(const std::vector<OcclusionProbe>& probes, const std::function<std::optional<float>(float, float)>& depth_at,
                         const engine::Mat4& projection, float margin = 2.0f);
// The highest joint of a player's pose in world y (ActionManager's last
// traversed pose of the model's first actor); nullopt without one.
std::optional<float> player_pose_top(const engine::Engine& engine, std::string_view model, int index, const engine::Node& node);

// Release 0.2.6 (owner decision 19.12): online, a member in a GameSystem slot
// of the own instance as the session knows it: its account name (empty: not
// heard yet) and its relation flags (MEMBER_INFO: 1 friend, 2 party, 4 staff
// tag), as chat, the party page and the player card name it. Release 0.3.0:
// whether it is away (Session::member_away).
struct SlotMember {
    std::string name;
    std::uint8_t relation{};
    bool away{};
    std::uint32_t style{};
    bool vr{}; // headset presence, independent of the player's cosmetics
};
// Seamless co-op notices for this machine's member (presentation only,
// SEAMLESS.md 4.1 and 5.2; empty unless the instance has two or more
// members): the defeated member's hint (with the give-up hold so far, of
// `give_up_frames`), whose camera it watches, and the exit prompt's names
// (who would stay, a boss warning, whom the owner waits for). A member is
// named as its name tag names it (online_member_name): online (`members`
// given) the account name once known, else the save's name.
std::vector<std::string> online_notices(engine::Engine& engine, int give_up_held, int give_up_frames,
                                        const std::array<SlotMember, 4>* members = nullptr);
// A slot's name in notices and panels: online (`members` given) the member's
// account name once known, else the save's player name (`save_name`, ASCII;
// "Player N" when empty), as name_slot_label names its tag.
std::string online_member_name(int slot, std::string_view save_name, const std::array<SlotMember, 4>* members);
// Seamless co-op: a present member is defeated while its HP is 0 or its bit
// capsule is out (not merely while no player model is generated: loading,
// before SQ_ENTR and during a departure's fade nobody is).
bool online_member_defeated(const engine::Engine& engine, int slot);
// "Kim", "Kim and Lee", "Kim, Lee and Max".
std::string join_names(const std::vector<std::string>& names);

enum class LabelMode { automatic, all, off };
LabelMode parse_label_mode(std::string_view text); // "auto", "all", "off"
const char* label_mode_name(LabelMode mode);
// Which tags show: settings.ini [hud] overhead_labels and own_label,
// whether the engine's online rules are on (an online session, the solo
// instance included), and whether this machine's member has a window open
// (OverheadLabels::window_open: no tag shows over it, tag_shown; whoever
// draws or traces the labels sets it).
struct LabelRule {
    LabelMode mode = LabelMode::automatic;
    bool own = true; // also over this machine's own player
    bool online = false;
    bool window = false;
};
// `mode` is overhead_labels' text, `own` own_label. "others", a mode of its
// own until 0.2.10 (not over this machine's player), is auto without the own
// tag whatever `own` says: settings.ini carries it over once (Settings::
// parse), DW4_LABELS=others of a test run keeps meaning it.
LabelRule parse_label_rule(std::string_view mode, bool own = true);
// Whether a label shows: `own` is this machine's player (slot 0 offline, the
// session slot online), `players` the joined players in the stage (local and
// remote). The own tag never with own_label off. Offline couch co-op and
// LAN: all always, auto once two or more play (alone nobody needs one to
// find the own Digimon). Online auto does not count: the own tag shows also
// while nobody else is in the stage, and whoever else is there shows. Without
// the own tag auto has nothing to leave out either: each tag left is another
// player's.
bool label_visible(const LabelRule& rule, bool own, int players);

// "Lv 33"; "Lv 33 (300)" for a player the level sync lowers: the level they
// play at and their own (`own_level`; 0: `level` is their own).
std::string level_label(int level, int own_level);

struct OverheadLabel {
    std::uint64_t key{};  // local slot 0..3, remote players 0x100 + their id, capsules 0x80 + slot
    int slot = -1;        // GameSystem slot (-1 remote)
    bool own{};           // this machine's player
    // Seamless co-op: a defeated partner's bit capsule (the name over it,
    // so the others find it for a raise; SEAMLESS.md 4.1).
    bool capsule{};
    // How far the picture hides the player (occluded_in_picture where the
    // labels are drawn, eased over a few frames by
    // OverheadLabels::ease_occlusion): 0 seen .. 1 hidden, the label then
    // faint, so it still shows where the player is.
    float occlusion{};
    engine::Vec3f head{};
    engine::Vec3f feet{}; // the model's position
    std::string name;     // ASCII
    int level{}, hp{}, max_hp{}, mp{}, max_mp{};
    int own_level{};      // lowered by the level sync: the own level behind `level` (0: not lowered)
    // Seamless co-op: a line above the tag for the other members while this
    // member is in its own window or scene ("Kim is in the menu",
    // docs/SEAMLESS.md 5.3); empty otherwise.
    std::string note;
    // Round I1a (19.5.2): a remote player's relation flags (wire::MemberInfo:
    // 1 friend, 2 party, 4 staff tag): the name's colour (party green, friend
    // blue, staff gold, else white).
    std::uint8_t relation{};
    // Release 0.3.0, the AFK mark: the player gave no input for five minutes
    // (the own one by IdleTracker, a slot's by SlotMember, a remote one by
    // RemotePlayer), and a label that carries the mark alone: a remote player
    // that is away with a window open (busy: no tag).
    bool away{};
    bool mark_only{};
    std::uint32_t style{};
    bool enemy{};
    bool vr{};
};
// Inline tag decorations use the same extent for stacking and drawing.
inline constexpr float kVrTagWidth = 1.35f; // in units of the name's text size
float label_badge_width(const OverheadLabel& label, float text_size);
// Presentation only. Never feed these labels to presence or team arrows.
std::vector<OverheadLabel> enemy_labels(const engine::Engine& engine, const LabelView& view);

// Projected outlines have no relation to the optional enemy HP readout.
// Capture the model pose at presentation so the floor markers stay in sync.
struct BattleMark {
    enum Kind { pulse, ring, cross, blast, guard } kind{};
    engine::Vec3f origin{}, axis{};
    float progress{};
};
std::vector<BattleMark> battle_marks(const engine::Engine& engine);
// Whether a label's tag shows on this machine: label_visible, HP left (or a
// capsule), no window open here (rule.window) and not `mark_only`.
bool tag_shown(const LabelRule& rule, const OverheadLabel& label, int players);
// Whether the animated "zzZ" shows over a label, with its tag or without:
// online only, the player away, alive, not a capsule. Off with the name tags
// (LabelMode::off), but not with "My own name tag" off. A window open on this
// machine hides the others' (it would lie over the window), not the own one:
// many leave with the menu open.
bool mark_shown(const LabelRule& rule, const OverheadLabel& label);

// A slot's tag name and colour: online (`members` given) the member's account
// name and relation once its name is known, else the save's player name
// (`save_name`, ASCII; "Player N" when empty) without a relation; offline
// couch co-op and LAN always the save's name. LAN may supply a headset
// flag with an empty name. A member can be away before its name is known.
void name_slot_label(OverheadLabel& label, int slot, std::string_view save_name, const std::array<SlotMember, 4>* members);
// The own tag's name: online the own account name (`account`), as everybody
// else sees it, else (`account` empty: offline couch co-op and LAN) the
// save's name. It does not ask the slots' members, which speak for the other
// slots only (Session::name_slots). No relation.
void name_own_label(OverheadLabel& label, int slot, std::string_view save_name, std::string_view account);
// The colour of a label's name (red, green, blue; 0..1), decided here alone
// for the own tag and everybody else's: the own one pale yellow, a party
// member green, a friend blue, staff gold, else white (round I1a, 19.5.2).
std::array<float, 3> label_name_colour(const OverheadLabel& label);
// The colour of a player's HUD ring (slot 0..3: red, blue, yellow, green),
// white for another slot; and an HP bar's by its share: green, yellow at a
// half, red at a quarter.
std::array<float, 3> label_slot_colour(int slot);
std::array<float, 3> label_hp_colour(float ratio);

// What the layout keeps from one picture to the next, so that tags of players
// who stand about level neither keep changing places nor keep jumping onto
// each other and off again: a figure at rest sways, and so does its tag.
struct LabelStacking {
    std::vector<std::uint64_t> order;                          // the label keys in the order they were placed
    std::vector<std::pair<std::uint64_t, std::uint64_t>> pairs; // two label keys (the smaller first) that stacked
};

class OverheadLabels {
public:
    // A remote player's last presence (seamless co-op): only one in the
    // same stage gets a label.
    struct RemotePlayer {
        std::uint64_t id{};
        std::string name, stage;
        engine::Vec3f position{};
        int species{};
        int level{}, hp{}, max_hp{}, mp{}, max_mp{};
        bool busy{}; // a status / shop window is open: counted, but no tag
        std::uint8_t relation{}; // round I1a: 1 friend, 2 party, 4 staff tag (the name's colour)
        bool away{}; // release 0.3.0: the AFK mark; with `busy` a label of the mark alone (mark_only)
        std::uint32_t style{};
        bool vr{};
    };
    void set_remote_players(std::vector<RemotePlayer> players) { remote_ = std::move(players); }
    const std::vector<RemotePlayer>& remote_players() const { return remote_; }
    // Online: the members in this engine's slots (name_slot_label), handed in
    // by the netcode with the remote players. LAN can supply just headset flags.
    void set_slot_members(std::optional<std::array<SlotMember, 4>> members) { slot_members_ = std::move(members); }
    const std::optional<std::array<SlotMember, 4>>& slot_members() const { return slot_members_; }
    // Online: this member's own account name, for its own tag (name_own_label);
    // empty offline and on LAN.
    void set_own_name(std::string account, std::uint32_t style = 0) { own_name_ = std::move(account); own_style_ = style; }
    const std::string& own_name() const { return own_name_; }
    // Online: this machine's player is away (IdleTracker, not the relay's
    // word); false offline and on LAN.
    void set_own_away(bool away) { own_away_ = away; }
    bool own_away() const { return own_away_; }
    void set_own_vr(bool vr) { own_vr_ = vr; }

    // After the simulation advanced (once per presented update): the
    // labels at the step's state become current, the last ones previous.
    // `own_slot`: this machine's GameSystem slot.
    void capture(engine::Engine& engine, int own_slot, const std::array<engine::Vec3f, 4>* partner_offsets = nullptr, bool replace = false);
    // The same from labels already made: `local` (this engine's players,
    // `local_players` of them joined) and the remote players in `stage`. The
    // own label's `away` is own_away(), a remote player's its own; one that is
    // busy has a label only while it is away (mark_only).
    // A replacement of the current tick keeps the previous tick for the blend.
    void capture(std::vector<OverheadLabel> local, int local_players, std::string_view stage, bool replace = false);
    void reset();
    // A label's occlusion eased towards `hidden` (an eighth of the way per
    // presented frame), so a probe that grazes an edge does not blink. A hide
    // counts only after kHideAfterFrames presented frames in a row (a new
    // label starts as it is).
    static constexpr int kHideAfterFrames = 12;
    float ease_occlusion(std::uint64_t key, bool hidden);
    // The drawn pictures' stacking (draw_overhead_labels); reset() forgets it.
    LabelStacking& stacking() { return stacking_; }
    // The labels between the previous and the current capture (alpha 0..1,
    // the renderer's smooth motion blend; a label that jumped far, appeared
    // or vanished is drawn where it is now).
    std::vector<OverheadLabel> blended(float alpha) const;
    const std::vector<OverheadLabel>& current() const { return current_; }
    // Joined players at the last capture (local and remote in the stage).
    int players() const { return players_; }

    // Whether the labels are hidden as a whole: stage loads, no new picture,
    // a demo running, pad input off (cutscenes), a status / shop window, the
    // title and menu stages. Online, another member's own window or scene
    // hides nothing (its tag carries a note instead), this machine's member's
    // own does (its screen shows the window). `windows` false leaves the
    // status and shop windows out (the ghost figures: a member in a window
    // still stands there; the AFK mark, with LabelRule::window for the tags);
    // window_open() is that part alone.
    static bool hidden(engine::Engine& engine, bool windows = true);
    static bool window_open(engine::Engine& engine);

    // The head point's follow of a local player's head (head_point's
    // `head`: the offset's x and z, the lift as y) for label `key` after
    // `steps` simulation steps (advance_head_follow): `joint` the head joint
    // in the world, `species` the form whose head it is. Without a joint
    // none, and the label's follow is forgotten (the next one starts at the
    // joint itself).
    std::optional<engine::Vec3f> follow_head(std::uint64_t key, const engine::Node& node, int species, std::optional<engine::Vec3f> joint,
                                             int steps = 1);

private:
    std::vector<std::pair<std::uint64_t, HeadFollow>> head_follows_; // per label key
    // The engine frame of the last capture: the follows advance by the
    // simulation steps since (a catch-up update runs several).
    std::optional<std::uint64_t> follow_frame_;

    std::vector<OverheadLabel> previous_, current_;
    std::vector<RemotePlayer> remote_;
    std::optional<std::array<SlotMember, 4>> slot_members_;
    std::uint32_t own_style_{};
    std::string own_name_;
    bool own_away_{};
    bool own_vr_{};
    struct Occlusion {
        std::uint64_t key{};
        float value{};        // eased: 0 seen .. 1 hidden
        int hidden_frames{};  // hidden probes in a row (at most kHideAfterFrames)
    };
    std::vector<Occlusion> occlusion_; // per label key
    LabelStacking stacking_;
    int players_{};
};

// The AFK mark's picture: "z", "z", "Z", each larger than the one before,
// rising to the right one after the other and fading out, over again every
// kAwayPeriod seconds. A letter's centre from the bottom centre of the mark's
// box (y negative: up), its text size and opacity, in the units of a tag of
// scale 1 (the name's text is 17). The letters stay inside the box at any
// time, half their size on every side; at least one is readable (alpha 0.5 or
// more) at any time, all three for a second of every period.
struct AwayLetter {
    char letter = 'z';
    float x{}, y{}, size{}, alpha{};
};
inline constexpr float kAwayMarkWidth = 50.0f, kAwayMarkHeight = 36.0f;
inline constexpr double kAwayPeriod = 3.0;
std::array<AwayLetter, 3> away_letters(double seconds);

// The name tags' layout (draw_overhead_labels draws it): each label's box
// (ImGui units) after the overlap pass, in `labels` order; `shown` false
// for one that does not show (the rule, no HP, off screen, faded out). Its
// opacity is the distance fade, times 0.35 for a hidden player (eased by
// `occlusion`).
struct LabelBox {
    bool shown{};                      // the tag, the AFK mark or both
    float x{}, y{}, width{}, height{}; // top left corner and size
    float anchor_x{}, anchor_y{};      // the head point on the screen
    float alpha{};
    // Release 0.3.0: whether the box holds the tag (tag_shown) and the AFK
    // mark (mark_shown). The mark takes the box's top `mark_height`, centred;
    // the tag stands below it where it stands without the mark. Alone the
    // mark stands right above the head.
    bool tag{};
    float mark_height{}; // 0: no mark
};
// `size` gives a label's box size (its bars and texts), asked only for a
// label whose tag shows; `mark` is the AFK mark's size, added on top of the
// labels that carry it, so no tag lies over another player's mark. Overlapping
// labels stack, the own one like everybody's: the one whose head stands lower
// on the screen (the camera looks down: as a rule the nearer player's) keeps
// its place, the other moves up. With `stacking` (read and written) two of
// them change places only once the upper one's head is the lower by more than
// kStackHold of a label's height, and a stacked pair comes apart sideways only
// once its boxes are that far clear of each other. Place enemies last, also
// keeping them clear of the player's numbers (right from the box centre and
// below its bottom). Those extents never change the placement of player tags.
inline constexpr float kStackHold = 0.3f;
std::vector<LabelBox> layout_overhead_labels(const std::vector<OverheadLabel>& labels, const LabelView& view, const LabelRule& rule, int players,
                                             const std::function<std::pair<float, float>(const OverheadLabel&)>& size,
                                             std::pair<float, float> mark = {}, LabelStacking* stacking = nullptr,
                                             const std::function<std::pair<float, float>(const OverheadLabel&)>& player_numbers = {});

} // namespace dw4::game

struct ImDrawList;
struct ImFont;

namespace dw4::game {

// Draws the labels `rule` lets show (overhead_labels_draw.cpp, ImGui).
// `scale`: the label size factor (window height / 960 times the setting),
// `numbers`: HP / MP numbers beside the bars. Labels that would overlap move
// up above each other (layout_overhead_labels), an occluded one is faint, a
// name has label_name_colour's, a local player's carries the colour of its
// HUD ring (1 red, 2 blue, 3 yellow, 4 green). `font`: the tags' font (null:
// ImGui's current one). `seconds`: the clock of the AFK marks' animation
// (away_letters), any steady one. `stacking`: OverheadLabels::stacking.
void draw_overhead_labels(ImDrawList* list, const std::vector<OverheadLabel>& labels, const LabelView& view, const LabelRule& rule,
                          int players, float scale, bool numbers, ImFont* font = nullptr, double seconds = 0.0, LabelStacking* stacking = nullptr);
// The tags' own pieces, for what is drawn in their manner (the arrows to
// team mates): text with a dark outline, and a bar.
void draw_label_text(ImDrawList* list, ImFont* font, float size, float x, float y, std::array<float, 3> fill, float alpha, const char* text);
void draw_label_bar(ImDrawList* list, float x, float y, float width, float height, float ratio, std::array<float, 3> fill, float alpha);
void draw_battle_marks(ImDrawList* list, const LabelView& view, const std::vector<BattleMark>& marks);

} // namespace dw4::game
