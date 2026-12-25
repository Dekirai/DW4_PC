// Whether an ImGui picture counts as a new one (src/game/draw_digest.hpp),
// without a window: the same picture has the same digest, another one not,
// and a texture drawn anew under the same id makes a new one where it shows.
#include "draw_digest.hpp"

#include <imgui.h>

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using dw4::game::ChangingTexture;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

// A page with a line and a picture of the texture `id` (0: without one), as the Lexicon's entry draws its figure.
std::uint64_t page(unsigned id, const ChangingTexture& changing, float x = 40, int width = 1240) {
    ImGui::NewFrame();
    auto* list = ImGui::GetBackgroundDrawList();
    list->AddRectFilled(ImVec2(10, 10), ImVec2(30, 30), IM_COL32_WHITE);
    if (id) list->AddImage(ImTextureID(id), ImVec2(x, 40), ImVec2(240, 260));
    ImGui::Render();
    return dw4::game::draw_digest(ImGui::GetDrawData(), width, 1080, changing);
}
} // namespace

int main() {
    try {
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1240, 1080);
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // (the font atlas asks for no other set-up)
        (void)page(7, {});
        const auto still = page(7, {});
        check(still != 0 && page(7, {}) == still, "the same picture");
        check(page(7, {}, 41) != still && page(8, {}) != still && page(0, {}) != still && page(7, {}, 40, 1080) != still, "a moved one, another texture, none, another size");
        const auto first = page(7, {7, 1});
        check(page(7, {7, 1}) == first, "the figure has not turned");
        check(page(7, {7, 2}) != first, "the figure has turned: a new picture in the same texture");
        const auto other = page(8, {7, 1});
        check(page(8, {7, 2}) == other && page(0, {7, 1}) == page(0, {7, 2}), "a page without the figure stays at rest");
        check(dw4::game::draw_digest(nullptr, 1, 1, {}) != 0, "never 0");
        ImGui::DestroyContext();
        std::cout << "draw_digest: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "draw_digest: " << error.what() << '\n';
        return 1;
    }
}
