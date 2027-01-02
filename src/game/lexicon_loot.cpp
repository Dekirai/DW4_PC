#include "lexicon_loot.hpp"

#include "lexicon_data.hpp"

#include "dw4/engine/difficulty.hpp"
#include "dw4/engine/igb_view.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/igb_document.hpp"
#include "dw4/resources.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <stdexcept>
#include <string_view>
#include <tuple>

namespace dw4::game {
namespace {

using engine::ObjectView;

// Do not retain a document, its objects,
// or pointers into the running engine's database on the worker.
std::vector<std::string> column(ObjectView table, std::string_view key) {
    const auto columns = table.list(12);
    for (std::size_t i = 0; i < columns.size(); ++i) {
        if (!columns[i] || columns[i].str(2) != key) continue;
        std::vector<std::string> out;
        const auto cells = table.list(13);
        for (auto j = i; j < cells.size(); j += columns.size()) {
            const auto text = cells[j] ? cells[j].str(2) : std::string_view{};
            const bool ascii = std::all_of(text.begin(), text.end(), [](unsigned char c) { return c < 128; });
            out.push_back(ascii ? std::string(text) : engine::game_text_utf8(text));
        }
        return out;
    }
    return {};
}

// As in DatabaseManager::number, the signed columns are row-major and
// little-endian. An incomplete custom disc can still display its item list.
std::vector<std::array<int, 4>> resistances(ObjectView table, std::size_t rows) {
    constexpr std::array columns = {"RES_FIRE", "RES_ICE", "RES_THUNDER", "RES_DARK"};
    std::vector<std::array<int, 4>> result(rows);
    std::array<bool, 4> found{};
    for (std::uint16_t field : {2, 4, 6}) {
        const auto names = table.list(field);
        const auto data = table.ref(field + 1);
        if (!data || names.empty()) continue;
        const auto bytes = data.memory(4);
        const std::size_t width = std::size_t(1) << (field / 2 - 1);
        if (bytes.size() / width / names.size() < rows) continue;
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (!names[i]) continue;
            const auto key = names[i].str(2);
            const auto it = std::find(columns.begin(), columns.end(), key);
            if (it == columns.end()) continue;
            const auto index = std::size_t(it - columns.begin());
            found[index] = true;
            for (std::size_t row = 0; row < rows; ++row) {
                const auto offset = (row * names.size() + i) * width;
                std::uint32_t bits = 0;
                for (std::size_t j = 0; j < width; ++j) bits |= std::uint32_t(bytes[offset + j]) << (8 * j);
                result[row][index] = width == 1 ? std::int8_t(bits) : width == 2 ? std::int16_t(bits) : std::int32_t(bits);
            }
        }
    }
    if (std::find(found.begin(), found.end(), false) != found.end()) result.clear();
    return result;
}

std::string percentage(std::int64_t hits, std::int64_t rolls) {
    if (!rolls) return "-";
    if (!hits) return "0%";
    if (hits == rolls) return "100%";
    const double value = 100.0 * double(hits) / double(rolls);
    if (value > 0 && value < 0.0001) return "<0.0001%";
    if (value < 100 && value > 99.9999) return ">99.9999%";
    char text[48];
    auto* end = std::to_chars(text, text + sizeof text, value, std::chars_format::fixed, 4).ptr;
    while (end > text && end[-1] == '0') --end;
    if (end > text && end[-1] == '.') --end;
    return std::string(text, end) + "%";
}

constexpr std::array groups = {"Key items", "Weapons", "Cores and Boards", "Chips and Plugs", "Bits and Disks"};
using Item = std::pair<int, std::string>;

Item item_name(std::string_view table, int record, std::string name) {
    // The equipment and element signs are item icons in the game font.
    // Spell out elements, as e.g. two different medals share one name.
    if (table == "insItem" && record <= 3) return {4, record == 0 ? "Bits" : "X-Data"};
    for (const char* icon : {"∈", "∋", "∨", "∧"})
        if (name.starts_with(icon)) name.erase(0, std::string_view(icon).size());
    constexpr std::pair<std::string_view, std::string_view> elements[] = {
        {"⊂", "Fire "}, {"⊃", "Ice "}, {"∪", "Thunder "}, {"∩", "Dark "}};
    for (const auto& [icon, element] : elements)
        if (name.starts_with(icon)) name.replace(0, icon.size(), element);
    if (const auto at = name.find("↑"); at != std::string::npos) {
        const auto end = at + std::string_view("↑").size();
        const auto start = at && name[at - 1] == ' ' ? at - 1 : at;
        name.replace(start, end - start, name[end] == ' ' ? "" : " ");
    }
    if (table == "weapon") return {1, name == "??????" ? "Unidentified weapon" : name};
    if (table == "armor1") return {2, name == "???????" ? "Unidentified core" : name};
    if (table == "armor2") return {2, name == "???????" ? "Unidentified board" : name};
    return {table == "impItem" ? 0 : table == "conItem" ? 4 : 3, name};
}

struct Weights {
    struct Award { std::string label; std::int64_t hits{}; };
    std::int64_t total{};
    std::map<Item, Award> items;

    void add(Item item, std::int64_t hits, bool separate_grades) {
        // Keep the exact name when only one grade drops. Several grades
        // of the same weapon share one line and one combined weight.
        const auto label = item.second;
        if (item.first == 1 && !separate_grades)
            for (std::string_view suffix : {" α", " β", " γ", " δ", " ε"})
                if (item.second.ends_with(suffix)) item.second.resize(item.second.size() - suffix.size());
        auto& award = items[item];
        if (!award.hits) award.label = label;
        else if (award.label != label) award.label = item.second;
        award.hits += hits;
    }

    int rank(std::int64_t weight) const {
        if (weight == total * 10000) return 0;
        if (weight >= total * 200) return 1;
        if (weight >= total * 30) return 2;
        return 3;
    }
};

struct Wave {
    Weights regular, last;

    std::vector<LexiconDrop> rows() const {
        constexpr std::array bands = {"always", "common", "uncommon", "rare"};
        std::map<std::tuple<int, int, std::string>, LexiconDrop> ordered;
        const auto add = [&](const Item& item, const std::string& name, int rank, std::int64_t hits, std::int64_t final_hits) {
            ordered[{item.first, rank, name}] = {groups[std::size_t(item.first)], name, bands[std::size_t(rank)], !hits,
                                                hits, regular.total * 10000, final_hits, last.total * 10000};
        };
        for (const auto& [item, award] : regular.items) {
            const auto end = last.items.find(item);
            const bool more = end != last.items.end();
            const auto& label = more && end->second.label != award.label ? item.second : award.label;
            add(item, label, regular.rank(award.hits), award.hits, more ? end->second.hits : 0);
        }
        for (const auto& [item, award] : last.items)
            if (!regular.items.contains(item)) add(item, award.label, last.rank(award.hits), 0, award.hits);
        std::vector<LexiconDrop> out;
        for (auto& [key, item] : ordered) out.push_back(std::move(item));
        return out;
    }
};

// roll_drop draws 0..9999 and accepts <= 0 after subtraction, including
// the first 0. Stop at 10000 outcomes even if the authored list is longer.
void tally(Weights& weights, const ObjectView& list, int size, const auto& names, bool separate_grades) {
    weights.total += size;
    if (!list) return;
    int left = 10000;
    for (const auto& one : list.list(3)) {
        if (!left) break;
        if (!one) continue;
        const int weight = std::clamp(one.i32(5), 0, left);
        const int hits = weight + int(left == 10000 && weight < left);
        left -= hits;
        if (!hits) continue;
        const auto table = one.str(2);
        const auto column = names.find(table);
        const int row = one.i32(3);
        if (column == names.end() || std::size_t(row) >= column->second.size()) continue;
        const auto& name = column->second[std::size_t(row)];
        if (!name.empty()) weights.add(item_name(table, row, name), std::int64_t(hits) * size, separate_grades);
    }
}

void include_counts(std::array<Wave, 3>& waves, const ObjectView& counts, int size, const auto& names, bool separate_grades) {
    for (bool final : {false, true}) {
        const auto lists = counts.list(final ? 5 : 4);
        if (lists.empty()) continue;
        for (std::size_t d = 0; d < waves.size(); ++d) {
            const auto& list = lists[std::min(d, lists.size() - 1)];
            tally(final ? waves[d].last : waves[d].regular, list, size, names, separate_grades);
        }
    }
}

// As in GeneraterManager::drop. Average the party-size variants by
// wave size. A last-only reward has its own denominator and is never
// diluted by the ordinary list.
void include_wave(std::array<Wave, 3>& waves, const ObjectView& data, const auto& names, bool separate_grades,
                  int kind, LexiconLoot& page) {
    const auto players = data.list(14);
    for (const auto& counts : players) {
        if (!counts || counts.i32(2) <= 0) continue;
        include_counts(waves, counts, counts.i32(2), names, separate_grades);
    }
    // The detail view is never averaged. Keep distinct tables for the
    // selected party, including differing grades of the very same weapon.
    for (int party = 1; party <= 4 && !players.empty(); ++party) {
        const auto& counts = players[std::min(std::size_t(party), players.size()) - 1];
        if (!counts || counts.i32(2) <= 0) continue;
        std::array<Wave, 3> exact;
        include_counts(exact, counts, 1, names, true);
        for (std::size_t d = 0; d < waves.size(); ++d) {
            auto& out = page.waves[{kind, int(d), party}];
            LexiconWave variant{counts.i32(2), exact[d].rows()};
            if (std::find(out.begin(), out.end(), variant) == out.end()) out.push_back(std::move(variant));
        }
    }
}

} // namespace

std::string LexiconDrop::odds() const {
    return percentage(regular_hits, regular_rolls) + " / " + percentage(last_hits, last_rolls);
}

std::string LexiconWave::label(std::size_t index) const {
    return "List " + std::to_string(index + 1) + " (" + std::to_string(enemies) + (enemies == 1 ? " foe)" : " foes)");
}

std::string LexiconElements::resistance(std::size_t element) const {
    if (element >= names.size()) return "-";
    auto out = percentage(low[element], 1000);
    if (low[element] != high[element]) out += " to " + percentage(high[element], 1000);
    return out;
}

std::string LexiconElements::weakest() const {
    if (low != high) return "Varies by enemy";
    const auto [minimum, maximum] = std::minmax_element(low.begin(), low.end());
    if (*minimum == *maximum) return "All equal";
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i)
        if (low[i] == *minimum) {
            if (!out.empty()) out += " / ";
            out += names[i];
        }
    return out;
}

std::string LexiconDrop::menu_name() const {
    constexpr std::pair<std::string_view, std::string_view> grades[] = {
        {"α", "Alpha"}, {"β", "Beta"}, {"γ", "Gamma"}, {"δ", "Delta"}, {"ε", "Epsilon"}};
    for (const auto& [glyph, word] : grades) {
        if (const auto at = name.find(glyph); at != std::string::npos) {
            std::string label = name;
            if (at && label[at - 1] != ' ') label.insert(at, " ");
            const auto start = label.find(glyph);
            if (const auto end = start + glyph.size(); end < label.size() && label[end] >= '0' && label[end] <= '9')
                label.insert(end, " ");
            label.replace(start, glyph.size(), word);
            return label;
        }
    }
    return name;
}

LexiconLootSource::LexiconLootSource(const MountedResources& resources) {
    const auto document = read_igb_document(resources.read("dng101b1/separate/usa_pack.igb"));
    for (const auto& object : document.objects) {
        const ObjectView info(&document, object.reference_index);
        if (info.type() != "beDBManagerInfo") continue;
        if (const auto table = info.ref(7)) {
            const std::string name(info.str(2));
            names_.try_emplace(name, column(table, name == "enemy" ? "MODEL" : "NAME"));
            if (name == "enemy" && resist_.empty()) resist_ = resistances(table, names_.at(name).size());
        }
    }
    if (!names_.contains("enemy") || names_.at("enemy").empty()) throw std::runtime_error("missing enemy models");
    // The N/H/V generator files of a stage are copies. Each contains
    // all three lists. Ultimate uses the Very Hard list before bonuses.
    for (const auto& record : resources.catalog().resources) {
        const std::string_view path(record.logical_path);
        if (!record.location || !path.ends_with("/separate/generatorn.igb")) continue;
        const int place = lexicon_place_of_stage(path.substr(0, path.find('/')));
        if (place >= 0) files_[place].push_back(record.logical_path);
    }
}

LexiconLoot LexiconLootSource::read(const MountedResources& resources, int place, bool separate_grades) const {
    LexiconLoot result;
    const auto files = files_.find(place);
    if (files == files_.end()) return result;
    const auto& models = names_.at("enemy");
    std::map<int, std::array<Wave, 3>> by_kind;
    for (const auto& path : files->second) {
        const auto document = read_igb_document(resources.read(path));
        for (const auto& object : document.objects) {
            const ObjectView info(&document, object.reference_index);
            if (info.type() != "beGeneraterInfo") continue;
            for (const auto& data : info.list(7)) {
                if (!data || std::size_t(data.i32(7)) >= models.size()) continue;
                bool main = false;
                const auto* kind = lexicon_kind_of_model(models[std::size_t(data.i32(7))], &main);
                if (!kind || !main || !(kind->places >> place & 1)) continue;
                const auto row = std::size_t(data.i32(7));
                if (row < resist_.size()) {
                    const auto& values = resist_[row];
                    auto [it, fresh] = result.elements.try_emplace(kind->id, LexiconElements{values, values});
                    if (!fresh) {
                        for (std::size_t i = 0; i < values.size(); ++i) {
                            it->second.low[i] = std::min(it->second.low[i], values[i]);
                            it->second.high[i] = std::max(it->second.high[i], values[i]);
                        }
                    }
                }
                include_wave(by_kind[kind->id], data, names_, separate_grades, kind->id, result);
            }
        }
    }
    for (const auto& [kind, waves] : by_kind)
        for (std::size_t d = 0; d < waves.size(); ++d)
            result.entries[{kind, int(d)}] = waves[d].rows();
    return result;
}

const std::vector<LexiconDrop>& LexiconLoot::for_kind(int kind, int difficulty) const {
    static const std::vector<LexiconDrop> none;
    if (difficulty < 0 || difficulty > 3) return none;
    const auto it = entries.find({kind, engine::content_difficulty(difficulty)});
    return it != entries.end() ? it->second : none;
}

const std::vector<LexiconWave>& LexiconLoot::variants(int kind, int difficulty, int players) const {
    static const std::vector<LexiconWave> none;
    if (difficulty < 0 || difficulty > 3) return none;
    const auto it = waves.find({kind, engine::content_difficulty(difficulty), players});
    return it != waves.end() ? it->second : none;
}

} // namespace dw4::game
