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
//
// Both are whole pictures without a clear pixel: the figure with its shadow on
// the ground before a dark blue backdrop. The pages round the corners and draw
// the thin line around them.
#include "draw_digest.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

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

// What a kind is drawn as, everywhere the same, and the smallest file of the
// disc that has it. (Daemon as he is met first.)
struct LexiconModelSource {
    const char* model; // "e_nume"
    const char* file;  // a stage's package ("stag0001"), or a file of its own ("stag0202/separate/e_arachne.igb")
};
const LexiconModelSource* lexicon_model_source(int kind); // null: no such kind

class LexiconPictures {
public:
    static constexpr int kSmallSide = 192;        // pixels, drawn with twice as many
    static constexpr double kBetweenMet = 1.0;    // seconds between two pictures of kinds just met
    static constexpr double kKeepSeconds = 5.0;   // a small one that is on disk stays this long unasked
    static constexpr int kLetGo = 8;              // pictures the large one stays unasked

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
    // Nothing in it ends the game: a kind whose model cannot be read or drawn
    // is noted once and has no picture.
    void pass(GlRenderer& renderer, const engine::Engine& engine, double seconds);
    // The pages ask in every picture in which they show it, only for kinds
    // the book has found. Nothing yet: the tile stands, it is on its way.
    std::optional<LexiconPicture> small(int kind);
    // Partner art from the player's own selection screen, requested only on the farm.
    std::optional<LexiconPicture> partner(int pen);
    // The turning figure, `width` x `height` pixels large (a larger side than
    // GlRenderer::kMaxFigureSide: the same shape within it). Not asked for: it
    // is let go after a few pictures.
    std::optional<LexiconPicture> large(int kind, int width, int height);
    // Its texture and how many pictures it has shown: the same corners and
    // the same id say nothing about a new one.
    ChangingTexture turning() const;
    // The OpenGL context is another one (rebuild_graphics), or gone for good
    // (forget_graphics: no OpenGL call any more).
    void context_lost(bool for_good);

    // What has been done so far (tests).
    struct Work {
        std::size_t made{};     // small pictures drawn
        std::size_t read{};     // ... that came from the cache folder
        std::size_t written{};  // ... that went there
        std::size_t loads{};    // models a worker has got ready
        std::size_t failures{}; // kinds and files that could not be read, drawn or written
        double longest_ms{};    // the longest pass, on this thread
        std::string longest_at; // what it did
        std::size_t small_there{}; // small pictures in memory now
        bool large_there{}, resting{}; // resting: no figure, no file and no target is held
    };
    Work work() const;
    // Where a kind's small picture is kept ("": nowhere).
    std::filesystem::path file(int kind) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dw4::game
