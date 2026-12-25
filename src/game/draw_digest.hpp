#pragma once

// Whether an ImGui picture is the one already on the screen: the Android
// version's lower screen is drawn and swapped only when this number changes
// (screen2_android.cpp).
#include <cstdint>

struct ImDrawData;

namespace dw4::game {

// A texture that is drawn anew under the same id (the Lexicon's turning
// figure): `pictures` counts what it has shown. id 0: none.
struct ChangingTexture {
    unsigned id = 0;
    std::uint64_t pictures = 0;
};

// The draw data's digest: vertices, indices and commands (with their
// textures), the size, whether a texture waits for an upload (the font atlas
// baked new glyphs), and the picture in `changing` where a command shows it.
// Never 0.
std::uint64_t draw_digest(const ImDrawData* data, int width, int height, const ChangingTexture& changing);

} // namespace dw4::game
