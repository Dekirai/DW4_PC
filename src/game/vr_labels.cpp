#include "vr_labels.hpp"

#include "global_map.hpp"
#include "vr_device.hpp"
#include "vr_social.hpp"
#include "hud_insert.hpp"
#include "hud_next_level.hpp"
#include "dw4/engine/managers.hpp"

#include <imgui.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>

namespace dw4::game {

void VrLabels::add_preview(const engine::FrameCamera& center) {
    engine::Mat4 world;
    if (!font || !engine::invert(center.view, world)) return;
    auto& partner = tags.emplace_back();
    partner.key = 0x100;
    partner.name = "VR Partner";
    partner.vr = true;
    partner.head = engine::transform_point({-3.f, 4.f, -24.f}, world);
    partner.level = 42;
    partner.hp = 80;
    partner.max_hp = partner.max_mp = 100;
    partner.mp = 60;
    players = std::max(players, 2);
}

// Hide only this player's native vitals. The game's own HP digits are
// the visibility signal. Never replace a vehicle meter or an unseen panel.
void VrLabels::move_status(const HudContext& hud, std::vector<engine::DrawItem>& items, bool next_lines) {
    const auto* sys = hud.engine.get<engine::GameSystem>();
    const auto* models = hud.engine.get<engine::ModelCtrlManager>();
    const auto* numbers = hud.engine.get<engine::NumberCtrlManager>();
    if (!sys || !models || !numbers) return;
    const int slot = hud.slots.own;
    const auto& player = sys->players[slot];
    if (!player.joined || !player.stats.ready || player.max_hp <= 0) return;
    const auto* hp = drawn_item(hud.items, numbers->geometry_node("hpnm", slot));
    const auto* mp = drawn_item(hud.items, numbers->geometry_node("mpnm", slot));
    const auto* lv = numbers->geometry_node("lvnm", slot);
    if (!hp || !mp || !lv) return;
    std::array<const engine::Node*, 4> panels{};
    for (const auto& ram : models->rams()) {
        if (!ram->generated || ram->index != slot || !ram->node) continue;
        const std::string_view name = ram->info_name;
        if (name.size() == 9 && name.starts_with("i_stpnl0") && name.back() >= '1' && name.back() <= '4')
            panels[name.back() - '1'] = ram->node;
    }
    if (!panels[0]) return;
    if (left.visible)
        status = Vitals{player.hp, player.max_hp, player.mp, player.max_mp, player.stats.fight_level(),
                        hud_level_line(player.stats, next_lines)};
    std::erase_if(items, [&](const engine::DrawItem& item) {
        // Charge and weapon overlays share the HP anchor but not its instance.
        if (item.node == hp->node) return item.instance == hp->instance;
        if (item.node == mp->node) return item.instance == mp->instance;
        return item.node == lv || (item.owner && std::find(panels.begin(), panels.end(), item.owner) != panels.end());
    });
}

namespace {
void draw_status(ImDrawList& list, ImFont* font, const VrLabels::Vitals& v, VrPanel box) {
    if (box.width < 32 || box.height < 16) return;
    const float x = box.x, y = box.y, w = box.width, h = box.height;
    const float pad = w * .05f;
    const auto white = IM_COL32(241, 252, 255, 255), ice = IM_COL32(119, 228, 255, 255);
    list.AddRectFilled({x, y}, {x+w, y+h}, IM_COL32(6, 15, 35, 241), pad);
    list.AddRect({x, y}, {x+w, y+h}, IM_COL32(70, 195, 234, 237), pad, 0, std::max(1.f, w * .007f));
    const auto label = [&](float offset, float size, const std::string& text, ImU32 colour, bool right = false) {
        const float left = right ? x+w-pad-font->CalcTextSizeA(size, w, 0.f, text.c_str()).x : x+pad;
        list.AddText(font, size, {left, y+h*offset}, colour, text.c_str());
    };
    label(.066f, h*.15f, "LV " + std::to_string(v.level), ice);
    if (!v.next.empty()) label(.08f, std::min(h*.132f, w*.95f / float(v.next.size())), v.next, white, true);
    const auto bar = [&](float offset, const char* text, int value, int maximum, ImU32 colour) {
        label(offset, h*.16f, text, colour);
        label(offset, h*.16f, std::to_string(value) + " / " + std::to_string(maximum), white, true);
        const float top = y + h*(offset+.18f);
        const float fill = std::clamp(float(value) / std::max(1, maximum), 0.f, 1.f);
        list.AddRectFilled({x+pad, top}, {x+w-pad, top+h*.068f}, IM_COL32(52, 65, 87, 255), 2.f);
        if (fill > 0) list.AddRectFilled({x+pad, top}, {x+pad+(w-2*pad)*fill, top+h*.068f}, colour, 2.f);
    };
    bar(.295f, "HP", v.hp, v.max_hp, v.hp <= v.max_hp/4 ? IM_COL32(255, 108, 80, 255) : IM_COL32(92, 242, 170, 255));
    bar(.635f, "MP", v.mp, v.max_mp, IM_COL32(108, 180, 255, 255));
}
} // namespace

void VrLabels::draw(const engine::FrameCamera& eye, int width, int height, const engine::Mat4& eye_to_head, const VrComfort& cfg) const {
    if ((tags.empty() && !map && !status && !device && !social && !laser) || !font || !ImGui::GetCurrentContext() || !ImGui::GetFrameCount()) return;
    LabelView view;
    view.camera = eye;
    view.wide_width = float(width);
    view.window_height = view.wide_height = float(height);
    const float scale = std::max(0.5f, float(height) * float(scale_percent) / 96000.f);

    // The desktop UI frame starts after submission. Use its font and drawing
    // primitives, with a private eye-sized draw list. No depth readback or
    // desktop stacking history (which would advance twice per picture).
    ImDrawList list(ImGui::GetDrawListSharedData());
    auto* atlas = font->OwnerAtlas;
    for (int attempt = 0; attempt < 2; ++attempt) {
        auto* texture = atlas->TexData;
        list._ResetForNewFrame();
        list.PushTexture(atlas->TexRef);
        list.PushClipRect({0.f, 0.f}, {float(width), float(height)});
        if (!tags.empty()) draw_overhead_labels(&list, tags, view, rule, players, scale, numbers, font, seconds);
        const bool both = status && map && right.visible;
        const float size = cfg.hud_size * .01f;
        if (status)
            draw_status(list, font, *status, wrist_panel(left, eye_to_head, eye.projection, width, height, false, both, size));
        if (map && right.visible && !(device && device->map_open())) {
            const auto box = wrist_panel(right, eye_to_head, eye.projection, width, height, true, both, size * map_scale);
            map->draw_vr(list, box.x, box.y, box.width);
        } else if (map && !(device && device->map_open())) {
            const auto hud = vr_hud(eye.projection, width, height, eye_to_head(3, 0), cfg);
            const float side = .29f * hud.height * map_scale;
            map->draw_vr(list, hud.x + hud.width - side, float(height - hud.y - hud.height), side);
        }
        if (laser && !(device && device->open())) {
            const auto m=*laser * eye.view;
            const auto tip=engine::transform_point({0,0,-80},m);
            if(tip.z < -1.f) {
                const auto& p=eye.projection;
                const float cx=width*.5f*(1-p(2,0)-tip.x*p(0,0)/tip.z);
                const float cy=height*.5f*(1+p(2,1)+tip.y*p(1,1)/tip.z);
                const auto base=engine::transform_point({0,0,-1.25f},m);
                if (base.z < -.5f) {
                    const float x=width*.5f*(1-p(2,0)-base.x*p(0,0)/base.z);
                    const float y=height*.5f*(1+p(2,1)+base.y*p(1,1)/base.z);
                    list.AddLine({x,y},{cx,cy},IM_COL32(0,245,248,94),std::max(1.f,height*.0016f));
                }
                list.AddCircle({cx,cy},height*.008f,IM_COL32(0,245,248,200),24,2);
                list.AddCircleFilled({cx,cy},height*.002f,IM_COL32(255,255,255,223));
            }
        }
        if (social) social->draw(list,eye,0,0,float(width),float(height));
        if (device) device->draw(list,font,eye,eye_to_head,width,height,map);
        list.PopClipRect();
        list.PopTexture();
        if (list.IdxBuffer.empty()) return;
        // The first appearance of a glyph may grow the atlas. Recalculate
        // the eye's UVs before submitting any geometry in that case.
        if (texture != atlas->TexData) continue;
        if (texture->Status == ImTextureStatus_WantCreate || texture->Status == ImTextureStatus_WantUpdates)
            ImGui_ImplOpenGL3_UpdateTexture(texture);
        if (texture->Status != ImTextureStatus_OK) return;
        ImDrawData data;
        data.Valid = true;
        data.DisplaySize = {float(width), float(height)};
        data.FramebufferScale = {1.f, 1.f};
        data.AddDrawList(&list);
        ImGui_ImplOpenGL3_RenderDrawData(&data);
        return;
    }
}

} // namespace dw4::game
