// The scene graph's data side: what a document's objects are decoded into (geometry, transform sequences, texture
// samplers) and the cache of the nodes and attributes made from it (SceneCache). The traversal: scene_graph.cpp.
#include "dw4/engine/document_store.hpp"
#include "dw4/engine/scene_graph.hpp"

#include <algorithm>
#include <limits>

namespace dw4::engine {
namespace {

constexpr std::uint32_t kNullRef = 0xffffffffu;

std::vector<Vec3f> vec3_list(const ObjectView& list) {
    std::vector<Vec3f> out;
    if (!list) return out;
    const auto count = list.u32(2);
    const auto data = list.memory(4);
    if (data.size() < std::size_t(count) * 12) return out;
    out.resize(count);
    for (std::uint32_t i = 0; i < count; ++i)
        out[i] = {read_f32le(data, i * 12), read_f32le(data, i * 12 + 4), read_f32le(data, i * 12 + 8)};
    return out;
}

std::vector<Vec4f> vec4_list(const ObjectView& list) {
    std::vector<Vec4f> out;
    if (!list) return out;
    const auto count = list.u32(2);
    const auto data = list.memory(4);
    if (data.size() < std::size_t(count) * 16) return out;
    out.resize(count);
    for (std::uint32_t i = 0; i < count; ++i)
        out[i] = {read_f32le(data, i * 16), read_f32le(data, i * 16 + 4), read_f32le(data, i * 16 + 8), read_f32le(data, i * 16 + 12)};
    return out;
}

std::vector<std::int64_t> long_list(const ObjectView& list) {
    std::vector<std::int64_t> out;
    if (!list) return out;
    const auto count = list.u32(2);
    const auto data = list.memory(4);
    if (data.size() < std::size_t(count) * 8) return out;
    out.resize(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint64_t lo = read_u32le(data, i * 8), hi = read_u32le(data, i * 8 + 4);
        out[i] = static_cast<std::int64_t>((hi << 32) | lo);
    }
    return out;
}

std::vector<std::uint16_t> u16_list(const ObjectView& list) {
    std::vector<std::uint16_t> out;
    if (!list) return out;
    const auto count = list.u32(2);
    const auto data = list.memory(4);
    if (data.size() < std::size_t(count) * 2) return out;
    out.resize(count);
    for (std::uint32_t i = 0; i < count; ++i) out[i] = std::uint16_t(data[i * 2] | (data[i * 2 + 1] << 8));
    return out;
}

// igCompressedAnimationSequenceQS (fields 801C2E40): quantized keys, each
// component base + value * range (801E2F08 translation, 801E2E54 quaternion);
// a key time is (value & 0x7FFF) << 23 ns, bit 15 its sign (801E2F98).
std::unique_ptr<const TransformSequence> compressed_sequence(const ObjectView& input) {
    auto seq = std::make_unique<TransformSequence>();
    const auto translations = u16_list(input.ref(2));
    const auto quaternions = u16_list(input.ref(3));
    const auto times = u16_list(input.ref(4));
    const float translation_base = input.f32(5), translation_range = input.f32(6);
    const float quaternion_base = input.f32(7), quaternion_range = input.f32(8);
    auto value = [](std::uint16_t v, float base, float range) { return base + float(v) * range; };
    for (std::size_t k = 0; k + 2 < translations.size(); k += 3)
        seq->translations.push_back({value(translations[k], translation_base, translation_range),
                                     value(translations[k + 1], translation_base, translation_range),
                                     value(translations[k + 2], translation_base, translation_range)});
    for (std::size_t k = 0; k + 3 < quaternions.size(); k += 4)
        seq->rotations.push_back({value(quaternions[k], quaternion_base, quaternion_range),
                                  value(quaternions[k + 1], quaternion_base, quaternion_range),
                                  value(quaternions[k + 2], quaternion_base, quaternion_range),
                                  value(quaternions[k + 3], quaternion_base, quaternion_range)});
    for (const auto t : times) {
        const std::int64_t magnitude = std::int64_t(t & 0x7FFFu) << 23;
        seq->times.push_back((t & 0x8000u) ? -magnitude : magnitude);
    }
    seq->duration = input.i64(9);
    seq->play_mode = input.i32(10);
    // _drivenChannels (+0x38, slot 12: 1 translation, 2 quaternion) and
    // _interpolationMethod (+0x39..+0x3B, slot 13).
    seq->compressed = true;
    const auto channels = input.raw(12);
    seq->driven_channels = channels.empty() ? std::uint8_t(TransformSequence::translation | TransformSequence::quaternion) : channels[0];
    const auto methods = input.raw(13);
    for (std::size_t k = 0; k < 3 && k < methods.size(); ++k) seq->methods[k] = methods[k];
    seq->valid = !seq->times.empty();
    return seq;
}

void add_strip(std::vector<std::uint32_t>& out, const std::vector<std::uint32_t>& source, std::size_t start, std::size_t length) {
    for (std::size_t i = 2; i < length; ++i) {
        std::uint32_t a = source[start + i - 2], b = source[start + i - 1], c = source[start + i];
        if (i & 1u) std::swap(a, b);
        if (a == b || b == c || a == c) continue;
        out.push_back(a);
        out.push_back(b);
        out.push_back(c);
    }
}

} // namespace

GeometryData decode_geometry(const ObjectView& attr) {
    GeometryData g;
    try {
        const auto vertices = attr.ref(4);
        if (!vertices) { g.diagnostic = "no vertex array"; return g; }
        const auto count = vertices.u32(3);
        const auto table = vertices.memory(2);
        if (!count || table.size() < 80) { g.diagnostic = "empty vertex array"; return g; }
        const auto* document = vertices.document();
        auto stream = [&](int index) -> std::span<const std::uint8_t> {
            const auto ref = read_u32le(table, std::size_t(index) * 4);
            if (ref == kNullRef) return {};
            return document->memory(ref);
        };
        const auto positions = stream(0);
        if (positions.size() < std::size_t(count) * 12) { g.diagnostic = "short position stream"; return g; }
        g.positions.resize(count);
        g.bounds_min = {std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
        g.bounds_max = {-g.bounds_min.x, -g.bounds_min.y, -g.bounds_min.z};
        for (std::uint32_t i = 0; i < count; ++i) {
            auto& p = g.positions[i];
            p = {read_f32le(positions, i * 12), read_f32le(positions, i * 12 + 4), read_f32le(positions, i * 12 + 8)};
            g.bounds_min = {std::min(g.bounds_min.x, p.x), std::min(g.bounds_min.y, p.y), std::min(g.bounds_min.z, p.z)};
            g.bounds_max = {std::max(g.bounds_max.x, p.x), std::max(g.bounds_max.y, p.y), std::max(g.bounds_max.z, p.z)};
        }
        if (const auto normals = stream(1); normals.size() >= std::size_t(count) * 12) {
            g.normals.resize(count);
            for (std::uint32_t i = 0; i < count; ++i)
                g.normals[i] = {read_f32le(normals, i * 12), read_f32le(normals, i * 12 + 4), read_f32le(normals, i * 12 + 8)};
        }
        if (const auto colors = stream(2); colors.size() >= std::size_t(count) * 4) {
            g.colors.resize(count);
            for (std::uint32_t i = 0; i < count; ++i) g.colors[i] = read_u32le(colors, i * 4);
        }
        if (const auto uvs = stream(11); uvs.size() >= std::size_t(count) * 8) {
            g.texcoords.resize(std::size_t(count) * 2);
            for (std::uint32_t i = 0; i < count * 2; ++i) g.texcoords[i] = read_f32le(uvs, i * 4);
        }
        const auto format = vertices.raw(6);
        if (format.size() >= 2) {
            const std::uint32_t weights = format[1] & 0x0fu;
            const auto weight_data = vertices.memory(7);
            const auto index_data = vertices.memory(8);
            if (weights && weight_data.size() >= std::size_t(count) * 4 * weights && index_data.size() >= std::size_t(count) * weights) {
                g.weight_count = weights;
                g.weights.resize(std::size_t(count) * weights);
                for (std::size_t i = 0; i < g.weights.size(); ++i) g.weights[i] = read_f32le(weight_data, i * 4);
                g.blend_indices.assign(index_data.begin(), index_data.begin() + std::ptrdiff_t(std::size_t(count) * weights));
            }
        }
        // Source index list.
        std::vector<std::uint32_t> source;
        if (const auto index_array = attr.ref(5)) {
            const auto index_count = index_array.u32(3);
            const auto data = index_array.memory(2);
            const auto index_format = index_array.u32(4);
            if (index_format == 0 && data.size() >= std::size_t(index_count) * 2) {
                source.resize(index_count);
                for (std::uint32_t i = 0; i < index_count; ++i) source[i] = read_u16le(data, i * 2);
            } else if (data.size() >= std::size_t(index_count) * 4) {
                source.resize(index_count);
                for (std::uint32_t i = 0; i < index_count; ++i) source[i] = read_u32le(data, i * 4);
            }
        } else {
            source.resize(count);
            for (std::uint32_t i = 0; i < count; ++i) source[i] = i;
        }
        for (auto& index : source) if (index >= count) index = 0;
        const auto primitive = attr.u32(6);
        const auto primitives = attr.u32(7);
        std::vector<std::size_t> lengths;
        if (const auto length_array = attr.ref(13)) {
            const auto groups = length_array.u32(3);
            const auto data = length_array.memory(2);
            for (std::uint32_t i = 0; i < groups && (i + 1) * 4 <= data.size(); ++i) lengths.push_back(read_u32le(data, i * 4));
        }
        if (primitive == 3) {
            const std::size_t n = std::min<std::size_t>(source.size() / 3 * 3, std::size_t(primitives) * 3);
            g.indices.assign(source.begin(), source.begin() + std::ptrdiff_t(n ? n : source.size() / 3 * 3));
        } else if (primitive == 4) {
            if (lengths.empty()) lengths.push_back(source.size());
            std::size_t start = 0;
            for (auto length : lengths) {
                if (start + length > source.size()) break;
                add_strip(g.indices, source, start, length);
                start += length;
            }
        } else if (primitive == 5) {
            if (lengths.empty()) lengths.push_back(source.size());
            std::size_t start = 0;
            for (auto length : lengths) {
                if (start + length > source.size()) break;
                for (std::size_t i = 2; i < length; ++i) {
                    g.indices.push_back(source[start]);
                    g.indices.push_back(source[start + i - 1]);
                    g.indices.push_back(source[start + i]);
                }
                start += length;
            }
        } else {
            g.diagnostic = "unsupported primitive " + std::to_string(primitive);
            return g;
        }
        g.valid = !g.indices.empty();
    } catch (const std::exception& error) {
        g.diagnostic = error.what();
        g.valid = false;
    }
    return g;
}

std::unique_ptr<const TransformSequence> decode_sequence(const ObjectView& input) {
    if (!input) return nullptr;
    if (!input.is_a("igTransformSequence")) return input.is_a("igCompressedAnimationSequenceQS") ? compressed_sequence(input) : nullptr;
    auto seq = std::make_unique<TransformSequence>();
    seq->translations = vec3_list(input.ref(2));
    seq->rotations = vec4_list(input.ref(3));
    seq->scales = vec3_list(input.ref(4));
    seq->uniform = !input.raw(7).empty() && input.raw(7)[0] != 0;
    seq->play_mode = input.i32(8);
    seq->center = input.vec3(10).value_or(Vec3f{});
    seq->times = long_list(input.ref(11));
    seq->translation_tangents = vec3_list(input.ref(12));
    seq->rotation_tangents = vec3_list(input.ref(13));
    seq->scale_tangents = vec3_list(input.ref(14));
    seq->driven_channels = input.raw(15).empty() ? std::uint8_t(0) : input.raw(15)[0];
    const auto methods = input.raw(16);
    for (std::size_t k = 0; k < 3 && k < methods.size(); ++k) seq->methods[k] = methods[k];
    seq->time_offset = input.i64(17);
    seq->duration = input.i64(18);
    seq->valid = !seq->times.empty();
    return seq;
}

TextureSampler texture_sampler(const ObjectView& texture) {
    TextureSampler s;
    if (!texture) return s;
    // igTextureAttr::apply (0x800C3684..0x800C36B4) pushes _wrapS/_wrapT
    // (800FF6F4), _minFilter (800FF634) and _magFilter (800FF67C) into the
    // visual context's texture record; 800FE744 turns the IG wraps into GX
    // ones through 80490984 = {CLAMP, REPEAT, CLAMP, REPEAT}: GX never mirrors.
    const auto wrap = [](std::int32_t v) { return v >= 0 && v < 4 ? int(v & 1) : 1; };
    s.wrap_s = wrap(texture.i32(7, 1));
    s.wrap_t = wrap(texture.i32(8, 1));
    const auto image = texture.ref(12);
    // Palette images: the format table 804906A4 (+12) marks the IG formats
    // 1, 4 and 6 (GX C8 with the built-in TLUTs 804F887C) and the indexed
    // 0x10000 / 0x10001 / 0x10002 with their igClut (GX C8 / C4 / C14X2;
    // the game's indexed8 images are 0x10000). For them 800FE744 skips
    // GXInitTexObj (0x800FED84) and zeroes the TLUT stamp +152 (0x800FED94),
    // so the bind loop 800FCA9C rebuilds the object right after it with
    // GXInitTexObjCI (802563C4 at 0x800FCC34 / 0x800FCD4C; the stamp never
    // matches the generation, which starts at 1, 0x800FC6F8). That is
    // GXInitTexObj 80256178 with its defaults: mag
    // LINEAR (0x802561DC), min LINEAR (0x8025628C) or, mipmapped,
    // LIN_MIP_NEAR (0xA0, 0x80256204). The GXInitTexObjLOD of 800FE744
    // (0x800FEE50) ran before and is lost, so the attribute filters never
    // reach a palette texture; the wraps do.
    const auto format = image ? image.u32(11) : 0u;
    const bool palette = format == 1 || format == 4 || format == 6 || format == 0x10000 || format == 0x10001 || format == 0x10002;
    if (palette) {
        // Mipmapped: record +60 = _imageCount - 1 (0x800FE15C) or, with
        // _mipmapMode 1, the generated levels log2(min(w, h)) (0x800FE288).
        const auto w = image.u32(2), h = image.u32(3);
        const bool mipmapped = texture.i32(15, 1) > 1 || (texture.i32(10) == 1 && std::min(w, h) >= 2);
        s.mag_filter = 1;
        s.min_filter = mipmapped ? 4 : 1; // LINEAR_MIPMAP_NEAREST : LINEAR
    } else {
        // GXInitTexObjLOD (0x800FEE50) with the attribute filters, min
        // through 80414A40, mag through 80414A58.
        s.mag_filter = texture.i32(5, 1);
        s.min_filter = texture.i32(6, 1);
    }
    return s;
}

const Attribute* SceneCache::attribute(const ObjectView& view) {
    if (!view) return nullptr;
    const Key key{view.document(), view.reference()};
    if (auto found = attributes_.find(key); found != attributes_.end()) return found->second.get();
    auto owned = std::make_unique<Attribute>();
    fill_attribute(*owned, view);
    auto* raw = owned.get();
    attributes_.emplace(key, std::move(owned));
    return raw;
}

void SceneCache::reset_edited_attributes(const std::set<const Attribute*>& keep) {
    for (auto it = edited_.begin(); it != edited_.end();) {
        const auto found = attributes_.find({it->first, it->second});
        if (found == attributes_.end()) {
            it = edited_.erase(it);
            continue;
        }
        if (!keep.contains(found->second.get())) {
            *found->second = Attribute{};
            fill_attribute(*found->second, ObjectView(it->first, it->second));
            it = edited_.erase(it);
        } else {
            ++it;
        }
    }
}

void SceneCache::fill_attribute(Attribute& target, const ObjectView& view) {
    Attribute* a = &target;
    a->object = view;
    const auto& type = view.type();
    if (type == "igGeometryAttr1_5" || view.is_a("igGeometryAttr")) {
        a->kind = AttrKind::geometry;
    } else if (type == "igTextureBindAttr") {
        a->kind = AttrKind::texture_bind;
        a->unit = view.i32(5);
        a->texture = view.ref(4);
        if (a->texture) {
            a->image = a->texture.ref(12);
            a->sampler = texture_sampler(a->texture);
        }
    } else if (type == "igTextureStateAttr") {
        a->kind = AttrKind::texture_state;
        a->enabled = view.boolean(4);
        a->unit = view.i32(5);
    } else if (type == "igTextureMatrixStateAttr") {
        a->kind = AttrKind::texture_matrix_state;
        a->enabled = view.boolean(4);
        a->unit = view.i32(5);
    } else if (type == "igColorAttr") {
        a->kind = AttrKind::color;
        a->color = view.vec4(4).value_or(Vec4f{1, 1, 1, 1});
    } else if (type == "igMaterialAttr") {
        a->kind = AttrKind::material;
        a->f0 = view.f32(4);
        a->color = view.vec4(5).value_or(Vec4f{1, 1, 1, 1});
        a->ambient = view.vec4(6).value_or(Vec4f{0.2f, 0.2f, 0.2f, 1});
        a->emission = view.vec4(7).value_or(Vec4f{0, 0, 0, 1});
        a->specular = view.vec4(8).value_or(Vec4f{0, 0, 0, 1});
        a->e0 = view.i32(9);
    } else if (type == "igBlendFunctionAttr") {
        a->kind = AttrKind::blend_function;
        a->e0 = view.i32(4, 4);
        a->e1 = view.i32(5, 5);
        a->e2 = view.i32(6, 0);
    } else if (type == "igBlendStateAttr") {
        a->kind = AttrKind::blend_state;
        a->enabled = view.boolean(4);
    } else if (type == "igAlphaFunctionAttr") {
        a->kind = AttrKind::alpha_function;
        a->e0 = view.i32(4, 7);
        a->f0 = view.f32(5);
    } else if (type == "igAlphaStateAttr") {
        a->kind = AttrKind::alpha_state;
        a->enabled = view.boolean(4);
    } else if (type == "igDepthStateAttr") {
        a->kind = AttrKind::depth_state;
        a->enabled = view.boolean(4, true);
    } else if (type == "igDepthWriteStateAttr") {
        a->kind = AttrKind::depth_write_state;
        a->enabled = view.boolean(4, true);
    } else if (type == "igDepthFunctionAttr") {
        a->kind = AttrKind::depth_function;
        a->e0 = view.i32(4, 3);
    } else if (type == "igCullFaceAttr") {
        a->kind = AttrKind::cull_face;
        a->enabled = view.boolean(4);
        a->e0 = view.i32(5, 0); // 0 BACK, 1 FRONT (0x8048F570)
    } else if (type == "igLightingStateAttr") {
        a->kind = AttrKind::lighting_state;
        a->enabled = view.boolean(4);
    } else if (type == "igLightStateAttr") {
        a->kind = AttrKind::light_state;
        a->texture = view.ref(4); // the igLightAttr
        a->enabled = view.boolean(5);
        a->light = attribute(view.ref(4));
    } else if (type == "igLightAttr") {
        a->kind = AttrKind::light;
        a->e0 = view.i32(4);
        a->ambient = view.vec4(7).value_or(Vec4f{});
        a->color = view.vec4(8).value_or(Vec4f{1, 1, 1, 1});
        a->specular = view.vec4(9).value_or(Vec4f{});
        const auto direction = view.vec3(10).value_or(Vec3f{0, 0, -1});
        const auto position = view.vec3(6).value_or(Vec3f{});
        a->matrix(0, 0) = direction.x;
        a->matrix(0, 1) = direction.y;
        a->matrix(0, 2) = direction.z;
        a->matrix(1, 0) = position.x;
        a->matrix(1, 1) = position.y;
        a->matrix(1, 2) = position.z;
    } else if (type == "igFogAttr") {
        a->kind = AttrKind::fog;
        a->e0 = view.i32(4);
        a->f0 = view.f32(5);
        a->f1 = view.f32(6);
        a->emission = Vec4f{view.f32(7), 0, 0, 0};
        a->color = view.vec4(8).value_or(Vec4f{1, 1, 1, 1});
    } else if (type == "igFogStateAttr") {
        a->kind = AttrKind::fog_state;
        a->enabled = view.boolean(4);
    } else if (type == "igShadeModelAttr") {
        a->kind = AttrKind::shade_model;
        a->e0 = view.i32(4);
    } else if (type == "igModelViewMatrixAttr") {
        a->kind = AttrKind::model_view_matrix;
        a->matrix = view.mat4(4).value_or(Mat4{});
    } else if (type == "igProjectionMatrixAttr") {
        a->kind = AttrKind::projection_matrix;
        a->matrix = view.mat4(4).value_or(Mat4{});
    } else if (type == "igViewportAttr") {
        a->kind = AttrKind::viewport;
        a->viewport[0] = view.i32(4);
        a->viewport[1] = view.i32(5);
        a->viewport[2] = view.i32(6);
        a->viewport[3] = view.i32(7);
    } else if (type == "igColorMaskAttr") {
        a->kind = AttrKind::color_mask;
        for (int i = 0; i < 4; ++i) a->mask[i] = view.boolean(std::uint16_t(4 + i), true);
    } else if (type == "igVertexBlendStateAttr") {
        a->kind = AttrKind::vertex_blend_state;
        a->enabled = view.boolean(4);
    } else if (type == "igNormalizeNormalsStateAttr") {
        a->kind = AttrKind::normalize_normals;
        a->enabled = view.boolean(4);
    } else if (type == "igTextureCoordSourceAttr") {
        // Fields (registration 800AEFF4, size 0x18): [4] _source (+0xC),
        // [5] the texture coordinate set (+0x10), [6] _unit (+0x14). The
        // apply (800C3AA0 -> 800FF8F8 -> 800FF8D8) stores them per unit in
        // the visual context (+0x1FC / +0x23C) for the texgen setup 800FCEA8.
        a->kind = AttrKind::texcoord_source;
        a->e0 = view.i32(4);
        a->e1 = view.i32(5);
        a->unit = view.i32(6);
    }
}

Node* SceneCache::find(const IgbDocument* document, std::uint32_t reference) const {
    const auto found = nodes_.find(Key{document, reference});
    return found == nodes_.end() ? nullptr : found->second.get();
}

void SceneCache::release_document(const IgbDocument* document) {
    for (auto it = attributes_.begin(); it != attributes_.end();) {
        if (it->first.document == document) {
            geometry_.erase(it->second.get());
            it = attributes_.erase(it);
        } else ++it;
    }
    for (auto it = nodes_.begin(); it != nodes_.end();) {
        if (it->first.document == document) it = nodes_.erase(it);
        else ++it;
    }
    std::erase_if(sequences_, [document](const auto& entry) { return entry.first.document == document; });
    // The edited keys go too: a later document may take this one's address
    // (a stage loaded again), whose attributes nobody edited (round J: a stale
    // key named an attribute of the next stage as edited in the tick state, on
    // one member only; S2's visits after a fork).
    for (auto it = edited_.begin(); it != edited_.end();) {
        if (it->first == document) it = edited_.erase(it);
        else ++it;
    }
}

Node* SceneCache::node(const IgbDocument* document, std::uint32_t reference) {
    const Key key{document, reference};
    if (auto found = nodes_.find(key); found != nodes_.end()) return found->second.get();
    auto owned = std::make_unique<Node>();
    Node* n = owned.get();
    nodes_.emplace(key, std::move(owned));
    const ObjectView view(document, reference);
    n->object = view;
    n->name = std::string(view.str(2));
    const auto& type = view.type();
    // igNode [3] _bound: only igAABox volumes occur (an igAABox's [2] _min
    // and [3] _max).
    if (view.is_a("igNode"))
        if (const auto bound = view.ref(3); bound && bound.is_a("igAABox")) {
            n->has_bound = true;
            n->bound_min = bound.vec3(2).value_or(Vec3f{});
            n->bound_max = bound.vec3(3).value_or(Vec3f{});
        }
    auto children_from = [&](std::uint16_t slot) {
        for (const auto& child : view.list(slot))
            if (child && child.is_a("igNode")) n->children.push_back(node(child.document(), child.reference()));
    };
    auto attributes_from = [&](std::uint16_t slot, std::vector<const Attribute*>& out) {
        for (const auto& item : view.list(slot))
            if (item) if (const auto* a = attribute(item)) out.push_back(a);
    };
    if (type == "ParticleTimer") {
        // An igGeometry whose attributes are igParticleAttr draws; [11]
        // _timeRunning (the only stored timer field).
        n->kind = NodeKind::particle_timer;
        children_from(7);
        for (const auto& attr : view.list(8))
            if (attr && attr.type() == "igParticleAttr") n->particles.push_back(attr);
        n->timer.running = view.boolean(11, true);
    } else if (view.is_a("igGeometry")) {
        n->kind = NodeKind::geometry;
        std::vector<const Attribute*> attrs;
        attributes_from(8, attrs);
        for (const auto* a : attrs) {
            if (a->kind == AttrKind::geometry) n->geometries.push_back(a);
            else n->attributes.push_back(a);
        }
        children_from(7);
    } else if (type == "igLightSet") {
        n->kind = NodeKind::light_set;
        attributes_from(7, n->attributes);
    } else if (view.is_a("igSwitch")) {
        n->kind = NodeKind::switch_node;
        children_from(7);
        if (const auto mask = view.ref(8)) {
            const auto data = mask.memory(4);
            for (std::size_t i = 0; i + 4 <= data.size(); i += 4) n->mask.push_back(read_u32le(data, i));
        }
    } else if (type == "beCopyModelCtrl2") {
        n->kind = NodeKind::copy_model;
        children_from(7);
        if (auto m = view.mat4(8)) { n->matrix = *m; n->has_matrix = true; }
        if (const auto source = view.ref(12)) n->copy_source = node(source.document(), source.reference());
    } else if (view.is_a("beNodeAnim")) {
        n->kind = NodeKind::node_anim;
        children_from(7);
        NodeAnim anim;
        anim.start = view.i64(8);
        anim.loop_start = view.i64(9);
        anim.loop_end = view.i64(10);
        anim.fixed = view.i64(11);
        anim.first = view.boolean(12);
        anim.scale = view.f32(14, 1.0f);
        anim.bias = view.i64(15);
        anim.before = view.i64(16);
        anim.played = view.i64(17);
        if (view.is_a("beLoadingNode")) {
            anim.loading = true;
            anim.lock = view.i64(18);
            anim.play_limit = view.i64(19);
        }
        n->anim = anim;
    } else if (view.is_a("beModelCtrlNode2")) {
        n->kind = NodeKind::model_node;
        children_from(7);
        if (auto m = view.mat4(8)) { n->matrix = *m; n->has_matrix = true; }
        n->time_scale = view.f32(13, 1.0f);
        n->time_bias = view.i64(14);
    } else if (view.is_a("igTransform")) {
        n->kind = NodeKind::transform;
        children_from(7);
        if (auto m = view.mat4(8)) { n->matrix = *m; n->has_matrix = true; }
        n->texture_transform = (view.i32(9) & 8) != 0;
        n->sequence = sequence(view.ref(11));
    } else if (view.is_a("igBillboard")) {
        n->kind = NodeKind::billboard;
        n->billboard_mode = view.i32(8);
        n->billboard_axis = view.vec3(9).value_or(Vec3f{0, 0, 1});
        n->billboard_center = view.vec3(10).value_or(Vec3f{});
        children_from(7);
    } else if (view.is_a("igBlendMatrixSelect")) {
        n->kind = NodeKind::blend_matrix_select;
        attributes_from(8, n->attributes);
        children_from(7);
        if (const auto list = view.ref(10)) {
            const auto data = list.memory(4);
            const auto count = list.u32(2);
            for (std::uint32_t i = 0; i < count && (i + 1) * 4 <= data.size(); ++i)
                n->blend_indices.push_back(static_cast<std::int32_t>(read_u32le(data, i * 4)));
        }
    } else if (view.is_a("igModelViewMatrixBoneSelect")) {
        n->kind = NodeKind::bone_select;
        n->bone_index = view.i32(8, -1);
        children_from(7);
    } else if (view.is_a("igActor")) {
        n->kind = NodeKind::actor;
        children_from(7);
        if (auto m = view.mat4(14)) n->actor_matrix = *m;
        if (const auto appearance = view.ref(11)) {
            if (const auto skin = appearance.ref(3))
                if (const auto graph = skin.ref(3)) n->appearance_roots.push_back(node(graph.document(), graph.reference()));
            for (const auto& skin : appearance.list(4))
                if (skin) if (const auto graph = skin.ref(3)) n->appearance_roots.push_back(node(graph.document(), graph.reference()));
            for (const auto& extra : appearance.list(7))
                if (extra && extra.is_a("igNode")) n->appearance_roots.push_back(node(extra.document(), extra.reference()));
        }
    } else if (view.is_a("igLod")) {
        n->kind = NodeKind::lod;
        children_from(7);
        const auto floats = [&](std::uint16_t slot, std::vector<float>& out) {
            if (const auto list = view.ref(slot)) {
                const auto data = list.memory(4);
                const auto count = list.u32(2);
                for (std::uint32_t i = 0; i < count && (i + 1) * 4 <= data.size(); ++i) out.push_back(read_f32le(data, i * 4));
            }
        };
        floats(8, n->lod_ranges);
        floats(14, n->lod_hysteresis); // no shipped igLod has one (players: [0, 0, 10000] / [0, 0])
        n->lod_center = view.vec3(13).value_or(Vec3f{});
    } else if (view.is_a("igAttrSet")) {
        n->kind = NodeKind::attr_set;
        attributes_from(8, n->attributes);
        children_from(7);
    } else if (view.is_a("igCamera")) {
        n->kind = NodeKind::camera;
    } else if (type == "igProjectiveShadowShader") {
        n->kind = NodeKind::shadow_shader;
        children_from(7);
    } else if (type == "igTransformRecorder") {
        n->kind = NodeKind::transform_recorder;
        children_from(7);
    } else if (type == "igLightStateSet") {
        // A group whose light states ([8]) switch lights on for its children.
        n->kind = NodeKind::light_state_set;
        children_from(7);
        attributes_from(8, n->attributes);
    } else if (type == "beResetNode") {
        // 802C0B64: an igGroup (parent meta 801BF938, 36 bytes) with the
        // flags _isResetTime ([8], +0x20) and _isResetRotAndScale ([9],
        // +0x21) of the field table 804CFFC4. Only stagBS04 has them
        // (f_devl1e, f_devl1f2, f_devl1f3; all [8] 0, [9] 1).
        n->kind = NodeKind::reset_node;
        children_from(7);
        n->reset_time = view.boolean(8);
        n->reset_rot_scale = view.boolean(9);
    } else if (view.is_a("igGroup")) {
        n->kind = NodeKind::group;
        children_from(7);
    }
    return n;
}

const GeometryData* SceneCache::geometry(const Attribute* attribute) {
    if (!attribute) return nullptr;
    if (auto found = geometry_.find(attribute); found != geometry_.end()) return found->second.get();
    if (const auto* const stored = StoredDocument::of(attribute->object.document())) return stored->geometry(attribute->object.reference());
    return geometry_.emplace(attribute, std::make_unique<GeometryData>(decode_geometry(attribute->object))).first->second.get();
}

GeometryData* SceneCache::own_geometry(const Attribute* attribute) {
    const auto* const decoded = geometry(attribute);
    if (!decoded) return nullptr;
    auto& own = geometry_[attribute];
    if (!own) own = std::make_unique<GeometryData>(*decoded);
    return own.get();
}

const TransformSequence* SceneCache::sequence(const ObjectView& input) {
    if (!input) return nullptr;
    if (const auto* const stored = StoredDocument::of(input.document())) return stored->sequence(input.reference());
    const Key key{input.document(), input.reference()};
    if (const auto found = sequences_.find(key); found != sequences_.end()) return found->second.get();
    return sequences_.emplace(key, decode_sequence(input)).first->second.get();
}

} // namespace dw4::engine
