#pragma once

// The vertices as the renderer's buffers hold them, without OpenGL in here
// (the tests check the bytes), and the packing of a picture's streamed
// geometry: a running effect's particles are new quads in every step
// (GeometryData::streamed), so buffers of their own would be made and
// deleted for each effect part in each step. They all go into one vertex and
// one index list instead, which the renderer uploads once per picture into
// buffers it keeps (GlRenderer::stream_geometry), each part drawn from its
// own place in the index list.
#include "address_key.hpp"

#include "dw4/engine/scene_graph.hpp"

#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace dw4::game {

// The rows of the skinning palette's texture: the most bones a model may
// have. The game's largest model has 66 (tests/graphics_tests.cpp, "stream",
// reads every one).
inline constexpr int kPaletteRows = 128;

// Interleaved: position (12 bytes), normal (12), colour (4), texture
// coordinate (8), weights (8), blend indices (8).
inline constexpr std::size_t kVertexStride = 52;

// The geometry's vertices in that layout behind `out`'s: white without
// colours, bone 0 at weight 1 without weights.
void append_vertices(const engine::GeometryData& geometry, std::vector<std::uint8_t>& out);

class StreamPack {
public:
    // A part's place: its indices are moved to its own vertices in the
    // common list (OpenGL ES 3.0 draws without a base vertex).
    struct Part {
        std::uint32_t first_index{}, index_count{};
        bool has_colors{}, has_uvs{}, has_normals{};
    };
    // The picture's streamed geometry, in any order and with repeats and
    // nulls. False when it is what the lists already hold (a picture
    // presented between two steps): nothing to upload then.
    bool build(const std::vector<const engine::GeometryData*>& geometry);
    // Null: not in this picture (or a part without triangles).
    const Part* find(const engine::GeometryData* geometry) const;
    const std::vector<std::uint8_t>& vertices() const { return vertices_; }
    const std::vector<std::uint32_t>& indices() const { return indices_; }
    // The next build() packs again (the buffers went with their context).
    void forget();

private:
    std::vector<std::uint8_t> vertices_;
    std::vector<std::uint32_t> indices_;
    // (By address, never followed: held_ tells a part by its serial too.)
    std::unordered_map<AddressKey, Part> parts_;
    std::vector<std::pair<AddressKey, std::uint64_t>> held_, wanted_; // (with the serials)
};

} // namespace dw4::game
