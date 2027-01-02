#pragma once

#include "dw4/engine/managers.hpp"
#include "carry_pose.hpp"
#include "online/style_wire.hpp"

#include <array>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>

namespace dw4::game::appearance {

using Player = engine::GameSystem::PlayerSlot;
using Style = online::wire::Style;
using Seats = std::array<std::optional<Style>, 4>;
// A peer may choose only a visual variant of the weapon actually on screen.
carry::Choice pose(const Style& style);
bool matches(const Style& style, int form, int row);
constexpr int kWeaponCount = 276; // the following row is unidentified
enum class Tint : std::uint8_t { original, dusk, frost, copper, jade };
enum class Finish : std::uint8_t { original, steel, brass, pulse };
struct Book {
    std::array<Tint, engine::extra_forms::count> colors{};
    std::array<carry::Choice, engine::extra_forms::first> poses{};
    std::array<std::uint8_t, kWeaponCount> learned{};
    std::array<std::uint16_t, kWeaponCount> looks{}; // actual weapon row -> design row + 1
    std::array<Finish, kWeaponCount> finishes{};
    int design(int record) const;
    bool learn(const Player& player, int record);
    bool operator==(const Book&) const = default;
};

std::filesystem::path file(const std::filesystem::path& folder, const Player& p);
bool load(const std::filesystem::path& path, Book& book);
bool save(const std::filesystem::path& path, const Book& book);
bool owned(const Player& player, int record);
int equipped(const Player& player);
engine::Vec4f tint(Tint color);
engine::Vec4f finish(Finish style, std::uint64_t frame);

// Keep the private documents and meshes alive for the lifetime of the host.
// The renderer and smooth motion both use addresses as cache keys.
class Collection {
public:
    Collection();
    ~Collection();
    std::filesystem::path folder;
    bool test_colors{}; // finite rendering checks without a save file
    Book* profile(const Player& p);
    bool compatible(engine::Engine& e, int actual, int design);
    std::optional<Style> local_style(const Player& p);
    void apply(engine::Engine& e, std::vector<engine::DrawItem>& items, bool remote, const Seats* styles = nullptr);

private:
    struct Model;
    Model* model(engine::Engine& e, int record);
    bool substitute(engine::Engine& e, const engine::Node* owner, int actual, int design,
                    std::vector<engine::DrawItem>& items);
    std::map<std::filesystem::path, std::optional<Book>> books_;
    std::map<std::string, std::unique_ptr<Model>, std::less<>> models_;
};

} // namespace dw4::game::appearance
