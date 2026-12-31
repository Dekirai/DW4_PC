#pragma once

// The offline farm lives in the machine profile, outside character records.
// The same menu reads the online farm, but never changes that copy locally.
#include <algorithm>
#include <array>
#include <cstdint>
#include <ctime>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game::farm {
using Stamp = std::int64_t;
struct Pen {
    int level{}, energy{}, route{};
    Stamp until{};
};
struct Board {
    Stamp revision{}, now{}, kills{};
    int food = 4, crystals{}, tier{};
    std::array<Pen, 4> pens{};
    std::string notice;
};
struct Row {
    std::string label, action;
    int pen{};
};
inline constexpr std::array eggs{0, 50, 150, 300};
inline constexpr std::array names{"Agumon", "Veemon", "Guilmon", "Dorumon"};
inline constexpr std::array routes{"Home", "Berry Grove", "Crystal Mine"};

inline bool apply(Board& b, int i, std::string_view action) {
    if (i < 0 || i >= 4 || b.now <= 0 || b.kills < eggs[i]) return false;
    auto& p = b.pens[i];
    if (action == "hatch" && p.level == 0) {
        p = {1, 3};
    } else if (action == "feed" && p.level && !p.route && b.food && p.energy < 3) {
        --b.food;
        p.energy = 3;
    } else if ((action == "grove" || action == "mine") && p.level && !p.route) {
        const int cost = action == "grove" ? 1 : 2;
        if (p.energy < cost || (cost == 2 && p.energy == 2 && b.food == 0)) return false;
        p.energy -= cost;
        p.route = cost;
        p.until = b.now + (10 - b.tier) * (cost == 1 ? 30 : 120);
    } else if (action == "collect" && p.route && b.now >= p.until) {
        if (p.route == 1) b.food = std::min(9999, b.food + 2 + p.level / 3);
        else b.crystals = std::min(9999, b.crystals + 3 + p.level / 2);
        p.level = std::min(10, p.level + 1);
        p.route = 0;
        p.until = 0;
    } else if (action == "upgrade" && i == 0 && b.tier < 3 && b.crystals >= 10 * (b.tier + 1)) {
        b.crystals -= 10 * ++b.tier;
    } else return false;
    ++b.revision;
    return true;
}

inline std::vector<Row> rows(const Board& b) {
    using std::to_string;
    std::vector<Row> out;
    auto add = [&](std::string label, std::string action = {}, int pen = 0) {
        out.push_back({std::move(label), std::move(action), pen});
    };
    add("Farm LV " + to_string(b.tier + 1) + "   Food " + to_string(b.food) + "   Crystals " + to_string(b.crystals));
    if (b.tier < 3) {
        const int price = 10 * (b.tier + 1);
        add("Faster expeditions - " + to_string(price) + " crystals", b.crystals >= price ? "upgrade" : "");
    }
    for (int i = 0; i < 4; ++i) {
        const auto& p = b.pens[i];
        const std::string name = names[i];
        if (b.kills < eggs[i]) {
            add(name + (i == 3 ? " rare egg" : " egg") + " - defeat " + to_string(eggs[i] - b.kills) + " more enemies");
        } else if (!p.level) {
            add("Hatch " + name + " Digi-Egg", "hatch", i);
        } else {
            add(name + "   LV " + to_string(p.level) + "   Energy " + to_string(p.energy) + "/3");
            if (p.route) {
                if (b.now >= p.until) add(std::string("Collect from ") + routes[p.route], "collect", i);
                else add(std::string(routes[p.route]) + " - " + to_string((p.until - b.now + 59) / 60) + " min left");
            } else {
                if (p.energy < 3 && b.food) add("Feed " + name + " (1 food)", "feed", i);
                if (p.energy) add("Berry Grove - " + to_string((10 - b.tier) * 30) + "s / 1 energy", "grove", i);
                if (p.energy >= 2 && (p.energy > 2 || b.food)) add("Crystal Mine - " + to_string(20 - b.tier * 2) + " min / 2 energy", "mine", i);
            }
        }
    }
    return out;
}

// These keys belong only to the local profile. No farm key is a reportable online statistic.
template<class Profile> Board offline(const Profile& profile) {
    Board b;
    b.now = std::time(nullptr);
    b.kills = std::max<Stamp>(0, profile.stat("kills"));
    auto get = [&](const std::string& key, int max) {
        return int(std::clamp<Stamp>(profile.stat("farm_" + key), 0, max));
    };
    if (!get("saved", 1)) return b;
    b.food = get("food", 9999);
    b.crystals = get("crystals", 9999);
    b.tier = get("tier", 3);
    for (int i = 0; i < 4; ++i) {
        auto n = std::to_string(i);
        auto& p = b.pens[i];
        p.level = get("level" + n, 10);
        p.energy = get("energy" + n, 3);
        p.route = get("route" + n, 2);
        p.until = std::clamp<Stamp>(profile.stat("farm_until" + n), 0, b.now + 1200);
    }
    return b;
}
template<class Tracker> void act(Tracker& tracker, const Row& row) {
    auto b = offline(tracker.profile());
    if (!apply(b, row.pen, row.action)) return;
    auto& s = tracker.profile().stats;
    s["farm_saved"] = 1;
    s["farm_food"] = b.food;
    s["farm_crystals"] = b.crystals;
    s["farm_tier"] = b.tier;
    for (int i = 0; i < 4; ++i) {
        auto n = std::to_string(i);
        const auto& p = b.pens[i];
        s["farm_level" + n] = p.level;
        s["farm_energy" + n] = p.energy;
        s["farm_route" + n] = p.route;
        s["farm_until" + n] = p.until;
    }
    tracker.touch();
}
} // namespace dw4::game::farm
