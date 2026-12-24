// data/online/staff_golden.txt (docs/DEVELOPMENT.md "The contract with the
// server"): what each data op of the staff tools does to a saved character.
// The server applies the same ops to a character that is not in a game and
// its StaffOpApplierTests hold it to this file; here every case runs in the
// engine again: the base record into the player (GameSystem::apply_record),
// the op through Engine::online_staff and one step, the record out
// (make_record). The case's result and every dumped field it changed must be
// the file's.
//   dw4_staff_golden_tests DATA [FILE]            the check (skipped without the game data)
//   dw4_staff_golden_tests --write DATA [FILE]    the results anew; the bases and the ops are the file's own
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/save_data.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
using dw4::save::Record;

// The dumped fields in the file's order: a name, how many, and access as numbers.
struct Field {
    std::string name;
    std::size_t count;
    std::function<std::int64_t(const Record&, std::size_t)> get;
    std::function<void(Record&, std::size_t, std::int64_t)> set;
};

template <class T> Field one(const char* name, T Record::* member) {
    return {name, 1, [=](const Record& r, std::size_t) { return std::int64_t(r.*member); },
            [=](Record& r, std::size_t, std::int64_t v) { r.*member = T(v); }};
}
template <class T, std::size_t N> Field row(const char* name, std::array<T, N> Record::* member) {
    return {name, N, [=](const Record& r, std::size_t i) { return std::int64_t((r.*member)[i]); },
            [=](Record& r, std::size_t i, std::int64_t v) { (r.*member)[i] = T(v); }};
}
template <std::size_t N, std::size_t M> Field table(const char* name, std::array<std::array<std::int32_t, M>, N> Record::* member) {
    return {name, N * M, [=](const Record& r, std::size_t i) { return std::int64_t((r.*member)[i / M][i % M]); },
            [=](Record& r, std::size_t i, std::int64_t v) { (r.*member)[i / M][i % M] = std::int32_t(v); }};
}

// (species: the row of "shinka" whose MODEL_NAME the record names.)
std::vector<Field> fields_of(const DatabaseManager& db) {
    Field species{"species", 1, [&db](const Record& r, std::size_t) { return std::int64_t(db.find_row("shinka", "MODEL_NAME", r.digimon)); },
                  [&db](Record& r, std::size_t, std::int64_t v) { r.digimon = db.text("shinka", int(v), "MODEL_NAME"); }};
    return {species, one("level", &Record::level), one("hp", &Record::hp), one("maxhp", &Record::max_hp), one("mp", &Record::mp),
            one("maxmp", &Record::max_mp), one("xdata", &Record::xdata), one("bits", &Record::bits), one("bankbits", &Record::bank_bits),
            row("dev", &Record::devices), row("disk", &Record::disks), row("card", &Record::cards), row("bank", &Record::bank),
            row("psock", &Record::power_socket), row("ppock", &Record::power_pocket), one("mslot", &Record::main_slot),
            row("mpock", &Record::main_pocket), one("sslot", &Record::sub_slot), row("ffold", &Record::flag_folder),
            row("isuse", &Record::base_isuse), row("blevel", &Record::base_level), row("bexp", &Record::base_exp),
            table("bskill", &Record::base_skill), table("bup", &Record::base_upcnt)};
}

std::string read_text(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot read " + path.string());
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// Two members in stag0101, both free to act: every op applies in the step after it came.
void enter(Engine& engine) {
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_staff_golden_tests_cards");
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0011;
    for (int s = 0; s < 4; ++s) sys->players[std::size_t(s)].joined = (rules.present & (1u << s)) != 0;
    engine.set_online(rules);
    engine.set_split_identity(0);
    engine.request_stage("stag0101");
}

std::vector<StaffDone> step(Engine& engine) {
    std::array<PadSample, 4> pads{};
    pads[0].connected = pads[1].connected = true;
    engine.step(pads);
    if (!engine.held()) engine.traverse_scene();
    std::vector<StaffDone> out;
    for (const auto& [slot, done] : engine.take_staff_results()) out.push_back(done);
    return out;
}

std::string replayed(const std::string& text, const std::filesystem::path& data, std::size_t& cases) {
    Engine engine(data);
    enter(engine);
    while (engine.frame() < 1000 || engine.stage_name() != "stag0101" || !engine.staff_safe(0, true) || !engine.staff_safe(1, true)) {
        if (engine.frame() > 5000) throw std::runtime_error("the two members never became free to act in stag0101");
        (void)step(engine);
    }
    const auto& db = *engine.get<DatabaseManager>();
    auto* sys = engine.get<GameSystem>();
    const auto fields = fields_of(db);
    std::map<std::string, Record> bases;
    Record* base = nullptr;
    std::ostringstream out;
    std::istringstream lines(text);
    std::uint32_t id = 0;
    for (std::string line; std::getline(lines, line);) {
        std::istringstream words(line);
        std::string kind, name;
        words >> kind;
        if (kind == "tables") {
            out << kind;
            for (const char* t : {"weapon", "armor1", "armor2", "abChip", "impItem", "conItem"}) out << ' ' << db.rows(t);
        } else if (kind == "weapon") {
            int record = -1;
            words >> record;
            out << kind << ' ' << record;
            for (const char* column : {"SOUBI", "SKILL", "SKILLPOINT"}) out << ' ' << std::int64_t(db.number("weapon", record, column).value_or(0));
        } else if (kind == "case") {
            int slot = 0;
            StaffOp op;
            int number = 0, code = 0;
            std::string of;
            words >> number >> of >> slot >> code >> op.a >> op.b >> op.c >> op.d;
            if (!words || !bases.contains(of) || slot < 0 || slot > 1) throw std::runtime_error("not a case: " + line);
            op.id = ++id;
            op.slot = std::uint8_t(slot);
            op.op = std::uint8_t(code);
            sys->apply_record(engine, slot, bases.at(of), slot == 0);
            const Record before = sys->make_record(engine, slot);
            engine.online_staff(op);
            const auto done = step(engine);
            const Record after = sys->make_record(engine, slot);
            if (done.size() != 1 || done[0].id != op.id) throw std::runtime_error("no single result in the step after: " + line);
            out << kind << ' ' << number << ' ' << of << ' ' << slot << ' ' << code << ' ' << op.a << ' ' << op.b << ' ' << op.c << ' ' << op.d << ' '
                << int(done[0].result) << ' ' << int(done[0].where) << ' ' << done[0].value;
            for (const auto& f : fields)
                for (std::size_t i = 0; i < f.count; ++i) {
                    if (f.get(before, i) != f.get(bases.at(of), i))
                        throw std::runtime_error("base " + of + ": the engine keeps " + f.name + ' ' + std::to_string(i) + " as " +
                                                 std::to_string(f.get(before, i)) + ", not " + std::to_string(f.get(bases.at(of), i)));
                    if (f.get(after, i) != f.get(before, i)) out << ' ' << f.name << ':' << i << '=' << f.get(after, i);
                }
            ++cases;
        } else {
            if (kind == "base") {
                words >> name;
                base = &bases[name];
                *base = Record{};
                base->blank = false;
                base->used = true;
            } else if (kind == "f") {
                words >> name;
                const Field* field = nullptr;
                for (const auto& f : fields)
                    if (f.name == name) field = &f;
                if (!field || !base) throw std::runtime_error("unknown field: " + name);
                for (std::size_t i = 0; i < field->count; ++i) {
                    std::int64_t value = 0;
                    if (!(words >> value)) throw std::runtime_error("too few values: " + name);
                    field->set(*base, i, value);
                }
            } else if (!line.empty() && line[0] != '#') {
                throw std::runtime_error("unknown line: " + line);
            }
            out << line << '\n';
            continue;
        }
        out << '\n';
    }
    engine.set_online(OnlineRules{});
    return out.str();
}
} // namespace

int main(int argc, char** argv) {
    try {
        std::vector<std::string> args(argv + 1, argv + argc);
        const bool write = !args.empty() && args[0] == "--write";
        if (write) args.erase(args.begin());
        const std::filesystem::path data = args.empty() ? "" : args[0];
        const std::filesystem::path file = args.size() > 1 ? std::filesystem::path(args[1]) : std::filesystem::path(DW4_SOURCE_DIR) / "data/online/staff_golden.txt";
        if (data.empty() || !std::filesystem::exists(data)) {
            std::cout << "staff_golden: skipped (no game data: DW4_TEST_DATA)\n";
            return write ? 2 : 0;
        }
        const auto old = read_text(file);
        std::size_t cases = 0;
        const auto now = replayed(old, data, cases);
        if (write) {
            std::ofstream out(file, std::ios::binary);
            out << now;
            if (!out.flush()) throw std::runtime_error("cannot write " + file.string());
            std::cout << "wrote " << file.string() << ": " << cases << " cases" << (now == old ? ", nothing changed" : "") << '\n';
            return 0;
        }
        std::istringstream a(old), b(now);
        std::size_t line = 0, different = 0;
        for (std::string was, is; std::getline(a, was) && std::getline(b, is);) {
            ++line;
            if (was != is && ++different <= 10) std::cerr << "line " << line << "\n  file:   " << was << "\n  engine: " << is << '\n';
        }
        if (now != old)
            throw std::runtime_error(std::to_string(different) + " lines differ from the engine (after a change on purpose: dw4_staff_golden_tests --write DATA)");
        std::cout << cases << " staff op cases equal the engine's\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "staff_golden_tests FAILED: " << e.what() << '\n';
        return 1;
    }
}
