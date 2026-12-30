// The weapon of the open list's row, for the host's 3D preview
// (SubWindowManager::weapon_row): with the game data (argument 1 or
// DW4_TEST_DATA), the engine headless, scripted pads.
//
// The test plays the host. After every step it asks once and keeps a panel by
// the contract alone: no answer closes it, "not settled" repeats the last
// picture (and never opens a closed panel), a settled answer takes over. Then
// it compares that panel with what the player reads: the text of the line
// under the cursor (text layer and cursor of the engine, never the windows'
// own fields). `went` checks the way of the answers since a mark, one letter
// per change: n none, u not settled, s settled.
//
// The ten points of the plan and where they stand; beside each one a comment
// names the mistakes it catches:
//  1 every window            main (the list of covered windows), all parts
//  2 the Device Folder       folder, give
//  3 B on page 2             folder, bank, sell, buy, fusion, sockets
//  4 the sockets             sockets, quick, lab
//  5 the bank and the shops  bank, sell, buy
//  6 the Appraiser           appraise
//  7 fusion and loot box     fusion, loot
//  8 no answer               sockets, folder, other_shops
//  9 whose window            couch; two members and the defeat: online_tests.cpp
// 10 reading changes nothing both, states
// The helper's own rules (make_weapon_row) stand in rules.
//
// Argument 2 picks one part: rules (no data needed), folder, shops, couch,
// states. Argument 3: how often each step asks (default 1,000, point 10).
#include "../src/engine/subwnd_windows.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/loot_box.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/weapon_fusion.hpp"
#include "dw4/save_data.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
namespace b = dw4::pad_button;
using Row = SubWindowManager::WeaponRow;
using Place = Row::Place;
// A list as the player sees it: every line's device, none for a gap.
using Source = std::vector<std::optional<ItemDevice>>;

constexpr int kUnknown = 276; // the unidentified weapon
constexpr const char* kNames = "STWINFONT14";   // the lists' names
constexpr const char* kSockets = "STWINFONT11"; // the sockets' names

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void set_env(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str()); // (an empty value removes it)
#else
    if (value.empty()) unsetenv(name);
    else setenv(name, value.c_str(), 1);
#endif
}

std::filesystem::path scratch() {
    auto dir = std::filesystem::temp_directory_path() / "dw4_weapon_row_tests";
    std::filesystem::create_directories(dir / "cards" / "Card A");
    std::filesystem::create_directories(dir / "cards" / "Card B");
    return dir;
}

bool is_weapon(const std::optional<ItemDevice>& d) { return d && d->type == 0 && d->record != kUnknown; }
// One device as a number, the equipped mark left out (Equip sets it on the same weapon); 0: none.
std::uint64_t key(const std::optional<ItemDevice>& d) { return d ? (std::uint64_t(1) << 40) | (d->pack() & ~0x400u) : 0; }
bool same(const std::optional<Row>& a, const std::optional<Row>& c) {
    if (a.has_value() != c.has_value()) return false;
    if (!a) return true;
    return a->place == c->place && a->player == c->player && a->settled == c->settled && a->weapon.has_value() == c->weapon.has_value() &&
           (!a->weapon || a->weapon->pack() == c->weapon->pack()) && a->around == c->around;
}
const char* name_of(Place place) {
    switch (place) {
    case Place::prices: return "prices";
    case Place::list: return "list";
    case Place::menu: return "menu";
    case Place::sockets: return "sockets";
    }
    return "?";
}
std::string line_name(int line) {
    char out[16];
    std::snprintf(out, sizeof out, "font%03d", line);
    return out;
}
std::string readable(const std::u16string& text) {
    std::string out;
    for (const char16_t c : text) {
        if (c >= 0x20 && c < 0x7F) {
            out += char(c);
        } else {
            char hex[12];
            std::snprintf(hex, sizeof hex, "<%04X>", unsigned(c));
            out += hex;
        }
    }
    return "\"" + out + "\"";
}
// A list line without its equipped mark (or the mark's blank), the fusion's "  x5" and a "  +7".
std::u16string plain(std::u16string text) {
    if (!text.empty() && (text[0] == 0x2286 || text[0] == 0x8D6B)) text.erase(0, 1);
    for (const std::u16string_view tail : {std::u16string_view(u"  x"), std::u16string_view(u"  +")}) {
        const auto at = text.rfind(tail);
        if (at == std::u16string::npos || at + tail.size() >= text.size()) continue;
        if (std::all_of(text.begin() + std::ptrdiff_t(at + tail.size()), text.end(), [](char16_t c) { return c >= u'0' && c <= u'9'; }))
            text.resize(at);
    }
    while (!text.empty() && (text.back() == u' ' || text.back() == 0x3000)) text.pop_back();
    return text;
}

// The text layer as the player reads it: a line's English source while every
// switch above it is on, "" while the line is off.
class Lines {
public:
    explicit Lines(Engine& engine) : engine_(engine) {}
    std::u16string shown(const std::string& layer, const std::string& name) {
        const auto* text = engine_.get<TextCtlManager>();
        const Node* line = text ? text->line_node(layer, name) : nullptr;
        if (!line) return {};
        auto& way = ways_[layer + "/" + name];
        if (way.line != line) way = find(line, layer + "/" + name);
        for (const auto& [node, index] : way.steps)
            if (!node->child_enabled(index)) return {};
        if (!way.geometry) return {};
        const auto view = text->line_of(way.geometry->runtime_geometry.get());
        return view && view->text ? *view->text : std::u16string();
    }

private:
    struct Way {
        const Node* line{};
        const Node* geometry{};
        std::vector<std::pair<const Node*, std::size_t>> steps;
    };
    static const Node* geometry_of(const Node* node, int depth = 0) {
        if (!node || depth > 8) return nullptr;
        if (node->kind == NodeKind::geometry) return node;
        for (const auto* child : node->children)
            if (const auto* found = geometry_of(child, depth + 1)) return found;
        return nullptr;
    }
    static bool reach(const Node* from, const Node* line, std::unordered_set<const Node*>& seen, Way& way) {
        if (from == line) return true;
        if (!seen.insert(from).second) return false;
        for (std::size_t i = 0; i < from->children.size(); ++i) {
            if (!from->children[i]) continue;
            way.steps.emplace_back(from, i);
            if (reach(from->children[i], line, seen, way)) return true;
            way.steps.pop_back();
        }
        return false;
    }
    Way find(const Node* line, const std::string& what) {
        Way way;
        way.line = line;
        way.geometry = geometry_of(line);
        std::unordered_set<const Node*> seen;
        const Node* root = engine_.find_named_node(engine_.global_root(), "FONT");
        check(root && reach(root, line, seen, way), "the text line " + what + " hangs below FONT");
        return way;
    }
    Engine& engine_;
    std::map<std::string, Way> ways_;
};

// What the host shows, by the contract alone.
struct Panel {
    bool open{};
    Place place{};
    int player{};
    std::optional<ItemDevice> weapon;
};

struct Totals {
    std::set<std::string> covered; // the windows whose weapon the panel showed
    long steps{}, settled{}, held{}, moves{};
};
Totals totals;

struct Rig {
    std::unique_ptr<Engine> engine;
    std::unique_ptr<Lines> lines;
    int calls = 1;  // weapon_row questions per step; 0: none (point 10)
    int pad = 0;    // the pad that presses
    int players = 1;
    bool watching{}; // off while the stage loads
    std::string window;              // the window under test, for the messages
    std::string pages = "STWINFONT23"; // the layer of its page number
    std::vector<std::uint64_t> prints; // every step's net fingerprint and cursors, every press's lines
    std::vector<std::pair<std::size_t, std::string>> stations; // prints' size at a new station

    std::optional<Row> row;
    Panel panel;
    std::string trail;               // since mark(): n / u / s, one per change
    std::vector<std::uint64_t> named; // since mark(): the settled answers' weapons, one per change
    int socket{}, socket_was{};      // the socket the script's own presses chose
    std::string kept_layer;          // the line the last settled answer matched
    int kept_line{};
    std::optional<int> cursor_was;
    bool settled_was{};
    int now_only{}, before_only{};   // moved cursors: which step's line the answer named

    GameSystem& sys() { return *engine->get<GameSystem>(); }
    GameSystem::PlayerSlot& p(int slot = 0) { return sys().players[std::size_t(slot)]; }
    DatabaseManager& db() { return *engine->get<DatabaseManager>(); }
    SubWindowManager& windows() { return *engine->get<SubWindowManager>(); }
    bool open() { return windows().window_open(); }

    // --- the weapons' names ------------------------------------------------
    std::vector<std::u16string> weapon_names;
    std::set<std::u16string> identified;
    void read_names() {
        weapon_names.clear();
        identified.clear();
        for (int r = 0; r < db().rows("weapon"); ++r) {
            weapon_names.push_back(plain(decode_game_text(db().text("weapon", r, "NAME"))));
            if (r != kUnknown && !weapon_names.back().empty()) identified.insert(weapon_names.back());
        }
        check(weapon_names.size() > std::size_t(kUnknown), "the weapon table");
    }
    std::string told(const std::optional<ItemDevice>& d) const {
        if (!d) return "no weapon";
        std::string out = "device " + std::to_string(d->type) + ":" + std::to_string(d->record) + " +" + std::to_string(d->value);
        if (d->type == 0 && d->record >= 0 && std::size_t(d->record) < weapon_names.size()) out += " " + readable(weapon_names[std::size_t(d->record)]);
        return out;
    }
    std::string where() const { return window + " (step " + std::to_string(engine->frame()) + "): "; }

    // --- a step ------------------------------------------------------------
    std::optional<int> cursor(int player) {
        for (const auto& s : engine->get<SelectCtrlManager>()->open_selects())
            if (s.name == "i_stcursor01" && s.index == player) return s.cursor;
        return std::nullopt;
    }
    void step(std::uint32_t buttons = 0) {
        std::array<PadSample, 4> pads{};
        for (int i = 0; i < players; ++i) pads[std::size_t(i)].connected = true;
        pads[std::size_t(pad)].buttons = buttons;
        engine->step(pads);
        if (!engine->held()) engine->traverse_scene();
        if (!watching) return;
        if (calls > 0) {
            ask();
            watch();
        }
        // (Taken after the questions: what they changed shows at once.)
        std::uint64_t h = engine->net_fingerprint();
        for (const auto& s : engine->get<SelectCtrlManager>()->open_selects()) {
            for (const char c : s.name) mix(h, std::uint8_t(c));
            mix(h, std::uint32_t(s.index));
            mix(h, std::uint32_t(s.cursor));
            mix(h, s.taking_input ? 1u : 0u);
        }
        prints.push_back(h);
    }
    static void mix(std::uint64_t& h, std::uint64_t value) {
        h ^= value;
        h *= 0x100000001b3ull;
    }
    // A press of 3 frames, then `wait` idle frames.
    void press(std::uint32_t button, int wait = 40) {
        for (int i = 0; i < 3; ++i) step(button);
        for (int i = 0; i < wait; ++i) step();
        std::uint64_t h = 0xcbf29ce484222325ull;
        for (int i = 0; i < 12; ++i)
            for (const char16_t c : lines->shown(kNames, line_name(i))) mix(h, c);
        for (int i = 0; i < 3; ++i)
            for (const char16_t c : lines->shown(kSockets, line_name(i))) mix(h, c);
        prints.push_back(h);
    }
    void presses(std::uint32_t button, int n, int wait = 20) {
        for (int i = 0; i < n; ++i) press(button, wait);
    }
    void to_socket(int to) {
        while (socket != to) {
            const bool down = to > socket;
            socket_was = socket; // (while the cursor moves either is right)
            socket += down ? 1 : -1;
            press(down ? b::down : b::up, 20);
            socket_was = socket;
        }
    }
    void close_all() {
        for (int i = 0; i < 12 && open(); ++i) press(b::b, 60);
        check(!open(), where() + "the windows close");
        // Mistake caught: an answer of a window that is gone (a panel that hangs over the game).
        expect_none("closed");
    }
    void station(const std::string& name, const std::string& page_layer = "STWINFONT23") {
        window = name;
        pages = page_layer;
        socket = socket_was = 0;
        stations.emplace_back(prints.size(), name);
        mark();
    }

    // --- the host ----------------------------------------------------------
    void ask() {
        const auto& windows_ = std::as_const(windows());
        row = windows_.weapon_row(*engine, 0);
        std::optional<Row> again = row;
        for (int i = 1; i < calls; ++i) {
            again = windows_.weapon_row(*engine, i % 4);
            // (The first round of the slots and the last question.)
            if (i < 4 || i + 1 == calls)
                check(same(row, again), where() + "question " + std::to_string(i + 1) + " of one step has another answer (view slot " +
                                            std::to_string(i % 4) + ")");
        }
    }
    void watch() {
        ++totals.steps;
        const char now = state(row);
        if (trail.empty() || trail.back() != now) trail += now;
        if (row) contract(*row);
        if (!row) {
            panel = {};
        } else if (!row->settled) {
            if (panel.open && panel.player != row->player) panel = {};
            if (panel.open) {
                panel.place = row->place;
                ++totals.held;
            }
        } else {
            panel = {true, row->place, row->player, row->weapon};
            ++totals.settled;
            const auto k = key(row->weapon);
            if (named.empty() || named.back() != k) named.push_back(k);
        }
        compare();
        cursor_was = cursor(row ? row->player : pad);
        settled_was = row && row->settled;
    }
    // Every answer: the contract of managers.hpp. Mistakes caught: a weapon in
    // a "not settled" answer (the host would take it over), the unidentified
    // weapon named or loaded ahead (276 would tell what the Appraiser sells),
    // a list of neighbours that overflows the preview's packages.
    void contract(const Row& r) {
        check(r.player >= 0 && r.player < 4, where() + "a player");
        if (!r.settled) check(!r.weapon && r.around.empty(), where() + "not settled names no weapon and no neighbours");
        if (r.weapon) check(r.weapon->type == 0 && r.weapon->record != kUnknown, where() + "the weapon is an identified weapon, not " + told(r.weapon));
        check(r.around.size() <= 36, where() + "at most 36 neighbours");
        std::set<int> seen;
        for (const int record : r.around) {
            check(record >= 0 && record != kUnknown, where() + "a neighbour is an identified weapon");
            check(!r.weapon || r.weapon->record != record, where() + "the row's own record is no neighbour");
            check(seen.insert(record).second, where() + "a neighbour stands once");
        }
    }
    bool weapon_text(const std::u16string& text) const { return identified.contains(text); }
    std::u16string weapon_name(const std::optional<ItemDevice>& d) const {
        return d && d->record >= 0 && std::size_t(d->record) < weapon_names.size() ? weapon_names[std::size_t(d->record)] : std::u16string();
    }
    // The panel against the text of its row, every step.
    void compare() {
        if (!panel.open) {
            kept_layer.clear();
            return;
        }
        if (!row->settled) {
            // The kept picture beside its line: the line may be empty, hidden
            // or the same device, never another weapon.
            if (kept_layer.empty()) return;
            const auto text = plain(lines->shown(kept_layer, line_name(kept_line)));
            check(!weapon_text(text) || (panel.weapon && text == weapon_name(panel.weapon)),
                  where() + "not settled: the panel keeps " + told(panel.weapon) + ", its line " + kept_layer + "/" + line_name(kept_line) +
                      " already shows " + readable(text));
            return;
        }
        std::string layer = kNames;
        std::vector<int> at;
        bool moved = false;
        const auto now = cursor(row->player);
        if (lines->shown(kNames, "font000").empty()) {
            layer = kSockets;
            at = {socket};
            if (socket_was != socket) at.push_back(socket_was);
        } else if (lines->shown(kNames, "font007") == u"Fee") {
            at = {6}; // the fusion's question: the result's own line
        } else if (lines->shown("STWINFONT13", "font000").starts_with(u"Box No.")) {
            at = {0}; // the loot box's result
        } else {
            if (now) at.push_back(*now);
            if (cursor_was && settled_was && cursor_was != now) {
                at.push_back(*cursor_was);
                moved = now.has_value();
            }
            if (at.empty() && kept_layer == kNames) at.push_back(kept_line);
        }
        check(!at.empty(), where() + "a settled answer has a line under a cursor");
        std::vector<bool> fits;
        std::string texts;
        for (const int line : at) {
            const auto text = plain(lines->shown(layer, line_name(line)));
            fits.push_back(row->weapon ? text == weapon_name(row->weapon) : !weapon_text(text));
            texts += " " + line_name(line) + " " + readable(text);
        }
        const auto good = std::find(fits.begin(), fits.end(), true);
        check(good != fits.end(), where() + "the panel shows " + told(row->weapon) + ", the row's text on " + layer + " is" + texts);
        if (moved && row->weapon) {
            // (The cursor's manager runs before or after the windows' by the
            // stage's own order, so an answer may follow a moved cursor one
            // step later. It is one or the other for a whole stage.)
            ++totals.moves;
            if (fits[0] && !fits[1]) ++now_only;
            if (!fits[0] && fits[1]) ++before_only;
            check(!now_only || !before_only, where() + "the answer follows the cursor now at once, now a step late");
        }
        kept_layer = layer;
        kept_line = at[std::size_t(good - fits.begin())];
    }

    // --- expectations at rest (nothing without questions) --------------------
    // (From the answer that stands there: the first step after it may already
    // be a "not settled" one.)
    void mark() {
        trail.clear();
        named.clear();
        if (!watching || !calls) return;
        trail = state(row);
        if (row && row->settled) named.push_back(key(row->weapon));
    }
    static char state(const std::optional<Row>& r) { return !r ? 'n' : r->settled ? 's' : 'u'; }
    void went(std::initializer_list<std::string_view> ways, const std::string& what) {
        if (!calls) return;
        std::string wanted;
        for (const auto way : ways) wanted += (wanted.empty() ? "" : " or ") + std::string(way);
        check(std::find(ways.begin(), ways.end(), trail) != ways.end(), where() + what + ": the answers went " + trail + ", not " + wanted);
    }
    void named_only(const std::vector<std::optional<ItemDevice>>& devices, const std::string& what) {
        if (!calls) return;
        std::vector<std::uint64_t> wanted;
        for (const auto& d : devices) wanted.push_back(key(is_weapon(d) ? d : std::nullopt));
        wanted.erase(std::unique(wanted.begin(), wanted.end()), wanted.end());
        check(named == wanted, where() + what + ": " + std::to_string(named.size()) + " weapons named on the way, " +
                                   std::to_string(wanted.size()) + " expected, or others");
    }
    void no_gap(const std::string& what) {
        if (calls) check(trail.find('n') == std::string::npos, where() + what + ": the panel never closes in between (" + trail + ")");
    }
    void expect_none(const std::string& what) {
        if (calls) check(!row && !panel.open, where() + what + ": no answer");
    }
    void expect(Place place, const Source& source, int at, const std::string& what) {
        if (!calls) return;
        const auto here = where() + what + ": ";
        check(row.has_value() && row->settled, here + (row ? "the answer is settled" : "there is an answer"));
        check(row->place == place, here + "the place is " + name_of(place) + ", not " + name_of(row->place));
        check(row->player == pad, here + "the player whose window it is");
        const auto d = at >= 0 && at < int(source.size()) ? source[std::size_t(at)] : std::nullopt;
        check(row->weapon.has_value() == is_weapon(d), here + "expected " + told(d) + ", the answer is " + told(row->weapon));
        if (row->weapon) {
            check(row->weapon->pack() == d->pack(), here + "expected " + told(d) + ", the answer is " + told(row->weapon));
            totals.covered.insert(window);
        }
        around(source, at, here);
    }
    // The neighbours: every other weapon record once, the nearest first.
    void around(const Source& source, int at, const std::string& here) {
        std::map<int, int> away;
        for (int i = 0; i < int(source.size()); ++i) {
            const auto& d = source[std::size_t(i)];
            if (!is_weapon(d) || (row->weapon && d->record == row->weapon->record)) continue;
            const auto [it, fresh] = away.emplace(d->record, std::abs(i - at));
            if (!fresh) it->second = std::min(it->second, std::abs(i - at));
        }
        check(row->around.size() == std::min<std::size_t>(36, away.size()),
              here + std::to_string(row->around.size()) + " neighbours, " + std::to_string(away.size()) + " stand in the list");
        int last = 0;
        for (const int record : row->around) {
            const auto found = away.find(record);
            check(found != away.end(), here + "neighbour " + std::to_string(record) + " stands in the list");
            check(found->second >= last, here + "the nearest neighbour first");
            last = found->second;
        }
    }
    // The line of a list: the cursor and the page number stand where the
    // script believes, then the row.
    void expect_line(Place place, const Source& source, int page, int line, const std::string& what) {
        const auto here = where() + what + ": ";
        const auto now = cursor(pad);
        check(now && *now == line, here + "the script's cursor stands on line " + std::to_string(line) + ", the game's on " +
                                       (now ? std::to_string(*now) : std::string("none")));
        const auto number = lines->shown(pages, "font000");
        check(number == std::u16string(1, char16_t(u'1' + page)), here + "page " + std::to_string(page + 1) + ", the game shows " + readable(number));
        expect(place, source, 12 * page + line, what);
    }
    // Under a menu, a question or a note: not settled, the last weapon stays.
    void expect_held(Place place, const std::optional<ItemDevice>& d, const std::string& what) {
        if (!calls) return;
        const auto here = where() + what + ": ";
        check(row && !row->settled, here + "not settled");
        check(panel.open && panel.place == place, here + "the panel stays, at " + name_of(place));
        check(key(panel.weapon) == key(is_weapon(d) ? d : std::nullopt), here + "the panel keeps " + told(d) + ", not " + told(panel.weapon));
        if (panel.weapon) totals.covered.insert(window);
    }
    // Everything a save holds, and the tick state where the engine has one
    // (online outside the hub with every window closed, Engine::state_safe).
    void seal(bool tick_state) {
        std::uint64_t h = 0xcbf29ce484222325ull;
        for (int s = 0; s < players; ++s)
            for (const auto byte : dw4::save::encode(sys().make_record(*engine, s))) mix(h, byte);
        prints.push_back(h);
        if (!tick_state) return;
        for (int i = 0; i < 600 && !engine->state_safe(); ++i) step();
        check(engine->state_safe(), where() + "a state-safe tick after the windows (" + engine->state_unsafe_reason() + ")");
        prints.push_back(engine->tick_state_hash());
    }
};

void start(Rig& rig, const std::filesystem::path& data, const std::string& stage, int players = 1, bool online = false) {
    rig.players = players;
    rig.engine = std::make_unique<Engine>(data);
    auto& engine = *rig.engine;
    rig.lines = std::make_unique<Lines>(engine);
    engine.set_card_root(scratch() / "cards");
    CardSetting none;
    none.mode = CardSetting::Mode::none;
    engine.set_card_setting(0, none);
    engine.set_card_setting(1, none);
    engine.cheats() = Cheats{};
    engine.cheats().fast_loading = true;
    engine.cheats().god = true;
    engine.set_port_events(false);
    auto& sys = rig.sys();
    sys.direct_start = true;
    static const char* const forms[2] = {"p_agumon", "p_dorumon"};
    for (std::size_t slot = 0; slot < sys.players.size(); ++slot) {
        sys.players[slot].joined = int(slot) < players;
        if (slot < 2) sys.players[slot].digimon = forms[slot];
    }
    sys.ninzu = players;
    if (online) {
        OnlineRules rules;
        rules.enabled = true;
        rules.present = 1;
        engine.set_online(rules);
        engine.set_split_identity(0);
    }
    engine.request_stage(stage);
    auto* models = engine.get<ModelCtrlManager>();
    int frames = 0;
    for (; frames < 6000; ++frames) {
        rig.step();
        bool up = !engine.loading() && engine.stage_active();
        for (int s = 0; s < players; ++s) {
            const auto* self = models->player(s);
            up = up && self && self->generated;
        }
        if (up) break;
    }
    check(frames < 6000, stage + ": the players are up");
    for (int i = 0; i < 240; ++i) rig.step(); // (the stage's start demo)
    rig.read_names();
    rig.watching = true;
    rig.station(stage);
}

// ---------------------------------------------------------------------------
// The devices of the lists.
// ---------------------------------------------------------------------------
int cell(Rig& rig, const char* table, int record, const char* column) { return rig.db().number(table, record, column).value_or(0); }
ItemDevice weapon(int record, int value = 0, int rank = 0) { return ItemDevice{0, record, false, rank, value}; }
Source source_of(const std::vector<ItemDevice>& devices) { return {devices.begin(), devices.end()}; }

// t: Agumon's start weapon (every form at skill 1). w: weapons for every form,
// sold for a bit or more, transferable, no line's last grade (so they fuse),
// each with a name of its own. u: another form's weapon.
struct Picks {
    int t{}, u = -1, skill{}, board = -1, core = -1, red = -1, blue = -1;
    std::vector<int> w;
};
Picks pick(Rig& rig) {
    auto& db = rig.db();
    Picks out;
    const int species = rig.p().stats.species;
    out.t = cell(rig, "shinka", species, "INI_WEAPON1");
    std::set<std::u16string> names{rig.weapon_names[std::size_t(out.t)]};
    for (int r = 0; r < 250; ++r) out.skill = std::max(out.skill, cell(rig, "weapon", r, "SKILLPOINT"));
    for (int k = 0; k < 250 && out.w.size() < 24; ++k) {
        const int r = (3 + 7 * k) % 250;
        if (r % 25 == 24 || db.text("weapon", r, "MODEL").empty() || cell(rig, "weapon", r, "KAITORI") < 1 || cell(rig, "weapon", r, "HANBAI") < 1 ||
            cell(rig, "weapon", r, "ISJYOUDO") == 0 || (cell(rig, "weapon", r, "SOUBI") & 0xFFFF) != 0xFFFF)
            continue;
        const auto& name = rig.weapon_names[std::size_t(r)];
        if (!name.empty() && names.insert(name).second) out.w.push_back(r);
    }
    for (int r = 250; r < 266 && out.u < 0; ++r)
        if (!(cell(rig, "weapon", r, "SOUBI") & (1 << species)) && names.insert(rig.weapon_names[std::size_t(r)]).second) out.u = r;
    const auto named = [&](const char* table, int r) {
        const auto name = plain(decode_game_text(db.text(table, r, "NAME")));
        return !name.empty() && !rig.weapon_text(name); // (else the text could not tell it from a weapon)
    };
    for (int r = 0; r < db.rows("armor1") && out.board < 0; ++r)
        if (r != 31 && named("armor1", r) && cell(rig, "armor1", r, "LVPOINT") <= rig.p().stats.level) out.board = r;
    for (int r = 0; r < db.rows("armor2") && out.core < 0; ++r)
        if (r != 44 && named("armor2", r) && cell(rig, "armor2", r, "LVPOINT") <= rig.p().stats.level) out.core = r;
    for (int r = 0; r < db.rows("abChip"); ++r) {
        if (r == 185 || !named("abChip", r)) continue;
        if (out.red < 0 && cell(rig, "abChip", r, "WU") != 0) out.red = r;
        if (out.blue < 0 && cell(rig, "abChip", r, "BLUEAB") != 0) out.blue = r;
    }
    check(out.w.size() >= 24 && out.u >= 0 && out.board >= 0 && out.core >= 0 && out.red >= 0 && out.blue >= 0,
          "test records (" + std::to_string(out.w.size()) + " weapons, U " + std::to_string(out.u) + ", board " + std::to_string(out.board) +
              ", core " + std::to_string(out.core) + ", chips " + std::to_string(out.red) + " " + std::to_string(out.blue) + ")");
    return out;
}

// The folder of 36: weapons, both armor kinds, chips, the unidentified weapon
// and two equal weapons side by side (lines 1 and 2, 14 and 15: the same name,
// another +N). Weapons stand on lines 11 and 23, the last of a page: the
// device an index of 12 * page - 1 would name.
std::vector<ItemDevice> mixed(const Picks& k) {
    const ItemDevice board{1, k.board}, core{2, k.core}, red{3, k.red}, blue{3, k.blue};
    const auto w = [&](int i, int value = 0) { return weapon(k.w[std::size_t(i)], value); };
    return {weapon(k.t, 0, 2), w(0), w(0, 7), board, weapon(kUnknown), core, red, w(1), w(2), blue, weapon(k.u), w(3),
            w(4), board, w(5), w(5, 3), w(6), core, red, w(7), weapon(kUnknown), w(8), board, w(9),
            w(10), blue, w(11), w(12), board, w(13), red, w(14), w(15), core, w(16), w(17)};
}

// The folder `devices`, `sockets` the Power Socket's folder indices (-1
// empty), nothing else equipped; the form's skills hold every weapon.
void set_folder(Rig& rig, const std::vector<ItemDevice>& devices, std::vector<int> sockets, int skill, int slot = 0) {
    auto& p = rig.p(slot);
    p.devices = devices;
    for (auto& d : p.devices) d.flag = false;
    sockets.resize(3, -1);
    p.power_socket = sockets;
    p.power_pocket.assign(5, -1);
    p.main_slot.assign(1, -1);
    p.main_pocket.assign(5, -1);
    p.sub_slot.assign(1, -1);
    for (const int s : p.power_socket)
        if (s >= 0) p.devices[std::size_t(s)].flag = true;
    p.stats.skill.fill(skill);
    rig.sys().recalc_player(*rig.engine, slot);
}
Source sockets_of(Rig& rig) {
    const auto& p = rig.p(rig.pad);
    Source out;
    for (const int s : p.power_socket) out.push_back(p.device(s) ? std::optional(*p.device(s)) : std::nullopt);
    return out;
}

// ---------------------------------------------------------------------------
// The helper alone (no game data). Mistakes caught here, one per rule: the
// only weapon being unidentified closes the panel; the cursor's -1 names the
// page before; a gap or the end of the list named; neighbours in list order,
// doubled, with 276 or with the row's own record.
// ---------------------------------------------------------------------------
void rules() {
    const auto ask = [](const Source& list, int page, int line) {
        return subwnd::make_weapon_row(Place::prices, 2, int(list.size()), page, line,
                                       [&](int i) -> const ItemDevice* { return list[std::size_t(i)] ? &*list[std::size_t(i)] : nullptr; });
    };
    const ItemDevice board{1, 5}, chip{3, 0};
    check(!ask({}, 0, 0) && !ask({board, chip, std::nullopt}, 0, 0), "rules: a list without a weapon has no answer");
    auto row = ask({board, weapon(kUnknown)}, 0, 1);
    check(row && row->settled && !row->weapon && row->around.empty(), "rules: the unidentified weapon keeps the frame, without a name");
    Source list{weapon(0), weapon(3), weapon(3, 7), std::nullopt, weapon(kUnknown), board};
    for (int i = 0; i < 6; ++i) list.push_back(weapon(20 + i)); // lines 6..11
    list.push_back(weapon(30));                                  // page 2, line 0
    for (const auto& [page, line] : {std::pair{1, -1}, std::pair{0, -1}, std::pair{-1, 0}, std::pair{0, 12}, std::pair{1, 1}, std::pair{2, 0}}) {
        row = ask(list, page, line);
        check(row && !row->settled && !row->weapon && row->around.empty(),
              "rules: page " + std::to_string(page) + " line " + std::to_string(line) + " is not settled");
    }
    row = ask(list, 0, 2);
    check(row && row->settled && row->weapon && row->weapon->record == 3 && row->weapon->value == 7 && row->player == 2 && row->place == Place::prices,
          "rules: of two equal weapons the one on the line");
    check(row->around == std::vector<int>({0, 20, 21, 22, 23, 24, 25, 30}), "rules: the neighbours by distance, each once, without 3 and 276");
    row = ask(list, 0, 0);
    check(row && row->weapon && row->weapon->record == 0, "rules: record 0 is a weapon");
    for (const int line : {3, 4, 5}) {
        row = ask(list, 0, line);
        check(row && row->settled && !row->weapon && row->around.size() == 9, "rules: a gap, 276 and a board are settled without a weapon");
    }
    row = ask(list, 1, 0);
    check(row && row->weapon && row->weapon->record == 30 && row->around.front() == 25, "rules: page 2, line 0");
    Source many;
    for (int i = 0; i < 96; ++i) many.push_back(weapon(i));
    row = ask(many, 4, 2);
    check(row && row->weapon && row->weapon->record == 50 && row->around.size() == 36, "rules: 36 neighbours of a full bank");
    for (std::size_t i = 0; i < row->around.size(); ++i)
        check(std::abs(row->around[i] - 50) == int(i / 2) + 1, "rules: the bank's nearest neighbours first");
    std::cout << "  rules: no answer, not settled, empty and named rows, the neighbours\n";
}

// ---------------------------------------------------------------------------
// Points 1, 2 and 3: the Device Folder and its item menu.
// ---------------------------------------------------------------------------
// START > Folder > Device Folder: the list's cursor on line 0.
void open_device_folder(Rig& rig) {
    rig.mark();
    rig.press(b::start, 120);
    check(rig.open(), rig.where() + "START opens the status window");
    rig.press(b::down, 20);
    rig.press(b::a, 60); // Folder
    // Mistake caught: the window's first pages (no list) already answer.
    rig.went({"n"}, "START and its menus");
    rig.press(b::a, 90); // Device Folder
    // Mistakes caught: the list names a row before its names are written; an
    // empty frame ("settled without a weapon") before the first weapon.
    rig.went({"ns", "nus"}, "the list opens");
    rig.named_only({rig.p(rig.pad).devices[0]}, "the list opens");
}

void folder(Rig& rig, const Picks& k) {
    auto& p = rig.p();
    const auto list = [&] { return source_of(p.devices); };
    const auto at = [&](int i) { return std::optional(p.devices[std::size_t(i)]); };

    // Point 2, rows. Mistakes caught: a list without weapons only (the
    // sentence-one mistake: no answer on a board), the weapon of the line
    // before, the first of two equal weapons, a name for 276.
    rig.station("Device Folder");
    set_folder(rig, mixed(k), {0, 7, -1}, k.skill);
    open_device_folder(rig);
    rig.expect_line(Place::list, list(), 0, 0, "opened");
    rig.mark();
    for (int line = 1; line < 12; ++line) {
        rig.press(b::down, 20);
        rig.expect_line(Place::list, list(), 0, line, "row " + std::to_string(line));
    }
    rig.went({"s"}, "eleven rows down"); // (a board in between keeps the frame open)

    // Point 2, page turn. Mistake caught: the new page's device beside the old
    // page's names (the answer reads the folder one step before the lines do).
    rig.mark();
    const auto before = at(11);
    rig.press(b::right, 45);
    rig.went({"sus"}, "page 2");
    rig.expect_line(Place::list, list(), 1, 0, "page 2");
    rig.named_only({before, at(12)}, "page 2");
    rig.press(b::right, 45);
    rig.expect_line(Place::list, list(), 2, 0, "page 3");
    rig.press(b::left, 45);
    rig.expect_line(Place::list, list(), 1, 0, "page 2 again");

    // Point 2, the reopened cursor. Mistake caught: the menu's own cursor
    // (i_stcursor01 again, line 0-2) read as a row of the list.
    rig.presses(b::down, 2);
    rig.expect_line(Place::list, list(), 1, 2, "a row of two equal weapons");
    rig.press(b::down, 20);
    rig.expect_line(Place::list, list(), 1, 3, "the other of the two");
    rig.station("item menu");
    rig.press(b::a, 40);
    rig.expect_held(Place::menu, at(15), "the menu is open");
    rig.presses(b::down, 2);
    rig.expect_held(Place::menu, at(15), "the menu's third line");
    rig.press(b::b, 90);
    rig.went({"sus"}, "the menu closed again");
    rig.named_only({at(15)}, "the menu closed again");
    rig.expect_line(Place::list, list(), 1, 3, "the cursor again");

    // Point 2, the favourite. Mistake caught: X counts as a choice and the
    // list stops being settled, or the answer is a copy from before.
    rig.station("Device Folder");
    rig.press(b::x, 20);
    check(p.devices[15].favorite, rig.where() + "X marks the row");
    rig.expect_line(Place::list, list(), 1, 3, "marked as a favourite");
    rig.went({"s"}, "X");
    rig.press(b::x, 20);
    check(!p.devices[15].favorite, rig.where() + "X takes the mark off");

    // Point 2, Break in the middle: the device behind it moves up. Mistake
    // caught: the menu's folder index read after the break names that other
    // device while the menu still closes over the old names.
    rig.press(b::down, 20);
    rig.station("item menu");
    auto old = at(16);
    rig.press(b::a, 40);
    rig.press(b::a, 60); // Break: "Break Item?"
    rig.press(b::a, 40);
    rig.expect_held(Place::menu, old, "Break's question");
    auto size = p.devices.size();
    rig.press(b::a, 90); // yes
    check(p.devices.size() == size - 1, rig.where() + "one device broken");
    rig.went({"sus"}, "Break");
    rig.named_only({old, at(16)}, "Break");
    rig.expect_line(Place::list, list(), 1, 4, "the row that moved up");
    // No and B at the question: the same row.
    rig.presses(b::down, 2);
    rig.mark();
    old = at(18);
    rig.press(b::a, 40);
    rig.press(b::a, 60);
    rig.press(b::a, 40);
    rig.press(b::down, 20);
    rig.press(b::a, 90); // no
    rig.named_only({old}, "Break, no");
    rig.expect_line(Place::list, list(), 1, 6, "Break, no");
    // The equipped weapon is refused: the note keeps the picture.
    rig.press(b::left, 45);
    rig.mark();
    rig.press(b::a, 40);
    rig.press(b::a, 60);
    rig.expect_held(Place::menu, at(0), "the refusal of an equipped weapon");
    rig.press(b::a, 90);
    rig.expect_line(Place::list, list(), 0, 0, "after the refusal");
    rig.went({"sus"}, "a refused Break");

    // Point 2, Sort: the folder changes behind the same line. Mistake caught:
    // the weapon by its old folder index.
    rig.presses(b::down, 8);
    rig.mark();
    old = at(8);
    rig.press(b::a, 40);
    rig.press(b::down, 20);
    rig.press(b::a, 90); // Sort
    rig.went({"sus"}, "Sort");
    rig.named_only({old, at(8)}, "Sort");
    rig.expect_line(Place::list, list(), 0, 8, "sorted");
    rig.close_all();

    // Point 2, Break of the very last device, alone on page 3. Mistake caught:
    // an index behind the list's end, or the old page kept.
    auto devices = mixed(k);
    devices.resize(25);
    set_folder(rig, devices, {0, 7, -1}, k.skill);
    open_device_folder(rig);
    rig.press(b::right, 45);
    rig.press(b::right, 45);
    rig.expect_line(Place::list, list(), 2, 0, "the last device");
    rig.mark();
    old = at(24);
    rig.press(b::a, 40);
    rig.press(b::a, 60);
    rig.press(b::a, 40);
    rig.press(b::a, 90);
    check(p.devices.size() == 24, rig.where() + "the last device broken");
    rig.went({"sus"}, "Break of the last device");
    rig.named_only({old, at(12)}, "Break of the last device");
    rig.expect_line(Place::list, list(), 1, 0, "back on page 2");

    // Point 3: B on page 2. Mistake caught: the cursor's -1 while it closes
    // taken for a line: 12 * page - 1 is the last weapon of page 1 (line 11).
    rig.station("Device Folder");
    rig.presses(b::down, 2);
    rig.expect_line(Place::list, list(), 1, 2, "before B");
    rig.mark();
    rig.press(b::b, 120);
    rig.went({"sun"}, "B on page 2");
    rig.named_only({at(14)}, "B on page 2");
    rig.close_all();

    // Point 8, the folder's other pages. Mistake caught: an answer that asks
    // the player's folder instead of the open window.
    rig.station("Key Items, Disks, Bits");
    rig.press(b::start, 120);
    rig.press(b::down, 20);
    rig.press(b::a, 60);
    for (int page = 0; page < 3; ++page) {
        rig.press(b::down, 20);
        rig.press(b::a, 90);
        rig.press(b::b, 90);
    }
    rig.went({"n"}, "no list of devices");
    rig.close_all();
}

// Point 2, Give. Mistakes caught: the partners' cursor read as a row (three
// partners: line 2), the device index after the gift (it names the next
// device), the partner page's own names (they share the list's layer), no
// answer from the menu once the list below it is gone.
void give(Rig& rig, const Picks& k) {
    auto& p = rig.p();
    const auto list = [&] { return source_of(p.devices); };
    const auto at = [&](int i) { return std::optional(p.devices[std::size_t(i)]); };
    const auto to_give = [&](int line) {
        rig.presses(b::down, line);
        rig.mark();
        rig.press(b::a, 40);
        rig.presses(b::down, 2);
        rig.press(b::a, 90); // Give
    };
    rig.station("Give");
    // Nobody there, and the equipped weapon: refused with a note.
    set_folder(rig, mixed(k), {0, 7, -1}, k.skill);
    open_device_folder(rig);
    to_give(1);
    rig.expect_held(Place::menu, at(1), "nobody to give it to");
    rig.press(b::a, 60);
    rig.went({"sus"}, "nobody to give it to");
    rig.expect_line(Place::list, list(), 0, 1, "nobody to give it to");
    to_give(6);
    rig.expect_held(Place::menu, at(7), "an equipped weapon");
    rig.press(b::a, 60);
    rig.expect_line(Place::list, list(), 0, 7, "an equipped weapon");
    rig.close_all();

    // One partner: B on the partner page, then the gift. The list closed for
    // that page, so a short gap before it opens again is right.
    rig.p(1).joined = true;
    open_device_folder(rig);
    to_give(1);
    rig.expect_held(Place::menu, at(1), "the partner page");
    rig.press(b::b, 120);
    rig.went({"suns", "sus"}, "back from the partner page");
    rig.expect_line(Place::list, list(), 0, 0, "back from the partner page");
    auto gift = at(2);
    const auto size = p.devices.size();
    to_give(2);
    rig.press(b::a, 90); // the partner: "Give this Item."
    check(p.devices.size() == size - 1 && key(rig.p(1).devices.back()) == key(gift), rig.where() + "the gift is with player 2");
    rig.expect_held(Place::menu, gift, "the gift's note");
    rig.press(b::a, 120);
    rig.went({"suns", "sus"}, "after the gift");
    rig.named_only({gift, at(0)}, "after the gift");
    rig.expect_line(Place::list, list(), 0, 0, "after the gift");
    // A full folder: refused after the partner was chosen.
    rig.p(1).devices.resize(36, weapon(k.t));
    gift = at(1);
    to_give(1);
    rig.press(b::a, 90);
    check(p.devices.size() == size - 1, rig.where() + "a full folder takes nothing");
    rig.expect_held(Place::menu, gift, "a full folder's note");
    rig.press(b::a, 120);
    rig.expect_line(Place::list, list(), 0, 0, "after a full folder");
    rig.close_all();

    // Three partners, the cursor on the third.
    rig.p(1).devices.resize(3);
    rig.p(2).joined = rig.p(3).joined = true;
    open_device_folder(rig);
    to_give(7);
    rig.presses(b::down, 2);
    rig.expect_held(Place::menu, at(7), "the third partner");
    rig.named_only({at(7)}, "the third partner");
    rig.press(b::b, 120);
    rig.expect_line(Place::list, list(), 0, 0, "back from three partners");
    rig.close_all();
    for (int s = 1; s < 4; ++s) rig.p(s).joined = false;
}

// Point 4, the quick equip from page 2 (Y). Mistakes caught: the closing list
// answers over the sockets, the list opens again on page 1 (another weapon),
// the equipped copy still without its mark, a board's Armor Slot answers.
void quick(Rig& rig, const Picks& k) {
    auto& p = rig.p();
    const auto list = [&] { return source_of(p.devices); };
    set_folder(rig, mixed(k), {0, 7, -1}, k.skill);
    rig.station("quick equip");
    open_device_folder(rig);
    rig.press(b::right, 45);
    rig.presses(b::down, 2);
    rig.mark();
    rig.press(b::y, 90);
    rig.no_gap("Y");
    rig.expect(Place::sockets, sockets_of(rig), 0, "Y: the first socket");
    rig.to_socket(1);
    rig.expect(Place::sockets, sockets_of(rig), 1, "Y: the second socket");
    rig.to_socket(2);
    rig.expect(Place::sockets, sockets_of(rig), 2, "Y: the empty socket");
    rig.press(b::b, 120);
    rig.expect_line(Place::list, list(), 1, 2, "B: the list on the same page and line");
    rig.socket = rig.socket_was = 0;
    rig.press(b::y, 90);
    rig.to_socket(1);
    rig.press(b::a, 120);
    check(p.power_socket[1] == 14 && p.devices[14].flag, rig.where() + "Y equips the weapon of page 2 into socket 2");
    rig.expect_line(Place::list, list(), 1, 2, "A: the list on the same page and line");
    // A board: no sockets of weapons.
    rig.press(b::up, 20);
    rig.expect_line(Place::list, list(), 1, 1, "a board");
    rig.press(b::y, 90);
    rig.expect_none("the Armor Slot of a board");
    rig.press(b::b, 120);
    rig.expect_line(Place::list, list(), 1, 1, "back from the Armor Slot");
    // Another form's weapon: the note, then the same row.
    rig.press(b::left, 45);
    rig.presses(b::down, 10);
    rig.mark();
    rig.press(b::y, 60);
    rig.expect_held(Place::list, p.devices[10], "a weapon the form cannot hold");
    rig.press(b::a, 90);
    rig.went({"sus"}, "a weapon the form cannot hold");
    rig.expect_line(Place::list, list(), 0, 10, "after the note");
    rig.close_all();
}

// ---------------------------------------------------------------------------
// Point 4: START > Equipment > Weapon Slot; points 3 and 8 on its pages.
// ---------------------------------------------------------------------------
void sockets(Rig& rig, const Picks& k) {
    auto& p = rig.p();
    const auto list = [&] { return source_of(p.devices); };
    set_folder(rig, mixed(k), {0, 7, -1}, k.skill);
    rig.station("START Weapon Slot");
    rig.press(b::start, 120);
    rig.press(b::a, 60); // Equipment
    rig.went({"n"}, "START and its menus");
    rig.press(b::a, 90); // Weapon Slot
    // Mistake caught: an empty frame before the weapon.
    rig.went({"ns", "nus"}, "the page opens");
    rig.named_only({p.devices[0]}, "the page opens");
    rig.expect(Place::sockets, sockets_of(rig), 0, "opened");
    rig.mark();
    rig.to_socket(1);
    rig.expect(Place::sockets, sockets_of(rig), 1, "the second socket");
    rig.to_socket(2);
    // Mistake caught: an empty socket closes the panel or keeps the weapon before.
    rig.expect(Place::sockets, sockets_of(rig), 2, "the empty socket");
    rig.went({"s"}, "over the three sockets");
    rig.to_socket(0);

    // The action menu. Mistake caught: its line 1 (Edit Slot) read as socket 2.
    rig.mark();
    rig.press(b::a, 40);
    rig.expect(Place::sockets, sockets_of(rig), 0, "the action menu");
    rig.press(b::down, 20);
    rig.expect(Place::sockets, sockets_of(rig), 0, "the menu's second line");
    // Edit Slot: the pockets' cursor (i_stcursor01) and the pocket's menu, both
    // read as a socket by the same mistake; the chip list covers the page.
    rig.press(b::a, 60);
    rig.expect(Place::sockets, sockets_of(rig), 0, "the pockets");
    rig.press(b::down, 20);
    rig.expect(Place::sockets, sockets_of(rig), 0, "the second pocket");
    rig.press(b::a, 60);
    rig.expect(Place::sockets, sockets_of(rig), 0, "the pocket's menu");
    rig.no_gap("menu and pockets");
    rig.named_only({p.devices[0]}, "menu and pockets");
    rig.mark();
    rig.press(b::a, 90);
    // Point 8. Mistake caught: the chip list names the grey weapons in it.
    rig.expect_none("the chip list");
    rig.press(b::down, 20);
    rig.expect_none("the chip list, a weapon under the cursor");
    rig.went({"sn"}, "the chip list");
    rig.presses(b::down, 5);
    rig.press(b::a, 120); // the red chip
    check(p.power_pocket[1] == 6, rig.where() + "the chip is in the second pocket");
    rig.went({"sns"}, "back from the chip list");
    rig.expect(Place::sockets, sockets_of(rig), 0, "back in the pockets");
    rig.mark();
    rig.press(b::b, 90);
    rig.no_gap("back to the sockets");
    rig.expect(Place::sockets, sockets_of(rig), 0, "back at the sockets");

    // Equip on the empty socket. Mistakes caught: the panel closes or jumps to
    // place `list` between the socket and its candidates; the folder index of
    // the choice (14) read as a line.
    rig.to_socket(2);
    rig.press(b::a, 40);
    rig.station("Equip list");
    rig.socket = rig.socket_was = 2;
    rig.press(b::a, 90);
    rig.no_gap("the candidates open");
    rig.expect_line(Place::sockets, list(), 0, 0, "the candidates");
    rig.mark();
    rig.press(b::right, 45);
    rig.went({"sus"}, "the candidates' page 2");
    rig.presses(b::down, 2);
    rig.expect_line(Place::sockets, list(), 1, 2, "a candidate");
    // Point 3: B on the candidates' page 2 (the -1 again), back at the socket.
    rig.mark();
    rig.press(b::b, 120);
    rig.no_gap("B on the candidates");
    rig.named_only({p.devices[14], std::nullopt}, "B on the candidates");
    rig.expect(Place::sockets, sockets_of(rig), 2, "B: the empty socket again");
    // A weapon the form cannot hold: the note keeps it.
    rig.press(b::a, 40);
    rig.press(b::a, 90);
    rig.presses(b::down, 10);
    rig.press(b::a, 60);
    rig.expect_held(Place::sockets, p.devices[10], "a weapon the form cannot hold");
    rig.press(b::a, 90);
    rig.expect_line(Place::sockets, list(), 0, 10, "after the note");
    // The choice.
    rig.press(b::right, 45);
    rig.presses(b::down, 2);
    rig.mark();
    rig.press(b::a, 120);
    check(p.power_socket[2] == 14 && p.devices[14].flag, rig.where() + "the candidate is in socket 3");
    rig.no_gap("Equip");
    rig.named_only({p.devices[14]}, "Equip");
    rig.expect(Place::sockets, sockets_of(rig), 2, "equipped");

    // Remove. Mistakes caught: the menu's line 2 read as socket 3; the removed
    // weapon kept in the panel.
    rig.station("START Weapon Slot");
    rig.socket = rig.socket_was = 2;
    rig.to_socket(1);
    rig.press(b::a, 40);
    rig.presses(b::down, 2);
    rig.expect(Place::sockets, sockets_of(rig), 1, "Remove under the cursor");
    rig.press(b::a, 90);
    check(p.power_socket[1] == -1 && !p.devices[7].flag, rig.where() + "socket 2 is empty");
    rig.expect(Place::sockets, sockets_of(rig), 1, "removed");
    // Point 3, B at the sockets: the cursor's -1 is no socket.
    rig.to_socket(0);
    rig.mark();
    rig.press(b::b, 120);
    rig.went({"sun"}, "B at the sockets");
    rig.named_only({p.devices[0]}, "B at the sockets");

    // Point 8: the Armor and the Sub Slot with their lists. Mistake caught: an
    // answer for every slot window, or for a list whose weapons are grey.
    rig.station("Armor Slot and Sub Slot");
    for (int page = 0; page < 2; ++page) {
        rig.press(b::down, 20);
        rig.press(b::a, 90); // the slot
        rig.press(b::a, 40); // its menu
        rig.press(b::a, 90); // its list
        rig.presses(b::down, 2); // (a weapon stands under the cursor)
        rig.press(b::b, 120);
        rig.press(b::b, 120);
    }
    rig.went({"n"}, "boards and accessories");
    rig.close_all();

    // Two identical rank-zero weapons and a ranked reserve with a PWR
    // Medal. Read the visible text geometry, including the switch state.
    set_folder(rig, {{0, 150}, {0, 150}, {0, 2, false, 1}, {3, 60}}, {0, 1, 2}, k.skill);
    p.power_pocket[0] = 3;
    p.devices[3].flag = true;
    p.devices[3].rank = 2;
    rig.station("Mods of the highlighted weapon");
    rig.press(b::start, 120);
    rig.press(b::a, 60);
    rig.press(b::a, 90);
    const auto medal = [&] { return plain(rig.lines->shown(kSockets, "font100")); };
    check(medal().empty(), "a closed pocket does not print the PWR Medal across the frame");
    rig.to_socket(1);
    check(medal().empty(), "the second Rapier also has no Mod slot");
    rig.to_socket(2);
    check(!medal().empty(), "the Battle Hawk shows its reserved Mod");
    rig.to_socket(0);
    check(medal().empty() && p.devices[3].flag && p.power_pocket[0] == 3 && p.devices[3].rank == 2,
          "returning the cursor hides the medal without dropping it or changing its owner");
    rig.close_all();
    // Returning directly from a ranked second weapon must refresh index
    // zero too. No other empty row between the two can hide the stale text.
    set_folder(rig, {{0, 150}, {0, 2, false, 1}, {3, 60}}, {0, 1}, k.skill);
    p.power_pocket[0] = 2;
    p.devices[2].flag = true;
    p.devices[2].rank = 1;
    rig.station("Mods back to socket zero");
    rig.press(b::start, 120);
    rig.press(b::a, 60);
    rig.press(b::a, 90);
    rig.to_socket(1);
    check(!medal().empty(), "a ranked second weapon shows its Mod");
    rig.to_socket(0);
    check(medal().empty(), "back to the first weapon clears the previous Mod");
    rig.close_all();
}

// Point 9, couch co-op: player 2's START. Mistake caught: view_slot() or slot 0
// instead of the window's own player: player 1's folder beside his names.
void couch(Rig& rig, const Picks& k) {
    set_folder(rig, mixed(k), {0, 7, -1}, k.skill);
    std::vector<ItemDevice> his{weapon(k.t), weapon(k.w[20]), ItemDevice{1, k.board}, weapon(k.w[21], 5)};
    set_folder(rig, his, {0, 1, -1}, k.skill, 1);
    auto& p = rig.p(1);
    rig.pad = 1;
    rig.station("player 2's Device Folder");
    open_device_folder(rig);
    rig.expect_line(Place::list, source_of(p.devices), 0, 0, "player 2");
    for (int line = 1; line < 4; ++line) {
        rig.press(b::down, 20);
        rig.expect_line(Place::list, source_of(p.devices), 0, line, "player 2");
    }
    rig.press(b::a, 40);
    rig.expect_held(Place::menu, p.devices[3], "player 2's item menu");
    rig.close_all();
    rig.station("player 2's Weapon Slot");
    rig.press(b::start, 120);
    rig.press(b::a, 60);
    rig.press(b::a, 90);
    rig.expect(Place::sockets, sockets_of(rig), 0, "player 2");
    rig.to_socket(1);
    rig.expect(Place::sockets, sockets_of(rig), 1, "player 2");
    rig.close_all();
    rig.pad = 0;
    // And player 1 after him.
    rig.station("player 1 after player 2");
    open_device_folder(rig);
    rig.press(b::down, 20);
    rig.expect_line(Place::list, source_of(rig.p().devices), 0, 1, "player 1");
    rig.close_all();
}

// ---------------------------------------------------------------------------
// Point 5: the bank and the shops.
// ---------------------------------------------------------------------------
void open_program(Rig& rig, const char* program) {
    rig.mark();
    Packet open;
    open.strings = {program};
    open.ints = {0};
    rig.engine->messenger().send(*rig.engine, "SUBWND", std::nullopt, -1, "GENERATE", open);
    for (int i = 0; i < 150; ++i) rig.step();
    check(rig.open(), rig.where() + program + " opens");
    rig.went({"n"}, "the program's menu"); // (no list yet)
}

// Fourteen devices, page 1's last line a weapon.
std::vector<ItemDevice> fourteen(const Picks& k) {
    auto devices = mixed(k);
    devices.resize(14);
    std::swap(devices[12], devices[13]); // (page 2: a board, a weapon)
    return devices;
}

// Mistakes caught: the folder read in the bank's own list (and the other way
// round), the index after a deposit, a withdrawal from the page's last line,
// a panel that stays with the last weapon of an empty bank.
void bank(Rig& rig, const Picks& k) {
    auto& p = rig.p();
    const auto folder = [&] { return source_of(p.devices); };
    const auto safe = [&] { return source_of(p.bank_devices); };
    rig.station("bank deposit");
    auto devices = mixed(k);
    devices.resize(13); // (alone on page 2: a weapon)
    set_folder(rig, devices, {0, -1, -1}, k.skill);
    p.bank_devices.clear();
    open_program(rig, "BANK");
    rig.press(b::a, 60); // Deposit
    rig.press(b::a, 90); // Devices
    rig.expect_line(Place::list, folder(), 0, 0, "opened");
    rig.press(b::right, 45);
    rig.expect_line(Place::list, folder(), 1, 0, "alone on page 2");
    // Point 5: the last device of a page.
    rig.mark();
    auto gone = std::optional(p.devices[12]);
    rig.press(b::a, 60);
    check(p.devices.size() == 12 && p.bank_devices.size() == 1, rig.where() + "one device deposited");
    rig.went({"sus"}, "the last device of page 2");
    rig.named_only({gone, p.devices[0]}, "the last device of page 2");
    rig.expect_line(Place::list, folder(), 0, 0, "back on page 1");
    // In the middle: the next device moves up (a board: the frame stays).
    rig.presses(b::down, 2);
    rig.mark();
    gone = p.devices[2];
    rig.press(b::a, 60);
    check(p.devices.size() == 11, rig.where() + "a second device deposited");
    rig.went({"sus"}, "a deposit in the middle");
    rig.named_only({gone, p.devices[2]}, "a deposit in the middle");
    rig.expect_line(Place::list, folder(), 0, 2, "a deposit in the middle");
    // The folder's last line.
    rig.presses(b::down, 8);
    gone = p.devices[10];
    rig.mark();
    rig.press(b::a, 60);
    check(p.devices.size() == 10 && p.bank_devices.size() == 3, rig.where() + "a third device deposited");
    rig.named_only({gone, p.devices[9]}, "the last line");
    rig.expect_line(Place::list, folder(), 0, 9, "the last line");
    rig.close_all();

    rig.station("bank withdraw", "STWINFONT40");
    open_program(rig, "BANK");
    rig.press(b::down, 20);
    rig.press(b::a, 60); // Withdraw
    rig.press(b::a, 90); // Devices
    rig.expect_line(Place::list, safe(), 0, 0, "opened");
    for (int left = 2; left > 0; --left) {
        rig.press(b::a, 60);
        check(int(p.bank_devices.size()) == left, rig.where() + "one device withdrawn");
        rig.expect_line(Place::list, safe(), 0, 0, "the next device moved up");
    }
    rig.mark();
    gone = p.bank_devices[0];
    rig.press(b::a, 60);
    check(p.bank_devices.empty(), rig.where() + "the bank is empty");
    rig.went({"sun"}, "the last weapon out of the bank");
    rig.named_only({gone}, "the last weapon out of the bank");
    rig.press(b::a, 60);
    rig.close_all();
    // The last weapon, a chip stays: the list is open and shows no weapon.
    p.bank_devices = {weapon(k.w[18]), ItemDevice{3, k.red}};
    open_program(rig, "BANK");
    rig.press(b::down, 20);
    rig.press(b::a, 60);
    rig.press(b::a, 90);
    rig.expect_line(Place::list, safe(), 0, 0, "a weapon and a chip");
    rig.press(b::a, 60);
    check(p.bank_devices.size() == 1, rig.where() + "the weapon withdrawn");
    rig.expect_none("only a chip left");
    rig.close_all();
    // Point 3: B on page 2 of the bank.
    p.bank_devices = fourteen(k);
    open_program(rig, "BANK");
    rig.press(b::down, 20);
    rig.press(b::a, 60);
    rig.press(b::a, 90);
    rig.press(b::right, 45);
    rig.press(b::down, 20);
    rig.expect_line(Place::list, safe(), 1, 1, "before B");
    rig.mark();
    rig.press(b::b, 120);
    rig.went({"sun"}, "B on page 2");
    rig.named_only({p.bank_devices[13]}, "B on page 2");
    rig.close_all();
    // Point 5: an empty bank. Mistake caught: the folder's weapon instead.
    p.bank_devices.clear();
    open_program(rig, "BANK");
    rig.press(b::down, 20);
    rig.press(b::a, 60);
    rig.press(b::a, 90);
    rig.press(b::a, 60);
    rig.went({"n"}, "an empty bank");
    rig.close_all();
}

// Mistakes caught: the folder index after a sale read beside the old names
// (the picture after the sale), the question's answers 0 / 1 read as a row,
// the panel closing for the message in between.
void sell(Rig& rig, const Picks& k) {
    auto& p = rig.p();
    const auto folder = [&] { return source_of(p.devices); };
    rig.station("sell list", "STWINFONT30");
    auto devices = fourteen(k);
    std::swap(devices[0], devices[1]); // (the first line can be sold)
    set_folder(rig, devices, {1, -1, -1}, k.skill);
    p.bits = 1000;
    open_program(rig, "WPU");
    rig.press(b::down, 20);
    rig.press(b::a, 60); // Sell
    rig.press(b::a, 90); // Devices
    rig.expect_line(Place::prices, folder(), 0, 0, "opened");
    rig.named_only({p.devices[0]}, "opened"); // (no empty frame before it)
    // `at` sold: the message, the question, yes; the cursor by the original's rule.
    const auto sale = [&](int page, int line, const std::string& what) {
        const auto gone = std::optional(p.devices[std::size_t(12 * page + line)]);
        const auto size = p.devices.size();
        rig.mark();
        rig.press(b::a, 60);
        rig.expect_held(Place::prices, gone, what + ": the message");
        rig.press(b::a, 40);
        rig.expect_held(Place::prices, gone, what + ": the question");
        rig.press(b::down, 20); // (line 1 of the question, and back)
        rig.press(b::up, 20);
        rig.expect_held(Place::prices, gone, what + ": the question");
        rig.press(b::a, 90);
        check(p.devices.size() == size - 1, rig.where() + what + ": sold");
        if (12 * page + line >= int(p.devices.size())) (line ? line : page) -= 1;
        rig.went({"sus"}, what);
        rig.named_only({gone, p.devices[std::size_t(12 * page + line)]}, what);
        rig.expect_line(Place::prices, folder(), page, line, what);
        return std::pair(page, line);
    };
    sale(0, 0, "the first line");
    rig.presses(b::down, 6); // (W1: 0 T, 1 W0 +7, 2 board, 3 unknown, 4 core, 5 chip, 6 W1)
    sale(0, 6, "a line in the middle");
    // The question answered with No: the same row.
    rig.mark();
    const auto kept = std::optional(p.devices[6]);
    rig.press(b::a, 60);
    rig.press(b::a, 40);
    rig.press(b::down, 20);
    rig.press(b::a, 90);
    rig.went({"sus"}, "No");
    rig.named_only({kept}, "No");
    rig.expect_line(Place::prices, folder(), 0, 6, "No");
    // The last line of a page 2 with two lines.
    rig.close_all();
    set_folder(rig, fourteen(k), {0, -1, -1}, k.skill);
    open_program(rig, "WPU");
    rig.press(b::down, 20);
    rig.press(b::a, 60);
    rig.press(b::a, 90);
    rig.press(b::right, 45);
    rig.press(b::down, 20);
    rig.expect_line(Place::prices, folder(), 1, 1, "the last line");
    const auto [page, line] = sale(1, 1, "the last line");
    check(page == 1 && line == 0, rig.where() + "one line up");
    // Point 3: B on page 2.
    rig.mark();
    rig.press(b::b, 120);
    rig.went({"sun"}, "B on page 2");
    rig.named_only({p.devices[12]}, "B on page 2");
    rig.close_all();
}

// The buy lists of the weapon and the junk shop (points 1 and 5). Mistakes
// caught: the sold-out line (abChip 185) keeps the weapon or closes the panel,
// a junk stock without weapons answers, the armor shop answers at all.
void buy(Rig& rig, const Picks& k, const char* program, int stock_of, const std::string& name) {
    auto& p = rig.p();
    auto& stock = *rig.windows().shop_stock(stock_of);
    rig.station(name, "STWINFONT30");
    set_folder(rig, {weapon(k.t)}, {0}, k.skill);
    p.bits = 9999999;
    const ItemDevice board{1, k.board};
    stock = {weapon(k.w[0]), weapon(k.w[1], 9), weapon(k.w[1]), board, weapon(k.w[2]), weapon(k.w[3]), weapon(k.w[4]),
             weapon(k.w[5]), weapon(k.w[6]), weapon(k.w[7]), weapon(k.w[8]), weapon(k.w[9]), weapon(k.w[10]), weapon(k.w[11]), std::nullopt};
    const auto shelf = [&] { return Source(stock.begin(), stock.end()); };
    const auto open = [&] {
        open_program(rig, program);
        if (stock_of == 9) rig.press(b::down, 20); // (Donate / Buy / Exit)
        rig.press(b::a, 90);
    };
    open();
    rig.expect_line(Place::prices, shelf(), 0, 0, "opened");
    rig.named_only({stock[0]}, "opened"); // (no empty frame before it)
    rig.mark();
    for (int line = 1; line < 5; ++line) {
        rig.press(b::down, 20);
        rig.expect_line(Place::prices, shelf(), 0, line, "row " + std::to_string(line));
    }
    rig.went({"s"}, "four rows down");
    rig.presses(b::up, 3);
    rig.mark();
    const auto bought = stock[1];
    rig.press(b::a, 60);
    rig.expect_held(Place::prices, bought, "the message");
    rig.press(b::a, 40);
    rig.expect_held(Place::prices, bought, "the question");
    rig.press(b::a, 90);
    check(p.devices.size() == 2 && key(p.devices[1]) == key(bought), rig.where() + "bought");
    rig.went({"sus"}, "bought");
    rig.named_only({bought, std::nullopt}, "bought");
    rig.expect_line(Place::prices, shelf(), 0, 1, "the sold-out line");
    // Too few bits: the note, then the same row.
    rig.press(b::down, 20);
    p.bits = 0;
    rig.mark();
    rig.press(b::a, 60);
    rig.expect_held(Place::prices, stock[2], "too few bits");
    rig.press(b::a, 60);
    rig.went({"sus"}, "too few bits");
    rig.expect_line(Place::prices, shelf(), 0, 2, "too few bits");
    p.bits = 9999999;
    rig.mark();
    rig.press(b::right, 45);
    rig.went({"sus"}, "page 2");
    rig.press(b::down, 20);
    rig.expect_line(Place::prices, shelf(), 1, 1, "page 2");
    rig.mark();
    rig.press(b::b, 120);
    rig.went({"sun"}, "B on page 2");
    rig.named_only({stock[13]}, "B on page 2");
    rig.close_all();
    // The stock without a weapon.
    rig.station(name + " without weapons", "STWINFONT30");
    stock = {board, ItemDevice{3, k.red}, ItemDevice{2, k.core}};
    open();
    rig.presses(b::down, 2);
    rig.went({"n"}, "no weapon in the stock");
    rig.close_all();
    stock.clear();
}

// Point 8: the armor and the chip shop, a weapon put into their stock.
// Mistake caught: the program not looked at.
void other_shops(Rig& rig, const Picks& k) {
    for (const auto& [program, stock_of] : {std::pair{"APU", 7}, std::pair{"CHIP", 8}}) {
        rig.station(program);
        auto& stock = *rig.windows().shop_stock(stock_of);
        stock = {weapon(k.w[0]), ItemDevice{1, k.board}, weapon(k.w[1])};
        open_program(rig, program);
        rig.press(b::a, 90);
        rig.presses(b::down, 2);
        rig.went({"n"}, "no weapon shop");
        rig.close_all();
        stock.clear();
    }
}

// Point 6: the Appraiser. Mistakes caught: 276 as a weapon or a neighbour (the
// panel would load what the player has not paid for), the new weapon only
// after the next move, or before its line is written.
void appraise(Rig& rig, const Picks& k) {
    auto& p = rig.p();
    rig.station("Appraise");
    set_folder(rig, {weapon(k.t), weapon(k.w[0]), weapon(kUnknown), ItemDevice{1, k.board}, weapon(kUnknown)}, {0}, k.skill);
    p.bits = 1000;
    open_program(rig, "CNOS");
    rig.press(b::a, 90); // Appraise an Item.
    rig.expect_line(Place::list, source_of(p.devices), 0, 0, "opened");
    rig.presses(b::down, 2);
    rig.expect_line(Place::list, source_of(p.devices), 0, 2, "an unidentified weapon"); // (no name, no 276 beside it)
    rig.mark();
    rig.press(b::a, 60);
    rig.expect_held(Place::list, std::nullopt, "the price");
    rig.press(b::a, 60);
    rig.expect_held(Place::list, std::nullopt, "the question");
    rig.press(b::a, 90); // yes
    check(p.bits == 700 && p.devices[2].record != kUnknown, rig.where() + "300 bits for a name");
    rig.went({"sus"}, "appraised");
    rig.named_only({std::nullopt, p.devices[2]}, "appraised");
    rig.expect_line(Place::list, source_of(p.devices), 0, 2, "the appraised weapon");
    // Too few bits.
    rig.presses(b::down, 2);
    p.bits = 299;
    rig.press(b::a, 60);
    rig.expect_held(Place::list, std::nullopt, "too few bits");
    rig.press(b::a, 90);
    rig.close_all();
}

// Point 7: the fusion. Mistakes caught: the greyed group of one skipped, a
// "none" between list and question (the panel flickers), the result with the
// record's name or the record while the five stand there, the yes / no line
// read as a row, the list's row before `groups` is counted again.
void fusion(Rig& rig, const Picks& k) {
    auto& engine = *rig.engine;
    auto& p = rig.p();
    const int r = k.w[0], one = k.w[1];
    const auto groups = [&] {
        Source out;
        for (const auto& g : fusion_groups(engine, 0)) out.push_back(weapon(g.record));
        return out;
    };
    rig.station("fusion", "STWINFONT30");
    set_folder(rig, {weapon(k.t), weapon(r), weapon(r, 2), weapon(r), weapon(r), weapon(r), weapon(one)}, {0}, k.skill);
    p.bits = fusion_fee(engine, r) - 1;
    open_program(rig, "CNOS");
    rig.press(b::down, 20);
    rig.press(b::a, 90); // Upgrade a Weapon.
    check(groups().size() == 2, rig.where() + "a group of five and a group of one");
    rig.expect_line(Place::prices, groups(), 0, 0, "the group of five");
    rig.named_only({groups()[0]}, "the group of five"); // (no empty frame before it)
    rig.press(b::down, 20);
    rig.expect_line(Place::prices, groups(), 0, 1, "the group of one");
    rig.press(b::up, 20);
    // Refused (one bit short): the record's weapon stays.
    rig.mark();
    rig.press(b::a, 60);
    rig.expect_held(Place::prices, weapon(r), "refused");
    rig.press(b::a, 60);
    rig.went({"sus"}, "refused");
    rig.expect_line(Place::prices, groups(), 0, 0, "after the refusal");
    // The question: the result, through note and choice; B, then No.
    p.bits = 9999999;
    const auto plan = fusion_plan(engine, 0, r);
    check(plan.ok() && plan.result.record == r + 1 && plan.result.value == 2, rig.where() + "five become one +2");
    const auto result = [&](const std::string& what) { rig.expect(Place::prices, {plan.result}, 0, what); };
    rig.mark();
    rig.press(b::a, 60);
    result("the five and their result");
    rig.press(b::b, 90);
    rig.no_gap("B at the question");
    rig.named_only({weapon(r), plan.result, weapon(r)}, "B at the question");
    rig.expect_line(Place::prices, groups(), 0, 0, "B at the question");
    rig.mark();
    rig.press(b::a, 60);
    rig.press(b::a, 60);
    result("yes or no");
    rig.press(b::down, 20);
    result("the cursor on No");
    rig.press(b::a, 90);
    rig.no_gap("No");
    rig.named_only({weapon(r), plan.result, weapon(r)}, "No");
    rig.expect_line(Place::prices, groups(), 0, 0, "No");
    // Yes: the result stays through its note, then the list without the group.
    rig.mark();
    rig.press(b::a, 60);
    rig.press(b::a, 60);
    rig.press(b::a, 90);
    check(p.devices.size() == 3, rig.where() + "five became one");
    rig.expect_held(Place::prices, plan.result, "\"is yours\"");
    rig.press(b::a, 60);
    rig.no_gap("done");
    rig.expect_line(Place::prices, groups(), 0, 0, "the list after the fusion");
    rig.named_only({weapon(r), plan.result, groups()[0]}, "done");
    rig.close_all();

    // Point 3: B on page 2 of the list (thirteen groups of one).
    std::vector<ItemDevice> singles{weapon(k.t)};
    for (int i = 0; i < 14; ++i) singles.push_back(weapon(k.w[std::size_t(i)]));
    set_folder(rig, singles, {0}, k.skill);
    open_program(rig, "CNOS");
    rig.press(b::down, 20);
    rig.press(b::a, 90);
    rig.mark();
    rig.press(b::right, 45);
    rig.went({"sus"}, "page 2");
    rig.press(b::down, 20);
    rig.expect_line(Place::prices, groups(), 1, 1, "page 2");
    rig.mark();
    rig.press(b::b, 120);
    rig.went({"sun"}, "B on page 2");
    rig.named_only({groups()[13]}, "B on page 2");
    rig.close_all();
}

// Point 7: the loot box. Mistakes caught: the content named before it is paid
// for, a chip's or a board's record looked up as a weapon, the last box's
// weapon beside the next question.
void loot(Rig& rig, const Picks& k) {
    auto& p = rig.p();
    rig.station("loot box", "STWINFONT30");
    set_folder(rig, {weapon(k.t)}, {0}, k.skill);
    if (p.unique == 0) p.unique = 0x0BADBEEFu;
    if (p.name.empty()) p.name = u"Tester";
    const auto content = [&](std::uint32_t n) { return loot_content(loot_roll(p.unique, p.name, n), loot_level(p)); };
    const auto box = [&](const std::function<bool(const LootContent&)>& wanted) {
        for (std::uint32_t n = 0; n < 4000; ++n)
            if (wanted(content(n))) return n;
        throw std::runtime_error("loot box: no such box");
    };
    struct Case {
        const char* what;
        std::uint32_t number;
    };
    const Case cases[] = {
        {"a weapon", box([](const LootContent& c) { return c.device && c.item.type == 0; })},
        {"a chip", box([](const LootContent& c) { return c.device && c.item.type == 3; })},
        {"a board", box([](const LootContent& c) { return c.device && c.item.type == 1; })},
        {"X-Data", box([](const LootContent& c) { return !c.device; })},
    };
    for (const auto& one : cases) {
        p.bits = 25000;
        p.xdata = 0;
        p.boxes_opened = one.number;
        const auto want = content(one.number);
        open_program(rig, "CNOS");
        rig.press(b::down, 20);
        rig.press(b::down, 20);
        rig.press(b::a, 90); // Buy a Loot Box.
        rig.press(b::a, 90); // Buy it.: the question
        rig.press(b::a, 60);
        rig.press(b::up, 20);
        rig.went({"n"}, std::string(one.what) + ": before it is open");
        rig.press(b::a, 90); // yes
        check(p.boxes_opened == one.number + 1, rig.where() + one.what + ": opened");
        const bool is = want.device && want.item.type == 0;
        const auto shown = [&](const std::string& what) {
            if (is) rig.expect(Place::prices, {want.item}, 0, what);
            else rig.expect_none(what);
        };
        shown(std::string(one.what) + ": the result");
        rig.press(b::a, 60); // Buy another one. / No. (the cursor on No)
        shown(std::string(one.what) + ": another one?");
        rig.press(b::a, 90); // No: the first page
        rig.expect_none(std::string(one.what) + ": the first page again");
        rig.went({is ? "nsn" : "n"}, one.what);
        if (is) rig.named_only({want.item}, one.what); // (no empty frame before it)
        rig.close_all();
    }
}

// The Digi-Lab's Weapon Slot (point 1). Mistake caught: an answer only for the
// status window's page, or its list taken for the Device Folder (place list).
void lab(Rig& rig, const Picks& k) {
    set_folder(rig, mixed(k), {0, 7, -1}, k.skill);
    rig.station("Digi-Lab Equip");
    open_program(rig, "LABO");
    rig.press(b::down, 30);
    rig.press(b::a, 90); // Equipment
    rig.press(b::a, 90); // Weapon Slot
    rig.expect(Place::sockets, sockets_of(rig), 0, "opened");
    rig.to_socket(1);
    rig.expect(Place::sockets, sockets_of(rig), 1, "the second socket");
    rig.mark();
    rig.press(b::a, 40);
    rig.press(b::a, 90); // Equip Weapon Unit.
    rig.expect_line(Place::sockets, source_of(rig.p().devices), 0, 0, "the candidates");
    rig.press(b::down, 20);
    rig.expect_line(Place::sockets, source_of(rig.p().devices), 0, 1, "a candidate");
    rig.press(b::b, 120);
    rig.no_gap("the candidates open and close");
    rig.expect(Place::sockets, sockets_of(rig), 1, "B: the socket again");
    rig.to_socket(0);
    rig.mark();
    rig.press(b::b, 120);
    rig.went({"sun"}, "B at the sockets");
    rig.close_all();
}

// ---------------------------------------------------------------------------
// Point 10: the same presses with and without questions. Mistake caught: an
// answer that writes (a page clamped, a cursor asked through the messenger, a
// roll of the system generator, the player's stats recalculated).
// ---------------------------------------------------------------------------
using Part = std::function<void(Rig&, const Picks&)>;
struct Group {
    const char* name;
    const char* stage;
    int players;
    bool online;
    std::vector<Part> parts;
};

std::pair<std::vector<std::uint64_t>, std::vector<std::pair<std::size_t, std::string>>> play(const std::filesystem::path& data, const Group& group,
                                                                                             int calls) {
    Rig rig;
    rig.calls = calls;
    start(rig, data, group.stage, group.players, group.online);
    const auto picks = pick(rig);
    for (const auto& part : group.parts) {
        part(rig, picks);
        rig.seal(group.online);
    }
    if (group.online) rig.engine->set_online(OnlineRules{});
    return {std::move(rig.prints), std::move(rig.stations)};
}

void both(const std::filesystem::path& data, const Group& group, int calls) {
    const auto [asked, stations] = play(data, group, calls);
    const auto silent = play(data, group, 0).first;
    std::size_t at = 0;
    while (at < asked.size() && at < silent.size() && asked[at] == silent[at]) ++at;
    std::string station = "the start";
    for (const auto& [from, name] : stations)
        if (from <= at) station = name;
    check(at == asked.size() && at == silent.size(), std::string(group.name) + ": the run with questions leaves the run without them at " +
                                                         std::to_string(at) + " of " + std::to_string(asked.size()) + " / " +
                                                         std::to_string(silent.size()) + " fingerprints (" + station + ")");
    std::cout << "  " << group.name << ": " << asked.size() << " equal fingerprints with " << calls << " questions a step and with none\n";
}

// The tick state of point 10: the engine has one only online, outside the hub
// and with every window closed (Engine::state_safe), so it is taken after the
// windows, not beside an open one.
void states(Rig& rig, const Picks& k) {
    set_folder(rig, mixed(k), {0, 7, -1}, k.skill);
    rig.station("online alone");
    open_device_folder(rig);
    rig.press(b::right, 45);
    rig.presses(b::down, 2);
    rig.expect_line(Place::list, source_of(rig.p().devices), 1, 2, "page 2");
    rig.press(b::y, 90);
    rig.expect(Place::sockets, sockets_of(rig), 0, "the sockets");
    rig.close_all();
}
} // namespace

int main(int argc, char** argv) {
    try {
        const std::string only = argc > 2 ? argv[2] : "";
        const int calls = argc > 3 ? std::max(1, std::atoi(argv[3])) : 1000;
        if (only.empty() || only == "rules") rules();
        const char* env = std::getenv("DW4_TEST_DATA");
        const std::filesystem::path data = argc > 1 ? argv[1] : env ? env : "";
        if (data.empty() || !std::filesystem::exists(data)) {
            std::cout << "weapon_row: " << checks << " checks passed, no game data, the windows skipped\n";
            return 0;
        }
        // (A tester's own switches would change the folder and the bits.)
        for (const char* name : {"DW4_CARD_RECORD", "DW4_DEVICES", "DW4_BITS", "DW4_XDATA", "DW4_BOXES", "DW4_DISKS"}) set_env(name, "");
        const std::vector<Group> groups{
            {"folder", "dng101b1", 1, false, {folder, give, quick, sockets}},
            {"shops",
             "stagml12",
             1,
             false,
             {bank, sell, [](Rig& rig, const Picks& k) { buy(rig, k, "WPU", 6, "weapon shop"); },
              [](Rig& rig, const Picks& k) { buy(rig, k, "JUNK", 9, "junk shop"); }, other_shops, appraise, fusion, loot, lab}},
            {"couch", "dng101b1", 2, false, {couch}},
            {"states", "dng101b1", 1, true, {states}},
        };
        bool known = only.empty() || only == "rules";
        for (const auto& group : groups) {
            if (!only.empty() && only != group.name) continue;
            known = true;
            both(data, group, calls);
        }
        check(known, "no part \"" + only + "\"");
        if (only.empty()) {
            // Point 1: every window that shows weapons showed one. Mistake
            // caught: a window whose answer was never written (the default is
            // none), or a script that never reached it.
            for (const char* window : {"Device Folder", "item menu", "Give", "START Weapon Slot", "Equip list", "quick equip", "Digi-Lab Equip",
                                       "bank deposit", "bank withdraw", "sell list", "weapon shop", "junk shop", "Appraise", "fusion", "loot box",
                                       "player 2's Device Folder", "player 2's Weapon Slot"})
                check(totals.covered.contains(window), std::string(window) + ": its weapon was shown at least once");
            check(totals.moves >= 50, "the text comparison saw " + std::to_string(totals.moves) + " moved cursors");
        }
        std::cout << "weapon_row: " << checks << " checks passed (" << totals.steps << " steps, " << totals.settled << " settled, " << totals.held
                  << " held, " << totals.moves << " moved cursors)\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "weapon_row FAILED: " << error.what() << '\n';
        return 1;
    }
}
