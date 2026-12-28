#include "web_stat_check.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/igb_view.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/igb_document.hpp"
#include "dw4/resources.hpp"
#include "dw4/save_data.hpp"
#include "dw4/state_scope.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <iostream>
#include <numeric>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace dw4::game {
namespace {

using engine::DatabaseManager;
using engine::Engine;
using engine::GameSystem;
using engine::ItemDevice;
using engine::ObjectView;

constexpr std::uint64_t kSeed = 0x5745425F53544154ull; // "WEB_STAT"

// The level bands' edges (combat.cpp kLevelRows) and the ends.
constexpr std::array<int, 21> kLevelEdges = {1, 5, 6, 10, 11, 20, 21, 30, 31, 50, 51, 70, 71, 110, 111, 150, 151, 230, 231, 998, 999};

constexpr std::array<const char*, 4> kDeviceTables = {"weapon", "armor1", "armor2", "abChip"};

struct SplitMix64 {
    std::uint64_t state;
    std::uint64_t next() {
        std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    int below(int n) { return n <= 0 ? 0 : int(next() % std::uint64_t(n)); }
    int range(int lo, int hi) { return lo + below(hi - lo + 1); }
};

class Generator {
public:
    Generator(const DatabaseManager& db) : db_(db) {
        for (int kind = 0; kind < 4; ++kind) {
            rows_[std::size_t(kind)] = db.rows(kDeviceTables[std::size_t(kind)]);
            first_[std::size_t(kind)] = all_.size();
            for (int record = 0; record < rows_[std::size_t(kind)]; ++record) all_.emplace_back(kind, record);
        }
        for (auto& role : covered_) role.assign(all_.size(), false);
        if (all_.empty()) all_.emplace_back(0, 0);
    }

    // Record i of the check (WEB_PROFILE 4.1): every form as current, the band
    // edges, boosts 0 / typical / huge / negative, every device record in
    // every role, +N 0..2047, Mods 0..15, gaps, indices past the folder, a
    // chip in a weapon socket, kinds 4..15, records past their tables, a
    // chip twice, HP 0 (refill) and above the maximum, skills and levels
    // around the techniques' thresholds.
    save::Record make(int i) {
        save::Record r;
        r.blank = false;
        r.used = true;
        r.unique = 0x57450000u + std::uint32_t(i);
        r.name = u"Stat";
        const int form = i % 16;
        r.digimon = i % 128 == 127 ? std::string("p_nobody") : model(form);
        const int row = i % 128 == 127 ? 0 : form;
        r.level = i % 3 == 0 ? kLevelEdges[std::size_t((i / 3) % int(kLevelEdges.size()))] : rng_.range(1, 999);

        for (std::size_t s = 0; s < 16; ++s) {
            r.base_isuse[s] = rng_.below(4) != 0 ? 1 : 0;
            r.base_level[s] = rng_.below(8) == 0 ? kLevelEdges[std::size_t(rng_.below(int(kLevelEdges.size())))] : rng_.range(0, 999);
            r.base_exp[s] = rng_.range(0, 1'000'000'000);
            for (auto& skill : r.base_skill[s]) skill = rng_.range(0, 3000);
            // Skills on a technique's rank thresholds (one below, on, one above).
            for (int n = 1; n <= 6; ++n) {
                const std::string tech = "TECH" + std::to_string(n);
                const int base = cell("shinka", int(s), tech);
                const int type = std::clamp(cell("pcTech", base, "SKILL"), 0, 8);
                const int threshold = cell("shinka", int(s), tech + "_SKILL" + std::to_string(rng_.range(1, 5)));
                r.base_skill[s][std::size_t(type)] = threshold + rng_.range(-1, 1);
            }
            for (auto& up : r.base_upcnt[s]) {
                const int mode = rng_.below(10);
                up = mode == 0 ? 0 : mode == 1 ? rng_.range(100'000, 1'000'000) : mode == 2 ? -rng_.range(1, 30'000) : rng_.range(0, 300);
            }
        }
        // Levels around a technique's level lock.
        if (i % 5 == 1) {
            const std::string lock = "TECH" + std::to_string(rng_.range(1, 6)) + "_LEVEL";
            r.level = std::clamp(cell("shinka", row, lock) + rng_.range(-1, 1), 1, 999);
            const int s = rng_.below(16);
            r.base_level[std::size_t(s)] = std::clamp(cell("shinka", s, lock) + rng_.range(-1, 1), 0, 999);
        }

        // The folder, compacted: W1, Board, Core, 5 power and 5 main pockets
        // walk through every device record (so each is in each role), then
        // extra devices. The first pass of a role (W1, Board and Core: the
        // first `total` records; a pocket row: its first `total` pockets)
        // keeps every record in place, so each sits in each role at least
        // once; the odd words, -1 and indices past the folder come after it.
        // `cover` checks it on the made records.
        const std::size_t total = all_.size();
        const bool walk = std::size_t(i) < total;
        std::vector<std::uint32_t> list;
        list.push_back(pick(std::size_t(i)));
        list.push_back(pick(std::size_t(i) + total / 3));
        list.push_back(pick(std::size_t(i) + 2 * total / 3));
        for (std::size_t k = 0; k < 5; ++k) list.push_back(pick(std::size_t(i) * 5 + k));
        for (std::size_t k = 0; k < 5; ++k) list.push_back(pick(std::size_t(i) * 5 + k + total / 2));
        for (std::size_t role = 0; role < 3; ++role)
            if (!walk && rng_.below(16) == 0) list[role] = odd();
        const int extra = rng_.range(0, 36 - int(list.size()));
        for (int e = 0; e < extra; ++e) list.push_back(rng_.below(4) == 0 ? odd() : pick(std::size_t(rng_.below(int(total)))));
        // A random order (the roles' indices follow), then -1 gaps among the 36 words.
        std::vector<int> position(list.size());
        std::iota(position.begin(), position.end(), 0);
        for (std::size_t k = position.size(); k > 1; --k) std::swap(position[k - 1], position[std::size_t(rng_.below(int(k)))]);
        std::vector<std::uint32_t> folder(list.size());
        for (std::size_t k = 0; k < list.size(); ++k) folder[std::size_t(position[k])] = list[k];
        std::array<int, 36> slots{};
        std::iota(slots.begin(), slots.end(), 0);
        for (std::size_t k = slots.size(); k > 1; --k) std::swap(slots[k - 1], slots[std::size_t(rng_.below(int(k)))]);
        std::sort(slots.begin(), slots.begin() + std::ptrdiff_t(folder.size()));
        r.devices.fill(-1);
        for (std::size_t k = 0; k < folder.size(); ++k) r.devices[std::size_t(slots[k])] = std::int32_t(folder[k]);

        const int count = int(list.size());
        auto index = [&](int role) {
            if (walk) return position[std::size_t(role)];
            const int mode = rng_.below(24);
            if (mode == 0) return -1;
            if (mode == 1) return count + rng_.range(0, 8); // past the folder
            return position[std::size_t(role)];
        };
        r.power_socket = {index(0), rng_.range(-1, count - 1), rng_.range(-1, count - 1)};
        r.sub_slot = index(1);
        r.main_slot = index(2);
        auto pockets = [&](std::array<std::int32_t, 5>& out, int first) {
            for (int k = 0; k < 5; ++k) {
                const bool first_pass = std::size_t(i) * 5 + std::size_t(k) < total;
                const int mode = first_pass ? 3 : rng_.below(20);
                out[std::size_t(k)] = mode == 0 ? -1 : mode == 1 && k > 0 ? out[std::size_t(k - 1)] : mode == 2 ? count + rng_.range(0, 8)
                                                                                                         : position[std::size_t(first + k)];
            }
        };
        pockets(r.power_pocket, 3);
        pockets(r.main_pocket, 8);

        const int hp = rng_.below(6), mp = rng_.below(6);
        r.hp = hp == 0 ? 0 : hp == 1 ? 999'999 : rng_.range(1, 20'000);
        r.mp = mp == 0 ? 0 : mp == 1 ? 999'999 : rng_.range(1, 20'000);
        r.max_hp = rng_.range(1, 99'999);
        r.max_mp = rng_.range(0, 99'999);
        r.bits = rng_.range(0, 9'999'999);
        r.xdata = rng_.range(0, 99'999);
        for (auto& card : r.cards) card = std::uint8_t(rng_.below(2));
        r.disks.fill(-1);
        r.bank.fill(-1);
        return r;
    }

    std::string model(int s) const { return db_.text("shinka", s, "MODEL_NAME"); }

    // Marks which device record of the four tables sits in each role of a
    // made record (W1, Board, Core, a power pocket, a main pocket), read
    // back from the record as the engine compacts the folder.
    void cover(const save::Record& r) {
        std::vector<std::uint32_t> words;
        for (const auto word : r.devices)
            if (word != -1) words.push_back(std::uint32_t(word));
        auto mark = [&](std::size_t role, int index) {
            if (index < 0 || std::size_t(index) >= words.size()) return;
            const auto d = ItemDevice::unpack(words[std::size_t(index)]);
            if (d.type < 0 || d.type > 3 || d.record < 0 || d.record >= rows_[std::size_t(d.type)]) return;
            covered_[role][first_[std::size_t(d.type)] + std::size_t(d.record)] = true;
        };
        mark(0, r.power_socket[0]);
        mark(1, r.sub_slot);
        mark(2, r.main_slot);
        for (const auto index : r.power_pocket) mark(3, index);
        for (const auto index : r.main_pocket) mark(4, index);
    }
    // Device records x roles that no made record had.
    std::size_t uncovered() const {
        std::size_t missing = 0;
        for (const auto& role : covered_) missing += std::size_t(std::count(role.begin(), role.end(), false));
        return missing;
    }
    std::size_t devices() const { return covered_[0].size(); }

private:
    int cell(std::string_view table, int row, std::string_view column) const { return db_.number(table, row, column).value_or(0); }

    std::uint32_t word(int kind, int record) {
        ItemDevice d;
        d.type = kind;
        d.record = record;
        d.flag = rng_.below(4) == 0;
        d.rank = rng_.below(6) == 0 ? rng_.range(6, 15) : rng_.range(0, 5);
        const int v = rng_.below(8);
        d.value = v == 0 ? 0 : v == 1 ? 2047 : rng_.range(0, 2047);
        return d.pack();
    }
    std::uint32_t pick(std::size_t n) { return word(all_[n % all_.size()].first, all_[n % all_.size()].second); }
    // A kind 4..15 (read as abChip) or a record past its table.
    std::uint32_t odd() {
        if (rng_.below(2) == 0) return word(rng_.range(4, 15), rng_.range(0, 1023));
        const int kind = rng_.range(0, 3);
        return word(kind, std::min(1023, rows_[std::size_t(kind)] + rng_.range(0, 40)));
    }

    const DatabaseManager& db_;
    SplitMix64 rng_{kSeed};
    std::array<int, 4> rows_{};
    std::array<std::size_t, 4> first_{};
    std::vector<std::pair<int, int>> all_;
    std::array<std::vector<bool>, 5> covered_;
};

void json_ints(std::ostream& out, const std::vector<int>& values) {
    out << '[';
    for (std::size_t k = 0; k < values.size(); ++k) out << (k ? "," : "") << values[k];
    out << ']';
}

} // namespace

std::optional<StatCheckFiles> make_stat_check(const std::filesystem::path& data, std::vector<std::string>& problems) {
    try {
        // The database: every beDBManagerInfo of dng101b1's usa pack (the
        // tables of the export's game_data.json), on a fresh engine. The
        // document outlives the engine (the tables point into it).
        const auto resources = MountedResources::open(data);
        const auto document = read_igb_document(resources.read("dng101b1/separate/usa_pack.igb"));
        Engine engine(data);
        engine.set_port_events(false);
        auto* db = engine.get<DatabaseManager>();
        auto* system = engine.get<GameSystem>();
        if (!db || !system || !document.info_list_reference) {
            problems.push_back("stat check: no database manager or no info list");
            return std::nullopt;
        }
        for (const auto& element : document.object_list(*document.info_list_reference)) {
            if (!element) continue;
            const ObjectView info(&document, *element);
            if (info.type() != "beDBManagerInfo") continue;
            DW4_ENGINE_WRITE(engine);
            db->add_info(engine, info);
        }
        if (db->rows("shinka") < 16) {
            problems.push_back("stat check: the shinka table has fewer than 16 rows");
            return std::nullopt;
        }
        {
            DW4_ENGINE_WRITE(engine);
            system->players[0].joined = true;
        }

        Generator generator(*db);
        std::string records;
        records.reserve(std::size_t(kStatCheckRecords) * save::kRecordSize);
        std::ostringstream json;
        json << "{\"format\":1,\"records\":" << kStatCheckRecords << ",\"recordSize\":" << save::kRecordSize
             << ",\"values\":[\"hp\",\"mp\",\"maxHp\",\"maxMp\",\"strength\",\"defense\",\"wisdom\",\"spirit\",\"speed\",\"fire\",\"ice\","
                "\"thunder\",\"dark\",\"nextExp\"],\"expected\":[";
        for (int i = 0; i < kStatCheckRecords; ++i) {
            const auto record = generator.make(i);
            generator.cover(record);
            const auto bytes = save::encode(record);
            records.append(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            // The record as loaded (GAMESTART with a loaded box).
            const auto load = [&](const save::Record& r) {
                DW4_ENGINE_WRITE(engine);
                system->apply_record(engine, 0, r, false);
            };
            load(record);
            const auto& p = system->players[0];
            const auto& st = p.stats;
            json << (i ? ",\n" : "\n") << "{\"v\":";
            json_ints(json, {p.hp, p.mp, p.max_hp, p.max_mp, st.tsuyosa, st.mamori, st.kashikosa, st.seishin, st.subayasa, st.resist[0],
                             st.resist[1], st.resist[2], st.resist[3], st.next_exp});
            json << ",\"t\":";
            json_ints(json, p.wazalist);
            // Every reached form: its own stats (the Digi-Lab's form_stats) and
            // what it knows when the player switches to it (its BASE_LEVEL and
            // BASE_SKILL, no equipment).
            std::vector<std::pair<int, std::array<int, 7>>> stats;
            for (int s = 0; s < 16; ++s)
                if (record.base_isuse[std::size_t(s)]) stats.emplace_back(s, system->form_stats(engine, 0, s));
            json << ",\"f\":[";
            bool first = true;
            for (const auto& [s, own] : stats) {
                auto bare = record;
                bare.digimon = generator.model(s);
                bare.level = record.base_level[std::size_t(s)];
                bare.power_socket.fill(-1);
                bare.power_pocket.fill(-1);
                bare.main_pocket.fill(-1);
                bare.main_slot = -1;
                bare.sub_slot = -1;
                load(bare);
                json << (first ? "" : ",") << '[' << s << ',';
                first = false;
                json_ints(json, std::vector<int>(own.begin(), own.end()));
                json << ',';
                json_ints(json, system->players[0].wazalist);
                json << ']';
            }
            json << "]}";
        }
        json << "\n]}\n";
        // Every device record in every role (WEB_PROFILE 4.1), or no reference.
        if (const auto missing = generator.uncovered(); missing > 0) {
            problems.push_back("stat check: " + std::to_string(missing) + " pairs of a device record and a role (of " +
                               std::to_string(generator.devices() * 5) + ") are in none of the " + std::to_string(kStatCheckRecords) +
                               " records");
            return std::nullopt;
        }
        std::cout << "stat check: each of the " << generator.devices() << " device records in each of the 5 roles\n";
        return StatCheckFiles{std::move(records), json.str()};
    } catch (const std::exception& e) {
        problems.push_back(std::string("stat check: ") + e.what());
        return std::nullopt;
    }
}

} // namespace dw4::game
