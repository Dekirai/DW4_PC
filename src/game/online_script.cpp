#include "online_script.hpp"
#include "dw4/sim_math.hpp"

#include "test_path.hpp"

#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/pad.hpp"
#include "dw4/state_scope.hpp"

#include <algorithm>
#include <cctype>
#include <bit>
#include <chrono>
#include <cstdlib>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>

namespace dw4::game {

namespace {

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return text;
}

std::uint32_t parse_buttons(const std::string& text, std::uint32_t& push) {
    namespace b = dw4::pad_button;
    namespace d = dw4::pad_direction;
    std::uint32_t bits = 0;
    push = 0;
    std::stringstream parts(text);
    for (std::string part; std::getline(parts, part, '+');) {
        if (part == "A") bits |= b::a;
        else if (part == "B") bits |= b::b;
        else if (part == "X") bits |= b::x;
        else if (part == "Y") bits |= b::y;
        else if (part == "START") bits |= b::start;
        else if (part == "Z") bits |= b::z;
        else if (part == "L") bits |= b::l;
        else if (part == "R") bits |= b::r;
        else if (part == "UP") bits |= b::up, push |= d::positive_y;
        else if (part == "DOWN") bits |= b::down, push |= d::negative_y;
        else if (part == "LEFT") bits |= b::left, push |= d::negative_x;
        else if (part == "RIGHT") bits |= b::right, push |= d::positive_x;
    }
    return bits;
}

float flat(const engine::Vec3f& a, const engine::Vec3f& b) { return dw4::sim::hypot(a.x - b.x, a.z - b.z); }

engine::Vec3f position(const engine::ModelCtrlManager::ModelRam& m) {
    return {m.node->matrix(3, 0), m.node->matrix(3, 1), m.node->matrix(3, 2)};
}

const engine::ModelCtrlManager::ModelRam* own_player(engine::Engine& engine, int slot) {
    const auto* models = engine.get<engine::ModelCtrlManager>();
    const auto* p = models ? models->player(slot) : nullptr;
    return p && p->node ? p : nullptr;
}

bool defeated(engine::Engine& engine, int slot) {
    const auto* sys = engine.get<engine::GameSystem>();
    if (!own_player(engine, slot)) return true;
    return sys && sys->players[std::size_t(slot & 3)].hp <= 0;
}

// The weapons, Cores and Boards in this member's Device Folder.
int equipment_held(engine::Engine& engine, int slot) {
    const auto* sys = engine.get<engine::GameSystem>();
    if (!sys) return 0;
    const auto& devices = sys->players[std::size_t(slot & 3)].devices;
    return int(std::count_if(devices.begin(), devices.end(), [](const engine::ItemDevice& d) { return d.type <= 2; }));
}

bool playing(engine::Engine& engine, const OnlineScriptFacts& facts) {
    return engine.presenting() && !engine.loading() && (facts.mode == "solo" || facts.mode == "sealed" || facts.mode == "offline");
}

} // namespace

namespace {
// The UTF-8 characters of a line (a lead byte and its continuation bytes).
std::vector<std::string> utf8_chars(std::string_view text) {
    std::vector<std::string> out;
    for (const char c : text) {
        if ((static_cast<unsigned char>(c) & 0xc0) == 0x80 && !out.empty()) out.back() += c;
        else out.emplace_back(1, c);
    }
    return out;
}
} // namespace

int OnlineScript::type_frames(std::string_view line) { return 1 + kTypeEvery * (int(utf8_chars(line).size()) + 1); }

OnlineScript::TypeKey OnlineScript::type_key(std::string_view line, int step_frame) {
    TypeKey key;
    const auto chars = utf8_chars(line);
    const int n = int(chars.size());
    if (step_frame == 1) key.open = true;
    else if (step_frame > 1 && (step_frame - 1) % kTypeEvery == 0 && (step_frame - 1) / kTypeEvery <= n + 1) {
        const int i = (step_frame - 1) / kTypeEvery - 1;
        if (i < n) key.text = chars[std::size_t(i)];
        else key.enter = true;
    }
    return key;
}

bool OnlineScript::known_action(std::string_view name) {
    static constexpr std::string_view names[] = {"campaign", "errand", "idle", "talk",   "gate",   "goto", "route", "follow", "mat",
                                                 "explore",  "fight",  "wander", "die", "hold", "press", "mash", "giveup", "disk", "log",
                                                 "menu",     "browse", "talkto", "shot", "depart", "remove", "report", "chat",
                                                 "type",     "party",    "setflag",  "goalong", "cancelgo", "closeoffer", "testhook", "goback", "shop",
                                                 "loot",     "f1"};
    return std::find(std::begin(names), std::end(names), name) != std::end(names);
}

bool OnlineScript::known_condition(std::string_view key) {
    static constexpr std::string_view names[] = {"stage", "present", "frames",  "dead",   "alive",    "control",     "mode",
                                                 "slot",  "sealed",  "time",    "epoch",  "answered", "hp",          "prompt",
                                                 "asking", "asked",  "partnerdead", "apart", "near", "stagechange", "level",
                                                 "menu",  "menus",   "talking", "scenes", "lost", "enemy", "ghosts",
                                                 "figures", "members", "offers", "notices", "go", "offerstage", "goback", "follow", "waited",
                                                 "window", "found", "xdata", "form"};
    if (key.starts_with("onmat:") || key.starts_with("onme:") || key.starts_with("offme:")) return key.find(':') + 1 < key.size();
    if (key.starts_with("flag:")) return key.size() > 5 && key.find_first_not_of("0123456789", 5) == std::string_view::npos;
    if (key.starts_with("roomflag:")) return key.size() > 9 && key.find_first_not_of("0123456789", 9) == std::string_view::npos;
    if (key.starts_with("key:")) return key.size() > 4 && key.find_first_not_of("0123456789", 4) == std::string_view::npos;
    if (key == "difficulty") return true;
    return std::find(std::begin(names), std::end(names), key) != std::end(names);
}

bool OnlineScript::load(const std::filesystem::path& file, std::string& error) {
    std::ifstream in(file);
    if (!in) {
        error = "cannot read " + file.string();
        return false;
    }
    int number = 0;
    for (std::string line; std::getline(in, line);) {
        ++number;
        // A comment starts with '#' at the line's start or after a blank (a
        // model's "#N" belongs to its name: talk:n_digilfm#1).
        for (std::size_t at = 0; at < line.size(); ++at)
            if (line[at] == '#' && (at == 0 || line[at - 1] == ' ' || line[at - 1] == '\t')) {
                line.resize(at);
                break;
            }
        std::istringstream words(line);
        Step step;
        step.line = number;
        if (!(words >> step.action)) continue;
        if (!known_action(step.action)) {
            error = file.string() + ":" + std::to_string(number) + ": unknown action " + step.action;
            steps_.clear();
            return false;
        }
        if (step.action == "shot") {
            // One name of A-Z a-z 0-9 _ (a file name), no conditions.
            std::string name;
            words >> name;
            if (name.empty() || !std::all_of(name.begin(), name.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; })) {
                error = file.string() + ":" + std::to_string(number) + ": shot needs a name of A-Z a-z 0-9 _";
                steps_.clear();
                return false;
            }
            step.args = {name};
            steps_.push_back(std::move(step));
            continue;
        }
        if (step.action == "log" || step.action == "chat" || step.action == "type") {
            // The rest of the line is the text (no conditions).
            std::string text;
            std::getline(words, text);
            text.erase(0, text.find_first_not_of(" \t"));
            while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.pop_back();
            step.args = {text};
            steps_.push_back(std::move(step));
            continue;
        }
        if (step.action == "f1") {
            // A row and its choice, no conditions.
            std::string row, choice;
            words >> row >> choice;
            if (!(row == "loading" && (choice == "original" || choice == "fast")) && !(row == "preset" && (choice == "original" || choice == "modernized"))) {
                error = file.string() + ":" + std::to_string(number) + ": f1 takes loading original|fast or preset original|modernized";
                steps_.clear();
                return false;
            }
            step.args = {row, choice};
            steps_.push_back(std::move(step));
            continue;
        }
        bool until = false, fail = false;
        for (std::string word; words >> word;) {
            if (word == "until") {
                until = true;
                fail = false;
                step.until.emplace_back();
                continue;
            }
            if (word == "fail") {
                fail = true;
                continue;
            }
            if (!until && !fail) {
                step.args.push_back(word);
                continue;
            }
            if (word == "or" && !fail) {
                // Another group: the step ends when every condition of one group holds.
                step.until.emplace_back();
                continue;
            }
            std::stringstream conditions(word);
            for (std::string text; std::getline(conditions, text, ',');) {
                if (text.empty()) continue;
                Condition c;
                const auto at = text.find_first_of("=<>");
                c.key = text.substr(0, at);
                if (at != std::string::npos) {
                    std::size_t end = at + 1;
                    if (end < text.size() && text[end] == '=') ++end;
                    c.op = text.substr(at, end - at);
                    c.text = text.substr(end);
                    c.value = std::atof(c.text.c_str());
                }
                if (!known_condition(c.key)) {
                    error = file.string() + ":" + std::to_string(number) + ": unknown condition " + c.key;
                    steps_.clear();
                    return false;
                }
                (fail ? step.fail : step.until.back()).push_back(c);
            }
        }
        std::erase_if(step.until, [](const auto& group) { return group.empty(); });
        steps_.push_back(std::move(step));
    }
    if (steps_.empty()) error = file.string() + " has no steps";
    return !steps_.empty();
}

bool OnlineScript::holds(engine::Engine& engine, const OnlineScriptFacts& facts, const Condition& c) const {
    const auto* models = engine.get<engine::ModelCtrlManager>();
    const auto* me = own_player(engine, facts.own_slot);
    auto compare = [&](double v) {
        if (c.op == "=" || c.op == "==") return v == c.value;
        if (c.op == ">=") return v >= c.value;
        if (c.op == "<=") return v <= c.value;
        if (c.op == ">") return v > c.value;
        if (c.op == "<") return v < c.value;
        return false;
    };
    auto others = [&](auto&& each) {
        for (int s = 0; s < 4; ++s)
            if (s != facts.own_slot && (facts.present & (1u << s))) each(s, models ? models->player(s) : nullptr);
    };
    if (c.key == "stage") return playing(engine, facts) && lower(engine.stage_name()) == lower(c.text);
    if (c.key == "offers") return compare(facts.offers);
    if (c.key == "notices") return compare(facts.notices);
    if (c.key == "go") return facts.go == c.text;
    if (c.key == "follow") return facts.follow == c.text;
    if (c.key == "offerstage") return lower(facts.offer_stage) == lower(c.text);
    if (c.key == "goback") return compare(facts.go_back ? 1 : 0);
    if (c.key == "stagechange") return lower(engine.stage_name()) != step_stage_;
    if (c.key.rfind("flag:", 0) == 0) {
        const auto found = engine.flags().find(std::atoi(c.key.c_str() + 5));
        return compare(found != engine.flags().end() ? found->second : 0);
    }
    if (c.key.rfind("key:", 0) == 0) {
        // (Round G-core: the engine's key item N, the common flag folder; absent counts as 0.)
        const auto* sys = engine.get<engine::GameSystem>();
        if (!sys) return compare(0);
        const auto found = sys->flag_folder.find(std::atoi(c.key.c_str() + 4));
        return compare(found != sys->flag_folder.end() ? found->second : 0);
    }
    if (c.key == "difficulty") {
        const auto* sys = engine.get<engine::GameSystem>();
        return compare(sys ? sys->difficulty : 0);
    }
    if (c.key.rfind("roomflag:", 0) == 0) {
        const auto flag = std::size_t(std::atoi(c.key.c_str() + 9));
        return compare(facts.room_story && flag < facts.room_story->flags.size() ? facts.room_story->flags[flag] : 0);
    }
    if (c.key == "present") return compare(std::popcount(unsigned(facts.present)));
    if (c.key == "ghosts") return compare(facts.ghosts);
    if (c.key == "figures") return compare(facts.figures);
    if (c.key == "members") return compare(facts.members); // (W10d: the host sees a waiting arrival's seat)
    if (c.key == "frames") return compare(step_frames_);
    if (c.key == "dead") return playing(engine, facts) && defeated(engine, facts.own_slot);
    if (c.key == "alive") return playing(engine, facts) && !defeated(engine, facts.own_slot);
    if (c.key == "control")
        return playing(engine, facts) && me && me->control_enabled && me->seq_name.rfind("SQ_DEMO", 0) != 0 &&
               engine.demo().running_for(facts.own_slot) == 0;
    // Own windows and scenes (docs/SEAMLESS.md 5.3): this member's status
    // window, how many present members have theirs open, this member's own
    // scene (an NPC talk or a map recorder), how many have one, the HP this
    // member lost since the step began.
    if (c.key == "menu") return compare(engine.own_window_open(facts.own_slot) ? 1 : 0);
    // The original shared window (a hub stage's status window or a shop: the
    // program that pauses the stage; online only in a hub's solo instance).
    if (c.key == "window") {
        const auto* windows = engine.get<engine::SubWindowManager>();
        return compare(windows && windows->shared_window_open() ? 1 : 0);
    }
    if (c.key == "talking") return compare(engine.own_scene_running(facts.own_slot) ? 1 : 0);
    if (c.key == "menus" || c.key == "scenes") {
        int n = 0;
        for (int s = 0; s < 4; ++s)
            if ((facts.present & (1u << s)) && (c.key == "menus" ? engine.own_window_open(s) : engine.own_scene_running(s))) ++n;
        return compare(n);
    }
    if (c.key == "enemy") {
        // The nearest living enemy is within the distance (enemy<N).
        if (!me || !models) return false;
        for (const auto& e : models->rams())
            if (e->generated && e->node && e->category == "ENEMY" && e->hp > 0 && flat(position(*e), position(*me)) < c.value) return true;
        return false;
    }
    if (c.key == "lost") {
        const auto* sys = engine.get<engine::GameSystem>();
        return playing(engine, facts) && sys && compare(step_hp_ - sys->players[std::size_t(facts.own_slot & 3)].hp);
    }
    if (c.key == "mode") return facts.mode == c.text;
    if (c.key == "slot") return compare(facts.own_slot);
    if (c.key == "sealed") return compare(sealed_ticks_);
    if (c.key == "time") return compare(std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count());
    if (c.key == "waited") return compare(std::chrono::duration<double>(std::chrono::steady_clock::now() - step_wall_).count());
    if (c.key == "epoch")
        return compare(std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count());
    if (c.key == "answered") return compare(answers_);
    if (c.key == "hp") {
        const auto* sys = engine.get<engine::GameSystem>();
        return playing(engine, facts) && compare(me && sys ? sys->players[std::size_t(facts.own_slot & 3)].hp : 0);
    }
    if (c.key == "level" || c.key == "form") {
        // Check the local character even when a join moves it to a different seat.
        const auto* sys = engine.get<engine::GameSystem>();
        if (!playing(engine, facts) || !sys) return false;
        const auto& stats = sys->players[std::size_t(facts.own_slot & 3)].stats;
        return compare(c.key == "form" ? stats.species : stats.level);
    }
    if (c.key == "found") return playing(engine, facts) && compare(equipment_held(engine, facts.own_slot) - step_equipment_);
    if (c.key == "xdata") {
        const auto* sys = engine.get<engine::GameSystem>();
        return playing(engine, facts) && sys && compare(sys->players[std::size_t(facts.own_slot & 3)].xdata);
    }
    if (c.key == "prompt") return compare(engine.exit_prompt().active ? 1 : 0);
    if (c.key == "asking") return compare(engine.exit_prompt().active ? engine.exit_prompt().asking : -1);
    if (c.key.rfind("onmat:", 0) == 0) {
        const auto* mats = engine.get<engine::MatCtrlManager>();
        const std::uint32_t on = mats ? mats->players_on(c.key.substr(6)) : 0;
        return playing(engine, facts) && compare(std::popcount(on & facts.present));
    }
    if (c.key.rfind("onme:", 0) == 0 || c.key.rfind("offme:", 0) == 0) {
        const bool want_on = c.key[1] == 'n';
        const auto* mats = engine.get<engine::MatCtrlManager>();
        const std::uint32_t on = mats ? mats->players_on(c.key.substr(c.key.find(':') + 1)) : 0;
        return playing(engine, facts) && ((on & (1u << facts.own_slot)) != 0) == want_on;
    }
    if (c.key == "asked") {
        const auto& prompt = engine.exit_prompt();
        return prompt.active && prompt.asking == facts.own_slot;
    }
    if (c.key == "partnerdead") {
        bool any = false, all = true;
        others([&](int, const engine::ModelCtrlManager::ModelRam* p) {
            any = true;
            all = all && (!p || !p->node);
        });
        return playing(engine, facts) && any && all;
    }
    if (c.key == "apart" || c.key == "near") {
        if (!me) return false;
        bool all_far = true, any_near = false, any = false;
        others([&](int, const engine::ModelCtrlManager::ModelRam* p) {
            if (!p || !p->node) return;
            any = true;
            const float d = flat(position(*me), position(*p));
            all_far = all_far && d > c.value;
            any_near = any_near || d < c.value;
        });
        return c.key == "apart" ? any && all_far : any_near;
    }
    std::printf("online-script: unknown condition %s\n", c.key.c_str());
    return false;
}

float WalkDetour::update(float x, float z, int frame) {
    ended_ = false;
    const bool walked_on = frame - last_ <= 30; // (else: it did something else meanwhile)
    last_ = frame;
    if (turn_ != 0) {
        if (walked_on && frame < until_) return turn_;
        turn_ = 0;
        ended_ = true;
        at_x_ = x, at_z_ = z, since_ = frame;
        return 0;
    }
    if (!walked_on || dw4::sim::hypot(x - at_x_, z - at_z_) > kStuckRange) {
        at_x_ = x, at_z_ = z, since_ = frame;
        return 0;
    }
    if (frame - since_ < kStuckFrames) return 0;
    if (dw4::sim::hypot(x - held_x_, z - held_z_) > 40.0f) tries_ = 0;
    held_x_ = x, held_z_ = z;
    static constexpr float kTurns[] = {90, -90, 135, -135, 180};
    turn_ = kTurns[tries_ % 5];
    until_ = frame + 45 + 30 * std::min(tries_, 5);
    ++tries_;
    return turn_;
}

bool walk_meets_exit(std::span<const engine::MatCtrlManager::MatBox> mats, float x0, float z0, float x1, float z1) {
    constexpr float kMargin = 8.0f;
    for (int i = 0; i <= 8; ++i) {
        const float x = x0 + (x1 - x0) * float(i) / 8, z = z0 + (z1 - z0) * float(i) / 8;
        for (const auto& mat : mats)
            if (x > mat.min.x - kMargin && x < mat.max.x + kMargin && z > mat.min.z - kMargin && z < mat.max.z + kMargin) return true;
    }
    return false;
}

bool OnlineScript::walk_to(engine::Engine& engine, const engine::ModelCtrlManager::ModelRam& player, float x, float z, float close, int frame,
                           Output& out, bool direct, bool detours) {
    const engine::Vec3f me = position(player);
    const engine::Vec3f goal{x, me.y, z};
    if (flat(me, goal) <= close) return true;
    if (direct) {
        out.walk = true;
        out.x = x;
        out.z = z;
        out.reach = 4.0f;
        return false;
    }
    // A route over the stage collision (as SEEK mat: in game_main), replanned
    // when the goal moves, every three seconds or when it is used up (no way at
    // all is not looked for again before that: such a search takes a second).
    if (auto* hitland = engine.get<engine::HitLandManager>();
        hitland && flat(goal, me) > 20.0f && (flat(goal, route_goal_) > 15.0f || frame - route_frame_ > 180 ||
                                       (route_next_ >= route_.size() && !route_.empty()))) {
        const WithoutLimitCircle without_limit(*hitland);
        route_ = find_walk_path(hitland->world(), me, goal, hitland->delivery_flags(player.info_name, player.index));
        route_next_ = 0;
        route_goal_ = goal;
        route_frame_ = frame;
    }
    while (route_next_ < route_.size() && flat(route_[route_next_], me) < 5.0f) ++route_next_;
    out.walk = true;
    out.x = x;
    out.z = z;
    out.reach = 4.0f;
    if (flat(goal, me) > 20.0f && route_next_ < route_.size()) {
        out.x = route_[route_next_].x;
        out.z = route_[route_next_].z;
    }
    if (!detours) return false;
    const float turn = detour_.update(me.x, me.z, frame);
    if (detour_.ended()) route_frame_ = -100000; // (the next frame plans from here)
    if (const float dx = out.x - me.x, dz = out.z - me.z, d = dw4::sim::hypot(dx, dz); turn != 0 && d > 0.0f) {
        const float angle = turn * 0.0174533f, s = dw4::sim::sin(angle), c = dw4::sim::cos(angle);
        const float to_x = me.x + (dx * c - dz * s) / d * 30.0f, to_z = me.z + (dx * s + dz * c) / d * 30.0f;
        const auto* mats = engine.get<engine::MatCtrlManager>();
        if (!mats || !walk_meets_exit(mats->mat_boxes(), me.x, me.z, to_x, to_z)) out.x = to_x, out.z = to_z;
    }
    return false;
}

void OnlineScript::trace_prompt(engine::Engine& engine, const OnlineScriptFacts& facts) {
    const auto& prompt = engine.exit_prompt();
    char line[200];
    std::snprintf(line, sizeof line, "active=%d owner=%d asking=%d yes=%x stays=%x to=%s", prompt.active ? 1 : 0, prompt.owner, prompt.asking,
                  unsigned(prompt.yes), unsigned(prompt.stays), prompt.stage.c_str());
    if (line != traced_prompt_) {
        traced_prompt_ = line;
        std::printf("online-script: prompt %s (frame %d, slot %d, tick %u)\n", line, facts.frame, facts.own_slot, facts.tick);
        std::fflush(stdout);
    }
}

OnlineScript::Output OnlineScript::act(engine::Engine& engine, const OnlineScriptFacts& facts, const Step& step) {
    Output out;
    auto* models = engine.get<engine::ModelCtrlManager>();
    const auto* me = own_player(engine, facts.own_slot);
    const int frame = facts.frame;
    auto arg = [&](std::size_t i, float fallback = 0) { return i < step.args.size() ? float(std::atof(step.args[i].c_str())) : fallback; };
    const bool control = me && me->control_enabled && me->seq_name.rfind("SQ_DEMO", 0) != 0;
    // The nearest living enemy (within r of (cx, cz) when r > 0).
    auto nearest_enemy = [&](float cx, float cz, float r) -> const engine::ModelCtrlManager::ModelRam* {
        if (!models || !me) return nullptr;
        const engine::ModelCtrlManager::ModelRam* best = nullptr;
        float best_d = 1e30f;
        for (const auto& e : models->rams()) {
            if (!e->generated || !e->node || e->category != "ENEMY" || e->hp <= 0) continue;
            const auto at = position(*e);
            if (r > 0 && dw4::sim::hypot(at.x - cx, at.z - cz) > r) continue;
            const float d = flat(at, position(*me));
            if (d < best_d) best_d = d, best = e.get();
        }
        return best;
    };
    if (step.action == "campaign" || step.action == "errand") {
        // (errand: the campaign bot's step ACTION in STAGE, by default the
        // stage the step began in; campaign: its own objectives.)
        if (!campaign_) campaign_ = std::make_unique<CampaignBot>();
        campaign_->set_card_place(card_place_);
        if (step.action == "errand") campaign_->set_errand(step.args.size() > 1 ? step.args[1] : step_stage_, step.args.empty() ? "" : step.args[0]);
        else campaign_->set_errand("", "");
        const auto c = campaign_->update(engine, models ? models->player(0) : nullptr, frame);
        out.buttons = c.buttons;
        out.walk = c.walk;
        out.x = c.x;
        out.z = c.z;
        out.reach = c.reach;
        return out;
    }
    if (step.action == "goback") {
        // Round I1b (19.30.7 step 4): B on the held GO barrier, once its line offers it.
        if (!departed_ && facts.go_back) {
            out.go_back = true;
            departed_ = true;
            std::printf("online-script: goback (frame %d)\n", facts.frame);
            std::fflush(stdout);
        }
        return out;
    }
    if (step.action == "testhook") {
        // Round I1b's scenario hooks (development builds): once per step.
        // "mat NAME": the value is the mat's letter << 8 | its number (matz02:
        // 'z' << 8 | 2), asked only while this member's player has control.
        const bool mat = step.args.size() > 1 && step.args[0] == "mat" && step.args[1].size() >= 5 && step.args[1].compare(0, 3, "mat") == 0;
        if (!departed_ && !step.args.empty() && (step.args[0] == "defeat" || step.args[0] == "busy" || (mat && control))) {
            out.test_hook = step.args[0] == "defeat" ? 1 : step.args[0] == "busy" ? 2 : 3;
            out.test_value = mat ? (int(static_cast<unsigned char>(step.args[1][3])) << 8) | (std::atoi(step.args[1].c_str() + 4) & 0xFF)
                                 : step.args.size() > 1 ? std::atoi(step.args[1].c_str()) : 0;
            departed_ = true;
            std::printf("online-script: testhook %s %d (frame %d)\n", step.args[0].c_str(), out.test_value, facts.frame);
            std::fflush(stdout);
        }
        return out;
    }
    if (step.action == "goalong" && !step.args.empty() && step.args[0] == "closed") {
        if (!departed_ && facts.closing_offer != 0 && facts.go == "none") {
            out.go_along_raw = facts.closing_offer;
            departed_ = true;
            std::printf("online-script: goalong closed offer %u (frame %d)\n", unsigned(facts.closing_offer), facts.frame);
            std::fflush(stdout);
        }
        return out;
    }
    if (step.action == "goalong" || step.action == "cancelgo" || step.action == "closeoffer") {
        // Round I1b (19.30.6): the box's A / Cancel / B, once per step.
        if (!departed_ && step.action == "goalong" && facts.newest_offer != 0 && facts.go == "none" && facts.go_ready) {
            out.go_along = facts.newest_offer;
            if (!step.args.empty()) {
                out.go_along = 0;
                for (const auto& [id, stage] : facts.open_offers)
                    if (lower(stage) == lower(step.args[0])) {
                        out.go_along = id;
                        break;
                    }
            }
            departed_ = out.go_along != 0;
        } else if (!departed_ && step.action == "cancelgo" && facts.go != "none") {
            out.go_cancel = true;
            departed_ = true;
        } else if (!departed_ && step.action == "closeoffer" && facts.newest_offer != 0) {
            out.go_close = facts.newest_offer;
            departed_ = true;
        }
        if (out.go_along || out.go_cancel || out.go_close) {
            std::printf("online-script: %s offer %u (frame %d)\n", step.action.c_str(), unsigned(facts.newest_offer), facts.frame);
            std::fflush(stdout);
        }
        return out;
    }
    if (step.action == "idle" || !playing(engine, facts)) return out;
    if (step.action == "talk") {
        // Talk windows and messages of this member: A now and then while its
        // player has no control.
        if (!me || !me->control_enabled || me->seq_name.rfind("SQ_DEMO", 0) == 0)
            if (frame % 40 < 3) out.buttons = dw4::pad_button::a;
        return out;
    }
    if (step.action == "gate") {
        // A lobby gate (the original's area menu, not the exit port): onto the
        // mat, then N times down in the menu and A.
        if (!me) return out;
        const bool menu = !me->control_enabled || me->seq_name.rfind("SQ_DEMO", 0) == 0;
        if (!menu) {
            menu_at_ = -1;
            const auto* mats = engine.get<engine::MatCtrlManager>();
            if (const auto centre = mats && !step.args.empty() ? mats->mat_centre(step.args[0]) : std::nullopt)
                walk_to(engine, *me, centre->x, centre->z, 2.0f, frame, out, flat(*centre, position(*me)) < 120.0f);
            return out;
        }
        if (menu_at_ < 0) menu_at_ = frame;
        const int t = frame - menu_at_, downs = int(arg(1));
        if (t >= 40 && t < 40 + 20 * downs && (t - 40) % 20 < 3) out.buttons = dw4::pad_button::down;
        else if (t >= 50 + 20 * downs && t < 53 + 20 * downs) out.buttons = dw4::pad_button::a;
        return out;
    }
    if (step.action == "hold" || step.action == "press") {
        out.buttons = parse_buttons(step.args.empty() ? std::string() : step.args[0], out.push);
        return out;
    }
    if (step.action == "mash") {
        // TR4: down on every other frame (a jump again as soon as the player lands: X).
        const auto buttons = parse_buttons(step.args.empty() ? std::string() : step.args[0], out.push);
        if (step_frames_ % 2 == 0) out.buttons = buttons;
        else out.push = 0;
        return out;
    }
    if (step.action == "menu") {
        // The status window (START, docs/SEAMLESS.md 5.3): opened while this
        // member has control and none is open; "menu close" leaves it (B
        // now and then until it is closed). In a hub stage (its solo
        // instance) START opens the original shared window instead of an own
        // one: that counts as open too, so START is not pressed again (which
        // would close it); its condition there is window=1, not menu=1.
        const auto* windows = engine.get<engine::SubWindowManager>();
        const bool open = engine.own_window_open(facts.own_slot) || (windows && windows->shared_window_open());
        const bool close = !step.args.empty() && step.args[0] == "close";
        if (close) {
            if (open && frame % 30 < 3) out.buttons = dw4::pad_button::b;
        } else if (!open && me && me->control_enabled && frame % 30 < 3) {
            out.buttons = dw4::pad_button::start;
        }
        return out;
    }
    if (step.action == "browse") {
        // Inside the status window: the pages one after the other (DOWN
        // moves to the next, A opens it, B leaves it again), a press every 90
        // frames from the 60th on (a page is open before its B, so the window
        // itself never closes). A hub stage's shared window counts (menu).
        const auto* windows = engine.get<engine::SubWindowManager>();
        if (!(engine.own_window_open(facts.own_slot) || (windows && windows->shared_window_open())) || step_frames_ < 60) return out;
        static constexpr std::uint32_t kCycle[] = {dw4::pad_button::down, dw4::pad_button::a, dw4::pad_button::b};
        const int beat = (step_frames_ - 60) / 90, phase = (step_frames_ - 60) % 90;
        if (phase < 3) out.buttons = kCycle[std::size_t(beat % 3)];
        return out;
    }
    if (step.action == "talkto") {
        // An NPC or a map recorder (MODEL or MODEL#INDEX): walk up to it, face
        // it and press A; then A now and then while this member's own scene
        // (the talk) runs, to page through its messages.
        if (engine.own_scene_running(facts.own_slot)) {
            if (frame % 40 < 3) out.buttons = dw4::pad_button::a;
            return out;
        }
        if (!me || !models || step.args.empty()) return out;
        std::string name = step.args[0];
        int index = 0;
        if (const auto hash = name.find('#'); hash != std::string::npos) {
            index = std::atoi(name.c_str() + hash + 1);
            name.resize(hash);
        }
        const engine::ModelCtrlManager::ModelRam* target = nullptr;
        for (const auto& m : models->rams())
            if (m->info_name == name && m->index == index && m->generated && m->node) target = m.get();
        if (!target || !control) return out;
        const auto at = position(*target);
        if (flat(at, position(*me)) > 12.0f) {
            // On the way: an enemy within 15 units is struck first.
            if (const auto* enemy = nearest_enemy(position(*me).x, position(*me).z, 15.0f)) {
                const auto e = position(*enemy);
                if (flat(e, position(*me)) > 10.0f) walk_to(engine, *me, e.x, e.z, 10.0f, frame, out);
                if (frame % 20 < 3) out.buttons |= dw4::pad_button::a;
                return out;
            }
            walk_to(engine, *me, at.x, at.z, 6.0f, frame, out);
            return out;
        }
        // Close (as the campaign's "talk:", campaign.cpp): A's talk check lies
        // ahead of the player, so from inside the model's body it passes over
        // it. A only while 2..7 off the model facing it (within 30 degrees);
        // nearer, or turned away close by, back off to 10 off it on the side
        // it came from (past a map recorder in its alcove there is a wall:
        // backing off away from the model kept a member stuck there) and walk
        // up again; else up to it, the stick toward it turning the player.
        const auto here = position(*me);
        if (!talk_from_set_) {
            talk_from_ = here;
            talk_from_set_ = true;
        }
        const auto& pm = me->node->matrix;
        const float fx = pm(2, 0), fz = pm(2, 2), fl = dw4::sim::hypot(fx, fz);
        const float d = flat(at, here);
        const float toward = fl > 0.0f && d > 0.0f ? (fx * (at.x - here.x) + fz * (at.z - here.z)) / (fl * d) : -1.0f;
        if (d < 2.0f || (toward < 0.0f && d < 9.0f)) {
            float ax = talk_from_.x - at.x, az = talk_from_.z - at.z, al = dw4::sim::hypot(ax, az);
            if (al < 4.0f) ax = here.x - at.x, az = here.z - at.z, al = dw4::sim::hypot(ax, az);
            if (al < 0.5f) ax = fl > 0.0f ? -fx : 1.0f, az = fl > 0.0f ? -fz : 0.0f, al = fl > 0.0f ? fl : 1.0f;
            walk_to(engine, *me, at.x + ax / al * 10.0f, at.z + az / al * 10.0f, 1.0f, frame, out, true);
        } else if (toward > 0.87f && d <= 7.0f) {
            if (frame % 20 < 3) out.buttons = dw4::pad_button::a;
        } else {
            out.walk = true;
            out.x = at.x;
            out.z = at.z;
            out.reach = 0.0f;
            if (toward > 0.87f && frame % 20 < 3) out.buttons = dw4::pad_button::a;
        }
        return out;
    }
    if (step.action == "depart") {
        // depart STAGE [POINT]: a departure as an exit's records end it
        // (PLAYERPOINT SETGENERATEPOS, then STAGECTL NEXTSTAGE, delivered in
        // the next step), posted once, for a member that plays its stage
        // group alone (round I1a's W9: a guest's way into stagML02 without
        // walking the Fortress, whose enemies the test characters do not
        // survive). It changes the engine outside the pads, so only
        // development builds take it, and never with another member present.
#ifdef DW4_ONLINE_DEV
        if (!departed_ && control && !step.args.empty() && std::popcount(unsigned(facts.present)) == 1 && !engine.pending_stage()) {
            departed_ = true;
            out.write = [stage = step.args[0], point = step.args.size() > 1 ? std::atoi(step.args[1].c_str()) : 0](engine::Engine& engine) {
                DW4_ENGINE_WRITE(engine); // (the packets are the state's: built in the entry)
                engine::Packet at;
                at.ints.push_back(point);
                engine.messenger().post(engine.time() + engine::kFrameNs, "PLAYERPOINT", std::nullopt, -1, "SETGENERATEPOS", std::move(at));
                engine::Packet next;
                next.strings.emplace_back(stage);
                engine.messenger().post(engine.time() + engine::kFrameNs, "STAGECTL", std::nullopt, -1, "NEXTSTAGE", std::move(next));
            };
            std::printf("online-script: depart %s point %s (frame %d)\n", step.args[0].c_str(), step.args.size() > 1 ? step.args[1].c_str() : "0",
                        facts.frame);
            std::fflush(stdout);
        }
#endif
        return out;
    }
    if (step.action == "shop") {
        // shop PROGRAM: the shop window PROGRAM (CNOS: the Appraisal Keeper)
        // for this member's player, as the shopkeeper's talk opens it
        // (SUBWND GENERATE PROGRAM/I<slot>), posted once, for a member that
        // plays its stage alone (round 026 FL4: a hub stage's solo instance,
        // the keeper's windows without the walk to him). It changes the engine
        // outside the pads, so only development builds take it, and never with
        // another member present.
#ifdef DW4_ONLINE_DEV
        if (!shop_sent_ && control && !step.args.empty() && std::popcount(unsigned(facts.present)) == 1 && !engine.pending_stage()) {
            shop_sent_ = true;
            out.write = [program = step.args[0], slot = facts.own_slot](engine::Engine& engine) {
                DW4_ENGINE_WRITE(engine);
                engine::Packet open;
                open.strings.emplace_back(program);
                open.ints.push_back(slot);
                engine.messenger().post(engine.time() + engine::kFrameNs, "SUBWND", std::nullopt, -1, "GENERATE", std::move(open));
            };
            std::printf("online-script: shop %s for slot %d (frame %d)\n", step.args[0].c_str(), facts.own_slot, facts.frame);
            std::fflush(stdout);
        }
#endif
        return out;
    }
    if (step.action == "party") {
        // party OP [NAME] (release 0.2.6): invite NAME, card NAME, accept, decline, leave,
        // promote NAME, remove NAME, follow, stay, join [NAME], cancelfollow through the session; once.
        if (!op_sent_ && !step.args.empty()) {
            op_sent_ = true;
            out.op = "party " + step.args[0] + (step.args.size() > 1 ? " " + step.args[1] : "");
        }
        return out;
    }
    if (step.action == "f1") {
        // f1 ROW CHOICE: the host calls the F1 menu's own action with it; once.
        if (!op_sent_) {
            op_sent_ = true;
            out.op = "f1 " + step.args[0] + " " + step.args[1];
        }
        return out;
    }
    if (step.action == "remove" || step.action == "report") {
        // remove NAME / report NAME REASON: the Instance page's buttons through the
        // session (the host applies them); one request, then the step ends.
        if (!op_sent_ && !step.args.empty()) {
            op_sent_ = true;
            out.op = step.action + " " + step.args[0] + (step.action == "report" && step.args.size() > 1 ? " " + step.args[1] : "");
            std::printf("online-script: %s (frame %d)\n", out.op.c_str(), facts.frame);
            std::fflush(stdout);
        }
        return out;
    }
    if (step.action == "type") {
        // type LINE (CH4): the keys a player presses, for the host's chat box
        // (its own event path: the line opens, the pads go neutral while it
        // is open, Enter sends); no pad of its own meanwhile.
        const std::string_view line = step.args.empty() ? std::string_view() : std::string_view(step.args[0]);
        const auto key = type_key(line, step_frames_); // (step_frames_: 1 at the step's first update)
        out.type_open = key.open;
        out.type_text = key.text;
        out.type_enter = key.enter;
        if (key.open) {
            std::printf("online-script: type opens the chat line (frame %d, tick %u)\n", facts.frame, facts.tick);
            std::fflush(stdout);
        }
        if (key.enter) {
            const auto* sys = engine.get<engine::GameSystem>();
            const int lost = sys ? step_hp_ - sys->players[std::size_t(facts.own_slot & 3)].hp : 0;
            std::printf("online-script: typed %zu bytes in %d frames, Enter; hp lost meanwhile %d (frame %d, tick %u)\n", line.size(), step_frames_,
                        lost, facts.frame, facts.tick);
            std::fflush(stdout);
        }
        return out;
    }
    if (step.action == "chat") {
        // chat LINE: the line as typed into the chat box and sent with Enter
        // (the integration's smoke runs of 0.2.6: channels, whispers, GM
        // commands); once, then the step ends.
        if (!op_sent_ && !step.args.empty() && !step.args[0].empty()) {
            op_sent_ = true;
            out.op = "chat " + step.args[0];
        }
        return out;
    }
    if (step.action == "setflag") {
        // setflag N [V]: a story value set in the engine outside the pads (W10c:
        // the removed member's engine makes a value its session then reports
        // with the host's owner key). Development builds only, once.
#ifdef DW4_ONLINE_DEV
        if (!flag_set_ && !step.args.empty()) {
            flag_set_ = true;
            out.write = [flag = std::atoi(step.args[0].c_str()),
                         value = std::uint8_t(step.args.size() > 1 ? std::atoi(step.args[1].c_str()) : 1)](engine::Engine& engine) {
                DW4_ENGINE_WRITE(engine);
                engine.flags()[flag] = value;
            };
            std::printf("online-script: setflag %s (frame %d)\n", step.args[0].c_str(), facts.frame);
            std::fflush(stdout);
        }
#endif
        return out;
    }
    if (step.action == "giveup") {
        if (defeated(engine, facts.own_slot)) out.buttons = dw4::pad_button::start;
        return out;
    }
    if (!me) return out;
    if (step.action == "goto") {
        if (control && walk_to(engine, *me, arg(0), arg(1), arg(2, 4.0f), frame, out)) step_reached_ = true;
        return out;
    }
    // Strikes an enemy within `r` of this member (true: busy with it).
    auto strike_near = [&](float r) {
        const auto* enemy = nearest_enemy(position(*me).x, position(*me).z, r);
        if (!enemy || !control) return false;
        const auto at = position(*enemy);
        if (flat(at, position(*me)) > 10.0f) walk_to(engine, *me, at.x, at.z, 10.0f, frame, out);
        if (frame % 20 < 3) out.buttons |= dw4::pad_button::a;
        return true;
    };
    if (step.action == "route") {
        // Waypoints "X,Z" one after the other, straight from one to the next
        // (within 6 units counts as there), striking the enemies within 15
        // units on the way; done at the last one. Held up for 40 frames (a
        // bush or a crate in the way), it strikes ahead as it walks.
        if (!control || strike_near(15.0f)) return out;
        if (frame - stuck_frame_ >= 40) {
            stuck_ = flat(position(*me), stuck_at_) < 3.0f;
            stuck_at_ = position(*me);
            stuck_frame_ = frame;
        }
        while (waypoint_ < step.args.size()) {
            const auto& w = step.args[waypoint_];
            const auto comma = w.find(',');
            const float x = float(std::atof(w.c_str())), z = comma == std::string::npos ? 0.0f : float(std::atof(w.c_str() + comma + 1));
            if (!walk_to(engine, *me, x, z, 6.0f, frame, out, true)) {
                if (stuck_ && frame % 15 < 3) out.buttons |= dw4::pad_button::a;
                return out;
            }
            ++waypoint_;
            route_.clear();
            route_next_ = 0;
            route_goal_ = {1e9f, 0, 1e9f};
        }
        step_reached_ = true;
        return out;
    }
    if (step.action == "follow") {
        // Within D (default 40) of the nearest other present member, striking
        // the enemies that come within 15 units.
        if (!control || strike_near(15.0f)) return out;
        const engine::ModelCtrlManager::ModelRam* lead = nullptr;
        float best = 1e30f;
        for (int s = 0; s < 4; ++s)
            if (s != facts.own_slot && (facts.present & (1u << s)))
                if (const auto* p = own_player(engine, s); p && flat(position(*p), position(*me)) < best)
                    best = flat(position(*p), position(*me)), lead = p;
        if (lead) walk_to(engine, *me, position(*lead).x, position(*lead).z, arg(0, 40.0f), frame, out);
        return out;
    }
    // An exit prompt asking this member: yes (A on the first choice) or no
    // (the cursor down, then A). "yes N": the owner of the prompt waits with
    // its yes until N present members stand on the mat (the others are asked
    // only when they are on it at that moment, SEAMLESS.md 5.2).
    auto answer = [&](bool yes, int wait_for, const std::string& mat) {
        const auto& prompt = engine.exit_prompt();
        if (yes && wait_for > 1 && prompt.owner == facts.own_slot) {
            const auto* mats = engine.get<engine::MatCtrlManager>();
            const std::uint32_t on = mats ? mats->players_on(mat) & facts.present : 0;
            if (std::popcount(on) < wait_for) return;
        }
        int phase = frame - answer_at_;
        if (phase > 40) answer_at_ = frame, phase = 0;
        if (yes) {
            if (phase < 3) out.buttons = dw4::pad_button::a;
            if (phase == 0) ++answers_;
        } else if (phase < 4) {
            out.buttons = dw4::pad_button::down;
        } else if (phase >= 16 && phase < 19) {
            out.buttons = dw4::pad_button::a;
            if (phase == 16) ++answers_;
        }
    };
    const auto& prompt_view = engine.exit_prompt();
    const bool asked_now = prompt_view.active && prompt_view.asking == facts.own_slot;
    if (step.action == "mat") {
        const bool yes = step.args.size() < 2 || step.args[1] != "no";
        const int wait_for = step.args.size() > 2 ? std::atoi(step.args[2].c_str()) : 0;
        if (asked_now) {
            answer(yes, wait_for, step.args.empty() ? std::string() : step.args[0]);
            return out;
        }
        // A window of this member (talks, menus, a solo instance's original
        // exit prompt): A now and then.
        if (!control) {
            if (frame % 40 < 3) out.buttons = dw4::pad_button::a;
            return out;
        }
        const auto* mats = engine.get<engine::MatCtrlManager>();
        const auto centre = mats && !step.args.empty() ? mats->mat_centre(step.args[0]) : std::nullopt;
        // (Straight at a mat within 120 units: the planned route of the stage
        // collision ran into walls next to stag0101's matz02.)
        if (centre) walk_to(engine, *me, centre->x, centre->z, 2.0f, frame, out, flat(*centre, position(*me)) < 120.0f);
        return out;
    }
    if (step.action == "loot" && control && !nearest_enemy(position(*me).x, position(*me).z, 15.0f)) {
        // The nearest drop within reach, unless an enemy is close (wander's
        // part below). A drop's class shows its label to the player within 8
        // units; A then picks a device up (ModelCtrlManager::pick_item).
        const engine::ModelCtrlManager::ModelRam* drop = nullptr;
        float best = 60.0f;
        std::erase_if(loot_left_, [&](const AddressMark& left) {
            return std::none_of(models->rams().begin(), models->rams().end(), [&](const auto& m) { return m.get() == left && m->generated; });
        });
        for (const auto& m : models->rams()) {
            if (!m->generated || !m->node || m->category != "ITEM" || m->item_table < 0) continue;
            if (std::find(loot_left_.begin(), loot_left_.end(), AddressMark(m.get())) != loot_left_.end()) continue;
            if (const float d = flat(position(*m), position(*me)); d < best) best = d, drop = m.get();
        }
        if (drop != loot_) loot_ = drop, loot_frame_ = frame;
        if (drop && frame - loot_frame_ > 600) loot_left_.push_back(drop);
        else if (drop) {
            const auto at = position(*drop);
            if (best > 4.0f) walk_to(engine, *me, at.x, at.z, 3.0f, frame, out);
            if (best > 20.0f && route_.empty()) loot_left_.push_back(drop); // (behind a wall)
            if (best < 8.0f && frame % 20 < 3) out.buttons |= dw4::pad_button::a;
            return out;
        }
    }
    if (step.action == "fight" || step.action == "wander" || step.action == "loot") {
        const bool wander = step.action != "fight";
        const float cx = arg(0), cz = arg(1), r = arg(2);
        const auto* enemy = nearest_enemy(wander ? position(*me).x : cx, wander ? position(*me).z : cz, wander ? 25.0f : r);
        if (enemy && control) {
            const auto at = position(*enemy);
            // Test the launch angle while the shot has room to fly. Aim
            // the stick five degrees to the side, without asking the engine
            // whether help is on or changing the shot or the enemy.
            if (!wander && step.args.size() == 4 && step.args[3] == "ranged") {
                const auto here = position(*me);
                const float distance = flat(at, here);
                if (distance > 78.0f) {
                    walk_to(engine, *me, at.x, at.z, 70.0f, frame, out);
                    return out;
                }
                if (distance >= 20.0f) {
                    const float dx = at.x - here.x, dz = at.z - here.z;
                    constexpr float side = .08749f; // tan(5 degrees)
                    out.walk = true;
                    out.x = at.x + dz * side;
                    out.z = at.z - dx * side;
                    out.reach = 0.0f;
                    if (frame % 20 < 3) out.buttons |= dw4::pad_button::a;
                    return out;
                }
            }
            if (flat(at, position(*me)) > 12.0f) walk_to(engine, *me, at.x, at.z, 12.0f, frame, out);
            if (flat(at, position(*me)) < 20.0f && frame % 20 < 3) out.buttons |= dw4::pad_button::a;
            return out;
        }
        if (wander && control) {
            // Eight points round the centre, one after the other. (wander takes
            // no detours: a script chooses the place, and a point out of reach
            // is passed over below. W7j's two walked round one and onto the
            // exit beside it.)
            const float angle = float(wander_index_ % 8) * 0.785398f;
            const float tx = cx + r * dw4::sim::sin(angle), tz = cz + r * dw4::sim::cos(angle);
            if (walk_to(engine, *me, tx, tz, 6.0f, frame, out, false, step.action == "loot") || step_frames_ % 900 == 899) ++wander_index_;
        } else if (control && r > 0) {
            walk_to(engine, *me, cx, cz, 6.0f, frame, out);
        }
        return out;
    }
    if (step.action == "explore") {
        // The ExploreBot (test_path.hpp) plays through the stage to the mat,
        // striking the enemies that come near; an exit prompt that asks this
        // member is answered as in "mat".
        const bool yes = step.args.size() < 2 || step.args[1] != "no";
        if (asked_now) {
            answer(yes, step.args.size() > 2 ? std::atoi(step.args[2].c_str()) : 0, step.args.empty() ? std::string() : step.args[0]);
            return out;
        }
        if (!explorer_) {
            explorer_ = std::make_unique<ExploreBot>();
            explorer_->set_transit(true);
        }
        const auto d = explorer_->update(engine, *me, step.args.empty() ? std::string() : step.args[0], frame);
        out.walk = control;
        out.x = d.x;
        out.z = d.z;
        out.reach = d.reach;
        if (d.attack) {
            if (d.jump_attack) {
                if (frame % 40 < 3) out.buttons |= dw4::pad_button::x;
                else if (frame % 40 >= 10 && frame % 40 < 13) out.buttons |= dw4::pad_button::a;
            } else if (frame % (d.fast_attack ? 10 : 20) < 3) {
                out.buttons |= dw4::pad_button::a;
            }
        }
        if ((d.confirm && frame % 30 < 3) || (d.pick_up && frame % 20 < 3) || d.press_a) out.buttons |= dw4::pad_button::a;
        if (d.press_b) out.buttons |= dw4::pad_button::b;
        if (d.jump) out.buttons |= dw4::pad_button::x;
        return out;
    }
    if (step.action == "disk") {
        // A disk of the L panel: L, the cursor walked to the disk, A.
        const auto* sys = engine.get<engine::GameSystem>();
        if (!sys) return out;
        const auto& slot = sys->players[std::size_t(facts.own_slot & 3)];
        const int record = int(arg(0, 8));
        if (disk_line_ < 0) {
            int rows = 0, line = -1;
            for (std::size_t i = 0; i + 2 < slot.disks.size(); ++i) {
                if (slot.disks[i].count <= 0) continue;
                if (slot.disks[i].record == record && line < 0) line = rows;
                ++rows;
            }
            std::printf("online-script: disk %d in row %d of %d (frame %d)\n", record, line, rows, frame);
            if (line < 0) return out;
            disk_line_ = line;
            disk_ups_ = -1; // (the record under the cursor at the last press: none yet)
            disk_dir_ = 1;
            disk_at_ = frame;
        }
        const int t = frame - disk_at_;
        // Round I1a's integration: the panel's cursor is read back
        // (PanelManager::disk_under_cursor) instead of counted. Online a
        // press on every other frame may fall into a frame without a step
        // or merge with the next sample, and the counted walk of an 8-row
        // panel (a k10 character's) never reached its Gate Disk ("disk 8 in
        // row 6 of 8", again every 90 frames for minutes). One press every 8
        // frames, A once the disk is under the cursor; a press that did not
        // move the cursor turns the walk round (an end of the list, or a
        // press lost: the next pass finds the disk from the other side).
        const auto* panels = engine.get<engine::PanelManager>();
        const auto under = panels ? panels->disk_under_cursor(facts.own_slot) : std::nullopt;
        if (t < 1) out.buttons = dw4::pad_button::l;
        else if (!me->panel_open || !under) {
            if (t > 60) disk_line_ = -1; // (the panel did not open or closed: again)
        } else if (*under == record) {
            if (t % 8 == 0) out.buttons = dw4::pad_button::a;
        } else if (t > 600) {
            disk_line_ = -1; // (no way to the disk: L again, which closes the panel, and a new try after it)
        } else if (t % 8 == 0) {
            if (disk_ups_ == *under) disk_dir_ = -disk_dir_;
            disk_ups_ = *under; // (the record under the cursor at the last press)
            out.buttons = disk_dir_ > 0 ? dw4::pad_button::down : dw4::pad_button::up;
        }
        return out;
    }
    if (step.action == "die") {
        if (const auto* enemy = nearest_enemy(0, 0, 0); enemy && control) {
            const auto at = position(*enemy);
            walk_to(engine, *me, at.x, at.z, 3.0f, frame, out);
        }
        return out;
    }
    std::printf("online-script: unknown action %s (line %d)\n", step.action.c_str(), step.line);
    return out;
}

OnlineScript::Output OnlineScript::update(engine::Engine& engine, const OnlineScriptFacts& facts) {
    const std::string stage = lower(engine.stage_name());
    if (stage != last_stage_) {
        last_stage_ = stage;
        sealed_ticks_ = 0;
        std::printf("online-script: stage %s (frame %d)\n", stage.c_str(), facts.frame);
        std::fflush(stdout);
    }
    if (facts.mode == "sealed" && !facts.parked) ++sealed_ticks_;
    if (!facts.parked) trace_prompt(engine, facts);
    std::string shot; // (a "shot" step that ended in this update)
    for (int guard = 0; guard < 16 && cursor_ < steps_.size(); ++guard) {
        const auto& step = steps_[cursor_];
        if (!step_started_) {
            step_started_ = true;
            step_frames_ = 0;
            step_wall_ = std::chrono::steady_clock::now();
            route_.clear();
            route_next_ = 0;
            explorer_.reset();
            talk_from_set_ = false;
            disk_line_ = -1;
            answers_ = 0;
            waypoint_ = 0;
            departed_ = false;
            shop_sent_ = false;
            op_sent_ = false;
            flag_set_ = false;
            step_reached_ = false;
            loot_ = {};
            loot_left_.clear();
            // (loot steps in a row count their finds together: one walks from place to place)
            if (cursor_ == 0 || step.action != "loot" || steps_[cursor_ - 1].action != "loot")
                step_equipment_ = equipment_held(engine, facts.own_slot);
            step_stage_ = stage;
            failed_ = false;
            route_goal_ = {1e9f, 0, 1e9f};
            if (const auto* sys = engine.get<engine::GameSystem>()) step_hp_ = sys->players[std::size_t(facts.own_slot & 3)].hp;
            const auto* me = own_player(engine, facts.own_slot);
            std::printf("online-script: step %zu (line %d) %s%s (frame %d, stage %s, slot %d, present %x, mode %s, tick %u, at %.0f,%.0f)\n",
                        cursor_ + 1, step.line, step.action.c_str(),
                        (step.action == "log" || step.action == "shot") && !step.args.empty() ? (": " + step.args[0]).c_str() : "", facts.frame, stage.c_str(),
                        facts.own_slot, unsigned(facts.present), facts.mode.c_str(), facts.tick, me ? me->node->matrix(3, 0) : 0.0f,
                        me ? me->node->matrix(3, 2) : 0.0f);
            std::fflush(stdout);
        }
        bool done = false;
        if (!step.until.empty()) {
            done = std::any_of(step.until.begin(), step.until.end(), [&](const std::vector<Condition>& group) {
                return std::all_of(group.begin(), group.end(), [&](const Condition& c) { return holds(engine, facts, c); });
            });
        } else if (step.action == "log") {
            done = true;
        } else if (step.action == "shot") {
            done = true;
            shot = step.args.empty() ? std::string() : step.args[0];
        } else if (step.action == "press") {
            done = step_frames_ >= 6;
        } else if (step.action == "hold") {
            done = step_frames_ >= int(step.args.size() > 1 ? std::atoi(step.args[1].c_str()) : 6);
        } else if (step.action == "goto" || step.action == "route") {
            done = step_reached_;
        } else if (step.action == "type") {
            done = step_frames_ >= type_frames(step.args.empty() ? std::string_view() : std::string_view(step.args[0])); // (one update after the Enter)
        } else if (step.action == "remove" || step.action == "report" || step.action == "setflag" || step.action == "chat" || step.action == "party" ||
                   step.action == "f1") {
            done = step_frames_ >= 1; // (one update: the request or the flag, then the next step)
        } else if (step.action == "shop") {
#ifdef DW4_ONLINE_DEV
            done = shop_sent_ && step_frames_ >= 1; // (posted once the player has control)
#else
            done = step_frames_ >= 1;
#endif
        }
        if (!done && !failed_)
            for (const auto& c : step.fail)
                if (holds(engine, facts, c)) {
                    // A check of the scenario: tools/online_test counts every FAIL line.
                    failed_ = true;
                    std::printf("online-script: FAIL (line %d) %s%s%s (frame %d, stage %s, slot %d, present %x, mode %s, tick %u)\n", step.line,
                                c.key.c_str(), c.op.c_str(), c.text.c_str(), facts.frame, stage.c_str(), facts.own_slot, unsigned(facts.present),
                                facts.mode.c_str(), facts.tick);
                    std::fflush(stdout);
                    break;
                }
        if (!done && facts.parked) {
            // A held barrier: no step runs, so only goback acts (B on the
            // loading screen); every other action waits for the next step.
            if (step.action == "goback") return act(engine, facts, step);
            Output none;
            none.shot = shot;
            return none;
        }
        if (!done) {
            ++step_frames_;
            // Where this member is, every five seconds (test traces;
            // DW4_ONLINE_SCRIPT_EVERY=N: every N frames).
            static const int every = std::getenv("DW4_ONLINE_SCRIPT_EVERY") ? std::max(1, std::atoi(std::getenv("DW4_ONLINE_SCRIPT_EVERY"))) : 300;
            if (step_frames_ % every == 1)
                if (const auto* me = own_player(engine, facts.own_slot)) {
                    const auto* sys = engine.get<engine::GameSystem>();
                    std::string extra;
                    if (step.action == "mat" && !step.args.empty())
                        if (const auto* mats = engine.get<engine::MatCtrlManager>())
                            if (const auto c = mats->mat_centre(step.args[0]))
                                extra = " mat " + step.args[0] + " at " + std::to_string(int(c->x)) + "," + std::to_string(int(c->z));
                    // talkto: the demo works this member's talk would count
                    // (DMgetCount: the unscoped ones and its own) - a running
                    // one keeps the talk script from starting.
                    if (step.action == "talkto")
                        if (const auto count = engine.demo().running_for(facts.own_slot)) {
                            extra += " demos " + std::to_string(count);
                            for (const auto& work : engine.demo().describe()) extra += " [" + work + "]";
                        }
                    if (every != 300)
                        if (const auto* models = engine.get<engine::ModelCtrlManager>())
                            for (const auto& m : models->rams())
                                if (m->node && m.get() != me && flat(position(*m), position(*me)) < 30.0f)
                                    extra += " [" + m->info_name + " " + m->category + " " + std::to_string(int(flat(position(*m), position(*me)))) + "]";
                    std::printf("online-script: at %.0f,%.0f,%.0f hp %d control %d present %x mode %s tick %u (frame %d)%s\n", me->node->matrix(3, 0),
                                me->node->matrix(3, 1), me->node->matrix(3, 2), sys ? sys->players[std::size_t(facts.own_slot & 3)].hp : -1,
                                me->control_enabled ? 1 : 0, unsigned(facts.present), facts.mode.c_str(), facts.tick, facts.frame, extra.c_str());
                    std::fflush(stdout);
                }
            auto out = act(engine, facts, step);
            out.shot = shot;
            return out;
        }
        ++cursor_;
        step_started_ = false;
        if (cursor_ >= steps_.size()) {
            std::printf("online-script: done (frame %d, stage %s)\n", facts.frame, stage.c_str());
            std::fflush(stdout);
        }
    }
    Output out;
    out.shot = shot;
    return out;
}

} // namespace dw4::game
