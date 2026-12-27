#pragma once

// Device-local equipment references. A session receives only the rows for
// characters on its two shared cards. Never put item data in the card.
#include "netplay.hpp"
#include "dw4/card_store.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/save_data.hpp"

#include <filesystem>
#include <fstream>
#include <span>

namespace dw4::game::form_gear {
using Sets = engine::gear::FormSets;
inline constexpr std::size_t kSize = 8 + 17 * 15 * 5;

inline std::filesystem::path file(const std::filesystem::path& root, std::uint32_t id) {
    return root / "gear" / (std::to_string(id) + ".forms");
}

inline bool write(const std::filesystem::path& root, std::uint32_t id, const Sets& sets) {
    if (root.empty() || !id) return false;
    std::vector<std::uint8_t> bytes{'D', '4', 'G', 1};
    auto word = [&](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) bytes.push_back(std::uint8_t(v >> (8 * i)));
    };
    word(id);
    for (const auto& set : sets)
        for (auto ref : set) { word(ref.word); bytes.push_back(ref.ordinal); }
    return save::write_file_atomic(file(root, id), bytes, false);
}

inline Sets read(const std::filesystem::path& root, std::uint32_t id) {
    if (root.empty() || !id) return {};
    std::ifstream in(file(root, id), std::ios::binary);
    std::array<std::uint8_t, kSize> bytes{};
    if (!in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size())) || in.peek() != EOF) return {};
    std::size_t pos = 0;
    auto word = [&]() {
        std::uint32_t v{};
        for (int i = 0; i < 4; ++i) v |= std::uint32_t(bytes[pos++]) << (8 * i);
        return v;
    };
    if (word() != 0x01473444u || word() != id) return {};
    Sets sets{};
    for (auto& set : sets)
        for (auto& ref : set) {
            ref = {word(), bytes[pos++]};
            if (ref.ordinal >= engine::GameSystem::kFolderDevices) return {};
        }
    return sets;
}

inline CardGear for_card(const std::filesystem::path& root, const std::vector<CardFile>& files, bool enabled) {
    CardGear gear;
    gear.enabled = enabled;
    for (const auto& f : files) {
        if (f.bytes.size() != save::kGciEntrySize + save::kFileSize || !save::valid_save_gci(f.bytes)) continue;
        const auto records = save::read_file(std::span(f.bytes).subspan(save::kGciEntrySize));
        if (!records) continue;
        for (const auto& record : *records)
            if (record.used && record.unique && gear.sets.size() < 4)
                gear.sets.emplace(record.unique, read(root, record.unique));
        break;
    }
    return gear;
}

// Only the character's own device may write to its gear folder. LAN gets
// the same initial sets from START on every machine. The slot then travels
// with all subsequent snapshots and joins without any local file access.
inline void observe(engine::Engine& engine, const engine::PortEvent& event, const std::filesystem::path& root,
                    bool enabled, const SessionStart* lan, int local_slot) {
    using Kind = engine::PortEvent::Kind;
    if (event.slot < 0 || event.slot >= 4) return;
    if (event.kind != Kind::character_called && event.kind != Kind::new_character && event.kind != Kind::digivolution) return;
    if (engine.online().enabled && event.slot != local_slot) return;
    auto* sys = engine.get<engine::GameSystem>();
    if (!sys) return;
    auto& p = sys->players[std::size_t(event.slot)];
    if (!p.joined || !p.unique) return;
    const auto find = [&](const CardGear& g) -> const Sets* {
        const auto it = g.sets.find(p.unique);
        return it == g.sets.end() ? nullptr : &it->second;
    };
    if (event.kind == Kind::digivolution) {
        if (lan) {
            const int owner = find(lan->gear_a) ? 0 : find(lan->gear_b) ? 1 : event.slot;
            if (owner != local_slot) return;
        }
        if (p.form_sets_on && !root.empty() && !write(root, p.unique, p.form_sets))
            engine.log("Could not save this character's gear sets.");
        return;
    }
    p.form_sets_on = lan ? lan->use_gear[std::size_t(event.slot)] : enabled;
    p.form_sets = {};
    if (event.kind == Kind::new_character) return;
    if (lan) {
        if (const auto* a = find(lan->gear_a)) p.form_sets = *a;
        else if (const auto* b = find(lan->gear_b)) p.form_sets = *b;
    } else if (enabled) p.form_sets = read(root, p.unique);
}
} // namespace dw4::game::form_gear
