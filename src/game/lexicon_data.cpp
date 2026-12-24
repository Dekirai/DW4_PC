#include "lexicon_data.hpp"

#include "presence_data.hpp"

#include <cctype>
#include <cstdio>
#include <iterator>

namespace dw4::game {
namespace {

constexpr LexiconArea kAreas[] = {
    {"death_valley", "Death Valley"}, {"dry_land", "Dry Land"}, {"venom_jungle", "Venom Jungle"}, {"machine_pit", "Machine Pit"}};

constexpr LexiconPlace kPlaces[] = {
    {0, "Practice Stage", "Death Valley", "death_valley"},
    {1, "Goblin Pass", "Death Valley", "death_valley"},
    {2, "Abyss of Grief", "Death Valley", "death_valley"},
    {3, "Numenume River", "Death Valley", "death_valley"},
    {4, "Doom Dome", "Death Valley", "death_valley"},
    {5, "Humid Cave", "Death Valley", "death_valley"},
    {6, "Cliff Dungeon", "Death Valley", "death_valley"},
    {7, "Dome Base", "Death Valley", "death_valley"},
    {8, "Apokarimon Space", "Death Valley", "death_valley"},
    {9, "Guard Room", "Fortress", "death_valley"},
    {10, "Rotating Hall", "Fortress", "death_valley"},
    {11, "X Digimon Lab", "Fortress", "death_valley"},
    {12, "GobGob Room", "Fortress", "death_valley"},
    {13, "Mummy Desert", "Dry Land", "dry_land"},
    {14, "Grief Wasteland", "Dry Land", "dry_land"},
    {15, "Train Line", "Dry Land", "dry_land"},
    {16, "Station X", "Dry Land", "dry_land"},
    {17, "Sand Labyrinth", "Dry Land", "dry_land"},
    {18, "Ancient Ruins", "Dry Land", "dry_land"},
    {19, "Virus Lab", "Dry Land", "dry_land"},
    {20, "Demon Shift", "Dry Land", "dry_land"},
    {21, "Gekogeko Land", "Venom Jungle", "venom_jungle"},
    {22, "Mangrove Forest", "Venom Jungle", "venom_jungle"},
    {23, "Venom Swamp", "Venom Jungle", "venom_jungle"},
    {24, "Dread Note", "Venom Jungle", "venom_jungle"},
    {25, "Geko Path", "Venom Jungle", "venom_jungle"},
    {26, "Vine Tunnel", "Venom Jungle", "venom_jungle"},
    {27, "Vein", "Venom Jungle", "venom_jungle"},
    {28, "Dread Bridge", "Venom Jungle", "venom_jungle"},
    {29, "Hades Obelisk", "Venom Jungle", "venom_jungle"},
    {30, "Battle Arena", "Machine Pit", "machine_pit"},
    {31, "Mechanical Core", "Machine Pit", "machine_pit"},
    {32, "Core Area", "Machine Pit", "machine_pit"},
    {33, "Mecha Nest", "Machine Pit", "machine_pit"},
    {34, "Electro Mine", "Machine Pit", "machine_pit"},
    {35, "Zone X", "Machine Pit", "machine_pit"},
    {36, "Barbarian Cave", "Machine Pit", "machine_pit"},
    {37, "Undead Yard", "Machine Pit", "machine_pit"},
    {38, "Forbidden Shrine", "Machine Pit", "machine_pit"},
    {39, "Captive Dungeon", "Machine Pit", "machine_pit"},
    {40, "Dungeon of Doom", "Machine Pit", "machine_pit"},
    {41, "Item Road", "Machine Pit", "machine_pit"},
    {42, "Cursed Dungeon", "Machine Pit", "machine_pit"},
};
static_assert(std::size(kPlaces) == kLexiconPlaces);

template <typename... Id> constexpr std::uint64_t at(Id... id) { return (... | (std::uint64_t(1) << id)); }

// The models of each kind, in the kinds' order.
constexpr LexiconModel kModels01[] = {{"e_goburi", true}};
constexpr LexiconModel kModels02[] = {{"e_nume", true}};
constexpr LexiconModel kModels03[] = {{"e_ogre", true}};
constexpr LexiconModel kModels04[] = {{"e_scum", true}};
constexpr LexiconModel kModels05[] = {{"e_blosso", true}};
constexpr LexiconModel kModels06[] = {{"e_cockatri", true}};
constexpr LexiconModel kModels07[] = {{"e_mammos", true}};
constexpr LexiconModel kModels08[] = {{"e_mecha1", true}};
constexpr LexiconModel kModels09[] = {{"f_apocaly", true}};
constexpr LexiconModel kModels10[] = {{"e_tyrano", true}};
constexpr LexiconModel kModels11[] = {{"e_mummy", true}};
constexpr LexiconModel kModels12[] = {{"e_mecha2", true}};
constexpr LexiconModel kModels13[] = {{"e_minotaru", true}};
constexpr LexiconModel kModels14[] = {{"e_skulgrey", true}};
constexpr LexiconModel kModels15[] = {{"e_arachne", true}};
constexpr LexiconModel kModels16[] = {{"e_pharaoh", true}};
constexpr LexiconModel kModels17[] = {{"e_anomalo", true}};
constexpr LexiconModel kModels18[] = {{"f_belvam", true}};
constexpr LexiconModel kModels19[] = {{"e_otama", true}};
constexpr LexiconModel kModels20[] = {{"e_geko", true}};
constexpr LexiconModel kModels21[] = {{"e_torta", true}};
constexpr LexiconModel kModels22[] = {{"e_tonogeko", true}};
constexpr LexiconModel kModels23[] = {{"e_mecha3", true}};
constexpr LexiconModel kModels24[] = {{"e_mecha4", true}};
constexpr LexiconModel kModels25[] = {{"e_maridevi", true}};
constexpr LexiconModel kModels26[] = {{"e_diabolo", true}};
constexpr LexiconModel kModels27[] = {{"f_luce", true}, {"f_luce2", false}};
constexpr LexiconModel kModels28[] = {{"e_infermo", true}};
constexpr LexiconModel kModels29[] = {{"e_megadra", true}};
constexpr LexiconModel kModels30[] = {{"e_rare", true}};
constexpr LexiconModel kModels31[] = {{"e_mecha5", true}};
constexpr LexiconModel kModels32[] = {{"e_ldknight", true}};
constexpr LexiconModel kModels33[] = {{"e_impdra", true}};
constexpr LexiconModel kModels34[] = {{"f_devl3", true}, {"f_devl1", false}, {"f_devl1b", false}, {"f_devl21", false}, {"f_devl22", false}, {"f_devl23", false}, {"e_mecha4bs", false}};

constexpr LexiconKind kKinds[] = {
    {1, "Goburimon", "death_valley", 21, kModels01, {"stag0101", 63040, 63025, 63042, 63043},
     at(0, 1, 2, 4, 9, 10, 12), 0, false},
    {2, "Numemon", "death_valley", 23, kModels02, {"stag0101", 63084, 63085, 63086, 63087},
     at(0, 1, 3, 5, 6, 36), 0, false},
    {3, "Ogremon", "death_valley", 25, kModels03, {"stag0101", 63024, 63025, 63026, 63027},
     at(0, 1, 2, 6, 7, 36), 0, false},
    {4, "Sukamon", "death_valley", 24, kModels04, {"dng101b2", 63048, 63049, 63050, 63051},
     at(5, 6, 7, 36), 0, false},
    {5, "Blossomon", "death_valley", 26, kModels05, {"dng101b2", 63092, 63093, 63094, 63095},
     at(2, 5), at(2, 5), false},
    {6, "Kokatorimon", "death_valley", 22, kModels06, {"stag0104", 63036, 63037, 63038, 63039},
     at(0, 4), 0, false},
    {7, "Mammothmon", "death_valley", 27, kModels07, {"dng102b3", 63104, 63105, 63106, 63107},
     at(6, 36), at(6, 36), false},
    {8, "Mecha Rogue 01", "death_valley", 0, kModels08, {},
     at(6, 7, 15, 18, 19, 24, 37, 39), 0, false},
    {9, "Apokarimon", "death_valley", 18, kModels09, {},
     at(8), at(8), false},
    {10, "Tyrannomon", "dry_land", 29, kModels10, {"stag0201", 63060, 63061, 63062, 63063},
     at(13, 14), 0, false},
    {11, "Mummymon", "dry_land", 30, kModels11, {"stag0201", 63096, 63097, 63098, 63099},
     at(13, 14, 17, 18, 37, 39), 0, false},
    {12, "Mecha Rogue 02", "dry_land", 0, kModels12, {},
     at(13, 14, 15, 16, 18, 19, 24, 26, 37, 39), 0, false},
    {13, "Minotarumon", "dry_land", 31, kModels13, {"dng204b2", 63108, 63109, 63110, 63111},
     at(17, 18, 19, 37, 39), 0, false},
    {14, "SkullGreymon", "dry_land", 33, kModels14, {"dng204b2", 63052, 63053, 63054, 63055},
     at(14, 17), at(14, 17), false},
    {15, "Arukenimon", "dry_land", 28, kModels15, {"stag0202", 63012, 63013, 63014, 63015},
     at(14), at(14), true},
    {16, "Pharaohmon", "dry_land", 32, kModels16, {"dng205b2", 63088, 63089, 63090, 63091},
     at(18, 19, 37, 39), 0, false},
    {17, "Scorpiomon", "dry_land", 34, kModels17, {"dng205b3", 63008, 63009, 63010, 63011},
     at(18, 39), at(18, 39), false},
    {18, "MaloMyotismon", "dry_land", 19, kModels18, {},
     at(20), at(20), false},
    {19, "Otamamon", "venom_jungle", 36, kModels19, {"stag0301", 63028, 63029, 63030, 63031},
     at(21, 22, 25, 26, 27, 28, 38, 41), 0, false},
    {20, "Gekomon", "venom_jungle", 37, kModels20, {"stag0301", 63032, 63029, 63034, 63035},
     at(21, 22, 25, 26, 27, 28, 38, 41), 0, false},
    {21, "Tortomon", "venom_jungle", 35, kModels21, {"stag0302", 63076, 63077, 63078, 63079},
     at(21, 22), 0, false},
    {22, "ShogunGekomon", "venom_jungle", 39, kModels22, {"dng307b2", 63080, 63081, 63082, 63083},
     at(22, 25, 41), at(22, 25, 41), false},
    {23, "Mecha Rogue 03", "venom_jungle", 0, kModels23, {},
     at(26, 27, 28, 30, 32, 38, 41), 0, false},
    {24, "Mecha Rogue 04", "venom_jungle", 0, kModels24, {"dng308b3", 63128, 63129, 63130, 63131},
     at(11, 26, 34, 40, 42), at(26), false},
    {25, "MarineDevimon", "venom_jungle", 38, kModels25, {},
     at(23, 27, 28, 38, 41), 0, false},
    {26, "Diaboromon", "venom_jungle", 40, kModels26, {"dng309b4", 63056, 63057, 63058, 63059},
     at(27), at(27), false},
    {27, "Lucemon", "venom_jungle", 20, kModels27, {},
     at(29), at(29), false},
    {28, "Infermon", "machine_pit", 43, kModels28, {"stag0401", 63016, 63017, 63018, 63019},
     at(30, 31, 32, 33, 34, 40, 42), 0, false},
    {29, "Megadramon", "machine_pit", 44, kModels29, {"stag0401", 63112, 63113, 63114, 63115},
     at(30, 33, 34, 40, 42), 0, false},
    {30, "Raremon", "machine_pit", 45, kModels30, {"dng411b3", 63140, 63141, 63142, 63143},
     at(33, 34, 40, 42), 0, false},
    {31, "Mecha Rogue 05", "machine_pit", 0, kModels31, {"dng411b3", 63132, 63133, 63134, 63135},
     at(33, 34, 42), at(33), false},
    {32, "LordKnightmon", "machine_pit", 41, kModels32, {"dng412b4", 63144, 63145, 63146, 63147},
     at(34, 42), at(34, 42), false},
    {33, "Imperialdramon", "machine_pit", 42, kModels33, {"stag0404", 63020, 63021, 63022, 63023},
     at(32), at(32), true},
    {34, "Daemon", "machine_pit", 0, kModels34, {},
     at(35), at(35), false},
};
static_assert(std::size(kKinds) == kLexiconKinds);

bool same(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    return true;
}

std::string quoted(std::string_view text) { return "\"" + std::string(text) + "\""; } // (no name needs an escape: ctest lexicon)

std::string bits(std::uint64_t mask) {
    std::string out = "[";
    for (int id = 0; id < kLexiconPlaces; ++id)
        if (mask >> id & 1) out += (out.size() > 1 ? ", " : "") + std::to_string(id);
    return out + "]";
}

std::string models(const LexiconKind& kind, bool counts) {
    std::string out = "[";
    for (const auto& model : kind.models)
        if (model.counts == counts) out += (out.size() > 1 ? ", " : "") + quoted(model.name);
    return out + "]";
}

} // namespace

std::span<const LexiconKind> lexicon_kinds() { return kKinds; }
std::span<const LexiconPlace> lexicon_places() { return kPlaces; }
std::span<const LexiconArea> lexicon_areas() { return kAreas; }

const LexiconKind* lexicon_kind(int id) { return id >= 1 && id <= kLexiconKinds ? &kKinds[id - 1] : nullptr; }

const LexiconKind* lexicon_kind_of_model(std::string_view model, bool* counts) {
    for (const auto& kind : kKinds)
        for (const auto& m : kind.models)
            if (same(m.name, model)) {
                if (counts) *counts = m.counts;
                return &kind;
            }
    return nullptr;
}

const LexiconKind* lexicon_kind_of_boss(std::string_view boss_key) {
    for (const char* prefix : {"e_", "f_"}) {
        bool counts = false;
        const auto* kind = lexicon_kind_of_model(prefix + std::string(boss_key), &counts);
        if (kind && counts && kind->boss_places) return kind;
    }
    return nullptr;
}

int lexicon_place_of_stage(std::string_view stage) {
    const auto* area = find_area(stage);
    if (!area) return -1;
    for (const auto& place : kPlaces)
        if (std::string_view(place.region) == area->region && std::string_view(place.name) == area->place) return place.id;
    return -1;
}

const char* lexicon_area_name(std::string_view key) {
    for (const auto& area : kAreas)
        if (key == area.key) return area.name;
    return "";
}

std::string lexicon_json() {
    std::string out = "{\n  \"format\": \"dw4-lexicon/1\",\n";
    out += "  \"source\": \"src/game/lexicon_data.cpp (dw4_lexicon_tests --export)\",\n";
    out += "  \"difficulties\": [\"n\", \"h\", \"v\"],\n  \"areas\": [\n";
    for (const auto& area : kAreas)
        out += "    {\"key\": " + quoted(area.key) + ", \"name\": " + quoted(area.name) + (&area == std::end(kAreas) - 1 ? "}\n" : "},\n");
    out += "  ],\n  \"places\": [\n";
    for (const auto& place : kPlaces)
        out += "    {\"id\": " + std::to_string(place.id) + ", \"name\": " + quoted(place.name) + ", \"region\": " + quoted(place.region) +
               ", \"area\": " + quoted(place.area) + (&place == std::end(kPlaces) - 1 ? "}\n" : "},\n");
    out += "  ],\n  \"kinds\": [\n";
    for (const auto& kind : kKinds) {
        char key[8];
        std::snprintf(key, sizeof key, "%02d", kind.id);
        out += "    {\"id\": " + std::to_string(kind.id) + ", \"key\": " + quoted(key) + ", \"name\": " + quoted(kind.name) + ", \"area\": " +
               quoted(kind.area) + ", \"card\": " + (kind.card ? std::to_string(kind.card) : std::string("null")) + ", \"counts\": " +
               models(kind, true) + ", \"helpers\": " + models(kind, false) + ", \"text\": ";
        if (kind.text.stage)
            out += "{\"stage\": " + quoted(kind.text.stage) + ", \"name\": " + std::to_string(kind.text.name) + ", \"type\": " +
                   std::to_string(kind.text.type) + ", \"attack\": " + std::to_string(kind.text.attack) + ", \"description\": " +
                   std::to_string(kind.text.description) + "}";
        else out += "null";
        out += ", \"places\": " + bits(kind.places) + ", \"bossPlaces\": " + bits(kind.boss_places) + ", \"winAtDefeat\": " +
               (kind.win_at_defeat ? "true" : "false") + (&kind == std::end(kKinds) - 1 ? "}\n" : "},\n");
    }
    return out + "  ]\n}\n";
}

} // namespace dw4::game
