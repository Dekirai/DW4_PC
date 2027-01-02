#pragma once

#include "gear_book.hpp"
#include "appearance_page.hpp"

namespace dw4::game { class OnlineRun; }

namespace dw4::game::gear_book {

// A checkpoint can temporarily contain someone else's character in our slot.
bool own_character(OnlineRun& run, const engine::gear::Player& player, int slot);

struct Page {
    int seat{}, page{}, selected{}, candidate = -1;
    int against{};
    int previous_seat = -1, form = -1;
    std::uint32_t character{};
    std::array<std::optional<Entry>, kCount> presets;
    std::array<char, 33> name{};
    std::string notice;
    std::filesystem::path folder, previous_folder;
    engine::gear::ModOrder order = engine::gear::default_order;
    bool keep_installed{};
    std::optional<engine::gear::Outfit> suggested;

    void select(int i);
    void draw(engine::Engine& e, bool remote, int local_seat, std::size_t steps, History& history,
              appearance::Page& looks, OnlineRun* run);
};

} // namespace dw4::game::gear_book
