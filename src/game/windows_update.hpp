#pragma once

#include "form_file.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace dw4::update {

// The installed Windows client only. Everything downloaded stays in memory
// until a normal exit explicitly accepts a complete, verified update.
class WindowsUpdater {
public:
    ~WindowsUpdater();
    // `figure`: a file of the running release that the program folder lacks
    // (the extra form's model); it comes in before the look for an update.
    void start(std::string release, const game::FormFile* figure = nullptr);
    // The look for an update, and why that file did not come.
    std::string status() const;
    bool ready() const;
    // That file's checked bytes, once.
    std::vector<std::uint8_t> take_figure();
    void finish(bool apply);

private:
    friend struct WindowsUpdaterTest;
    void report(std::string message);
    void get_figure(const game::FormFile& figure, const std::function<std::string()>& download);
    mutable std::mutex mutex_;
    std::string message_, figure_problem_;
    std::atomic<bool> checking_{false};
    std::jthread worker_;
    std::filesystem::path root_;
    std::array<std::uint32_t, 5> image_{};
    std::string release_;
    std::vector<std::pair<std::string, std::string>> files_;
    std::vector<std::uint8_t> figure_; // (the worker's until figure_ready_)
    std::atomic<bool> figure_ready_{false};
};

} // namespace dw4::update
