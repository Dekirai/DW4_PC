#pragma once

// What one step leaves for the ear (stage D3, docs/ROLLBACK_E.md). Today SoundManager holds the mixer beside the driver
// the game reads. Once the mixer is the host's, this is all it gets: host memory, handed out with cross_out after the
// step. A confirmed step's goes to the music and the effects, a guessed one's to the effects only.
//
// Nothing here is read by the game. What the mixer keeps from step to step (the output, the driver's copy, the decoders,
// the ramps, the reverb, the compressor) is no part of it. The banks and files are plain references of the stores
// (docs/ROLLBACK_D2.md): the mixer pins the ones it keeps before the next sweep.
#include "dw4/adx.hpp"
#include "dw4/sndf.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace dw4::engine {

struct SoundStep {
    std::uint64_t tick{};      // online the session's tick, offline the engine's frame
    bool confirmed = true;     // false: a guess, it may run again or never have been

    // The game's clock against the DSP's: the world clock of the step's last driver update and the render tick of the
    // game's AX frame 0 (both CPU ticks), and the last AX frame the game's driver ticked.
    std::int64_t update_ticks{}, ax_phase{}, driver_frame{-1};

    // The game's calls into its driver, in order, for the copy the mixer ticks; and the banks the driver plays from now.
    std::vector<sndf::Mirror::Call> calls;
    sndf::Driver::Banks banks;

    // The streams as they stand after the step: 0 the music, 1 the ambience, 2 to 5 sound effects.
    struct Stream {
        std::uint64_t serial{};  // the play id, 0: the channel is free
        std::string name;        // for traces and the effects' key
        adx::FileRef file;       // empty: nothing to decode
        std::uint64_t from{};    // the source frame a decoder made afresh starts at (a snapshot in the middle of the music)
        bool on{};               // the DSP plays it: started, ready, not paused
        int out_volume{-999};    // 0.1 dB, the fade's step included
        int owner = -1;          // the member whose own window started it, -1 the instance's
        int type{};              // beSoundData's type
    };
    static constexpr std::size_t kStreams = 6;
    std::array<Stream, kStreams> streams;

    struct Movie {
        std::uint32_t serial{};  // Movie::serial, 0: none
        Stream sound;
        std::int64_t start{};    // the CPU tick its sound begins at
    } movie;

    // The far sounds this machine follows: their level goes to 1 or 0. A sound that is not listed plays at full level.
    struct Far {
        std::uint64_t serial{};
        bool wanted = true;
    };
    std::vector<Far> far;

    // The AUX A effect: a bank's preset, 0x7F off (SoundManager::sndf_effect).
    std::uint8_t effect_bank{0xff}, effect_preset{0x7f};
    int listener = -1;           // the member this machine plays, -1 offline

    // Only after a state came back from a snapshot or a tick state: the driver as the game has it, its generator, and the
    // sound of each sequence. The mixer's copy starts again from it.
    struct Fresh {
        sndf::Driver driver;
        std::uint32_t random{};
        std::array<sndf::Mirror::Tag, sndf::Driver::kSeqs> tags{};
    };
    std::shared_ptr<const Fresh> fresh;
};

} // namespace dw4::engine
