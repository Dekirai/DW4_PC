#pragma once

#ifdef _WIN32
#include "windows_update.hpp"
#endif
#include <chrono>
#include <string>

namespace dw4::game {

// One session. A check never stops play, and a smoke run never checks.
class GameUpdates {
public:
    void enable(bool enabled);
    void check();
    void finish();
    std::string status() const;
    bool ready() const;
    // At most once, when an update first becomes ready. Android can also
    // show the system confirmation again through F1 at the title.
    bool notify();
    void install();
    bool at_title = false;

private:
    bool enabled_ = false, notified_ = false;
    std::chrono::steady_clock::time_point poll_{};
#ifdef _WIN32
    update::WindowsUpdater windows_;
#endif
};

} // namespace dw4::game
