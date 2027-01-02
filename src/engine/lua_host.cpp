#include "dw4/engine/engine.hpp"
#include "dw4/sim_math.hpp"
#include "dw4/sim_format.hpp"
#include "dw4/engine/level_sync.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/fight_rules.hpp"
#include "dw4/engine/difficulty.hpp"
#include "dw4/engine/online_story.hpp"
#include "dw4/engine/weekly_rules.hpp"
#include "playable_forms.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

namespace dw4::engine {
namespace {

std::optional<std::string> opt_string(const Lua4Value& value) {
    if (value.type() == Lua4Type::String) return std::string(value.as_string());
    if (value.type() == Lua4Type::Number) {
        return dw4::sim::number_text(value.as_number());
    }
    return std::nullopt;
}

std::int32_t to_int(const Lua4Value& value, std::int32_t fallback = 0) {
    // (fctiwz's rule for a number out of range, the same on every platform.)
    if (value.type() == Lua4Type::Number) return sim::to_i32(value.as_number());
    if (value.type() == Lua4Type::String) {
        try { return std::stoi(std::string(value.as_string())); } catch (...) { return fallback; }
    }
    return fallback;
}

double to_number(const Lua4Value& value, double fallback = 0) {
    if (value.type() == Lua4Type::Number) return value.as_number();
    return fallback;
}

std::vector<Lua4Value> number(double value) { return {Lua4Value::number(value)}; }
std::vector<Lua4Value> string_result(std::string value) { return {Lua4Value::string(std::move(value))}; }

// Undead Yard's own hit scripts score a kill after awarding EXP. A family
// borrowed by the enemy shuffle uses its ordinary hit script instead. Keep
// that family's hit reactions and supply just the missing score on death.
struct YardHit {
    int slot;
    std::uint32_t life;
    int before;
};

std::optional<YardHit> borrowed_yard_hit(Engine& engine, std::string_view script) {
    const auto& stage = engine.stage_name();
    if (stage != "dngq2b1e" && stage != "dngq2b2e" && stage != "dngq2b2h") return {};
    const auto* hit = engine.model_context();
    if (!hit || hit->shooter < 0 || hit->shooter >= 4 || !hit->shooter_name.starts_with('p') ||
        !engine.enemy_run().enemies() || !engine.randomizer_donor(hit->name) || script != "hit_" + hit->name + ".lua") return {};
    const auto* waves = engine.get<GeneraterManager>();
    auto* models = engine.get<ModelCtrlManager>();
    const auto* enemy = models ? models->find(hit->name, hit->index) : nullptr;
    // Staff summons and extra enemies a model creates (e.g. Infermon's
    // copies) are not members of the wave the quest asks us to defeat.
    if (!enemy || !enemy->generated || enemy->hp <= 0 || enemy->category != "ENEMY" || enemy->staff_spawned ||
        !waves || !waves->lists_enemy(hit->name, hit->index)) return {};
    return YardHit{hit->shooter, enemy->life, engine.counter(3 + hit->shooter)};
}

void score_yard_hit(Engine& engine, const YardHit& hit, Lua4Vm* globals) {
    const auto* context = engine.model_context();
    auto* models = engine.get<ModelCtrlManager>();
    const auto* enemy = context && models ? models->find(context->name, context->index) : nullptr;
    if (!enemy || enemy->life != hit.life || enemy->hp != 0 || engine.counter(3 + hit.slot) != hit.before) return;
    // hit_e_mecha1.lua and its peers: each player's own count and the
    // total of all four slots, including anyone who has left the party.
    std::int64_t total = 1;
    for (int i = 3; i <= 6; ++i) {
        const auto kills = engine.counter(i);
        if (kills < 0) return;
        total += kills;
    }
    if (total > INT32_MAX) return;
    engine.counters()[3 + hit.slot] = hit.before + 1;
    Packet own, team;
    own.ints.push_back(hit.before + 1);
    team.ints.push_back(std::int32_t(total));
    engine.messenger().send(engine, "NUMBERCTRL", "questnm0", hit.slot, "SETVALUE", own);
    if (globals) globals->set_global("g_counter_total", Lua4Value::number(double(total)));
    engine.messenger().send(engine, "NUMBERCTRL", "questnm1", 0, "SETVALUE", team);
}

} // namespace

void Engine::install_lua() {
    lua_ = std::make_unique<Lua4Vm>();
    lua_->set_strings_by_content(online_.enabled); // (round J: online only; offline as before)
    // (Online: the own scenes' talk globals belonged to the old VM.)
    talk_globals_ = {};
    talk_globals_side_ = -1;
    lua_->set_global("be", Lua4Value::host_object("be"));
    lua_->set_global("gsub", Lua4Value::host_function("gsub"));
    lua_->set_global("strfind", Lua4Value::host_function("strfind"));
    lua_->set_global("format", Lua4Value::host_function("format"));
    for (const char* name : {"floor", "ceil", "getn"}) lua_->set_global(name, Lua4Value::host_function(name));
    lua_->set_resumable_host_handler([this](const Lua4HostCall& call) {
        Lua4HostResult result;
        try {
            result.returned = lua_call(call);
        } catch (const std::exception& error) {
            note(std::string("script call failed: ") + call.name + ": " + error.what());
            result.returned.clear();
        }
        result.completed = true;
        return result;
    });
    // Online only (7.3): NETsplit(mask [, kind]) and NETisOnline().
    if (online_.enabled) install_online_lua();
}

bool Engine::has_script(std::string_view name) const {
    for (const auto& info : lua_infos_)
        for (const auto& data : info.list(7))
            if (data && data.str(2) == name) return true;
    for (const auto& data : donor_scripts_)
        if (data.str(2) == name) return true;
    return false;
}

bool Engine::script_mentions(std::string_view name, std::string_view text) const {
    for (const auto& info : lua_infos_)
        for (const auto& data : info.list(7)) {
            if (!data || data.str(2) != name) continue;
            const auto object = data.ref(3);
            if (!object) continue;
            const auto bytes = object.memory(3);
            const std::string_view chunk(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            if (chunk.find(text) != std::string_view::npos) return true;
        }
    for (const auto& data : donor_scripts_) {
        if (data.str(2) != name || !data.ref(3)) continue;
        const auto bytes = data.ref(3).memory(3);
        if (std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()).find(text) != std::string_view::npos) return true;
    }
    return false;
}

void Engine::for_each_script(const std::function<void(std::string_view name, std::string_view chunk)>& visit) const {
    for (const auto& info : lua_infos_)
        for (const auto& data : info.list(7)) {
            if (!data) continue;
            const auto object = data.ref(3);
            if (!object) continue;
            const auto bytes = object.memory(3);
            visit(data.str(2), std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
        }
    for (const auto& data : donor_scripts_) {
        if (!data.ref(3)) continue;
        const auto bytes = data.ref(3).memory(3);
        visit(data.str(2), std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    }
}

bool Engine::run_script(std::string_view name) {
    DW4_ENGINE_ENTRY(write);
    // The death of a borrowed boss never runs a stage completion script.
    const bool staff = !spawn_scripts_.empty() && staff_caller();
    if (staff && name.starts_with("ded_")) return true;
    if (timed_run_.finals() && name.starts_with("matz")) return true;
    if (timed_run_.active() && name == "gatedisc.lua") return true;
    if (!lua_) install_lua();
    // Seamless online co-op: the gate disc's user forks off first; the
    // members who stay do not run its script (online_exits.cpp).
    if (name == "gatedisc.lua" && online_shared() && !gatedisc_fork()) return true;
    // Online (round G-core, docs/SEAMLESS.md 8.8): the call shop is closed. Its
    // script runs its own refusal branch (the one for NINZU = 4: two lines and
    // the talk's close) instead of NEXTSTAGE stagIS13, whose box call would put
    // that box's own story into the online engine (reset_common, link_common)
    // and the difficulty, camera and light mode to 0. Offline nothing changes.
    struct CallShopSide {
        Engine& engine;
        bool was;
        ~CallShopSide() { engine.callshop_closed_ = was; }
    } callshop_side{*this, callshop_closed_};
    if (online_.enabled && name == "callshop.lua") {
        callshop_closed_ = true;
        if (!replay_) ++callshop_refused; // (a catch-up's replay refuses nobody: no hint from it; G-core review)
        log("online: the call shop is closed (its refusal branch runs)");
    }
    // Online: a member's own scene runs with its own talk globals and leaves
    // the instance's as they were (talk_globals_, docs/SEAMLESS.md 5.3;
    // offline there is no scope and nothing switches).
    struct TalkSide {
        Engine& engine;
        int outer;
        ~TalkSide() { engine.switch_talk_globals(outer); }
    } talk_side{*this, talk_globals_side_};
    switch_talk_globals(scene_scope_);
    // DW4_TRACE_SCRIPT=1 logs every script run (=name: only that one).
    if (static const char* trace = std::getenv("DW4_TRACE_SCRIPT"); trace && (std::string_view(trace) == "1" || name == trace))
        log("script " + std::string(name));
    // Observe-only (port_events.hpp): a boss death script's run is watched
    // until it ends.
    struct PortScope {
        Engine& engine;
        bool open;
        ~PortScope() {
            if (open) port_script_finished(engine);
        }
    } port_scope{*this, port_script_started(*this, name)};
    bool ran = false;
    // The first entry of that name in every script info; the randomizer's
    // donor scripts only when the stage has none.
    std::vector<ObjectView> matches;
    // In particular, never run the quest's scoring hit script for a
    // marked enemy. The stage's own enemies keep their usual script.
    if (staff)
        for (const auto& data : spawn_scripts_)
            if (data.str(2) == name) {
                matches.push_back(data);
                break;
            }
    if (matches.empty())
        for (const auto& info : lua_infos_)
            for (const auto& data : info.list(7))
                if (data && data.str(2) == name) {
                    matches.push_back(data);
                    break;
                }
    std::optional<YardHit> yard_hit;
    if (matches.empty())
        for (const auto& data : donor_scripts_)
            if (data.str(2) == name) {
                matches.push_back(data);
                if (!staff && name.starts_with("hit_e_")) yard_hit = borrowed_yard_hit(*this, name);
                break;
            }
    for (const auto& data : matches) {
        {
            const auto object = data.ref(3);
            if (!object) continue;
            const auto key = std::make_pair(static_cast<const void*>(object.document()), object.reference());
            auto found = lua_programs_.find(key);
            if (found == lua_programs_.end()) {
                try {
                    const auto bytes = object.memory(3);
                    // (A rebuilt engine labels it as the donor's state says, Engine::tick_lua.)
                    const auto& label = lua_program_labels_.try_emplace(key, std::string(name)).first->second;
                    found = lua_programs_.emplace(key, read_lua4_chunk(bytes, label)).first;
                } catch (const std::exception& error) {
                    log("script decode failed: " + std::string(name) + ": " + error.what());
                    break;
                }
            }
            ++script_depth_;
            Lua4RunResult run;
            try {
                if (script_depth_ > 1) {
                    auto execution = lua_->begin_nested(found->second);
                    run = lua_->resume(execution);
                } else {
                    auto execution = lua_->begin_execution(found->second);
                    run = lua_->resume(execution);
                }
            } catch (const std::exception& error) {
                run.diagnostic = error.what(); // A stopped VM refuses to begin.
            }
            --script_depth_;
            ran = true;
            // DW4_TRACE_LUA_STACK=1 logs each new high of the Lua stack (the
            // deepest luaD_checkstack top + reserve, 1023 overflows) and the
            // slot where a nested chunk started.
            if (static const bool trace_stack = std::getenv("DW4_TRACE_LUA_STACK") != nullptr; trace_stack) {
                static std::size_t logged = 0;
                if (script_depth_ > 0) log("lua nested run " + std::string(name) + " at slot " + std::to_string(run.stack_base));
                else if (const auto peak = lua_->heap_stats().stack_peak; peak > logged) {
                    logged = peak;
                    log("lua stack peak " + std::to_string(peak) + " of 1023 after " + std::string(name));
                }
            }
            if (!run.completed) {
                // igLuaState::runBuffer (80272768) only logs "runBuffer(%s)
                // failed - reason %s" after the script's _ERRORMESSAGE ran
                // (be:MsgBox): the half-run chunk's frames are gone
                // (luaD_runprotected restored the stack top), the lua_State
                // and all stage globals stay, and a nested run's caller goes
                // on. Only a host fault stops the port's VM for good; then a
                // fresh VM gets func.lua's helpers back.
                log("script " + std::string(name) + " stopped: " + run.diagnostic);
                if (script_depth_ == 0 && lua_->stopped()) {
                    install_lua();
                    if (name != "func.lua") run_script("func.lua");
                }
                return ran;
            }
        }
    }
    if (!ran) note("script not found: " + std::string(name));
    // Lua globals are writable only between root invocations. The script's
    // scratch total is recomputed from the counters on every use.
    if (ran && yard_hit) score_yard_hit(*this, *yard_hit, script_depth_ == 0 ? lua_.get() : nullptr);
    // Online: the overrides of func.lua's globals (install_online_lua).
    if (ran && online_.enabled && name == "func.lua") install_online_lua();
    return ran;
}

std::vector<Lua4Value> Engine::lua_call(const Lua4HostCall& call) {
    const auto& name = call.name;
    // Lua 4's string library takes numbers as strings: str_find / str_gsub
    // (0x80280594) read their arguments through luaL_check_lstr 0x80274120
    // -> lua_tostring 0x80273120, which converts a number with luaV_tostring
    // 0x80282818 (sprintf "%.16g" on the double, 0x805612F0), as the VM's
    // own concatenation does (describe). stagML11 mate00.lua runs strfind
    // over its area list, whose player points are numbers.
    const auto text_of = [](const Lua4Value& value) {
        if (value.type() != Lua4Type::Number) return std::string(value.as_string());
        return value.describe();
    };
    if (name == "NETisOnline") return {Lua4Value::number(online_.enabled ? 1 : 0)};
    if (name == "NETsplit") {
        // NETsplit(mask [, kind]): a fork with `mask` as the side that goes
        // on (ForkKind: 0 exit, 1 in-stage, 2 give up); 1 when this copy is
        // on that side.
        const auto mask = std::uint8_t(call.arguments.empty() ? 0 : sim::to_i32(to_number(call.arguments[0])) & 0xF);
        const int kind = call.arguments.size() > 1 ? sim::to_i32(to_number(call.arguments[1])) : 0;
        const bool goes_on = online_split(mask, kind == 1 ? ForkKind::in_stage : kind == 2 ? ForkKind::give_up : ForkKind::exit);
        return {Lua4Value::number(goes_on ? 1 : 0)};
    }
    if (name == "gsub") {
        if (call.arguments.size() < 3) return {};
        std::string value = text_of(call.arguments[0]);
        const std::string pattern = text_of(call.arguments[1]);
        const std::string replacement = text_of(call.arguments[2]);
        std::size_t count = 0, at = 0;
        while (!pattern.empty() && (at = value.find(pattern, at)) != std::string::npos) {
            value.replace(at, pattern.size(), replacement);
            at += replacement.size();
            ++count;
        }
        return {Lua4Value::string(value), Lua4Value::number(double(count))};
    }
    if (name == "strfind") {
        // Lua 4 strfind(s, pattern [, init [, plain]]): the scripts only search
        // literal text, so patterns are matched literally (magic characters noted).
        if (call.arguments.size() < 2) return {Lua4Value{}};
        const std::string value = text_of(call.arguments[0]);
        const std::string pattern = text_of(call.arguments[1]);
        if (pattern.find_first_of("^$()%.[]*+-?") != std::string::npos) note("strfind pattern " + pattern);
        long long init = call.arguments.size() > 2 && call.arguments[2].type() == Lua4Type::Number
                             ? static_cast<long long>(dw4::sim::to_i64(call.arguments[2].as_number())) : 1;
        if (init < 0) init = std::max<long long>(1, static_cast<long long>(value.size()) + init + 1);
        const auto at = init <= 0 ? 0 : std::size_t(init - 1);
        const auto found = at <= value.size() ? value.find(pattern, at) : std::string::npos;
        if (found == std::string::npos) return {Lua4Value{}};
        return {Lua4Value::number(double(found + 1)), Lua4Value::number(double(found + pattern.size()))};
    }
    if (name == "floor" || name == "ceil") {
        const double value = call.arguments.empty() ? 0.0 : to_number(call.arguments[0]);
        return {Lua4Value::number(name == "floor" ? std::floor(value) : std::ceil(value))};
    }
    if (name == "getn") {
        // Lua 4 getn(t): the "n" field, else the count of consecutive integer keys from 1.
        if (call.arguments.empty() || call.arguments[0].type() != Lua4Type::Table || !lua_) return {Lua4Value::number(0)};
        const auto& table = call.arguments[0];
        const auto n = lua_->table_get(table, Lua4Value::string("n"));
        if (n.type() == Lua4Type::Number) return {n};
        double count = 0;
        while (lua_->table_get(table, Lua4Value::number(count + 1)).truthy()) ++count;
        return {Lua4Value::number(count)};
    }
    if (name == "format") {
        // Lua 4 format(fmt, ...): printf conversions d i c x X o u e E f g G s q %.
        if (call.arguments.empty()) return {Lua4Value::string({})};
        const std::string fmt(call.arguments[0].as_string());
        std::string out;
        std::size_t next = 1;
        for (std::size_t i = 0; i < fmt.size(); ++i) {
            if (fmt[i] != '%') { out.push_back(fmt[i]); continue; }
            if (i + 1 < fmt.size() && fmt[i + 1] == '%') { out.push_back('%'); ++i; continue; }
            std::size_t j = i + 1;
            while (j < fmt.size() && std::strchr("-+ #0123456789.", fmt[j])) ++j;
            if (j >= fmt.size()) break;
            const char conversion = fmt[j];
            const std::string spec = fmt.substr(i, j - i);
            const Lua4Value none;
            const Lua4Value& value = next < call.arguments.size() ? call.arguments[next] : none;
            ++next;
            char buffer[512];
            if (std::strchr("dic", conversion)) {
                std::snprintf(buffer, sizeof(buffer), (spec + conversion).c_str(), int(sim::to_i32(to_number(value))));
            } else if (std::strchr("xXou", conversion)) {
                std::snprintf(buffer, sizeof(buffer), (spec + conversion).c_str(), static_cast<unsigned>(sim::to_i64(to_number(value))));
            } else if (std::strchr("eEfgG", conversion)) {
                // (The digits from std::to_chars, the same on every platform: dw4/sim_format.hpp.)
                std::snprintf(buffer, sizeof(buffer), "%s", sim::format_number(spec, conversion, to_number(value)).c_str());
            } else if (conversion == 's' || conversion == 'q') {
                std::string text = value.type() == Lua4Type::Number ? value.describe() : std::string(value.as_string());
                if (conversion == 'q') text = "\"" + text + "\"";
                std::snprintf(buffer, sizeof(buffer), (spec + 's').c_str(), text.c_str());
            } else {
                buffer[0] = 0;
            }
            out += buffer;
            i = j;
        }
        return {Lua4Value::string(out)};
    }
    // Seamless online co-op (registered only online, install_online_lua).
    if (name == "funcStageChange" && online_.enabled) return stage_change_port(call.arguments);
    if (!name.starts_with("be.")) {
        note("script function " + name);
        return {};
    }
    const std::string method = name.substr(3);
    std::span<const Lua4Value> args = call.arguments;
    if (!args.empty() && args[0].type() == Lua4Type::HostObject) args = args.subspan(1);
    auto arg = [&](std::size_t i) -> const Lua4Value& {
        static const Lua4Value nil;
        return i < args.size() ? args[i] : nil;
    };

    // --- Common file list (beFileListInfoManager) ---
    if (method == "CFLclear") { common_file_queue().clear(); return {}; }
    if (method == "CFLsetName") {
        if (auto path = opt_string(arg(0))) {
            std::string lower = *path;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            // 802EC8B8: a name already in the list is not added again.
            auto& queue = common_file_queue();
            if (std::find(queue.begin(), queue.end(), lower) == queue.end()) queue.push_back(lower);
        }
        return {};
    }
    if (method == "CFLgetFolderName") return string_result(folder_name());

    // --- Messenger ---
    if (method == "sd") {
        // The four overloads (method table 0x80424428..0x8042447C, Lua
        // dispatcher cases 29..32 of 802EA1FC; a number fits only a number
        // slot, a string or nil only a string slot, 802699FC):
        //   29 sd(cat, name, idx, cmd, args)        802ECD20: 80305344 + 80305A28, sent now
        //   30 sd(cat, name, idx, cmd)              802ECDA0: 80305ED0, sent now
        //   31 sd(cat, name, idx, cmd, args, delay) 802ECDE0: 80305F9C + 803061BC, posted
        //   32 sd(cat, name, idx, cmd, delay)       802ECE80: 8030650C (80305F9C + 803061BC), posted
        // 803061BC files the message for now + delay * 16666666 ns without a
        // case for 0, so even a delay-0 message arrives at the next delivery
        // pass (the following frame's Messenger::update before the managers),
        // never inside the script. None of them returns a value
        // (0x802EA7F8..0x802EA860: 0 results).
        const auto category = opt_string(arg(0)).value_or("");
        const auto target = opt_string(arg(1));
        auto index = to_int(arg(2), -1);
        const auto command = opt_string(arg(3)).value_or("");
        // Dread Bridge 2F, switch 146. The level start powers the posts of
        // switch 145 a second time instead of the pair its hit script removes.
        // Constrain both start fixes to the exact Lua call sites (zero-based).
        // Old logs before rules_071 keep their scripts. The 0.7.1 log format
        // has no finer version marker for replays of these two floors.
        if (repairs_ && rules_071_ && stage_name_ == "dng310f2" && call.site.source == "start.lua" &&
            call.site.prototype == "main" && category == "MODELCTRL" && target == "g_dbarrierp" && command == "SQ_POWERON" &&
            ((call.site.pc == 710 && index == 2) || (call.site.pc == 717 && index == 3)))
            index += 8;
        Packet packet;
        std::optional<std::int64_t> delay;
        if (args.size() > 4) {
            if (arg(4).type() == Lua4Type::String) parse_packet_arguments(arg(4).as_string(), packet);
            else if (arg(4).type() == Lua4Type::Number && args.size() == 5) delay = static_cast<std::int64_t>(arg(4).as_number());
        }
        if (args.size() > 5 && arg(5).type() == Lua4Type::Number) delay = static_cast<std::int64_t>(arg(5).as_number());
        if (delay) {
            messenger().post(time() + kFrameNs * *delay, category, target, index, command, std::move(packet));
            return {};
        }
        std::optional<std::string_view> target_view;
        if (target) target_view = *target;
        messenger().send(*this, category, target_view, index, command, packet);
        return {};
    }
    if (method == "DMsetSD" || method == "DMchkSD" || method == "DMswtSD") {
        DemoRecord record;
        record.category = opt_string(arg(0)).value_or("");
        record.name = opt_string(arg(1));
        record.index = to_int(arg(2), -1);
        record.command = opt_string(arg(3)).value_or("");
        if (args.size() > 4 && arg(4).type() == Lua4Type::String) record.argument = std::string(arg(4).as_string());
        if (method == "DMchkSD") {
            // Overloads: (cat, name, idx, cmd, cond) and (cat, name, idx, cmd, arg, cond).
            std::string condition;
            if (args.size() >= 6) condition = opt_string(arg(5)).value_or("");
            else {
                condition = opt_string(arg(4)).value_or("");
                record.argument.reset();
            }
            record.type = (condition == "!=0" || condition == "==1") ? 2 : 1;
            demo().add(std::move(record));
        } else if (method == "DMswtSD") {
            demo().begin_switch(std::move(record));
        } else {
            if (args.size() > 5 && arg(5).type() == Lua4Type::Number) record.delay_frames = static_cast<std::int64_t>(arg(5).as_number());
            else if (args.size() == 5 && arg(4).type() == Lua4Type::Number) record.delay_frames = static_cast<std::int64_t>(arg(4).as_number());
            record.type = 0;
            demo().add(std::move(record));
        }
        return {};
    }
    if (method == "DMcase") { demo().add_case(to_int(arg(0))); return {}; }
    if (method == "DMswtEnd") { demo().end_switch(); return {}; }
    if (method == "DMrun") { demo().run(); return {}; }
    if (method == "DMsetLua") {
        DemoRecord record;
        record.type = 7;
        record.argument = opt_string(arg(0));
        demo().add(std::move(record));
        return {};
    }
    if (method == "DMgetCount") {
        // 802ED4B0: the count of running demo works (beDemoManager +0x1C);
        // with none, SUBWND ISRUN to RAM 0 (0x802ED500, no name) - a running
        // status window gives -1 (0x802ED538..0x802ED544), no answer or a
        // stopped one 0.
        // (Online: another member's own scene does not count, SEAMLESS.md
        // 5.3, except for a talk's hit script: talks wait for each other,
        // run_own_talk; offline every work counts.)
        if (talk_waits_) return number(1.0);
        if (const auto running = demo().running_for(trigger_slot())) return number(double(running));
        Packet run;
        messenger().send(*this, "SUBWND", std::nullopt, 0, "ISRUN", run);
        return number(!run.bools.empty() && run.bools[0] ? -1.0 : 0.0);
    }
    if (method == "MsgBox" || method == "DMmsgBox") {
        log("MsgBox: " + opt_string(arg(0)).value_or(""));
        return {};
    }

    // --- Flags / counters (game RAM) ---
    const auto script_flag = [&] {
        const auto flag = to_int(arg(0));
        const auto* sys = get<GameSystem>();
        return sys && is_ultimate(sys->difficulty) ? story::ultimate_script_flag(flag) : flag;
    };
    if (method == "FLGisOn") {
        auto flag = script_flag();
        // 3F checks 183 twice. Only doorwall04 belongs to 183. Button 4 and
        // barrierwall03 use 184, as set by hit_g_dbutton1.lua.
        if (flag == 183 && repairs_ && rules_071_ && stage_name_ == "dng310f3" && call.site.source == "start.lua" &&
            call.site.prototype == "main" && call.site.pc == 884)
            flag = 184;
        return number(flags()[flag] ? 1 : 0);
    }
    if (method == "FLGset") {
        const std::int32_t flag = script_flag();
        auto& value = flags()[flag];
        const int before = value;
        value = to_int(arg(1)) ? 1 : 0;
        online_personal_flag_set(flag, value);
        port_flag_changed(*this, flag, before, value); // observe-only (port_events.hpp)
        if (rules_071() && !before && value && flag == extra_forms::normal_finished_flag && !timed_run().active()) grant_story_forms();
        if (!before && value && flag >= 89 && flag <= 98) ride_rescue();
        return {};
    }
    if (method == "FLGflip") { auto& f = flags()[script_flag()]; f = f ? 0 : 1; return {}; }
    if (method == "COUNTERset") { counters()[to_int(arg(0))] = to_int(arg(1)); return {}; }
    if (method == "COUNTERget") return number(counters()[to_int(arg(0))]);

    // --- Model queries ---
    // Explicit form (name, index): routed to whichever model category owns it.
    auto explicit_model = [&](std::string_view command, std::optional<std::string> argument) -> std::optional<bool> {
        const auto target = opt_string(arg(0)).value_or("");
        const auto index = to_int(arg(1), 0);
        for (const char* category : {"MODELCTRL", "PLAYER", "ENEMY", "PLAYER2", "EFFECT", "ITEM"}) {
            if (!messenger().count(category, target, index)) continue;
            Packet packet;
            if (argument) packet.strings.emplace_back(*argument);
            messenger().send(*this, category, target, index, command, packet);
            return !packet.bools.empty() && packet.bools[0];
        }
        return std::nullopt;
    };
    // Context form: the model the running hit/LUACALL script belongs to (8030B6EC).
    auto* context = model_context();
    auto context_model = [&]() -> ModelCtrlManager::ModelRam* {
        auto* models = get<ModelCtrlManager>();
        return models && context ? models->find(context->name, context->index) : nullptr;
    };
    // (dw4::sim::vector_text: never the host's printf, its NaN text differs.)
    auto vector_string = [](Vec3f v) { return dw4::sim::vector_text(v.x, v.y, v.z); };
    if (method == "MDLsetWorldPosTarget") {
        // Only while an AIMAP WPOS call waits for the target. The original has
        // the method twice: with three numbers (802EDEFC) and with one text
        // "V<x,y,z>..." (802EDF20, read with sscanf's "V<%f,%f,%f>"), which
        // only the last boss's arena uses: the three mechas of its saucer walk
        // to the corner they merge in, and it walks to what they became. Up to
        // 0.3.1 the text counted as the point 0, 0, 0 (Engine::repairs): they
        // met in the middle and never merged. (A text without a point, the empty
        // one, leaves 0, 0, 0; the original then takes what is on its stack.)
        if (!context || !context->world_target) return {};
        Vec3f target{float(to_number(arg(0))), float(to_number(arg(1))), float(to_number(arg(2)))};
        if (repairs_ && args.size() < 3)
            if (const auto text = opt_string(arg(0)); text && !text->empty() && text->front() == 'V')
                dw4::sim::parse_vector_text(std::string_view(*text).substr(1), target.x, target.y, target.z);
        *context->world_target = target;
        return {};
    }
    if (method == "MDLgetKyoriSquare") {
        // 802EDF84: squared distance from the model to the point.
        auto* model = context_model();
        if (!model || !model->node) return number(0);
        const auto& m = model->node->matrix;
        const float dx = m(3, 0) - float(to_number(arg(0))), dy = m(3, 1) - float(to_number(arg(1))),
                    dz = m(3, 2) - float(to_number(arg(2)));
        return number(dx * dx + dy * dy + dz * dz);
    }
    if (method == "MDLgetBulletBoxNo") return number(context ? context->bullet_box : 0); // 802EDC44
    if (method == "MDLisLive") {
        if (args.size() >= 2) {
            if (!explicit_model("ISRUN", std::nullopt).value_or(false)) return number(0);
            // ISRUN stays true during the death animation. The clone's own hit
            // script has already counted its death. Let Daemon try the next
            // slot instead of transferring to it and spending that clone twice.
            if (repairs_ && rules_071_ && stage_name_ == "stagbs04" && call.site.source == "hit_f_devl1.lua" &&
                opt_string(arg(0)) == "f_devl1b") {
                auto* models = get<ModelCtrlManager>();
                const auto* clone = models ? models->find("f_devl1b", to_int(arg(1), 0)) : nullptr;
                return number(clone && clone->hp > 0 ? 1 : 0);
            }
            return number(1);
        }
        auto* model = context_model();
        return number(model && model->generated ? 1 : 0);
    }
    if (method == "MDLisSeqName") {
        if (args.size() >= 3) return number(explicit_model("ISSEQNAME", opt_string(arg(2)).value_or("")).value_or(false) ? 1 : 0);
        auto* model = context_model();
        return number(model && model->generated && model->seq_name == opt_string(arg(0)).value_or("") ? 1 : 0);
    }
    if (method == "MDLsetSeq") {
        if (args.size() >= 3) {
            explicit_model(opt_string(arg(2)).value_or(""), std::nullopt);
            return {};
        }
        if (context) {
            Packet packet;
            messenger().send(*this, "MODELCTRL", context->name, context->index, opt_string(arg(0)).value_or(""), packet);
        }
        return {};
    }
    if (method == "MDLgetRamNo") {
        if (args.size() >= 2) return number(to_int(arg(1), 0));
        return number(context ? context->index : 0);
    }
    if (method == "MDLsetDMGTurn") {
        if (context) context->turn = to_int(arg(0)) != 0;
        return {};
    }
    if (method == "MDLisCallName") return number(context && context->call_name == opt_string(arg(0)).value_or("") ? 1 : 0);
    if (method == "MDLgetBulletKind") return number(context ? context->bullet_kind : 0);
    if (method == "BLTgetShootRamNo") return number(context ? context->shooter : 0);
    if (method == "MDLgetPosStr" || method == "MDLgetRotStr") {
        // 802ED8E0 / 802ED9A4: from the script model's node matrix (the
        // "ONE" node, 8030B81C). The position adds the arguments along the
        // model's own axes (80128DC8); the rotation is the yaw of its +Z
        // axis (8012D434) plus the Y argument, X and Z pass through.
        auto* model = context_model();
        const float a = float(to_number(arg(0))), b = float(to_number(arg(1))), c = float(to_number(arg(2)));
        Vec3f value{a, b, c};
        if (model && model->node) {
            const auto& m = model->node->matrix;
            if (method == "MDLgetPosStr") {
                // 80128DC8 per column: b*row1, + a*row0, + c*row2 (fused),
                // then the translation.
                auto column = [&](int j) { return m(3, j) + sim::fma(m(2, j), c, sim::fma(m(0, j), a, m(1, j) * b)); };
                value = {column(0), column(1), column(2)};
            } else {
                constexpr float to_degrees = 57.29577951308232f; // 80424B38 (0x42652EE1)
                value = {a, dw4::sim::atan2(m(2, 0), m(2, 2)) * to_degrees + b, c};
            }
        }
        return string_result(vector_string(value));
    }
    if (method == "MDLgetHp" || method == "MDLaddHp") {
        auto* model = context_model();
        if (!model) return number(0);
        if (method == "MDLaddHp") {
            // God mode cheat (DW4_GOD in test runs; online the staff God of
            // the slot, 0.2.6) keeps the players alive.
            if (model->is_player && god_for(model->index) && to_int(arg(0)) < 0) return {};
            if (model->is_player && model->hp > 0 && to_int(arg(0)) > 0 &&
                timed::active_weekly_rules(timed_run()).no_healing) return {};
            const int hp_before = model->hp;
            model->hp = std::clamp(model->hp + to_int(arg(0)), 0, std::max(model->max_hp, model->hp + to_int(arg(0))));
            if (context && model->hp < hp_before) {
                if (auto* models = get<ModelCtrlManager>()) {
                    if (model->is_player && context->shooter >= 0 && !context->shooter_name.empty()) {
                        auto* attacker = models->find(context->shooter_name, context->shooter);
                        if (attacker && attacker->generated && attacker->battle.has(battle::drain))
                            attacker->hp += battle::drain_hit(attacker->battle, attacker->hp, attacker->max_hp, hp_before - model->hp);
                    }
                    if (!model->hp && model->battle.has(battle::explosive)) models->variant_fall(*model);
                }
            }
            // A player's hit (only a hit script has a shooter): what it took
            // and the number the game shows for it (MDLdspDamage follows with
            // the same one).
            if (port_events_enabled() && context && to_int(arg(0)) < 0 && context->shooter_name.starts_with('p') && context->shooter >= 0 &&
                context->shooter < 4 && model->category == "ENEMY" && port_enemy(model->info_name) && !model->battle.has(battle::echo))
                port_event({model->staff_spawned ? PortEvent::Kind::practice_damage : PortEvent::Kind::damage_dealt, context->shooter,
                            hp_before - model->hp, -to_int(arg(0)), model->info_name, hp_before > 0 && model->hp == 0});
            // The hit script selects SQ_DDMG before BLTcalcEXPUp. At zero
            // HP that sequence clears the icon in status_sequence_check.
            if (port_events_enabled() && context && model->hp == 0 && model->status && model->status->timer[10] != 0)
                context->crowned_on_hit = true;
            // 8030B6EC publishes a player's HP to its game RAM row.
            if (model->is_player)
                if (auto* sys = get<GameSystem>()) {
                    auto& player = sys->players[std::size_t(std::clamp(model->index, 0, 3))];
                    // Enemy hit scripts change the model directly, then test
                    // MDLgetHp to choose the KO sequence. For lethal hits use
                    // the same guarded refill as ADDHP before that test.
                    if (hp_before > 0 && !model->hp && player.hp > 0 && online().staff.auto_revive) {
                        sys->change_hp(*this, model->index, -player.hp);
                        model->hp = player.hp;
                    } else player.hp = model->hp;
                    if (player.hp == 0) player.hp_rest = player.mp_rest = 0;
                    if (player.hp >= player.max_hp) player.hp_rest = 0;
                }
            return {};
        }
        return number(model->hp);
    }
    if (method == "MDLgetMHp") {
        auto* model = context_model();
        return number(model ? model->max_hp : 0);
    }
    if (method == "MDLgetRecNo") {
        auto* model = context_model();
        return number(model ? std::max(model->record, 0) : 0); // work +10, zero unless GENERATE set it
    }
    if (method == "MDLgetInfoName") return string_result(context ? context->name : std::string());
    if (method == "MDLsetSD") {
        // Context form (command, "a/b/I<n>"): message to the script's own model.
        if (context) {
            Packet packet;
            if (args.size() > 1 && arg(1).type() == Lua4Type::String) parse_packet_arguments(arg(1).as_string(), packet);
            messenger().send(*this, context->category, context->name, context->index, opt_string(arg(0)).value_or(""), packet);
        }
        return {};
    }
    if (method == "MDLisStatus") {
        // 802EE144: MODELCTRL <name> <ram> CHECKSTATUS <status> answers one flag.
        Packet packet;
        packet.strings.emplace_back(opt_string(arg(2)).value_or(""));
        messenger().send(*this, "MODELCTRL", opt_string(arg(0)).value_or(""), to_int(arg(1)), "CHECKSTATUS", packet);
        return number(packet.bools.size() == 1 && packet.bools[0] ? 1 : 0);
    }

    // --- Battle queries of hit scripts (FIGHTCALC P2E*, 802EE5C4..802EEA2C) ---
    auto shooter_slot = [&]() -> const GameSystem::PlayerSlot* {
        auto* sys = get<GameSystem>();
        if (!sys || !context || !context->shooter_name.starts_with('p') || context->shooter < 0 || context->shooter > 3) return nullptr;
        auto& slot = sys->players[std::size_t(context->shooter)];
        if (!slot.stats.ready) sys->prepare_player(*this, context->shooter);
        return &slot;
    };
    auto shooter_stats = [&]() -> const GameSystem::Stats* {
        const auto* slot = shooter_slot();
        return slot ? &slot->stats : nullptr;
    };
    const int bullet_kind = context ? context->bullet_kind : 0;
    // GETPEBASEWORK: a model's DOWN value for the FIGHTCALC paths.
    auto down_of = [&](ModelCtrlManager::ModelRam* model, int index) {
        auto* models = get<ModelCtrlManager>();
        return models && model ? models->down_value(*this, *model, index) : 0;
    };
    if (method == "MDLgetBulletName") return string_result(fight::bullet_name(bullet_kind));
    if (method == "BLTisPlayerBullet") return number(context && context->shooter_name.starts_with('p') ? 1 : 0);
    if (method == "BLTisHitCheck") {
        const auto* stats = shooter_stats();
        auto* model = context_model();
        if (!stats || !model) return number(1);
        float pistol_distance = -1;
        if (context && context->assisted_pistol && model->node) {
            const auto* models = get<ModelCtrlManager>();
            const auto* player = models ? models->player(context->shooter) : nullptr;
            if (player && player->node) {
                // Use the two actors, not the bullet (always touching the enemy here).
                const auto& from = player->node->matrix;
                const auto& to = model->node->matrix;
                const float dx = from(3, 0) - to(3, 0), dy = from(3, 1) - to(3, 1), dz = from(3, 2) - to(3, 2);
                pistol_distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            }
        }
        return number(fight::player_hits(*this, *stats, model->record, bullet_kind, down_of(model, 3), pistol_distance) ? 1 : 0);
    }
    if (method == "BLTisCritical") {
        const auto* slot = shooter_slot();
        auto* model = context_model();
        const bool critical = slot && model && fight::player_critical(*this, *slot, model->record, bullet_kind);
        // (Against a monster /spawn made the hit is as critical, but no statistic counts it.)
        if (critical && port_events_enabled() && context && !model->staff_spawned && !model->battle.has(battle::echo))
            port_event({PortEvent::Kind::critical_hit, context->shooter, 0, 0, {}});
        return number(critical ? 1 : 0);
    }
    if (method == "BLTgetDamageValue") {
        const auto* slot = shooter_slot();
        auto* model = context_model();
        if (!slot || !model || !context) return number(0);
        const int defense_down = down_of(model, 5);
        auto result = fight::player_damage(*this, *slot, model->record, bullet_kind, to_int(arg(0)) != 0, defense_down);
        if (model->battle.flags && !one_hit_for(context->shooter))
            if (auto* models = get<ModelCtrlManager>())
                result.damage = models->variant_hit(*this, *model, context->shooter, result.damage, result.attribute,
                                                    context->assisted_pistol || bullet_kind / 10000 == 4);
        // Rebalancing option, then the one-hit cheat (all the target's HP;
        // online the shooter slot's staff one-hit, 0.2.6).
        if (cheats().damage_dealt != 100 && result.damage > 0)
            result.damage = std::max(1, int(std::int64_t(result.damage) * cheats().damage_dealt / 100));
        // A guest in a low area can finish what the host's ordinary hit
        // could finish. No extra roll or bonus. Crates keep their own rules.
        if ((slot->stats.lowered() || timed_run().competitive()) && model->category == "ENEMY")
            result.damage = std::min(result.damage, guest_hit_limit(*this, *model, defense_down));
        if (one_hit_for(context->shooter) && result.damage > 0) result.damage = std::max(result.damage, model->hp);
        context->damage = result.damage;
        context->attribute = result.attribute;
        context->damage_flag = result.flag;
        // HPDRAIN / MPDRAIN of the weapon chips return a share of weapon damage.
        if (bullet_kind / 10000 != 4 && result.damage > 0) {
            auto* sys = get<GameSystem>();
            auto& player = sys->players[std::size_t(context->shooter)];
            auto share = [&](int percent, std::uint8_t& rest) {
                if ((play_rules() & play_rule::kFightRules) && player.hp > 0) return fight::drain_share(result.damage, percent, rest);
                return result.damage * percent / 100;
            };
            if (slot->stats.hp_drain && !timed::active_weekly_rules(timed_run()).no_healing)
                sys->change_hp(*this, context->shooter, share(slot->stats.hp_drain, player.hp_rest));
            if (slot->stats.mp_drain) sys->change_mp(*this, context->shooter, share(slot->stats.mp_drain, player.mp_rest));
        }
        return number(result.damage);
    }
    if (method == "BLTgetDamageRank") {
        auto* model = context_model();
        FightResult result;
        if (context) result = {context->damage, context->attribute, context->damage_flag};
        return number(fight::damage_rank(to_int(arg(0)), model ? model->max_hp : 0, result, to_int(arg(1)) != 0, bullet_kind));
    }
    if (method == "BLPgetAttackZokusei") {
        // 802EF518: FIGHTCALC GETPATKZOKUSEI of the shooter and bullet, kept
        // as the hit's attribute (80535A58, 0x802EF58C) and named by the
        // BLTgetAttributeStr helper 802EEA2C.
        static const char* names[] = {"fire", "ice", "thunder", "dark"};
        const auto* slot = shooter_slot();
        const int attribute = slot ? fight::player_attack_attribute(*this, *slot, bullet_kind) : -1;
        if (context) context->attribute = attribute;
        return string_result(attribute >= 0 && attribute < 4 ? names[attribute] : "common");
    }
    if (method == "BLTgetAttributeStr") {
        static const char* names[] = {"fire", "ice", "thunder", "dark"};
        const int attribute = context ? context->attribute : -1;
        return string_result(attribute >= 0 && attribute < 4 ? names[attribute] : "common");
    }
    if (method == "BLTcalcEXPUp") {
        auto* model = context_model();
        auto* sys = get<GameSystem>();
        if (!model || !sys || !context || model->battle.has(battle::echo)) return number(0);
        const int killer = context->shooter_name.starts_with('p') ? context->shooter : -1;
        // A monster /spawn made pays its EXP and nothing else: the kill
        // counters, and with them the achievements, the quests and the board
        // of defeated enemies, all start from this event.
        if (timed_run().finals() && !model->staff_spawned) timed_boss(model->record, model->info_name);
        if (port_events_enabled() && !model->staff_spawned && !timed_run().finals()) {
            // The original enemy's RARITY selects the crown (i_rareicon,
            // SETRAREICON). Its status may already be clear at 0 HP. A
            // script can also set that status independently of the record.
            const auto* db = get<DatabaseManager>();
            const bool crowned = context->crowned_on_hit || (model->status && model->status->timer[10] != 0) ||
                                 (db && db->number("enemy", model->record, "RARITY").value_or(0) > 0);
            port_event({PortEvent::Kind::enemy_defeated, killer, model->record, crowned ? 1 : 0, model->info_name});
        }
        const int gain = sys->experience_up(*this, killer, model->record, model->battle.reward());
        return number(gain);
    }
    if (method == "BLTcalcSkillUp") {
        if (const auto* model = context_model(); model && model->battle.has(battle::echo)) return {};
        // 802EF198: P2ESKILLUP for a player shooter (hit flag, critical).
        if (shooter_slot()) fight::skill_up(*this, context->shooter, bullet_kind, to_int(arg(0)), to_int(arg(1)));
        return {};
    }
    if (method == "MDLdspDamage" || method == "MDLdspDamageP" || method == "MDLdspExp") {
        // 802EAE28..48: floating damage / player damage / EXP numbers at the model.
        const int value = to_int(arg(0));
        if (method != "MDLdspExp") {
            // (DW4_TRACE_DAMAGE: the shooter and the bullet kind too, a test aid.)
            static const bool by = std::getenv("DW4_TRACE_DAMAGE") != nullptr;
            log("damage " + std::to_string(value) + (context ? " -> " + context->name : std::string()) +
                (by && context ? " by " + context->shooter_name + "#" + std::to_string(context->shooter) + " kind " + std::to_string(context->bullet_kind)
                               : std::string()));
        }
        if (auto* model = context_model(); model && model->node) {
            const auto& m = model->node->matrix;
            show_number(*this, method == "MDLdspDamage" ? 0 : method == "MDLdspDamageP" ? 3 : 1, value, Vec3f{m(3, 0), m(3, 1), m(3, 2)});
        }
        return {};
    }
    if (method.starts_with("BLTget") && method.ends_with("Time")) {
        // P2E* status times (802EEA64..802EF050): stun after any hit; the
        // others only for their technique (kind 4xxxx with its family).
        const auto* slot = shooter_slot();
        auto* model = context_model();
        if (!slot || !model) return number(0);
        const std::string what = opt_string(arg(0)).value_or("");
        auto technique = [&](int family) { return bullet_kind / 10000 == 4 && bullet_kind % 10000 == family; };
        if (method == "BLTgetStunTime")
            return number(fight::player_stun_time(*this, slot->stats, model->record, model->max_hp, to_int(arg(0))));
        if (method == "BLTgetPoisonTime")
            return number(technique(20) ? fight::player_poison(*this, *slot, model->record, bullet_kind, what) : 0);
        if (method == "BLTgetSleepTime")
            return number(technique(90) ? fight::player_sleep_time(*this, *slot, model->record, bullet_kind) : 0);
        if (method == "BLTgetBindTime")
            return number(technique(95) ? fight::player_sleep_time(*this, *slot, model->record, bullet_kind) : 0);
        if (method == "BLTgetAttackDownTime")
            return number(technique(70) ? fight::player_attack_down(*this, *slot, model->record, bullet_kind, what) : 0);
        if (method == "BLTgetPowerDownTime")
            return number(technique(85) ? fight::player_power_down(*this, *slot, model->record, bullet_kind, what) : 0);
        return number(0);
    }
    // Enemy-to-player hits (E2P*): the target is the player RAM, the shooter's
    // GETRECNO is its enemy record.
    auto target_stats = [&]() -> const GameSystem::Stats* {
        auto* sys = get<GameSystem>();
        auto* model = context_model();
        if (!sys || !model || !model->is_player) return nullptr;
        auto& slot = sys->players[std::size_t(std::clamp(model->index, 0, 3))];
        if (!slot.stats.ready) sys->prepare_player(*this, model->index);
        return &slot.stats;
    };
    auto shooter_record = [&]() {
        auto* models = get<ModelCtrlManager>();
        const auto* shooter = models && context ? models->find(context->shooter_name, context->shooter) : nullptr;
        return shooter ? std::max(shooter->record, 0) : -1;
    };
    if (method == "BLPisHitCheck") {
        const auto* stats = target_stats();
        return number(!stats || fight::enemy_hits(*this, *stats, shooter_record(), bullet_kind) ? 1 : 0);
    }
    if (method == "BLPcalcKoukaMagic") {
        // 802EFC64: P2PKOUKAMAGIC of the support bullet that reached a player.
        auto* model = context_model();
        if (!model || !model->is_player || !context) return number(0);
        return number(fight::support_magic(*this, model->index, context->shooter, bullet_kind));
    }
    if (method == "BLPgetDamageValue") {
        const auto* stats = target_stats();
        auto* model = context_model();
        if (!stats || !model || !context) return number(0);
        auto* models = get<ModelCtrlManager>();
        auto* shooter = models && context ? models->find(context->shooter_name, context->shooter) : nullptr;
        auto result = fight::enemy_damage(*this, *stats, model->max_hp, shooter_record(), bullet_kind, down_of(shooter, 4),
                                          down_of(shooter, 1));
        if (cheats().damage_taken != 100 && result.damage > 0)
            result.damage = std::max(1, int(std::int64_t(result.damage) * cheats().damage_taken / 100));
        context->damage = result.damage;
        context->attribute = result.attribute;
        context->damage_flag = result.flag;
        return number(result.damage);
    }
    if (method == "BLPgetDamageRank") {
        auto* model = context_model();
        FightResult result;
        if (context) result = {context->damage, context->attribute, context->damage_flag};
        return number(fight::enemy_damage_rank(*this, bullet_kind, to_int(arg(0)), to_int(arg(1)), model ? model->max_hp : 0, result));
    }
    if (method.starts_with("BLPget") && method.ends_with("Time")) {
        // E2P* status times (802EF68C..802EFB78) of the attacking enemy.
        auto* sys = get<GameSystem>();
        auto* model = context_model();
        if (!sys || !model || !model->is_player || !target_stats()) return number(0);
        const int slot = std::clamp(model->index, 0, 3);
        const auto& player = sys->players[std::size_t(slot)];
        const int record = shooter_record();
        const std::string what = opt_string(arg(0)).value_or("");
        if (method == "BLPgetStunTime") {
            auto* models = get<ModelCtrlManager>();
            auto* shooter = models && context ? models->find(context->shooter_name, context->shooter) : nullptr;
            return number(fight::enemy_stun_time(*this, player, record, bullet_kind, to_int(arg(0)), to_int(arg(1)), down_of(shooter, 2)));
        }
        if (method == "BLPgetPoisonTime") return number(fight::enemy_poison(*this, player, bullet_kind, what));
        if (method == "BLPgetSleepTime") return number(fight::enemy_sleep_time(*this, player.stats, record, bullet_kind));
        if (method == "BLPgetBindTime") return number(fight::enemy_bind_time(*this, player.stats, record, bullet_kind));
        if (method == "BLPgetAttackDownTime") return number(fight::enemy_attack_down(*this, slot, record, bullet_kind, what));
        if (method == "BLPgetPowerDownTime") return number(fight::enemy_power_down(*this, slot, record, bullet_kind, what));
        return number(0);
    }

    // --- System queries ---
    if (method == "SYSgetArea") return number(area());
    if (method == "SYSgetCountry") return number(country());
    if (method == "SYSgetIsPackOnly") return number(1);
    if (method == "SYSgetTarget") return number(2); // 802EBC98
    if (method == "SYSctlShinka") {
        // 802EC590: GETEXP / GETLEVEL of a reached species (-1 otherwise);
        // SETSHINKA marks one reached (1 when it was new).
        auto* sys = get<GameSystem>();
        const std::string op = opt_string(arg(0)).value_or("");
        const int species = to_int(arg(2));
        // Stage scripts may unlock only species from the retail shinka table.
        if (!sys || species < 0 || species >= extra_forms::first) return number(0);
        auto& player = sys->players[std::size_t(std::clamp(to_int(arg(1)), 0, 3))];
        const bool reached = playable_forms::reached(*this, to_int(arg(1)), player, species);
        if (op == "GETEXP") return number(reached ? player.base_exp[std::size_t(species)] : -1);
        if (op == "GETLEVEL") return number(reached ? player.base_level[std::size_t(species)] : -1);
        if (op == "SETSHINKA") {
            if (reached) return number(0);
            player.base_isuse[species] = 1;
            if (port_events_enabled())
                port_event({PortEvent::Kind::form_reached, std::clamp(to_int(arg(1)), 0, 3), species, 0, {}});
            return number(1);
        }
        return number(0);
    }
    if (method == "PLAYERgetPosStr") {
        // 802EE36C: the player's position moved by a local offset; nil
        // without the player.
        Packet packet;
        messenger().send(*this, "PLAYER", std::nullopt, to_int(arg(0)), "GETMATRIX", packet);
        if (packet.matrices.empty()) return {Lua4Value{}};
        const auto& m = packet.matrices[0];
        const float x = float(to_number(arg(1))), y = float(to_number(arg(2))), z = float(to_number(arg(3)));
        // (float sums as before, each to double as printf's argument promotion did.)
        const float px = m(3, 0) + x * m(0, 0) + y * m(1, 0) + z * m(2, 0);
        const float py = m(3, 1) + x * m(0, 1) + y * m(1, 1) + z * m(2, 1);
        const float pz = m(3, 2) + x * m(0, 2) + y * m(1, 2) + z * m(2, 2);
        return string_result(dw4::sim::vector_text(px, py, pz));
    }
    if (method == "PLAYERgetDataStr") {
        // 802EE240: PLAYERPOINT GETMATRIXDIRECT as a placement, the heading
        // in degrees plus the given angle.
        Packet packet;
        packet.ints = {to_int(arg(0)), to_int(arg(1))};
        messenger().send(*this, "PLAYERPOINT", std::nullopt, -1, "GETMATRIXDIRECT", packet);
        const Mat4 m = packet.matrices.empty() ? Mat4{} : packet.matrices[0];
        const float yaw = dw4::sim::atan2(m(2, 0), m(2, 2)) * 57.29578f + float(to_number(arg(2)));
        return string_result(dw4::sim::vector_text(m(3, 0), m(3, 1), m(3, 2)) + "/V<0," + dw4::sim::format_number("%", 'f', yaw) + ",0>");
    }
    if (method == "SYSgetRandom") {
        // 802EBCA8: the system generator modulo the limit.
        const auto limit = std::max(1, to_int(arg(0), 1));
        return number(double(fight::random() % std::uint32_t(limit)));
    }
    if (method.starts_with("MAT")) {
        if (auto* mats = get<MatCtrlManager>()) {
            std::vector<Lua4Value> out;
            if (mats->script_call(*this, method, args, out)) return out;
        }
    }
    if (auto* sys = get<GameSystem>()) {
        std::vector<Lua4Value> out;
        if (sys->script_call(*this, method, args, out)) return out;
    }
    note("script method be:" + method);
    // Unknown queries answer 0 so numeric comparisons in the original
    // scripts keep running; the call is reported as unimplemented.
    return number(0);
}

} // namespace dw4::engine
