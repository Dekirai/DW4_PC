// Seamless online co-op, own windows and scenes (docs/SEAMLESS.md 5.3, round
// 63): online, outside the hub and UI stages, a member's status window and its
// local scenes (NPC talks and map recorders, the hit_n_* scripts) belong to
// that member alone. They run in the simulation like everything else - every
// engine of the instance runs them with the member's sealed pads - but they
// pause nothing and show only on the member's own screen:
//
// - Inside a member's scope (Engine::SceneScope: its window's run, the script
//   run of its scene, the demo works and posts these start) the messenger
//   narrows the instance-wide commands to the member (PLAYER -1 OFCTRL /
//   ONCTRL: its player stands without its input but keeps its control, so it
//   can be hit), keeps the protective ones from the instance (ENEMY -1 OFCTRL
//   / ONCTRL, every category freeze, GENERATER, the quest timer's stop),
//   turns STAGECTL PADINPUT into the member's own pad switch and LAYERCTL
//   into its own picture's layer filter.
// - The window models and cursors it addresses are the member's own copies
//   ("i_messwn@1"): the model's subtree cloned under the same parent (a new
//   child of its action switch) with its own MODELCTRL, ACTION and SELECTCTRL
//   RAMs, made on first use, the same on every machine. Text lines are copied
//   the same way (TextCtlManager). So two or more members can have windows at
//   once, and an instance-wide scene keeps the originals.
// - Every machine's picture leaves out the other members' copies and applies
//   only its own member's layer filter; only its own copies' sound effects
//   play (SoundManager's listener).
//
// Offline, in hub stages and with online off nothing here acts: no scope is
// ever entered, so the messenger, the managers and the picture run the
// original code (det.sh, the story runs and the save state suite prove it).
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <cstring>

namespace dw4::engine {

namespace {

// The models a member's own window or scene draws as its own copies: the
// interface models (i_*, j_*) and the NPC portrait of a talk window (n_*ic),
// but not the HUD and the other overlays every member shares (the status
// panels and their icons, damage and item numbers, the get-item panels, the
// boss HP, the quest timer and name, the exit prompt, the evolution overlays).
bool own_copy_model(std::string_view name) {
    if (name.find('@') != std::string_view::npos) return false; // a copy already
    if (name.starts_with("n_") && name.ends_with("ic")) return true;
    if (!name.starts_with("i_") && !name.starts_with("j_")) return false;
    static constexpr std::string_view shared[] = {"i_stpnl",   "i_stdownic", "i_wzsl",     "i_dmgnum",  "i_pcdmgnum", "i_bitnum",
                                                  "i_expnum",  "i_getitempnl", "i_rareicon", "i_bcnumic", "i_pcnumic",  "i_bosshp",
                                                  "i_timenm",  "i_questnm",  "i_zzstchg",  "i_digilf",  "i_evo",      "i_pointcur",
                                                  "i_breakcur"};
    for (const auto prefix : shared)
        if (name.starts_with(prefix)) return false;
    return true;
}

std::string copy_name(std::string_view name, int slot) { return std::string(name) + "@" + char('0' + slot); }

constexpr std::uint8_t bit(int slot) { return std::uint8_t(1u << slot); }

Node* parent_of(Node* from, const Node* child, int depth = 0) {
    if (!from || depth > 96) return nullptr;
    for (auto* c : from->children) {
        if (c == child) return from;
        if (auto* found = parent_of(c, child, depth + 1)) return found;
    }
    return nullptr;
}

} // namespace

bool Engine::scenes_scoped() const { return online_.enabled && !hub_stage(stage_name_); }

int Engine::own_copy_slot(std::string_view name) {
    // (copy_name's form: no original name of the game ends in "@" and a digit.)
    if (name.size() < 3 || name[name.size() - 2] != '@') return -1;
    const char c = name.back();
    return c >= '0' && c <= '3' ? c - '0' : -1;
}

std::string_view Engine::own_copy_source(std::string_view name) {
    return own_copy_slot(name) >= 0 ? name.substr(0, name.size() - 2) : name;
}

Engine::SceneScope::SceneScope(Engine& engine, int slot)
    : engine_(engine), saved_scope_(engine.scene_scope_), saved_trigger_(engine.trigger_slot_) {
    const int scope = slot >= 0 && slot < 4 ? slot : -1;
    engine.scene_scope_ = scope;
    engine.messenger_.set_scope(scope);
    engine.demo_.set_scope(scope);
    // (Its pad redirect: an index-0 window of the scope reads the member's pad, 7.4.)
    if (scope >= 0) engine.set_trigger(scope);
}

Engine::SceneScope::~SceneScope() {
    engine_.scene_scope_ = saved_scope_;
    engine_.messenger_.set_scope(saved_scope_);
    engine_.demo_.set_scope(saved_scope_);
    if (engine_.trigger_slot_ != saved_trigger_) engine_.set_trigger(saved_trigger_);
}

void Engine::set_view_slot(int slot) {
    DW4_ENGINE_ENTRY(write);
    view_slot_ = slot < 0 || slot > 3 ? 0 : slot;
    if (auto* sound = get<SoundManager>()) sound->set_listener_slot(online_.enabled ? view_slot_ : -1);
}

bool Engine::scope_message(std::string_view category, std::optional<std::string_view>& name, std::int32_t& index,
                           std::string_view command, Packet& packet, std::string& storage) {
    const int slot = scene_scope_;
    if (slot < 0) return true;
    // The original's protection of a window or talk: the instance's freezes
    // (every category's ONFREEZE / OFFREEZE to all its RAMs, the generators),
    // the enemies' control and the quest timer's stop. None of it reaches the
    // instance: it plays on, and the member can be hit.
    if ((command == "ONFREEZE" || command == "OFFREEZE") && (index == -1 || !name || category == "GENERATER")) return false;
    if (category == "ENEMY" && index == -1 && (command == "OFCTRL" || command == "ONCTRL")) return false;
    if (name && name->starts_with("i_timenm") && (command == "SQ_STOP" || command == "SQ_RESTART")) return false;
    // The instance's music stays (the status window and the talks do not
    // change it; SoundManager keeps a scope's BGM starts out as well).
    if (category == "SOUND" && (command == "BGMSTOP" || command == "ENVSTOP" || command == "SESTOP")) return false;
    // Every player's control: the member's own player stands without its
    // input instead (it keeps its control: it can be hit, hold_own_input);
    // another member's player is not the scene's.
    if (category == "PLAYER" && (command == "OFCTRL" || command == "ONCTRL")) {
        if (index == -1 || index == slot) hold_own_input(slot, false, command == "OFCTRL");
        return false;
    }
    // Every model's control (a talk's demo hands it back to all, stag0302's
    // Gekomon demo00.lua): only the member's own player, as above - another
    // member frozen in its exit prompt stays frozen.
    if (category == "MODELCTRL" && !name && index == -1 && (command == "OFCTRL" || command == "ONCTRL")) {
        hold_own_input(slot, false, command == "OFCTRL");
        return false;
    }
    // Any other command to every player (that demo's PLAYER -1 SQ_WAIT): the
    // member's own player alone; the others play on.
    if (category == "PLAYER" && index == -1) index = slot;
    // The pad input: the member's own pad.
    if (category == "STAGECTL" && command == "PADINPUT") {
        const bool off = !packet.strings.empty() && packet.string(0) == "DISABLE";
        if (off) scoped_pads_off_ |= bit(slot);
        else scoped_pads_off_ &= std::uint8_t(~bit(slot));
        return false;
    }
    // The layers: the member's own picture.
    if (category == "LAYERCTL" && command == "SWITCH") {
        if (packet.strings.size() < 2) return false;
        const std::string group(packet.string(0));
        const auto mode = packet.string(1);
        auto& off = scoped_layers_off_[std::size_t(slot)];
        const auto found = std::find(off.begin(), off.end(), group);
        const bool hidden = found != off.end();
        const bool hide = mode == "CLR" || mode == "DISPOFF" ? true : mode == "SET" || mode == "DISPON" ? false : mode == "FLIP" ? !hidden : hidden;
        if (group == "ALL") {
            off.clear();
            if (hide) off.push_back("ALL");
        } else if (hide && !hidden) {
            off.push_back(group);
        } else if (!hide && hidden) {
            off.erase(found);
        }
        return false;
    }
    // The member's own copies of the window models and cursors.
    if (name && own_copy_model(*name) && (category == "MODELCTRL" || category == "ACTION" || category == "SELECTCTRL")) {
        if (index == -1) {
            if (const auto* models = get<ModelCtrlManager>())
                for (const auto& ram : models->rams())
                    if (ram->info_name == *name) make_window_copy(*name, ram->index, slot);
        } else {
            make_window_copy(*name, index, slot);
        }
        storage = copy_name(*name, slot);
        name = storage;
    }
    return true;
}

Node* Engine::clone_subtree(const Node* root, std::unordered_map<const Node*, Node*>& map) {
    if (!root) return nullptr;
    if (const auto found = map.find(root); found != map.end()) return found->second;
    auto copy = std::make_unique<Node>(*root);
    Node* node = copy.get();
    copy_nodes_.push_back(std::move(copy));
    map[root] = node;
    for (auto& child : node->children) child = clone_subtree(child, map);
    for (auto& appearance : node->appearance_roots)
        if (const auto found = map.find(appearance); found != map.end()) appearance = found->second;
    if (node->copy_source)
        if (const auto found = map.find(node->copy_source); found != map.end()) node->copy_source = found->second;
    if (node->copy_actor)
        if (const auto found = map.find(node->copy_actor); found != map.end()) node->copy_actor = found->second;
    return node;
}

// The member's own copy of a window model's RAM `index`: its subtree (the
// action switch's child that holds it, a new child of that switch, hidden
// until its action shows it) and its MODELCTRL, ACTION and SELECTCTRL RAMs
// under the name "name@slot". false: the model has no such RAM.
bool Engine::make_window_copy(std::string_view name, int index, int slot) {
    const std::string copy = copy_name(name, slot);
    const std::string key = copy + "#" + std::to_string(index);
    if (copies_made_.contains(key)) return true;
    auto* models = get<ModelCtrlManager>();
    auto* actions = get<ActionManager>();
    auto* selects = get<SelectCtrlManager>();
    auto* model = models ? models->find(name, index) : nullptr;
    const auto* action = actions ? actions->find(name, index) : nullptr;
    const bool select = selects && selects->has(name, index);
    if (!model && !action && !select) return false;
    copies_made_.insert(key);
    std::unordered_map<const Node*, Node*> map;
    Node* parent = nullptr;
    Node* root = nullptr;
    std::size_t child = 0;
    if (action && action->switch_node && action->switch_child < action->switch_node->children.size()) {
        parent = action->switch_node;
        root = clone_subtree(parent->children[action->switch_child], map);
    } else if (model && model->node) {
        parent = parent_of(&global_root_, model->node);
        if (parent) root = clone_subtree(model->node, map);
    }
    if (parent && root) {
        parent->children.push_back(root);
        child = parent->children.size() - 1;
        if (parent->kind == NodeKind::switch_node) parent->set_child_enabled(child, false);
        copies_.push_back({parent, root, slot});
    }
    const auto remap = [&](const Node* node) -> Node* {
        if (!node) return nullptr;
        const auto found = map.find(node);
        return found != map.end() ? found->second : nullptr;
    };
    if (model) models->add_copy(*this, *model, copy, remap);
    if (action) actions->add_copy(*this, *action, copy, remap, child);
    if (select) selects->add_copy(*this, name, index, copy);
    journal({0, TopologyEntry::window_copy, std::string(name), {}, index, slot});
    if (static const bool trace = std::getenv("DW4_TRACE_SCENES") != nullptr; trace)
        log("own copy " + key + (root ? " (" + std::to_string(map.size()) + " nodes)" : " (no subtree)"));
    return true;
}

Node* Engine::scene_copy_line(const Node* child, const Node* line, Node* parent, std::size_t& index) {
    if (!child || !line || !parent || scene_scope_ < 0) return nullptr;
    std::unordered_map<const Node*, Node*> map;
    Node* root = clone_subtree(child, map);
    const auto found = map.find(line);
    if (!root || found == map.end()) return nullptr;
    Node* copy = found->second;
    // A line's colour is its own (TEXTCTL COLOR edits the line node's colour
    // attributes; the copy's are copies).
    for (auto& attribute : copy->attributes) {
        if (!attribute || attribute->kind != AttrKind::color) continue;
        copy_attributes_.push_back(std::make_unique<Attribute>(*attribute));
        attribute = copy_attributes_.back().get();
    }
    parent->children.push_back(root);
    index = parent->children.size() - 1;
    if (parent->kind == NodeKind::switch_node) parent->set_child_enabled(index, false);
    copies_.push_back({parent, root, scene_scope_});
    return copy;
}

void Engine::clear_scene_copies() {
    for (const auto& copy : copies_)
        if (copy.parent) std::erase(copy.parent->children, copy.root);
    copies_.clear();
    copies_made_.clear();
    copy_nodes_.clear();
    copy_attributes_.clear();
    scoped_pads_off_ = 0;
    own_window_hold_ = own_scene_hold_ = 0;
    for (auto& layers : scoped_layers_off_) layers.clear();
}

namespace {

// The stage globals a talk keeps its state in (Engine::talk_globals_): set by
// the hit_n_* scripts and func.lua's funcOpenMessage, read by the scripts the
// talk's DMsetLua records load (n_*.lua, itemchange*.lua) and by func.lua's
// funcOneMessage / funcChoiceMessage / funcCloseMessage when those build
// their records. The stage's own state globals (g_lFLG*, g_IFLG*, ...) are not
// among them: what a talk sets there is the instance's.
constexpr std::array<std::string_view, 7> kTalkGlobalNames{"g_npcRamNo", "g_messPlayerNo", "g_talk",  "g_SItemDB",
                                                           "g_SItemID",  "g_TItemDB",      "g_TItemID"};

} // namespace

void Engine::switch_talk_globals(int side) {
    static_assert(kTalkGlobalNames.size() == kTalkGlobals);
    if (!lua_ || side == talk_globals_side_) return;
    auto& from = talk_globals_[std::size_t(talk_globals_side_ >= 0 && talk_globals_side_ < 4 ? talk_globals_side_ : 4)];
    auto& to = talk_globals_[std::size_t(side >= 0 && side < 4 ? side : 4)];
    for (std::size_t i = 0; i < kTalkGlobals; ++i) {
        // (Numbers, strings and nil only: the talks keep nothing else there,
        // and a table kept outside the VM would not survive a collection.)
        const auto value = lua_->get_global(kTalkGlobalNames[i]);
        const auto type = value.type();
        if (type == Lua4Type::Nil || type == Lua4Type::Number || type == Lua4Type::String) from[i] = value;
        else from[i].reset();
        // (A side without a value of its own yet sees the one it finds.)
        if (to[i]) lua_->set_global(std::string(kTalkGlobalNames[i]), *to[i]);
    }
    talk_globals_side_ = side;
}

void Engine::run_own_talk(int slot, const std::string& script) {
    const SceneScope scope(*this, slot);
    // Talks wait for each other, as in the original's one talk at a time:
    // what they change is often the instance's (the common FLAGFOLDER an
    // exchange takes its key item from, a quest a Digi-Elf starts, a story
    // flag), and the original never decides one talk while another one's
    // decision is still to come. Another member's own talk makes this hit
    // script's DMgetCount nonzero (its busy path: the NPC only takes the
    // hit); its own status window and other members' windows do not.
    for (int other = 0; other < 4; ++other)
        if (other != slot && own_scene_running(other)) talk_waits_ = true;
    run_script(script);
    talk_waits_ = false;
}

void Engine::refresh_scoped_pads() const {
    // (The sticks by their bits: 0 equals -0, and an unequal NaN itself.)
    const auto same = [](const PadState& a, const PadState& b) {
        return a.connected == b.connected && std::memcmp(&a.left, &b.left, sizeof a.left) == 0 &&
               std::memcmp(&a.right, &b.right, sizeof a.right) == 0 && a.left_directions == b.left_directions &&
               a.right_directions == b.right_directions && a.buttons == b.buttons;
    };
    const auto& states = pads_.states();
    for (std::size_t s = 0; s < 4; ++s) {
        const PadState& now = scoped_pads_off_ & bit(int(s)) ? kFifthPads[s] : states[s];
        if (!same(scoped_pads_[s], now)) scoped_pads_[s] = now;
    }
}

void Engine::hold_own_input(int slot, bool window, bool on) {
    DW4_ENGINE_ENTRY(write);
    if (slot < 0 || slot > 3) return;
    auto& mask = window ? own_window_hold_ : own_scene_hold_;
    if (on) mask |= bit(slot);
    else mask &= std::uint8_t(~bit(slot));
}

void Engine::release_scene_holds() {
    if (!own_scene_hold_) return;
    for (int slot = 0; slot < 4; ++slot)
        if ((own_scene_hold_ & bit(slot)) && !own_scene_running(slot)) own_scene_hold_ &= std::uint8_t(~bit(slot));
}

bool Engine::own_window_open(int slot) const {
    const auto* windows = get<SubWindowManager>();
    return windows && windows->own_window_open(slot);
}

bool Engine::own_scene_running(int slot) const {
    return slot >= 0 && slot < 4 && demo_.running_for(slot) != demo_.running_unscoped();
}

std::uint8_t Engine::busy_slots() const {
    std::uint8_t busy = 0;
    for (int slot = 0; slot < 4; ++slot)
        if (own_window_open(slot) || own_scene_running(slot)) busy |= bit(slot);
    return busy;
}

void Engine::end_own_scenes(int slot) {
    DW4_ENGINE_ENTRY(write);
    if (slot < 0 || slot > 3) return;
    if (auto* windows = get<SubWindowManager>()) windows->end_own_window(*this, slot);
    demo_.drop_scope(slot);
    // (Posted messages of the scope still arrive: they reach the member's own
    // copies, which nobody sees, and its slot, which no player holds.)
    scoped_pads_off_ &= std::uint8_t(~bit(slot));
    own_window_hold_ &= std::uint8_t(~bit(slot));
    own_scene_hold_ &= std::uint8_t(~bit(slot));
    if (scoped_pads_off_) refresh_scoped_pads(); // (a LEAVE comes between two steps)
    scoped_layers_off_[std::size_t(slot)].clear();
    // Its own floor map goes (removed, not only hidden as below).
    leave_floor_maps(slot);
    // Its copies hide: a member who joins this slot later starts with its own
    // copies hidden (their actions show them again on use).
    for (const auto& copy : copies_)
        if (copy.slot == slot && copy.parent && copy.parent->kind == NodeKind::switch_node)
            for (std::size_t i = 0; i < copy.parent->children.size(); ++i)
                if (copy.parent->children[i] == copy.root) copy.parent->set_child_enabled(i, false);
}

// The floor map of a dungeon floor (j_map<floor>, KIND_MAPBASE) and its
// cursors (j_mapcur, KIND_MAPCURSOR, a RAM per player number;
// ModelCtrlManager's class updates scroll the map and open, place and close
// the cursors). start.lua (once the floor's map was read) and the map
// recorder's hit script generate a cursor for every joined player that has
// none: on the instance's map, or in the reader's own scene on the reader's
// own copies ("j_map101b1@1", "j_mapcur@1"). A member who joins mid-floor
// runs neither script (the original has no such join), so he gets his
// cursor here on every map there is; the class update opens it at his place
// in the next step. Without it the joiner saw the instance's map without his
// own marker, and the others' own maps lacked it as well.
void Engine::join_floor_maps(int slot) {
    auto* models = get<ModelCtrlManager>();
    if (!models || slot < 0 || slot > 3) return;
    std::string cursor;
    std::vector<int> owners; // -1: the instance's map, else the member whose own copy it is
    for (const auto& ram : models->rams()) {
        const auto kind = ram->info.str(7);
        if (kind == "KIND_MAPCURSOR" && cursor.empty() && own_copy_slot(ram->info_name) < 0) cursor = ram->info_name;
        if (kind == "KIND_MAPBASE" && ram->generated) owners.push_back(own_copy_slot(ram->info_name));
    }
    if (cursor.empty()) return;
    for (const int owner : owners) {
        std::string name = cursor;
        if (owner >= 0) {
            if (!make_window_copy(cursor, slot, owner)) continue;
            name = copy_name(cursor, owner);
        }
        const auto* ram = models->find(name, slot);
        if (!ram || ram->generated) continue; // (a closed one, SQ_CLOSE, of a slot taken again reopens by itself)
        Packet generate;
        messenger_.send(*this, "MODELCTRL", std::string_view(name), slot, "GENERATE", generate);
    }
}

// A member who leaves takes his own floor map with him: his own copies of the
// map and of every cursor on it are removed (MODELCTRL REMOVE), where his
// other copies only hide (end_own_scenes). They are the one kind of own copy
// that outlives the scene that made it: the class updates keep running them,
// so a present player's cursor on the leaver's map kept blinking (each blink
// starts its action, which shows the hidden copy again), and a member who
// takes the slot later found that map live when he read the recorder
// (MDLisLive), so it never opened for him. The leaver's cursors on the other
// maps close by themselves (the class update: player gone, SQ_CLOSE).
void Engine::leave_floor_maps(int slot) {
    auto* models = get<ModelCtrlManager>();
    if (!models || slot < 0 || slot > 3) return;
    std::vector<std::pair<std::string, int>> gone;
    for (const auto& ram : models->rams()) {
        if (!ram->generated || own_copy_slot(ram->info_name) != slot) continue;
        const auto kind = ram->info.str(7);
        if (kind == "KIND_MAPBASE" || kind == "KIND_MAPCURSOR") gone.emplace_back(ram->info_name, ram->index);
    }
    for (const auto& [name, index] : gone) {
        Packet remove;
        messenger_.send(*this, "MODELCTRL", std::string_view(name), index, "REMOVE", remove);
    }
}

bool Engine::scoped_picture_filter() const {
    for (const auto& copy : copies_)
        if (copy.slot != view_slot_) return true;
    return !scoped_layers_off_[std::size_t(view_slot_)].empty();
}

void Engine::scoped_picture_hidden(std::vector<const Node*>& out) {
    for (const auto& copy : copies_)
        if (copy.slot != view_slot_ && copy.root) out.push_back(copy.root);
    const auto& off = scoped_layers_off_[std::size_t(view_slot_)];
    if (off.empty()) return;
    if (const auto* layers = get<LayerManager>()) {
        if (std::find(off.begin(), off.end(), "ALL") != off.end()) {
            for (const auto* group : layers->groups()) out.push_back(group);
            return;
        }
        // A defeat in START bypasses the status window's normal DISPON.
        // The switches are in the tick state and net fingerprint. Keep them
        // identical to older peers and limit the mask to the window's life
        // here, including when watching a survivor through its camera.
        const auto* windows = get<SubWindowManager>();
        const auto& world = SubWindowManager::status_layers;
        const bool stale = windows && !windows->own_status_covers_world(view_slot_) &&
                           std::ranges::all_of(world, [&](const char* layer) { return std::ranges::find(off, layer) != off.end(); });
        for (const auto& name : off) {
            if (stale && std::ranges::find(world, name) != std::end(world)) continue;
            if (const Node* group = layers->group(name)) out.push_back(group);
        }
    }
}

} // namespace dw4::engine
