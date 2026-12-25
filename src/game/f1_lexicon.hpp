#pragma once

// The PC's F1 menu: its tab "Lexicon" and, inside the tab "Achievements", the
// results after a boss. (The console menu has the same as pages:
// console_lexicon.cpp, console_results.cpp.)
#include "f1_actions.hpp"
#include "lexicon_pictures.hpp"

#include <optional>
#include <string>

struct ImDrawList;
struct ImFont;

namespace dw4::game {

struct HostView;

// Between BeginTabBar and EndTabBar; `flags`: the tab item's (a test run's
// DW4_MENU_TAB=Lexicon selects it).
void draw_lexicon_tab(HostView& view, F1Actions& actions, int flags);
// A kind's place in both menus (px): a tile of its own colour with the picture
// on it, whole and in the middle; none yet: `letter` alone ("?" for a kind
// nobody met, which stands on a darker tile).
struct LexiconFigure {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float rounding = 0, letter_size = 0;
    float alpha = 1.0f;
    bool known = true;
    bool frame = false; // a thin line around it (the entry's large one)
    std::string letter;
    std::optional<LexiconPicture> picture;
};
void draw_lexicon_figure(ImDrawList& draw, ImFont* font, const LexiconFigure& figure);
// Inside the tab "Achievements", before its categories.
void draw_results_list(HostView& view, F1Actions& actions);

} // namespace dw4::game
