#include "stream_geometry.hpp"

#include <cstring>

namespace dw4::game {

void append_vertices(const engine::GeometryData& g, std::vector<std::uint8_t>& out) {
    const std::size_t first = out.size(), n = g.positions.size();
    out.resize(first + n * kVertexStride, 0);
    const std::size_t wc = g.weight_count;
    for (std::size_t i = 0; i < n; ++i) {
        auto* p = out.data() + first + i * kVertexStride;
        std::memcpy(p, &g.positions[i], 12);
        if (!g.normals.empty()) std::memcpy(p + 12, &g.normals[i], 12);
        const std::uint32_t color = g.colors.empty() ? 0xffffffffu : g.colors[i];
        std::memcpy(p + 24, &color, 4);
        if (!g.texcoords.empty()) std::memcpy(p + 28, &g.texcoords[i * 2], 8);
        float weights[2]{1.0f, 0.0f}, indices[2]{0.0f, 0.0f};
        for (std::size_t k = 0; k < wc && k < 2; ++k) {
            weights[k] = g.weights[i * wc + k];
            indices[k] = float(g.blend_indices[i * wc + k]);
        }
        // One weight per vertex: 0x800F01BC transforms by the bone without
        // reading the weight.
        if (wc == 1) weights[0] = 1.0f;
        std::memcpy(p + 36, weights, 8);
        std::memcpy(p + 44, indices, 8);
    }
}

bool StreamPack::build(const std::vector<const engine::GeometryData*>& geometry) {
    wanted_.clear();
    for (const auto* g : geometry)
        if (g) wanted_.emplace_back(AddressKey(g), g->serial.value);
    if (wanted_ == held_) return false;
    held_.swap(wanted_);
    vertices_.clear();
    indices_.clear();
    parts_.clear();
    for (const auto* g : geometry) {
        if (!g || g->indices.empty() || g->positions.empty()) continue;
        const auto [part, fresh] = parts_.try_emplace(AddressKey(g));
        if (!fresh) continue;
        const auto base = std::uint32_t(vertices_.size() / kVertexStride);
        part->second = {std::uint32_t(indices_.size()), std::uint32_t(g->indices.size()), !g->colors.empty(), !g->texcoords.empty(),
                        !g->normals.empty()};
        append_vertices(*g, vertices_);
        for (const auto index : g->indices) indices_.push_back(base + index);
    }
    return true;
}

const StreamPack::Part* StreamPack::find(const engine::GeometryData* geometry) const {
    const auto found = parts_.find(AddressKey(geometry));
    return found == parts_.end() ? nullptr : &found->second;
}

void StreamPack::forget() {
    held_.clear();
    vertices_.clear();
    indices_.clear();
    parts_.clear();
}

} // namespace dw4::game
