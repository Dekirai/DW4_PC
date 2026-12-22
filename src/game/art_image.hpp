#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace dw4::game {

// An RGBA8 picture, rows top first, straight alpha.
struct ArtImage {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;
    ArtImage() = default;
    ArtImage(int w, int h) : width(w), height(h), rgba(std::size_t(w) * std::size_t(h) * 4, 0) {}
};

} // namespace dw4::game
