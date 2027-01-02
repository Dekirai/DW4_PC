#pragma once

#include "appearance.hpp"

namespace dw4::game::appearance {

class Page : public Collection {
public:
    void draw(engine::Engine& e, int seat);
    void style(engine::Engine& e, std::vector<engine::DrawItem>& items, engine::ShadowFrame& shadow, const Seats* styles,
               const engine::PictureOverrides* overrides);

private:
    std::filesystem::path failed_;
};

} // namespace dw4::game::appearance
