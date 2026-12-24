#pragma once

// A kind's introduction card (name, type, attack, description) from the
// player's own disc, in the display language: the keys of lexicon_data.hpp in
// <stage>/separate/usa_pack.igb, read on a worker when an entry opens, the
// words through the same catalog as the story's (docs/L10N.md). 8 of the 34
// kinds have no card on the disc; the page then shows none and never makes
// one up.
#include <memory>
#include <optional>
#include <string>

namespace dw4::engine {
class Engine;
}

namespace dw4::game {

struct LexiconText { // UTF-8, line breaks as "\n"
    std::string type, attack, description;
};

class LexiconTexts {
public:
    LexiconTexts();
    ~LexiconTexts();
    LexiconTexts(const LexiconTexts&) = delete;
    LexiconTexts& operator=(const LexiconTexts&) = delete;

    // Null while it is on its way, and for a kind without a card. The first
    // call reads it.
    const LexiconText* of(const engine::Engine& engine, int kind);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dw4::game
