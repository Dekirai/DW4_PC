#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace dw4::game {

// Read delayed compositor timings, never stall an eye to query the GPU.
// Require sustained pressure, and longer recovery before raising quality.
class VrResolution {
    int high_ = 0, low_ = 0, percent_ = 100;
public:
    int percent() const { return percent_; }
    int sample(bool enabled, double hz, double gpu_ms) {
        if (!enabled) { *this = {}; return 100; }
        if (!std::isfinite(gpu_ms) || gpu_ms <= 0 || !std::isfinite(hz) || hz < 30) return percent_;
        const double load = gpu_ms * hz / 1000.;
        high_ = load > .92 ? high_ + 1 : 0;
        low_ = load < .65 ? low_ + 1 : 0;
        if (high_ >= 5 || low_ >= 24) {
            percent_ = std::clamp(percent_ + (high_ ? -10 : 5), 65, 100);
            high_ = low_ = 0;
        }
        return percent_;
    }
};

// Host wall times only. Never force a GPU sync or store poses, input or session data.
class VrPerformance {
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;

    struct Timing {
        double sum = 0, peak = 0;
        unsigned count = 0;

        void add(double ms) noexcept {
            ++count;
            sum += ms;
            if (ms > peak) peak = ms;
        }
        double mean() const noexcept { return count ? sum / count : 0; }
    };
    struct Sample {
        double seconds = 0;
        Timing work, gap, scene_gpu, post_gpu;
        unsigned world = 0, panel = 0, lost_focus = 0, invalid = 0, slow = 0;
    };

    int width_ = 0, height_ = 0;
    double hz_ = 0, period_ = 1;
    Time since_{}, pose_{}, last_submit_{};
    bool pending_ = false, previous_ = false;
    Sample sample_{}, gameplay_{};

    static double ms(Time now, Time then) noexcept {
        return std::chrono::duration<double, std::milli>(now - then).count();
    }

    static void print(std::FILE* file, const char* label, const Sample& s) noexcept {
        std::fprintf(file,
            "%s (%.2f s): %.1f submits/s, world %u, panel %u, focus lost %u, invalid poses %u\n"
            "Submit intervals: avg %.2f ms, max %.2f ms, above 1.5 refresh periods %u\n"
            "Poses to submit: avg %.2f ms, max %.2f ms (host wall time including waits)\n",
            label, s.seconds, double(s.world + s.panel) / s.seconds, s.world, s.panel, s.lost_focus, s.invalid,
            s.gap.mean(), s.gap.peak, s.slow, s.work.mean(), s.work.peak);
        if (s.scene_gpu.count)
            std::fprintf(file, "SteamVR GPU (%u samples): scene avg %.2f ms, max %.2f ms, post-submit avg %.2f ms\n",
                         s.scene_gpu.count, s.scene_gpu.mean(), s.scene_gpu.peak, s.post_gpu.mean());
    }

    void report(Time now) noexcept {
        const double seconds = std::chrono::duration<double>(now - since_).count();
        if (seconds < period_) return;
        sample_.seconds = seconds;
        // Keep the last gameplay sample available after returning to the title.
        const bool playing = sample_.world && sample_.world >= sample_.panel;
        if (playing) gameplay_ = sample_;
        if (auto* file = std::fopen("dw4-vr-performance.txt", "wb")) {
            std::fprintf(file, "DW4 SteamVR | %dx%d per eye | target %.1f Hz (%.2f ms)\n",
                         width_, height_, hz_, 1000.0 / hz_);
            print(file, "Latest", sample_);
            if (!playing && gameplay_.world) print(file, "Last gameplay", gameplay_);
            std::fclose(file);
        }
        period_ = 5;
        since_ = now;
        sample_ = {};
    }

public:
    void start(int eye_width, int eye_height, double hz) noexcept {
        *this = VrPerformance{};
        if (eye_width <= 0 || eye_height <= 0 || !std::isfinite(hz) || hz <= 0) return;
        width_ = eye_width;
        height_ = eye_height;
        hz_ = hz;
        since_ = Clock::now();
    }

    void poses(bool valid, bool lost_focus) noexcept {
        if (!hz_) return;
        pose_ = Clock::now();
        pending_ = valid;
        if (lost_focus) ++sample_.lost_focus;
        else if (!valid) ++sample_.invalid;
        if (!valid) report(pose_);
    }

    void gpu(float scene, float post) noexcept {
        if (std::isfinite(scene) && std::isfinite(post) && scene > 0 && post >= 0) {
            sample_.scene_gpu.add(scene);
            sample_.post_gpu.add(post);
        }
    }

    void submitted(bool world) noexcept {
        if (!pending_) return;
        const auto now = Clock::now();
        pending_ = false;
        if (world) ++sample_.world;
        else ++sample_.panel;
        sample_.work.add(ms(now, pose_));
        if (previous_) {
            const double interval = ms(now, last_submit_);
            sample_.gap.add(interval);
            if (interval > 1500.0 / hz_) ++sample_.slow;
        }
        last_submit_ = now;
        previous_ = true;
        report(now);
    }
};

} // namespace dw4::game
