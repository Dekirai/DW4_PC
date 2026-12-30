// The lobby fast travel (0.3.2): the places, when they are open, the arrival
// points and the two ways to a place. The window is subwnd_travel.cpp.
//
// The places' spots were chosen on the stages' own collision: a floor under
// the whole cylinder, no wall at it, off every mat but the places' signs,
// 10 from the keepers and 6 from each other, with a free way between the
// four. The keepers' positions are the start scripts' GENERATE lines.
#include "dw4/engine/lobby_travel.hpp"
#include "dw4/engine/security_hole.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/sim_format.hpp"
#include "dw4/sim_math.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <memory>

namespace dw4::engine::travel {
namespace {
using ModelRam = ModelCtrlManager::ModelRam;

struct PartRow {
    const char* stage;
    const char* title;
    int entry; // the arrival point whose script lets the player stand there
};
constexpr std::array<PartRow, kParts> kPartRows{{
    {"stagML11", "Terminal Area", 1},
    {"stagML12", "Central Area", 0},
    {"stagML13", "Shop Area", 0},
}};
bool same_stage(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
}

// ---- The story's rules (the start and mat scripts').
constexpr int kPhase3 = 3;       // the story's phase 3: the gates and the quests are shut
constexpr int kJunkOpen = 321;   // the barrier to the Junk Shop is gone
constexpr int kGatesShut = 409;  // the gates' mats do nothing
constexpr int kRoomShut = 424;   // the Commander Room's gate does nothing

bool here(const Engine& engine, Part part) { return part_of(engine.stage_name()) == part; }
bool living(const Engine& engine, std::string_view name, int index) {
    if (const auto* models = engine.get<ModelCtrlManager>())
        for (const auto& ram : models->rams())
            if (ram->index == index && ram->generated && ram->info_name == name) return true;
    return false;
}
bool always(const Engine&) { return true; }
// A rescued Digi-Elf with a quest: in his own part he stands there or not,
// from another one his flag says so. (In phase 3 the disc still generates
// him; his quest is shut.)
bool quest(const Engine& engine, Part part, int elf, int flag) {
    if (engine.flag_on(kPhase3)) return false;
    return here(engine, part) ? living(engine, "n_digilfm", elf) : engine.flag_on(flag);
}
// Prince Mamemon waits in the Central Area for each of his talks (392 to
// 396), then in the Shop Area.
bool prince_central(const Engine& engine) {
    if (here(engine, Part::central)) return living(engine, "n_prmame", 0);
    for (int flag = 392; flag <= 396; ++flag)
        if (!engine.flag_on(flag)) return true;
    return false;
}
bool prince_shops(const Engine& engine) {
    if (!engine.flag_on(kJunkOpen)) return false; // (he stands behind the barrier)
    return here(engine, Part::shops) ? living(engine, "n_prmame", 0) : engine.flag_on(396);
}
bool emergency_gate(const Engine& engine) {
    const auto* sys = engine.get<GameSystem>();
    return sys && sys->gate_stage_name && !sys->gate_stage_name->empty() && *sys->gate_stage_name != "GateOff" &&
           !engine.flag_on(kPhase3) && !engine.flag_on(kGatesShut);
}

// ---- The places. An id stands in state files: never reuse one. The first
// spot faces the keeper (or the gate); the others stand behind, or beside
// where the ground is wide enough.
constexpr std::array<Place, 27> kPlaces{{
    {0, Part::terminal, "Outside World Gate", {{{{8, 20, -78}, 180}, {{14, 20, -78}, 180}, {{20, 20, -79}, 180}, {{26, 20, -81}, 180}}}, always},
    {1, Part::terminal, "Commander Room Gate", {{{{8, 20, -3}, 0}, {{2, 20, -2}, 0}, {{14, 20, -2}, 0}, {{20, 20, -2}, 0}}},
     [](const Engine& e) { return !e.flag_on(kRoomShut); }},
    {2, Part::terminal, "Heal Circle", {{{{110, 10, -76.5f}, 180}, {{104, 10, -76.5f}, 180}, {{98, 10, -76.5f}, 180}, {{92, 10, -76.5f}, 180}}}, always},
    {3, Part::terminal, "Emergency Gate", {{{{158, 50, 72}, 180}, {{164, 50, 72}, 180}, {{170, 50, 72}, 180}, {{176, 50, 72}, 180}}}, emergency_gate},
    {4, Part::terminal, "Call Keeper", {{{{262.9f, 40, 57.1f}, 135}, {{255.8f, 40, 57.1f}, 135}, {{262.9f, 40, 64.2f}, 135}, {{255.8f, 40, 64.2f}, 135}}}, always},
    // (The Digi-Elves with quests stand at the dead ends of their bays and
    // look at the wall 10 away: the player comes from the other side.)
    {5, Part::terminal, "Quest: Barbarian Cave", {{{{220, 40, -90}, -90}, {{226, 40, -95}, -90}, {{226, 40, -85}, -90}, {{230, 40, -90}, -90}}},
     [](const Engine& e) { return quest(e, Part::terminal, 1, 89); }},
    {6, Part::terminal, "Quest: Undead Yard", {{{{220, 40, -130}, -90}, {{226, 40, -135}, -90}, {{226, 40, -125}, -90}, {{230, 40, -130}, -90}}},
     [](const Engine& e) { return quest(e, Part::terminal, 2, 90); }},
    {7, Part::terminal, "Quest: Forbidden Shrine", {{{{260, 40, -90}, 90}, {{254, 40, -95}, 90}, {{254, 40, -85}, 90}, {{250, 40, -90}, 90}}},
     [](const Engine& e) { return quest(e, Part::terminal, 3, 91); }},
    {8, Part::terminal, "Quest: Captive Dungeon", {{{{260, 40, -130}, 90}, {{254, 40, -135}, 90}, {{254, 40, -125}, 90}, {{250, 40, -130}, 90}}},
     [](const Engine& e) { return quest(e, Part::terminal, 4, 92); }},

    {20, Part::central, "Save Keeper", {{{{-120, 40, -40}, -90}, {{-114, 40, -40}, -90}, {{-108, 40, -40}, -90}, {{-102, 40, -40}, -90}}}, always},
    {21, Part::central, "Bank Keeper", {{{{-240, 40, 80}, 180}, {{-240, 40, 86}, 180}, {{-240, 40, 92}, 180}, {{-240, 40, 98}, 180}}}, always},
    {22, Part::central, "Digi-Lab", {{{{-403.9f, 50, 105.1f}, -135}, {{-398, 50, 111}, -135}, {{-392, 50, 117}, -135}, {{-386.5f, 50, 113}, -135}}}, always},
    {23, Part::central, "X-Data Keeper", {{{{-360, 40, -40}, 90}, {{-366, 40, -40}, 90}, {{-372, 40, -40}, 90}, {{-378, 40, -40}, 90}}}, always},
    {24, Part::central, "Card Keeper", {{{{-240, 40, -160}, 0}, {{-240, 40, -166}, 0}, {{-240, 40, -172}, 0}, {{-240, 40, -178}, 0}}}, always},
    {25, Part::central, "Appraisal Keeper",
     {{{{-212.9f, 40, 232.9f}, -45}, {{-205.8f, 40, 232.9f}, -45}, {{-212.9f, 40, 225.8f}, -45}, {{-205.8f, 40, 225.8f}, -45}}}, always},
    {26, Part::central, "Quest: Trader Hall", {{{{-130, 40, -410}, 180}, {{-130, 40, -404}, 180}, {{-130, 40, -398}, 180}, {{-130, 40, -392}, 180}}},
     [](const Engine& e) { return quest(e, Part::central, 7, 93); }},
    {27, Part::central, "Quest: Dungeon of Doom", {{{{-160, 40, -380}, -90}, {{-154, 40, -380}, -90}, {{-148, 40, -380}, -90}, {{-142, 40, -380}, -90}}},
     [](const Engine& e) { return quest(e, Part::central, 8, 94); }},
    {28, Part::central, "Quest: Item Road", {{{{-240, 40, -300}, 180}, {{-240, 40, -294}, 180}, {{-240, 40, -288}, 180}, {{-240, 40, -282}, 180}}},
     [](const Engine& e) { return quest(e, Part::central, 9, 95); }},
    {29, Part::central, "Quest: Cursed Dungeon", {{{{-280, 40, -270}, -90}, {{-274, 40, -273}, -90}, {{-274, 40, -267}, -90}, {{-268, 40, -270}, -90}}},
     [](const Engine& e) { return quest(e, Part::central, 10, 96); }},
    {30, Part::central, "Prince Mamemon", {{{{-170, 40, 300}, 0}, {{-170, 40, 294}, 0}, {{-170, 40, 288}, 0}, {{-170, 40, 282}, 0}}}, prince_central},

    {40, Part::shops, "Weapon Shop", {{{{-50, 40, 260}, 90}, {{-56, 40, 260}, 90}, {{-62, 40, 260}, 90}, {{-68, 40, 260}, 90}}}, always},
    {41, Part::shops, "Armor Shop", {{{{60, 40, 370}, 180}, {{60, 40, 376}, 180}, {{60, 40, 382}, 180}, {{60, 40, 388}, 180}}}, always},
    {42, Part::shops, "Chip Shop", {{{{170, 40, 260}, -90}, {{176, 40, 260}, -90}, {{182, 40, 260}, -90}, {{188, 40, 260}, -90}}}, always},
    {43, Part::shops, "Disk Shop", {{{{60, 40, 150}, 0}, {{60, 40, 144}, 0}, {{60, 40, 138}, 0}, {{60, 40, 132}, 0}}}, always},
    {44, Part::shops, "Bank Keeper", {{{{184.9f, 40, 135.1f}, 135}, {{177.8f, 40, 135.1f}, 135}, {{184.9f, 40, 142.2f}, 135}, {{177.8f, 40, 142.2f}, 135}}}, always},
    {45, Part::shops, "Junk Shop", {{{{400.4f, 70, 292.1f}, 135}, {{396, 70, 296.5f}, 135}, {{391.7f, 70, 300.8f}, 135}, {{387.4f, 70, 305.1f}, 135}}},
     [](const Engine& e) { return e.flag_on(kJunkOpen); }},
    {46, Part::shops, "Prince Mamemon", {{{{285, 70, 270}, 90}, {{280, 70, 264}, 90}, {{280, 70, 276}, 90}, {{275, 70, 270}, 90}}}, prince_shops},
}};

// ---- The way there.
constexpr float kDegrees = 0.0174533f;   // the model control's
constexpr float kNearFloor = 0.5f;       // a spot's height to its floor (/tp's rule)
constexpr float kPersonal = 6.0f;        // nobody else's middle nearer than this to a spot
constexpr float kPlayersApart = 4.0f;    // two players of one jump
constexpr std::array<float, 3> kBack{0.0f, 2.0f, 4.0f}; // taken: this far back from the spot

Vec3f ahead(float yaw) { return {dw4::sim::sin(yaw * kDegrees), 0.0f, dw4::sim::cos(yaw * kDegrees)}; }
float flat2(const Vec3f& a, const Vec3f& b) { return (a.x - b.x) * (a.x - b.x) + (a.z - b.z) * (a.z - b.z); }

// Ground the own story may still shut, where nobody is placed and nobody
// leaves from: the emergency consoles' corridor (its flag 336 stays on when
// the player walks out of it, so the place counts), the part of the Junk Shop
// behind its barrier.
bool corridor(Part part, const Vec3f& at) { return part == Part::central && at.x > 180.0f && at.z > -450.0f && at.z < -230.0f; }
bool shut(const Engine& engine, Part part, const Vec3f& at) {
    return corridor(part, at) || (part == Part::shops && at.x > 200.0f && at.y > 55.0f && !engine.flag_on(kJunkOpen));
}

const ModelRam* player(const Engine& engine, int slot) {
    const auto* models = engine.get<ModelCtrlManager>();
    const auto* ram = models && slot >= 0 && slot < 4 ? models->player(slot) : nullptr;
    return ram && ram->generated && ram->node ? ram : nullptr;
}
bool ready(const Engine& engine, const ModelRam& ram) {
    return ram.control_enabled && ram.on_ground && (ram.seq_name == "SQ_WAIT" || ram.seq_name == "SQ_WALK") &&
           !engine.own_scene_running(ram.index);
}
// Who goes: the opener first (he gets the first spot), then the others.
std::vector<const ModelRam*> party(const Engine& engine, int opener) {
    std::vector<const ModelRam*> out;
    if (const auto* first = player(engine, opener)) out.push_back(first);
    if constexpr (kEverybodyTravels)
        for (int slot = 0; slot < 4; ++slot)
            if (const auto* ram = slot != opener ? player(engine, slot) : nullptr) out.push_back(ram);
    return out;
}
bool all_ready(const Engine& engine, const std::vector<const ModelRam*>& who) {
    return !who.empty() && std::all_of(who.begin(), who.end(), [&](const ModelRam* ram) { return ready(engine, *ram); });
}
Vec3f stands(const ModelRam& ram) {
    const auto& m = ram.node->matrix;
    return {m(3, 0), m(3, 1), m(3, 2)};
}
// One of them stands in the consoles' corridor: nobody leaves from there, and
// nobody is taken out of it either.
bool in_corridor(Part part, const std::vector<const ModelRam*>& who) {
    return std::any_of(who.begin(), who.end(), [&](const ModelRam* ram) { return corridor(part, stands(*ram)); });
}
// A scene, a warp, a gate's prompt or a load is under way.
bool under_way(Engine& engine) { return engine.demo().running() != 0 || engine.pending_stage() || engine.loading(); }

void refuse(Engine& engine, int slot) {
    Packet sound;
    sound.strings.emplace_back("CURSOR_NG");
    const Engine::OriginScope own(engine, Engine::own_window_origin(slot));
    engine.messenger().send(engine, "SOUND", std::nullopt, -1, "PLAY", sound);
}

// Somebody of the lobby, or a player who stays, stands there.
bool taken(const Engine& engine, const std::vector<const ModelRam*>& who, const Vec3f& at) {
    const auto* models = engine.get<ModelCtrlManager>();
    if (!models) return false;
    for (const auto& ram : models->rams()) {
        if (!ram->generated || !ram->node || !(ram->is_player || ram->info_name.starts_with("n_"))) continue;
        if (ram->is_player && std::find(who.begin(), who.end(), ram.get()) != who.end()) continue;
        const Vec3f where = stands(*ram);
        if (flat2(where, at) < kPersonal * kPersonal && std::abs(where.y - at.y) < 20.0f) return true;
    }
    return false;
}
struct Seats {
    const Engine& engine;
    const std::vector<const ModelRam*>& who;
    std::vector<Spot> spots; // one per player of `who`, in its order
    // Takes `spot` on its floor for the next player; false when it is not free.
    bool take(const Spot& spot, float step) {
        const auto floor = engine.standing_floor(who[spots.size()]->index, spot.position, step, true);
        if (!floor) return false;
        const Vec3f at{spot.position.x, *floor, spot.position.z};
        if (taken(engine, who, at)) return false;
        for (const auto& other : spots)
            if (flat2(other.position, at) < kPlayersApart * kPlayersApart) return false;
        spots.push_back({at, spot.yaw});
        return true;
    }
    bool done() const { return spots.size() == who.size(); }
};

// A place of this part: each player his spot, or a little behind it, or
// another spot of the place while somebody of the lobby walks by there.
bool seat_at(const Place& place, Seats& seats) {
    while (!seats.done()) {
        const auto& spot = place.spots[std::min(seats.spots.size(), place.spots.size() - 1)];
        const Vec3f to = ahead(spot.yaw);
        if (!std::any_of(kBack.begin(), kBack.end(), [&](float back) { return seats.take({spot.position - to * back, spot.yaw}, kNearFloor); }) &&
            !std::any_of(place.spots.begin(), place.spots.end(), [&](const Spot& other) { return seats.take(other, kNearFloor); }))
            return false;
    }
    return true;
}

// Beside a friend's figure: behind it, at its sides, before it, at the
// stage's own spacing and with no wall on the way out from it. (The rules of
// Engine::place_next_to, but for a place another machine told: never the
// figure's own spot unasked, and never a gate's mat, on which it may stand.)
bool seat_beside(const Spot& figure, Seats& seats) {
    const auto& at = figure.position;
    for (const float v : {at.x, at.y, at.z, figure.yaw})
        if (!std::isfinite(v) || std::abs(v) > 100000.0f) return false;
    const Vec3f f = ahead(figure.yaw);
    const float d = seats.engine.join_spacing();
    for (const Vec3f& way : {Vec3f{-f.x, 0, -f.z}, Vec3f{-f.z, 0, f.x}, Vec3f{f.z, 0, -f.x}, f}) {
        if (seats.done()) break;
        // (A wall or a gap half way ends the way, as it ends a walk.)
        const int slot = seats.who[seats.spots.size()]->index;
        if (!seats.engine.standing_floor(slot, at + way * (0.5f * d), 0.5f * d, true)) continue;
        seats.take({at + way * d, figure.yaw}, 0.5f * d);
    }
    return seats.done();
}

DemoRecord order(std::string category, std::optional<std::string> name, int index, std::string command,
                 std::optional<std::string> argument = std::nullopt, std::int64_t delay = 0) {
    DemoRecord record;
    record.category = std::move(category);
    record.name = std::move(name);
    record.index = index;
    record.command = std::move(command);
    record.argument = std::move(argument);
    record.delay_frames = delay;
    return record;
}

// The keepers' signs, the floor mats matf*, that a player at `at` stands on
// (as MATCTRL asks, `wider` this much wider), one bit each.
std::uint32_t signs(const std::vector<MatCtrlManager::MatBox>& mats, const Vec3f& at, float wider = 0.0f) {
    std::uint32_t on = 0, bit = 1;
    for (const auto& mat : mats) {
        if (!mat.name.starts_with("matf")) continue;
        if (at.x >= mat.min.x - wider && at.x <= mat.max.x + wider && at.y >= mat.min.y - wider && at.y <= mat.max.y + wider &&
            at.z >= mat.min.z - wider && at.z <= mat.max.z + wider)
            on |= bit;
        bit <<= 1;
    }
    return on;
}

// Ground of this part off every sign, to wait there in the dark: before the
// part's natural entry, else at a place without a sign. Empty: none is free.
std::vector<Spot> off_signs(Engine& engine, const std::vector<const ModelRam*>& who, const std::vector<MatCtrlManager::MatBox>& mats) {
    const auto part = part_of(engine.stage_name());
    const auto* points = engine.get<PlayerPointManager>();
    if (!part || !points) return {};
    const auto off = [&](const std::vector<Spot>& spots) {
        return std::none_of(spots.begin(), spots.end(), [&](const Spot& spot) { return signs(mats, spot.position, 1.0f) != 0; });
    };
    std::vector<Spot> entry;
    for (const auto* ram : who) {
        const auto point = points->point_matrix(kPartRows[std::size_t(*part)].entry, ram->index);
        if (!point) break;
        const Vec3f at{(*point)(3, 0), (*point)(3, 1), (*point)(3, 2)};
        const auto floor = engine.standing_floor(ram->index, at, 10.0f, true);
        if (!floor) break;
        entry.push_back({{at.x, *floor, at.z}, 0});
    }
    if (entry.size() == who.size() && off(entry)) return entry;
    for (const auto& place : places()) {
        if (place.part != *part) continue;
        Seats seats{engine, who, {}};
        if (seat_at(place, seats) && off(seats.spots)) return seats.spots;
    }
    return {};
}

// The disc's own warp (its pits': black, MOVETRANS, SETBOXCAMERA, light).
// Records only, so a save state and a tick state in the middle of it go on.
//
// From sign to sign there is a stop on the way. Each player has one arrow, one
// panel and one text line for all signs, and on foot the old sign is left
// before the next one is reached. In one step MATCTRL would run both signs'
// scripts in the order of its list: the old one closes what the new one just
// opened, or the arrow, still there, opens again over the old keeper (the
// script gives it a place only when it makes a new one). So the players leave
// the old sign first, still in the dark; two steps later the arrows are taken
// away and the players stand on the new one.
void jump(Engine& engine, const std::vector<const ModelRam*>& who, const std::vector<Spot>& spots) {
    std::vector<MatCtrlManager::MatBox> mats;
    if (const auto* manager = engine.get<MatCtrlManager>()) mats = manager->mat_boxes();
    std::vector<Spot> aside;
    for (std::size_t i = 0; i < who.size() && aside.empty(); ++i) {
        const auto from = signs(mats, stands(*who[i])), to = signs(mats, spots[i].position);
        if (from && to && from != to) aside = off_signs(engine, who, mats);
    }
    const std::int64_t stop = aside.empty() ? 0 : 2;

    auto work = std::make_unique<DemoWork>();
    auto& r = work->records;
    r.push_back(order("STAGECTL", std::nullopt, -1, "PADINPUT", "DISABLE"));
    r.push_back(order("MODELCTRL", "i_fadewn01", 0, "GENERATE", "SQ_BLOUT30"));
    for (const int type : {1, 2}) { // DMchkSD: until it runs, then until it is over
        r.push_back(order("MODELCTRL", "i_fadewn01", 0, "ISSEQNAME", "SQ_BLOUT30"));
        r.back().type = type;
    }
    const auto move = [&](const std::vector<Spot>& to, std::int64_t delay) {
        for (std::size_t i = 0; i < who.size(); ++i) {
            const auto& at = to[i].position;
            r.push_back(order("PLAYER", who[i]->info_name, who[i]->index, "MOVETRANS",
                              dw4::sim::vector_text(at.x, at.y, at.z) + "/" + dw4::sim::vector_text(0, to[i].yaw, 0), delay));
        }
    };
    if (!aside.empty()) {
        move(aside, 0);
        // (Arrow 4 is a lone player's, else each has his slot's. Nothing here
        // waits for one: a record that asks a model which is gone never ends.)
        for (int arrow = 0; arrow <= 4; ++arrow)
            if (living(engine, "i_pointcur", arrow) &&
                (arrow == 4 || std::any_of(who.begin(), who.end(), [&](const ModelRam* ram) { return ram->index == arrow; })))
                r.push_back(order("MODELCTRL", "i_pointcur", arrow, "REMOVE", std::nullopt, stop));
    }
    move(spots, stop);
    r.push_back(order("CAMERA", std::nullopt, -1, "SETBOXCAMERA", std::nullopt, stop));
    r.push_back(order("MODELCTRL", "i_fadewn01", 0, "SQ_BLIN30", std::nullopt, stop + 10));
    r.push_back(order("STAGECTL", std::nullopt, -1, "PADINPUT", "ENABLE", stop + 25));
    engine.demo().start(std::move(work));
}
} // namespace

const char* part_stage(Part part) { return part < Part::count ? kPartRows[std::size_t(part)].stage : ""; }
const char* part_title(Part part) { return part < Part::count ? kPartRows[std::size_t(part)].title : ""; }

std::optional<Part> part_of(std::string_view stage) {
    for (std::size_t i = 0; i < kParts; ++i)
        if (same_stage(stage, kPartRows[i].stage)) return Part(i);
    return std::nullopt;
}

std::span<const Place> places() { return kPlaces; }

const Place* place_of(int point) {
    if (!is_point(point)) return nullptr;
    for (const auto& place : places())
        if (kFirstPoint + place.id == point) return &place;
    return nullptr;
}

std::vector<const Place*> open_places(const Engine& engine, Part part) {
    std::vector<const Place*> out;
    for (const auto& place : places())
        if (place.part == part && (!place.open || place.open(engine))) out.push_back(&place);
    return out;
}

std::optional<Mat4> point_matrix(std::string_view stage, int point, int player) {
    const auto* place = place_of(point);
    if (!place || part_of(stage) != place->part || player < 0 || std::size_t(player) >= place->spots.size()) return std::nullopt;
    const auto& spot = place->spots[std::size_t(player)];
    const Vec3f z = ahead(spot.yaw); // (a pure turn about Y, as the disc's points)
    Mat4 m = translation(spot.position.x, spot.position.y, spot.position.z);
    m(0, 0) = z.z;
    m(0, 2) = -z.x;
    m(2, 0) = z.x;
    m(2, 2) = z.z;
    return m;
}

int script_point(std::string_view stage, int point) {
    const auto part = part_of(stage);
    return part && is_point(point) ? kPartRows[std::size_t(*part)].entry : point;
}

bool press(Engine& engine, int slot) {
    // The host logs travel permission with the step. Without it, only
    // the mandatory online lobby service can handle this button.
    const bool forms_only = !engine.travel_allowed();
    if (forms_only && (!engine.online().enabled || !hole::lobby_available(engine))) return false;
    if (!offered() || under_way(engine) || !engine.messenger().count("SUBWND", std::nullopt, -1)) return false;
    const auto* opener = player(engine, slot);
    if (!opener || !ready(engine, *opener)) return false;
    // A quick panel of any player keeps it shut, as it does START's window.
    Packet panel;
    engine.messenger().send(engine, "NDMWPANEL", std::nullopt, -1, "ISRUN", panel);
    const auto part = part_of(engine.stage_name());
    const auto who = party(engine, slot);
    if (panel.boolean(0) || !part || in_corridor(*part, who) || !all_ready(engine, who)) {
        refuse(engine, slot);
        return true;
    }
    Packet window;
    window.ints.push_back(slot);
    window.strings.emplace_back(forms_only ? hole::kLobbyProgramName : kProgramName);
    engine.messenger().send(engine, "SUBWND", std::nullopt, 0, "GENERATE", window);
    return true;
}

Answer would_open(Engine& engine, int slot) {
    const auto* opener = player(engine, slot);
    const auto part = part_of(engine.stage_name());
    if (!opener || !part || under_way(engine)) return Answer::busy;
    const auto* models = engine.get<ModelCtrlManager>();
    const auto* windows = engine.get<SubWindowManager>();
    if (!models || !windows || windows->window_open()) return Answer::busy;
    for (const auto& ram : models->rams())
        if (ram->is_player && ram->generated && ram->panel_open) return Answer::busy;
    const auto who = party(engine, slot);
    if (!all_ready(engine, who)) return Answer::busy;
    return in_corridor(*part, who) ? Answer::closed : Answer::opens;
}

void leave(Engine& engine, int slot, int choice) {
    const auto part = part_of(engine.stage_name());
    const auto* place = place_of(choice);
    const bool challenge = choice >= timed::kFirstChoice && choice <= timed::kFirstChoice + 8;
    if (!part || (!challenge && !place && choice < kFigure)) return;
    // (What closed the window may lead away already: the Gate Disk, a move
    // the server ordered.)
    if (under_way(engine) || engine.online_shared()) return;
    const auto who = party(engine, slot);
    if (!all_ready(engine, who) || in_corridor(*part, who) || (place && place->open && !place->open(engine))) {
        refuse(engine, slot);
        return;
    }
    // (Either way's records switch the pads off, but the first of them runs in
    // the next step, and the players come after the windows in this one: START
    // pressed right now would open the status window over the trip.)
    if (challenge) {
        engine.timed_choice(choice);
        return;
    }
    if (place && place->part != *part) {
        engine.set_pad_input_enabled(false);
        engine.lobby_depart(part_stage(place->part), choice);
        return;
    }
    Seats seats{engine, who, {}};
    bool free = false;
    if (place) {
        free = seat_at(*place, seats);
    } else if (auto* link = engine.travel_players(); link && std::size_t(choice - kFigure) < link->rows.size()) {
        const auto& row = link->rows[std::size_t(choice - kFigure)];
        free = row.reachable && row.same_part && !shut(engine, *part, row.at.position) && seat_beside(row.at, seats);
        // (The window that would say so is gone.)
        if (!free) {
            DW4_HOST_HEAP_SCOPE();
            link->missed = row.name;
        }
    }
    if (!free) {
        refuse(engine, slot);
        return;
    }
    engine.set_pad_input_enabled(false);
    jump(engine, who, seats.spots);
}

} // namespace dw4::engine::travel
