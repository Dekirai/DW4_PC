#include "gestures.hpp"

#include "address_key.hpp"
#include "gesture_pose.hpp"
#include "ghost_figures.hpp"
#include "overhead_labels.hpp"

#include "dw4/engine/actor.hpp"
#include "dw4/engine/extra_forms.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <set>
#include <span>
#include <string_view>
#include <utility>

namespace dw4::game {
namespace {
// While a form's package is not there yet (or cannot be read) the lengths of
// its clips are unknown and nothing of the gesture shows, but its clock runs:
// one that ends by itself then lasts this long (the longest of the table takes
// 2.8 seconds), getting up this long.
constexpr int kUnknownFrames = 180, kUnknownUpFrames = 30;
// A picture older than this many steps is no source for a blend any more.
constexpr std::int64_t kRecentPicture = 8;
// Poses of the floor curves worked out a picture (GestureForm::prepare_floor).
constexpr int kFloorPoses = 2;

// The figure stands under its player's control: only then a gesture starts,
// and only while it stays so a gesture goes on.
bool stands(const GestureStanding& s) {
    return s.present && s.alive && s.control && !s.panel && s.sequence == "SQ_WAIT";
}

// What the step between two looks means for a gesture (the end is the
// simulation's, so in a field it comes at the same tick on every machine).
enum class Verdict {
    goes_on, // also while the figure is pushed or carried: it rides along
    blend,   // into the walk, a talk, a scene, a window, a panel; another weapon in the hand
    cut,     // at once, so that a fight stays readable; a figure that is gone or another one
};
Verdict verdict(const GestureStanding& before, const GestureStanding& now) {
    if (!now.present || now.life != before.life || now.species != before.species || !now.alive) return Verdict::cut;
    const bool walks = now.sequence == "SQ_WALK";
    if (!walks && now.sequence != "SQ_WAIT") return Verdict::cut; // attack, guard, jump, fall, item, technique, hit, status, defeat
    // (The serial: a short walk between two looks, back in SQ_WAIT already.
    // The weapon by its own: a change with the D-pad starts no sequence.)
    if (walks || now.serial != before.serial || now.panel || !now.control || now.weapon != before.weapon) return Verdict::blend;
    return Verdict::goes_on;
}

bool idle_clip(std::string_view clip) { return clip.size() == 5 && clip.substr(0, 4) == "wait"; }
} // namespace

GestureStanding gesture_standing(engine::Engine& engine, int slot) {
    GestureStanding s;
    s.frame = engine.frame();
    if (const auto* snapshot = engine.stage_snapshot()) s.load = snapshot->serial;
    const auto* sys = engine.get<engine::GameSystem>();
    const auto* models = engine.get<engine::ModelCtrlManager>();
    if (slot < 0 || slot > 3 || !sys || !models) return s;
    const auto& player = sys->players[std::size_t(slot)];
    s.weapon = player.weapons[0];
    const auto* ram = models->player(slot); // (a generated one only)
    s.species = label_species(ram ? std::string_view(ram->info_name) : std::string_view(), player.digimon,
                              player.stats.ready ? player.stats.species : -1);
    if (!ram || !ram->node) return s;
    s.sequence = ram->seq_name;
    s.serial = ram->sequence_serial;
    s.life = ram->life;
    s.panel = ram->panel_open;
    s.alive = ram->hp > 0 && player.hp > 0;
    const auto* actions = engine.get<engine::ActionManager>();
    s.present = player.joined && ram->generated && (!actions || actions->drawn(ram->node)) && engine.stage_active() && !engine.loading() &&
                engine.presenting() && !engine.rebooting();
    if (actions)
        if (const auto* action = actions->find(player.digimon, slot)) s.idle_clip = action->motion.clip;
    // A talk, a scene, a window or a question of this player, or one of
    // everybody (offline all of them are): he stands without his control.
    const auto* windows = engine.get<engine::SubWindowManager>();
    const auto& prompt = engine.exit_prompt();
    const bool asked = prompt.active && (prompt.asking == slot || prompt.owner == slot);
    s.control = ram->control_enabled && engine.pad_input_enabled() && !engine.own_input_held(slot) && !engine.own_window_open(slot) &&
                !engine.own_scene_running(slot) && !(windows && windows->shared_window_open()) && engine.demo().running_for(slot) == 0 && !asked;
    return s;
}

bool gesture_wheel_allowed(const GestureStanding& s) {
    return s.present && s.alive && s.control && !s.panel && (s.sequence == "SQ_WAIT" || s.sequence == "SQ_WALK");
}

struct Gestures::Impl {
    explicit Impl(GhostFigures& loader) : figures(loader) {}

    // A gesture asked for on this machine: it waits for the figure to stand.
    struct Request {
        int id = 0;
        int waited = 0;
        bool paid = false; // it took a token of the bucket (given back when nothing comes of it)
    };
    // One that was announced (GesturePlace::lead): it starts at that clock.
    struct Start {
        int id = 0;
        std::int64_t at = 0;
    };
    struct Remote {
        GestureMessage message;
        bool seen = false; // a step looked at it already
    };
    // The way back to the simulation's pose. `weight` was the gesture's before it.
    struct End {
        std::int64_t from = 0;
        int frames = 0;
        float weight = 1;
        // (The first frame shows a part of the blend already; 0: it is done.)
        float at(std::int64_t clock) const {
            return frames > 0 ? weight * std::clamp(1.0f - float(clock - from + 1) / float(frames), 0.0f, 1.0f) : 0.0f;
        }
        std::int64_t left(std::int64_t clock) const { return from + frames - clock; }
    };
    // All times are the slot's own clock, which counts the steps looked at:
    // the messages' ticks may be numbered otherwise from one visit to the next.
    struct Run {
        const GestureRow* row{};
        int species = -1;
        char weapon_class = 0; // 0: not known yet
        bool local = false;
        std::int64_t start = 0;
        std::uint64_t told = 0;           // a member's: its message's tick
        std::optional<std::int64_t> up;   // it gets up since then
        std::optional<std::int64_t> late; // it came into the picture in its middle then
        std::optional<End> end;
        bool pictured = false;
        std::vector<engine::Mat4> from; // the picture before it, when it took the place of another gesture
        char letter() const { return weapon_class ? weapon_class : 'D'; }
        GestureSpot spot(std::int64_t clock) const {
            const float in = late ? std::min(1.0f, float(clock - *late + 1) / float(kGestureLateBlend)) : 1.0f;
            return {row->id, letter(), double(up.value_or(clock) - start), up ? double(clock - *up) : -1.0,
                    in * (end ? end->at(clock) : 1.0f)};
        }
    };
    struct Slot {
        std::optional<GestureStanding> last; // the last step's look
        std::uint64_t tick = 0;              // ... and its tick
        std::int64_t clock = 0;
        // The tick at which the present standing began (stands() without a
        // break). 0: the figure stood when it was seen for the first time
        // after a join, a loaded state or a jump: what was before is unknown
        // and does not count, so a joiner sees who dances already.
        std::uint64_t since = 0;
        bool unknown = true; // not seen present since the join or the jump
        bool standing = false;
        char weapon_class = 0; // the idle clip's; 0: none seen since the weapon or the form changed
        std::optional<Request> request;
        std::optional<Start> start;
        std::optional<Remote> remote; // the newest message
        bool stop = false;            // asked for since the last step
        std::optional<Run> run;
        std::uint32_t starts = 0;
        GesturePicture picture;
        std::optional<std::int64_t> picture_at; // the clock `picture` was made at
        std::vector<engine::Mat4> present;
    };
    // Which picture `picture` is.
    struct Key {
        AddressKey engine;
        std::uint64_t steps{}, load{};
        std::int64_t time{};
        bool operator==(const Key&) const = default;
    };

    GhostFigures& figures;
    GesturePlace place;
    std::array<Slot, 4> slots;
    std::vector<GestureMessage> outgoing;
    std::optional<std::string> note;
    std::uint64_t steps = 0;
    // The bucket: `tokens` at `filled_at`.
    double tokens = kBurst, filled_at = 0;
    std::optional<Key> key;
    engine::PictureOverrides picture;
    std::set<int> floors; // forms whose floor curves are done

    bool is_local(int slot) const { return (place.local & (1u << slot)) != 0; }
    bool is_visible(int slot) const { return is_local(slot) || place.show_others; }

    double tokens_at(double now) const { return std::min(double(kBurst), tokens + std::max(0.0, now - filled_at) / kRefillSeconds); }
    double wait_left(double now) const {
        const double have = tokens_at(now);
        // (A hair under one is one: the seconds are sums of fractions.)
        return !place.limited || have > 1.0 - 1e-6 ? 0.0 : (1.0 - have) * kRefillSeconds;
    }
    void take_token(double now) {
        tokens = std::max(0.0, tokens_at(now) - 1.0);
        filled_at = std::max(filled_at, now);
    }
    void drop_request(Slot& s) {
        if (s.request && s.request->paid) tokens = std::min(double(kBurst), tokens + 1.0);
        s.request.reset();
    }

    void tell_stop(int slot, int id, std::uint64_t tick) { outgoing.push_back({slot, GestureOp::stop, id, tick}); }
    // Before a gesture of this machine ends or goes: the others (and the relay,
    // which keeps a staying one for whoever joins) hear of it, for whatever
    // reason it ends. Not when a new start is announced already: that message
    // took its place, and the newest one of a slot counts.
    void tell_end(int slot, std::uint64_t tick) {
        const auto& s = slots[std::size_t(slot)];
        if (s.run && s.run->local && s.run->row->stays && !s.run->up && !s.run->end && !s.start) tell_stop(slot, s.run->row->id, tick);
    }
    void drop_run(Slot& s) {
        s.run.reset();
        s.picture_at.reset();
    }

    void begin(int slot, const GestureRow& row, std::int64_t at, bool local) {
        auto& s = slots[std::size_t(slot)];
        Run run;
        run.row = &row;
        run.species = s.last ? s.last->species : -1;
        run.weapon_class = s.weapon_class;
        run.local = local;
        run.start = at;
        if (at < s.clock) run.late = s.clock;
        // One gesture into the other: what the last picture showed is where
        // the new one's first blend comes from. (The pose stays, it may be in
        // the host's hands until the next overrides().)
        if (s.run && s.picture_at && s.clock - *s.picture_at <= kRecentPicture) run.from = std::move(s.picture.locals);
        s.run = std::move(run);
        s.picture_at.reset();
        ++s.starts;
    }
    static void end_blend(Run& run, std::int64_t from, int frames) {
        const float weight = run.end ? run.end->at(from - 1) : 1.0f;
        run.end = End{from, frames, weight};
    }

    // The clock at which the run was over by itself (or was up again), once it is.
    std::optional<std::int64_t> over_at(const Run& run, std::int64_t clock) {
        if (run.species == engine::extra_forms::kuzuhamon && figures.has_extra()) {
            if (run.up) return maid_gesture_moment(run.spot(clock)).over ? std::optional(clock) : std::nullopt;
            if (run.row->stays) return std::nullopt;
            const auto end = run.start + maid_gesture_frames(run.row->id);
            return clock >= end ? std::optional(end) : std::nullopt;
        }
        auto* form = figures.gesture_form(run.species, run.row->id);
        if (form && !form->valid()) form = nullptr;
        const auto& shape = gesture_shape(*run.row, form ? form->species() : run.species, run.letter());
        const GestureClipKeys keys = [form](std::string_view clip) { return form ? form->keys(clip) : 0; };
        if (!run.up) {
            if (run.row->stays) return std::nullopt;
            const auto end = run.start + (form ? gesture_frames(shape, run.letter(), keys) : kUnknownFrames);
            return clock >= end ? std::optional(end) : std::nullopt;
        }
        if (shape.get_up.empty()) return run.up;
        if (!form) return clock - *run.up >= kUnknownUpFrames ? std::optional(clock) : std::nullopt;
        // (Asked for each step: one stopped while it falls is up sooner.)
        const auto moment = gesture_up_moment(shape, run.letter(), double(*run.up - run.start), double(clock - *run.up), keys);
        return moment.over ? std::optional(clock) : std::nullopt;
    }
    // The gesture of this message shows already and nothing ended it.
    static bool shows(const Slot& s, const GestureMessage& message) {
        return s.run && !s.run->local && !s.run->up && !s.run->end && int(s.run->row->id) == message.id && s.run->told == message.tick;
    }
    bool over_already(const GestureRow& row, const Slot& s, std::int64_t at) {
        Run run;
        run.row = &row;
        run.species = s.last ? s.last->species : -1;
        run.weapon_class = s.weapon_class;
        run.start = at;
        return over_at(run, s.clock).has_value();
    }

    void step(int slot, const GestureStanding& now, std::uint64_t tick);
    void draw(int slot, engine::Engine& engine, engine::ActionManager& actions, const engine::GameSystem& sys);
    void prepare_forms();
};

// One look at a slot's figure after a step.
void Gestures::Impl::step(int slot, const GestureStanding& now, std::uint64_t tick) {
    auto& s = slots[std::size_t(slot)];
    ++steps;
    ++s.clock;
    // A loaded state, a rebuilt engine or a stage load: nothing goes over from
    // before.
    const bool jump = s.last && now.frame != s.last->frame + 1;
    if (jump || (s.last && now.load != s.last->load)) {
        tell_end(slot, tick);
        if (s.start && find_gesture(s.start->id)->stays) tell_stop(slot, s.start->id, tick);
        s.start.reset();
        s.stop = false;
        drop_request(s);
        drop_run(s);
        s.standing = false;
        s.last.reset();
    }
    // Another numbering of the ticks (another visit), or a jump: a message
    // that was waiting for its tick is meaningless now, and since when the
    // figure stands is not known any more. (A message that no step has looked
    // at came since then and is for the new one: a joiner has it before his
    // first own step. Over a stage load a waiting one stays: its tick lies
    // behind the load.)
    const bool renumbered = jump || (s.last && (tick < s.tick || tick > s.tick + 1));
    if (renumbered) {
        if (s.remote && s.remote->seen) s.remote.reset();
        s.unknown = true;
    }
    s.tick = tick;
    const auto before = std::exchange(s.last, now);
    const Verdict change = before ? verdict(*before, now) : Verdict::goes_on;

    // The weapon's class, from the idle clip. (In the first steps of a stand
    // the combiner may still have the walk's. A weapon changed with the D-pad
    // while the figure stands starts no sequence: the simulated idle stays the
    // old weapon's until the next step he walks, on every machine, and the
    // gesture goes with it.)
    if (!before || before->weapon != now.weapon || before->species != now.species) s.weapon_class = 0;
    if (idle_clip(now.idle_clip)) s.weapon_class = gesture_weapon_class(now.idle_clip);

    const bool stands_now = stands(now);
    if (stands_now && (!s.standing || change != Verdict::goes_on || renumbered)) s.since = s.unknown ? 0 : tick;
    s.standing = stands_now;
    if (now.present) s.unknown = false;

    // 1. The simulation ends it.
    if (s.run && change != Verdict::goes_on) {
        tell_end(slot, tick);
        if (change == Verdict::cut) drop_run(s);
        // (A blend that is under way stays, unless it would take longer.)
        else if (!s.run->end || s.run->end->left(s.clock) > kGestureWalkBlend) end_blend(*s.run, s.clock, kGestureWalkBlend);
    }
    if (s.run && !s.run->weapon_class && change == Verdict::goes_on) s.run->weapon_class = s.weapon_class;

    // 2. Its player ends it.
    if (std::exchange(s.stop, false)) {
        int id = 0;
        if (s.start) {
            id = s.start->id;
            s.start.reset();
        }
        if (s.run && !s.run->end && !s.run->up) {
            id = s.run->row->id;
            s.run->up = s.clock;
        }
        if (id) tell_stop(slot, id, tick);
    }

    // 3. The newest message of a member, once its tick is there.
    if (s.remote) {
        s.remote->seen = true;
        if (const auto message = s.remote->message; tick >= message.tick) {
            s.remote.reset();
            const std::int64_t at = s.clock - std::int64_t(tick - message.tick);
            if (message.op == GestureOp::stop) {
                // (Whatever shows: the member's newest word is that nothing stays.)
                if (s.run && !s.run->end && !s.run->up) s.run->up = std::max(at, s.run->start);
            } else if (const auto* row = find_gesture(message.id); row && (!row->lobby || place.lobby) && stands_now && s.since <= message.tick &&
                                                                    !shows(s, message) && !over_already(*row, s, at)) {
                begin(slot, *row, at, false);
                s.run->told = message.tick;
            }
        }
    }

    // 4. The players of this machine. An announced start keeps to the rule the
    //    others go by: the figure stands at its tick, or nothing comes of it.
    if (s.start && s.clock >= s.start->at) {
        const auto* row = find_gesture(s.start->id);
        s.start.reset();
        if (stands_now) begin(slot, *row, s.clock, true);
        else if (row->stays) tell_stop(slot, row->id, tick);
    }
    if (s.request) {
        const auto* row = find_gesture(s.request->id);
        if (row->lobby && !place.lobby) {
            drop_request(s); // (he left the lobby with it)
        } else if (stands_now) {
            const int lead = std::max(0, place.lead);
            s.request.reset(); // (its token is spent now)
            // Only now the others hear of it: with the tick it starts at.
            outgoing.push_back({slot, row->stays ? GestureOp::stays : GestureOp::by_itself, int(row->id), tick + std::uint64_t(lead)});
            if (lead) s.start = Start{row->id, s.clock + lead};
            else begin(slot, *row, s.clock, true);
        } else if (++s.request->waited >= kRequestSteps) {
            drop_request(s);
            note = "Stand still to use a gesture.";
        }
    }

    // 5. Over by itself (or up again): back to the idle.
    if (s.run && !s.run->end)
        if (const auto end = over_at(*s.run, s.clock)) end_blend(*s.run, *end, kGestureEndBlend);
    if (s.run && s.run->end && s.run->end->at(s.clock) <= 0.0f) drop_run(s);
}

// The slot's pose in this picture, into `picture`.
void Gestures::Impl::draw(int slot, engine::Engine& engine, engine::ActionManager& actions, const engine::GameSystem& sys) {
    auto& s = slots[std::size_t(slot)];
    if (!s.run || !is_visible(slot)) return;
    auto& run = *s.run;
    if (run.species == engine::extra_forms::kuzuhamon && figures.has_extra()) {
        run.pictured = true; // ExtraFormView samples the pack from extra_poses().
        return;
    }
    if (!run.pictured && run.end) return; // (its form came too late: it was never seen)
    auto* form = figures.gesture_form(run.species, run.row->id);
    if (!form || !form->valid()) return; // (still loading: the engine's pose stays, the clock runs)
    // The figure's own skeleton: in the towns the m_ model's, with three or
    // four players the q_ model's.
    const auto* ram = actions.find(sys.players[std::size_t(slot)].digimon, slot);
    if (!ram || !ram->database) return;
    const auto actor = std::find_if(ram->actors.begin(), ram->actors.end(), [](const engine::Node* node) { return node != nullptr; });
    if (actor == ram->actors.end()) return;
    const auto* locals = actions.peek_locals(**actor, engine.time(), engine.picture_cache());
    if (!locals) return;
    s.present = *locals; // (theirs only until the engine's next evaluation)

    if (!run.pictured && !run.late && s.clock - run.start > kGestureLateBlend) run.late = s.clock; // (its form came late)
    const float out = run.end ? run.end->at(s.clock) : 1.0f;
    auto spot = run.spot(s.clock);
    const float in = out > 0 ? spot.weight / out : 0;
    // While it fades in, one that took another's place comes from that one's
    // last picture; everything else from the figure's present pose.
    const auto& parts = gesture_shape(*run.row, form->species(), run.letter()).parts;
    if (in >= 1.0f && s.clock - run.start >= (parts.empty() ? 0 : parts.front().blend)) run.from.clear();
    const bool switching = !run.from.empty() && run.from.size() == s.present.size();
    if (switching) spot.weight = in;
    const auto& own = ram->database->skeleton();
    if (!gesture_picture(*form, spot, own, switching ? std::span<const engine::Mat4>(run.from) : std::span<const engine::Mat4>(s.present), s.picture))
        return;
    if (switching && out < 1.0f) {
        s.picture.locals = mix_locals(s.present, s.picture.locals, out);
        engine::pose_from_locals(own, s.picture.locals, s.picture.pose);
    }
    run.pictured = true;
    s.picture_at = s.clock;
    picture.poses[std::size_t(slot)] = &s.picture.pose;
    // The weapon is back in the hand as soon as the way back begins.
    if (run.row->weapon_hidden && !run.end)
        if (const auto* weapons = engine.get<engine::WeaponManager>()) weapons->picture_parts(slot, picture.hidden);
}

// Asks for the packages of every figure there is, so that a first gesture does
// not wait for one, and works on their floor curves: one form a picture, those
// that show a gesture first.
void Gestures::Impl::prepare_forms() {
    bool worked = false;
    for (const bool showing : {true, false})
        for (int slot = 0; slot < 4; ++slot) {
            const auto& s = slots[std::size_t(slot)];
            if (!s.last || !s.last->present || s.last->species < 0 || !is_visible(slot) || s.run.has_value() != showing) continue;
            const int species = s.last->species;
            auto* form = figures.gesture_form(species);
            if (!form || worked || floors.contains(species)) continue;
            worked = true;
            if (!form->valid() || form->prepare_floor(kFloorPoses)) floors.insert(species);
        }
}

Gestures::Gestures(GhostFigures& figures) : impl_(std::make_unique<Impl>(figures)) {}
Gestures::~Gestures() = default;

void Gestures::set_place(const GesturePlace& place) {
    if (impl_->place == place) return;
    if (impl_->place.access != place.access) {
        for (int i = 0; i < 4; ++i) {
            if (!impl_->is_local(i)) continue;
            auto& s = impl_->slots[std::size_t(i)];
            if (s.request && !find_gesture(s.request->id)->available(place.access)) impl_->drop_request(s);
            if ((s.start && !find_gesture(s.start->id)->available(place.access)) || (s.run && !s.run->row->available(place.access))) s.stop = true;
        }
    }
    impl_->place = place;
    impl_->key.reset(); // (who is shown may have changed)
}

GestureAnswer Gestures::request(int slot, int id, double now) {
    auto& d = *impl_;
    const auto* row = find_gesture(id);
    if (!row) return GestureAnswer::unknown;
    if (!row->available(d.place.access)) return GestureAnswer::locked;
    if (row->lobby && !d.place.lobby) return GestureAnswer::lobby_only;
    if (slot < 0 || slot > 3 || !d.is_local(slot)) return GestureAnswer::no_figure;
    auto& s = d.slots[std::size_t(slot)];
    if (row->stays && s.run && s.run->row == row && !s.run->end && !s.run->up && !s.start && !s.stop) {
        stop(slot);
        return GestureAnswer::stopped;
    }
    // The same one is on its way already: nothing new, no second token.
    if ((s.request && s.request->id == id) || (s.start && s.start->id == id)) return GestureAnswer::accepted;
    // (Another choice in place of one that still waits keeps that one's token.)
    bool paid = s.request && s.request->paid;
    if (d.place.limited && !paid) {
        if (d.wait_left(now) > 0) return GestureAnswer::wait;
        d.take_token(now);
        paid = true;
    }
    s.request = Impl::Request{id, 0, paid};
    return GestureAnswer::accepted;
}

void Gestures::stop(int slot) {
    auto& d = *impl_;
    if (slot < 0 || slot > 3 || !d.is_local(slot)) return;
    auto& s = d.slots[std::size_t(slot)];
    d.drop_request(s);
    if (s.start || (s.run && !s.run->end && !s.run->up)) s.stop = true; // (at the next step, with its tick)
}

double Gestures::wait_left(double now) const { return impl_->wait_left(now); }
std::optional<std::string> Gestures::take_note() { return std::exchange(impl_->note, std::nullopt); }
std::vector<GestureMessage> Gestures::take_outgoing() { return std::exchange(impl_->outgoing, {}); }

void Gestures::apply_remote(const GestureMessage& message) {
    auto& d = *impl_;
    if (message.slot < 0 || message.slot > 3 || d.is_local(message.slot)) return;
    switch (message.op) {
    case GestureOp::stop: break;
    case GestureOp::by_itself:
    case GestureOp::stays:
        if (const auto* row = find_gesture(message.id); !row || (row->extra() && (d.place.access == GestureAccess::local || message.op == GestureOp::stays))) return;
        break;
    default: return;
    }
    auto& waiting = d.slots[std::size_t(message.slot)].remote;
    if (!waiting || waiting->message != message) waiting = Impl::Remote{message, false};
}

void Gestures::after_step(engine::Engine& engine, std::uint64_t tick, double now) {
    for (int slot = 0; slot < 4; ++slot) step(slot, gesture_standing(engine, slot), tick, now);
}

void Gestures::step(int slot, const GestureStanding& standing, std::uint64_t tick, double now) {
    if (slot < 0 || slot > 3) return;
    auto& d = *impl_;
    // (The bucket fills here too, so that a token given back in this step
    // comes on top of what the time brought.)
    d.tokens = d.tokens_at(now);
    d.filled_at = std::max(d.filled_at, now);
    d.step(slot, standing, tick);
}

void Gestures::clear() {
    auto& d = *impl_;
    for (auto& s : d.slots) {
        const auto starts = s.starts; // (every start has another serial, also after this)
        s = Impl::Slot{};
        s.starts = starts;
    }
    d.outgoing.clear();
    d.note.reset();
    drop_picture();
}

const engine::PictureOverrides* Gestures::overrides(engine::Engine& engine) {
    auto& d = *impl_;
    const auto* snapshot = engine.stage_snapshot();
    const Impl::Key key{AddressKey(&engine), d.steps, snapshot ? snapshot->serial : 0, engine.time()};
    // The same step's picture again (a display above 60 Hz, a paused game):
    // the same poses.
    if (d.key != key) {
        d.key = key;
        d.picture.poses.fill(nullptr);
        d.picture.hidden.clear();
        d.prepare_forms();
        auto* actions = engine.get<engine::ActionManager>();
        const auto* sys = engine.get<engine::GameSystem>();
        if (actions && sys)
            for (int slot = 0; slot < 4; ++slot) d.draw(slot, engine, *actions, *sys);
    }
    return d.picture.any() ? &d.picture : nullptr;
}

std::array<GestureSpot, 4> Gestures::extra_poses() const {
    std::array<GestureSpot, 4> spots{};
    if (impl_->figures.has_extra())
        for (int i = 0; i < 4; ++i) {
            const auto& slot = impl_->slots[std::size_t(i)];
            if (slot.run && slot.run->species == engine::extra_forms::kuzuhamon && impl_->is_visible(i))
                spots[std::size_t(i)] = slot.run->spot(slot.clock);
        }
    return spots;
}

void Gestures::drop_picture() {
    auto& d = *impl_;
    d.key.reset();
    // Reset in place. Assigning a temporary also copies the inactive camera's
    // storage on MSVC, including old engine addresses from the stack. The
    // vectors must give up their buffers before the next arena restore.
    d.picture.poses.fill(nullptr);
    release_list(d.picture.hidden);
    d.picture.camera.reset();
    release_list(d.picture.eye_hidden);
    // The local matrices are our own. A change of gesture blends from them.
    for (auto& slot : d.slots) slot.picture.pose.skeleton = nullptr;
}

GestureShown Gestures::shown(int slot) const {
    if (slot < 0 || slot > 3 || !impl_->is_visible(slot)) return {};
    const auto& s = impl_->slots[std::size_t(slot)];
    if (!s.run || s.run->end) return {}; // (on the way back the figure is the game's again)
    return {s.run->row->id, s.run->up.has_value(), s.starts};
}

} // namespace dw4::game
