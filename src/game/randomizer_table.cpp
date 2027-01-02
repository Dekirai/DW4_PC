#include "randomizer_table.hpp"

#include "dw4/engine/randomizer_options.hpp"

#include <iterator>

namespace dw4::game::randomizer_table {
namespace {
namespace rules = dw4::engine::randomizer;
namespace option = dw4::engine::randomizer::option;

constexpr Option kOptions[] = {
    {"loot", option::loot, option::loot_places, true, true, "Loot",
     "Each place drops its own kinds. The strength stays the same.",
     "each place has its own, as strong as before",
     "Each place has its own kinds",
     "Strength and number of finds, Bits, X-Data, disks, key items"},
    {"enemies", option::enemies, option::enemies_wave, true, true, "Enemies",
     "Another kind in every wave, as strong as the one it replaces",
     "another kind in every wave",
     "Another kind in every wave",
     "Their HP, strength and EXP, all bosses"},
    {"start_weapon", option::start_weapon, option::start_weapon, false, true, "Start weapon",
     "Specialty, pistol and a random weapon",
     "",
     "Specialty, pistol and a random weapon",
     "Your Digimon and its values"},
    {"entrances", option::entrances, option::entrances_areas, true, true, "Entrances",
     "Lead to another dungeon of the same area. The story can always be finished.",
     "lead to other dungeons of the area",
     "Lead to other dungeons of the area",
     "Every run can be finished"},
    // The full-table swap stays offline.
    {"loot_tables", option::loot, option::loot_tables, true, false, "Loot",
     "Anything can drop anywhere, with lucky and unlucky seeds.",
     "anything can drop anywhere",
     "Anything can drop anywhere",
     "The number of finds, key items"},
    {"enemies_each", option::enemies, option::enemies_each, true, true, "Enemies",
     "Every enemy is drawn on its own, as strong as the one it replaces",
     "every enemy is drawn on its own",
     "Every enemy is drawn on its own",
     "Their HP, strength and EXP, all bosses"},
    {"weak_points", option::weak_points, option::weak_points, true, true, "Elements",
     "Enemy elemental strengths and weaknesses change.", "shuffled for each enemy type",
     "Enemy elements shuffled", "HP, EXP and untyped attacks"},
    {"shop", option::shop, option::shop, true, true, "Shops",
     "Weapon merchants offer extra weapons for your level.", "extra weapons from the same level band",
     "Extra weapon offers", "Original offers, prices and consumables"},
    {"field_links", option::field_links, option::field_links, true, true, "Field exits",
     "Some routes between fields move to other exits in the area.", "some routes move within the area",
     "Field exits change", "Story gates, rides and boss routes"},
    {"keys", option::keys, option::keys, true, true, "Key items",
     "Dungeon keys may trade places within a set.", "mixed within each set",
     "Dungeon keys move within the same area", "Every set still opens its original gate"},
};

constexpr Preset kPresets[] = {
    {"normal", 0, "Normal", "Normal", "The game as you know it."},
    {"light", rules::kPresetLight, "Randomizer: Light", "Light",
     "Every place has its own loot, other enemies come, and you start with another weapon."},
    {"full", rules::kPresetFull, "Randomizer: Full", "Full", "Light, and the dungeon entrances lead to other dungeons."},
    {"chaos", rules::kPresetChaos, "Randomizer: Chaos", "Chaos", "Full, with each enemy drawn separately."},
};

constexpr Reserved kReserved[] = {
    {"colors", option::colors},
};

constexpr Sentence kSentences[] = {
    // Creating a Digimon.
    {"create.title", "How should this Digimon play?"},
    {"create.warning", "You cannot change this later. The next page asks once more."},
    {"create.seed", "Choose a seed or leave it blank for a random draw. Randomizer Digimon have their own leaderboards."},
    {"create.together", "You can still play with everybody."},
    // The page that asks once more.
    {"confirm.title", "This cannot be changed later"},
    {"confirm.box", "Box {box} becomes a Randomizer Digimon with these settings:"},
    {"confirm.seed", "Seed and settings stay the same until you erase this Digimon."},
    {"confirm.nobody", "Nobody can change them, not even the staff."},
    {"confirm.mark", "Other players see an R beside your name."},
    {"confirm.back", "Back"},
    {"confirm.create", "Create"},
    // Before a player enters a game with other rules.
    {"question.title", "{host} plays in the Randomizer"},
    {"question.intro", "In this game things are not where you know them:"},
    {"question.yours", "What you find and earn there is yours."},
    {"question.lists", "Times and achievements count for the Randomizer lists."},
    {"question.story", "Your own story stays where it is."},
    {"question.once", "Asked once for this host"},
    {"question.back", "Back"},
    {"question.join", "Join"},
    // A Randomizer Digimon in a game of the original.
    {"notice.normal", "{host} plays the normal game. Your Randomizer settings rest here."},
    // While playing.
    {"status.own", "Randomizer"},
    {"status.host", "Randomizer ({host}'s rules)"},
    // The website's page.
    {"page.title", "Randomizer"},
    {"page.intro", "A Randomizer Digimon plays the same story in a mixed world. You choose it in the game when you take a new "
                   "box, and it stays that way."},
    {"page.together", "Everybody can play with everybody. The host's rules count. Before you enter a Randomizer game you are asked once."},
    {"page.yours", "What you find and earn there is yours. Times and achievements go to the Randomizer lists."},
    {"page.seed", "Enter a seed, use a shared code in Custom or let the server draw one."},
    {"page.fair", "Play the same seed with the same options to share a world layout."},
};

std::string quoted(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + '"';
}
const char* boolean(bool value) { return value ? "true" : "false"; }
} // namespace

std::span<const Option> options() { return kOptions; }
std::span<const Preset> presets() { return kPresets; }
std::span<const Reserved> reserved() { return kReserved; }
std::span<const Sentence> sentences() { return kSentences; }

const Preset* preset(std::string_view id) {
    for (const auto& p : kPresets)
        if (id == p.id) return &p;
    return nullptr;
}

const Preset* preset_of(std::uint32_t options) {
    for (const auto& p : kPresets)
        if (options == p.options) return &p;
    return nullptr;
}

const char* sentence(std::string_view id) {
    for (const auto& s : kSentences)
        if (id == s.id) return s.text;
    return "";
}

std::string fill(std::string_view text, std::string_view host, int box) {
    std::string out;
    for (std::size_t at = 0; at < text.size();) {
        const auto rest = text.substr(at);
        if (rest.starts_with("{host}")) {
            out += host; // (never searched again: an account name is no template)
            at += 6;
        } else if (rest.starts_with("{box}")) {
            out += std::to_string(box);
            at += 5;
        } else {
            out += text[at++];
        }
    }
    return out;
}

std::string list(std::uint32_t set, bool world_only) {
    std::string out;
    for (const auto& o : kOptions) {
        if ((set & o.mask) != o.value || (world_only && !o.world)) continue;
        if (!out.empty()) out += '\n';
        out += std::string(o.name) + ": " + (world_only ? o.question : o.create);
    }
    return out;
}

std::string json() {
    std::string out = "{\n  \"format\": \"dw4-randomizer/1\",\n"
                      "  \"source\": \"src/game/randomizer_table.cpp (dw4_randomizer_table_tests --export)\",\n";
    out += "  \"rules\": " + std::to_string(rules::kRulesPlaces) + ",\n";
    out += "  \"seedLast\": " + std::to_string(rules::kSeedLast) + ",\n";
    out += "  \"worldOptions\": " + std::to_string(rules::kWorldOptions) + ",\n";
    out += "  \"digimonOptions\": " + std::to_string(rules::kDigimonOptions) + ",\n";
    out += "  \"options\": [\n";
    for (const auto& o : kOptions) {
        out += "    {\"id\": " + quoted(o.id) + ", \"mask\": " + std::to_string(o.mask) + ", \"value\": " + std::to_string(o.value) +
               ", \"world\": " + boolean(o.world) + ", \"online\": " + boolean(o.online) + ",\n";
        out += "     \"name\": " + quoted(o.name) + ",\n     \"create\": " + quoted(o.create) + ",\n     \"question\": " + quoted(o.question) +
               ",\n     \"website\": " + quoted(o.website) + ",\n     \"stays\": " + quoted(o.stays) + "}";
        out += &o == &kOptions[std::size(kOptions) - 1] ? "\n" : ",\n";
    }
    out += "  ],\n  \"reserved\": [\n";
    for (const auto& r : kReserved) {
        out += "    {\"id\": " + quoted(r.id) + ", \"mask\": " + std::to_string(r.mask) + "}";
        out += &r == &kReserved[std::size(kReserved) - 1] ? "\n" : ",\n";
    }
    out += "  ],\n  \"presets\": [\n";
    for (const auto& p : kPresets) {
        out += "    {\"id\": " + quoted(p.id) + ", \"options\": " + std::to_string(p.options) + ", \"name\": " + quoted(p.name) + ", \"short\": " +
               quoted(p.brief) + ",\n     \"text\": " + quoted(p.text) + "}";
        out += &p == &kPresets[std::size(kPresets) - 1] ? "\n" : ",\n";
    }
    out += "  ],\n  \"sentences\": {\n";
    for (const auto& s : kSentences) {
        out += "    " + quoted(s.id) + ": " + quoted(s.text);
        out += &s == &kSentences[std::size(kSentences) - 1] ? "\n" : ",\n";
    }
    return out + "  }\n}\n";
}

} // namespace dw4::game::randomizer_table
