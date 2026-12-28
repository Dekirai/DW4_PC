#pragma once

// A short host-only lane for the effects of the picture ahead of the
// confirmed game. The ordinary output still owns all music and movie audio.
// No call changes the game, its sound driver, its decoders or its RNG.
#include "dw4/adx.hpp"
#include "dw4/axmix.hpp"
#include "dw4/sndf.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace dw4::engine {

class Engine;
class SoundManager;
class SoundOutput;

class EffectLane {
public:
    EffectLane();
    ~EffectLane();
    EffectLane(const EffectLane&) = delete;
    EffectLane& operator=(const EffectLane&) = delete;

    // Begin at the last confirmed state. Feed every step up to the picture
    // in order, even a tick already shown in an earlier pass. The same tick
    // id goes to confirm after its real step and before rendering its sound.
    // Keep calling confirm if the depth drops to zero (tails may remain).
    void begin_preview(const Engine& engine);
    void predict(const Engine& engine, std::uint32_t tick);
    void confirm(const Engine& engine, std::uint32_t tick);
    // New visit, engine replacement or resync. Releases every store pin.
    void reset() noexcept;

    // Immediate input to the host lane. Raw store references are valid for
    // this call only. Only a new play acquires a pin. Serials identify a
    // continuing handle within one run, never a guess across a restore.
    struct Cue {
        std::uint64_t serial{};
        std::uint32_t request{}; // SNDF; for ADX the file name is the key
        std::string file;
        int owner = -1;
        int volume{}; // 0..127 SNDF, tenths of dB ADX
        bool wanted = true, paused{};
        sndf::BankRef bank;
        adx::FileRef stream;
    };
    struct Frame {
        std::uint64_t serial{}; // all the starts through this step
        float master = 1.0f;
        std::vector<Cue> held; // local effects, in play order
    };
    void begin_preview(std::uint64_t serial);
    void predict(const Frame& frame, std::uint32_t tick);
    void confirm(const Frame& frame, std::uint32_t tick);

    struct Counts {
        std::uint64_t starts{}, repeated{}, matched{}, missed{}, overflow{}, suppressed{};
    };
    Counts counts() const;
    std::size_t active() const;

private:
    friend class SoundOutput;
    struct State;
    std::unique_ptr<State> state_;
    static Frame capture(const SoundManager& sound);
    bool replaced(std::uint64_t serial) const;
    using Bus = std::array<float, 2 * axmix::kFrameSamples>;
    void mix(Bus& main, Bus& sends, float from, float to);
};

} // namespace dw4::engine
