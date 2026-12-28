// The torture mode (rollback_torture.hpp).
#include "rollback_torture.hpp"

#if defined(DW4_ROLLBACK)

#include "../rollback/state_arena.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <system_error>
#include <vector>

namespace dw4::game {

namespace {

constexpr std::uint32_t kMostEvery = 3600, kMostDepth = 20;
constexpr int kReports = 10; // (mismatches printed; the count goes on)

// splitmix64 over the seed, the frame and a stream: a trial can be made again
// from its line in the report, whatever ran before it, and none of the game's
// own generators moves.
class Random {
public:
    Random(std::uint64_t seed, std::uint64_t frame, std::uint64_t stream) : state_(seed) {
        state_ = next() ^ frame;
        state_ = next() ^ stream;
    }
    std::uint64_t next() {
        std::uint64_t z = (state_ += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    std::uint32_t below(std::uint32_t n) { return std::uint32_t(next() % n); }

private:
    std::uint64_t state_;
};

// The generator's streams of one trial.
constexpr std::uint64_t kDepthStream = 0, kHabitStream = 1, kStepStream = 16;

// What a member does in one trial.
struct Habit {
    enum Kind { walk, wild, weapons, menu } kind = walk;
    float angle = 0, turn = 0, speed = 0; // (walk: radians, radians per step, 0..1)
    std::uint32_t offset = 0;             // (where in its list of presses a menu starts)
};

Habit habit_of(const TortureOptions& options, std::uint64_t frame, int slot) {
    Random random(options.seed, frame, kHabitStream + std::uint64_t(slot));
    Habit habit;
    const std::uint32_t pick = random.below(8);
    habit.kind = pick < 4 ? Habit::walk : pick < 6 ? Habit::wild : pick == 6 ? Habit::weapons : Habit::menu;
    habit.angle = float(random.below(628)) / 100.0f;
    habit.turn = (float(random.below(61)) - 30.0f) / 100.0f;
    habit.speed = float(3 + random.below(6)) / 8.0f;
    habit.offset = random.below(8);
    return habit;
}

// (The units a GameCube stick has.)
PadStick stick(float x, float y) { return {std::round(x * 74.0f) / 74.0f, std::round(y * 74.0f) / 74.0f}; }

PadSample made_up_pad(const TortureOptions& options, std::uint64_t frame, int slot, const Habit& habit, std::uint32_t step) {
    PadSample pad;
    pad.connected = true;
    // A press lasts two steps, so that the second one is a held button.
    Random random(options.seed, frame, kStepStream + std::uint64_t(step / 2) * 4 + std::uint64_t(slot));
    const auto press = [&](std::uint32_t button, std::uint32_t one_in) {
        if (random.below(one_in) == 0) pad.buttons |= button;
    };
    const auto fight = [&] {
        press(pad_button::a, 3);
        press(pad_button::x, 5);
        press(pad_button::b, 8);
        press(pad_button::y, 10);
        press(pad_button::r, 10);
        press(pad_button::l, 10);
        press(pad_button::z, 12);
    };
    switch (habit.kind) {
    case Habit::walk: {
        const float angle = habit.angle + habit.turn * float(step);
        pad.left = stick(std::cos(angle) * habit.speed, std::sin(angle) * habit.speed);
        fight();
        break;
    }
    case Habit::wild: {
        const float x = float(random.below(149)) / 74.0f - 1.0f, y = float(random.below(149)) / 74.0f - 1.0f;
        pad.left = stick(x, y);
        fight();
        press(pad_button::left, 6);
        press(pad_button::right, 6);
        break;
    }
    case Habit::weapons:
        // The D-pad cycles the weapon in hand: a new model and at times a package.
        if (step % 4 < 2) pad.buttons |= (step / 4 + habit.offset) % 3 ? pad_button::right : pad_button::left;
        break;
    case Habit::menu: {
        // START, then a walk through whatever it has opened.
        static constexpr std::uint32_t kKeys[] = {pad_button::a, pad_button::down, pad_button::a, pad_button::b,
                                                  pad_button::up, pad_button::right, pad_button::a, pad_button::b};
        if (step < 2) pad.buttons |= pad_button::start;
        else if (step % 4 < 2) pad.buttons |= kKeys[(step / 4 + habit.offset) % std::size(kKeys)];
        break;
    }
    }
    return pad;
}

// Whether a memory card request is on its way. Its end writes the card, which
// no restore takes back (docs/ROLLBACK_D1.md, D4). Only SAVEUTILITY starts one,
// and it takes many updates of simulated card time from the request to the
// write, so a look after every step comes long before it. (The question goes
// past the messenger, whose message objects belong to the state; ISBUSY reads.)
bool card_busy(engine::Engine& engine) {
    for (const auto& row : engine.messenger().rows()) {
        if (row.category != "SAVEUTILITY" || !row.recipient || !row.recipient->manager) continue;
        engine::Packet answer;
        if (!row.recipient->manager->command(engine, *row.recipient, "ISBUSY", answer) || answer.boolean(0)) return true;
    }
    return false;
}

// A stage change is asked for or a stage loads.
bool between_stages(const engine::Engine& engine) { return engine.pending_stage() || engine.loading(); }

std::string pad_text(const PadSample& pad) {
    if (!pad.connected) return "-";
    char text[64];
    std::snprintf(text, sizeof(text), "%.2f,%.2f,%04x", double(pad.left.x), double(pad.left.y), unsigned(pad.buttons));
    return text;
}

template <class T> bool number(std::string_view text, T& value) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc() && end == text.data() + text.size() && !text.empty();
}

} // namespace

std::optional<TortureOptions> TortureOptions::parse(std::string_view text) {
    TortureOptions options;
    std::string_view parts[3];
    std::size_t n = 0;
    for (;;) {
        const auto colon = text.find(':');
        if (n == std::size(parts)) return std::nullopt;
        parts[n++] = text.substr(0, colon);
        if (colon == std::string_view::npos) break;
        text = text.substr(colon + 1);
    }
    if (!number(parts[0], options.seed)) return std::nullopt;
    if (n > 1 && (!number(parts[1], options.every) || options.every < 1 || options.every > kMostEvery)) return std::nullopt;
    if (n > 2 && (!number(parts[2], options.depth) || options.depth < 1 || options.depth > kMostDepth)) return std::nullopt;
    return options;
}

struct RollbackTorture::State {
    TortureOptions options;
    TortureCounts counts;

    void report(std::uint64_t frame, std::uint32_t wanted, std::uint64_t before, std::uint64_t after, std::size_t differing, const std::vector<std::uint32_t>& pages,
                const std::vector<std::array<PadSample, 4>>& pads) const {
        std::string text;
        for (const auto page : pages) {
            if (text.size() > 80) {
                text += " ...";
                break;
            }
            text += " " + std::to_string(page);
        }
        std::fprintf(stderr, "rollback torture: MISMATCH at frame %llu, seed %llu, %zu of %u steps: net fingerprint %016llx, after the restore %016llx; %zu pages unlike the shadow%s%s\n",
                     static_cast<unsigned long long>(frame), static_cast<unsigned long long>(options.seed), pads.size(), unsigned(wanted),
                     static_cast<unsigned long long>(before), static_cast<unsigned long long>(after), differing, text.empty() ? "" : ":", text.c_str());
        for (std::size_t k = 0; k < pads.size(); ++k)
            std::fprintf(stderr, "rollback torture:   step %zu pads (stick x,y,buttons): %s | %s | %s | %s\n", k, pad_text(pads[k][0]).c_str(), pad_text(pads[k][1]).c_str(),
                         pad_text(pads[k][2]).c_str(), pad_text(pads[k][3]).c_str());
    }
};

RollbackTorture::RollbackTorture(const TortureOptions& options) : state_(std::make_unique<State>()) {
    state_->options = options;
    state_->options.every = std::clamp(options.every, 1u, kMostEvery);
    state_->options.depth = std::clamp(options.depth, 1u, kMostDepth);
}

RollbackTorture::~RollbackTorture() = default;

std::unique_ptr<RollbackTorture> RollbackTorture::from_environment(const EngineHome& home) {
    const char* text = std::getenv("DW4_ROLLBACK_TORTURE");
    if (!text || !*text) return nullptr;
    const auto options = TortureOptions::parse(text);
    if (!options) {
        std::fprintf(stderr, "rollback torture: DW4_ROLLBACK_TORTURE is not SEED[:EVERY[:DEPTH]] (EVERY 1 to %u, DEPTH 1 to %u); it is off\n", unsigned(kMostEvery),
                     unsigned(kMostDepth));
        return nullptr;
    }
    if (!home.enabled()) {
        std::fputs("rollback torture: there is no arena (DW4_ROLLBACK=1); it is off\n", stderr);
        return nullptr;
    }
    return std::make_unique<RollbackTorture>(*options);
}

bool RollbackTorture::after_step(EngineHome& home) {
    if (!home.has_engine() || !home.in_arena() || !home.confirmed()) return true;
    engine::Engine& engine = home.engine();
    const engine::OnlineRules& rules = engine.online();
    if (!rules.enabled || engine.replay()) return true;
    const TortureOptions& options = state_->options;
    TortureCounts& counts = state_->counts;
    const std::uint64_t frame = engine.frame();
    if (frame % options.every != 0) return true;
    if (!(engine.state_safe() || between_stages(engine)) || card_busy(engine)) {
        ++counts.skipped;
        return true;
    }

    home.commit();
    const std::uint64_t before = engine.net_fingerprint();
    const std::uint32_t depth = 1 + Random(options.seed, frame, kDepthStream).below(options.depth);
    const std::uint8_t present = rules.present;
    std::array<Habit, 4> habits;
    for (int s = 0; s < 4; ++s) habits[std::size_t(s)] = habit_of(options, frame, s);
    std::vector<std::array<PadSample, 4>> pads;

    ++counts.trials;
    bool over_load = between_stages(engine);
    home.predict();
    for (std::uint32_t k = 0; k < depth; ++k) {
        std::array<PadSample, 4>& now = pads.emplace_back();
        for (int s = 0; s < 4; ++s)
            if (present & (1u << s)) now[std::size_t(s)] = made_up_pad(options, frame, s, habits[std::size_t(s)], k);
        engine.step(now);
        ++counts.steps;
        over_load = over_load || between_stages(engine);
        // (The end of a card request would write the card.)
        if (card_busy(engine)) {
            ++counts.cut_short;
            break;
        }
        if (engine.held() || !engine.presenting()) continue;
        if (k % 3 == 2) {
            // Lists of its own, gone before the restore: their items point into the state.
            std::vector<engine::DrawItem> items;
            engine::ShadowFrame shadow;
            engine::FrameCamera camera;
            engine::Vec4f clear{};
            engine.render(items, camera, clear, &shadow);
            ++counts.pictures;
        } else {
            engine.traverse_scene();
        }
    }
    home.restore();
    counts.over_loads += over_load;

    // The pages first: what follows may write some, for the next commit.
    std::vector<std::uint32_t> pages;
    const std::size_t differing = home.arena()->differing_pages(&pages);
    const std::uint64_t after = engine.net_fingerprint();
    if (after == before && differing == 0 && engine.frame() == frame) return true;
    if (++counts.mismatches <= std::uint64_t(kReports)) state_->report(frame, depth, before, after, differing, pages, pads);
    return false;
}

const TortureCounts& RollbackTorture::counts() const { return state_->counts; }

std::string RollbackTorture::summary() const {
    const TortureCounts& c = state_->counts;
    const TortureOptions& o = state_->options;
    return "torture " + std::to_string(o.seed) + ":" + std::to_string(o.every) + ":" + std::to_string(o.depth) + ": trials " + std::to_string(c.trials) + ", over loads " + std::to_string(c.over_loads) + ", steps " +
           std::to_string(c.steps) + ", pictures " + std::to_string(c.pictures) + ", skipped " + std::to_string(c.skipped) + ", cut short " + std::to_string(c.cut_short) +
           ", mismatches " + std::to_string(c.mismatches);
}

} // namespace dw4::game

#endif
