// Host audio with corrections: synthetic ADX (no game data) and a real
// SNDF sequence when a read-only test disc is available.
#include "dw4/engine/effect_lane.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/sound_store.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
using namespace dw4;
using namespace dw4::engine;
using Cue = EffectLane::Cue;
using Frame = EffectLane::Frame;

int checks{};
void check(bool ok, const char* text) {
    if (!ok) throw std::runtime_error(text);
    ++checks;
}

// An endless stereo test signal. Each block has a low ADPCM scale.
std::unique_ptr<adx::File> noise() {
    auto file = std::make_unique<adx::File>();
    constexpr std::size_t blocks = 64;
    auto& d = file->bytes;
    d.resize(64 + blocks * 36);
    const auto put16 = [&](std::size_t at, unsigned v) { d[at] = std::uint8_t(v >> 8); d[at + 1] = std::uint8_t(v); };
    const auto put32 = [&](std::size_t at, unsigned v) { put16(at, v >> 16); put16(at + 2, v); };
    put16(0, 0x8000);
    put16(2, 60);
    d[4] = 3, d[5] = 18, d[6] = 4, d[7] = 2;
    put32(8, 44100);
    put32(12, blocks * 32);
    put16(16, 500);
    d[18] = 4;
    put32(0x24, 1);
    put32(0x28, 64);
    put32(0x30, blocks * 32 - 11);
    std::memcpy(&d[58], "(c)CRI", 6);
    std::uint32_t random = 17;
    for (std::size_t i = 64; i < d.size(); i += 18) {
        d[i + 1] = 0x3f;
        for (std::size_t k = 2; k < 18; ++k)
            d[i + k] = std::uint8_t((random = random * 1103515245u + 12345u) >> 16);
    }
    return file;
}

Cue cry(adx::FileRef file, std::uint64_t serial, int owner = -1) {
    Cue cue;
    cue.file = "[3.14]";
    cue.serial = serial;
    cue.owner = owner;
    cue.stream = file;
    return cue;
}

using Samples = std::vector<std::int16_t>;
bool loud(const Samples& samples) { return std::ranges::any_of(samples, [](auto s) { return s != 0; }); }

struct Ear {
    SoundOutput output;
    SoundOutput::Input input;
    explicit Ear(EffectLane* lane) {
        input.effects = lane;
        input.step.fresh = std::make_shared<SoundStep::Fresh>();
    }
    void open(std::size_t channel, adx::FileRef file, std::uint64_t serial) {
        output.open(channel, file);
        input.step.streams[channel] = {serial, "cry", file, 0, true, 0, -1, 3};
    }
    Samples pull(std::size_t frames = 1200) {
        Samples result(2 * frames);
        output.render(input, result.data(), frames);
        return result;
    }
};

void unchanged(adx::FileRef file) {
    EffectLane lane;
    Ear normal(nullptr), idle(&lane);
    for (std::size_t ch = 0; ch < 6; ++ch) {
        normal.open(ch, file, ch + 1);
        idle.open(ch, file, ch + 1);
    }
    for (std::uint32_t t = 0; t < 12; ++t) {
        lane.confirm(Frame{6, 1.0f, {cry(file, 6)}}, t);
        const auto n = t % 3 == 0 ? 13 : 801;
        check(normal.pull(n) == idle.pull(n), "depth zero changed the samples");
    }
    check(!lane.active() && !lane.counts().starts, "depth zero started a host effect");
    for (std::size_t ch = 0; ch < 6; ++ch)
        check(normal.output.position(ch) == idle.output.position(ch) && normal.output.position(ch), "depth zero changed a position");
}

void once(adx::FileRef file) {
    EffectLane actual, reference;
    Ear a(&actual), b(&reference);
    for (auto* lane : {&actual, &reference}) {
        lane->begin_preview(0);
        lane->predict(Frame{1, 1.0f, {cry(file, 1)}}, 42);
    }
    const auto early = a.pull();
    check(loud(early) && early == b.pull(), "stream did not start before confirmation");
    actual.begin_preview(0);
    actual.predict(Frame{8, 1.0f, {cry(file, 8)}}, 42);
    actual.begin_preview(0);
    actual.predict(Frame{9, 1.0f, {cry(file, 9)}}, 41);
    check(actual.counts().starts == 1 && actual.counts().repeated == 2, "repeated preview retriggered the cry");
    const auto truth = Frame{77, 1.0f, {cry(file, 77)}};
    actual.confirm(truth, 40);
    reference.confirm(truth, 40);
    check(actual.counts().suppressed == 1 && actual.counts().matched == 1, "two-tick correction missed the key");
    a.open(2, file, 77);
    for (int i = 0; i < 10; ++i) {
        const auto frames = i & 1 ? 237 : 801;
        check(a.pull(frames) == b.pull(frames), "a repeated or confirmed start altered early playback");
    }
    check(a.output.position(2) > 4000, "silencing the later copy stopped the raw decoder");
    actual.begin_preview(77);
    actual.predict(Frame{77, 1.0f, {}}, 44);
    // A wrongly predicted stop of an already matched loop must not close
    // both paths. The actual held handle alone decides when to stop it.
    check(a.pull(3000) == b.pull(3000), "a guessed stop killed a confirmed loop");
    actual.confirm(Frame{77, 1.0f, {}}, 43);
    reference.confirm(Frame{77, 1.0f, {}}, 43);
    (void)b.pull(3000);
    check(!loud(b.pull()), "a confirmed stop left an early loop playing");
}

void separation(adx::FileRef file) {
    // A deliberately colliding serial on a fresh output in each case.
    // Once the early effect has stopped, only this channel is audible.
    for (unsigned ch = 0; ch < 3; ++ch) {
        EffectLane lane;
        Ear ear(&lane);
        lane.begin_preview(0);
        lane.predict(Frame{1, 1.0f, {cry(file, 1)}}, 42);
        check(loud(ear.pull()), "no early sound in channel test");
        lane.confirm(Frame{2, 1.0f, {cry(file, 2)}}, 42);
        lane.confirm(Frame{2, 1.0f, {}}, 43);
        (void)ear.pull(3000);
        check(!loud(ear.pull()), "a called-off preview is still playing");
        if (ch < 2) {
            ear.open(ch, file, 2);
        } else {
            ear.output.open_movie(file->bytes);
            ear.input.movie_present = true;
            ear.input.step.movie.serial = 2;
            ear.input.step.movie.sound.on = true;
        }
        check(loud(ear.pull()), "a replacement muted music, ambience or a movie");
    }
}

void quiet(adx::FileRef file) {
    for (unsigned mode = 0; mode < 3; ++mode) {
        EffectLane lane;
        Ear ear(&lane);
        auto cue = cry(file, 1);
        cue.wanted = mode != 0;
        cue.paused = mode == 1;
        if (mode == 2) cue.volume = -999;
        lane.begin_preview(0);
        lane.predict(Frame{1, 1.0f, {cue}}, 0xffffffffu);
        check(!loud(ear.pull()), "a distant, paused or muted prediction made sound");
        lane.confirm(Frame{2, 1.0f, {cry(file, 2)}}, 0);
        check(lane.counts().matched == 1 && !lane.counts().suppressed, "a silent guess suppressed a start at tick wrap");
        ear.open(2, file, 2);
        check(loud(ear.pull()), "the confirmed sound was lost at tick wrap");
    }
}

void corrections(adx::FileRef file) {
    EffectLane lane;
    Ear ear(&lane);
    lane.begin_preview(0);
    lane.predict(Frame{1, 1.0f, {cry(file, 1)}}, 7);
    check(loud(ear.pull()), "correction test has no sound");
    lane.confirm(Frame{}, 7);
    check(loud(ear.pull(400)), "a missing effect was cut without fading");
    (void)ear.pull(1800);
    check(!loud(ear.pull()), "a missing effect survived its fade");
    lane.confirm(Frame{}, 9);
    check(!lane.active() && lane.counts().missed == 1, "a missing key did not retire");

    lane.reset();
    lane.begin_preview(0);
    lane.predict(Frame{1, 1.0f, {cry(file, 1)}}, 8);
    lane.confirm(Frame{4, 1.0f, {cry(file, 4)}}, 8);
    check(!lane.counts().suppressed && !lane.active(), "no audio pull: a silent prediction swallowed the real start");
    ear.open(5, file, 4);
    check(loud(ear.pull()), "ordinary output did not play the fallback");

    lane.reset();
    lane.begin_preview(0);
    lane.predict(Frame{3, 1.0f, {cry(file, 1), cry(file, 2), cry(file, 3, 1)}}, 12);
    lane.begin_preview(0);
    lane.predict(Frame{6, 1.0f, {cry(file, 4, 1), cry(file, 5), cry(file, 6)}}, 13);
    check(lane.counts().starts == 3 && lane.counts().repeated == 3, "owner or same-tick ordinal lost");
    lane.begin_preview(0);
    lane.predict(Frame{1, 1.0f, {cry(file, 1)}}, 15);
    check(lane.counts().starts == 4, "a chain walked farther than two ticks");
    lane.reset();

    Frame burst;
    for (unsigned i = 1; i <= 49; ++i) burst.held.push_back(cry(file, ++burst.serial));
    lane.begin_preview(0);
    lane.predict(burst, 85);
    check(lane.active() == 48 && lane.counts().overflow == 1, "a burst exceeded the host play limit");
    lane.reset();
    check(!lane.active() && adx_store().counts().pinned == 0, "reset kept a file pinned");
}

void pins(adx::FileRef file, StoreClient client) {
    EffectLane lane;
    Ear ear(&lane);
    lane.begin_preview(0);
    lane.predict(Frame{1, 1.0f, {cry(file, 1)}}, 100);
    const auto sweep = [&] { adx_store().sweep(client, [](auto) {}, SweepRule::at_once, [] {}); };
    sweep();
    check(adx_store().counts().pinned == 1 && loud(ear.pull()), "prediction lost its only file in a sweep");
    lane.reset();
    sweep();
    check(!adx_store().counts().entries, "file survived reset and sweep");
}

void streams() {
    StoreMembership engine;
    StoreError error;
    const auto file = adx_store().acquire(engine.client(), SourceKey{SourceKind::archive, 1, 0, 7}, noise, error);
    check(bool(file), "no synthetic stream");
    unchanged(file);
    once(file);
    separation(file);
    quiet(file);
    corrections(file);
    pins(file, engine.client());
}

// An actual stage-bank one-shot. Feed the same start as preview and truth.
// No synthetic sounds in the game and no edits to an installed profile.
void effects(const std::filesystem::path& data) {
    auto engine = std::make_unique<Engine>(data);
    engine->set_card_root(std::filesystem::temp_directory_path() / "dw4_effect_lane_tests_cards");
    auto* system = engine->get<GameSystem>();
    system->direct_start = true;
    system->players[0].joined = true;
    system->players[0].digimon = "p_agumon";
    engine->request_stage("stag0101");
    auto* sound = engine->get<SoundManager>();
    Samples samples(1602);
    for (int i = 0; i < 400; ++i) {
        engine->step({});
        if (!engine->held()) engine->traverse_scene();
        sound->render(samples.data(), samples.size() / 2);
    }
    check(engine->stage_active() && !engine->loading(), "no real stage");
    EffectLane lane;
    lane.begin_preview(*engine);
    int type = 0;
    const auto serial = sound->play_model_sound(*engine, "z01_lift01", type);
    check(serial != 0, "could not start the lift");
    const auto before = engine->net_fingerprint();
    lane.predict(*engine, 500);
    check(lane.counts().starts == 1 && bank_store().counts().pinned, "no early voice from the stage bank");
    Ear ear(&lane);
    check(loud(ear.pull(4800)), "the early driver emitted no samples");
    check(engine->net_fingerprint() == before, "the host changed the game driver");
    lane.confirm(*engine, 500);
    check(lane.counts().suppressed == 1, "the confirmed lift was not replaced");
    sound->keep_output_sounds(true);
    bool replaced = false;
    for (int i = 0; i < 10; ++i) {
        engine->step({});
        lane.confirm(*engine, std::uint32_t(501 + i));
        sound->render(samples.data(), samples.size() / 2, &lane);
        for (const auto& note : sound->take_output_sounds())
            if (note.serial == serial) {
                check(!note.heard, "the confirmed voice played twice");
                replaced = true;
            }
    }
    check(replaced, "the confirmed driver never reached the tested voice");
    lane.reset();
    check(!bank_store().counts().pinned, "a bank survived reset");
}
} // namespace

int main(int argc, char** argv) {
    try {
        streams();
        std::filesystem::path data;
        if (argc > 1) data = argv[1];
        if (data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
        if (!data.empty() && std::filesystem::exists(data)) effects(data);
        else std::cout << "rollback effect: no test disc, skipped stage bank\n";
        std::cout << "rollback effect: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "rollback effect FAILED: " << e.what() << '\n';
        return 1;
    }
}
