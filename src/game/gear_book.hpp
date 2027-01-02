#pragma once

#include "dw4/engine/gear_presets.hpp"
#include "dw4/engine/state_archive.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace dw4::game::gear_book {

struct Entry {
    std::string name;
    engine::gear::Preset preset;
    bool operator==(const Entry&) const = default;
};
constexpr int kCount = 6;
std::filesystem::path file(const std::filesystem::path& root, const engine::gear::Player& player, int index);
bool save(const std::filesystem::path& path, const Entry& entry);
std::optional<Entry> load(const std::filesystem::path& path);
std::filesystem::path order_file(const std::filesystem::path& root, const engine::gear::Player& player);
bool save_order(const std::filesystem::path& path, const engine::gear::ModOrder& order);
engine::gear::ModOrder load_order(const std::filesystem::path& path);

// State replay only depends on the equipped folder positions at that step.
struct Action {
    std::uint32_t after{};
    int slot{};
    engine::gear::Outfit outfit;
    bool operator==(const Action&) const = default;
};
using History = std::vector<Action>;
constexpr std::size_t kMaxActions = 4096;
void archive(engine::StateArchive& a, History& history, std::uint32_t steps);

} // namespace dw4::game::gear_book
