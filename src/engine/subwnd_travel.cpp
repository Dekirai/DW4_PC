#include "subwnd_travel.hpp"

// Lane "travel": the window. Nothing opens it yet (travel::press answers
// false); should a program TRAVEL be asked for, it closes at once.

namespace dw4::engine::subwnd {
namespace {
struct TravelWindow : Window {
    void update(Engine&) override {
        selection = -1;
        running = false;
    }
};
} // namespace

std::unique_ptr<Window> make_travel_window() { return std::make_unique<TravelWindow>(); }

} // namespace dw4::engine::subwnd
