#pragma once

// The Digimon Lexicon's pictures: a small one of each kind this machine has
// met, and the large turning figure of the entry that is open. Both are made
// here from the player's own disc and never leave the device; the small ones
// are kept in the user's cache folder under the hash of the disc's data.
//
// A small picture is made when the kind is met, because its model is loaded
// then: before the scene is drawn, at most one a second, never at a boss's
// entrance. One that is missing (another device, a cleaned cache) comes from
// the kind's donor file on a worker, one at a time, when a page asks for it.
//
// Presentation only: the engine is read, the renderer stands exactly as
// before afterwards. A kind nobody met has no picture and no shape, and
// nothing is loaded for it: the pages show a tile with "?".
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>

namespace dw4::engine {
class Engine;
}

namespace dw4::game {

class GlRenderer;

// A texture of the current OpenGL context and the picture's part of it
// (u0, v0: its upper left corner). It stays valid until the next pass.
struct LexiconPicture {
    unsigned texture = 0;
    float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
    int width = 0, height = 0; // pixels
};

class LexiconPictures {
public:
    LexiconPictures();
    ~LexiconPictures();
    LexiconPictures(const LexiconPictures&) = delete;
    LexiconPictures& operator=(const LexiconPictures&) = delete;

    // Where the small pictures are kept (empty: only in memory, test runs)
    // and what tells one disc's from another's.
    void configure(std::filesystem::path cache_folder, std::uint64_t disc_hash);
    // The book has found this kind just now (lexicon.hpp lexicon_apply); its
    // model stands in the running stage.
    void met(int kind);
    // Once a picture, before the scene is drawn (host_view.cpp present_scene):
    // what is due is made, at most one thing. `seconds`: the HUD's clock.
    void pass(GlRenderer& renderer, const engine::Engine& engine, double seconds);
    // The pages ask in every picture in which they show it, only for kinds
    // the book has found. Nothing yet: the tile stands, it is on its way.
    std::optional<LexiconPicture> small(int kind);
    // The turning figure, `width` x `height` pixels large. Not asked for: it
    // is let go after a few pictures.
    std::optional<LexiconPicture> large(int kind, int width, int height);
    // The OpenGL context is another one (rebuild_graphics), or gone for good
    // (forget_graphics: no OpenGL call any more).
    void context_lost(bool for_good);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dw4::game
