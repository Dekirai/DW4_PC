#include "touch_controls.hpp"
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace dw4::game {

void TouchControls::draw(bool online, bool third_person) {
    auto* list = ImGui::GetForegroundDrawList();
    const auto size = ImGui::GetIO().DisplaySize;
#ifdef DW4_LOCAL_TEST_ONLY
    // Offline screenshot only. Never opens chat or submits a message.
    online = online || std::getenv("DW4_CHAT_PREVIEW") != nullptr;
#endif
    configure(controller_, online);
    resize(size.x, size.y);
    if (width_ <= 0 || height_ <= 0) return;
    auto* font = ImGui::GetFont();
    const float unit = std::min(height_, width_ / 1.65f);
    const float stroke = std::max(1.0f, .0026f * unit);
    const auto edge = IM_COL32(210, 230, 246, 165);
    const auto ink = IM_COL32(248, 251, 255, 238);
    const auto fill = IM_COL32(8, 21, 39, 130);
    const auto press = IM_COL32(48, 150, 216, 205);
    const auto text = [&](const char* label, ImVec2 at, float height, ImU32 color) {
        const auto bounds = font->CalcTextSizeA(height, 10000, 0, label);
        const ImVec2 start{std::round(at.x - bounds.x / 2), std::round(at.y - bounds.y / 2)};
        list->AddText(font, height, {start.x, start.y + stroke}, IM_COL32(0, 0, 0, 130), label);
        list->AddText(font, height, start, color, label);
    };
    for (const auto& c : controls_) {
        if (!visible(c.key)) continue;
        PadStick stick{};
        std::uint32_t buttons{};
        bool held = false;
        for (const auto& f : fingers_) {
            if (f.key != c.key) continue;
            buttons |= f.buttons;
            stick = f.stick;
            held = !c.text || f.buttons || c.key == Key::chat || c.key == Key::toggle;
        }
        const ImVec2 center{c.x, c.y};
        if (c.key == Key::move || c.key == Key::look) {
            const float r = c.rx;
            list->AddCircleFilled(center, r, IM_COL32(5, 15, 30, held ? 95 : 54));
            list->AddCircle(center, r, held ? ink : edge, 0, stroke);
            for (const float v : {-1.f, 1.f}) {
                list->AddLine({c.x + v * r, c.y}, {c.x + v * r * .88f, c.y}, edge, stroke);
                list->AddLine({c.x, c.y + v * r}, {c.x, c.y + v * r * .88f}, edge, stroke);
            }
            const ImVec2 knob{c.x + .57f * r * stick.x, c.y - .57f * r * stick.y};
            list->AddCircleFilled(knob, .43f * r, held ? press : fill);
            list->AddCircle(knob, .43f * r, held ? ink : edge, 0, stroke);
            if (c.key == Key::look && third_person) {
                list->AddCircle(knob, .18f * r, ink, 0, stroke);
                list->AddCircleFilled(knob, .052f * r, ink);
            } else text(c.key == Key::move ? "L" : "C", knob, .36f * r, ink);
        } else if (c.key == Key::dpad) {
            const auto part = [&](float dx, float dy, std::uint32_t bit) {
                const float d = c.rx * .31f;
                const float x = c.x + 2.1f * d * dx, y = c.y + 2.1f * d * dy;
                list->AddRectFilled({x - d, y - d}, {x + d, y + d}, (buttons & bit) ? press : fill, .25f * d);
                list->AddRect({x - d, y - d}, {x + d, y + d}, edge, .25f * d, 0, stroke);
                list->AddTriangleFilled({x + dx * d * .48f, y + dy * d * .48f},
                                        {x + (-dx * .3f + dy * .45f) * d, y + (-dy * .3f - dx * .45f) * d},
                                        {x + (-dx * .3f - dy * .45f) * d, y + (-dy * .3f + dx * .45f) * d}, ink);
            };
            part(0, -1, pad_button::up);
            part(0, 1, pad_button::down);
            part(-1, 0, pad_button::left);
            part(1, 0, pad_button::right);
        } else if (c.rx == c.ry) {
            const auto tint = c.key == Key::a ? IM_COL32(96, 235, 169, 235) : c.key == Key::b ? IM_COL32(255, 128, 123, 235) :
                              c.key == Key::x ? IM_COL32(128, 199, 255, 235) : IM_COL32(255, 211, 97, 235);
            list->AddCircleFilled(center, c.rx, held ? press : fill);
            list->AddCircle(center, c.rx, held ? ink : tint, 0, stroke * 1.4f);
            text(c.text, center, c.rx * .92f, held ? ink : tint);
        } else {
            const ImVec2 start{c.x - c.rx, c.y - c.ry}, end{c.x + c.rx, c.y + c.ry};
            list->AddRectFilled(start, end, held ? press : fill, c.ry * .75f);
            list->AddRect(start, end, c.key == Key::chat ? IM_COL32(126, 223, 255, 220) : edge, c.ry * .75f, 0, stroke);
            text(c.text, center, c.ry * (c.key == Key::start ? .70f : .83f), ink);
        }
    }
}

} // namespace dw4::game
