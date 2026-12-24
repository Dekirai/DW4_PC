#include "lexicon_texts.hpp"

namespace dw4::game {

// (Lane "menu".)
struct LexiconTexts::Impl {};

LexiconTexts::LexiconTexts() = default;
LexiconTexts::~LexiconTexts() = default;
const LexiconText* LexiconTexts::of(const engine::Engine&, int) { return nullptr; }

} // namespace dw4::game
