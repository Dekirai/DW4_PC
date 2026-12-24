#pragma once

// The PC's F1 menu: its tab "Lexicon" and, inside the tab "Achievements", the
// results after a boss. (The console menu has the same as pages:
// console_lexicon.cpp, console_results.cpp.)
#include "f1_actions.hpp"

namespace dw4::game {

struct HostView;

// Between BeginTabBar and EndTabBar; `flags`: the tab item's (a test run's
// DW4_MENU_TAB=Lexicon selects it).
void draw_lexicon_tab(HostView& view, F1Actions& actions, int flags);
// Inside the tab "Achievements", before its categories.
void draw_results_list(HostView& view, F1Actions& actions);

} // namespace dw4::game
