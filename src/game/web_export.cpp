#include "web_export.hpp"

#include "lexicon_data.hpp"
#include "lexicon_loot.hpp"
#include "texture_pack.hpp"
#include "web_stat_check.hpp"

#include "dw4/engine/igb_view.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/scene_graph.hpp"
#include "dw4/i18n/game_text.hpp"
#include "dw4/igb_document.hpp"
#include "dw4/packages.hpp"
#include "dw4/resources.hpp"
#include "dw4/textures.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace dw4::game {
namespace {

using engine::ObjectView;

// The 16 partner forms in shinka row order (src/engine/menu_text.cpp
// kPartnerRows; the server's Species.Models): the exporter checks the table
// against it, and the picture keys use these model names.
constexpr std::array<const char*, 16> kModels = {
    "p_agumon",  "p_vmon",     "p_girumon", "p_dorumon",  "p_weregaru", "p_hekabut", "p_wargrey",  "p_angelr",
    "p_beelzeb", "p_alpha",    "p_bwargrey", "p_impdrafm", "p_impdrapm", "p_metalgaru", "p_dukecrim", "p_susanoo",
};

// The tables the profile reads (WEB_PROFILE 5.5).
constexpr std::array<const char*, 8> kNeededTables = {"shinka", "weapon", "armor1", "armor2", "abChip", "pcTech", "card", "conItem"};

// One stage's documents: its language packs (separate/<name>) and the
// members of its package descriptor.
std::vector<std::pair<std::string, IgbDocument>> stage_documents(const MountedResources& resources, const std::string& stage,
                                                                 std::initializer_list<const char*> packs, bool members = true) {
    std::vector<std::pair<std::string, IgbDocument>> documents;
    for (const char* pack : packs) {
        const std::string path = stage + "/separate/" + pack;
        if (const auto* record = resources.catalog().find(path); record && record->location)
            documents.emplace_back(path, read_igb_document(resources.read(path)));
    }
    if (!members) return documents;
    try {
        const auto descriptor = load_package_descriptor(resources, stage + ".igb");
        for (const auto& member : descriptor.members)
            if (member.location) documents.emplace_back(stage + ".igb:" + std::to_string(member.index), read_package_member(resources, member));
    } catch (const std::exception&) {
        // A stage without a package: its packs only.
    }
    return documents;
}

// Decoded textures come bottom row first (docs/L10N_PS2.md, presence_art.cpp):
// the stored rows reversed are the picture upright.
RgbaImage upright(const RgbaImage& image) {
    RgbaImage out = image;
    const std::size_t row = std::size_t(image.width) * 4;
    for (std::uint32_t y = 0; y < image.height; ++y)
        std::copy_n(image.rgba.begin() + std::ptrdiff_t(std::size_t(image.height - 1 - y) * row), row,
                    out.rgba.begin() + std::ptrdiff_t(std::size_t(y) * row));
    return out;
}

std::string safe_name(std::string_view name) {
    std::string out;
    for (const char c : name) out += (std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-') ? c : '_';
    return out.empty() ? std::string("_") : out;
}

// ---------------------------------------------------------------------------
// JSON text
void json_string(std::ostream& out, std::string_view text) {
    out << '"';
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        switch (c) {
        case '"': out << "\\\""; break;
        case '\\': out << "\\\\"; break;
        case '\n': out << "\\n"; break;
        case '\r': out << "\\r"; break;
        case '\t': out << "\\t"; break;
        default:
            if (c < 0x20) {
                static const char* hex = "0123456789abcdef";
                out << "\\u00" << hex[c >> 4] << hex[c & 15];
            } else {
                out << ch;
            }
        }
    }
    out << '"';
}

// Only the private game data export contains the names. The website gates
// them by the visitor's account book, just as the game's menus do.
std::string export_lexicon_loot(const MountedResources& resources) {
    const LexiconLootSource source(resources);
    std::map<int, LexiconLoot> by_place;
    for (const auto& place : lexicon_places()) by_place.emplace(place.id, source.read(resources, place.id, true));
    std::ostringstream out;
    out << R"({"format":1,"separateGrades":true,"rows":[)";
    bool first = true;
    for (const auto& kind : lexicon_kinds()) {
        for (const auto& [place, page] : by_place) {
            for (int d = 0; d < 4; ++d) {
                for (const auto& item : page.for_kind(kind.id, d)) {
                    if (!first) out << ',';
                    first = false;
                    out << R"({"kind":)" << kind.id << R"(,"place":)" << place << R"(,"difficulty":)" << d
                        << R"(,"last":)" << (item.last ? "true" : "false") << R"(,"group":)";
                    json_string(out, item.group);
                    out << R"(,"band":)";
                    json_string(out, item.band);
                    out << R"(,"name":)";
                    json_string(out, item.name);
                    out << R"(,"regularHits":)" << item.regular_hits << R"(,"regularRolls":)" << item.regular_rolls
                        << R"(,"lastHits":)" << item.last_hits << R"(,"lastRolls":)" << item.last_rolls << '}';
                }
            }
        }
    }
    if (first) throw std::runtime_error("no loot lists found");
    out << R"(],"elements":[)";
    first = true;
    for (const auto& [place, page] : by_place)
        for (const auto& [kind, elements] : page.elements)
            for (int d = 0; d < 4; ++d) {
                if (!first) out << ',';
                first = false;
                out << R"({"kind":)" << kind << R"(,"place":)" << place << R"(,"difficulty":)" << d << R"(,"low":[)";
                for (std::size_t i = 0; i < elements.low.size(); ++i) out << (i ? "," : "") << elements.low[i];
                out << R"(],"high":[)";
                for (std::size_t i = 0; i < elements.high.size(); ++i) out << (i ? "," : "") << elements.high[i];
                out << "]}";
            }
    out << "]}\n";
    return out.str();
}

// A string cell: 7-bit ASCII byte for byte (keys such as MODEL_NAME compare
// exactly), anything else through the game's text decoding.
std::string cell_text(std::string_view raw) {
    const bool ascii = std::all_of(raw.begin(), raw.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; });
    return ascii ? std::string(raw) : engine::game_text_utf8(raw);
}

// ---------------------------------------------------------------------------
// The database tables (beDBManagerInfo -> beDataBase), format 1: every group
// as it is (WEB_PROFILE 5.4, critique C3). The engine's DatabaseManager reads
// char (2/3), short (4/5), int (6/7), bool (10/11) and string (12/13); float
// is 8/9. Data blobs are little-endian, row-major: cell (row, column) at
// (row * columns + column) * width.
struct TableDump {
    std::string pack;
    std::string json; // the table's object
    int rows{};
    std::map<std::string, std::vector<std::string>> strings; // for the checks
};

std::uint32_t read_le(std::span<const std::uint8_t> bytes, std::size_t at, std::size_t width) {
    std::uint32_t v = 0;
    for (std::size_t i = 0; i < width; ++i) v |= std::uint32_t(bytes[at + i]) << (8 * i);
    return v;
}

TableDump dump_table(const std::string& pack, const ObjectView& table) {
    TableDump dump;
    dump.pack = pack;
    const auto string_names = table.list(12);
    const auto string_values = table.list(13);
    dump.rows = string_names.empty() ? 0 : int(string_values.size() / string_names.size());
    std::ostringstream out;
    out << "{\"pack\":";
    json_string(out, pack);
    out << ",\"rows\":" << dump.rows << ",\"groups\":{";
    struct Group { const char* name; std::uint16_t names, data; std::size_t width; char kind; };
    static constexpr Group groups[] = {
        {"char", 2, 3, 1, 'c'}, {"short", 4, 5, 2, 's'}, {"int", 6, 7, 4, 'i'}, {"float", 8, 9, 4, 'f'}, {"bool", 10, 11, 1, 'b'}};
    bool first_group = true;
    for (const auto& group : groups) {
        const auto names = table.list(group.names);
        if (names.empty()) continue;
        const auto data = table.ref(group.data);
        const auto bytes = data ? data.memory(4) : std::span<const std::uint8_t>{};
        out << (first_group ? "" : ",") << '"' << group.name << "\":{";
        first_group = false;
        for (std::size_t c = 0; c < names.size(); ++c) {
            out << (c ? "," : "");
            json_string(out, names[c] ? names[c].str(2) : std::string_view{});
            out << ":[";
            for (std::size_t row = 0;; ++row) {
                const std::size_t at = (row * names.size() + c) * group.width;
                if (at + group.width > bytes.size()) break;
                const std::uint32_t v = read_le(bytes, at, group.width);
                out << (row ? "," : "");
                switch (group.kind) {
                case 'c': out << int(std::int8_t(v)); break;
                case 's': out << int(std::int16_t(v)); break;
                case 'i': out << std::int32_t(v); break;
                case 'b': out << v; break; // the raw byte, as number() reads it
                default: {
                    float f;
                    std::memcpy(&f, &v, 4);
                    if (!std::isfinite(f)) {
                        out << "null";
                        break;
                    }
                    char text[32];
                    const auto end = std::to_chars(text, text + sizeof text, f).ptr; // shortest round trip
                    out << std::string_view(text, std::size_t(end - text));
                }
                }
            }
            out << ']';
        }
        out << '}';
    }
    if (!string_names.empty()) {
        out << (first_group ? "" : ",") << "\"string\":{";
        for (std::size_t c = 0; c < string_names.size(); ++c) {
            const std::string column(string_names[c] ? string_names[c].str(2) : std::string_view{});
            auto& values = dump.strings[column];
            out << (c ? "," : "");
            json_string(out, column);
            out << ":[";
            for (int row = 0; row < dump.rows; ++row) {
                const std::size_t at = std::size_t(row) * string_names.size() + c;
                const std::string text = at < string_values.size() && string_values[at] ? cell_text(string_values[at].str(2)) : std::string();
                values.push_back(text);
                out << (row ? "," : "");
                json_string(out, text);
            }
            out << ']';
        }
        out << '}';
    }
    out << "}}";
    dump.json = out.str();
    return dump;
}

// Every table of a document's info list, by its game name.
void read_tables(const std::string& pack, const IgbDocument& document, std::map<std::string, TableDump>& tables,
                 const std::set<std::string>* only = nullptr) {
    if (!document.info_list_reference) return;
    for (const auto& element : document.object_list(*document.info_list_reference)) {
        if (!element) continue;
        const ObjectView info(&document, *element);
        if (info.type() != "beDBManagerInfo") continue;
        const std::string name(info.str(2));
        if (only && !only->contains(name)) continue;
        if (const auto table = info.ref(7); table && !tables.contains(name)) tables.emplace(name, dump_table(pack, table));
    }
}

// ---------------------------------------------------------------------------
// The probe (DW4_WEB_EXPORT_PROBE=1): every texture of the candidate stages
// upright into <folder>/probe, their list and the tables of each pack, to
// check the sources the exporter cuts from (WEB_PROFILE stage 3).
void probe(const MountedResources& resources, const std::filesystem::path& folder) {
    std::error_code error;
    std::filesystem::create_directories(folder / "probe", error);
    std::ofstream list(folder / "probe" / "list.txt");
    for (const char* stage : {"stagis10", "stagis11", "stagis12", "stagis20", "dng101b1"}) {
        const auto dir = folder / "probe" / stage;
        std::filesystem::create_directories(dir, error);
        for (auto& [path, document] : stage_documents(resources, stage, {"usa_pack.igb", "aus_pack.igb"})) {
            std::map<std::string, TableDump> tables;
            read_tables(path, document, tables);
            list << path << " tables:";
            for (const auto& [name, t] : tables) list << ' ' << name << '(' << t.rows << ')';
            list << '\n';
            for (const auto& texture : list_igb_textures(document)) {
                list << "  " << texture.name << ' ' << texture.width << 'x' << texture.height << (texture.supported ? "" : " unsupported")
                     << '\n';
                if (!texture.supported || std::string_view(stage) == "dng101b1") continue;
                const auto file = dir / (safe_name(path.substr(path.find_last_of("/:") + 1)) + "__" + safe_name(texture.name) + ".png");
                if (std::filesystem::exists(file)) continue;
                const auto image = upright(decode_igb_texture(document, texture.reference_index));
                TexturePack::write_png(file, image.rgba.data(), int(image.width), int(image.height));
            }
        }
    }
    // The game font's atlas (bectext.igb).
    const auto document = read_igb_document(resources.read("bectext.igb"));
    for (const auto& texture : list_igb_textures(document)) {
        list << "bectext " << texture.name << ' ' << texture.width << 'x' << texture.height << '\n';
        const auto image = upright(decode_igb_texture(document, texture.reference_index));
        TexturePack::write_png(folder / "probe" / ("bectext__" + safe_name(texture.name) + ".png"), image.rgba.data(), int(image.width),
                               int(image.height));
    }
    const auto fonts = engine::read_font_images(document);
    for (const auto& [name, font] : fonts) {
        list << "font " << name << " glyphs " << font->glyphs.size();
        for (const char16_t code : {u'∈', u'∋', u'∨', u'∧', u'¶', u'⊂', u'⊃', u'∪', u'∩', u'⊆'})
            if (const auto g = font->glyphs.find(code); g != font->glyphs.end())
                list << " U+" << std::hex << int(code) << std::dec << '[' << g->second.u0 << ',' << g->second.v0 << ',' << g->second.u1 << ','
                     << g->second.v1 << ']';
        list << '\n';
    }
}

// ---------------------------------------------------------------------------
// The pictures

// The faces' 4x4 grid in charaicon.png (soft-halo variant, stagis10 /
// stagis12 usa_pack.igb), left to right, top to bottom (docs/SEAMLESS.md
// 9.1.11).
constexpr std::array<const char*, 16> kFaceGrid = {
    "p_agumon",  "p_vmon",     "p_girumon", "p_dorumon", "p_angelr",  "p_alpha",   "p_beelzeb",   "p_hekabut",
    "p_weregaru", "p_wargrey", "p_impdrafm", "p_impdrapm", "p_dukecrim", "p_susanoo", "p_metalgaru", "p_bwargrey",
};

// The ten item glyphs of the game font and their icon names (the server's
// Gear.Icons).
constexpr std::array<std::pair<char16_t, const char*>, 10> kIcons = {{
    {u'∈', "weapon"}, {u'∋', "armor1"}, {u'∨', "armor2"}, {u'∧', "chip"}, {u'¶', "xdata"},
    {u'⊂', "fire"}, {u'⊃', "ice"}, {u'∪', "thunder"}, {u'∩', "dark"}, {u'⊆', "equipped"},
}};

struct Picture {
    std::string key; // art/forms/p_agumon.png
    std::string label;
    RgbaImage image;
};

RgbaImage crop(const RgbaImage& image, std::uint32_t x0, std::uint32_t y0, std::uint32_t w, std::uint32_t h) {
    RgbaImage out;
    out.width = w;
    out.height = h;
    out.rgba.assign(std::size_t(w) * h * 4, 0);
    for (std::uint32_t y = 0; y < h && y0 + y < image.height; ++y)
        for (std::uint32_t x = 0; x < w && x0 + x < image.width; ++x)
            std::copy_n(image.rgba.begin() + std::ptrdiff_t((std::size_t(y0 + y) * image.width + x0 + x) * 4), 4,
                        out.rgba.begin() + std::ptrdiff_t((std::size_t(y) * w + x) * 4));
    return out;
}

bool has_alpha(const RgbaImage& image) {
    for (std::size_t i = 3; i < image.rgba.size(); i += 4)
        if (image.rgba[i] > 8) return true;
    return false;
}

std::optional<RgbaImage> find_texture(const std::vector<std::pair<std::string, IgbDocument>>& documents, std::string_view name,
                                      std::string* source = nullptr) {
    for (const auto& [path, document] : documents)
        for (const auto& texture : list_igb_textures(document))
            if (texture.supported && texture.name == name) {
                if (source) *source = path;
                return upright(decode_igb_texture(document, texture.reference_index));
            }
    return std::nullopt;
}

// The 16 faces cut from the charaicon grid.
std::vector<Picture> faces(const MountedResources& resources, std::vector<std::string>& problems) {
    std::vector<Picture> out;
    for (const char* stage : {"stagis10", "stagis12"}) {
        const auto documents = stage_documents(resources, stage, {"usa_pack.igb"}, false);
        const auto grid = find_texture(documents, "charaicon.png");
        if (!grid || grid->width < 4 || grid->height < 4) continue;
        const std::uint32_t w = grid->width / 4, h = grid->height / 4;
        for (std::size_t i = 0; i < kFaceGrid.size(); ++i) {
            auto cell = crop(*grid, std::uint32_t(i % 4) * w, std::uint32_t(i / 4) * h, w, h);
            if (!has_alpha(cell)) problems.push_back(std::string("face ") + kFaceGrid[i] + " is empty");
            out.push_back({std::string("art/forms/") + kFaceGrid[i] + ".png", kFaceGrid[i], std::move(cell)});
        }
        return out;
    }
    problems.push_back("no charaicon.png in stagis10 or stagis12");
    return out;
}

// The staff roll's form renders (stagis20 aus_pack.igb: the texture named
// like the model without p_, Alphamon's alpha8.png), brightened by 255 / the
// brightest channel (the game draws them dimmed).
std::vector<Picture> renders(const MountedResources& resources, std::vector<std::string>& notes) {
    std::vector<Picture> out;
    const auto documents = stage_documents(resources, "stagis20", {"aus_pack.igb", "usa_pack.igb"}, false);
    for (const char* model : kModels) {
        const std::string name = std::string_view(model) == "p_alpha" ? "alpha8.png" : std::string(model + 2) + ".png";
        auto image = find_texture(documents, name);
        if (!image || !has_alpha(*image)) {
            notes.push_back(std::string("no render of ") + model + " (" + name + ")");
            continue;
        }
        int brightest = 0;
        for (std::size_t i = 0; i < image->rgba.size(); i += 4)
            if (image->rgba[i + 3] > 0) brightest = std::max({brightest, int(image->rgba[i]), int(image->rgba[i + 1]), int(image->rgba[i + 2])});
        if (brightest > 0 && brightest < 255)
            for (std::size_t i = 0; i < image->rgba.size(); i += 4)
                for (std::size_t c = 0; c < 3; ++c)
                    image->rgba[i + c] = std::uint8_t(std::min(255, (int(image->rgba[i + c]) * 255 + brightest / 2) / brightest));
        out.push_back({std::string("art/forms_full/") + model + ".png", model, std::move(*image)});
    }
    return out;
}

// The ten item icons: the NORMAL font's glyph cells (bectext.igb), white with
// the glyph's coverage as alpha, centred on a square.
std::vector<Picture> icons(const MountedResources& resources, std::vector<std::string>& problems) {
    std::vector<Picture> out;
    const auto document = read_igb_document(resources.read("bectext.igb"));
    const auto fonts = engine::read_font_images(document);
    const auto normal = fonts.find("NORMAL");
    if (normal == fonts.end() || !normal->second->binding || !normal->second->binding->image) {
        problems.push_back("bectext.igb has no NORMAL font");
        return out;
    }
    // The atlas as stored (bottom row first), as the glyphs' texture coordinates address it.
    const auto atlas = decode_igb_texture(document, normal->second->binding->image.reference());
    for (const auto& [code, name] : kIcons) {
        const auto glyph = normal->second->glyphs.find(std::uint32_t(code));
        if (glyph == normal->second->glyphs.end()) {
            problems.push_back(std::string("the font has no glyph for the ") + name + " icon");
            continue;
        }
        const auto& g = glyph->second;
        const auto x0 = std::uint32_t(std::lround(std::min(g.u0, g.u1) * float(atlas.width)));
        const auto x1 = std::uint32_t(std::lround(std::max(g.u0, g.u1) * float(atlas.width)));
        const auto y0 = std::uint32_t(std::lround(std::min(g.v0, g.v1) * float(atlas.height)));
        const auto y1 = std::uint32_t(std::lround(std::max(g.v0, g.v1) * float(atlas.height)));
        if (x1 <= x0 || y1 <= y0 || x1 > atlas.width || y1 > atlas.height) {
            problems.push_back(std::string("the ") + name + " glyph's cell is outside the atlas");
            continue;
        }
        const auto cell = upright(crop(atlas, x0, y0, x1 - x0, y1 - y0));
        // Coverage: the alpha channel, or the brightness where the cell is opaque.
        bool opaque = true;
        for (std::size_t i = 3; i < cell.rgba.size(); i += 4) opaque = opaque && cell.rgba[i] == 255;
        const std::uint32_t side = std::max(cell.width, cell.height);
        RgbaImage icon;
        icon.width = icon.height = side;
        icon.rgba.assign(std::size_t(side) * side * 4, 0);
        const std::uint32_t ox = (side - cell.width) / 2, oy = (side - cell.height) / 2;
        for (std::uint32_t y = 0; y < cell.height; ++y)
            for (std::uint32_t x = 0; x < cell.width; ++x) {
                const auto* p = &cell.rgba[(std::size_t(y) * cell.width + x) * 4];
                const std::uint8_t a = opaque ? std::max({p[0], p[1], p[2]}) : p[3];
                auto* q = &icon.rgba[(std::size_t(y + oy) * side + x + ox) * 4];
                q[0] = q[1] = q[2] = 255;
                q[3] = a;
            }
        if (!has_alpha(icon)) problems.push_back(std::string("the ") + name + " icon is empty");
        out.push_back({std::string("art/icons/") + name + ".png", name, std::move(icon)});
    }
    return out;
}

// The album's cards (stagis11 aus_pack.igb, WEB_PROFILE stage 4): cardNN.dds
// is the whole face of the card of row NN-1 (the album's model j_shcardNN,
// CARDINFO), card00.dds the blank card j_shcard00 the album shows for a
// missing one (the back). All or none: a disc without them keeps the names.
std::vector<Picture> cards(const MountedResources& resources, std::vector<std::string>& problems, std::vector<std::string>& notes) {
    std::vector<Picture> out;
    const auto documents = stage_documents(resources, "stagis11", {"aus_pack.igb", "usa_pack.igb"}, false);
    for (int n = 0; n <= 50; ++n) {
        char name[16];
        std::snprintf(name, sizeof name, "card%02d.dds", n);
        auto image = find_texture(documents, name);
        if (!image) continue;
        if (image->width != image->height || image->width < 16) {
            problems.push_back(std::string(name) + " is " + std::to_string(image->width) + "x" + std::to_string(image->height));
            continue;
        }
        char key[32];
        if (n == 0) std::snprintf(key, sizeof key, "art/cards/back.png");
        else std::snprintf(key, sizeof key, "art/cards/card_%02d.png", n);
        out.push_back({key, n == 0 ? std::string("back") : std::string(name).substr(0, 6), std::move(*image)});
    }
    if (out.empty()) notes.push_back("no card pictures (card00..card50.dds of stagis11): the album shows names");
    else if (out.size() != 51) problems.push_back("only " + std::to_string(out.size()) + " of the 51 card pictures (card00..card50.dds)");
    return out;
}

// ---------------------------------------------------------------------------
// Files and the manifest

struct Written {
    std::string key;
    std::uintmax_t size{};
    std::string sha256;
    std::uint32_t width{}, height{};
};

// A file read back whole (a read error ends it early, so it compares unequal);
// nothing when it cannot be opened.
std::optional<std::string> read_back(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// Every file of the export is written, then read back and compared, and the
// manifest gets the hash of what it must hold: a file that could not be
// written whole (a full disk, a locked file of an earlier export) is a
// problem, never an old or cut file with a matching hash (WEB_PROFILE 5.5).
std::optional<Written> write_file(const std::filesystem::path& folder, const std::string& key, const std::string& bytes) {
    const auto file = folder / std::filesystem::path(key);
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), std::streamsize(bytes.size()));
        out.close();
        if (out.fail()) return std::nullopt;
    }
    if (read_back(file) != bytes) return std::nullopt;
    return Written{key, bytes.size(), i18n::sha256_hex(bytes)};
}

// A picture through the PNG writer: the file read back must decode to exactly
// the picture's pixels.
std::optional<Written> write_picture(const std::filesystem::path& folder, const Picture& picture) {
    const auto file = folder / std::filesystem::path(picture.key);
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    const auto& image = picture.image;
    if (!TexturePack::write_png(file, image.rgba.data(), int(image.width), int(image.height))) return std::nullopt;
    const auto bytes = read_back(file);
    if (!bytes) return std::nullopt;
    const auto decoded = TexturePack::read_png(std::vector<std::uint8_t>(bytes->begin(), bytes->end()));
    if (!decoded || decoded->width != int(image.width) || decoded->height != int(image.height) || decoded->rgba != image.rgba)
        return std::nullopt;
    return Written{picture.key, bytes->size(), i18n::sha256_hex(*bytes), image.width, image.height};
}

std::string utc_now() {
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &now);
#else
    gmtime_r(&now, &tm);
#endif
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return text;
}

void write_preview(const std::filesystem::path& folder, const std::vector<Picture>& pictures, const std::map<std::string, TableDump>& tables,
                   const std::vector<std::string>& notes) {
    std::ofstream out(folder / "preview.html", std::ios::binary);
    out << "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\"><title>DW4 web export preview</title><style>"
           "body{background:#070F24;color:#E5E5E5;font-family:system-ui,sans-serif;margin:1.5rem}"
           "figure{display:inline-block;margin:.4rem;text-align:center;font-size:.8rem;vertical-align:top}"
           "img{background:#143062;image-rendering:auto}.icon img{width:48px;height:48px}"
           "</style></head><body><h1>Web export preview</h1><p>Local only: check that every picture is upright and complete. "
           "Not served by the server.</p>";
    std::string group;
    for (const auto& p : pictures) {
        const std::string g = p.key.substr(4, p.key.find('/', 4) - 4);
        if (g != group) out << "<h2>" << (group = g) << "</h2>";
        out << "<figure" << (g == "icons" ? " class=\"icon\"" : "") << "><img src=\"" << p.key << "\" alt=\"\"><figcaption>" << p.label
            << "</figcaption></figure>";
    }
    out << "<h2>Tables</h2><ul>";
    for (const auto& [name, t] : tables) out << "<li>" << name << ": " << t.rows << " rows (" << t.pack << ")</li>";
    out << "</ul>";
    if (!notes.empty()) {
        out << "<h2>Notes</h2><ul>";
        for (const auto& n : notes) out << "<li>" << n << "</li>";
        out << "</ul>";
    }
    out << "</body></html>\n";
}

} // namespace

int export_web(const std::filesystem::path& data, const std::filesystem::path& folder, const WebExportInfo& info) {
    const auto resources = MountedResources::open(data);
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    if (const char* p = std::getenv("DW4_WEB_EXPORT_PROBE"); p && *p && *p != '0') {
        probe(resources, folder);
        std::cout << "probe written to " << (folder / "probe").string() << '\n';
        return 0;
    }
    // A manifest of an earlier run goes first: the folder is incomplete until this run writes its own.
    std::filesystem::remove(folder / "manifest.json", error);

    std::vector<std::string> problems, notes;
    // The tables: every one of the dungeon pack (the stages carry copies), the card table from the card shop's packs.
    std::map<std::string, TableDump> tables;
    try {
        for (const auto& [path, document] : stage_documents(resources, "dng101b1", {"usa_pack.igb"}, false))
            read_tables(path, document, tables);
        if (!tables.contains("card")) {
            const std::set<std::string> card{"card"};
            for (const auto& [path, document] : stage_documents(resources, "stagis11", {"usa_pack.igb", "aus_pack.igb"}, false))
                read_tables(path, document, tables, &card);
        }
    } catch (const std::exception& e) {
        problems.push_back(std::string("tables: ") + e.what());
    }
    std::vector<std::string> missing;
    for (const char* name : kNeededTables)
        if (!tables.contains(name)) missing.push_back(name);
    for (const auto& name : missing) problems.push_back("table " + name + " is missing");
    if (const auto shinka = tables.find("shinka"); shinka != tables.end()) {
        const auto models = shinka->second.strings.find("MODEL_NAME");
        bool order = models != shinka->second.strings.end() && models->second.size() >= kModels.size();
        for (std::size_t i = 0; order && i < kModels.size(); ++i) order = models->second[i] == kModels[i];
        if (!order) problems.push_back("shinka's MODEL_NAME rows are not the 16 partner forms in order");
    }

    std::vector<Picture> pictures;
    try {
        for (auto* part : {&faces, &icons}) {
            auto list = (*part)(resources, problems);
            std::move(list.begin(), list.end(), std::back_inserter(pictures));
        }
        auto list = renders(resources, notes);
        std::move(list.begin(), list.end(), std::back_inserter(pictures));
        list = cards(resources, problems, notes);
        std::move(list.begin(), list.end(), std::back_inserter(pictures));
    } catch (const std::exception& e) {
        problems.push_back(std::string("pictures: ") + e.what());
    }
    std::sort(pictures.begin(), pictures.end(), [](const Picture& a, const Picture& b) { return a.key < b.key; });

    std::vector<Written> files;
    for (const auto& picture : pictures) {
        if (const auto written = write_picture(folder, picture)) files.push_back(*written);
        else problems.push_back("could not write " + picture.key);
    }
    const auto write_data = [&](const std::string& key, const std::string& bytes) {
        if (const auto written = write_file(folder, key, bytes)) files.push_back(*written);
        else problems.push_back("could not write " + key);
    };
    {
        std::ostringstream out;
        out << "{\"format\":1,\"tables\":{";
        bool first = true;
        for (const auto& [name, t] : tables) {
            out << (first ? "" : ",");
            first = false;
            json_string(out, name);
            out << ':' << t.json;
        }
        out << "}}\n";
        write_data("data/game_data.json", out.str());
    }
    try {
        write_data("data/lexicon_loot.json", export_lexicon_loot(resources));
    } catch (const std::exception& e) {
        problems.push_back(std::string("lexicon loot: ") + e.what());
    }
    // The status values' reference (WEB_PROFILE 4.1): only with the tables the check reads.
    if (missing.empty()) {
        if (const auto check = make_stat_check(data, problems)) {
            write_data("data/stat_check.bin", check->bin);
            write_data("data/stat_check.json", check->json);
        }
    }
    std::sort(files.begin(), files.end(), [](const Written& a, const Written& b) { return a.key < b.key; });
    write_preview(folder, pictures, tables, notes);

    for (const auto& note : notes) std::cout << "note: " << note << '\n';
    if (!problems.empty()) {
        for (const auto& problem : problems) std::cerr << "problem: " << problem << '\n';
        std::cerr << "no manifest written: the folder is incomplete (" << problems.size() << " problems)\n";
        return 1;
    }
    // The manifest last: a folder without it is incomplete.
    std::ostringstream manifest;
    manifest << "{\"format\":1,\"exporter\":";
    json_string(manifest, info.exporter);
    manifest << ",\"exportedAt\":\"" << utc_now() << "\",\"dataHash\":\"" << info.data_hash << "\",\"tablesFound\":[";
    bool first = true;
    for (const auto& [name, t] : tables) {
        manifest << (first ? "" : ",");
        first = false;
        json_string(manifest, name);
    }
    manifest << "],\"tablesMissing\":[],\"files\":[";
    for (std::size_t i = 0; i < files.size(); ++i) {
        const auto& f = files[i];
        manifest << (i ? ",\n" : "\n") << "{\"key\":";
        json_string(manifest, f.key);
        manifest << ",\"size\":" << f.size << ",\"sha256\":\"" << f.sha256 << '"';
        if (f.width) manifest << ",\"width\":" << f.width << ",\"height\":" << f.height;
        manifest << '}';
    }
    manifest << "\n]}\n";
    if (!write_file(folder, "manifest.json", manifest.str())) {
        std::filesystem::remove(folder / "manifest.json", error);
        std::cerr << "problem: could not write manifest.json\nno manifest written: the folder is incomplete (1 problem)\n";
        return 1;
    }
    const auto count = [&](std::string_view prefix) {
        return std::count_if(files.begin(), files.end(), [&](const Written& f) { return f.key.starts_with(prefix); });
    };
    std::cout << "web export: " << count("art/forms/") << " faces, " << count("art/forms_full/") << " renders, " << count("art/cards/") << " card pictures, " << count("art/icons/")
              << " icons, " << tables.size()
              << " tables, " << kStatCheckRecords << " stat check records, data hash " << info.data_hash << " -> " << folder.string()
              << " (look at preview.html)\n";
    return 0;
}

} // namespace dw4::game
