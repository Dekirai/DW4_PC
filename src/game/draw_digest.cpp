#include "draw_digest.hpp"

#include <imgui.h>

#include <cstddef>
#include <cstring>

namespace dw4::game {

std::uint64_t draw_digest(const ImDrawData* data, int width, int height, const ChangingTexture& changing) {
    std::uint64_t h = 0x9e3779b97f4a7c15ull ^ (std::uint64_t(std::uint32_t(width)) << 32 | std::uint32_t(height));
    const auto mix = [&h](const void* bytes, std::size_t size) {
        const auto* p = static_cast<const unsigned char*>(bytes);
        std::size_t i = 0;
        for (; i + 8 <= size; i += 8) {
            std::uint64_t word;
            std::memcpy(&word, p + i, 8);
            h = (h ^ word) * 0x100000001b3ull;
            h ^= h >> 29;
        }
        for (; i < size; ++i) h = (h ^ p[i]) * 0x100000001b3ull;
    };
    if (!data) return 1;
    for (const ImDrawList* list : data->CmdLists) {
        mix(list->VtxBuffer.Data, std::size_t(list->VtxBuffer.Size) * sizeof(ImDrawVert));
        mix(list->IdxBuffer.Data, std::size_t(list->IdxBuffer.Size) * sizeof(ImDrawIdx));
        for (const ImDrawCmd& cmd : list->CmdBuffer) {
            mix(&cmd.ClipRect, sizeof cmd.ClipRect);
            mix(&cmd.TexRef._TexData, sizeof cmd.TexRef._TexData);
            mix(&cmd.TexRef._TexID, sizeof cmd.TexRef._TexID);
            const std::uint32_t counts[3] = {cmd.VtxOffset, cmd.IdxOffset, cmd.ElemCount};
            mix(counts, sizeof counts);
            if (changing.id && cmd.TexRef._TexID == ImTextureID(changing.id)) mix(&changing.pictures, sizeof changing.pictures);
        }
    }
    if (data->Textures)
        for (const ImTextureData* tex : *data->Textures)
            if (tex->Status != ImTextureStatus_OK) h = (h ^ std::uint64_t(tex->Status)) * 0x100000001b3ull + 1;
    return h ? h : 1;
}

} // namespace dw4::game
