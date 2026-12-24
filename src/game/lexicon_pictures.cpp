#include "lexicon_pictures.hpp"

namespace dw4::game {

// (Lane "pictures": everything here.)
struct LexiconPictures::Impl {};

LexiconPictures::LexiconPictures() = default;
LexiconPictures::~LexiconPictures() = default;
void LexiconPictures::configure(std::filesystem::path, std::uint64_t) {}
void LexiconPictures::met(int) {}
void LexiconPictures::pass(GlRenderer&, const engine::Engine&, double) {}
std::optional<LexiconPicture> LexiconPictures::small(int) { return std::nullopt; }
std::optional<LexiconPicture> LexiconPictures::large(int, int, int) { return std::nullopt; }
void LexiconPictures::context_lost(bool) {}

} // namespace dw4::game
