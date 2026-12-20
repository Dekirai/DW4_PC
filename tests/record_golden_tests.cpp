// The character tables' golden vectors (data/online/record_golden.json, written by tools/online/record_golden.py): the
// client's save code agrees with the server's mapping of the record into the tables (server/DW4Online/src/
// DW4Online.Domain/Save/CharacterRows.cs, RecordGoldenTests.cs reads the same file). For every vector the rows, put into
// a save::Record with the game's own tables (kPartnerRows for DIGIMONNAME, ItemDevice::pack for the device and disk
// words), encode to the vector's bytes; the bytes decode to a Record whose words unpack (ItemDevice::unpack) to the rows
// the server reads back, and encode again to the same bytes. Asset free.
#include "dw4/engine/managers.hpp"
#include "dw4/save_data.hpp"
#include "menu_text.hpp"
#include "online/json.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4;
namespace json = dw4::game::online::json;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
const std::filesystem::path kSource = DW4_SOURCE_DIR;

// Record bytes 1-3 (the loot boxes opened, unused by the original game) are in save::Record once FUSION_LOOTBOX gives
// it boxes_opened; until then the client writes them as 0 and the comparison leaves them out.
template <class R>
constexpr bool kHoldsBoxes = requires(R r) { r.boxes_opened; };
template <class R>
void set_boxes(R& r, std::int64_t boxes) {
    if constexpr (kHoldsBoxes<R>) r.boxes_opened = decltype(r.boxes_opened)(boxes);
}

json::Value load(const char* relative) {
    std::ifstream file(kSource / relative, std::ios::binary);
    check(bool(file), std::string(relative) + " is readable");
    std::stringstream text;
    text << file.rdbuf();
    auto value = json::parse(text.str());
    check(value.has_value(), std::string(relative) + " parses");
    return *value;
}

std::int64_t num(const json::Value& v) {
    const auto n = v.i64();
    check(n.has_value(), "a number");
    return *n;
}
std::string text(const json::Value& v) {
    const auto s = v.str();
    check(s.has_value(), "a string");
    return *s;
}

std::u16string utf16(const std::string& utf8) {
    std::u16string out;
    for (std::size_t i = 0; i < utf8.size();) {
        const auto c = std::uint8_t(utf8[i]);
        const int extra = c < 0x80 ? 0 : c < 0xE0 ? 1 : 2;
        char32_t code = extra == 0 ? c : extra == 1 ? (c & 0x1F) : (c & 0x0F);
        for (int k = 1; k <= extra; ++k) code = code << 6 | (std::uint8_t(utf8.at(i + std::size_t(k))) & 0x3F);
        out.push_back(char16_t(code));
        i += std::size_t(extra) + 1;
    }
    return out;
}

std::vector<std::uint8_t> bytes_of(const json::Value& runs) {
    std::vector<std::uint8_t> b(save::kRecordSize, 0);
    for (const auto& run : runs.items) {
        auto at = std::size_t(num(run.items.at(0)));
        const auto hex = text(run.items.at(1));
        for (std::size_t i = 0; i + 1 < hex.size(); i += 2) b.at(at++) = std::uint8_t(std::stoul(hex.substr(i, 2), nullptr, 16));
    }
    return b;
}

const char* const kKinds[4] = {"weapon", "armor1", "armor2", "abChip"};
int kind_of(const std::string& name) {
    for (int k = 0; k < 4; ++k)
        if (name == kKinds[k]) return k;
    throw std::runtime_error("unknown device kind " + name);
}

struct Place {
    const char* equip;
    int places;
};
// The equipment lists in record order: POWERSOCKET, POWERPOCKET, MAINSLOT, MAINPOCKET, SUBSLOT.
const Place kPlaces[5] = {{"weapon", 3}, {"weapon_chip", 5}, {"core", 1}, {"core_chip", 5}, {"board", 1}};
std::int32_t* list_of(save::Record& r, int list) {
    switch (list) {
    case 0: return r.power_socket.data();
    case 1: return r.power_pocket.data();
    case 2: return &r.main_slot;
    case 3: return r.main_pocket.data();
    default: return &r.sub_slot;
    }
}

// The rows of a folder (or the disks) in the record's order: by sort, then the list's order.
std::vector<const json::Value*> ordered(const json::Value& items, const char* folder) {
    std::vector<const json::Value*> out;
    for (const auto& d : items.items)
        if (!folder || text(d["folder"]) == folder) out.push_back(&d);
    std::stable_sort(out.begin(), out.end(), [](const json::Value* a, const json::Value* b) { return num((*a)["sort"]) < num((*b)["sort"]); });
    return out;
}

std::int32_t device_word(const json::Value& d) {
    engine::ItemDevice device{kind_of(text(d["kind"])), int(num(d["record_no"])), d.find("equip") != nullptr, int(num(d["mods"])),
                              int(num(d["plus"]))};
    return std::int32_t(device.pack());
}

// The rows as the client's save::Record.
save::Record record_of(const json::Value& rows) {
    save::Record r;
    const auto& s = rows["slot"];
    const auto current = num(s["current_form"]);
    r.blank = false;
    r.used = true;
    set_boxes(r, num(s["lootboxes_opened"]));
    r.unique = std::uint32_t(num(s["unique_id"]));
    r.digimon = engine::menu::kPartnerRows[current].model;
    r.name = utf16(text(s["player_name"]));
    r.hp = std::int32_t(num(s["hp"]));
    r.max_hp = std::int32_t(num(s["max_hp_saved"]));
    r.mp = std::int32_t(num(s["mp"]));
    r.max_mp = std::int32_t(num(s["max_mp_saved"]));
    r.xdata = std::int32_t(num(s["xdata"]));
    r.bits = std::int32_t(num(s["bits"]));
    r.bank_bits = std::int32_t(num(s["bank_bits"]));
    for (const auto& f : rows["forms"].items) {
        const auto form = std::size_t(num(f["form"]));
        r.base_isuse[form] = std::uint8_t(num(f["reached"]));
        r.base_level[form] = std::int32_t(num(f["level"]));
        r.base_exp[form] = std::int32_t(num(f["exp"]));
        for (std::size_t k = 0; k < 9; ++k) r.base_skill[form][k] = std::int32_t(num(f["skills"].items.at(k)));
        for (std::size_t k = 0; k < 11; ++k) r.base_upcnt[form][k] = std::int32_t(num(f["boosts"].items.at(k)));
        if (std::int64_t(form) == current) r.level = r.base_level[form];
    }
    const auto folder = ordered(rows["devices"], "folder");
    const auto bank = ordered(rows["devices"], "bank");
    r.devices.fill(-1);
    r.bank.fill(-1);
    for (std::size_t i = 0; i < folder.size(); ++i) r.devices.at(i) = device_word(*folder[i]);
    for (std::size_t i = 0; i < bank.size(); ++i) r.bank.at(i) = device_word(*bank[i]);
    for (int list = 0; list < 5; ++list)
        for (int k = 0; k < kPlaces[list].places; ++k) {
            list_of(r, list)[k] = -1;
            for (std::size_t i = 0; i < folder.size(); ++i)
                if (const auto* e = folder[i]->find("equip"); e && text(*e) == kPlaces[list].equip && num((*folder[i])["equip_pos"]) == k + 1)
                    list_of(r, list)[k] = std::int32_t(i);
        }
    r.disks.fill(-1);
    const auto disks = ordered(rows["disks"], nullptr);
    for (std::size_t i = 0; i < disks.size(); ++i)
        r.disks.at(i) = std::int32_t(engine::ItemDevice{4, int(num((*disks[i])["record_no"])), false, int(num((*disks[i])["count"])), 0}.pack());
    for (const auto& card : rows["cards"].items) r.cards.at(std::size_t(num(card))) = 1;
    const auto& story = rows["story"];
    for (const auto& p : story["flags"].items) r.flags.at(std::size_t(num(p.items.at(0)))) = std::uint8_t(num(p.items.at(1)));
    for (const auto& p : story["keys"].items) r.flag_folder.at(std::size_t(num(p.items.at(0)))) = std::uint8_t(num(p.items.at(1)));
    for (const auto& p : story["counters"].items) r.counters.at(std::size_t(num(p.items.at(0)))) = std::int32_t(num(p.items.at(1)));
    return r;
}

// The client's bytes against the vector's (bytes 1-3 only once save::Record holds them).
void same_bytes(const std::array<std::uint8_t, save::kRecordSize>& got, const std::vector<std::uint8_t>& want, const std::string& what) {
    for (std::size_t i = 0; i < save::kRecordSize; ++i) {
        if (!kHoldsBoxes<save::Record> && i >= 1 && i <= 3) continue;
        check(got[i] == want[i], what + ": byte " + std::to_string(i) + " is " + std::to_string(got[i]) + ", the server's " + std::to_string(want[i]));
    }
    if constexpr (!kHoldsBoxes<save::Record>) check(got[1] == 0 && got[2] == 0 && got[3] == 0, what + ": bytes 1-3 are written as 0");
}

// The decoded record against the rows the server reads back from these bytes.
void decodes_to(const save::Record& d, const json::Value& back, const std::string& what) {
    const auto& s = back["slot"];
    const auto current = num(s["current_form"]);
    check(!d.blank && d.used, what + ": used");
    check(engine::menu::partner_row(d.digimon) == current && d.digimon == engine::menu::kPartnerRows[current].model, what + ": the model");
    check(d.name == utf16(text(s["player_name"])), what + ": the name");
    check(d.unique == std::uint32_t(num(s["unique_id"])), what + ": UNIQUE");
    check(d.hp == num(s["hp"]) && d.max_hp == num(s["max_hp_saved"]) && d.mp == num(s["mp"]) && d.max_mp == num(s["max_mp_saved"]),
          what + ": HP and MP");
    check(d.xdata == num(s["xdata"]) && d.bits == num(s["bits"]) && d.bank_bits == num(s["bank_bits"]), what + ": the Data and BITS");
    for (const auto& f : back["forms"].items) {
        const auto form = std::size_t(num(f["form"]));
        const auto name = what + ": form " + std::to_string(form);
        check(d.base_isuse[form] == num(f["reached"]) && d.base_level[form] == num(f["level"]) && d.base_exp[form] == num(f["exp"]), name);
        for (std::size_t k = 0; k < 9; ++k) check(d.base_skill[form][k] == num(f["skills"].items.at(k)), name + " skill");
        for (std::size_t k = 0; k < 11; ++k) check(d.base_upcnt[form][k] == num(f["boosts"].items.at(k)), name + " boost");
        if (std::int64_t(form) == current) check(d.level == num(f["level"]), what + ": LEVEL");
    }
    for (const char* folder : {"folder", "bank"}) {
        const bool in_folder = std::string(folder) == "folder";
        std::vector<const json::Value*> rows;
        for (const auto& item : back["devices"].items)
            if (text(item["folder"]) == folder) rows.push_back(&item);
        const std::int32_t* words = in_folder ? d.devices.data() : d.bank.data();
        const std::size_t places = in_folder ? d.devices.size() : d.bank.size();
        for (std::size_t i = 0; i < places; ++i) {
            const auto name = what + ": " + folder + " place " + std::to_string(i);
            if (i >= rows.size()) {
                check(words[i] == -1, name + " is empty");
                continue;
            }
            const auto& row = *rows[i];
            check(num(row["sort"]) == std::int64_t(i) + 1, name + ": sort");
            const auto device = engine::ItemDevice::unpack(std::uint32_t(words[i]));
            check(device.type == kind_of(text(row["kind"])) && device.record == num(row["record_no"]) && device.rank == num(row["mods"]) &&
                      device.value == num(row["plus"]) && device.flag == (row.find("equip") != nullptr),
                  name + ": the word unpacks to the row");
            check(device.pack() == std::uint32_t(words[i]), name + ": packs back");
        }
    }
    auto copy = d;
    for (int list = 0; list < 5; ++list)
        for (int k = 0; k < kPlaces[list].places; ++k) {
            const auto index = list_of(copy, list)[k];
            std::int32_t want = -1;
            std::int32_t place = 0;
            for (const auto& item : back["devices"].items) {
                if (text(item["folder"]) != "folder") continue;
                if (const auto* e = item.find("equip"); e && text(*e) == kPlaces[list].equip && num(item["equip_pos"]) == k + 1) want = place;
                ++place;
            }
            check(index == want, what + ": " + kPlaces[list].equip + " " + std::to_string(k + 1));
        }
    const auto& disks = back["disks"].items;
    for (std::size_t i = 0; i < d.disks.size(); ++i) {
        const auto name = what + ": disk slot " + std::to_string(i);
        if (i >= disks.size()) {
            check(d.disks[i] == -1, name + " is empty");
            continue;
        }
        const auto disk = engine::ItemDevice::unpack(std::uint32_t(d.disks[i]));
        check(disk.type == 4 && !disk.flag && disk.value == 0 && disk.record == num(disks[i]["record_no"]) && disk.rank == num(disks[i]["count"]) &&
                  num(disks[i]["sort"]) == std::int64_t(i) + 1,
              name);
    }
    std::array<std::uint8_t, 52> cards{};
    for (const auto& card : back["cards"].items) cards.at(std::size_t(num(card))) = 1;
    check(d.cards == cards, what + ": the cards");
    std::array<std::uint8_t, 1024> flags{};
    std::array<std::uint8_t, 12> keys{};
    std::array<std::int32_t, 16> counters{};
    for (const auto& p : back["story"]["flags"].items) flags.at(std::size_t(num(p.items.at(0)))) = std::uint8_t(num(p.items.at(1)));
    for (const auto& p : back["story"]["keys"].items) keys.at(std::size_t(num(p.items.at(0)))) = std::uint8_t(num(p.items.at(1)));
    for (const auto& p : back["story"]["counters"].items) counters.at(std::size_t(num(p.items.at(0)))) = std::int32_t(num(p.items.at(1)));
    check(d.flags == flags && d.flag_folder == keys && d.counters == counters, what + ": the story");
}

void golden_vectors() {
    const auto golden = load("data/online/record_golden.json");
    check(text(golden["format"]) == "dw4-record-golden/1" && text(golden["layout"]) == "gdje-v4.1", "the file's format and layout");
    const auto& vectors = golden["vectors"].items;
    check(vectors.size() >= 6, "at least six vectors");
    for (const auto& v : vectors) {
        const auto name = text(v["name"]);
        const auto want = bytes_of(v["record"]);
        // tables -> the client's record -> bytes.
        same_bytes(save::encode(record_of(v["rows"])), want, name + " (rows -> encode)");
        // bytes -> the client's record: the rows the server reads back, and the same bytes again.
        const auto decoded = save::decode(want);
        decodes_to(decoded, v.find("rows_back") ? v["rows_back"] : v["rows"], name);
        same_bytes(save::encode(decoded), want, name + " (decode -> encode)");
        if constexpr (!kHoldsBoxes<save::Record>) {
            const auto boxes = num(v["rows"]["slot"]["lootboxes_opened"]);
            check((want[1] << 16 | want[2] << 8 | want[3]) == boxes, name + ": bytes 1-3 hold the loot boxes opened");
        }
    }
}

} // namespace

int main() {
    try {
        golden_vectors();
        std::cout << checks << " record golden checks passed" << (kHoldsBoxes<save::Record> ? "" : " (bytes 1-3 not in save::Record yet)") << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Record golden test failure: " << error.what() << '\n';
        return 1;
    }
}
