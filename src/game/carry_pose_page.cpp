#include "carry_pose.hpp"
#include "imgui.h"

namespace dw4::game::carry {
void draw(Choice& pose) {
    if (!ImGui::TreeNode("Weapon stance")) return;
    const auto pick = [](const char* label, Style& style) {
        int value = int(style);
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 11);
        if (ImGui::Combo(label, &value, "Original\0Closer\0Wider\0")) style = Style(value);
    };
    pick("Standing", pose.idle);
    pick("Running", pose.run);
    pick("Victory", pose.victory);
    if (ImGui::SmallButton("Restore original stance")) pose = {};
    ImGui::TreePop();
}
} // namespace dw4::game::carry
