// The console F1 menu's Digimon Lexicon (docs/CONSOLE_MENU.md 5): the list
// and an entry. (The PC's F1 menu has the same as a tab, f1_lexicon.cpp.)
#include "console_builder.hpp"

#include "lexicon_data.hpp"

#include <cstdlib>

namespace dw4::game::console {

// (Lane "menu": the pages. The category stands in no sidebar until
// category_roots names it.)
void lexicon_page(Builder& b, const std::string&) { b.page.valid = false; }

std::string lexicon_title(const std::string& sub) {
    const auto* kind = sub.rfind("kind.", 0) == 0 ? lexicon_kind(std::atoi(sub.c_str() + 5)) : nullptr;
    return kind ? kind->name : "Lexicon";
}

} // namespace dw4::game::console
