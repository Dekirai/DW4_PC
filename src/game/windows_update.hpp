#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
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
    void start(std::string release);
    std::string status() const;
    bool ready() const;
    void finish(bool apply);

private:
    void report(std::string message);
    mutable std::mutex mutex_;
    std::string message_;
    std::atomic<bool> checking_{false};
    std::jthread worker_;
    std::filesystem::path root_;
    std::array<std::uint32_t, 5> image_{};
    std::string release_;
    std::vector<std::pair<std::string, std::string>> files_;
};

} // namespace dw4::update
