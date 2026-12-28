#pragma once

#include "dw4/adx.hpp"
#include "dw4/axfx.hpp"
#include "dw4/axmix.hpp"
#include "dw4/card_timing.hpp"
#include "dw4/disc_timing.hpp"
#include "dw4/engine/collision.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/extra_forms.hpp"
#include "dw4/engine/gear_set.hpp"
#include "dw4/engine/random.hpp"
#include "dw4/engine/text_fixes.hpp"
#include "dw4/engine/store_roots.hpp"
#include "dw4/motion.hpp"
#include "dw4/sfp.hpp"
#include "dw4/sndf.hpp"

#include <algorithm>
#include <array>
#include <deque>
#include <limits>
#include <random>
#include <span>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace dw4::save {
struct Record;
struct OriginalForm;
}

namespace dw4::engine {

struct CardIo; // save_menu.hpp

void register_default_managers(Engine& engine);

// Game text: bytes with the high bit set pair into Shift JIS codes that the
// 802FB59C table maps to the fonts' UTF-16 codes; other bytes are ASCII.
std::u16string decode_game_text(std::string_view text);
std::string game_text_utf8(std::string_view text);

// DEVICEFOLDER entry (pack 803B0D4C / unpack 803B0D94): kind (0 weapon,
// 1 armor1, 2 armor2, 3 abChip), record, a flag, rank 0..5 and value 0..2047.
struct ItemDevice {
    int type{}, record{};
    bool flag{};
    int rank{}, value{};
    bool favorite{}; // Port 0.2.9: bit 11 was unused on the card. The mark belongs to this copy.
    std::uint32_t pack() const {
        return std::uint32_t(record & 0x3FF) | (flag ? 0x400u : 0u) | (favorite ? 0x800u : 0u) | (std::uint32_t(type & 0xF) << 12) |
               (std::uint32_t(rank & 0xF) << 16) | (std::uint32_t(value & 0x7FF) << 20);
    }
    static ItemDevice unpack(std::uint32_t word) {
        return {int((word >> 12) & 0xF), int(word & 0x3FF), (word & 0x400u) != 0, int((word >> 16) & 0xF),
                int((word >> 20) & 0x7FF), (word & 0x800u) != 0};
    }
};
// Drop table id (GameSystem::item_tables order) + record -> rolled equipment.
ItemDevice roll_item_device(int table, int record, int level);
// What an online event adds to a found weapon, Core or Board (the colours and
// the Mods of OnlineRules::bonus), right after its own roll. The better value
// and the higher number of Mods stay: an event never lowers a find. Chips and
// the placeholder records stay as rolled. One draw where a colour is on offer,
// one more for the value of a hit; one for the Mods, one more for their number.
void add_event_bonus(const Engine& engine, ItemDevice& device, const BonusRates& rates);
// The same for the extra weapon of a boss (BonusRates::boss, boss_reward.hpp),
// right after its own roll. Its colour is certain: the highest one in reach
// that is not above rates.boss. Here a colour out of reach does step down, and
// blue is always in reach. Then the Mods, as above; the colours' chances
// (BonusRates::color) and their flags do not count. The better value and the
// higher number of Mods stay. One draw for the value, one for a chance of Mods,
// one more for their number. Does nothing with rates.boss 0.
void add_boss_bonus(const Engine& engine, ItemDevice& device, const BonusRates& rates);
// 803B07E0: the name color of a device by its value (grey for chips and the
// placeholder records).
Vec3f device_color(const ItemDevice& device);
// The database table of a device kind: weapon, armor1, armor2, abChip.
const char* device_table(const ItemDevice& device);
class DatabaseManager;
// 803B08F8: a device's shop price. HANBAI (buy) adds 100 per value point,
// KAITORI (sell) 25; weapons and Cores add a Mods bonus.
int device_price(const DatabaseManager& db, const ItemDevice& device, bool buy);
// 802EDC54: a floating number (0 damage, 1 EXP, 2 heal, 3 player damage,
// 4 bits) rising from a world position.
void show_number(Engine& engine, int kind, int value, const Vec3f& position);

// Original scaled node/timer clock (8030FA2C / 8031DE44 family).
struct NodeTimer {
    float scale = 1.0f;
    std::int64_t bias{};
    std::int64_t end{};
    std::int64_t saved_world = -1;
    float cached_frames{};
    std::int64_t previous{};
};
std::uint64_t scaled_clock(std::int64_t world, float scale);
void timer_start(NodeTimer& timer, std::int64_t world, std::int64_t end = 0);
std::int64_t timer_time(const NodeTimer& timer, std::int64_t world);
float timer_frames(NodeTimer& timer, std::int64_t world);
bool timer_expired(const NodeTimer& timer, std::int64_t world);
std::int64_t frames_to_time(float frames);

// ---------------------------------------------------------------------------
class SceneManager final : public Manager {
public:
    SceneManager() : Manager("igSceneInfo") {}
    bool accepts(const ObjectView& info) const override { return info.is_a("igSceneInfo"); }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    const std::vector<ObjectView>& scenes() const { return scenes_; }
    // Camera paths (igGraphPath lists) keyed by scene name.
    ObjectView find_scene(std::string_view name) const;

private:
    std::vector<ObjectView> scenes_;
};

class LayerManager final : public Manager {
public:
    LayerManager() : Manager("beLayerCtl") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beLayerInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    // The layer group of that name (after ORDER; null without), and all of
    // them (seamless co-op: a member's own window hides layers in its own
    // picture only, Engine::scoped_picture_hidden).
    const Node* group(std::string_view name) const;
    bool adopt(Node* root);
    std::vector<const Node*> groups() const;
    // Whether the layer switch shows that group (true without such a layer).
    bool shown(std::string_view name) const;

private:
    void order(Engine& engine, Ram& ram);
    std::vector<std::unique_ptr<Ram>> rams_;
    std::vector<std::string> groups_;
    std::unique_ptr<Node> layer_switch_;
    Node* layer_parent_ = nullptr; // the node layer_switch_ hangs under (a stage scene's LAYERPARENT)
    std::vector<std::unique_ptr<Node>> group_nodes_;
    bool ordered_{};
};

class BkColorManager final : public Manager {
public:
    BkColorManager() : Manager("beBkColor") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beBkColorInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    Vec4f color() const { return color_; }
    // The visual context's clear colour from elsewhere (vtable +0x2C8 with
    // 0xFF000000: the soft reset 0x80347DE8 and NEXTSTAGE 0x8034801C set it
    // black; this manager sets it once, at its first update, 0x802F2A40).
    void set_color(const Vec4f& color) { color_ = color; }

private:
    std::vector<std::unique_ptr<Ram>> rams_;
    Vec4f color_{0, 0, 0, 1};
};

class CameraManager final : public Manager {
public:
    CameraManager() : Manager("beCameraCtrl") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beCameraCtrlInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;
    // The current viewer's own update (beCameraMode vfunc +0x78, 802F4268):
    // the viewer module (vtable 804F1B40, +0x74 = 8040DA1C -> 8040F90C)
    // sits in the same serial scheduler list (+0x0C) as the managers but
    // ahead of them: it adds itself in its +0x5C (8040D488, 8028A398 at
    // 0x8040D7A8) when the application adds its modules early (8040F1C8..
    // 8040F1F8 -> 8028A268), while the demo (802F7C58) and the messenger
    // (80304BB0) join only with the plugins. So it advances its clock and
    // sets the camera matrix the frame is drawn and steered with before the
    // demo or the camera update can change the viewer. Engine::step (and
    // Engine::restore) call it first, before the messenger, the stage
    // loader, the demo and the managers.
    void begin_frame(Engine& engine);
    // The camera of this frame (begin_frame's), or the live one before it ran.
    void frame_camera(Engine& engine, FrameCamera& camera);
    // Per-slot cameras (seamless co-op, docs/SEAMLESS.md 4.1): a box camera
    // for every slot of Engine::player_cameras(). Each runs the original box
    // camera logic (802F2BC0) with the centre at its own player, which is
    // the original's one-player case exactly; a demo viewer, the SHAKE
    // pattern and SETBOXCAMERA are shared by every slot. Without per-slot
    // cameras (or for a slot without one) this is frame_camera(engine, camera).
    void frame_camera(Engine& engine, FrameCamera& camera, int slot);
    // Host input may read this frame's view without advancing a camera.
    const std::optional<FrameCamera>& sampled_camera(int slot) const {
        return slot >= 0 && slot < 4 && player_frame_[std::size_t(slot)] ? player_frame_[std::size_t(slot)] : frame_;
    }
    // The camera mask changes (Engine::set_online, at a membership step,
    // identically on every machine): slots that leave the mask lose their
    // box, `heirs` (the members that played with the shared camera until
    // now, when the mask was 0) take over the shared box state so their
    // picture does not cut, and every other new slot starts with the first
    // run of SETBOXCAMERA (a direct cut to its box).
    void set_player_cameras(Engine& engine, std::uint8_t before, std::uint8_t after, std::uint8_t heirs);
    // Whether the slot's picture is a demo viewer's, a scene every member
    // watches, not its own (or the shared) box camera (presentation).
    bool demo_picture(int slot) const;
    // A hash of every slot's box state (the membership lane's net
    // fingerprint; not in Engine::fingerprint).
    std::uint64_t player_box_hash() const;
    // Where a slot's box camera centres (its player's last position; the
    // capsule's surroundings while it is defeated). Null without a box.
    const Vec3f* player_box_centre(int slot) const;
    // DW4_CAM_CHECK (a check of test runs): steps where slot 0's own camera
    // differed from the shared one while player 1 was the only player.
    std::uint64_t check_mismatches() const { return check_mismatches_; }
    std::uint64_t check_frames() const { return check_frames_; }

    struct CameraPath {
        std::string name;
        std::vector<Node*> nodes; // root .. igCamera
        Node* camera{};
    };

private:
    // beCameraBoxData ([7] of a box camera info): the pivot that follows the
    // players' centre, the rotation ("target") and distance ("eye")
    // transforms, [0] the live ones and [k] those of camera box k, and the
    // boxes' bounds ([0] unused).
    struct BoxData {
        Node* pivot{};
        std::vector<Node*> eyes, targets;
        std::vector<std::pair<Vec3f, Vec3f>> boxes;
    };
    // The "SHK" data of SHAKE (802F3B2C): a digit pattern of directions,
    // each held for `step` frames, for `total` frames.
    struct Shake {
        std::string pattern;
        float amplitude{}, step{}, total{};
        std::size_t index{};
        bool fresh = true;
        Vec3f eye{}, target{};
        // The camera RAM's named timers: "SHAKEONE" steps the pattern (SHAKE
        // removes it, so the first update steps), "SHAKEALL" ends the shake
        // (802F3474 / 802F34D4 check, 802F34C8 / 802F3DF4 start).
        std::optional<NodeTimer> one;
        NodeTimer all;
    };
    struct CameraRam : Ram {
        std::optional<BoxData> box;
        std::optional<Shake> shake;
        std::vector<CameraPath> paths;
        // beCameraDemoData ([7]): a demo camera info's own path and length.
        std::optional<CameraPath> demo_data;
        std::int64_t demo_data_duration{};
        // RAM +18: 0 until the box or demo update has run once after
        // SETBOXCAMERA / SETDEMOCAMERA (802F37AC clears it).
        int state{};
        // Port fallback for a SETDEMOCAMERA name without a demo camera info
        // (the original's ISDEMOCAMERA wait would never end): the path of
        // this camera holding a node of that name, -1 for none.
        int named_path = -1;
        std::int64_t named_start{}, named_duration{};
        bool named_active{};
        // The RAM's CAMHOKAN timer, the box camera's blend step (802F2BC0).
        std::optional<NodeTimer> hokan;
    };
    // The manager's one viewer (+28, 802E1478) once the box or the demo
    // update made it the current viewer (8040F870): the camera path it
    // evaluates and its time, which 802F4268 advances by the frame step and
    // holds at the duration (+68), so a finished demo keeps its end pose.
    struct Viewer {
        const CameraRam* ram{};
        const CameraPath* path{};
        std::int64_t time{}, duration{}, last{};
        bool finished{};
    };
    std::vector<std::unique_ptr<CameraRam>> rams_;
    std::optional<Viewer> viewer_;
    // Box camera state (802F2BC0, manager +2C..+D4).
    Vec3f centre_{-1.0f, -1.0f, -1.0f};
    bool centre_moved_{};
    float blend_{};
    int box_{}, previous_box_{};
    Mat4 saved_eye_, saved_target_;
    std::optional<FrameCamera> frame_;
    // Per-slot cameras: the box state of 802F2BC0 (manager +2C..+D4) per
    // player slot, with that slot's own live pivot / eye / target matrices
    // in place of the shared scene nodes (which only the shared camera writes).
    struct PlayerBox {
        bool started{};
        Vec3f centre{-1.0f, -1.0f, -1.0f};
        bool centre_moved{};
        float blend{};
        int box{}, previous_box{};
        Mat4 saved_eye, saved_target;
        Mat4 pivot, eye, target;
        std::optional<NodeTimer> hokan;
        Vec3f shake_eye{}, shake_target{};
        // The viewer event at which this slot's box made the box path its
        // viewer (802F2F70..802F30E8 per slot): later than the last demo
        // viewer, the slot sees its box camera.
        std::uint64_t box_event{};
    };
    std::uint64_t viewer_events_{}, demo_event_{};
    std::array<PlayerBox, 4> player_box_{};
    std::array<std::optional<FrameCamera>, 4> player_frame_{};
    std::uint64_t check_mismatches_{}, check_frames_{};
    void update_player_box(Engine& engine, CameraRam& ram, int slot, bool fresh);
    void update_box(Engine& engine, CameraRam& ram);
    void set_viewer(const CameraRam& ram, const CameraPath& path, std::int64_t duration);
    // The frame's camera: the shared one (`own` null) or a slot's.
    void compute_camera(Engine& engine, FrameCamera& camera, const PlayerBox* own = nullptr, int slot = 0);
    bool named_demo_running(const Engine& engine) const;
};

class StageCtlManager final : public Manager {
public:
    StageCtlManager() : Manager("beNDMWStageCtl") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beNDMWStageCtlInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;

private:
    std::vector<std::unique_ptr<Ram>> rams_;
    // 80347BB4: the soft reset (RAM +18 state, _resetTrgTime).
    int reset_state_{};
    std::int64_t reset_time_{};
};

class SwitchCtrlManager final : public Manager {
public:
    SwitchCtrlManager() : Manager("beSwitchCtrl") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beSwitchCtrlInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;

private:
    std::vector<std::unique_ptr<Ram>> rams_;
};

class LogoManager final : public Manager {
public:
    LogoManager() : Manager("beNDMWLogo") {}
    bool accepts(const ObjectView& info) const override { return info.type() == "beNDMWLogoInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    void update(Engine& engine) override;

private:
    // CTRL data of 803B18BC: state / sub / step / substep ([4]..[7]), the
    // card slot being checked (+44), the per-slot error flags (+72 / +76),
    // whether a slot can hold the save (+56), check again from slot A (+48),
    // the answer of the question (+60), the slot and kind of the reported
    // problem (+64 / +68) and the card worker (+40).
    struct LogoRam : Ram {
        int state{}, sub{}, step{}, substep{};
        int slot{};
        std::array<std::uint32_t, 2> flags{};
        bool usable{}, restart{};
        int choice{}, problem_slot = -1, problem = 2;
        std::shared_ptr<CardIo> io;
    };
    std::vector<std::unique_ptr<LogoRam>> rams_;
};

// Sound, sound effects and movies (beAsmSound2 command handler 80314F14).
// The BGM (type 1) and ambience (type 2) streams are the CRI ADX files the
// stage's sound list names as "[archive.entry]"; the host's audio service
// pulls them mixed through render(). Sound effects (types 3/4) are requests
// into the sfp banks (the common allse.sfp and the stage's beStaticInfo
// banks) or, without a request id, ADX files on the four SE stream channels.
// A movie (MOVIE PLAY, Sofdec) plays its ADX sound on the movie channel and
// hands its MPEG-1 video to the host, which shows it over the screen.
class SoundManager final : public Manager {
public:
    SoundManager() : Manager("beSound") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override;
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;
    // The CRI driver part (stream ramps and fades, SE sequences) also runs
    // while the stage is not active; the cues and the movie are RAM work.
    void update_inactive(Engine& engine) override { update_driver(engine); }
    // Presentation (seamless co-op, docs/SEAMLESS.md 5.3): the member this
    // machine plays; the sound effects a member's own window or scene started
    // (inside its scope) are heard only on that member's machine. -1 (offline):
    // every sound plays.
    void set_listener_slot(int slot) {
        DW4_OBJECT_ENTRY(sound);
        listener_slot_ = slot;
    }
    // Whether this machine's output plays a sound of `owner` (the member
    // whose own window or scene started it, -1 the instance's): every sound
    // offline, online the instance's and the listener's own (render's filter).
    bool heard_here(int owner) const { return owner < 0 || listener_slot_ < 0 || owner == listener_slot_; }
    // The sounds held right now (the streams and sfp entries with a play id)
    // and the member each belongs to: the owners heard_here reads (tests).
    struct HeldSound {
        std::uint64_t serial{};
        std::string name;
        int owner = -1;
    };
    std::vector<HeldSound> held_sounds() const;
    // Test tool (presentation): with keep set, render()'s mixer notes every
    // sound it meets, once per verdict, on the path the sound takes: the play
    // id (a stream's, or the sfp sound a voice plays, sndf::Mirror::Tag), the
    // member it took the sound for, and `heard`: its samples went into this
    // machine's mix, or the filter left it out (heard_here). A sound noted
    // both ways was left out and mixed all the same. take_output_sounds hands
    // the notes over.
    struct OutputSound {
        std::uint64_t serial{};
        int owner = -1;
        bool heard{};
    };
    void keep_output_sounds(bool keep) {
        DW4_OBJECT_ENTRY(sound);
        keep_output_ = keep;
    }
    std::vector<OutputSound> take_output_sounds() {
        DW4_OBJECT_ENTRY(sound);
        return cross_out(output_sounds_);
    }
    // Far sounds (sound_origins.cpp, SEAMLESS.md 5.3): online outside the hub
    // stages a sound effect or voice with a source in the stage plays on this
    // machine only while its source is in this machine's picture (a margin at
    // the edges, a short fade), unless the listener caused it or it happens
    // to him; another member's own window (quick panel, exit prompt) is not
    // heard at all. Once a step, after the managers: every running sound
    // follows its source. Presentation only.
    void follow_sounds(Engine& engine);
    // Whether a sphere is in the picture `camera` shows (`widen`: the x scale
    // of the widescreen picture, Engine::picture_widen), up to `margin` half
    // pictures past its edges.
    static bool in_picture(const FrameCamera& camera, float widen, const Vec3f& centre, float radius, float margin);
    // The sounds followed now (tests, traces): the play id, whether this
    // machine's output wants it, and the level of its last AX frame (0..1).
    struct FollowedSound {
        std::uint64_t serial{};
        std::vector<SoundOrigin> origins;
        Vec3f point{};       // of the first origin with a place
        bool wanted = true;
        float level = 1.0f;
    };
    std::vector<FollowedSound> followed_sounds() const;
    // Online: the sounds started while it lives belong to the member `slot`
    // (-1 changes nothing). A member's own copies of the window models and
    // cursors update outside its scene scope (ModelCtrlManager's sound
    // subcommands, SelectCtrlManager's cursors) and start their sounds there,
    // which are its own window's all the same (SEAMLESS.md 5.3).
    class OwnSounds {
    public:
        OwnSounds(SoundManager* sound, int slot) : sound_(slot >= 0 ? sound : nullptr), saved_(sound_ ? sound_->own_slot_ : -1) {
            if (sound_) sound_->own_slot_ = slot;
        }
        ~OwnSounds() {
            if (sound_) sound_->own_slot_ = saved_;
        }
        OwnSounds(const OwnSounds&) = delete;
        OwnSounds& operator=(const OwnSounds&) = delete;

    private:
        SoundManager* sound_;
        int saved_;
    };
    // One field of the CRI servers (the stream reads on the simulated drive,
    // decoding, PLAYING; disc_timing.hpp), at the field's VI time (outside a
    // movie the frame's world time), standing for the servers of the next
    // retrace: the engine runs it after the managers and before the movie
    // player (Engine::update_managers), so the whole frame's update comes
    // before it as in the original, whose server threads run at the retrace
    // before the frame; in a field an update covers update_held runs it.
    void server_tick(Engine& engine);
    // The CRI servers run on every retrace, also in the fields an update
    // covers (the movie's open and codec waits, Engine::hold_update).
    void update_held(Engine& engine) override;
    // The movie player module (igMovieManager 802B11BC, scheduled by MOVIE
    // PLAY after every manager): the codec update 802AE8B8 of the playing
    // movie, from the frame after its open on (Engine::update_managers).
    void update_movie_player(Engine& engine);
    // 802AF560 (the skip, and igMovieManager's reset at the start of the
    // module reload before a stage's teardown, clear_stage from
    // Engine::reset_modules): every movie stops.
    void stop_movie(Engine& engine);
    // Interleaved stereo 16-bit PCM at kOutputRate: the AX mix at the DSP
    // rate, resampled. Successive calls continue the audio seamlessly,
    // whatever their sizes and however they run ahead of or fall behind the
    // game (a host keeping its queue filled).
    void render(std::int16_t* out, std::size_t frames);
    static constexpr int kOutputRate = 48000;
    // The player's volumes of the output's three groups (settings.ini [audio]
    // music / effects / movies, 0..1): the music is the BGM stream (channel 0),
    // the effects the ambience and sound effect streams (channels 1-5, the
    // voices among them) and the SNDF's effect voices with their reverb, the
    // movies Sofdec's sound. Each scales its group's samples in the mix of the
    // next AX frames (ramped across one frame, no click), before the
    // compressor, as a lower level of the game's own would. Presentation only:
    // the game's sound state, the snapshot and the fingerprint never see it;
    // at 1 (the default) the mix is the same bit for bit.
    void set_mix_gains(float music, float effects, float movie);
    // The output sample at which the audio of the game's AX frame `frame`
    // begins under the current mapping (tests, traces).
    double audio_frame_sample(std::int64_t frame) const;
    // Test tool: with DW4_AUDIO_DUMP_STREAMS set, render() also keeps the
    // part of the same mix (before the compressor, through the same
    // resampler) of the stream channels DW4_AUDIO_STREAMS_CHANNELS names
    // (digits, 0 BGM, 1 ambience, 2-5 the SE streams, 6 the movie; default
    // 01), so the output minus it is the rest as the full mix has it, like the
    // reference captures' residuals.
    const std::vector<std::int16_t>& stream_part() const { return stream_part_; }
    // An ACTION2 action started on a model (ACTION_BROADCAST, 803130D4): the
    // model's SE set (beSeInfo) sends it MODELCTRL SETSOUND for each sound of
    // the action, which the model queues as a sound subcommand.
    void action_started(Engine& engine, const std::string& model, int index, std::string_view action);
    // Randomizer: a donor stage's sounds for its families and their effects
    // (the /s member's SE sets of those models, the sounds they name with
    // their files, and the sfp banks of those files); returns the banks added.
    std::vector<std::string> add_donor_sounds(Engine& engine, const IgbDocument& preliminary, const std::set<std::string, std::less<>>& models);
    // The SE cues of a model's set that could not play: a sound the stage
    // lacks or one no loaded sfp bank holds (randomizer sweep). nullopt: the
    // model has no SE set at all.
    std::optional<std::vector<std::string>> missing_cues(Engine& engine, std::string_view model);
    // The model's SE set came from a donor stage (add_donor_sounds).
    bool donor_set(std::string_view model) const { return donor_sets_.contains(model); }
    // SOUND PLAY of a model's sound subcommand (803105DC): the play id (0:
    // nothing started) and the sound's type (beSoundData [4]; only a type 4
    // sound keeps its subcommand, for the end call).
    std::uint64_t play_model_sound(Engine& engine, const std::string& name, int& type);
    // SOUND VOLUMECTL UP / DOWN with a play id (80315340 -> 802F64F0): the
    // BGM entry holding that id, else the ambience's, else every sound effect
    // entry holding it fades from `from` to `to` over `frames`.
    void fade_id(std::uint64_t id, float from, float to, float frames);
    // The SNDF as the game sees it (tests and traces).
    const sndf::Driver& driver() const { return driver_; }
    // The movie playing (MOVIE PLAY: the Alchemy movie plugin's
    // igCriMovieCodec over CRI Sofdec, see play_movie): its video stream,
    // the player's state and the picture on the screen.
    struct Movie {
        std::string name; // beMovieInfoData [2] file
        std::vector<std::uint8_t> video;
        double frame_rate = 30000.0 / 1001.0;
        std::size_t pictures{};
        std::vector<std::uint32_t> picture_ends; // sfd::Streams::picture_file_ends
        // open: the open's header read (the frame of MOVIE PLAY waits for it);
        // prep: mwPlyStart was called, the MW player prepares (status PREP);
        // play: it plays (status PLAYING); end: PLAYEND, the codec keeps
        // running until the stage's teardown stops it.
        enum class Phase : std::uint8_t { open, prep, play, end };
        Phase phase{Phase::open};
        int frames{};             // codec updates so far (802AE8B8)
        int ready_frame{-1};      // the codec update whose server pass had the stream's first read
        std::int64_t start{};     // VI time playback started (803E38C4: the sound's ADXT unpaused)
        int taken{-1};            // last picture mwPlyGetCurFrm returned (803F994C)
        int previous{-1};         // the picture taken before the last codec update
        // The picture on the screen: the XFB of the frame whose codec update
        // takes picture k still shows k - 1 (Dolphin), so each frame shows
        // the picture of the codec update before its own, from its covered
        // field on (none before the first).
        int visible{-1};
        int after_last{};         // codec updates since the last picture was taken
        int skipped{};            // pictures Sofdec dropped as late
        bool sound_on{};          // the sound plays (render mixes it)
        std::uint32_t serial{};   // changes with every PLAY
    };
    const Movie* movie() const { return movie_ ? &*movie_ : nullptr; }
    // The picture a movie that stopped (802AF560: a skip or the teardown)
    // leaves on its layer: the last one its codec took (mwPlyGetCurFrm). The
    // frames after the stop run no codec update, so their XFB shows that
    // picture, not the one before it (Dolphin d_skipeven2), until the stage
    // changes. serial: the movie's (Movie::serial); picture -1: none taken.
    struct MovieStill {
        std::uint32_t serial{};
        int picture{-1};
    };
    const MovieStill& movie_still() const { return movie_still_; }
    // Save states: the streams that play on into the next stage, and back.
    std::shared_ptr<const void> persistent() const;
    void restore(Engine& engine, const std::shared_ptr<const void>& state);
    // Online (round J): the game's SNDF and sfp pool as a restored engine has
    // them (fresh: the stage snapshot does not keep them), at a live load's
    // snapshot. The audio's copy (the mirror) keeps what still rings.
    void fresh_game_driver();
    // `canonical`: the hashes' form (SnapshotForm::canonical) writes 0 for the
    // decoding positions (frames_read: audio only, never read by the game).
    static void serialize_persistent(class StateArchive& archive, std::shared_ptr<const void>& state, bool canonical = false);
    // The C library's rand() state (net fingerprint).
    std::uint32_t random_state() const { return random_; }

    // A Cri sound entry's volume fade (disc_timing.hpp).
    using Fade = CriFade;

    // A stage loader read on the simulated drive (the loader's own CRI file
    // stream, CriStreams::Loader, after the stream handles' reads): the whole
    // AFS entry (or `count` sectors of it from sector `first`) in requests of
    // up to 64 sectors; loading() holds until its last chunk is booked.
    // Returns the sectors read (0: nothing to read).
    std::uint32_t read_entry(Engine& engine, unsigned archive, unsigned entry, std::uint32_t first = 0,
                             std::uint32_t count = 0xFFFFFFFFu);
    bool loading() const { return cri_.loader.active; }
    // A loader read of `sectors` at a disc offset (the boot's catalog and
    // AFS directory reads), and where an archive starts on the disc.
    void read_disc(std::uint64_t offset, std::uint32_t sectors) { cri_.load(offset, sectors); }
    std::uint64_t archive_offset(Engine& engine, unsigned archive) const { return disc_extent(engine, archive, ~0u).first; }

    // ---- The host stores (dw4/engine/sound_store.hpp, docs/ROLLBACK_D2.md).
    // The banks and stream files the sound names now, the game's driver's and
    // the audio copy's too. With the host heap open: the lists are the host's.
    void store_roots(StoreRoots& roots) const;
    // Whether something may have lost its last name here since the last sweep:
    // an engine outside the arena looks at the end of its step.
    bool stores_moved() const { return stores_moved_; }
    void set_stores_moved(bool moved) { stores_moved_ = moved; }

private:
    // The SNDF's AX-frame sequencer (802A8F7C, an AX callback) up to the
    // frame's world time and, with `frame`, the entries' fades of the Cri
    // module's update (802F53B8; its server pass is server_tick); without it
    // (a field the frame's update covers, after that field's server_tick)
    // only the AX frames, up to the retrace's VI time.
    void update_driver(Engine& engine, bool frame = true);
    // 802F53B8's entry pass: stream fades and volumes, sfp entries' SEQ fades.
    void update_entries(Engine& engine);
    // beSoundData: [4] type (1 BGM, 2 ambience, 3/4 sound effects), [5] file
    // list index, [6] SE request id (-1: an ADX file), [8] volume in 0.1 dB,
    // [9] priority of an ADX sound effect on the SE stream channels.
    struct SoundData {
        int type{}, file{}, volume{};
        std::uint32_t request{0xffffffffu};
        int priority{};
    };
    // One of the Cri object's ADX sound entries (802F66C8): channel 0 BGM
    // (Cri +0x20), 1 ambience (+0x24), 2-5 the four SE stream handles (the
    // first entries of the SE list +0x28), each on the CRI slot of its index.
    struct Stream {
        std::string name;                // entry +8: set when a sound starts, cleared when it stops
        std::string file;                // "[archive.entry]" it was opened from
        std::uint64_t serial{};          // entry +24: nonzero while the entry holds a sound
        int priority{};                  // entry +34: beSoundData [9] of the sound started last
        int type{};                      // entry +32: beSoundData [4] of the sound started last
        int volume{};                    // fade object +12: the sound's volume, 0.1 dB (beSoundData [8])
        int owner = -1;                  // presentation: the member whose own window started it (-1 none)
        int out_volume{-999};            // ADXT_SetOutVol (0.1 dB): volume + base, then the fade's steps
        Fade fade;
        // Audio only (never consulted by the game): the decoder the host mixes
        // and its AX voice's sample-rate converter.
        std::uint64_t frames_read{};     // source frames decoded so far
        std::unique_ptr<adx::Decoder> decoder;
        axmix::LinearSrc src;
    };
    // A loaded sfp bank with its samples decoded once.
    struct SeBank {
        std::string name; // lower-case file name
        sndf::BankRef data;
        bool common{};
    };
    // One of the Cri SE list's 48 sfp entries (802F66C8: 8031C99C(sound, -1)
    // after the four ADX entries). Entry i is SE list index 4 + i, the SNDF
    // sequence number its requests play on (8031CCFC).
    struct SfpEntry {
        std::uint64_t serial{};  // +24: the play id (0: free)
        int owner = -1;          // presentation: the member whose own window started it (-1 none)
        int type{};              // +32: beSoundData [4]
        int priority{};          // +34: beSoundData [9]
        std::string name;        // +8
        int seq{};               // sound object +12 -> +8: the sequence (0: none)
        std::uint32_t request{}; // ... +20
        bool seen{};             // ... +24: GETSTATUS saw the sequence play
        int volume{};            // fade object +12: beSoundData [8]
        Fade fade;
    };
    static constexpr std::size_t kSfpEntries = 48;
    static constexpr int kSfpFirstSeq = 4;
    // SOUND PLAY <name> (80314FC8): the play id (the Cri serial of the
    // started sound, 0 if nothing started).
    std::uint64_t play(Engine& engine, const std::string& name);
    // The member a sound started now belongs to (OwnSounds, else the scene
    // scope; -1 the instance's, always offline).
    int sound_owner(const Engine& engine) const;
    int own_slot_ = -1; // OwnSounds
    // Far sounds (presentation): the sounds started with an origin, by play
    // id; a sound without an entry plays at full level.
    struct FollowedOrigin {
        SoundOrigin origin;
        std::uint32_t life{};   // ModelRam::life of the model at the start
        bool gone{};            // the model ended its life: the sound stays where it was
        bool located{};
        Vec3f offset{}, point{}; // the source's middle in the model's space and in the world
        float radius{};
    };
    struct Followed {
        std::string name;
        std::vector<FollowedOrigin> origins; // several: sounds of one name within the repeat lock
        std::uint64_t frame{};  // the engine frame it started in
        std::uint64_t seen{};   // the last one the game or the audio's copy held it
        bool wanted = true;     // this machine plays it
        bool fresh = true;      // not mixed yet: the level starts at its goal, without a fade
        float from = 1.0f, level = 1.0f; // of the AX frame being mixed: its first and last sample
    };
    std::map<std::uint64_t, Followed> followed_;
    // A sound effect started, or was refused by the repeat lock of a sound of
    // that name that just started (the two are one sound from two sources).
    void follow_started(Engine& engine, std::uint64_t serial, const std::string& name);
    void follow_refused(Engine& engine, const std::string& name, int owner);
    void locate(Engine& engine, FollowedOrigin& followed) const;
    void step_levels(); // once per AX frame, before the voices
    // The levels of a sound in the AX frame being mixed (1, 1 when it is not followed).
    std::pair<float, float> followed_level(std::uint64_t serial) const {
        const auto found = followed_.empty() ? followed_.end() : followed_.find(serial);
        return found == followed_.end() ? std::pair(1.0f, 1.0f) : std::pair(found->second.from, found->second.level);
    }
    // 802F5828: a BGM or ambience start on its channel (0 while the channel
    // still runs: it fades out first).
    std::uint64_t start_bgm_env(Engine& engine, const std::string& name, const SoundData& data);
    // 802F5A04: a sound effect, an sfp request or an ADX file on an SE stream channel.
    std::uint64_t start_effect(Engine& engine, const std::string& name, const SoundData& data);
    // 802F5B64: an sfp request on an entry of the SE list (802F56B0), its
    // sequence set and played (8031CCFC) at SEQ volume 127; the play id or 0.
    std::uint64_t start_sfp(Engine& engine, const std::string& name, const SoundData& data);
    // 802F56B0 for the sfp entries: the first free one, else the one with
    // the oldest serial among those whose priority does not exceed the
    // sound's (stopped first); -1: none.
    int choose_sfp_entry(int priority, std::int64_t now);
    // 802F5F98 for an sfp entry: serial and name cleared, the fade reset,
    // SEQ volume 0 and, while the driver still reports the sequence, its
    // stop (8031CF94, 8031CE14).
    void stop_sfp(std::size_t index, std::int64_t now);
    // 8031D0F0 for an sfp entry: 1 while GETSTATUS reports the sequence's
    // track or its voices alone (remembered as seen), else 0 once it was
    // seen and 1 before.
    int sfp_status(SfpEntry& entry);
    // 8031CF94 for an sfp entry: the SEQ volume (SNDF command 4).
    void sfp_volume(const SfpEntry& entry, int volume, std::int64_t now);
    // The driver the game sees, ticked for the AX frames that began before
    // `ticks` (CPU ticks of the world clock).
    void advance_driver(std::int64_t ticks);
    // When the frame's sound commands reach the SNDF's ring: the world time of
    // the update plus 0.6 ms (Dolphin's dng102b1 onsets: a request less than
    // 0.57 ms before an AX frame boundary is run a frame later, one 0.65 ms or
    // more before it at that boundary; the game's update before its sound
    // requests).
    static constexpr std::int64_t kCommandTicks = 291600;
    std::int64_t command_ticks(Engine& engine) const;
    std::int64_t ax_frame_ticks(std::int64_t frame) const { return cri_.ax_phase + frame * CriStreams::kAxFrameTicks; }
    sndf::Driver::Banks driver_banks() const;
    // 802F68D0 (SOUND ONFREEZE / OFFREEZE): every running type 4 entry goes
    // silent (an sfp entry's SEQ volume 0, an ADX entry's output volume
    // -999) or back (127 / 0 dB).
    void freeze(Engine& engine, bool off);
    // 802F5828 / 802F5A04 after the entry is chosen: pause, SetOutVol,
    // ADXT_StartAfs, the PLAYatPAUSE flag, the serial (0: not started).
    std::uint64_t start_stream(Engine& engine, int channel, const std::string& name, const SoundData& data);
    bool open_stream(Engine& engine, Stream& stream, const std::string& name, const SoundData& data);
    // 802F56B0 for an ADX sound effect: the first free SE stream entry, else
    // the oldest whose priority does not exceed the sound's (stopped); -1: none.
    int choose_se_channel(int priority);
    // 8031D0F0: 1 while the channel's stream runs (ADXT status 1-4), 0 when
    // it is stopped or has played out.
    int busy(int channel) const;
    // 802F6FB0: ISREADY of a name ("ALL": every running ADX entry).
    bool ready(std::string_view name) const;
    // 802F61F8 / 802F6334: the BGM entry of that name, else the ambience's,
    // else every SE stream entry of that name.
    template <class F> void for_named(std::string_view name, F&& f);
    // 802F6334: a fade of the BGM entry of that name, else the ambience's,
    // else of every SE list entry of that name (the sfp entries too).
    void fade_named(std::string_view name, float from, float to, float frames);
    // The game's calls into its SNDF (driver_), also replayed on the audio's
    // copy (audio_driver_) between the same ticks; a set names the sound the
    // request belongs to for the audio's copy (presentation, Mirror::Tag).
    bool seq_set(int seq, std::uint32_t request, std::int64_t time, sndf::Mirror::Tag tag = {});
    bool seq_play(int seq, std::int64_t time);
    bool seq_stop(int seq, std::int64_t time);
    void seq_volume(int seq, int volume, std::int64_t time);
    // DW4_TRACE_SOUND: the SNDF voices that started and ended (the game's driver).
    void trace_voices(Engine& engine);
    std::vector<std::uint32_t> traced_voices_;
    bool trace_audio_{};                   // render() notes the streams' audio starts for the next update's trace
    std::vector<std::string> audio_trace_;
    // 8031D294 (ADXT_Pause) on a channel's handle.
    void pause_channel(Engine& engine, int channel, bool paused);
    // 802F7244: the SNDF master volume, set once (803C2734).
    void set_sndf_volume(int volume);
    // The channel's CRI handle (slot = channel) and the simulated disc reads
    // that decide when a stream is ready (disc_timing.hpp).
    CriStreams::File stream_file(Engine& engine, unsigned archive, unsigned entry, const adx::Header& header) const;
    std::pair<std::uint64_t, std::uint32_t> disc_extent(Engine& engine, unsigned archive, unsigned entry) const;
    void trace_cri(Engine& engine, int inflight_before, std::int64_t done_before, const std::array<bool, CriStreams::kSlots>& playing_before);
    void play_movie(Engine& engine, const Ram& ram, const std::string& name);
    // `file`: where the bank's document came from (the store's key).
    void add_bank(Engine& engine, const SourceKey& file, const ObjectView& data, bool common);
    // _common/sbiallse.igb's banks (allse.sfp is the SNDF's bank 0), loaded
    // once at boot by the original (802F902C).
    void load_common_banks(Engine& engine);
    // 802F6F10: the effect of the stage's first beCriFxInfo (Cri +0x2C) if
    // it has that name (its _reverb: bank << 8 | preset), else effects off
    // (0x7F), sent as the SNDF commands 0xA470hh00 / 0xA400ll00 (803C1A94).
    void select_effect(Engine& engine, std::string_view name);
    // 803BF698: the AUX effects of a bank's effect preset (0x7F: off).
    void sndf_effect(Engine& engine, int bank, int preset);
    // 802F5F98: the entry stops (serial, name and fade cleared, ADXT_Stop).
    void stop(int channel);
    // The audio's decoder of a stream (presentation only): `stream.file`
    // opened and decoded up to `frames` source frames (a save state's and a
    // tick state's streams; none for an empty or unreadable file).
    void open_decoder(Engine& engine, Stream& stream, std::uint64_t frames);
    // The stream has no decoder any more; its file may go.
    void drop_decoder(Stream& stream);
    bool stores_moved_{};
    std::vector<std::unique_ptr<Ram>> rams_;
    std::map<std::string, SoundData, std::less<>> sounds_;
    std::vector<std::string> files_;
    static constexpr std::size_t kSeStreams = 4;  // 802F66C8: four mono ADXT handles
    std::array<Stream, 2 + kSeStreams> streams_; // BGM, ambience, SE streams
    CriStreams cri_;
    std::uint64_t serial_{};        // Cri +0x18: serial of the last sound started
    bool pause_next_{};             // Cri +0x3C: PLAYatPAUSE, the next sound starts paused
    // RAM +0x28 (803151B0): a sound effect PLAY of a name started less than
    // 49 999 998 ns (world time) ago is ignored; name -> end of that time.
    std::map<std::string, std::int64_t, std::less<>> se_recent_;
    std::vector<std::shared_ptr<SeBank>> banks_;
    bool common_loaded_{};
    std::array<SfpEntry, kSfpEntries> sfp_{};
    sndf::Driver driver_;              // the SNDF as the game sees it
    std::int64_t driver_frame_{-1};    // the last AX frame it ticked
    // beSeInfoData: per model name, action -> sound after [4] frames.
    struct SeCue {
        std::string action, sound;
        int delay{};
    };
    std::map<std::string, std::vector<SeCue>, std::less<>> se_sets_;
    std::set<std::string, std::less<>> donor_sets_;
    // The C library's rand() state (8009C1CC, r13 -0x7110: 1 at boot); the
    // SNDF's random detune is its only user (no script calls math.random).
    std::uint32_t random_ = 1;
    std::string current_bgm_;       // RAM +0x24 (set by a started BGM PLAY; BGMSTOP and a new stage's RAM clear it)
    int se_volume_{};               // Cri +0x38: SNDF master 1..127 (beSoundInfo [10] / SNDFVOLUME), 0 unset
    int base_volume_{};             // Cri +0x34: beSoundInfo [9] _baseVolume, 0.1 dB
    std::optional<Movie> movie_;
    Stream movie_stream_;
    std::uint32_t movie_serial_{};
    MovieStill movie_still_;
    // The beMovie RAM's name is set (+0x24: MOVIE PLAY of a name its
    // beMovieInfoData list has, once the movie layer answered and the movie
    // has its scene; cleared after the end script, 0x8031EDE4) and that
    // data's end script.
    bool movie_named_{};
    std::string movie_script_;
    // Codecs of movies that ended (state 2) and whose name beMovie cleared,
    // left in the movie manager by a newer MOVIE PLAY: each still waits a
    // retrace in every frame (802AE8B8) until a stop takes every movie
    // (802AF560, the teardown). (A movie playing unnamed that a newer PLAY
    // meets is kept the same way: its pictures and sound are not modelled.)
    // The retail scripts play one movie per stage.
    int ended_codecs_{};
    // Sofdec leaves PREP this many codec server passes after the one that
    // first had the stream's data, and its sound handler starts 56,539 bus
    // ticks (0.084 field) after that pass (Dolphin, both opening movies).
    static constexpr int kMoviePrep = 2;
    static constexpr std::int64_t kMovieStartNs = 1396025;
    // While Sofdec decodes, every frame starts 0.011 field after its retrace
    // (Dolphin d_skip1500u: the frame start after the retrace, 0.0047..0.0220
    // field over 300 frames of the opening, 0.0007 before the first data,
    // 0.0001 after the skip): the skip's NEXTSTAGE, posted for one nominal
    // frame later, arrives two updates after it. From the frame after the
    // codec took the last but one picture on the frames are on time again
    // (update_movie_player: the decoder works two pictures ahead).
    static constexpr std::int64_t kMovieDecodeLateNs = 183517;
    // The stage's beCriFxInfo in acceptance order (Cri +0x2C, 802F51C4):
    // name and _reverb (slot 6).
    std::vector<std::pair<std::string, int>> fx_infos_;
    bool fx_due_{};                        // the SOUND RAM's first update (80314C00 state 0) selects REVERB
    // The SNDF's effect state: AUX A / B effect types (+0x980 / +0x981,
    // 0xFF none), the bank and preset set up (+0x982 / +0x983), the bank of
    // the next preset command (+0x984).
    std::uint8_t fx_type_a_{0xff}, fx_type_b_{0xff}, fx_bank_{0xff}, fx_preset_{0xff}, fx_bank_select_{};
    axfx::ReverbStd reverb_a_;             // 80537748, AXRegisterAuxACallback 8023D07C
    bool aux_a_callback_{};
    axfx::AuxBus aux_a_;

    // ---- Audio: render() and its state (nothing here reaches the game) ----
    // The audio timeline (axmix::Output): output sample s plays the DSP at
    // render tick s * kSampleTicks + one field - the resampler's delay (the
    // chunk rendered after the game update at t holds the audio from t on);
    // the DSP's AX frame a starts at render tick ax_phase + a * kAxFrameTicks
    // and plays the game's AX frame a - audio_delta_. The mapping moves by
    // whole frames only when the audio runs more than half a field ahead of
    // or behind the game's clock (a host topping up its queue, a clock file's
    // jump, a restore); the mix itself never repeats or skips a frame.
    static constexpr std::int64_t kSampleTicks = axmix::Output::kSampleTicks;
    axmix::Output output_;
    std::int64_t audio_delta_{};
    std::int64_t last_update_ticks_{};  // the world clock (CPU ticks) of the last driver update
    bool updated_{};
    // One AX frame of the DSP (the command list of __AXNextFrame 8023D0D8):
    // the audio SNDF's callback of the frame before, the streams, the effect
    // voices with their AUX A sends, the AUX A return, the compressor, 16-bit
    // saturation (`part`: DW4_AUDIO_DUMP_STREAMS, the named channels' share).
    void mix_frame(std::int64_t frame, axmix::Output::Frame& out, axmix::Output::Part* part);
    std::vector<std::int16_t> stream_part_;
    axmix::Compressor compressor_;
    // The SNDF the audio hears (sndf::Mirror): a copy of the game's driver_
    // ticked once per AX frame of the audio timeline and given the game's
    // calls between the same ticks. An SFP voice sounds from the AX frame
    // after the callback that started it (the callback's PB changes reach the
    // DSP at the next frame, 802A8F7C -> 803C325C).
    void record(sndf::Mirror::Call call);
    sndf::Mirror mirror_;
    int listener_slot_ = -1; // presentation (set_listener_slot)
    // The output's verdict on a sound it meets (`what`: "stream slot N name"
    // or "sound effect name", `entry`: an sfp voice's sequence, -1 none):
    // DW4_TRACE_SOUND traces each sound it leaves out ("mix drops"),
    // keep_output_sounds notes each sound.
    void note_output(std::uint64_t serial, int owner, bool heard, const std::string& what, int entry);
    // The name of the sound with play id `serial` the game still holds ("" none).
    std::string held_name(std::uint64_t serial) const;
    bool keep_output_{};
    std::vector<OutputSound> output_sounds_;
    // What each stream channel and sfp voice noted last (play id * 2 + 1 if
    // played), so each sound is noted (and traced) once per verdict.
    std::array<std::uint64_t, 2 + kSeStreams> noted_streams_{};
    std::array<std::uint64_t, sndf::Driver::kVoices> noted_voices_{};
    float recorded_master_{-1.0f};
    int recorded_reserved_{-1};
    // MIXUpdateSettings for the streams: a stream's output volume reaches
    // the mix at the next AX frame and ramps across it (802A6B8C ->
    // MIXSetInput); a stream that starts plays at once at its level. A change
    // of the game's update reaches the first AX frame at or after the
    // update's command time (kCommandTicks).
    struct StreamMix {
        float from{}, to{};
        bool on{};
        std::uint64_t serial{}; // the sound the ramp belongs to
    };
    bool stream_on(std::size_t channel) const;
    std::array<StreamMix, 2 + kSeStreams> stream_mix_{};
    StreamMix movie_mix_{};
    // set_mix_gains: the groups' wanted gains and those the last AX frame
    // ended with (the ramp of the next frame runs from these to those).
    struct MixGains {
        float music = 1.0f, effects = 1.0f, movie = 1.0f;
        bool operator==(const MixGains&) const = default;
    };
    MixGains mix_wanted_{}, mix_applied_{};
};

// beTextureCtrl (80324B30 / 80324C54): binds named pack textures to the
// placeholder igTextureBindAttr of listed attribute sets.
class TextureCtrlManager final : public Manager {
public:
    TextureCtrlManager() : Manager("beTextureCtrl") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beTextureCtrlInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    void update(Engine& engine) override;
    void bind_all(Engine& engine);

private:
    std::vector<std::unique_ptr<Ram>> rams_;
    std::vector<ObjectView> pack_data_;   // beTextureCtrlData
    std::vector<ObjectView> ctrl_attrs_;  // beTextureCtrlAttr
    std::vector<std::unique_ptr<Attribute>> owned_;
    bool pending_{};
    // Round J's review (presentation): a tick state read over infos this
    // engine's journal added after the load end (pending_ was set, the donor
    // had bound them): bind at the next update, as the members did; the bind
    // changes Node::attributes only, which the tick state leaves out.
    bool rebind_after_state_{};
};

// beParticleCtrl2 (manager vtable 804DF2B0): particle effects answering as
// MODELCTRL rows. GENERATE (80312554) places an instance on a model with an
// offset, an X/Y/Z rotation in radians (Y above 2 pi: random) and optionally
// follows it; the update (80312268) starts the instance's ParticleTimer and
// switches it off once the world time minus the timer's _timeBias reaches the
// info's duration ([10]); the bias only moves when the traversal visits the
// timer.
class ParticleCtrlManager final : public Manager {
public:
    ParticleCtrlManager() : Manager("beParticleCtrl2") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beParticleCtrl2Info"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;

private:
    struct ParticleRam : Ram {
        bool running{};
        int state{};
        std::int64_t start{}; // the start's world time (only for an instance without a timer)
        Node* transform{};  // ram [11]
        Node* timer{};      // ram [12] ParticleTimer
        std::string owner;  // followed model (lock)
        int owner_index = -1;
        Vec3f offset{};
    };
    void stop(ParticleRam& ram);
    std::vector<std::unique_ptr<ParticleRam>> rams_;
};

// beWaterPlain (update 803178CC): rippling water. Players and enemies in the
// surface's height bands press the grid point under them down (803176F0),
// beWaterMove drops do so at their times, and a wave-equation step
// (8031716C) turns the heights into the surface mesh's vertex heights and
// normals.
class WaterPlainManager final : public Manager {
public:
    WaterPlainManager() : Manager("beWaterPlain") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beWaterPlainInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    void update(Engine& engine) override;

private:
    struct Drop {
        std::int64_t time{};
        float strength{};
        std::vector<Vec3f> points; // relative to the origin
    };
    struct Water {
        ObjectView vertices;             // [21] the surface's vertex array
        std::vector<float> weight;       // [22] per grid point (0: no water)
        std::vector<int> map;            // [23] grid point -> vertex
        int width{}, height{};           // [24]/[25]
        Vec3f origin{}, max{}, min{};    // [26]..[28]
        float cell = 4.0f;               // [31]
        float c_sum{}, c_cur{};          // [12]/[13]
        float range1_top{}, range1_bottom{}, range1_amount{}; // [15]..[17]
        float range2_top{}, range2_bottom{}, range2_amount{}; // [18]..[20]
        float limit_max{}, limit_min{}, boundary{};           // [33]..[35]
        std::array<std::vector<float>, 2> buffers;           // [32]
        int current{};
        std::int64_t period{}, move_start{};                  // [37] beWaterMove
        std::size_t move_index{};
        std::vector<Drop> drops;
        int state{};                     // [6] 0 first update, 1 active, 2 out of view
        std::int64_t last_update{};      // [36] world time of the last update
        GeometryData* geometry{};
        bool searched{};
    };
    bool inside(const Water& w, const Vec3f& p) const;
    void push(Water& w, const Vec3f& p, float strength);
    void step(Water& w);
    bool visible(Engine& engine, const Water& w) const;
    static bool visible_from(const FrameCamera& camera, const Water& w);
    void flatten(Water& w);
    void restart_move(Engine& engine, Water& w);
    void surface_update(Engine& engine, Water& w);
    std::vector<Water> waters_;
};

// LIGHTCTRL (beLightCtrl, command handler 803248AC): SETCOLOR name/V<ambient>/
// V<diffuse>/V<specular> recolours the lights of one of the info's light sets
// ([7]); the stage's ROOTATTR light states light the scene with them.
class LightCtrlManager final : public Manager {
public:
    LightCtrlManager() : Manager("beLightCtrl") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beLightCtrlInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;

private:
    std::vector<std::unique_ptr<Ram>> rams_;
    std::map<std::string, std::vector<ObjectView>, std::less<>> sets_; // light set name -> igLightAttr
};

// beShadow01 (manager vtable 804DF760): projected shadows. The stage's
// beShadow01Info with an igProjectiveShadowShader ([9], 80314690) sets the
// light; infos with [8] add casters (model switches or beCopyModelCtrl2
// shadow proxies) to the shader's caster list and infos with [7] add
// receivers as the shader's children (803144D0). The light stays 200 units
// above the players' centre (8031476C, 8031C1FC) and looks along its
// igLightAttr's direction with the shader's _upVector (801FE5E4).
class ShadowManager final : public Manager {
public:
    ShadowManager() : Manager("beShadow01") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beShadow01Info"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    void update(Engine& engine) override;
    // Fills the frame's light and caster draw items (casters traverse with
    // the given context's time and actor poses).
    void render(Engine& engine, const TraversalContext& context, ShadowFrame& frame);
    // The same caster and receiver traversals without draw items
    // (Engine::traverse_scene).
    void traverse(const TraversalContext& context);

private:
    std::vector<Node*> casters_, receivers_;
    bool shader_{};
    float factor_ = 0.3f;               // [13] _shadowFactor
    int width_ = 128, height_ = 128;    // [14]/[15] _shadowTexW/_shadowTexH
    // [48]..[51] _top/_bottom/_right/_left: the light box
    float top_ = 100.0f, bottom_ = -100.0f, right_ = 100.0f, left_ = -100.0f;
    float near_ = 0.1f, far_ = 1000.0f; // [27]/[28]
    Vec3f up_{1, 0, 0};                 // [29] _upVector
    Vec3f direction_{0, -1, 0};         // the light's direction
    std::optional<Vec3f> light_;
    // Per-slot cameras: every member's own light (8031C1FC with its player
    // alone: the position + 200 up), for the union pass and the picture.
    std::array<std::optional<Vec3f>, 4> player_lights_{};
    std::uint8_t player_cameras_{};
    // With `light`: light_, or for a picture with per-slot cameras its camera's.
    bool active(const std::optional<Vec3f>& light) const { return shader_ && light.has_value() && !casters_.empty() && !receivers_.empty(); }
    Mat4 light_view(const Vec3f& light) const;
    Mat4 light_projection() const;
    void traverse(const TraversalContext& context, const Vec3f& light, std::vector<DrawItem>* casters, std::vector<DrawItem>* receivers);
};

// bePoint01 (80312A70): PLAYERPOINT generation groups and point matrices.
class PlayerPointManager final : public Manager {
public:
    PlayerPointManager() : Manager("bePoint01") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "bePoint01Info"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    std::optional<Mat4> point_matrix(int group, int player) const;
    std::int32_t point_no() const { return point_no_; }
    void set_point_no(std::int32_t value) {
        DW4_OBJECT_ENTRY(write);
        point_no_ = value;
    }

private:
    std::vector<std::unique_ptr<Ram>> rams_;
    std::vector<ObjectView> infos_;
    std::int32_t point_no_{}; // manager-wide _pointNo, survives stage loads
    std::string stage_;       // the stage of infos_ (the lobby fast travel's points, 0.3.2); follows from the load
};

// beHitLandModel / beHitLandDeliv: the collision geometry with its original
// HITLANDMODEL queries and the models' HITLANDDELIVER responses.
class HitLandManager final : public Manager {
public:
    HitLandManager() : Manager("beHitLandModel") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override {
        return info.type() == "beHitLandModelInfo" || info.type() == "beHitLandDelivInfo";
    }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;
    CollisionWorld& world() { return world_; }
    // The wall kinds a model's HITLANDDELIVER cylinder collides with (test bot).
    std::uint32_t delivery_flags(std::string_view name, int index) const {
        for (const auto& ram : deliveries_)
            if (ram->info_name == name && ram->index == index) return ram->flags;
        return 7;
    }
    // The collision group of a named HITLANDMODEL child, switched without a
    // script command (test bot: routes leave out the players' limit circle).
    std::optional<bool> child_hit(std::string_view name) const {
        for (const auto& child : children_)
            if (child->info_name == name) return world_.group_enabled(child->group);
        return std::nullopt;
    }
    void set_child_hit(std::string_view name, bool on) {
        DW4_OBJECT_ENTRY(write);
        for (const auto& child : children_)
            if (child->info_name == name) world_.set_group_enabled(child->group, on);
    }
    // The half-width of that cylinder (test bot).
    float delivery_width(std::string_view name, int index) const {
        for (const auto& ram : deliveries_)
            if (ram->info_name == name && ram->index == index) return ram->width;
        return 2.5f;
    }
    // The whole cylinder: half-width, the step it climbs and the drop it
    // walks down without falling (CHECKLAND's window), its wall kinds (the
    // randomizer's static check).
    struct DeliveryShape {
        float width{}, up{}, down{};
        std::uint32_t flags{};
    };
    std::optional<DeliveryShape> delivery_shape(std::string_view name, int index) const {
        for (const auto& ram : deliveries_)
            if (ram->info_name == name && ram->index == index) return DeliveryShape{ram->width, ram->up, ram->down, ram->flags};
        return std::nullopt;
    }

private:
    struct HitRam : Ram {
        std::uint32_t group{};
    };
    // HITLANDDELIVER (beHitLandDelivInfoRam, callback 802FDA0C): one model
    // instance's collision cylinder on its ONE node.
    struct DelivRam : Ram {
        Node* node{};                    // [11] (+2C)
        std::uint32_t flags{};           // [12] query flags (+30)
        float width{}, up{}, down{};     // [13] half-width, [14]/[15] ranges (+34..+3C)
        Vec3f position, previous, land;  // [16] (1,0,0) after a wall hit, [17], [18] (+40/+4C/+58)
        bool land_valid{};               // +64
    };
    bool deliver(Engine& engine, DelivRam& ram, std::string_view command, Packet& packet);
    bool query(Engine& engine, std::string_view command, Packet& packet);
    std::vector<std::unique_ptr<DelivRam>> deliveries_;
    // A kind 0x400 child: its dynamic collision, the model node it follows and
    // its bit in the check switch's mask.
    struct Follower {
        std::uint32_t id{};
        ObjectView source;   // beCopyTransform [12], a model instance's node
        ObjectView check;    // the info's _checkSwitch [8]
        std::uint32_t bit{}; // the child's index in it
        std::string info;    // owning HITLANDMODEL info
        bool resolved{};
    };
    std::vector<Follower> followers_;
    std::vector<std::unique_ptr<Ram>> rams_;
    std::vector<std::unique_ptr<HitRam>> children_;
    CollisionWorld world_;
};

// beChangePosTransform (802F4494, change_pos.cpp): a transform at the
// players' centre that holds while a player is 40 or more away; the HitLand
// limit circle under it keeps the players together.
class ChangePosManager final : public Manager {
public:
    ChangePosManager() : Manager("beChangePosTransform") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beChangePosTransformInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override { (void)engine; rams_.clear(); }
    void update(Engine& engine) override;

private:
    struct ChangeRam : Ram {
        Node* transform{};
        int state{};
        Vec3f last;
    };
    std::vector<std::unique_ptr<ChangeRam>> rams_;
};

// Global font images from bectext.igb (beFontImage + igCharMetricsList).
struct Glyph {
    float advance{}, x_offset{}, y_offset{}, width{}, height{};
    float u0{}, v0{}, u1{}, v1{};
};
struct FontImage {
    std::string name;
    float line_height{};
    std::unique_ptr<Attribute> binding;
    std::map<std::uint32_t, Glyph> glyphs;
};

// The glyph quads of one text line node: 80116960 fills them on one pen,
// 802FBF98 breaks the lines and measures them, 802FC2D0 aligns them
// (align 1 RIGHT, 2 CENTER) inside max_width.
// Port additions for translations (presentation only, docs/L10N.md):
// x_scale squeezes each line horizontally before the alignment (1 leaves
// the original arithmetic untouched); line_widths, when given, receives the
// width 802FBF98 measures for every line (the l10n lint's measure).
GeometryData layout_text(const FontImage& font, std::u16string_view text, int align, float max_width, float x_scale = 1.0f,
                         std::vector<float>* line_widths = nullptr);

// The beFontImage fonts of bectext.igb (NORMAL, MINIMUM) with their glyph
// metrics and atlas binding (TextCtlManager::load_fonts; the l10n tools).
// The document must outlive the fonts (their bindings view it).
std::map<std::string, std::unique_ptr<FontImage>> read_font_images(const IgbDocument& document);

// Glyphs a translation needs that the US font lacks (docs/L10N.md 2):
// „ “ ‘ are composed from ” and ’ into free cells of the same atlas (a text
// line binds one texture), ‚ – — are aliases of ',' '-' and 'ー'. English
// text uses none of these code points, so adding them changes nothing it
// shows. The cells are placed in normalized atlas coordinates, so a texture
// pack's larger font00 (same layout) gets them at its own resolution.
struct ComposedGlyph {
    char16_t code;        // the new code point
    char16_t source;      // the cell it is made from
    enum class Op : std::uint8_t { alias, shift_down, rotate_up } op;
    int rows;             // shift_down: rows moved down; rotate_up: rows moved back up (in 512ths of the atlas)
    float u, v;           // the new cell's corner (normalized; unused for aliases)
};
const std::vector<ComposedGlyph, HostAlloc<ComposedGlyph>>& composed_glyphs(); // (a process-wide table)
void add_composed_glyphs(FontImage& font);
// The font a translation is laid out with (presentation only): the game
// font's metrics plus the composed glyphs, and Ä Ö Ü ä ö ü ß raised by one
// texel (their cells stand one texel lower than the base letters'). No
// binding: a line keeps the original font's atlas. English text lays out
// the same with it as with the original (none of its code points change).
std::unique_ptr<FontImage> make_display_font(const FontImage& font);
// Draws the composed cells into a decoded RGBA atlas of any size (rows run
// with v, the atlas's own bottom-up order), from the font's source cells.
void paint_composed_glyphs(std::vector<std::uint8_t>& rgba, int width, int height, const FontImage& font);
// One line of text drawn with the font's atlas cells into an RGBA picture
// (bottom-up rows like every decoded texture): white glyphs, a black
// outline and a dark shadow (the travel dialog's look, stcngmoji), centred
// on center_x and on the row band [row0, row1]. The atlas is the original
// decoded font00 (atlas_width x atlas_height).
void render_text_rgba(std::vector<std::uint8_t>& rgba, int width, int height, const std::vector<std::uint8_t>& atlas, int atlas_width,
                      int atlas_height, const FontImage& font, std::u16string_view text, int center_x, int row0, int row1);

// TEXTCTL (beFontInfo, commands 802FA900): text lines built from pack unicode
// strings. Every beFontInfoData entry is one line: layer name [2], line node
// [4] (named fontNNN), category [5] in the FONT layer switch, line index [6]
// in that category's first child switch, max width [7], line height [8],
// alignment [9] and style [10]. Commands address lines by layer and name.
class TextCtlManager final : public Manager {
public:
    TextCtlManager() : Manager("beFont") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beFontInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    // The node of a text line (layer, line name such as "ITNAMEFONT",
    // "font01"), null without (the picture filter of seamless co-op).
    const Node* line_node(std::string_view layer, std::string_view name) const;
    // A loaded font ("NORMAL", "MINIMUM"), null before bectext.igb is read:
    // the host's controller prompts read its glyph cells (presentation only).
    const FontImage* font(std::string_view name) const;
    // The document of the fonts (bectext.igb), null before it is read: the
    // host's texture pack streaming scans it with the stage's documents
    // (presentation only).
    // (By reference: a copy counts in the engine's memory, a host write in an arena session.)
    const std::shared_ptr<const IgbDocument>& font_document() const { return font_document_; }
    // The text line whose node holds a laid-out geometry (its layer, line
    // name and alignment, 0 left, 1 right, 2 center), nullopt for none: the
    // host's controller prompts pick a player's pictures by it and keep the
    // line's alignment when a word becomes a picture (presentation only).
    // `text`: what the line was set with, the disc's English source before a
    // translation (null: never set); max_width: its field, 0 for none. The
    // pictures before the stat names read both (src/game/stat_icons.hpp).
    struct LineView {
        std::string_view layer, name;
        int align = 0;
        const std::u16string* text = nullptr;
        float max_width = 0;
        // The skill put in the place of a wrong one in a weapon's description
        // (text_fixes.hpp), -1: the line shows its text's own.
        int fixed_skill = -1;
    };
    std::optional<LineView> line_of(const GeometryData* geometry) const;
    // Round J: a journal entry's line copies made again (Engine::rerun).
    void replay_copies(Engine& engine, int slot, int ram, std::string_view layer, std::string_view name);
    // Translations (docs/L10N.md): every line that shows a text is laid out
    // again from its English source in the engine's display language
    // (Engine::set_display_text, between two steps): originals, seamless
    // copies and hidden lines. Presentation only.
    void relayout_all(Engine& engine);
    // Only the rendered glyphs of the original Options windows use the
    // host's values. Their stored text, snapshots and inputs stay shared.
    void set_option_values(Engine& engine, std::vector<std::string> values);

private:
    std::vector<std::string> option_values_;
    struct Line {
        const IgbDocument* document{};
        std::uint32_t info{};
        std::string layer, name;
        int category{}, index{};
        Node* node{};
        float max_width{};
        float spacing{};
        int align{};              // beFontInfoData [9], enum 804D2048: 0 left, 1 right, 2 center
        std::string style;
        std::vector<ObjectView>* strings{};
        // Seamless co-op (docs/SEAMLESS.md 5.3): a member's own copy of the
        // line (its window's text) for that slot; -1 the original. Commands
        // inside a member's scope reach its copies, all others the originals.
        int slot = -1;
        // The text it was set with (round J: a joiner's picture lays it out
        // again; nothing in the simulation reads it).
        std::optional<std::u16string> text;
        // Presentation only, never in the tick state (docs/L10N.md): the
        // pack string index a TEXTSET took the text from (-1 none: a
        // database or C++ text), for the translation's id override, and the
        // geometry the line's text was laid out into (a relayout leaves a
        // line alone that INITIALIZE emptied since).
        int pack_index = -1;
        const GeometryData* laid_out = nullptr;
        // The alignment the text was laid out with (an ALIGN after the
        // TEXTSET shows with the next TEXTSET; a relayout keeps it so).
        int laid_align = 0;
        // What it was laid out with names this weapon skill, not the disc
        // text's (text_fixes.hpp), -1: no change.
        int fixed_skill = -1;
    };
    // The member's own copies of the lines a command in its scope addresses
    // (made on first use, the same on every machine).
    void make_copies(Engine& engine, int slot, const Ram& ram, std::string_view layer, std::string_view name);
    void load_fonts(Engine& engine);
    void set_text(Engine& engine, Line& line, const std::u16string& value, int pack_index = -1);
    // Lays out the line's text (its display form); `keep` replaces the
    // geometry in geometry_ instead of adding one (a relayout).
    void layout_line(Engine& engine, Line& line, bool keep);
    // The display form of a line's English text (the text itself without a
    // display catalog): the translation, or the English text when there is
    // none or the font lacks one of its glyphs.
    std::u16string display_text(Engine& engine, const Line& line, const std::u16string& english, const FontImage& font, float& squeeze);
    // Puts a wrong text of the disc right as it is shown (text_fixes.hpp):
    // `shown` is the English text or its translation; false: nothing to do.
    bool fix_shown(Engine& engine, Line& line, const std::u16string& english, const FontImage& font, std::u16string& shown);
    std::u16string pack_string(const Line& line, std::size_t index) const;
    void switch_line(Engine& engine, const Line& line, bool on);
    void refresh_categories(Engine& engine);
    Node* root_switch(Engine& engine);
    std::vector<std::unique_ptr<Ram>> rams_;
    std::vector<Line> lines_;
    std::map<std::pair<const IgbDocument*, std::uint32_t>, std::vector<ObjectView>> strings_;
    std::map<std::string, std::unique_ptr<FontImage>> fonts_;
    // The same fonts for translations (make_display_font; presentation only).
    std::map<std::string, std::unique_ptr<FontImage>> display_fonts_;
    WeaponSkillTexts weapon_skill_texts_; // (fix_shown; presentation only)
    std::shared_ptr<const IgbDocument> font_document_;
    std::vector<std::shared_ptr<GeometryData>> geometry_;
};

// SELECTCTRL (beSelectCtrl, 80313CD4 / 803132C0): cursor menus and prompts.
class SelectCtrlManager final : public Manager {
public:
    SelectCtrlManager() : Manager("beSelectCtrl") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beSelectCtrlInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;
    // The running cursor menus (read only, for test drivers): the cursor
    // moves and A/B are read only while `taking_input` (state 1, sub 0).
    struct OpenSelect {
        std::string name;
        int index{}, cursor{}, items{};
        bool vertical{}, cancel{}, taking_input{};
        int trigger = -1; // the trigger slot of the run that opened it (Engine::pad_reader_slot)
        std::vector<std::uint8_t> enabled; // per line (empty: every line)
    };
    std::vector<OpenSelect> open_selects() const;
    // funcStageChange places the cursor 16 units lower for a destination
    // text (SQ_STOPEN). Only the plain SQ_OPEN has no offset.
    bool plain_exit_cursor(int index) const {
        for (const auto& ram : rams_)
            if (ram->running && ram->index == index && ram->info_name == "i_zzstchgwn")
                return ram->position.x == 0 && ram->position.y == 0 && ram->position.z == 0;
        return false;
    }
    // Seamless co-op (docs/SEAMLESS.md 5.3): a cursor of that name and RAM
    // index exists; a member's own fresh copy of it, registered as `copy`.
    bool has(std::string_view name, int index) const;
    void add_copy(Engine& engine, std::string_view name, int index, const std::string& copy);

private:
    struct SelectRam : Ram {
        bool running{};
        int trigger = -1; // the trigger slot of the run that opened it (online pad redirect)
        int state{}, sub{}, counter{}, busy{};
        int traced_state = -1, traced_sub = -1; // DW4_TRACE_SELECT
        int cursor{}, items = 1;
        bool vertical = true, cancel = true;
        Vec3f position{};
        std::vector<std::uint8_t> enabled;
        std::string sequence;
    };
    std::vector<std::unique_ptr<SelectRam>> rams_;
};

// COMMDLCTRL helper (8035BE8C..8035C73C): opens, re-sequences and closes menu
// models and tracks two wait lists. A sequence wait ends once the model left
// the requested sequence; a close wait ends once the model is removed.
class CommonModelControl {
public:
    void open(Engine& engine, int index, const std::string& name, const std::string& seq, bool track);  // 8035BE8C
    void open_at(Engine& engine, int index, const std::string& name, const std::string& seq, const Vec3f& position,
                 bool track);                                                                            // 8035C0D8
    bool in_sequence(Engine& engine, int index, const std::string& name, const std::string& seq);        // 8035C490
    void set(Engine& engine, int index, const std::string& name, const std::string& seq, bool track);   // 8035C2DC
    void close(Engine& engine, int index, const std::string& name, const std::string& seq, bool track); // 8035C51C
    bool is_live(Engine& engine, int index, const std::string& name);                                   // 8035C6D0
    bool sequences_done() const { return sequence_waits_.empty(); }                                     // 8035C504
    bool closes_done() const { return close_waits_.empty(); }                                           // 8035C724
    void update(Engine& engine);                                                                         // 8035C73C
    void reset() { sequence_waits_.clear(); close_waits_.clear(); }

private:
    struct Wait {
        int index{};
        std::string name, seq;
    };
    std::vector<Wait> sequence_waits_, close_waits_;
};

// TITLE2 (beNDMWTitle2, update 80369284, commands 8036B1C0): press start,
// Game Start / Option menu, attract timeout and hand-off to LOADCTRL2.
class Title2Manager final : public Manager {
public:
    Title2Manager() : Manager("beNDMWTitle2") {}
    bool accepts(const ObjectView& info) const override { return info.type() == "beNDMWTitle2Info"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override { (void)engine; rams_.clear(); }
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;
    int state() const { return rams_.empty() ? -1 : rams_.front()->state; }
    // The Game Start / Option menu waits for input (state 2, the cursor's
    // step), and its cursor (2: the PC's Online entry, Engine::title_online_entry).
    bool menu_waiting() const {
        return !rams_.empty() && rams_.front()->state == 2 && rams_.front()->sub == 1 && rams_.front()->step == 1;
    }
    bool menu_open() const { return !rams_.empty() && rams_.front()->state == 2; }
    int cursor() const { return rams_.empty() ? 0 : rams_.front()->cursor; }
    // (Read only, for the online Play's title driver: "press start" waits in
    // state 1 sub 2 step 1 detail 0.)
    int sub() const { return rams_.empty() ? 0 : rams_.front()->sub; }
    int step() const { return rams_.empty() ? 0 : rams_.front()->step; }
    int detail() const { return rams_.empty() ? 0 : rams_.front()->detail; }

private:
    struct Option {
        int kind{};                  // +20: 0 = window B (camera/light only)
        int row{};                   // +24
        bool confirmed{};            // +28
        int camera_mode{}, light_mode = 1; // +32 / +36 committed values
        bool keep{};                 // +40
        int edit_camera{}, edit_light{}, edit_language{}; // +44 / +48 / +52
    };
    struct TitleRam : Ram {
        bool created{};              // data list at RAM +28
        bool run{};                  // RAM +18, set by RUN
        int cursor{}, choice{};      // CTRL +18 / +1C
        int state{}, sub{}, step{}, detail{}; // CTRL +20..+2C
        CommonModelControl models;
        Option option;
    };
    void update_ram(Engine& engine, TitleRam& ram);
    void update_option(Engine& engine, TitleRam& ram, bool up, bool down, bool left, bool right, std::uint32_t trigger);
    std::vector<std::unique_ptr<TitleRam>> rams_;
};

// MESWIN helper (80362B44 / 80363064..803631A8): the panel message window.
// Messages are TEXTORDER ids; prompts drive j_chrselmesswin's sequences.
class MessageWindow {
public:
    void open();                          // 80363064
    void close();                         // 8036308C
    void show(int id);                    // 803630C0
    void question(int id, int cursor);    // 803630D0: two-choice prompt
    void next(int id);                    // 803630F4: wait for A
    void clear();                         // 8036317C
    void cancel(Engine& engine, int player); // 80363114: drop the prompt
    void interrupt(int id);               // 8036318C: show id over the prompt
    void resume();                        // 803631A8: back to the parked message
    bool busy() const { return prompt_; } // 8036316C
    int answer() const { return cursor_; }
    // (Read only, for the online Play's title driver: the prompt's form, 0
    // question / 1 next, and its step; 1 waits for input.)
    int prompt_mode() const { return mode_; }
    int prompt_step() const { return step_; }
    void update(Engine& engine, int player);

private:
    bool open_{}, closing_{}, answered_{}, prompt_{}, pending_{}, clear_request_{};
    bool interrupted_{}, shown_{};
    int mode_{}, step_{}, cursor_{}, id_{}, interrupt_id_{}, interrupt_count_{};
    std::string sequence_;
};

// DATABASE (beDBManagerInfo): named beDataBase tables with typed columns;
// string columns are names [12] with row-major values [13].
class DatabaseManager final : public Manager {
public:
    DatabaseManager() : Manager("beDBManager") {}
    bool accepts(const ObjectView& info) const override { return info.type() == "beDBManagerInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override { (void)engine; rams_.clear(); tables_.clear(); }
    std::string text(std::string_view table, int row, std::string_view column) const;
    // 8031F3CC / 8031F608: integer cell of a char, short, int or bool column.
    std::optional<std::int32_t> number(std::string_view table, int row, std::string_view column) const;
    // The table exists and has that char, short, int or bool column (8031F54C finds it).
    bool has_column(std::string_view table, std::string_view column) const;
    // A string column's cells, by row, in one pass over the table (text()
    // makes that pass for every cell). The views live as long as the table.
    std::vector<std::string_view> texts(std::string_view table, std::string_view column) const {
        std::vector<std::string_view> out;
        const auto found = tables_.find(table);
        if (found == tables_.end()) return out;
        const auto names = found->second.list(12), values = found->second.list(13);
        for (std::size_t c = 0; c < names.size(); ++c) {
            if (!names[c] || names[c].str(2) != column) continue;
            for (std::size_t at = c; at < values.size(); at += names.size()) out.push_back(values[at] ? values[at].str(2) : std::string_view{});
            break;
        }
        return out;
    }
    // First row whose string column equals value, or -1.
    int find_row(std::string_view table, std::string_view column, std::string_view value) const;
    // 8031F760: the row count, from the string cells per string column.
    int rows(std::string_view table) const;

private:
    std::vector<std::unique_ptr<Ram>> rams_;
    std::map<std::string, ObjectView, std::less<>> tables_;
};

// NUMBERCTRL (beNumberCtrl): HUD digits drawn by texture columns.
class NumberCtrlManager final : public Manager {
public:
    NumberCtrlManager() : Manager("beNumberCtrl") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beNumberCtrlInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override { (void)engine; rams_.clear(); }
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;
    // The digit geometry's node of a RAM (name such as "lvnm", index the
    // player slot), null without: the host finds the HUD level's draw item by
    // it (the Next LV line, presentation only; read only).
    const Node* geometry_node(std::string_view name, int index) const;

private:
    struct NumberRam : Ram {
        Node* geometry{};
        float step{};
        int maximum = 9999;
        bool blank_leading{};
        std::vector<std::vector<std::pair<int, int>>> places;
        int shown{}, target{}, rate{};
        bool drawn{};
    };
    void draw(Engine& engine, NumberRam& ram, int value);
    std::vector<std::unique_ptr<NumberRam>> rams_;
};

// METERCTRL (beMeterCtrl): HUD meters whose clips play at the meter's time.
class MeterCtrlManager final : public Manager {
public:
    MeterCtrlManager() : Manager("beMeterCtrl") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beMeterCtrlInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override { (void)engine; rams_.clear(); }
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;

private:
    struct MeterRam : Ram {
        Node* node{};
        float maximum = 100, target{}, shown{};
        std::int64_t low_time{}, high_time{};
        bool continuous = true, dirty = true;
        bool integer{}; // OneData [14] (+0x3E): the shown value is truncated every step
        std::string model_name;
        int model_index{};
    };
    std::vector<std::unique_ptr<MeterRam>> rams_;
};

// GENERATER (beGenerater, update 802FCF68, commands 802FD5C4, spawn 802FC9FC):
// one RAM per beGeneraterData. START creates the work (enemy name and max HP
// from DATABASE enemy[_geneEnemyId]); the start mode (direct / timer / range)
// releases the first wave, the fill mode (wipeout / always / timer) spawns the
// rest; when every enemy of the last wave is gone the generator runs _callLua.
class GeneraterManager final : public Manager {
public:
    GeneraterManager() : Manager("beGenerater") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beGeneraterInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override {
        (void)engine;
        rams_.clear();
        shuffle_ready_ = shuffle_lists_ = false;
        pool_.clear();
        own_families_.clear();
        sweep_index_ = 0;
        sweep_wait_ = sweep_count_ = sweep_failures_ = 0;
        sweep_reported_ = false;
    }
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;

    // Randomizer (enemy shuffle): the families the stage's shuffled waves
    // draw from, and the data names of the generators that are shuffled
    // (made at the first wave of the stage; spoiler log, tests).
    const std::vector<std::string>& shuffle_pool() const { return pool_; }
    std::vector<std::string> shuffled_generators() const {
        std::vector<std::string> out;
        for (const auto& ram : rams_)
            if (ram->shuffled && ram->data) out.emplace_back(ram->data.str(2));
        return out;
    }
    // Randomizer: the members other families stand in for in the waves of
    // `family` (model name, RAM), out now. A script's command to every RAM
    // of a family reaches them as well (Messenger::dispatch).
    std::vector<std::pair<std::string, int>> stand_ins(std::string_view family) const {
        std::vector<std::pair<std::string, int>> out;
        for (const auto& ram : rams_)
            if (ram->shuffled && ram->enemy_name == family)
                for (std::size_t i = 0; i < ram->enemies.size() && i < ram->enemy_models.size(); ++i)
                    if (ram->enemy_models[i] != family) out.emplace_back(ram->enemy_models[i], ram->enemies[i]);
        return out;
    }
    // Randomizer: a drop's record after the seeded permutation of its table.
    static int randomized_record(Engine& engine, const std::string& table, int record);
    // Each generator's data name and whether its waves were ever cleared (test bot).
    std::vector<std::pair<std::string, bool>> cleared() const {
        std::vector<std::pair<std::string, bool>> out;
        for (const auto& ram : rams_) out.emplace_back(ram->data ? std::string(ram->data.str(2)) : std::string(), ram->done);
        return out;
    }
    // Each generator's state and how often its waves were cleared (a
    // restarted generator clears again; test bot). `stopped`: a running wave
    // held by STOP/STOPREVERS (work +9), which update (802FD174..802FD194) neither
    // fills nor finishes; `filled`: all of it spawned (state 3); `alive`:
    // its enemies still generated.
    struct Status {
        std::string name;
        bool started{}, done{};
        int clears{};
        bool stopped{}, filled{};
        int alive{};
    };
    std::vector<Status> status() const {
        std::vector<Status> out;
        for (const auto& ram : rams_)
            if (ram->data)
                out.push_back({std::string(ram->data.str(2)), ram->started, ram->done, ram->clears, ram->work && ram->system_freeze,
                               ram->work && ram->state == 3, int(ram->enemies.size())});
        return out;
    }
    // The enemies each started, unfinished generator has out (model name,
    // RAM numbers, work +14), by generator name (test bot).
    struct Wave {
        std::string name, enemy;
        std::vector<int> members;
        std::vector<std::string> models; // each member's model (the randomizer mixes them)
    };
    std::vector<Wave> waves() const {
        std::vector<Wave> out;
        for (const auto& ram : rams_)
            if (ram->data && ram->started && !ram->done && ram->work)
                out.push_back({std::string(ram->data.str(2)), ram->enemy_name, ram->enemies, ram->enemy_models});
        return out;
    }
    // The enemy rows all the stage's generators name, running or not, each
    // once and in ascending order (/spawn's strength, online_spawn.cpp).
    std::vector<int> enemy_rows() const {
        std::set<int> rows;
        for (const auto& ram : rams_)
            if (ram->data) rows.insert(ram->data.i32(7));
        return {rows.begin(), rows.end()};
    }
    // Whether a generator still has that model on its list. It only asks
    // whether the model is generated (refresh), so a monster somebody else
    // makes there before it looked would count as its own.
    bool lists_enemy(std::string_view model, int index) const {
        for (const auto& ram : rams_)
            for (std::size_t i = 0; i < ram->enemies.size(); ++i)
                if (ram->enemies[i] == index && (i < ram->enemy_models.size() ? ram->enemy_models[i] : ram->enemy_name) == model) return true;
        return false;
    }
    // Started "radar" generators still waiting for a player within reach of
    // their base (test bot).
    struct Radar {
        std::string name;
        Vec3f base;
        float range_sq{};
    };
    std::vector<Radar> radar_waiting() const {
        std::vector<Radar> out;
        for (const auto& ram : rams_)
            if (ram->data && ram->started && !ram->done && ram->state == 0 && ram->data.str(9).starts_with('r'))
                out.push_back({std::string(ram->data.str(2)), ram->data.vec3(3).value_or(Vec3f{}), ram->data.f32(10)});
        return out;
    }

private:
    struct GeneRam : Ram {
        ObjectView data;           // beGeneraterData
        bool started{};            // RAM +14
        bool done{};               // RAM +18: finished, START is ignored
        int state{};               // RAM +1C
        bool work{};               // RAM +2C allocated
        bool freeze{}, system_freeze{}; // work +8 / +9
        int player_count = 1;      // work +C
        int remaining{};           // work +10 (_nokoriKazu)
        std::vector<int> enemies;  // work +14 (_enemyRamList): generated RAM numbers
        int point{};               // work +18 (_genePoint)
        std::string enemy_name;    // work +1C
        int enemy_record{};        // work +20
        int enemy_max_hp{};        // work +24
        // The RAM's named timers (data list +0x28): "BOOT_TIMER" of a timed
        // start, "GENE_TIMER" between timed fills (8031DE44 start, 8031E238
        // check, 8031E8BC remove). No command drops them.
        std::optional<NodeTimer> boot_timer, gene_timer;
        int clears{};              // waves cleared so far (test bot)
        // The model each of `enemies` was generated as (the data's enemy
        // unless the randomizer swapped it).
        std::vector<std::string> enemy_models;
        // Randomizer (enemy shuffle): this generator's enemies come from the
        // stage's pool; one family per wave: this wave's; the draws so far;
        // per member the spawn height and the updates it spent in the air
        // (the watchdog removes one that fell or never lands).
        bool shuffled{};
        std::string wave_model;
        std::uint32_t draws{};
        struct Watch {
            float spawn_y{};
            int airborne{};
        };
        std::vector<Watch> watch;
        std::uint8_t struck{}; // presentation: the members that struck this wave's enemies (far sounds, SEAMLESS.md 5.3)
    };
    int spawn(Engine& engine, GeneRam& ram, int count);
    void refresh(Engine& engine, GeneRam& ram, bool last_pass = false);
    void drop(Engine& engine, GeneRam& ram, const Vec3f& position, bool last);
public:
    // Where the drop of an enemy that falls at `position` lies. The original
    // leaves it there whatever stands round it (802FCC44 passes the model's
    // translation to GENERATE unchecked), also in the niches round the pots of
    // zone 2's dungeons, whose barrier lets the enemies in and no player. The
    // port takes a drop out of such a niche, to the side of the nearest living
    // player. Every other one stays where the enemy fell.
    static Vec3f drop_place(Engine& engine, const Vec3f& position);
private:
    // The extra weapons of a boss (OnlineRules::bonus.boss above 0, online
    // only): called by refresh() right after every drop(), before the fallen
    // member is forgotten. `last`: the whole wave has spawned and this is its
    // last member, also of a generator that STOP or ONFREEZE holds (drop()'s
    // `last` is false there, as in the original). Pays when find_boss_reward
    // has a row for the stage, ram.enemy_name and the difficulty, its trigger
    // is met (`last`; for a first chest no other one of a running wave of the
    // family is gone) and the visit has not paid yet: no generator of this
    // family in the stage has cleared a wave (GeneRam::clears, part of the
    // tick state; no new state). A held wave that pays counts as cleared.
    //
    // One weapon for each joined player, in slot order, tied to nobody. For
    // each: FIND_SPACE "g_000weapon" (none free: one log line "boss weapon:
    // no free item", stop, no draw), one draw % kWeaponLines for the line,
    // GENERATE {boss_weapon_record(line, grade), 3} (its own three draws),
    // add_boss_bonus, the log line "boss weapon #<record> +<value> Mods
    // <rank> (<family>)". The record is never swapped by the randomizer.
    // Without a payment nothing is drawn.
    void boss_reward(Engine& engine, GeneRam& ram, const Vec3f& position, bool last);
    void forget(GeneRam& ram, std::size_t member);
    void start_work(Engine& engine, GeneRam& ram, int live_players);
    void sweep(Engine& engine);
    void sweep_stand(Engine& engine, GeneRam& ram);
    void static_check(Engine& engine);
    std::size_t sweep_index_{};
    int sweep_wait_{}, sweep_wanted_{}, sweep_got_{}, sweep_watchdog_{}, sweep_count_{}, sweep_failures_{};
    bool sweep_reported_{};
    std::vector<std::string> sweep_models_;
    int watchdog_removals_{}; // swapped enemies the watchdog erased (sweep report)
    void prepare_shuffle(Engine& engine);
    bool shuffle_generator(Engine& engine, const GeneRam& ram) const;
    std::string draw_model(Engine& engine, GeneRam& ram);
    std::vector<std::unique_ptr<GeneRam>> rams_;
    // (The first wave's, tick state.)
    bool shuffle_ready_{};
    std::vector<std::string> pool_;
    // Not in the tick state, as the stage's data alone decides them: an engine
    // that applies a state from after the first wave, without having run that
    // wave itself, makes them at its next one (start_work).
    bool shuffle_lists_{};
    std::set<std::string, std::less<>> fixed_generators_, fixed_families_;
    std::set<std::string, std::less<>> own_families_; // with RAMs the stage loaded itself
};

// MATCTRL (beMatCtrl, update 803030A8, commands 80303B14): floor mats. Each
// beMatCtrlData [8] is a named igAABox; whenever the set of players standing on
// a mat changes, "<name>.lua" runs with that mat as the script context.
class MatCtrlManager final : public Manager {
public:
    MatCtrlManager() : Manager("beMatCtrl") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beMatCtrlInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;
    // MATisAllPlayer / MATgetPlayerNo / MATisRideOffPlayer for the running mat script.
    bool script_call(Engine& engine, const std::string& method, std::span<const Lua4Value> args, std::vector<Lua4Value>& out);
    // The centre of a mat by name ("z02" or its script name "matz02"; test bot).
    std::optional<Vec3f> mat_centre(std::string_view name) const;
    // Every mat's name and bounds (test bot).
    struct MatBox {
        std::string name;
        Vec3f min, max;
    };
    std::vector<MatBox> mat_boxes() const;
    // Seamless co-op (the funcStageChange port): the mat whose script runs
    // now, its player bits of this update and the live players that were
    // live in the previous update too (a player that appears on the mat has
    // not stepped on).
    struct RunningMat {
        std::string name;
        std::uint32_t current{}, previous{}, live{};
    };
    std::optional<RunningMat> running_mat() const;
    // The live players on a mat (by its name, as RunningMat::name) at the
    // last update.
    std::uint32_t players_on(std::string_view name) const;
    // A just-spawned player has not left an arrival mat.
    std::uint32_t settled_players() const { return live_ & settled_; }

private:
    struct Mat {
        std::string name;
        Vec3f min{}, max{};
        bool enabled = true;
        std::uint32_t current{}, previous{};
        std::optional<bool> exit; // its script calls funcStageChange (seamless co-op)
    };
    struct MatRam : Ram {
        bool running = true;  // RAM +20: PAUSE / RESTART
        bool initialized{};   // RAM +0x18 == 1 after the first running update (803030A8)
        Node* visuals{};      // info [7] switch
        std::vector<Mat> mats;
    };
    std::vector<std::unique_ptr<MatRam>> rams_;
    Mat* context_{};
    std::optional<bool> pending_run_; // MATsetRun for the running mat (80302DA8)
    // Manager +0x20..+0x23: the players that answered this update's PLAYER
    // GETMATRIX (generated, i.e. alive; 0x80303668..0x803036C4), cleared by
    // a RAM's first update (0x80303530). MATisAllPlayer and MATgetPlayerNo
    // only count these.
    std::uint32_t live_{};
    // live_ at the start of this update (running_mat; derived from live_,
    // which the tick state holds, so not saved itself).
    std::uint32_t settled_{};
};

// SAVEUTILITY (beSaveUtil, commands 80323D20, update 80323538): the memory
// card front end. GENERATE starts it (beSvStartApi: ready in the second
// update), REMOVE ends it (beSvEndApi: not ready from the third update).
// One request runs at a time (manager +32) as a beSv*Api object stepped
// once per update (CardRequest, card_timing.hpp: mount, file work and the
// card's access times); its finish fills the deliver record (beSvDeliver)
// with the beSv*Api codes: 2 done, 3 error, 4 no file, 5 I/O error, 7
// broken or unformatted card, 8 both data copies broken, 9 not enough
// space, 10 no free file entry, 11 wrong device, 12 no card. While ready,
// beSvConnectCheck probes both slots every update (deliver slot states).
// The cards keep their files where Engine::card_store says (GCI folders
// <card root>/Card A|B or one save file per slot), with what
// Engine::card_setting puts in the slots.
class SaveUtilManager final : public Manager {
public:
    SaveUtilManager() : Manager("beSaveUtil") {}
    bool accepts(const ObjectView& info) const override { return info.type() == "beSaveUtilInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;

    // beSvDeliver: request, result and the free space check.
    struct Deliver {
        int slot{};                        // +16
        std::vector<std::uint8_t>* data{}; // +8: game data after the copy header (40952 bytes)
        int result = 1;                    // +24
        int operation{};                   // +28
        std::uint32_t free_bytes{};        // +32: GETFREESIZE bytes free
        std::uint32_t free_files{};        // +36: ... directory entries free
        bool enough_space{}, free_entry{}; // +42 / +43
        bool done = true;                  // +44
        // Per card slot (lists [3], [15], [12], [14]): card state (1 usable,
        // -1 wrong device, 0 none); beSvConnectCheck never fills the free and
        // needed bytes or the room flag (0).
        struct Slot {
            int state{};
            std::uint32_t free_bytes{}, need_bytes{};
            bool enough{};
        };
        std::array<Slot, 2> slots{};
        bool ready = true; // +40
    };

private:
    struct UtilRam : Ram {
        int state{}, sub{}, step{}; // +24 / +28 / +32 (80323538)
        bool ready{};               // +44: ISRDY
        int version = 4;
        Deliver deliver;
    };
    // The slot as a request starting now sees it.
    CardSlot card_slot(Engine& engine, int slot, int version) const;
    void finish(Engine& engine, UtilRam& ram);
    std::vector<std::uint8_t> header_; // 8 KB file header from beSvPlatDataGC
    std::vector<std::unique_ptr<UtilRam>> rams_;
    std::unique_ptr<CardRequest> request_;  // +32: the request in flight
    std::array<CardSlot, 2> cards_{};       // the slots it works on
    std::array<CardChannel, 2> channels_{}; // the CARD library's control blocks
    std::array<bool, 2> formatted_{};       // an unformatted card a FORMAT fixed
    std::uint64_t request_frame_{};         // DW4_TRACE_SAVE
};

// Accepts info types whose runtime is not reconstructed yet, reporting them once.
class PassiveManager final : public Manager {
public:
    PassiveManager() : Manager("passive") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override;
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;

private:
    std::vector<std::unique_ptr<Ram>> rams_;
};

// ACTION2 (beAction2) and MODELCTRL (beModelCtrl).
class ActionManager;
class ModelCtrlManager final : public Manager {
public:
    ModelCtrlManager() : Manager("beModelCtrl") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override;
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;
    // Each model class (beNDMWMdlPlayer, ...Enemy, ...Object, 80346F74) is a
    // manager of its own that accepts the infos of its KIND, so each is
    // scheduled by its first info.
    int schedule_slot(const ObjectView& info) const override;
    void update_slot(Engine& engine, int slot) override;
    std::string slot_name(int slot) const override;
    void install_actor_hook(Engine& engine, TraversalContext& context);

    struct Sequence {
        std::string name;
        std::vector<ObjectView> commands;
    };
    // Authored HIT record (first "HIT" data): target categories and local boxes.
    struct HitBody {
        bool player_bullet{}, enemy_bullet{}, player_talk{};
        std::vector<std::pair<Vec3f, Vec3f>> boxes;
    };
    // "AIH" data (beModelCtrlInfoDataAIH): the homing of bullets (80308A2C).
    struct Homing {
        bool pitch{}, yaw{};         // [4] follow the height, [5] steer
        float delay{}, interval{};   // [6]/[7] frames before the first and between steering steps
        float range2{};              // [8] squared reach
        float pitch_rate{}, yaw_rate{}; // [9]/[10] radians per step
        int steps{};                 // [11] steering steps
    };
    struct ModelRam : Ram {
        std::string category;
        Node* node{};
        std::vector<Sequence>* sequences{};
        bool generated{};
        std::string seq_name;
        const Sequence* seq{};
        std::size_t cursor{};
        bool label_passed{};
        std::uint32_t sequence_serial{}; // counts sequence starts (port: run_commands trace)
        std::optional<std::string> wait_name;
        std::int32_t hp = 100, max_hp = 100;
        Mat4 base_matrix{};
        // Motion / control work (beModelCtrlInfoWork subset).
        dw4::MotionChannels channels;
        int ctrl_mode{}, ctrl_phase{};
        std::array<float, 4> pdmove{};
        bool pdmove_set{};
        bool fall_check = true;      // ctrl work +DA (onFall / noFall)
        bool wall_check = true;      // ctrl work +D8 (MUTEKI ONWALL / OFFWALL)
        bool floor_check = true;     // ctrl work +D9 (MUTEKI ONFLOOR / OFFFLOOR)
        // ctrl work +CC: what the model rides (beModelCtrlInfoRideOn, set on
        // landing on a named HitLand info) or a floor effect of the stage
        // scripts (RideOn2-4: SETCONVEYOR / SETQUICKSAND / SETSLIPPEDFLOOR).
        struct Ride {
            enum class Kind { platform, conveyor, quicksand, slipped } kind{};
            std::int32_t type{};       // +C: the HitLand child; 0x66 / 0x67 / 0x68 for the floor effects
            std::string name;          // +8: the HitLand info, a MODELCTRL info name
            const Node* node{};        // +10: the ridden model's node (platform)
            Mat4 own;                  // +10 of the floor effects: their own transform
            Mat4 last;                 // +14: the ridden matrix of the last frame
            Vec3f point{};             // +54: conveyor step, quicksand centre, slipped floor last position
            Vec3f velocity{};          // +60: slipped floor velocity
            float speed_far{}, speed_near{}, radius_near{}, radius_far{}; // quicksand +60 / +64 / +68 / +6C
            float rate{}, rest{};      // slipped floor +6C / +70
            int state{};               // slipped floor +74
        };
        std::optional<Ride> ride;
        std::array<float, 3> applied{}, desired{};
        // Info work +0x90: the Y turn rate (radians/frame). GENERATE sets it
        // to 7 for players (8034D78C) and 0 for every other kind (fresh work).
        float turn_rate_y = 7.0f;
        // Info work +8C: the X (pitch) turn rate; only the AIH homing sets it
        // (0x80308D30). Info work +0x54: the Y of the placement offset an
        // effect-form GENERATE stored (0x8030D5E0); the homing aims that high
        // above the target. Both start at 0 with the fresh info work of every
        // GENERATE (the KIND +0x98 hooks).
        float turn_rate_x{};
        float aim_height{};
        bool is_player{};
        bool control_enabled = true; // ONCTRL / OFCTRL
        bool key_input{};
        bool on_ground = true;
        // KIND_ITEM work (beNDMWMdlItem): drop table id and record (+EC/+10),
        // the rolled equipment (+F0); the name label: its owner player, which
        // is also its ITNAMEFONT line (+FC, -1 = no label: +100 clear), the
        // blink phase (+108, set while the full colour shows) and the named
        // RAM timer "COLOR".
        int item_table = -1, item_record{};
        ItemDevice item_device;
        std::uint16_t item_bits_rate = 100; // Bits or X-Data: the event's rate at the kill, kept until pickup
        int item_label = -1;
        bool item_lit{};
        std::optional<NodeTimer> item_color_timer;
        std::string label;
        std::map<std::string, std::string, std::less<>> labels; // SETLABEL per sequence
        const HitBody* hit{};
        // beModelCtrlSCHitBox queue (MODEL_HITBOX): kind, delay, absolute end.
        struct Hitbox {
            std::int32_t kind{};
            float delay{}, end{}, elapsed{};
            Vec3f offset{}, size{};
            bool started{};
        };
        std::vector<Hitbox> hitboxes;
        // Effect subcommands (SETEFFECT, 80310B50 / start 80310340).
        struct Effect {
            std::string model, sequence;
            Vec3f offset{}, rotation{};
            float delay{}, elapsed{};
            bool started{}, sequence_dead{}, lock{};
            int ram = -1;
        };
        std::vector<Effect> effects;
        // Sound subcommands (SETSOUND 8030DE1C -> 80310FAC: the sound name,
        // the delay as a float, elapsed 0). A started type 4 sound keeps its
        // entry with the play id until the end call (803106C0).
        struct Sound {
            std::string name;
            float delay{}, elapsed{};
            bool started{};
            std::uint64_t id{};
        };
        std::vector<Sound> sounds;
        // An effect placed on its source model (GENERATE effect form: string0/int0).
        std::string attach_name;
        int attach_index = -1;
        Vec3f attach_offset{}, attach_rotation{}; // offset: ctrl work +BC..+C4 with the lock
        // Ctrl work +AC: the source's node a locked effect form took from the
        // GETMATRIX reply (8030D4C8..8030D510); placed on it every update.
        const Node* attach_node{};
        // Ctrl work +A8 _isPosLock: set by a locked effect form (8030D530)
        // and by MOVERL (8030ACFC / 8030AE40), cleared by the next MOVE /
        // MOVEEX / MOVERL (8030A72C). While set, 8030CB2C places the model
        // (attach node, else trace, else bone) instead of running 8030A448.
        bool pos_lock{};
        // Ctrl work +78: a translation channel ran (8030A448) or a ride moved
        // the model (8030CFCC); the walls and floors run when set (8030D00C).
        // Only 8030A448 clears it, so it keeps its value while locked.
        bool translated{};
        // The model its bullets shoot for (string2/int1, effect work +0xDC/+0xE0);
        // a chained effect inherits its source's owner (80310340).
        std::string owner_name;
        int owner_index = -1;
        std::uint32_t hitbox_generation{}; // bumped when the queue is cleared
        float muteki{};              // MUTEKI invulnerability frames
        // The RAM's named timer "KEIKATIMER": made by the first MOVE / MOVEEX /
        // MOVERL (8030A6BC) or MUTEKI (8030C1F0); its cached frame delta
        // (8031E4C4) steps the channels, the turn and MUTEKI.
        std::optional<dw4::MotionTimer> keika;
        std::int32_t record = -1;    // GENERATE record number (enemy DATABASE row)
        // Online: the mark of a monster the staff command /spawn made, or of
        // a copy such a monster made of itself (online.hpp, kSpawnMarkMax).
        // Simulation state: it decides what the monster's fall pays.
        std::uint16_t staff_spawned{};
        std::optional<NodeTimer> attack_delay; // player: the named RAM timer "ATDELAY"
        int combo_phase{};           // player work +128
        bool combo_released{};       // player work +12C
        bool panel_open{};           // player work +124: an NDMWPANEL panel is up
        bool frozen{};               // ONFREEZE: control, AI and motion paused
        float lod_high_saved = -1.0f; // ctrl work +A4 _svLODHighRange: igLod range[2] kept by SETLODHIGH (-1: none)
        bool previous_live{};        // enemy AI: generated last frame
        std::string lua_bhit;        // LUACALL BHit script prefix (ctrl work +30)
        std::string lua_whit, lua_fhit; // LUACALL WHit / FHit prefixes (+34 / +38)
        std::array<int, 8> spin{};   // player work +114: direction history (Spiral Attack)
        int slam_state{};            // player work +118..+120: Slam Attack double tap
        std::uint32_t slam_direction{};
        float slam_timer{};
        bool capsule_on{};           // KIND_PLAYER2 work +EC: a player is close
        int capsule_age{};           // KIND_PLAYER2 work +F0: updates since generated (to 10)
        // AIM map AI (803084B8): maps from the info's "AIM" data, AI work +50.
        const std::vector<ObjectView>* ai_maps{};
        int ai_map{};
        // The RAM's named timer "AITIMER" (data list +0x28; 8031DE44 start,
        // 8031E238 check, 8031E8BC remove), shared by the AIM map and the AIH
        // homing. Absent counts as expired.
        std::optional<NodeTimer> ai_timer;
        std::string ai_request;         // AI work +58
        Vec3f ai_world_target{};        // AI work +10: a WPOS map's target
        const Homing* homing{};         // AIH AI: state (work +1C), steps (+20)
        int homing_state{}, homing_steps{};
        // MOVERL ACTOR (8030AD4C..8030AE40, ctrl work +B4/+B8): the model
        // follows a bone of another model with the same index instead of
        // moving. Like the trace (+B0) they stay after the follow ends
        // (8030A71C only clears +A8) and count only while pos_lock is set.
        std::string follow_model, follow_bone;
        Node* trace{};        // own "TRC" data: an igTransformRecorder
        Node* follow_trace{}; // MOVERL JOINT (+B0): another model's recorder
        // beNDMWMdlPEBase status work (+240..+268), made by the first status
        // command (803AEBB4). Slots: 0 poison, 1 attack down, 2 power down,
        // 3 bind, 4 refract, 5 speed up, 6 power up, 7 metal, 8 sleep, 9 stun,
        // 10 rare icon, 11 the icon frame shown while any of 0..7 runs.
        struct Status {
            std::array<int, 12> icon{};    // +240 icon model RAM, -1 none
            std::array<int, 12> place{};   // +244 icon position shown, -1 none
            std::array<int, 12> timer{};   // +248 poison: 2 s ticks; otherwise frames
            std::array<bool, 11> start{};  // +252 set by a command, taken by the update
            int poison_damage{}, gedoku{}; // +256 / +260
            std::array<int, 6> down{};     // +264 an enemy's DOWN values (players: DOWNDATA)
            std::array<int, 7> up{};       // +268 an enemy's UP values (players: UPDATA)
            bool down_list{}, up_list{};   // +264 / +268 linked (803AE5F8 / 803AE87C)
        };
        std::optional<Status> status;
        // The status work's named RAM timers (POISON, SLEEP, STUN, BIND,
        // ATKDOWN, ...; 8031DE44 / 8031E238 / 8031E8BC) on the world clock.
        std::map<std::string, NodeTimer, std::less<>> named_timers;
        // Presentation (far sounds, SEAMLESS.md 5.3; in no state): the
        // members whose script run, strike or technique started the current
        // sequence, the members that struck this life of the model, and the
        // lives so far (GENERATE).
        std::uint8_t sound_members{}, struck{};
        std::uint32_t life{};
    };
    // Where the sounds of this model come from and whose they are (online,
    // presentation): the model itself, for the member that it is, shoots for
    // or whose run started its sequence; a window model has no place.
    SoundOrigin sound_origin(const ModelRam& ram) const;

    const ModelRam* player(int index) const;
    ModelRam* find(std::string_view name, int index);
    // A player's DOWNDATA entry or an enemy's DOWN value (0 before its first
    // status command); what GETPEBASEWORK hands the FIGHTCALC paths.
    int down_value(Engine& engine, const ModelRam& ram, int index) const;
    // 803B0620: a cure ends the poison of a model.
    void clear_poison(ModelRam& ram);
    // Every status effect of the model ends and its icons go, as at 0 HP. The
    // icons are models of their own that only this work lists: a model erased
    // with HP left (/spawn, online_spawn.cpp) would leave them in the air.
    void end_status(Engine& engine, ModelRam& ram);
    // 803B02F4: a model that leaves (REMOVE, a GENERATE over it) takes its
    // status work along (Engine::repairs).
    void release_status(Engine& engine, ModelRam& ram);
    const std::vector<std::unique_ptr<ModelRam>>& rams() const { return rams_; }
    // The model info has a sequence of that name (randomizer: a swapped
    // enemy's entry sequence).
    bool has_sequence(std::string_view model, std::string_view sequence) const;
    // Randomizer: whether that sequence brings the model in. It starts an
    // ACTION, which opens the body's switch, or goes on to one (JUMP); one
    // that only turns labels would leave the enemy standing there unseen.
    bool enters_with(std::string_view model, std::string_view sequence) const;
    // Seamless co-op (docs/SEAMLESS.md 5.3): a member's own copy of a window
    // model's RAM, registered as `name` ("i_messwn@1") with the original's
    // index, info data and update rank, on the cloned subtree (`remap` gives
    // the clone of an original node, null for none); fresh, not generated.
    ModelRam* add_copy(Engine& engine, const ModelRam& original, const std::string& name,
                       const std::function<Node*(const Node*)>& remap);
    // Changes whenever the RAM list does (never the same value twice, also
    // across engines), for test code that keeps lookups over the list.
    std::uint64_t rams_generation() const { return rams_generation_; }

private:
    const Sequence* find_sequence(std::string_view model, std::string_view sequence) const;
    void update_player(Engine& engine, ModelRam& ram);
    bool advance_motion(Engine& engine, ModelRam& ram);
    void ride_step(ModelRam& ram);
    void land_ride(Engine& engine, ModelRam& ram, const Packet& floor);
    void update_hitboxes(Engine& engine, ModelRam& ram);
    void fire_hitbox(Engine& engine, ModelRam& ram, const ModelRam::Hitbox& box);
    void update_enemy(Engine& engine, ModelRam& ram);
    void update_ai_map(Engine& engine, ModelRam& ram);
    void update_homing(Engine& engine, ModelRam& ram);
    void follow_bone(Engine& engine, ModelRam& ram);
    void apply_control(Engine& engine, ModelRam& ram);
    void update_capsule(Engine& engine, ModelRam& ram);
    void collide(Engine& engine, ModelRam& ram);
    void check_wait(Engine& engine, ModelRam& ram);
    bool capsule_command(Engine& engine, ModelRam& ram, std::string_view command, Packet& packet);
    void update_item(Engine& engine, ModelRam& ram);
    void show_item_label(Engine& engine, ModelRam& ram, int player);
    void update_item_label(Engine& engine, ModelRam& ram);
    void item_erase_hook(Engine& engine, ModelRam& ram);
    void item_sequence_hook(Engine& engine, ModelRam& ram);
    bool pick_item(Engine& engine, ModelRam& ram, int player);
    void update_effects(Engine& engine, ModelRam& ram, std::size_t count);
    void update_sounds(Engine& engine, ModelRam& ram, std::size_t count);
    void place_attached(ModelRam& ram);
    void place_locked(Engine& engine, ModelRam& ram);
    void player_erase_hook(Engine& engine, ModelRam& ram);
    bool player_wait(Engine& engine, ModelRam& ram, std::string_view wait);
    void run_model_script(Engine& engine, ModelRam& ram, std::string_view prefix, std::string_view mode);
    bool hit_check(Engine& engine, ModelRam& ram, Packet& packet);
    void select_sequence(Engine& engine, ModelRam& ram, std::string_view name);
    void release_subcommands(Engine& engine, ModelRam& ram); // 803108A0
    void run_commands(Engine& engine, ModelRam& ram);
    // The player's sequence-change hook (beNDMWMdlPlayer vtable +B8).
    void player_sequence_hook(Engine& engine, ModelRam& ram);
    // Status effects (status.cpp).
    bool status_command(Engine& engine, ModelRam& ram, std::string_view command, Packet& packet);
    void update_status(Engine& engine, ModelRam& ram);
    void status_sequence_check(Engine& engine, ModelRam& ram);
    int status_icon(Engine& engine, ModelRam& ram, int slot, int icon, int place, bool moved);
    void apply_status_values(Engine& engine, ModelRam& ram);
    void set_down(Engine& engine, ModelRam& ram, int index, int value);
    void set_up(Engine& engine, ModelRam& ram, int index, int value);
    std::vector<std::unique_ptr<ModelRam>> rams_;
    std::vector<ModelRam*> player_rams_; // the PLAYER RAMs, in rams_ order (player())
    static std::uint64_t next_rams_generation() {
        static std::uint64_t next = 0;
        return ++next;
    }
    std::uint64_t rams_generation_ = next_rams_generation();
    struct UpdateEntry {
        int rank{};
        ModelRam* ram{};
    };
    std::vector<UpdateEntry> update_order_; // rams_ in class order (update)
    // Per-info data the RAMs point into, keyed by (document, info reference).
    // The key once was document ^ reference: two infos of different documents
    // could share it (e.g. i_fadewn01 and j_startback in stagis10, ~3 % of
    // runs, depending on heap addresses), and the second add_info freed the
    // first info's data under its RAMs (use-after-free, missing sequences).
    using InfoKey = std::pair<const void*, std::uint32_t>;
    std::map<InfoKey, std::unique_ptr<std::vector<Sequence>>> sequences_;
    std::map<InfoKey, std::unique_ptr<HitBody>> hit_bodies_;
    std::map<InfoKey, std::unique_ptr<Homing>> homings_;
    std::map<InfoKey, std::unique_ptr<std::vector<ObjectView>>> ai_maps_;
    // Manager +0x30 (803AB6A0..803AB6D0): one item name label per player,
    // shown on that player's ITNAMEFONT line font00..03.
    std::array<bool, 4> item_labels_{};
};

// PLAYERARMS (beWeapon, commands 80318474): weapon infos. Their sequence rows
// become SETLABEL overrides of the carrying player (WEAPON_RUNTIME.md);
// GENERATE hangs the weapon parts on their bones of the player's actors.
class WeaponManager final : public Manager {
public:
    WeaponManager() : Manager("beWeapon") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beWeaponInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    const std::vector<std::pair<std::string, std::string>>* labels(std::string_view weapon) const;
    // The nodes GENERATE hung the player's weapon parts under (read only,
    // presentation: PictureOverrides::hidden), appended to `out`.
    void picture_parts(int player, std::vector<const Node*>& out) const;
    void tick_structure(TickArchive& archive) override;

private:
    // Detaches what GENERATE hung on player index's actors.
    void remove(int index);
    struct Arms {
        std::vector<ObjectView> geometry; // info list 7: the weapon parts
        std::vector<std::string> joints;  // info list 8: their bones
    };
    struct Attached {
        std::vector<Node*> actors;
        std::vector<std::unique_ptr<Node>> nodes; // igModelViewMatrixBoneSelect per part
    };
    std::vector<std::unique_ptr<Ram>> rams_;
    std::map<std::string, std::vector<std::pair<std::string, std::string>>, std::less<>> labels_;
    std::map<std::string, Arms, std::less<>> arms_;
    std::map<int, Attached> attached_; // per player
};

// beActionStarter (registration 802F2244, handler 802F228C): on the
// ACTION_BROADCAST of a target model's action, SETEFFECT this effect model on
// that model (hit sparks, defeat smoke, ...).
// SUBWND (beNDMWStatus, vtable 804E80EC): the status window (START) and the
// lobby programs (shops, Digi-Lab, bank, card). A program is a tree of
// windows (framework 8036B278..8036C170) built in subwnd.cpp.
class SubWindowManager final : public Manager {
public:
    SubWindowManager();
    DW4_TICK_STATE_HOOKS
    ~SubWindowManager() override;
    bool accepts(const ObjectView& info) const override { return info.type() == "beNDMWStatusInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;
    struct Window;
    // GETSHOPDATA: the stock of the weapon (6), armor (7), chip (8) and junk
    // (9) shops; an empty entry is a gap, abChip 185 a sold-out line.
    using Stock = std::vector<std::optional<ItemDevice>>;
    Stock* shop_stock(int program);
    // The weapon in the row under the cursor of an open window that shows
    // weapons (START, the shops, the bank, the Appraiser). Read only,
    // presentation: the host's 3D preview asks it anew for every picture, on
    // the engine's thread, and keeps no pointer from it. Four answers:
    // - none: no list with a weapon is open; the panel closes;
    // - not settled: the lines may still show the row before, so no weapon is
    //   named; the panel repeats its last picture and never opens for it;
    // - settled without a weapon: the panel's frame stands empty;
    // - settled with a weapon: the model and its name.
    struct WeaponRow {
        // Where the panel stands: beside a shop's prices, beside a device
        // list, below that list's item menu, beside the sockets.
        enum class Place : std::uint8_t { prices, list, menu, sockets } place{};
        int player{};                     // Window::player, whose window it is; never view_slot()
        bool settled{};                   // false: the lines may still show the row before; `weapon` is empty
        std::optional<ItemDevice> weapon; // none: another kind, a gap, an empty socket, unidentified
        std::vector<int> around;          // settled only: the other weapon records near the row, nearest first, each once, at most 36
    };
    // The window this picture shows: the member's own one if it runs, else
    // the shared one; never another member's (they run on every machine).
    std::optional<WeaponRow> weapon_row(const Engine& engine, int view_slot) const;
    // The device whose description is actually shown in the viewer's list.
    std::optional<ItemDevice> described_device(const Engine& engine, int view_slot) const;
    int techniques_player(int view_slot) const;
    // GETSHOPDATA 9 also returns COUNTER[1] as it was when the junk stock was made.
    int junk_counter() const { return junk_counter_; }
    // A status / shop window program is open (SUBWND START until its end):
    // the original program that pauses the stage (offline, solo instances,
    // hub stages, the lobby programs) or any member's own status window.
    bool window_open() const;
    // Cycle the usable Power Socket weapons in play, as in Equipment.
    bool cycle_weapon(Engine& engine, int slot, bool next);
    // The original program alone (it pauses the whole engine).
    bool shared_window_open() const { return main_.running; }
    int shared_window_player() const { return main_.running ? main_.player : -1; }
    // ... and it is the status window (program 0, STATUS): a lone member's
    // START window, which its own B backs out of (Session::menu_yield).
    bool shared_status_open() const { return main_.running && main_.program == 0; }
    // Online (docs/SEAMLESS.md 5.3): a member's own status window. It runs
    // in the simulation with that member's pads, pauses nothing (only the
    // member's player stops taking its pad) and several can be open at once.
    bool own_window_open(int slot) const { return slot >= 0 && slot < 4 && own_[std::size_t(slot)].running; }
    // StatusCtrl00 covers the world after its background opens. The HUD
    // layers WN00 and WN01 have their own switches, also used by talks.
    static constexpr const char* status_layers[] = {"BG01", "BG02", "BG03", "GM01", "GM03"};
    bool own_status_covers_world(int slot) const;
    // A LEAVE or the other side of a fork: the member's own window goes at
    // once (its models and lines are the member's own copies, which hide).
    void end_own_window(Engine& engine, int slot);
    // The net fingerprint's part: the own windows' state.
    std::uint64_t own_windows_hash() const;

private:
    // 80351794: a program start fills the empty stocks from shopWeapon /
    // shopArmor / shopChip / shopJunk by player 1's level.
    void fill_stocks(Engine& engine);
    std::array<Stock, 4> stocks_;
    int junk_counter_{};
    std::vector<std::unique_ptr<Ram>> rams_;
    struct Program {
        std::unique_ptr<Window> window;
        bool running{};
        int state{}, program{}, player{};
        std::array<int, 11> shown{}; // UPDATE snapshot for ONPREVIEW / OFPREVIEW
        int shown_hp{}, shown_mp{};
        // An own window: the HP / MP its last run left, so OFPREVIEW keeps
        // what the running world did to them meanwhile.
        int left_hp{}, left_mp{};
    };
    Program main_;
    std::array<Program, 4> own_;
    // The program a SUBWND command of `slot` concerns: its own window while
    // it has one, else the original program.
    Program& program_of(Engine& engine, int slot);
    void update_own(Engine& engine, int slot);
};

// NDMWPANEL (beNDMWPanelWaza, vtable 804E71E8): the per-player quick panels
// opened with R (techniques), L (disks) and Z (status), and Y's emergency
// heal. A picks the line; the panel stays open for the next use after the
// technique's DELAY (one second for disks). Its info comes with the stage,
// so it updates before beNDMWMdlPlayer (common file): a panel the player's
// R/L/Z opens first updates in the next frame, without that trigger, and
// the base it closes is removed by the next model update.
class PanelManager final : public Manager {
public:
    PanelManager() : Manager("beNDMWPanelWaza") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beNDMWPanelWazaInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;
    // (Read only, presentation: the conItem row under the cursor of `slot`'s
    // open disk panel, 8 the gate disk; none while it is closed or shows
    // another list.)
    std::optional<int> disk_under_cursor(int slot) const;

private:
    struct List {
        int kind{};                        // 0 techniques, 1 disks, 2 status
        // _lineMode defaults to 2 (beNDMWPanelObject meta, 80337F40).
        int cursor{}, scroll{}, line_mode{2}, count{};
        bool fire_request{};               // emergency heal: fire the preselected line
        std::vector<int> rows, colors;
    };
    struct PanelRam : Ram {
        std::uint8_t buff_queue{};
        bool running{}, reopen{}, cursor_shown{}, decided{};
        int state{}, fire{}, counter{}, kind{};
        // The panel RAM's named timers "FIRE" (the wait after a pick,
        // 0x8034A4E0 / 0x8034A988 check, 0x8034A604 / 0x8034A66C start) and
        // "EMGHEAL" (the CURSOR_NG pause of Y, 0x8034B408 / 0x8034B45C);
        // missing counts as run out.
        std::optional<NodeTimer> fire_timer, emgheal_timer;
        std::string label;
        std::array<List, 3> lists;
        bool no_gate_disk{}, no_healing{}, no_para_up{}, no_cureling{};
        std::array<std::optional<std::string>, 48> line_text{};
        std::array<int, 48> line_color{};
    };
    void open(PanelRam& ram, int kind);
    bool queue_buff(Engine& engine, PanelRam& ram, bool start);
    bool emergency_item(Engine& engine, PanelRam& ram);
    bool emergency_waza(Engine& engine, PanelRam& ram);
    void display(Engine& engine, PanelRam& ram, List& list);
    std::int64_t select(Engine& engine, PanelRam& ram, List& list);
    void set_line(Engine& engine, PanelRam& ram, int font, int line, const std::string* text, int color);
    void model(Engine& engine, PanelRam& ram, const char* name, const char* command, bool place, const char* sequence);
    std::vector<std::unique_ptr<PanelRam>> rams_;
};

class ActionStarterManager final : public Manager {
public:
    ActionStarterManager() : Manager("beActionStarter") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beActionStarterInfo"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override {
        (void)engine;
        rams_.clear();
        filters_.clear();
    }
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    // Randomizer: a donor stage's starter serves only the donor families and
    // their effects (its other targets are the host's or not loaded).
    void set_target_filter(const ObjectView& info, std::set<std::string, std::less<>> targets) {
        filters_[{info.document(), info.reference()}] = std::move(targets);
    }
    bool extend_target_filter(const ObjectView& info, const std::set<std::string, std::less<>>& targets) {
        const auto it = filters_.find({info.document(), info.reference()});
        if (it == filters_.end()) return false;
        it->second.insert(targets.begin(), targets.end());
        return true;
    }
    // The starter rows (tools: which action starts which effect sequence).
    const std::vector<std::unique_ptr<Ram>>& rams() const { return rams_; }

private:
    std::vector<std::unique_ptr<Ram>> rams_;
    std::map<std::pair<const void*, std::uint32_t>, std::set<std::string, std::less<>>> filters_;
};

class ActionManager final : public Manager {
public:
    ActionManager() : Manager("beAction2") {}
    DW4_TICK_STATE_HOOKS
    bool accepts(const ObjectView& info) const override { return info.type() == "beAction2Info"; }
    void add_info(Engine& engine, const ObjectView& info) override;
    void clear_stage(Engine& engine) override;
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    void update(Engine& engine) override;

    struct Command {
        std::string type, name, loop, interpolation;
        float first{}, second{};
    };
    struct Action {
        std::string name;
        std::vector<Command> commands;
    };
    struct ActionRam : Ram {
        Node* node{};
        Node* switch_node{};
        std::size_t switch_child{};
        std::vector<Action>* actions{};
        const Action* current{};
        std::size_t cursor{};
        bool action_active{}, visible{}, frozen{};
        bool motion_immediate{}; // work+0x10: the next MOTIONSET cuts in without a fade
        int motion_work{};       // work+0x14: MOTIONSET's combiner update phase (802F0EB0)
        int joint_state{}, fade_state{}, wait_state{}, flash_state{};
        std::int64_t joint_start{}, joint_end{};
        bool joint_ended{};
        float fade_limit{}, fade_add{}, fade_value{};
        std::optional<Vec4f> color;
        std::optional<bool> blend, texture, lighting;
        std::map<std::string, NodeTimer> timers;
        NodeTimer node_clock;
        AnimationDatabase* database{};
        std::vector<Node*> actors;
        MotionState motion;
        ActorPose pose;
        std::int64_t pose_time = -1;
        std::vector<Mat4> locals;         // the bone locals of `pose`
        std::vector<Mat4> combiner_cache; // combiner +0x40: the last traversal's bone locals
        // Combiner +0x54: the bone matrices the last traversal of the model's
        // actors computed (801DCF30, skeleton vtable +0x5C), which
        // GETBONEMATRIX reads (802F18A4, answered only while action_active).
        // Stays as it is while no actor of the model is traversed (culled,
        // switched off, before the first picture); null skeleton until the
        // first traversal (801D13DC allocates identities).
        ActorPose traversed;
        std::int64_t traversed_time = -1; // the world time of that traversal (traces)
    };
    // The actor's pose at `world_time` for the scene traversal: it evaluates
    // the combiner as 801D0C14 does (its update retires finished fades, its
    // output stays in the combiner cache MOTIONSET bakes from) and leaves the
    // bone matrices GETBONEMATRIX reads.
    const ActorPose* pose_for(const Node& actor, std::int64_t world_time);
    // The pose for a picture of an actor the original's frustum cull skips
    // (drawn only in the widened widescreen picture): evaluated without
    // touching the combiner, the pose or the combiner caches; a state not
    // evaluated yet shows as the combiner update would restart it now (on a
    // copy), so the margin holds its first picture until the first traversal.
    // Such a pose lies in the pictures' memory, good until the next call for
    // the same model.
    const ActorPose* peek_pose(const Node& actor, std::int64_t world_time, PictureCache& pictures);
    // The bone locals peek_pose's pose of `actor` has at `world_time`, in its
    // database's skeleton (read only for the game as peek_pose is; valid until
    // the next evaluation); nullptr without an action or a clip.
    const std::vector<Mat4>* peek_locals(const Node& actor, std::int64_t world_time, PictureCache& pictures);
    // GETAPPEARANCELIST (802F1870): the action of a model (its igActor nodes
    // and animation database with the skeleton).
    const ActionRam* find(std::string_view name, int index) const;
    // Seamless co-op (docs/SEAMLESS.md 5.3): a member's own copy of a window
    // model's action, registered as `name` with the original's index, on the
    // cloned subtree (`remap`), its visibility the switch child `child`.
    void add_copy(Engine& engine, const ActionRam& original, const std::string& name, const std::function<Node*(const Node*)>& remap,
                  std::size_t child);
    // Whether the action whose model instance is `node` shows it (its switch
    // bit); true for a node no action owns.
    bool drawn(const Node* node) const;
    // The random WAITCHECKs' minimum (80535A60): a global that survives the
    // stage load (clear_stage keeps it), so the stage snapshot carries it.
    float random_wait_min() const { return random_wait_min_; }
    void set_random_wait_min(float value) { random_wait_min_ = value; }
    // The action switch whose bit mask is the one of `other` (an igSwitch):
    // the same mask object or the same mask words. A kind 0x400 HitLand check
    // switch shares the mask object of its model's action switch, so the
    // action bits (0x802F1EB4 / 0x802F20E8 set on a start, 0x802F1C58 NDSP
    // and 0x802F0898 FADESET HIDE clear) also switch the collision; nullptr
    // when no action switch shares it.
    const Node* mask_switch(const ObjectView& other) const;

private:
    void dispatch(Engine& engine, ActionRam& ram, std::string_view name);
    void run(Engine& engine, ActionRam& ram);
    bool execute(Engine& engine, ActionRam& ram, const Command& command);
    void apply_visuals(ActionRam& ram);
    std::vector<std::unique_ptr<ActionRam>> rams_;
    // Keyed by (document, info reference), see ModelCtrlManager::sequences_.
    std::map<std::pair<const void*, std::uint32_t>, std::unique_ptr<std::vector<Action>>> actions_;
    std::map<std::pair<const void*, std::uint32_t>, std::unique_ptr<AnimationDatabase>> databases_;
    float random_wait_min_{}; // 80535A60: minimum of the random WAITCHECKs
    std::map<const Node*, ActionRam*> actor_owner_;
};

// Game-wide system state (beSystem / beNDMWGameRam script services).
class GameSystem final : public Manager {
public:
    bool accepts(const ObjectView&) const override { return false; }
    void add_info(Engine&, const ObjectView&) override {}
    bool scheduled_at_registration() const override { return true; }
    bool script_call(Engine& engine, const std::string& method, std::span<const Lua4Value> args, std::vector<Lua4Value>& out);
    // GAMERAM messages (803717A4); the row is registered again after each stage load.
    void update(Engine& engine) override;
    void clear_stage(Engine&) override { registered_ = false; }
    bool command(Engine& engine, Ram& ram, std::string_view command, Packet& packet) override;
    Ram ram_{};
    bool registered_{};

    // Player game RAM subset used by FIGHTCALC (GAME_DATA / GAME_STATS).
    struct Stats {
        bool ready{};
        int level = 1;
        int species{};                        // shinka row
        int tsuyosa{}, mamori{}, kashikosa{}, seishin{}, subayasa{};
        int meichuritsu{}, chimeiritsu{}, mahiritsu{}, attack_delay = 30;
        int attack_zokusei = -1;
        std::array<int, 4> resist{}; // HONOOTEIKO, KOORITEIKO, KAMINARITEIKO, YAMITEIKO
        int kaihiritsu{}, bougyoritsu{}, mahiteikou{}, dokuteikou{};
        int exp{}, next_exp{}, exp_rate{}; // EXP, NEXTEXP, EXPRITSU
        int bit_rate{}, luck_rate{};       // BITRITSU, LUCKRITSU
        int hp_drain{}, mp_drain{};        // HPDRAIN, MPDRAIN
        int weapon_record = -1, weapon_skill_no{};
        std::array<int, 9> skill{1, 1, 1, 1, 1, 1, 1, 1, 1};
        std::string weapon_model;
        // The level sync (online.hpp, GuestLevel). level_cap and grade_cap are
        // the state, not the order: the scale the derived values above and the
        // slot's HP, MP and maxima belong to; 0: own values. Only
        // set_level_cap writes them. level, exp, next_exp and skill stay the
        // player's own at every moment.
        int level_cap{}, grade_cap{};
        // The maxima without a cap, written by every recalc_player: a save
        // made while a stage loads finds no table to compute them from.
        int real_max_hp = 100, real_max_mp = 50;
        // Above the cap: this player plays lowered. Texts, the limits of a
        // lowered player and achievements ask this, never level_cap alone
        // (GuestLevel::gear_for_all sets it for players below it too).
        bool lowered() const { return level_cap > 0 && level > level_cap; }
        int fight_level() const { return level_cap > 0 ? std::min(level, level_cap) : level; }
        int fight_skill(int index) const {
            const int own = skill[std::size_t(index)];
            return level_cap > 0 ? std::min(own, skill_limit(level_cap)) : own;
        }
    };
    struct PlayerSlot {
        bool joined{};
        std::uint32_t unique{};        // UNIQUE: the character's id on the card
        // The loot boxes this character has opened (0.2.6; record bytes 1-3,
        // save::Record::boxes_opened). It travels with the slot (snapshot
        // 45, the tick state, the online carry) so that a box's content, a
        // pure function of the character and this number, rolls back with
        // the bits and the item it bought.
        std::uint32_t boxes_opened{};
        // A trip's state travels with the player, outside the memory card record.
        std::uint8_t hp_rest{}, mp_rest{};
        int stowed_bits{};
        bool stow_if_redirected{}; // a lobby handover can still become a dungeon join
        // Local and LAN only. Clear both the switch and dormant references
        // when a slot enters online play, including a late join or restore.
        bool form_sets_on{};
        gear::FormSets form_sets{};
        void clear_form_sets() {
            form_sets_on = false;
            form_sets = {};
        }
        std::u16string name;           // PLAYERNAME as entered (full-width forms, at most 8)
        std::string digimon = "p_agumon";
        std::array<std::string, 3> weapons{};
        int hp = 100, max_hp = 100, mp = 50, max_mp = 50;
        Stats stats;
        // DEVICEFOLDER: equipment, at most 36.
        std::vector<ItemDevice> devices;
        // BANKDEVICE: devices kept in the bank, at most 96.
        std::vector<ItemDevice> bank_devices;
        // DISKFOLDER (8036CE1C): 12 slots made for the conItem records 0..11
        // with a count (at most 9); the first 10 are shown and can be reordered.
        struct Disk {
            int record{}, count{};
        };
        std::array<Disk, 12> disks = [] {
            std::array<Disk, 12> slots{};
            for (int i = 0; i < 12; ++i) slots[std::size_t(i)].record = i;
            return slots;
        }();
        int& disk_count(int record) {
            for (auto& slot : disks)
                if (slot.record == record) return slot.count;
            return disks[0].count;
        }
        int bits{};                    // player BIT (0..9999999)
        int bank_bits{};               // BANKBIT: bits kept in the bank (0..9999999)
        int xdata{};                   // XDATA
        std::array<int, 11> upcnt{};   // UPCNT: MHP, MMP, STR, DEF, WIS, SPI, SPD, fire, ice, thunder, dark
        // UPDATA / DOWNDATA status buffs: 0 SUBAYASA, 1 CHIMEIRITSU, 2 MAHITEIKOU,
        // 3 KAIHIRITSU, 4 TSUYOSA, 5 MAMORI, 6 MHP (up) / DELAY (down), 7.. resists.
        std::array<int, 11> updata{}, downdata{};
        // Equipment lists hold DEVICEFOLDER indices (-1 empty) like the
        // original pointer lists: POWERSOCKET 3 weapons ([0] in use) with the
        // POWERPOCKET 5 chips of that weapon, MAINSLOT 1 armor1 with its
        // MAINPOCKET 5 chips, SUBSLOT 1 armor2. Equipped devices carry flag.
        std::vector<int> power_socket = std::vector<int>(3, -1), power_pocket = std::vector<int>(5, -1);
        std::vector<int> main_slot = std::vector<int>(1, -1), main_pocket = std::vector<int>(5, -1);
        std::vector<int> sub_slot = std::vector<int>(1, -1);
        const ItemDevice* device(int index) const {
            return index >= 0 && index < int(devices.size()) ? &devices[std::size_t(index)] : nullptr;
        }
        // Drops DEVICEFOLDER entry index and renumbers the equipment lists.
        void remove_device(int index);
        std::vector<int> wazalist;     // WAZALIST: pcTech rows
        // The list without a level cap (equal to wazalist then): the technique
        // events compare this one, so a change of the cap tells none.
        std::vector<int> real_wazalist;
        std::map<int, std::uint8_t> base_isuse; // BASE_ISUSE: species reached by this player
        // BASE_LEVEL / BASE_EXP / BASE_SKILL / BASE_UPCNT: what each of the
        // species keeps (8036DF70 stores the current species, 8036DBA8 loads
        // one on a change; 8036EB0C starts levels and skills at 1).
        std::array<int, extra_forms::count> base_level = [] {
            std::array<int, extra_forms::count> levels{};
            levels.fill(1);
            return levels;
        }();
        std::array<int, extra_forms::count> base_exp{};
        std::array<std::array<int, 9>, extra_forms::count> base_skill = [] {
            std::array<std::array<int, 9>, extra_forms::count> skills{};
            for (auto& row : skills) row.fill(1);
            return skills;
        }();
        std::array<std::array<int, 11>, extra_forms::count> base_upcnt{};
        std::map<int, std::uint8_t> cards;      // CARDLIST (kept in player 1's RAM)
        // BASE_FLAG / BASE_FLAGFOLDER / BASE_COUNTER of this player's record.
        // Player 1's are the common FLAG / FLAGFOLDER / COUNTER (Engine::flags(),
        // flag_folder, Engine::counters()), which BASE2CURRENT points at them
        // (link_common). New player data (8036CE1C, 0x8036D148-0x8036D174)
        // has BASE_FLAG[960] = 1, the constant byte at 80561411.
        std::map<std::int32_t, std::uint8_t> base_flags{{960, std::uint8_t(1)}};
        std::map<int, std::uint8_t> base_flag_folder;
        std::map<std::int32_t, std::int32_t> base_counters;
    };
    // Drop tables in generator order (804DE098): conItem, insItem, impItem,
    // weapon, armor1, armor2, abChip.
    static constexpr const char* item_tables[7] = {"conItem", "insItem", "impItem", "weapon", "armor1", "armor2", "abChip"};
    std::map<int, std::uint8_t> flag_folder; // common FLAGFOLDER, set by impItem pickups
    // Common BKCHIPSTAGE / BKCHIPPOS / BKCHIPDATA / BKCHIPNAME: the bit capsule
    // each player leaves when defeated (stage and position, set when it is
    // generated) with the bits and EXP lost and the species that lost them.
    struct BitChip {
        std::string stage; // "" none
        Vec3f position{};
        int bits{}, exp{};
        std::string digimon;
    };
    std::array<BitChip, 4> bit_chips{};
    // BKCHIPBITEXP (80377F70): a defeated player's bits and a fifth of the
    // EXP of its last level go into its capsule.
    void store_bit_chip(int slot);
    // CTRLITEM (GAMERAM 80372054): SYSctlDeviceFolder/DiskFolder/FlagFolder/Bit.
    int control_item(std::string_view folder, std::string_view command, int player, std::string_view table,
                     int a, int b, int c, Engine* engine = nullptr);
    // Creates the player on first use (8036EB0C), otherwise RECALCPLAYER.
    void prepare_player(Engine& engine, int slot);
    // 8036EB0C: species, BASE_LEVEL/SKILL 1, INI_WEAPON1..3 in DEVICEFOLDER and
    // POWERSOCKET, then RECALCPLAYER with full HP/MP.
    void create_player(Engine& engine, int slot);
    // CURRENT2BASE (8036DF70): the current species keeps LEVEL, EXP, SKILL and UPCNT.
    void store_species(int slot);
    // BASE2CURRENT for player 1 (8036DBA8 at 0x8036DE40): the common FLAG,
    // FLAGFOLDER and COUNTER become its BASE_FLAG, BASE_FLAGFOLDER and
    // BASE_COUNTER. Other players keep theirs to themselves.
    void link_common(Engine& engine, int slot);
    // Memory card records (save_game.cpp, docs/SAVES.md).
    save::Record make_record(Engine& engine, int slot);
    save::OriginalForm original_form(Engine& engine, int slot) const;
    void apply_record(Engine& engine, int slot, const save::Record& record, bool common);
    bool load_test_record(Engine& engine, int slot);
    // BASE2CURRENT (8036DBA8): the player becomes species with its kept values.
    void load_species(Engine& engine, int slot, int species);
    // WEAPONEQUIPCHECK (8036E9D4): a folder weapon the species could equip
    // (its kept skills, the current form its current ones). Port: `except`,
    // a folder index the check leaves out (device_may_leave).
    bool weapon_usable(Engine& engine, int slot, int species, int except = -1) const;
    // The folder device the species could hold with the skills it keeps, and
    // the strongest of them (WEAPONEQUIPSTRONG's choice; -1 none).
    bool weapon_fits(Engine& engine, int slot, int species, int index) const;
    int strongest_weapon(Engine& engine, int slot, int species) const;
    // Port (docs/ROUND_WEAPON_NOTES.md): whether the current form could put
    // folder device `index` into the Power Socket now: an identified weapon
    // (not the placeholder record 276) with the form's SOUBI bit and its
    // SKILL level at SKILLPOINT (the slot windows' rule, can_equip_device).
    bool weapon_equippable(Engine& engine, int slot, int index) const;
    // Port (docs/ROUND_WEAPON_NOTES.md, the owner's request of 11.12): whether
    // folder device `index` may leave the Device Folder (sold, broken, given
    // or put in the bank). A weapon only while (1) another folder weapon
    // stays that the current form can equip (weapon_equippable; an equipped
    // one counts, it stays) and (2) no form loses the last folder weapon it
    // could use (weapon_usable with its own skills; a form not reached yet
    // has 1 in every skill), so every form stays open in the Digi-Lab. Every
    // other device may leave unless marked as a favorite. A deposit keeps
    // ownership and the mark. The original's own rules (equipped devices
    // stay, prices, ISJYOUDO) are checked where they were.
    bool device_may_leave(Engine& engine, int slot, int index, bool to_bank = false) const;
    // The same rule for a folder that changes in more than one place
    // (FUSION_LOOTBOX 3.3, weapon fusion: four leave, one changes): the
    // folder indices `leaving` go and the device at `changed_index` (-1:
    // none) becomes `changed`; allowed while (1) the current form keeps a
    // weapon it can equip now and (2) every form that could use a folder
    // weapon before still can. Without a weapon among the leaving, the
    // changed one before or after: always. device_may_leave is this with
    // one leaving device.
    bool folder_change_allowed(Engine& engine, int slot, std::span<const int> leaving, int changed_index,
                               const ItemDevice& changed) const;
    // weapon_equippable for a device that is not (yet) in the folder.
    bool device_equippable(Engine& engine, int slot, const ItemDevice& device) const;
    // 8036F808 / 8036FB80 for a kept species: MHP, MMP, STR, DEF, WIS, SPI and
    // SPD at its BASE_LEVEL with its BASE_UPCNT.
    std::array<int, 7> form_stats(Engine& engine, int slot, int species) const;
    // The same for any shinka row at `level` with `upcnt`.
    static std::array<int, 7> grown_stats(Engine& engine, int species, int level, const std::array<int, 11>& upcnt);
    // WEAPONEQUIPSTRONG (8036E3B8): only the strongest usable weapon stays socketed.
    void equip_strongest_weapon(Engine& engine, int slot);
    // RECALCPLAYER (8036FDE8): status from level, UPCNT, buffs and equipment,
    // the technique list and the socket weapon.
    void recalc_player(Engine& engine, int slot);
    // The level sync: the only writer of Stats::level_cap and grade_cap (0, 0:
    // own values again). Recomputes the slot's values and keeps the share of
    // HP and MP (level_sync.hpp, rescaled). A player who is not ready or lies
    // defeated only gets the numbers stored; the GENERATE that follows
    // computes. Between steps or from GENERATE, at the same tick everywhere.
    // Every change writes one line (tools/online_test reads it):
    // "level cap slot=1 33/30 hp=482/548".
    void set_level_cap(Engine& engine, int slot, int cap, int grade);
    // The slot in the player's own scale, for everything that leaves the
    // stage group: the save, the staff's numbers. Without a cap the slot as it
    // is. Reads no table (Stats::real_max_hp), so it works during a load.
    PlayerSlot real_player(int slot) const;
    // P2EEXPUP (80373B48): every live player gains the enemy's EXP (the
    // defeating player the full share), levels up past NEXTEXP with full HP/MP.
    // Returns the defeating player's gain.
    int experience_up(Engine& engine, int killer, int enemy_record);
    // Levels past NEXTEXP: full HP / MP, the level-up effect and HUD numbers.
    bool apply_level_ups(Engine& engine, int slot);
    // Cheats: the EXP for `levels` more levels; bits added up to 9,999,999;
    // HP and MP refilled.
    void cheat_levels(Engine& engine, int slot, int levels);
    void cheat_bits(int slot, int amount);
    void cheat_refill(Engine& engine, int slot);
    // Release 0.2.6 (the GM tools' give device; TURBO_CHEATS_design.md 4.2):
    // a device made outside the game's own ways is valid when its kind is 0-3,
    // its record a row of its table (below 1000) and not the table's
    // placeholder (weapon 276, Core 31, Board 44, chip 185), its +N (value)
    // 0-1000 on weapons, Cores and Boards and 0 on chips, its Mods (rank) 0-5
    // on weapons and Cores and 0 on the others, and not equipped (flag clear).
    static bool cheat_device_valid(const Engine& engine, const ItemDevice& device);
    // A valid device into the Device Folder while it holds fewer than 36,
    // else (with `bank_too`) into the bank while it holds fewer than 96.
    // -1 invalid, 0 both full (nothing changed), 1 the folder, 2 the bank.
    int cheat_device(const Engine& engine, int slot, const ItemDevice& device, bool bank_too);
    static constexpr std::size_t kFolderDevices = 36, kBankDevices = 96;
    // 0 full, 1 bag, 2 bank. The caller validates the item before storage.
    static int store_device(PlayerSlot& player, const ItemDevice& device, bool bank_too);
    // CARDLIST rows marked owned: all 50 cards (the album's, DATABASE "card",
    // which only the hub's packs load), or only `row`. -1 for a row outside
    // 0-49, else how many were new.
    int cheat_all_cards(int slot, int row = -1);
    static constexpr int kCardRows = 50;
    // A form reached as SYSctlShinka SETSHINKA marks it (its BASE_* values
    // stay: level 1 and start values for a form never reached). -1 for a
    // species outside the 16 forms, else 1 when new, 0 when reached already.
    int cheat_form(int slot, int species);
    // NEXTEXP (80370DBC) of the level below: the EXP a level starts at.
    static int level_start_exp(int level) {
        const int below = std::clamp(level, 1, 999) - 1;
        return (below + 140) * below * below + below * 200;
    }
    // P2ESKILLUP's skill limit of a level (803736C8): 30 per level up to 36,
    // 20 per level + 360 to 107, 10 per level + 1430 to 227, 8 per level + 1884.
    static int skill_limit(int level) {
        if (level <= 36) return level * 30;
        if (level <= 107) return level * 20 + 360;
        if (level <= 227) return level * 10 + 1430;
        return level * 8 + 1884;
    }
    static constexpr int kBitsMax = 9999999, kXDataMax = 9999;
    // 8036F220 / 8036F364: HP (not for a defeated player) and MP changes with
    // the hpmt/hpnm and mpmt/mpnm HUD and the player model's HP.
    void change_hp(Engine& engine, int slot, int delta);
    void change_mp(Engine& engine, int slot, int delta);
    std::array<PlayerSlot, 4> players{};
    GameSystem() : Manager("beSystem") { players[0].joined = true; }
    std::int32_t difficulty{};
    std::int32_t difficulty_max{};
    // A stage started directly (--stage): the players are only made at their
    // GENERATE, after boot.lua listed the weapon packages (in the game the
    // character select made them), so their weapon packages load then.
    bool direct_start{};
    std::int32_t camera_mode{};
    std::int32_t light_mode{};
    std::int32_t ninzu = 1;
    bool game_started{}; // beSystem byte 4840: set by TITLE2 GAMESTART
    std::int32_t text_call{}; // TEXTORDER call number read by TXTgetCallNo (80535950)
    // GAMERAM GETCOMMON GATESTAGENAME / GATESTAGENO. The name is a string
    // variable (common table 804EA930, type 4) whose string object stays null
    // until 802EBCFC writes it (SYSsetGateStage, the gate disk 803B139C), so
    // SYSgetGateStageName answers nil until then (80269ECC -> 80273330).
    // The memory card holds neither.
    std::optional<std::string> gate_stage_name;
    std::int32_t gate_stage_no{};
    // GAMEDATAINIT of slot 0 (8036CE1C, 0x8036CE3C..0x8036CF70) releases the
    // 13 common variables and makes them again from table 804EA930 (8036C2B0,
    // {type, count, name}, jump table 804EACF0): NINZU, DIFFICULTY, CAMERAMODE
    // and LIGHTMODE (type 0) 0; FLAG[1024] and FLAGFOLDER[12] (type 3, the
    // byte r13-0x3AF0) and COUNTER[16] (type 1, 804EACE4) all 0; BKCHIPSTAGE[4]
    // and BKCHIPNAME[4] (type 5) null strings, BKCHIPPOS[12] (type 7,
    // 804EACE8) and BKCHIPDATA[8] (type 1) 0; GATESTAGENAME (type 4) a null
    // string, GATESTAGENO 0. It runs at boot (8036D37C, slots 0-3), for
    // LOADCTRL2 GENERATE_TITLE (slots 0-3, 0x80368B18) and when player 1 makes
    // or calls a character in the character select or the call shop
    // (0x8035ECC4 / 0x8035EF58). Player 1's BASE_FLAG / BASE_FLAGFOLDER /
    // BASE_COUNTER become the common ones again only with BASE2CURRENT
    // (link_common); LOADCTRL2 writes NINZU back when it closes, DIFFICULTY,
    // CAMERAMODE and LIGHTMODE only in title mode (0x803687C0), so a call-shop
    // character of player 1 leaves them 0. The memory card holds none of them.
    void reset_common(Engine& engine);
    void reset_gate_stage() {
        gate_stage_name.reset();
        gate_stage_no = 0;
    }
};

// FIGHTCALC (GAMERAM dispatcher 803717A4, subcommand names 804E3F38). The
// enemy DOWN values (GETPEBASEWORK) come in as plain numbers.
struct FightResult {
    std::int32_t damage{};
    std::int32_t attribute = -1; // 0 fire .. 3 dark; -1 common
    std::int32_t flag{};         // largest variance step
};

// The posted SETEFFECT of the panel, GAMERAM and item code (80349C88,
// 80371CFC, 80373B40, 803771A4, 803AAA6C, ...): model and sequence with
// delay 1.0, no offset, not tied to a sequence (0: dropped once started) and
// locked to the model (1), sent through 803061BC with 1 frame, so it arrives
// on the next frame, after a sequence change of this frame has cleared the
// subcommands (803108A0).
void post_effect(Engine& engine, std::string category, std::optional<std::string> name, int index, std::string model,
                 std::string sequence);

namespace fight {
// One draw from the system generator (vtable +60, 8021EB40), for every
// random number of the game (see SystemRandom).
std::uint32_t random();
SystemRandom& generator(); // its state, for save states
const char* bullet_name(int kind);
bool player_hits(Engine& engine, const GameSystem::Stats& stats, int enemy_record, int kind, int evade_down, float pistol_distance = -1);
bool player_critical(Engine& engine, const GameSystem::PlayerSlot& player, int enemy_record, int kind);
// GETPATKZOKUSEI (80373580): a technique's ZOKUSEI or the player's ATTACKZOKUSEI
// as 0 fire .. 3 dark (-1 none).
int player_attack_attribute(Engine& engine, const GameSystem::PlayerSlot& player, int kind);
int base_weapon_damage(const GameSystem::Stats& stats, int defense);
FightResult player_damage(Engine& engine, const GameSystem::PlayerSlot& player, int enemy_record, int kind, bool critical,
                          int defense_down);
int damage_rank(int hp, int max_hp, const FightResult& fight, bool critical, int kind);
// E2P* (803750B8, 8037526C, 80375C60): enemy attacks; the attack id is kind % 10000
// in the DATABASE eneatk table.
bool enemy_hits(Engine& engine, const GameSystem::Stats& stats, int enemy_record, int kind);
FightResult enemy_damage(Engine& engine, const GameSystem::Stats& stats, int max_hp, int enemy_record, int kind,
                         int strength_down = 0, int critical_down = 0);
int enemy_damage_rank(Engine& engine, int kind, int hp, int damage, int max_hp, const FightResult& fight);
// Status effect times (cases 7..12 E2P*, 14..19 P2E*) in frames; 0 is no
// attempt, -1 a failed one. Down values are positive amounts.
int enemy_stun_time(Engine& engine, const GameSystem::PlayerSlot& player, int enemy_record, int kind, int damage, int rank,
                    int mahiritsu_down);
int enemy_poison(Engine& engine, const GameSystem::PlayerSlot& player, int kind, std::string_view what);
int enemy_sleep_time(Engine& engine, const GameSystem::Stats& stats, int enemy_record, int kind);
int enemy_bind_time(Engine& engine, const GameSystem::Stats& stats, int enemy_record, int kind);
int enemy_attack_down(Engine& engine, int slot, int enemy_record, int kind, std::string_view what);
int enemy_power_down(Engine& engine, int slot, int enemy_record, int kind, std::string_view what);
int player_stun_time(Engine& engine, const GameSystem::Stats& stats, int enemy_record, int max_hp, int damage);
int player_poison(Engine& engine, const GameSystem::PlayerSlot& player, int enemy_record, int kind, std::string_view what);
int player_sleep_time(Engine& engine, const GameSystem::PlayerSlot& player, int enemy_record, int kind);
int player_attack_down(Engine& engine, const GameSystem::PlayerSlot& player, int enemy_record, int kind, std::string_view what);
int player_power_down(Engine& engine, const GameSystem::PlayerSlot& player, int enemy_record, int kind, std::string_view what);
// P2PKOUKAMAGIC (80376EE4): a support technique of the caster (or a disk's
// raise, kind -50); 1 when it acted.
int support_magic(Engine& engine, int target, int shooter, int kind);
// The combat random numbers.
std::uint32_t random();
// P2ESKILLUP (803736C8): the shooter's weapon or technique skill may grow.
void skill_up(Engine& engine, int shooter, int kind, int hit, int critical);
// The chance, in 100000, that a hit with skill `type` (0..5 the weapon skills,
// 6..8 the technique skills) raises it by one now; 0 at the level's limit. The
// same number skill_up draws against (reads only, for the picture).
int skill_up_chance(const Engine& engine, int slot, int type, bool critical);
} // namespace fight

} // namespace dw4::engine
