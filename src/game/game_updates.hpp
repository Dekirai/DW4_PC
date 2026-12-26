#pragma once

#ifdef _WIN32
#include "windows_update.hpp"
#endif
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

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
    // The program came without the extra form's model (form_file.hpp): the
    // check on Windows gets it from the program's own release, once. The
    // APK has it inside.
    bool wants_figure = false;
    std::vector<std::uint8_t> take_figure();

private:
    bool enabled_ = false, notified_ = false;
    std::chrono::steady_clock::time_point poll_{};
#ifdef _WIN32
    update::WindowsUpdater windows_;
#endif
};

} // namespace dw4::game
