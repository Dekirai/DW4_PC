#include "global_map.hpp"

#include "gl_renderer.hpp"
#include "map_placement.hpp"
#include "online/presence.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace dw4::game {
namespace {

bool shown(const MapOptions& o, MapKind kind) {
    if (kind == MapKind::Own) return true;
    for (const auto& layer : kMapLayers)
        if (layer.kind == kind) return o.*layer.visible;
    return false;
}

void symbol(ImDrawList& draw, const MapMarker& m, float x, float y, float s) {
    const ImVec2 p{x, y};
    const auto at = [&](float dx, float dy) { return ImVec2(x + dx * s, y + dy * s); };
    constexpr auto dark = IM_COL32(4, 17, 38, 250);
    constexpr auto aqua = IM_COL32(93, 242, 255, 255);
    constexpr auto gold = IM_COL32(255, 217, 115, 255);
    const auto diamond = [&](float r, ImU32 c) { draw.AddQuadFilled(at(0, -r), at(r, 0), at(0, r), at(-r, 0), c); };
    const auto line = [&](ImVec2 a, ImVec2 b, ImU32 c) { draw.AddLine(a, b, c, 1.5f * s); };
    switch (m.kind) {
    case MapKind::Own: {
        const float dx = std::sin(m.yaw), dy = std::cos(m.yaw);
        const auto tip = [&](float ahead, float across) { return at(ahead * dx - across * dy, ahead * dy + across * dx); };
        draw.AddCircleFilled(p, 12 * s, IM_COL32(23, 212, 255, 75), 28);
        draw.AddCircleFilled(p, 9.5f * s, IM_COL32(0, 30, 60, 215), 28);
        draw.AddCircle(p, 10 * s, aqua, 28, s);
        draw.AddTriangleFilled(tip(9, 0), tip(-6, 6), tip(-2.8f, 0), IM_COL32(155, 243, 255, 255));
        draw.AddTriangleFilled(tip(9, 0), tip(-2.8f, 0), tip(-6, -6), IM_COL32_WHITE);
        break;
    }
    case MapKind::Team:
    case MapKind::Remote: {
        const bool team = m.kind == MapKind::Team;
        draw.AddCircleFilled(p, 5.5f * s, dark, 16);
        draw.AddCircle(p, 4 * s, team ? IM_COL32(160, 185, 255, 255) : IM_COL32(90, 182, 255, 255), 16, 1.6f * s);
        if (team) draw.AddCircleFilled(p, 2.4f * s, IM_COL32(112, 145, 255, 255), 12);
        break;
    }
    case MapKind::Boss:
        draw.AddCircleFilled(p, 7 * s, IM_COL32(135, 21, 64, 255), 16);
        draw.AddCircle(p, 7 * s, gold, 16, 1.5f * s);
        draw.AddCircleFilled(at(0, -1), 3.8f * s, IM_COL32_WHITE, 12);
        for (float side : {-1.f, 1.f}) draw.AddCircleFilled(at(side * 1.6f, -1), s, dark, 8);
        line(at(-2, 3), at(2, 3), IM_COL32_WHITE);
        break;
    case MapKind::Box:
        draw.AddRectFilled(at(-4, -3.5f), at(4, 3.5f), dark);
        draw.AddRectFilled(at(-3, -2.5f), at(3, 2.5f), gold);
        line(at(-3, 0), at(3, 0), IM_COL32(135, 79, 16, 235));
        break;
    case MapKind::Npc:
    case MapKind::Exit:
    case MapKind::Save: {
        const auto ink = m.kind == MapKind::Save ? IM_COL32(104, 255, 176, 255) : aqua;
        draw.AddRectFilled(at(-6, -6), at(6, 6), dark, s);
        draw.AddRect(at(-5.3f, -5.3f), at(5.3f, 5.3f), ink, s, 0, 1.25f * s);
        if (m.kind == MapKind::Npc) {
            line(at(-2, 3), at(-2, -3), IM_COL32_WHITE);
            line(at(-2, -3), at(2, 3), IM_COL32_WHITE);
            line(at(2, 3), at(2, -3), IM_COL32_WHITE);
        } else if (m.kind == MapKind::Save) {
            draw.AddRectFilled(at(-3, -3), at(3, 3), ink);
            draw.AddRectFilled(at(-1, -3), at(1, -1), dark);
            draw.AddRectFilled(at(-2, 1), at(2, 3), dark);
        } else {
            line(at(-3, 3), at(3, -3), ink);
            line(at(-1, -3), at(3, -3), ink);
            line(at(3, -3), at(3, 1), ink);
        }
        break;
    }
    case MapKind::Spawner:
        draw.AddCircle(p, 3.5f * s, IM_COL32(255, 143, 98, 255), 12, 1.5f * s);
        break;
    case MapKind::Enemy:
    case MapKind::Item:
    case MapKind::Interactive:
        diamond(5, dark);
        diamond(3.75f, m.kind == MapKind::Enemy ? IM_COL32(255, 80, 63, 255) : m.kind == MapKind::Item ? aqua : gold);
        break;
    }
}

} // namespace

void GlobalMap::legend(const MapLayer& layer) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetFrameHeight();
    symbol(*ImGui::GetWindowDrawList(), {layer.kind, 0, 0}, p.x + h * 0.5f, p.y + h * 0.5f, h / 20.f);
    ImGui::Dummy({h, h});
    ImGui::SameLine();
}

GlobalMap::~GlobalMap() {
    if (texture_) glDeleteTextures(1, &texture_);
}

void GlobalMap::new_stage() {
    built_ = false;
    reader_ = {};
    nodes_.clear();
    filtered_.clear();
}

const std::vector<engine::DrawItem>& GlobalMap::replace_floor(engine::Engine& engine, const std::vector<engine::DrawItem>& items) {
    const auto* models = engine.get<engine::ModelCtrlManager>();
    if (!models) return items;
    // The cursor instances share geometry. Follow only the two recorder
    // classes and de-duplicate their subtrees as in the floor_map test.
    nodes_.clear();
    const auto add = [&](auto& visit, const engine::Node* n, int depth) -> void {
        if (!n || depth > 96 || !nodes_.insert(AddressKey(n)).second) return;
        for (auto* child : n->children) visit(visit, child, depth + 1);
    };
    for (const auto& model : models->rams()) {
        if (!model->generated || !model->node || !model->info_name.starts_with("j_map")) continue;
        const auto kind = model->info.str(7);
        if (kind == "KIND_MAPBASE" || kind == "KIND_MAPCURSOR") add(add, model->node, 0);
    }
    if (nodes_.empty()) return items;
    filtered_.clear();
    for (const auto& item : items)
        if (!nodes_.contains(AddressKey(item.node))) filtered_.push_back(item);
    return filtered_;
}

void GlobalMap::upload(engine::Engine& engine) {
    auto* manager = engine.get<engine::HitLandManager>();
    if (!manager) {
        built_ = false;
        return;
    }
    const auto& world = manager->world();
    // Another load has another floor. The host says so too (new_stage), but a
    // restore that undoes a load may lead to the same stage name and serial.
    if (const auto mark = stage_mark(engine); mark_ != mark) {
        mark_ = mark;
        built_ = false;
    }
    if (built_) {
        for (std::size_t i = 0; i < groups_.size(); ++i)
            if (world.group_enabled(groups_[i]) != states_[i]) built_ = false;
        if (built_ && texture_) return;
    }
    if (!built_) {
        groups_.clear();
        for (const auto& t : world.triangles())
            if (t.kind & 3u) groups_.push_back(t.group);
        std::sort(groups_.begin(), groups_.end());
        groups_.erase(std::unique(groups_.begin(), groups_.end()), groups_.end());
        states_.clear();
        for (auto group : groups_) states_.push_back(world.group_enabled(group));
        floor_ = build_map_floor(world.triangles(), world);
#ifdef DW4_STEAMVR
        relief_.clear();
#endif
        built_ = true;
    }
    if (floor_.pixels.empty()) return;
    int bound = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    if (!texture_) glGenTextures(1, &texture_);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, floor_.width, floor_.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, floor_.pixels.data());
    // Keep the banks visible when the whole floor occupies a few hundred
    // pixels. Sample the smaller levels as the view zooms out.
    using GenerateMipmap = void(APIENTRY*)(GLenum);
    const auto generate = reinterpret_cast<GenerateMipmap>(SDL_GL_GetProcAddress("glGenerateMipmap"));
    if (generate) generate(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, generate ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, unsigned(bound));
}

std::optional<MapView> GlobalMap::prepare(engine::Engine& engine, int own_slot, std::span<const online::RemoteSample> remote,
                                         const MapOptions& options, float width, float height, const std::optional<HudPart>& results,
                                         HudPlacement placement) {
    if (!options.enabled || !engine.presenting() || engine.loading()) return {};
    return map_placement(engine, own_slot, remote, options, width, height, reader_, markers_, [&]() -> const MapFloor* {
        upload(engine);
        return built_ && texture_ && !floor_.pixels.empty() ? &floor_ : nullptr;
    }, results, placement);
}

#ifdef DW4_STEAMVR
bool GlobalMap::prepare_vr(engine::Engine& engine, int own_slot, std::span<const online::RemoteSample> remote,
                           const MapOptions& options, HudPlacement placement) {
    // Both eyes share the same world extent even with asymmetric projections.
    vr_view_ = prepare(engine, own_slot, remote, options, 960.f, 720.f, {}, placement);
    if (!vr_view_ || vr_view_->side <= 0) return false;
    if (relief_.empty())
        if (auto* land=engine.get<engine::HitLandManager>()) sample_relief(land->world());
    vr_options_ = options;
    vr_opacity_ = placement.opacity;
    return true;
}

void GlobalMap::draw_vr(ImDrawList& draw, float x, float y, float side) const {
    if (!vr_view_ || vr_view_->side <= 0 || !built_ || !texture_ || !std::isfinite(side) || side < 16) return;
    auto v = *vr_view_;
    v.left = x;
    v.top = y;
    v.scale *= side / v.side;
    v.side = side;
    paint(draw, v, std::clamp(side / 200.f, 0.65f, 3.0f), vr_options_, vr_opacity_);
}

// The texture supplies the outline, exits and walls. Elevation comes from
// the same enabled collision groups, at a bounded number of grid samples.
// A bridge and the path directly below it share the uppermost surface.
void GlobalMap::sample_relief(const engine::CollisionWorld& world) {
    if (floor_.width<=0 || floor_.height<=0 || floor_.density<=0) return;
    constexpr int stride=kCells+1;
    constexpr float empty=-1.e7f;
    relief_.assign(stride*stride,empty);
    auto grid=[&](engine::Vec3f p) {
        return engine::Vec3f{(p.x-floor_.x)*floor_.density*kCells/floor_.width,p.y,
                             (p.z-floor_.z)*floor_.density*kCells/floor_.height};
    };
    auto bounded=[](engine::Vec3f p) {
        return std::abs(p.x)<1.e6f && std::abs(p.y)<1.e6f && std::abs(p.z)<1.e6f;
    };
    for (const auto& t:world.triangles()) {
        if (!(t.kind&1u) || !world.group_enabled(t.group) || !bounded(t.a) || !bounded(t.b) || !bounded(t.c)) continue;
        const auto a=grid(t.a), b=grid(t.b), c=grid(t.c);
        const float det=(b.z-c.z)*(a.x-c.x)+(c.x-b.x)*(a.z-c.z);
        if (std::abs(det)<1.e-7f) continue;
        const int x0=std::max(0,int(std::ceil(std::min({a.x,b.x,c.x}))));
        const int x1=std::min(kCells,int(std::floor(std::max({a.x,b.x,c.x}))));
        const int z0=std::max(0,int(std::ceil(std::min({a.z,b.z,c.z}))));
        const int z1=std::min(kCells,int(std::floor(std::max({a.z,b.z,c.z}))));
        for(int z=z0;z<=z1;++z) for(int x=x0;x<=x1;++x) {
            const float u=((b.z-c.z)*(x-c.x)+(c.x-b.x)*(z-c.z))/det;
            const float v=((c.z-a.z)*(x-c.x)+(a.x-c.x)*(z-c.z))/det;
            if (u<-.0001f || v<-.0001f || u+v>1.0001f) continue;
            auto& dst=relief_[z*stride+x];
            dst=std::max(dst,c.y+u*(a.y-c.y)+v*(b.y-c.y));
        }
    }
    float low=1.e7f,high=empty;
    for (float h:relief_) if (h>empty) { low=std::min(low,h); high=std::max(high,h); }
    if (high<=low) { std::fill(relief_.begin(),relief_.end(),0.f); return; }
    // Extend the lip of a path by one grid step, preventing the final
    // triangles at the edge of a raised platform from curling down.
    const auto sample=relief_;
    for(int z=0;z<stride;++z) for(int x=0;x<stride;++x) {
        auto& dst=relief_[z*stride+x];
        if (dst==empty) {
            for(int dz=-1;dz<=1;++dz) for(int dx=-1;dx<=1;++dx) {
                if (x+dx<0 || z+dz<0 || x+dx>=stride || z+dz>=stride) continue;
                dst=std::max(dst,sample[(z+dz)*stride+x+dx]);
            }
        }
        dst=(std::max(low,dst)-low)*std::min(.15f/(high-low),1.6f/floor_.extent());
    }
}

void GlobalMap::draw_vr_table(ImDrawList& draw, const engine::FrameCamera& eye, const engine::Mat4& eye_to_head,
                              float width,float height,float scale) const {
    constexpr int stride=kCells+1;
    if (!vr_view_ || !built_ || !texture_ || relief_.size()!=stride*stride ||
        !(width>0 && height>0) || !std::isfinite(scale)) return;
    engine::Mat4 to_eye;
    if (!engine::invert(eye_to_head,to_eye)) return;
    const float span=.78f*std::clamp(scale,.6f,1.4f);
    const float extent=float(std::max(floor_.width,floor_.height));
    const float w=span*floor_.width/extent, h=span*floor_.height/extent;
    auto project=[&](float u,float v,float altitude) {
        const float x=(u-.5f)*w, z=(v-.5f)*h, y=altitude*span;
        const auto p=engine::transform_point({x,.67f*y-.742f*z+.053f,.742f*y+.67f*z-1.16f},to_eye);
        const float d=std::max(.15f,-p.z);
        return ImVec2{.5f*width*(1.f-eye.projection(2,0)+p.x*eye.projection(0,0)/d),
                      .5f*height*(1.f+eye.projection(2,1)-p.y*eye.projection(1,1)/d)};
    };
    const auto a=project(-.02f,-.02f,-.022f), b=project(1.02f,-.02f,-.022f);
    const auto c=project(1.02f,1.02f,-.022f), d=project(-.02f,1.02f,-.022f);
    draw.AddQuadFilled(a,b,c,d,IM_COL32(4,17,38,227));
    draw.AddQuad(a,b,c,d,IM_COL32(88,209,243,216),1.8f);
    // Keep ImGui's 16-bit index space valid even on builds without
    // renderer vertex offsets. Both eyes use the same heightfield.
    if (sizeof(ImDrawIdx)==2 && draw._VtxCurrentIdx+stride*stride>=65535) return;
    draw.PushTexture(ImTextureID(std::uintptr_t(texture_)));
    draw.PrimReserve(kCells*kCells*6,stride*stride);
    const auto base=draw._VtxCurrentIdx;
    for(int z=0;z<stride;++z) for(int x=0;x<stride;++x) {
        const float u=float(x)/kCells, v=float(z)/kCells;
        const float alt=relief_[z*stride+x];
        const int light=std::clamp(195+int(alt*400.f),195,255);
        draw.PrimWriteVtx(project(u,v,alt),{u,v},IM_COL32(light,light,255,255));
        if (x==kCells || z==kCells) continue;
        const int i=z*stride+x;
        for(int p : {i,i+1,i+stride,i+stride,i+1,i+stride+1}) draw.PrimWriteIdx(ImDrawIdx(base+p));
    }
    draw.PopTexture();
    const float marker_scale=std::clamp(span*height*.00094f,.65f,2.4f);
    for(const auto& marker:markers_) {
        if (!shown(vr_options_,marker.kind)) continue;
        const float u=(marker.x-floor_.x)*floor_.density/floor_.width;
        const float v=(marker.z-floor_.z)*floor_.density/floor_.height;
        if (!(u>=0 && u<=1 && v>=0 && v<=1)) continue;
        const float alt=relief_[int(std::lround(v*kCells))*stride+int(std::lround(u*kCells))];
        const auto foot=project(u,v,alt), p=project(u,v,alt+.022f);
        draw.AddLine(foot,p,IM_COL32(108,210,252,235),marker_scale);
        auto pin=marker;
        if (pin.kind==MapKind::Own) {
            const auto tip=project(u+std::sin(pin.yaw)*.02f*span/w,v+std::cos(pin.yaw)*.02f*span/h,alt+.022f);
            pin.yaw=std::atan2(tip.x-p.x,tip.y-p.y);
        }
        symbol(draw,pin,p.x,p.y,marker_scale);
    }
}
#endif

void GlobalMap::draw(engine::Engine& engine, int own_slot, std::span<const online::RemoteSample> remote,
                     const MapOptions& options, const Viewport& viewport, int window_height, const std::optional<HudPart>& results,
                     HudPlacement placement) {
    hide();
    if (viewport.width <= 0 || viewport.height <= 0 || !ImGui::GetCurrentContext()) return;
    // Viewport is bottom-up in framebuffer pixels. ImGui is top-down in
    // logical points. Use the actual 3D viewport, including letterboxing.
    const auto dpi = ImGui::GetIO().DisplayFramebufferScale;
    if (dpi.x <= 0 || dpi.y <= 0) return;
    const auto placed = prepare(engine, own_slot, remote, options, float(viewport.width) / dpi.x, float(viewport.height) / dpi.y,
                                results, placement);
    if (!placed) return;
    auto v = *placed;
    v.left += float(viewport.x) / dpi.x;
    v.top += float(window_height - viewport.y - viewport.height) / dpi.y;
    if (v.side < 16) return;
    const float s = std::clamp(std::min(v.side / 200.f, float(viewport.height) / (720.f * dpi.y)), 0.65f, 3.0f);
    const ImVec2 br{v.left + v.side, v.top + v.side};
    below_ = br.y / ImGui::GetIO().DisplaySize.y;
    box_ = {v.left - 2, v.top - 2, br.x + 2, br.y + 2};
    paint(*ImGui::GetBackgroundDrawList(), v, s, options, placement.opacity);
}

void GlobalMap::paint(ImDrawList& draw, const MapView& v, float s, const MapOptions& options, int opacity) const {
    const ImVec2 tl{v.left, v.top}, br{v.left + v.side, v.top + v.side};
    const int first = draw.VtxBuffer.Size;
    const int alpha = 255 * options.opacity / 100;
    draw.AddRectFilled({tl.x - 2, tl.y - 2}, {br.x + 2, br.y + 2}, IM_COL32(1, 8, 19, alpha / 2), 3 * s);
    draw.AddRectFilledMultiColor(tl, br, IM_COL32(10, 23, 44, alpha), IM_COL32(16, 31, 57, alpha),
                                IM_COL32(6, 15, 33, alpha), IM_COL32(9, 21, 39, alpha));
    draw.PushClipRect(tl, br, true);
    const float left = v.screen_x(floor_.x), top = v.screen_y(floor_.z);
    const float ratio = v.scale / floor_.density;
    draw.AddImage(ImTextureID(std::uintptr_t(texture_)), {left, top}, {left + floor_.width * ratio, top + floor_.height * ratio},
                  {0, 0}, {1, 1}, IM_COL32(255, 255, 255, alpha));
    for (const auto& m : markers_) {
        if (!shown(options, m.kind)) continue;
        const float x = v.screen_x(m.x), y = v.screen_y(m.z);
        if (x >= tl.x && x <= br.x && y >= tl.y && y <= br.y) symbol(draw, m, x, y, s);
    }
    draw.PopClipRect();
    draw.AddRect(tl, br, IM_COL32(90, 167, 213, 190), 2 * s, 0, s);
    for (float dx : {-1.f, 1.f})
        for (float dy : {-1.f, 1.f}) {
            const ImVec2 corner{dx > 0 ? tl.x : br.x, dy > 0 ? tl.y : br.y};
            draw.AddLine(corner, {corner.x + dx * 11 * s, corner.y}, IM_COL32(112, 235, 255, 255), 2 * s);
            draw.AddLine(corner, {corner.x, corner.y + dy * 11 * s}, IM_COL32(112, 235, 255, 255), 2 * s);
        }
    // The normal map opacity affects only its floor. Layout opacity includes
    // the frame and markers, without changing their individual fades.
    if (opacity < 100) {
        for (int i = first; i < draw.VtxBuffer.Size; ++i) {
            auto& colour = draw.VtxBuffer[i].col;
            const auto a = ((colour >> IM_COL32_A_SHIFT) & 255u) * unsigned(opacity) / 100;
            colour = (colour & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
        }
    }
}

} // namespace dw4::game
