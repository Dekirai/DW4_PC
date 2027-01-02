#pragma once

#include "dw4/engine/math.hpp"
#include "dw4/engine/online.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace dw4::engine {
class Engine;
class StateArchive;

struct BitCapsule {
    std::string stage;
    Vec3f position{};
    int bits{}, exp{};
    std::string digimon;
};

namespace timed {

enum class Kind : std::uint8_t { none, finals, weekly };
enum class Phase : std::uint8_t { idle, departing, intro, fight, won, rest, returning, summary };
enum class Mark : std::uint8_t { none, control, won, failed, invalid };
// A dungeon's own trigger runs the entrance scene and sets up the fight.
// The three Daemon visits are one boss in the result.
struct Arena {
    std::string_view stage, name, model;
    std::string_view mat{};
    int start_flag{}, record{}, count{1};
};
inline constexpr std::array<Arena, 15> story{{
    {"dng101b2", "Blossomon", "e_blosso", "matg08", 300},
    {"dng102b3", "Mammothmon", "e_mammos", "matg11"},
    {"stagbs01", "Apokarimon", "f_apocaly", {}, 0, 106},
    {"dng204b2", "SkullGreymon", "e_skulgrey", "matg12", 301},
    {"dng205b3", "Scorpiomon", "e_anomalo", "matg15"},
    {"stagbs02", "MaloMyotismon", "f_belvam", {}, 0, 205},
    {"dng307b2", "ShogunGekomon", "e_tonogeko", "matg10"},
    {"dng308b3", "Mecha Rogue 04", "e_mecha4", "matg19", 0, 0, 3},
    {"dng309b4", "Diaboromon", "e_diabolo", "matg24"},
    {"stagbs03", "Lucemon", "f_luce", {}, 0, 298},
    {"dng411b3", "Mecha Rogue 05", "e_mecha5", "matg23", 303},
    {"dng412b4", "LordKnightmon", "e_ldknight", "matg21"},
    {"stagbs04", "Daemon", "f_devl1", {}, 0, 360},
    {"stagbs05", "Daemon", "f_devl21", {}, 0, 363},
    {"stagbs06", "Daemon", "f_devl3", {}, 0, 366},
}};
inline constexpr std::array<int, 6> finals{2, 5, 9, 12, 13, 14};
// The relay alone can launch one private, unranked arena. Course 101
// corresponds to story[0]. The public Boss Rush course IDs stay 1 and 2.
inline constexpr int kFirstPractice = 101;
constexpr bool practice_course(int course) {
    return course >= kFirstPractice && course < kFirstPractice + int(story.size());
}
inline constexpr std::array<int, 4> caps{26, 55, 90, 125};
constexpr int weekly_max(int difficulty) { return difficulty == 3 ? caps.back() : 99; }
bool ultimate_unlocked(const Engine& engine);
bool weekly_unlocked(const Engine& engine, int difficulty);
inline constexpr int kFirstChoice = 800; // separate from arrival points and the Players page
inline constexpr int kRetrySolo = kFirstChoice + 9; // local Fast Travel command, never sent on the wire
int solo_retry(const Engine& engine); // the matching normal solo entry, or -1
inline constexpr std::uint16_t kRest = 480, kLeave = 120;
constexpr std::uint64_t milliseconds(std::uint32_t ticks) { return (std::uint64_t(ticks) * 1001 + 30) / 60; }
const char* title(Kind, int course);

struct Rules {
    Kind kind{};
    std::uint8_t course{}, difficulty{}, cap{}, players{};
    std::uint32_t id{}, week{}, seed{}, enemies{};
    bool valid() const;
    bool operator==(const Rules&) const = default;
    bool practice() const { return kind == Kind::finals && practice_course(course); }
    std::size_t visits() const { return kind == Kind::weekly || practice() ? 1 : course == 2 ? story.size() : finals.size(); }
    int bosses() const { return kind == Kind::weekly || practice() ? 0 : int(visits()) - 2; }
    const Arena& arena(std::size_t i) const {
        if (practice()) return story.at(i ? story.size() : std::size_t(course - kFirstPractice));
        return story.at(course == 2 ? i : std::size_t(finals.at(i)));
    }
    bool one_life() const { return kind == Kind::weekly && (course == 3 || course == 4); }
    int goal_flag() const;
    std::string_view first() const;
    bool accepts(std::string_view stage) const;
    bool goal(std::string_view stage) const;
};

// Only the offline snapshot may carry this block. In a shared game it stays
// on the local link, outside every donor checkpoint and every rollback.
struct Home {
    std::map<int, std::uint8_t> flags, folder;
    std::map<int, int> counters;
    std::array<BitCapsule, 4> capsules;
    std::array<std::optional<PersonalSession>, 4> personal;
    std::optional<std::string> gate;
    int point{}, difficulty{};
};

struct State {
    Rules rules;
    Phase phase{};
    std::uint8_t index{}, won{}, fallen{};
    std::uint16_t falls{}, wait{};
    std::array<std::uint32_t, story.size()> ticks{};
    std::array<std::uint16_t, 4> leave{};
    std::optional<Home> home;
    bool invalid{}, cleared{}, placed{};
    std::uint8_t defeats{};
    bool active() const { return phase != Phase::idle && phase != Phase::summary; }
    bool practice() const { return active() && rules.practice(); }
    bool competitive() const { return active() && !rules.practice(); }
    bool finals() const { return active() && rules.kind == Kind::finals; }
    bool summary() const { return phase == Phase::summary; }
    std::uint32_t total() const;
};

// Input and display on one machine only. The session consumes the selected
// action after a confirmed step. Never read while simulating a shared visit.
struct Lobby {
    Rules weekly, offer;
    std::uint8_t notice{}, action{};
    Kind kind{};
    std::uint32_t id{};
    bool leading{}; // only the machine that requested a party start
    std::uint32_t week_minutes{}, offer_seconds{}; // display only, supplied by the session
};

void archive(StateArchive& a, State& run);
} // namespace timed
} // namespace dw4::engine
