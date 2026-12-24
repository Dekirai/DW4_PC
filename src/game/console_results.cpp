// The console F1 menu's results after a boss (docs/CONSOLE_MENU.md 5): the
// list since the program started and one table. (The PC's F1 menu has the
// same inside its tab Achievements, f1_results.cpp.)
#include "console_builder.hpp"

#include "run_tracker.hpp"

#include <cstdlib>

namespace dw4::game::console {

// (Lane "panel": the pages, and their row on the achievements' page.)
void results_page(Builder& b, const std::string&) { b.page.valid = false; }

bool is_results_page(const std::string& id) { return id == "results" || id.rfind("run.", 0) == 0; }

std::string results_title(const std::string&) { return "Results"; }

} // namespace dw4::game::console
