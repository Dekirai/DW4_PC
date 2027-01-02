#include "randomizer_save.hpp"

#include "dw4/engine/randomizer.hpp"
#include "dw4/engine/state_archive.hpp"
#include "dw4/ini.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <system_error>

namespace dw4::game {
namespace rnd = engine::randomizer;

void RandomizerLog::observe(std::size_t step, rnd::Run first, rnd::Run now) {
    if (!changes.empty() && step == changes.back().step) changes.pop_back();
    if (now != (changes.empty() ? first : changes.back().run))
        changes.push_back({std::uint32_t(step), now});
}

void RandomizerLog::io(engine::StateArchive& a, std::size_t steps) {
    std::uint32_t count = std::uint32_t(changes.size());
    a.io(count);
    if (!count || count > steps + 1) throw std::runtime_error("invalid randomizer log size");
    if (a.reading()) changes.clear();
    for (std::size_t i = 0; i < count; ++i) {
        auto& change = a.reading() ? changes.emplace_back() : changes[i];
        a.io(change.step);
        a.io(change.run.seed);
        a.io(change.run.rules);
        a.io(change.run.options);
        if (change.step > steps || (i && change.step <= changes[i - 1].step) || !change.run.valid())
            throw std::runtime_error("invalid randomizer change in save state");
    }
}

rnd::Run RandomizerConfig::run() const {
    if (!active()) return {};
    if (rules == rnd::kRulesFree) return rnd::legacy_run(seed, drops, enemies, zones);
    return {seed, std::uint8_t(rules), (drops ? (whole_tables ? rnd::option::loot_tables : rnd::option::loot_places) : 0u) |
                                            (std::uint32_t(enemies) << 2) | (zones ? rnd::option::entrances_areas : 0u) |
                                            (start_weapon ? rnd::option::start_weapon : 0u) | extras};
}

static RandomizerConfig from_run(rnd::Run run) {
    if (!run.active()) return {};
    return {run.seed, run.drops(), run.enemies(), run.zones() == 3 ? 0 : run.zones() == 4 ? 2 : run.zones(), run.rules, run.starts(),
            run.rules == rnd::kRulesPlaces && (run.options & rnd::option::loot) == rnd::option::loot_tables,
            run.options & rnd::kExtraRules};
}

void apply_randomizer(const RandomizerConfig& config, engine::Cheats& cheats) {
    const auto run = config.run();
    cheats.randomizer = run.valid() ? run : rnd::Run{};
}

RandomizerConfig randomizer_from_cheats(const engine::Cheats& cheats) {
    return from_run(cheats.randomizer);
}

std::optional<RandomizerConfig> parse_randomizer(std::string_view text) {
    if (text.find('-') != std::string_view::npos && text.find(',') == std::string_view::npos) {
        if (const auto code = rnd::parse_code(text)) return from_run({code->seed, rnd::kRulesPlaces, rnd::custom_options(code->flags)});
        return std::nullopt;
    }
    unsigned seed = 0;
    if (text.ends_with(",light") || text.ends_with(",full") || text.ends_with(",chaos")) {
        const char* end = text.data() + text.find(',');
        const auto result = std::from_chars(text.data(), end, seed);
        if (result.ec != std::errc{} || result.ptr != end || !seed || seed > rnd::kSeedLast) return std::nullopt;
        return from_run({seed, rnd::kRulesPlaces, text.ends_with(",chaos") ? rnd::kPresetChaos : text.ends_with(",full") ? rnd::kPresetFull : rnd::kPresetLight});
    }
    int enemies = 1, zones = engine::randomizer::kZoneRuleCurrent, drops = 1;
    const std::string copy(text);
    if (std::sscanf(copy.c_str(), "%u,%d,%d,%d", &seed, &enemies, &zones, &drops) < 1) return std::nullopt;
    RandomizerConfig config;
    config.seed = seed;
    config.enemies = std::clamp(enemies, 0, 2);
    config.zones = std::clamp(zones, 0, engine::randomizer::kZoneRuleLast);
    config.drops = drops != 0;
    return config;
}

std::string randomizer_unique_key(std::uint32_t unique) {
    char text[16];
    std::snprintf(text, sizeof text, "%08X", unique);
    return text;
}

std::string describe_randomizer(const RandomizerConfig& config) {
    if (!config.active()) return "the original game";
    std::string text = "seed " + std::to_string(config.seed) + " - enemies: ";
    text += config.enemies == 2 ? "one family per wave" : config.enemies == 1 ? "each on its own" : "original";
    text += ", loading zones: ";
    if (config.zones == 0) text += "original";
    else if (config.zones == engine::randomizer::kZoneRuleCurrent) text += "dungeon entrances";
    else text += "dungeon entrances (" + std::string(engine::randomizer::zone_rule_text(config.zones)) + ")";
    text += ", item drops: ";
    text += !config.drops ? "original" : config.run().places() ? "each place has its own" : "shuffled";
    if (config.start_weapon) text += ", start weapons: shuffled";
    if (config.extras & rnd::option::field_links) text += ", field links";
    if (config.extras & rnd::option::keys) text += ", dungeon keys";
    if (config.extras & rnd::option::weak_points) text += ", elemental weaknesses";
    if (config.extras & rnd::option::shop) text += ", weapon shop offers";
    if (config.rules == rnd::kRulesPlaces && rnd::custom_options(rnd::custom_flags(config.run().options)) == config.run().options)
        text += ", share code: " + std::to_string(rnd::custom_flags(config.run().options)) + "-" + std::to_string(config.seed);
    return text;
}

BondChoice choose_randomizer_bond(bool has_bond, bool new_game, bool settings_active, bool bind_called) {
    if (has_bond) return BondChoice::use_bond;
    if (settings_active && (new_game || bind_called)) return BondChoice::bind_settings;
    return BondChoice::original;
}

namespace {
const char* enemy_mode_name(int mode) { return mode == 2 ? "wave" : mode == 1 ? "each" : "off"; }
int enemy_mode(std::string_view text) { return text == "wave" ? 2 : text == "each" || text == "1" ? 1 : 0; }
} // namespace

std::optional<RandomizerConfig> load_randomizer_binding(const std::filesystem::path& folder, std::uint32_t unique, bool* unsupported) {
    if (unsupported) *unsupported = false;
    const auto ini = IniFile::load(folder / "randomizer.ini");
    if (!ini) return std::nullopt;
    const std::string section = "character_" + randomizer_unique_key(unique);
    if (ini->get(section, "rules") || ini->get(section, "options")) {
        const int seed = ini->get_int(section, "seed", -1);
        const int rules = ini->get_int(section, "rules", -1);
        const int options = ini->get_int(section, "options", -1);
        const rnd::Run run{std::uint32_t(seed), std::uint8_t(rules), std::uint32_t(options)};
        if (seed > 0 && rules == rnd::kRulesPlaces && options > 0 && run.valid()) return from_run(run);
        // Never turn unrecognized rules into the user's current settings.
        if (unsupported) *unsupported = true;
        return std::nullopt;
    }
    if (!ini->get(section, "seed")) return std::nullopt;
    RandomizerConfig config;
    config.seed = std::uint32_t(std::max(0, ini->get_int(section, "seed", 0)));
    config.drops = ini->get_bool(section, "drops", false);
    config.enemies = enemy_mode(ini->get_or(section, "enemies", "off"));
    // A bond from before the rules were numbered (round 48) has no
    // zone_rule: rule 1, the table it was played with.
    config.zones = ini->get_or(section, "zones", "off") == "dungeons"
                       ? std::clamp(ini->get_int(section, "zone_rule", engine::randomizer::kZoneRuleDerangement), 1,
                                    engine::randomizer::kZoneRuleLast)
                       : 0;
    return config;
}

bool store_randomizer_binding(const std::filesystem::path& folder, std::uint32_t unique, std::string_view name,
                              const RandomizerConfig& config) {
    const auto run = config.run();
    if (config.seed > rnd::kSeedLast || !run.valid()) return false;
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    if (error) return false;
    const auto path = folder / "randomizer.ini";
    const auto previous = IniFile::load(path);
    if (!previous && (std::filesystem::exists(path, error) || error)) return false;
    auto ini = previous.value_or(IniFile::parse(
        "; DW4_PC randomizer: the seed and modes each saved character plays with (by its UNIQUE).\n"
        "; Delete a section to let that character follow the settings again.\n"));
    const std::string section = "character_" + randomizer_unique_key(unique);
    if (!name.empty() || !ini.get(section, "name")) ini.set(section, "name", name); // (an empty name keeps the stored one)
    ini.set_int(section, "seed", int(config.seed & 0x7FFFFFFF));
    // An older game must not mistake the new loot for its whole-table
    // shuffle. It still understands the enemies and dungeon entrances.
    if (run.rules == rnd::kRulesPlaces) {
        ini.set_int(section, "rules", run.rules);
        ini.set_int(section, "options", int(run.options));
        ini.set(section, "drops", "off");
    } else {
        ini.remove(section, "rules");
        ini.remove(section, "options");
        ini.set_bool(section, "drops", config.drops);
    }
    ini.set(section, "enemies", enemy_mode_name(config.enemies));
    ini.set(section, "zones", config.zones ? "dungeons" : "off");
    if (config.zones) ini.set_int(section, "zone_rule", config.zones);
    else ini.remove(section, "zone_rule");
    // The file holds every character. A failed write must not erase the
    // other bonds, or leave this one with half of a new set of options.
    const auto pending = folder / "randomizer.ini.tmp";
    std::ofstream out(pending, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << ini.text();
    out.close();
    if (out) std::filesystem::rename(pending, path, error);
    if (out && !error) return true;
    std::filesystem::remove(pending, error);
    return false;
}

bool write_randomizer_spoiler(const std::filesystem::path& folder, std::uint32_t unique, const RandomizerConfig& config) {
    engine::Cheats cheats;
    apply_randomizer(config, cheats);
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    std::ofstream out(folder / ("randomizer_" + randomizer_unique_key(unique) + "_spoiler.txt"), std::ios::binary);
    if (!out) return false;
    out << "character " << randomizer_unique_key(unique) << "\n" << engine::randomizer::spoiler(cheats);
    out.close();
    return bool(out);
}

} // namespace dw4::game
