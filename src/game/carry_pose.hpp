#pragma once

#include "dw4/engine/actor.hpp"
#include "dw4/engine/scene_graph.hpp"

#include <optional>
#include <span>

namespace dw4::engine { class Engine; }

namespace dw4::game::carry {

enum class Style : std::uint8_t { original, close, open };
struct Choice {
    Style idle{}, run{}, victory{};
    bool operator==(const Choice&) const = default;
};
void draw(Choice& pose);
Style select(const Choice& choice, std::string_view sequence, std::string_view clip);
std::optional<int> form(engine::Engine& e, int slot);

// Build a temporary pose for one visible lobby visitor before traversal.
bool visitor(const engine::ActorPose& original, std::string_view clip, const Choice& choice,
             engine::ActorPose& adjusted);

// On success only the caller's picture changes. The optional pose is for
// Motion Lab's bone overlay. Its skeleton lives as long as this stage.
bool apply(engine::Engine& e, std::span<engine::DrawItem> picture, engine::ShadowFrame& shadow,
           int slot, const Choice& choice, engine::ActorPose* preview = nullptr);

} // namespace dw4::game::carry
