#pragma once

// The two effect paths use the same DSP arithmetic. Both enter the same
// main bus, AUX A, compressor and output resampler in SoundOutput.
#include "dw4/axmix.hpp"
#include "dw4/sim_math.hpp"
#include "dw4/sndf.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace dw4::engine::sound_mix {

using Bus = std::array<float, 2 * axmix::kFrameSamples>;

// An ADX stream's output volume (ADXT_SetOutVol 8029A754: + the header's
// AINF volume, which no DW4 ADX file has; the renderer clamps it to
// -999..0, 802A6B8C, and the AX mixer input (MIXSetInput) is silent from
// -90.4 dB on).
inline float out_gain(int volume) {
    volume = std::clamp(volume, -999, 0);
    return volume <= -904 ? 0.0f : dw4::sim::pow(10.0f, float(volume) / 200.0f);
}

// Return true at end of source. Playback owns the decoder and SRC. Even
// if an early play replaces a confirmed one, its confirmed decoder advances
// as usual with a zero gain, preserving all six raw snapshot positions.
template <class Playback>
bool stream(Playback& playback, float from, float to, float group_from, float group_to, float far_from, float far_to,
            Bus& main, axmix::Output::Part* part) {
    constexpr int n = axmix::kFrameSamples;
    const auto [centre_left, centre_right] = sndf::mix_pan(64);
    const bool grouped = group_from != 1.0f || group_to != 1.0f;
    // 802A7F34: a stereo stream's channels sit hard left and right (pan
    // 0 / 127, full level on their side), a mono stream in the centre.
    const bool stereo = playback.decoder->header().channels > 1;
    std::int16_t source[16];
    bool ended = false;
    auto fetch = [&](std::array<std::int16_t, 2>& sample) {
        if (ended || playback.decoder->read(source, 1) == 0) {
            ended = true;
            return false;
        }
        ++playback.frames_read;
        sample = {source[0], stereo ? source[1] : source[0]};
        return true;
    };
    const bool followed = far_from != 1.0f || far_to != 1.0f;
    for (int j = 0; j < n; ++j) {
        const auto x = playback.src.next(fetch);
        float gain = from + (to - from) * float(j) / float(n);
        if (grouped) gain *= group_from + (group_to - group_from) * float(j) / float(n);
        if (followed) gain *= far_from + (far_to - far_from) * float(j) / float(n);
        const float left = stereo ? float(x[0]) * gain : float(x[0]) * gain * centre_left;
        const float right = stereo ? float(x[1]) * gain : float(x[0]) * gain * centre_right;
        main[std::size_t(2 * j)] += left;
        main[std::size_t(2 * j + 1)] += right;
        if (part) {
            (*part)[std::size_t(j)][0] += left;
            (*part)[std::size_t(j)][1] += right;
        }
    }
    return ended;
}

inline void voice(const sndf::Driver::Voice& voice, std::int64_t first, float effects_from, float effects_to,
                  float far_from, float far_to, Bus& main, Bus& sends) {
    constexpr int n = axmix::kFrameSamples;
    const bool effects_grouped = effects_from != 1.0f || effects_to != 1.0f;
    const bool followed = far_from != 1.0f || far_to != 1.0f;
    const auto& pcm = voice.bank->pcm[std::size_t(voice.sample)];
    const std::size_t loop = voice.bank->loop_start[std::size_t(voice.sample)];
    const bool aux = voice.aux_left != 0.0f || voice.aux_right != 0.0f;
    for (int j = 0; j < n; ++j) {
        const float x = float(axmix::voice_sample(pcm.data(), pcm.size(), loop, voice.loop, std::uint64_t(first + j), voice.ratio));
        float value = x * (voice.gain_from + (voice.gain_to - voice.gain_from) * float(j) / float(n));
        if (effects_grouped) value *= effects_from + (effects_to - effects_from) * float(j) / float(n);
        if (followed) value *= far_from + (far_to - far_from) * float(j) / float(n);
        main[std::size_t(2 * j)] += value * voice.left;
        main[std::size_t(2 * j + 1)] += value * voice.right;
        if (aux) {
            sends[std::size_t(2 * j)] += value * voice.aux_left;
            sends[std::size_t(2 * j + 1)] += value * voice.aux_right;
        }
    }
}

} // namespace dw4::engine::sound_mix
