#pragma once

#include "dw4/engine/gear.hpp"

namespace dw4::engine::gear {

// Keep the regular three-weapon layout. A reserve medal can also be the
// borrowed active chip in pocket one, so keep its owner independently.
struct Outfit {
    Layout layout{};
    std::array<int, 2> medals{-1, -1};
    bool operator==(const Outfit&) const = default;
};
struct Preset {
    std::uint32_t character{};
    int form{};
    std::array<Reference, 17> pieces{};
    bool operator==(const Preset&) const = default;
};
Outfit worn(const Player& player);
Preset capture(const Player& player);
bool valid(const Preset& preset);
std::string resolve(const Player& player, const Preset& preset, Outfit& outfit);
// Only the owner of the connected, solo home visit may opt in. Never take
// a local outfit into a shared field step, even with no other players yet.
std::string availability(Engine& engine, int slot, bool own_hub = false);
std::string validate(Engine& engine, const Player& player, const Outfit& outfit);
std::string equip(Engine& engine, int slot, const Outfit& outfit, bool own_hub = false);
std::string describe(const DatabaseManager& db, const ItemDevice* d);

// Stable file ids in the same order as the effect fields in gear.cpp.
inline constexpr std::array<const char*, 12> mod_names{
    "Strength", "Wisdom", "Spirit", "Speed", "Fire resistance", "Ice resistance",
    "Thunder resistance", "Dark resistance", "Critical", "HP drain", "MP drain", "Defence ROM"};
using ModOrder = std::array<std::uint8_t, mod_names.size()>;
inline constexpr ModOrder default_order{0, 1, 2, 3, 8, 9, 10, 4, 5, 6, 7, 11};
bool valid_order(const ModOrder& order);
// F1 only. Record the resulting outfit for offline replays, never a local preference.
Outfit suggest_ordered(Engine& engine, const Player& player, const ModOrder& order, bool keep_installed);

struct Numbers {
    int hp{}, mp{}, strength{}, defense{}, intelligence{}, spirit{}, speed{}, critical{}, delay{};
    bool operator==(const Numbers&) const = default;
};
// Use the same derivation as RECALCPLAYER without events, side effects or healing.
Numbers numbers(Engine& engine, const Player& player, bool synced);
Numbers preview(Engine& engine, const Player& player, const Layout& layout, bool synced);

struct WeaponView {
    int skill{}, required{}, trained{}, capacity{}, occupied{}, sleeping{};
    bool switching{};
    Layout layout{};
    int free() const { return capacity - occupied; }
};
std::optional<WeaponView> weapon_view(Engine& engine, const Player& player, int socket, int item);
} // namespace dw4::engine::gear
