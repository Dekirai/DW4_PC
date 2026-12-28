#include "dw4/engine/effect_lane.hpp"

#include "dw4/disc_timing.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/sound_store.hpp"
#include "dw4/host_alloc.hpp"
#include "sound_effect_mix.hpp"

#include <algorithm>
#include <bit>
#include <map>
#include <utility>

namespace dw4::engine {
namespace {
using Cue = EffectLane::Cue;
using Frame = EffectLane::Frame;

// A prediction can move a sound by a tick or two. Never let a chain of
// corrections walk the key farther and farther away from the original.
constexpr int kTolerance = 2;
constexpr std::size_t kSlots = 48;
constexpr int kSequence = 4;
constexpr int kTail = 400; // two seconds on the 5 ms audio clock
std::int32_t distance(std::uint32_t a, std::uint32_t b) { return std::bit_cast<std::int32_t>(a - b); }

bool same(const Cue& a, const Cue& b) {
    return a.owner == b.owner && a.request == b.request && a.file == b.file;
}

// Each early play owns just its own decoder or one SNDF sequence. A stolen
// track or reused entry in the simulation must not take over a play from
// another pass. Destruction order matters: release readers before the pins.
struct Playback {
    std::shared_ptr<const sndf::BankData> bank;
    std::shared_ptr<const adx::File> file;
    std::unique_ptr<sndf::Driver> driver;
    sndf::Driver::Banks banks;
    std::unique_ptr<adx::Decoder> decoder;
    axmix::LinearSrc src;
    std::uint64_t frames_read{};
    std::int64_t frame{};
    int volume{};
    float gain{}, far{}, gate = 1.0f;
    bool wanted{}, paused{}, closing{};

    bool start(const Cue& cue, float master) {
        volume = cue.volume;
        wanted = cue.wanted;
        paused = cue.paused;
        far = wanted ? 1.0f : 0.0f;
        if (cue.stream) {
            file = adx_store().pin(cue.stream);
            if (!file) return false;
            decoder = std::make_unique<adx::Decoder>(cue.stream);
            src.reset(rna_src_ratio(decoder->header().sample_rate, false));
            gain = sound_mix::out_gain(volume);
            return true;
        }
        bank = bank_store().pin(cue.bank);
        if (!bank) return false;
        banks.push_back(cue.bank);
        driver = std::make_unique<sndf::Driver>();
        driver->set_master(master);
        driver->ax().set_reserved(8);
        if (!driver->seq_set(kSequence, cue.request, 0) || !driver->seq_play(kSequence, 0)) return false;
        driver->seq_volume(kSequence, volume, 0);
        return true;
    }

    void update(const Cue& cue) {
        if (driver && volume != cue.volume) driver->seq_volume(kSequence, cue.volume, frame * CriStreams::kAxFrameTicks);
        volume = cue.volume;
        wanted = cue.wanted;
        paused = cue.paused;
        closing = false;
    }

    // One DSP frame, exactly once, in the same clock as the confirmed
    // output. A correction fades over four 160-sample frames (20 ms).
    bool mix(sound_mix::Bus& main, sound_mix::Bus& sends, float from, float to, std::uint32_t& random, bool& heard) {
        const float initial = gate * far;
        gate = closing ? std::max(0.0f, gate - 0.25f) : std::min(1.0f, gate + 0.25f);
        far = wanted ? std::min(1.0f, far + 1.0f / 12.0f) : std::max(0.0f, far - 1.0f / 30.0f);
        const float final = gate * far;
        const bool audible = (initial > 0.0f || final > 0.0f) && (from > 0.0f || to > 0.0f);
        if (paused) return gate > 0.0f;
        if (decoder) {
            const float next = sound_mix::out_gain(volume);
            const bool ended = sound_mix::stream(*this, gain, next, from, to, initial, final, main, nullptr);
            if (audible && (gain > 0.0f || next > 0.0f)) heard = true;
            gain = next;
            return !ended && gate > 0.0f;
        }
        // The callback at the end of one frame programs the next frame.
        // Never advance this driver from a prediction or a host pass.
        for (const auto& voice : driver->voices()) {
            if (!voice.used || !voice.bank || std::size_t(voice.sample) >= voice.bank->pcm.size()) continue;
            const auto first = (frame - (voice.start + 1)) * axmix::kFrameSamples;
            if (first < 0) continue;
            sound_mix::voice(voice, first, from, to, initial, final, main, sends);
            if (audible && (voice.gain_from > 0.0f || voice.gain_to > 0.0f)) heard = true;
        }
        driver->tick(frame, frame * CriStreams::kAxFrameTicks, banks, random);
        ++frame;
        return gate > 0.0f && !driver->idle();
    }
};

struct Play {
    // The persistent key is (tick, request or file, owner, ordinal).
    std::uint32_t tick{}, due{};
    std::uint32_t request{};
    std::string file;
    int owner{};
    std::size_t ordinal{};
    std::uint64_t predicted{}, confirmed{};
    bool heard{}, missing{};
    std::unique_ptr<Playback> playback;

    bool matches(const Cue& cue, std::size_t occurrence) const {
        return request == cue.request && file == cue.file && owner == cue.owner && ordinal == occurrence;
    }
};
} // namespace

struct EffectLane::State {
    std::vector<Play> plays;
    std::uint64_t predicted{}, confirmed{};
    std::uint32_t random = 1; // private detune generator, never the game's
    Counts counts;
    // A one-shot can finish early and still need to silence the mirror's
    // later copy, even after the game's entry was given to another sound.
    std::map<std::uint64_t, int> muted;
    std::uint64_t load{};
    bool has_load{};

    void begin(std::uint64_t serial) {
        predicted = confirmed = serial;
        for (auto& play : plays) play.predicted = play.confirmed;
    }

    Play* find(const Cue& cue, std::uint32_t tick, std::size_t ordinal, bool real) {
        Play* best = nullptr;
        int closest = kTolerance + 1;
        for (auto& play : plays) {
            if (play.confirmed || (!real && play.predicted) || !play.matches(cue, ordinal)) continue;
            const auto diff = distance(tick, play.tick);
            if (diff <= -closest || diff >= closest) continue;
            closest = diff < 0 ? -diff : diff;
            best = &play;
        }
        return best;
    }

    void start(const Cue& cue, std::uint32_t tick, std::size_t ordinal, float master) {
        // A missing bank, a full lane, or a request we cannot start merely
        // leaves this effect for the normal, confirmed path.
        if (plays.size() == kSlots) {
            ++counts.overflow;
            return;
        }
        auto playback = std::make_unique<Playback>();
        if (!playback->start(cue, master)) return;
        plays.push_back({tick, tick, cue.request, cue.file, cue.owner, ordinal, cue.serial, 0, false, false, std::move(playback)});
        ++counts.starts;
    }

    void step(const Frame& frame, std::uint32_t tick, bool real) {
        auto& through = real ? confirmed : predicted;
        // A serial is useful only to identify a *new* start in this run.
        // Count equal requests in order, even a start that was not audible.
        for (auto it = frame.held.begin(); it != frame.held.end(); ++it) {
            const auto& cue = *it;
            if (cue.serial <= through) continue;
            const auto ordinal = std::size_t(std::count_if(frame.held.begin(), it, [&](const Cue& prior) {
                return prior.serial > through && same(prior, cue);
            }));
            auto* play = find(cue, tick, ordinal, real);
            if (!play) {
                if (!real) start(cue, tick, ordinal, frame.master);
                continue;
            }
            if (real) {
                ++counts.matched;
                play->confirmed = cue.serial;
                // With no pull since the prediction (or a silent/distant
                // play), let the ordinary output play the whole thing.
                if (play->heard) {
                    muted[cue.serial] = kTail;
                    ++counts.suppressed;
                } else {
                    play->playback.reset();
                }
            } else {
                ++counts.repeated;
                play->predicted = cue.serial;
                play->due = tick;
            }
            play->missing = false;
        }
        through = frame.serial;
        for (auto& play : plays) {
            // A guessed stop must never kill a confirmed loop. From the
            // handoff on, follow the real handle, including all its fades.
            if (!real && play.confirmed) continue;
            const auto serial = real ? play.confirmed : play.predicted;
            if (serial) {
                if (!play.playback) continue;
                const auto it = std::find_if(frame.held.begin(), frame.held.end(), [&](const Cue& cue) {
                    return cue.serial == serial;
                });
                if (it != frame.held.end()) play.playback->update(*it);
                else play.playback->closing = true;
            } else if (real && distance(tick, play.due) >= 0 && !play.missing) {
                play.missing = true;
                ++counts.missed;
                if (!play.heard) play.playback.reset();
                else if (play.playback) play.playback->closing = true;
            }
        }
        if (!real) return;
        for (const auto& cue : frame.held)
            if (auto found = muted.find(cue.serial); found != muted.end()) found->second = kTail;
        std::erase_if(plays, [&](const Play& play) {
            if (play.confirmed) return !play.playback;
            return play.missing && distance(tick, play.tick) >= kTolerance && !play.playback;
        });
    }
};

EffectLane::EffectLane() = default;
EffectLane::~EffectLane() = default;

void EffectLane::reset() noexcept {
    DW4_HOST_HEAP_SCOPE();
    state_.reset();
}

EffectLane::Counts EffectLane::counts() const { return state_ ? state_->counts : Counts{}; }
std::size_t EffectLane::active() const { return state_ ? state_->plays.size() : 0; }
bool EffectLane::replaced(std::uint64_t serial) const {
    if (!state_) return false;
    const auto it = state_->muted.find(serial);
    if (it == state_->muted.end()) return false;
    it->second = kTail; // the mirror is still playing this tail
    return true;
}

void EffectLane::mix(Bus& main, Bus& sends, float from, float to) {
    if (!state_ || (state_->plays.empty() && state_->muted.empty())) return;
    // The normal output is currently inside the manager's arena entry. None
    // of the host's track storage, command buffers or decoder history is.
    DW4_HOST_HEAP_SCOPE();
    // Age replacements on actual pulls only. The mirror can lag behind
    // the game or receive calls continuously. Unrelated new calls should
    // never keep every old replacement alive.
    for (auto& entry : state_->muted) --entry.second;
    std::erase_if(state_->muted, [](const auto& entry) { return entry.second <= 0; });
    for (auto& play : state_->plays) {
        if (play.playback && !play.playback->mix(main, sends, from, to, state_->random, play.heard))
            play.playback.reset();
    }
}

EffectLane::Frame EffectLane::capture(const SoundManager& sound) {
    Frame out;
    out.serial = sound.serial_;
    out.master = float(sound.se_volume_ ? sound.se_volume_ : 127) / 127.0f;
    const auto wanted = [&](std::uint64_t id) {
        const auto it = sound.followed_.find(id);
        return it == sound.followed_.end() || it->second.wanted;
    };
    for (const auto& entry : sound.sfp_) {
        if (!entry.serial || !entry.seq || !sound.heard_here(entry.owner)) continue;
        Cue cue;
        cue.serial = entry.serial;
        cue.request = entry.request;
        cue.owner = entry.owner;
        cue.wanted = wanted(entry.serial);
        const auto& seq = sound.driver_.seqs()[std::size_t(entry.seq)];
        // SEQ_SET is synchronous, the volume command follows at the next
        // callback. A new play always starts at 127, never a prior user's
        // last (often silent) volume on this entry.
        cue.volume = seq.state == 1 && !entry.seen ? 127 : int(seq.volume);
        // Same first matching driver bank as SNDF start_track, up to 16.
        for (std::size_t i = 0; i < sound.banks_.size() && i < 16; ++i) {
            const auto bank = sound.banks_[i]->data;
            if (bank && bank->bank && bank->bank->has_group(entry.request & 0xffffff00u)) {
                cue.bank = bank;
                break;
            }
        }
        out.held.push_back(std::move(cue));
    }
    // Never capture the music, ambience, movie or another member's window.
    for (std::size_t i = 2; i < sound.streams_.size(); ++i) {
        const auto& stream = sound.streams_[i];
        if (!stream.serial || !sound.heard_here(stream.owner)) continue;
        Cue cue;
        cue.serial = stream.serial;
        cue.file = stream.file;
        cue.owner = stream.owner;
        cue.volume = stream.out_volume;
        cue.wanted = wanted(stream.serial);
        cue.paused = sound.cri_.handles[i].paused;
        cue.stream = sound.audio_.file(i);
        out.held.push_back(std::move(cue));
    }
    std::sort(out.held.begin(), out.held.end(), [](const Cue& a, const Cue& b) { return a.serial < b.serial; });
    return out;
}

void EffectLane::begin_preview(std::uint64_t serial) {
    DW4_HOST_HEAP_SCOPE();
    if (!state_ || serial < state_->confirmed) state_ = std::make_unique<State>();
    state_->begin(serial);
}

void EffectLane::predict(const Frame& frame, std::uint32_t tick) {
    if (!state_) return;
    DW4_HOST_HEAP_SCOPE();
    state_->step(frame, tick, false);
}

void EffectLane::confirm(const Frame& frame, std::uint32_t tick) {
    if (!state_) return;
    DW4_HOST_HEAP_SCOPE();
    state_->step(frame, tick, true);
}

void EffectLane::begin_preview(const Engine& engine) {
    const auto* sound = engine.get<SoundManager>();
    if (!sound) return;
    const auto* snapshot = engine.stage_snapshot();
    const auto load = snapshot ? snapshot->serial : 0;
    if (state_ && state_->has_load && state_->load != load) reset();
    begin_preview(sound->serial_);
    state_->load = load;
    state_->has_load = true;
}

void EffectLane::predict(const Engine& engine, std::uint32_t tick) {
    if (!state_) return;
    const auto* sound = engine.get<SoundManager>();
    const auto* snapshot = engine.stage_snapshot();
    if (!sound || engine.loading() || engine.pending_stage() || (snapshot ? snapshot->serial : 0) != state_->load) return;
    if (sound->serial_ == state_->predicted && state_->plays.empty()) return;
    DW4_HOST_HEAP_SCOPE();
    predict(capture(*sound), tick);
}

void EffectLane::confirm(const Engine& engine, std::uint32_t tick) {
    // At depth zero without a prior preview there is not even a capture.
    if (!state_) return;
    const auto* sound = engine.get<SoundManager>();
    const auto* snapshot = engine.stage_snapshot();
    if (!sound || sound->serial_ < state_->confirmed || (snapshot ? snapshot->serial : 0) != state_->load) {
        reset();
        return;
    }
    if (state_->plays.empty() && state_->muted.empty()) {
        state_->confirmed = sound->serial_;
        return;
    }
    DW4_HOST_HEAP_SCOPE();
    confirm(capture(*sound), tick);
}

} // namespace dw4::engine
