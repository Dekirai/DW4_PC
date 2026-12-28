#include "dw4/engine/sound_output.hpp"
#include "dw4/disc_timing.hpp"
#include "dw4/sim_math.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <stdexcept>

namespace dw4::engine {
namespace {
// An ADX stream's output volume (ADXT_SetOutVol 8029A754: + the header's
// AINF volume, which no DW4 ADX file has; the renderer clamps it to
// -999..0, 802A6B8C, and the AX mixer input (MIXSetInput) is silent from
// -90.4 dB on).
float out_gain(int volume) {
    volume = std::clamp(volume, -999, 0);
    return volume <= -904 ? 0.0f : dw4::sim::pow(10.0f, float(volume) / 200.0f);
}

using sndf::mix_pan;

// Round to the nearest AX frame, toward the later one on a tie. The
// quotient must round down even when the audio is behind the game.
std::int64_t lead_frames(std::int64_t lead) {
    constexpr auto ticks = CriStreams::kAxFrameTicks;
    const auto shifted = lead + ticks / 2;
    return shifted / ticks - (shifted % ticks < 0 ? 1 : 0);
}

// The fades, in AX frames of 5 ms: into the picture 60 ms, out of it 150 ms.
constexpr float kFadeIn = 1.0f / 12.0f, kFadeOut = 1.0f / 30.0f;
const bool kStreamPart = std::getenv("DW4_AUDIO_DUMP_STREAMS") != nullptr;
} // namespace

adx::FileRef SoundOutput::file(std::size_t channel) const {
    const auto& decoder = streams_[channel].decoder;
    return decoder ? decoder->file() : adx::FileRef{};
}

const adx::Header& SoundOutput::open(std::size_t channel, adx::FileRef file) {
    auto& stream = streams_[channel];
    stream.decoder = std::make_unique<adx::Decoder>(file);
    stream.frames_read = 0;
    return stream.decoder->header();
}

void SoundOutput::open_movie(std::vector<std::uint8_t> bytes) {
    movie_.decoder = std::make_unique<adx::Decoder>(std::move(bytes));
}

void SoundOutput::restore(std::size_t channel, adx::FileRef file, std::uint64_t frames) {
    auto& stream = streams_[channel];
    stream = Playback{};
    if (!file) return;
    try {
        open(channel, file);
        std::int16_t scratch[16 * 512];
        const std::uint32_t channels = std::max<std::uint32_t>(1, stream.decoder->header().channels);
        std::uint64_t left = frames;
        while (left > 0) {
            const auto chunk = std::size_t(std::min<std::uint64_t>(left, sizeof scratch / sizeof scratch[0] / channels));
            const auto got = stream.decoder->read(scratch, chunk);
            if (got == 0) break;
            left -= got;
        }
        stream.frames_read = frames - left;
    } catch (const std::exception&) {
        stream = Playback{};
    }
}

void SoundOutput::record_settings(std::int64_t frame, float master, int reserved) {
    if (master != recorded_master_) {
        recorded_master_ = master;
        record({sndf::Mirror::Call::Kind::master, frame, 0, 0, 0, 0, master});
    }
    if (reserved != recorded_reserved_) {
        recorded_reserved_ = reserved;
        record({sndf::Mirror::Call::Kind::reserved, frame, 0, reserved});
    }
}

void SoundOutput::synchronize(std::int64_t now) {
    if (output_.started()) {
        const std::int64_t lead = std::int64_t(output_.sample()) * kSampleTicks + CriStreams::kFieldTicks -
                                  audio_delta_ * CriStreams::kAxFrameTicks - now;
        if (std::llabs(lead) > CriStreams::kFieldTicks / 2) audio_delta_ += lead_frames(lead);
    }
}

void SoundOutput::start_level(std::uint64_t serial, bool wanted) {
    const float goal = wanted ? 1.0f : 0.0f;
    levels_[serial] = {goal, goal};
}

void SoundOutput::step_levels(const std::vector<SoundStep::Far>& far) {
    for (const auto& sound : far) {
        auto& fade = levels_[sound.serial];
        fade.from = fade.level;
        if (sound.wanted) fade.level = std::min(1.0f, fade.level + kFadeIn);
        else fade.level = std::max(0.0f, fade.level - kFadeOut);
    }
}

std::pair<float, float> SoundOutput::followed_level(std::uint64_t serial) const {
    const auto found = levels_.empty() ? levels_.end() : levels_.find(serial);
    return found == levels_.end() ? std::pair(1.0f, 1.0f) : std::pair(found->second.from, found->second.level);
}

void SoundOutput::note_output(int listener, std::uint64_t serial, int owner, bool heard, const std::string& what, int entry) {
    if (keep_output_) output_sounds_.push_back({serial, owner, heard});
    if (trace_audio_ && !heard)
        audio_trace_.push_back("mix drops " + what + " (" + (entry >= 0 ? "entry " + std::to_string(entry) + ", " : std::string()) + "owner " +
                               std::to_string(owner) + ", listener " + std::to_string(listener) + ")");
}

// render(): the AX mix of the audio timeline at the DSP rate, frame by frame
// (axmix::Output mixes every frame once, in order, when the output first
// needs it: a frame's inputs are all known by its start, the game's update
// before it), resampled to the output rate.
double SoundOutput::audio_frame_sample(std::int64_t frame) const { return output_.frame_sample(frame + audio_delta_); }

bool SoundOutput::render(const Input& input, std::int16_t* out, std::size_t frames) {
    const auto& step = input.step;
    bool released = false;
    if (!output_.started()) {
        // The first render: output sample 0 at one field of the render
        // timeline, and the game's AX frame of the first output sample (whole
        // frames; 0 when the game's clock stands at that field, as after the
        // first step of a boot).
        output_.start(CriStreams::kFieldTicks, step.ax_phase, 0);
        const std::int64_t lead = input.updated ? CriStreams::kFieldTicks - step.update_ticks : 0;
        audio_delta_ = lead_frames(lead);
    }
    output_.render(out, frames, [&](std::int64_t frame, axmix::Output::Frame& samples, axmix::Output::Part* part) {
        if (mix_frame(input, frame, samples, part)) released = true;
    }, kStreamPart ? &stream_part_ : nullptr);
    return released;
}

bool SoundOutput::mix_frame(const Input& input, std::int64_t frame, axmix::Output::Frame& out, axmix::Output::Part* part) {
    const auto& step = input.step;
    const auto ax_frame_ticks = [&](std::int64_t f) { return step.ax_phase + f * CriStreams::kAxFrameTicks; };
    const auto held_name = [&](std::uint64_t serial) {
        for (const auto& [id, name] : input.names)
            if (id == serial) return name;
        for (const auto& stream : step.streams)
            if (stream.serial == serial) return stream.name;
        return std::string();
    };
    bool released = false;
    constexpr int n = axmix::kFrameSamples;
    const std::int64_t game = frame - audio_delta_;
    // The player's group volumes (set_mix_gains), ramped across this frame
    // from the last frame's; a group at 1 is not touched (the mix stays the
    // same bit for bit).
    const MixGains groups_from = mix_applied_, groups_to = mix_wanted_;
    mix_applied_ = mix_wanted_;
    // The audio's SNDF up to the AX callback of the frame before (a fresh copy
    // with the sounds the sfp entries hold, and held last: an entry keeps its
    // member after it was freed, as the tail of its sound may ring on).
    if (!mirror_.live()) {
        // A short pull may never need an AX frame. Start here, only when
        // the copy will be used, with the most recent game's snapshot.
        if (!step.fresh) throw std::logic_error("sound output has no initial driver");
        const auto& fresh = *step.fresh;
        mirror_.start(fresh.driver, fresh.random, step.driver_frame, audio_delta_, fresh.tags);
    }
    if (mirror_.ticked() < frame - 1) mirror_.advance(frame - 1, audio_delta_, step.banks, ax_frame_ticks);
    // (DW4_TRACE_SOUND, keep_output_sounds: the output's verdict on each sound,
    // noted on the path it takes, left out where the filter skips it, played
    // where its samples went into the mix; once per sound and verdict. A
    // voice is the sound it started for, Mirror::Tag.)
    const bool note = noting();
    auto note_stream = [&](std::size_t channel, const SoundStep::Stream& stream, bool heard) {
        const std::uint64_t key = stream.serial << 1 | (heard ? 1u : 0u);
        if (!note || noted_streams_[channel] == key) return;
        noted_streams_[channel] = key;
        note_output(step.listener, stream.serial, stream.owner, heard, "stream slot " + std::to_string(channel) + " " + stream.name, -1);
    };
    auto note_voice = [&](int index, int seq, bool heard) {
        const auto& tag = mirror_.voice_tag(index);
        const std::uint64_t key = tag.serial << 1 | (heard ? 1u : 0u);
        if (!note || !tag.serial || noted_voices_[std::size_t(index)] == key) return;
        // (Once per sound: another of its voices may have noted it.)
        const bool noted = std::find(noted_voices_.begin(), noted_voices_.end(), key) != noted_voices_.end();
        noted_voices_[std::size_t(index)] = key;
        if (!noted) note_output(step.listener, tag.serial, tag.owner, heard, "sound effect " + held_name(tag.serial), seq);
    };
    std::array<float, 2 * n> main{};
    std::array<float, 2 * n> sends{};
    step_levels(step.far); // (far sounds: each followed sound's level of this frame)
    // The streams and the movie's sound. The state the game's last update
    // left reaches the first frame at or after the update's command time (its
    // ADXT calls reach the RNA's voices at the next AX frame, 8029A480 ->
    // 802A7534); a frame before that keeps the earlier state (a stream the
    // update stopped or replaced is gone already and stays silent).
    const bool due = ax_frame_ticks(game) >= step.update_ticks + input.command_delay;
    const auto [centre_left, centre_right] = mix_pan(64);
    for (std::size_t channel = 0; channel <= streams_.size(); ++channel) {
        const bool movie = channel == streams_.size();
        const auto& stream = movie ? step.movie.sound : step.streams[channel];
        auto& playback = movie ? movie_ : streams_[channel];
        auto& m = movie ? movie_mix_ : stream_mix_[channel];
        if (due) {
            // The movie's sound has no base volume; it plays from the first AX
            // frame at or after Sofdec's unpause (803E38C4: ADXT_Pause 0 in a
            // server pass of the movie's covered fields, Movie::start;
            // update_held sets sound_on in the field it falls in). Neither the
            // streams nor the movie send to AUX A (the RNA's AUX levels stay at
            // -99.9 dB, 802A7B5C).
            const bool on = stream.on && playback.decoder && (!movie || ax_frame_ticks(game) >= step.movie.start);
            const std::uint64_t serial = movie ? step.movie.serial : stream.serial;
            const float level = movie ? 1.0f : out_gain(stream.out_volume);
            if (on && m.on && m.serial != serial) m.on = false; // another sound on the channel starts afresh
            if (on && m.on) {
                m.from = m.to;
                m.to = level;
            } else {
                m.from = m.to = level;
            }
            if (on && !m.on) {
                // The RNA (re)starts the voice: a fresh SRC at the stream's
                // ratio (802A6C38; Sofdec's handle mode 1).
                playback.src.reset(rna_src_ratio(playback.decoder->header().sample_rate, movie));
                // DW4_TRACE_SOUND: where the stream's audio begins in the dump
                // (port field of the frame's first sample: output sample / 800.8 + 1).
                if (trace_audio_) {
                    char line[160];
                    if (movie)
                        std::snprintf(line, sizeof line, "movie audio %s from port field %.4f", stream.name.c_str(),
                                      audio_frame_sample(game) / 800.8 + 1.0);
                    else
                        std::snprintf(line, sizeof line, "stream audio slot %zu %s from port field %.4f", channel, stream.name.c_str(),
                                      audio_frame_sample(game) / 800.8 + 1.0);
                    audio_trace_.emplace_back(line);
                }
            }
            m.on = on;
            m.serial = serial;
        } else {
            m.from = m.to;
        }
        // (A stream or movie the game replaced since waits for its frame.)
        if (!m.on || !playback.decoder || (movie ? !input.movie_present || step.movie.serial != m.serial : stream.serial != m.serial)) continue;
        // (Seamless co-op: another member's own window's sound effect plays on its machine.)
        if (!movie && !heard_here(stream.owner, step.listener)) {
            note_stream(channel, stream, false);
            continue;
        }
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
        // (DW4_AUDIO_DUMP_STREAMS: the share of the channels it names.)
        static const unsigned part_channels = [] {
            const char* list = std::getenv("DW4_AUDIO_STREAMS_CHANNELS");
            unsigned mask = 0;
            for (const char* c = list ? list : "01"; *c; ++c)
                if (*c >= '0' && *c <= '6') mask |= 1u << (*c - '0');
            return mask;
        }();
        const bool share = part && ((part_channels >> channel) & 1u);
        // (The group: channel 0 the music, the movie its own, the rest effects.)
        const float group_from = movie ? groups_from.movie : channel == 0 ? groups_from.music : groups_from.effects;
        const float group_to = movie ? groups_to.movie : channel == 0 ? groups_to.music : groups_to.effects;
        const bool grouped = group_from != 1.0f || group_to != 1.0f;
        // (Far sounds: out of the picture it runs on silently.)
        const auto [far_from, far_to] = movie ? std::pair(1.0f, 1.0f) : followed_level(stream.serial);
        const bool followed = far_from != 1.0f || far_to != 1.0f;
        for (int j = 0; j < n; ++j) {
            const auto x = playback.src.next(fetch);
            float gain = m.from + (m.to - m.from) * float(j) / float(n);
            if (grouped) gain *= group_from + (group_to - group_from) * float(j) / float(n);
            if (followed) gain *= far_from + (far_to - far_from) * float(j) / float(n);
            const float left = stereo ? float(x[0]) * gain : float(x[0]) * gain * centre_left;
            const float right = stereo ? float(x[1]) * gain : float(x[0]) * gain * centre_right;
            main[std::size_t(2 * j)] += left;
            main[std::size_t(2 * j + 1)] += right;
            if (share) {
                (*part)[std::size_t(j)][0] += left;
                (*part)[std::size_t(j)][1] += right;
            }
        }
        if (!movie) note_stream(channel, stream, far_from > 0.0f || far_to > 0.0f);
        // (A one-shot that ran out falls silent; the game never reads the decoder.)
        if (ended) {
            if (playback.decoder->file()) released = true;
            playback.decoder.reset();
        }
    }
    // The effect voices of the audio's SNDF: the sample through the linear
    // SRC from the voice's first frame on, the level ramping across the frame
    // from the last frame's (MIXUpdateSettings), into the main bus and, at the
    // split's send level, the AUX A bus.
    const auto& voices = mirror_.driver().voices();
    const bool effects_grouped = groups_from.effects != 1.0f || groups_to.effects != 1.0f;
    for (int index = 0; index < sndf::Driver::kVoices; ++index) {
        const auto& voice = voices[std::size_t(index)];
        if (!voice.used || !voice.bank || std::size_t(voice.sample) >= voice.bank->pcm.size()) continue;
        const std::int64_t first = (frame - (voice.start + 1)) * n;
        if (first < 0) continue;
        // (Seamless co-op: another member's own window's sound effect plays on
        // its machine. A voice is the sound it started for, the tag its
        // sequence had then: a tail keeps its member when the game gives the
        // sfp entry to another sound, or the voice leaves the sequence.)
        if (!heard_here(mirror_.voice_tag(index).owner, step.listener)) {
            note_voice(index, int(voice.seq), false);
            continue;
        }
        // (Far sounds: a sound out of this machine's picture is left out; its
        // voice runs on in the copy, so it comes back where it is by then.)
        const auto [far_from, far_to] = followed_level(mirror_.voice_tag(index).serial);
        if (far_from <= 0.0f && far_to <= 0.0f) {
            note_voice(index, int(voice.seq), false);
            continue;
        }
        const bool followed = far_from != 1.0f || far_to != 1.0f;
        const auto& pcm = voice.bank->pcm[std::size_t(voice.sample)];
        const std::size_t loop = voice.bank->loop_start[std::size_t(voice.sample)];
        const bool aux = voice.aux_left != 0.0f || voice.aux_right != 0.0f;
        for (int j = 0; j < n; ++j) {
            const float x = float(axmix::voice_sample(pcm.data(), pcm.size(), loop, voice.loop, std::uint64_t(first + j), voice.ratio));
            float value = x * (voice.gain_from + (voice.gain_to - voice.gain_from) * float(j) / float(n));
            if (effects_grouped) value *= groups_from.effects + (groups_to.effects - groups_from.effects) * float(j) / float(n);
            if (followed) value *= far_from + (far_to - far_from) * float(j) / float(n);
            main[std::size_t(2 * j)] += value * voice.left;
            main[std::size_t(2 * j + 1)] += value * voice.right;
            if (aux) {
                sends[std::size_t(2 * j)] += value * voice.aux_left;
                sends[std::size_t(2 * j + 1)] += value * voice.aux_right;
            }
        }
        note_voice(index, int(voice.seq), true);
    }

    // AUX A: the callback ran on the buffer of the frame before (the frame
    // interrupt), the DSP adds the buffer it processed then (a send comes
    // back two frames later) and stores this frame's sends.
    if (const auto* back = aux_a_.begin_frame(input.aux_callback ? &reverb_a_ : nullptr)) {
        for (int j = 0; j < n; ++j)
            for (int c = 0; c < 2; ++c) main[std::size_t(2 * j + c)] += float(back->data()[std::size_t(c * n + j)]);
        std::array<std::int32_t, 2 * n> words{};
        for (std::size_t i = 0; i < words.size(); ++i) words[i] = sim::to_i32(std::floor(sends[i] + 0.5f));
        aux_a_.end_frame(words);
    }

    // (Test tool: DW4_AX_COMPRESSOR=0 leaves the compressor out.)
    static const bool compress = [] {
        const char* value = std::getenv("DW4_AX_COMPRESSOR");
        return !value || std::strcmp(value, "0") != 0;
    }();
    if (compress) compressor_.process(main.data());
    for (int j = 0; j < n; ++j)
        out[std::size_t(j)] = {axmix::Output::saturate(main[std::size_t(2 * j)]), axmix::Output::saturate(main[std::size_t(2 * j + 1)])};
    return released;
}

} // namespace dw4::engine
