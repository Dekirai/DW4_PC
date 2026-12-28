#pragma once

// The DSP and the ear's copy of the SNDF. No Engine, game handles or resource
// lookups here. In this first cut SoundManager still owns the output in the
// same heap and includes its banks and ADX files in the same store sweep.
#include "dw4/axfx.hpp"
#include "dw4/axmix.hpp"
#include "dw4/engine/sound_step.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace dw4::engine {

class EffectLane;

class SoundOutput {
public:
    // One pull, possibly part of a step or covering several AX frames. Calls
    // and decoder changes arrive synchronously, not again on every pull.
    // The short-lived names are needed only by the trace and test tools.
    struct Input {
        SoundStep step;
        EffectLane* effects{}; // borrowed for this pull only, never stored
        bool updated{}, aux_callback{}, movie_present{};
        std::int64_t command_delay{};
        std::vector<std::pair<std::uint64_t, std::string>> names;
    };
    struct OutputSound {
        std::uint64_t serial{};
        int owner = -1;
        bool heard{};
    };
    struct MixGains {
        float music = 1.0f, effects = 1.0f, movie = 1.0f;
        bool operator==(const MixGains&) const = default;
    };

    // A one-shot may release the last reference to a file during the pull.
    // Return true in that case, for the manager's store sweep.
    bool render(const Input& input, std::int16_t* out, std::size_t frames);
    void synchronize(std::int64_t now);
    bool started() const { return output_.started(); }
    double audio_frame_sample(std::int64_t frame) const;
    MixGains gains() const { return mix_wanted_; }
    void set_gains(MixGains gains) { mix_wanted_ = gains; }
    static bool heard_here(int owner, int listener) { return owner < 0 || listener < 0 || owner == listener; }

    const sndf::Mirror& mirror() const { return mirror_; }
    void record(sndf::Mirror::Call call) { mirror_.record(std::move(call)); }
    void record_settings(std::int64_t frame, float master, int reserved);
    void stop_reverb() { reverb_a_.shutdown(); }
    bool start_reverb(float coloration, float time, float mix, float damping, float pre_delay) {
        return reverb_a_.init(coloration, time, mix, damping, pre_delay);
    }

    // Ordinary streams use the store. A movie owns its demuxed bytes.
    adx::FileRef file(std::size_t channel) const;
    std::uint64_t position(std::size_t channel) const { return streams_[channel].frames_read; }
    void close(std::size_t channel) { streams_[channel].decoder.reset(); }
    const adx::Header& open(std::size_t channel, adx::FileRef file);
    void restore(std::size_t channel, adx::FileRef file, std::uint64_t frames);
    void open_movie(std::vector<std::uint8_t> bytes);
    void close_movie() { movie_.decoder.reset(); }

    // Start the fade at its first goal even if the next pull comes later.
    void start_level(std::uint64_t serial, bool wanted);
    void forget_level(std::uint64_t serial) { levels_.erase(serial); }
    void clear_levels() { levels_.clear(); }
    std::pair<float, float> followed_level(std::uint64_t serial) const;

    const std::vector<std::int16_t>& stream_part() const { return stream_part_; }
    void keep_output_sounds(bool keep) { keep_output_ = keep; }
    std::vector<OutputSound>& notes() { return output_sounds_; }
    bool noting() const { return trace_audio_ || keep_output_; }
    void enable_trace() { trace_audio_ = true; }
    std::vector<std::string>& trace() { return audio_trace_; }

private:
    struct Playback {
        std::uint64_t frames_read{};
        std::unique_ptr<adx::Decoder> decoder;
        axmix::LinearSrc src;
    };
    std::array<Playback, SoundStep::kStreams> streams_;
    Playback movie_;
    struct Level {
        float from = 1.0f, level = 1.0f;
    };
    std::map<std::uint64_t, Level> levels_;
    void step_levels(const std::vector<SoundStep::Far>& far);
    axfx::ReverbStd reverb_a_; // 80537748, AXRegisterAuxACallback 8023D07C
    axfx::AuxBus aux_a_;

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
    // One AX frame of the DSP (the command list of __AXNextFrame 8023D0D8):
    // the audio SNDF's callback of the frame before, the streams, the effect
    // voices with their AUX A sends, the AUX A return, the compressor, 16-bit
    // saturation (`part`: DW4_AUDIO_DUMP_STREAMS, the named channels' share).
    bool mix_frame(const Input& input, std::int64_t frame, axmix::Output::Frame& out, axmix::Output::Part* part);
    std::vector<std::int16_t> stream_part_;
    axmix::Compressor compressor_;
    // The SNDF the audio hears (sndf::Mirror): a copy of the game's driver_
    // ticked once per AX frame of the audio timeline and given the game's
    // calls between the same ticks. An SFP voice sounds from the AX frame
    // after the callback that started it (the callback's PB changes reach the
    // DSP at the next frame, 802A8F7C -> 803C325C).
    sndf::Mirror mirror_;
    bool trace_audio_{};
    std::vector<std::string> audio_trace_;
    // The output's verdict on a sound it meets (`what`: "stream slot N name"
    // or "sound effect name", `entry`: an sfp voice's sequence, -1 none):
    // DW4_TRACE_SOUND traces each sound it leaves out ("mix drops"),
    // keep_output_sounds notes each sound.
    void note_output(int listener, std::uint64_t serial, int owner, bool heard, const std::string& what, int entry);
    bool keep_output_{};
    std::vector<OutputSound> output_sounds_;
    // What each stream channel and sfp voice noted last (play id * 2 + 1 if
    // played), so each sound is noted (and traced) once per verdict.
    std::array<std::uint64_t, SoundStep::kStreams> noted_streams_{};
    std::array<std::uint64_t, sndf::Driver::kVoices> noted_voices_{};
    float recorded_master_{-1.0f};
    int recorded_reserved_{-1};
    // MIXUpdateSettings for the streams: a stream's output volume reaches
    // the mix at the next AX frame and ramps across it (802A6B8C ->
    // MIXSetInput); a stream that starts plays at once at its level. A change
    // of the game's update reaches the first AX frame at or after the
    // update's command time (Input::command_delay).
    struct StreamMix {
        float from{}, to{};
        bool on{};
        std::uint64_t serial{}; // the sound the ramp belongs to
    };
    std::array<StreamMix, SoundStep::kStreams> stream_mix_{};
    StreamMix movie_mix_{};
    // set_mix_gains: the groups' wanted gains and those the last AX frame
    // ended with (the ramp of the next frame runs from these to those).
    MixGains mix_wanted_{}, mix_applied_{};
};

} // namespace dw4::engine
