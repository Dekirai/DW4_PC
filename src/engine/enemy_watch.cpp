#include "dw4/engine/enemy_watch.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <set>

namespace dw4::engine {
namespace {
// A body smaller than this part of its family's full size counts as not to be
// seen (the entry clips grow it from nothing).
constexpr float kSmall = 0.35f;
// The alpha compare of the scene (GREATER 0.1, RenderState::alpha_ref).
constexpr float kFaded = 0.1f;

struct Body {
    std::size_t items{};
    float alpha{};
    bool broken{};
    Vec3f lo{std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity()};
    Vec3f hi{-std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()};
    std::size_t inside{}, vertices{};
    float size() const {
        if (!(hi.x >= lo.x)) return 0;
        const float x = hi.x - lo.x, y = hi.y - lo.y, z = hi.z - lo.z;
        return std::sqrt(x * x + y * y + z * z);
    }
};

// A world point inside the camera's view volume.
bool in_picture(const Vec3f& p, const FrameCamera& camera, float widen) {
    const Vec3f e = transform_point(p, camera.view);
    const auto& m = camera.projection;
    const float x = (e.x * m(0, 0) + e.y * m(1, 0) + e.z * m(2, 0) + m(3, 0)) * widen, y = e.x * m(0, 1) + e.y * m(1, 1) + e.z * m(2, 1) + m(3, 1);
    const float z = e.x * m(0, 2) + e.y * m(1, 2) + e.z * m(2, 2) + m(3, 2), w = e.x * m(0, 3) + e.y * m(1, 3) + e.z * m(2, 3) + m(3, 3);
    return w > 0 && std::fabs(x) < w && std::fabs(y) < w && std::fabs(z) < w;
}

void add(Body& body, const DrawItem& item, const FrameCamera& camera, float widen) {
    const auto& g = *item.geometry;
    if (g.positions.empty() || g.indices.empty()) return;
    ++body.items;
    float alpha = item.state.modulate ? item.state.modulate->w : 1.0f;
    if (!item.state.modulate && item.state.blend_enabled && g.colors.empty()) alpha = item.state.color.w;
    body.alpha = std::max(body.alpha, alpha);
    const std::size_t step = std::max<std::size_t>(1, g.positions.size() / 64);
    for (std::size_t v = 0; v < g.positions.size(); v += step) {
        Vec3f p = g.positions[v];
        if (item.palette && !item.palette->empty() && g.weight_count) {
            Vec3f sum{};
            for (std::uint32_t w = 0; w < g.weight_count; ++w) {
                const float weight = g.weights[v * g.weight_count + w];
                if (weight == 0.0f) continue;
                const auto bone = std::size_t(g.blend_indices[v * g.weight_count + w]);
                if (bone >= item.palette->size()) continue;
                const Vec3f q = transform_point(p, (*item.palette)[bone]);
                sum = {sum.x + q.x * weight, sum.y + q.y * weight, sum.z + q.z * weight};
            }
            p = sum;
        }
        p = transform_point(p, item.model);
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) {
            body.broken = true;
            continue;
        }
        body.lo = {std::min(body.lo.x, p.x), std::min(body.lo.y, p.y), std::min(body.lo.z, p.z)};
        body.hi = {std::max(body.hi.x, p.x), std::max(body.hi.y, p.y), std::max(body.hi.z, p.z)};
        ++body.vertices;
        if (in_picture(p, camera, widen)) ++body.inside;
    }
}

// The way from the scene's root to `target`: what keeps it out of the picture
// (a switch or a hidden node), or that it is not in the scene at all.
bool find_path(const Node* n, const Node* target, std::vector<const Node*>& path, std::set<const Node*>& seen) {
    if (!n || !seen.insert(n).second) return false;
    path.push_back(n);
    if (n == target) return true;
    for (const auto* child : n->children)
        if (find_path(child, target, path, seen)) return true;
    path.pop_back();
    return false;
}

EnemyWatch::Why blocked(Engine& engine, const Node* node, std::string& by) {
    std::vector<const Node*> path;
    std::set<const Node*> seen;
    if (!find_path(engine.global_root(), node, path, seen)) return EnemyWatch::Why::no_scene;
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (path[i]->hidden) {
            by = path[i]->name;
            return EnemyWatch::Why::hidden_node;
        }
        if (i + 1 == path.size()) break;
        const auto& children = path[i]->children;
        const auto at = std::size_t(std::find(children.begin(), children.end(), path[i + 1]) - children.begin());
        if (!path[i]->child_enabled(at)) {
            by = path[i]->name + "/" + path[i + 1]->name;
            return EnemyWatch::Why::switched_off;
        }
    }
    return EnemyWatch::Why::no_items;
}
} // namespace

bool EnemyWatch::wanted() {
    static const bool on = std::getenv("DW4_TRACE_ENEMIES") != nullptr;
    return on;
}

const char* EnemyWatch::text(Why why) {
    static constexpr const char* names[] = {"shown", "no-node", "not-in-scene", "switched-off", "hidden-node", "no-items", "faded", "broken", "tiny", "culled", "below-floor"};
    return names[std::size_t(why)];
}

// The stage's layer groups of enemies (a scene whose name the stage's layer
// list lacks lies in the group NONE), with their switch bits.
void EnemyWatch::log_layers(Engine& engine) {
    std::string on, off;
    std::function<void(const Node*, int)> walk = [&](const Node* n, int depth) {
        if (!n || depth > 6) return;
        if (n->name == "LayerSwt") {
            for (std::size_t i = 0; i < n->children.size(); ++i) {
                const auto* group = n->children[i];
                auto& to = n->child_enabled(i) ? on : off;
                if (group->name.starts_with("e_")) to += " " + group->name + (group->children.empty() ? "(empty)" : "");
                if (group->name == "NONE")
                    for (const auto* scene : group->children) to += " NONE/" + scene->name;
            }
            return;
        }
        for (const auto* child : n->children) walk(child, depth + 1);
    };
    walk(engine.global_root(), 0);
    const std::string line = "on:" + on + " | off:" + off;
    if (line == layers_) return;
    layers_ = line;
    std::printf("[%llu] layers %s %s\n", static_cast<unsigned long long>(engine.frame()), engine.stage_name().c_str(), line.c_str());
}

// The distances of a family's AI maps (roots of the squared limits) and what
// the band beyond the last one asks for: SQ_SILENT there takes the enemy out
// of the picture until a player comes nearer.
void EnemyWatch::log_maps(Engine& engine, const ModelCtrlManager::ModelRam& ram) {
    std::string line;
    if (ram.ai_maps)
        for (std::size_t i = 0; i < ram.ai_maps->size(); ++i) {
            const auto& map = (*ram.ai_maps)[i];
            char text[128];
            std::snprintf(text, sizeof text, " %s[%.0f %.0f %.0f]", std::string(map.str(2)).c_str(), std::sqrt(map.f32(3)), std::sqrt(map.f32(4)), std::sqrt(map.f32(5)));
            line += text;
            for (const std::uint16_t band : {std::uint16_t(7), std::uint16_t(8), std::uint16_t(9), std::uint16_t(10)}) {
                line += band == 7 ? "" : "/";
                std::set<std::string> names;
                for (const auto& entry : map.list(band))
                    if (entry && names.insert(std::string(entry.str(2))).second) line += (names.size() > 1 ? "," : "") + std::string(entry.str(2));
            }
        }
    auto& known = maps_[ram.info_name];
    if (known == line) return;
    known = line;
    std::printf("aimap %s %s:%s\n", engine.stage_name().c_str(), ram.info_name.c_str(), line.c_str());
}

void EnemyWatch::frame(Engine& engine, const PictureView& view) {
    auto* models = engine.get<ModelCtrlManager>();
    if (!models || !engine.stage_active()) return;
    if (stage_ != engine.stage_name()) {
        finish(engine);
        stage_ = engine.stage_name();
    }
    log_layers(engine);
    for (auto& [key, life] : lives_) life.alive = false;
    // Every generated model whose node hangs in no scene (the enemies' own
    // techniques and their effects included).
    std::set<const Node*> in_scene;
    std::vector<const Node*> open{engine.global_root()};
    while (!open.empty()) {
        const auto* n = open.back();
        open.pop_back();
        if (!n || !in_scene.insert(n).second) continue;
        for (const auto* child : n->children) open.push_back(child);
    }
    for (const auto& ram : models->rams())
        if (ram->generated && ram->node && !ram->info_name.starts_with("e_") && !in_scene.contains(ram->node))
            ++strays_[ram->info_name + (ram->owner_name.empty() ? "" : " of " + ram->owner_name)];
    std::vector<ModelCtrlManager::ModelRam*> out;
    for (const auto& ram : models->rams())
        if (ram->generated && ram->category == "ENEMY" && (ram->info_name.starts_with("e_"))) out.push_back(ram.get());
    if (!out.empty()) {
        std::vector<DrawItem> all, picture;
        FrameCamera camera, unused;
        engine.watch_items(all, camera, false, view);
        engine.watch_items(picture, unused, true, view);
        const float widen = engine.picture_widen();
        std::map<const Node*, Body> bodies;
        std::set<const Node*> drawn;
        std::set<const Node*> nodes;
        for (const auto* ram : out) nodes.insert(ram->node);
        for (const auto& item : all)
            if (item.owner && nodes.contains(item.owner) && item.geometry) add(bodies[item.owner], item, camera, widen);
        for (const auto& item : picture)
            if (item.owner && item.geometry && !item.geometry->indices.empty()) drawn.insert(item.owner);
        std::map<std::pair<std::string, int>, std::pair<std::string, std::string>> generators;
        if (auto* manager = engine.get<GeneraterManager>())
            for (const auto& wave : manager->waves())
                for (std::size_t i = 0; i < wave.members.size() && i < wave.models.size(); ++i)
                    generators[{wave.models[i], wave.members[i]}] = {wave.name, wave.enemy};
        auto* actions = engine.get<ActionManager>();
        auto* hitland = engine.get<HitLandManager>();
        for (const auto* ram : out) {
            auto& life = lives_[{ram->info_name, ram->index}];
            if (life.samples.empty() || life.life != ram->life) {
                if (!life.samples.empty()) end(engine, life);
                life = Life{};
                life.stage = stage_;
                life.model = ram->info_name;
                life.index = ram->index;
                life.life = ram->life;
                life.born = engine.frame();
                life.entry = ram->seq_name;
                if (ram->node) life.at = {ram->node->matrix(3, 0), ram->node->matrix(3, 1), ram->node->matrix(3, 2)};
            }
            life.alive = true;
            if (life.generator.empty())
                if (const auto found = generators.find({ram->info_name, ram->index}); found != generators.end()) {
                    life.generator = found->second.first;
                    life.own = found->second.second;
                }
            Sample s;
            const auto* action = actions ? actions->find(ram->info_name, ram->index) : nullptr;
            const std::string place = ram->seq_name + "/" + (!action ? "no action" : !action->visible ? "NDSP" : action->current ? std::string(action->current->name) : "none") +
                                      (ram->frozen ? "/frozen" : "") + (ram->control_enabled ? "" : "/ofctrl");
            auto known = std::find(life.places.begin(), life.places.end(), place);
            if (known == life.places.end()) known = life.places.insert(life.places.end(), place);
            s.place = std::uint16_t(known - life.places.begin());
            s.distance = std::numeric_limits<float>::infinity();
            for (int slot = 0; ram->node && slot < 4; ++slot)
                if (const auto* p = models->player(slot); p && p->generated && p->node) {
                    const float dx = p->node->matrix(3, 0) - ram->node->matrix(3, 0), dy = p->node->matrix(3, 1) - ram->node->matrix(3, 1), dz = p->node->matrix(3, 2) - ram->node->matrix(3, 2);
                    s.distance = std::min(s.distance, std::sqrt(dx * dx + dy * dy + dz * dz));
                }
            if (ram->node) s.in_view = in_picture({ram->node->matrix(3, 0), ram->node->matrix(3, 1) + 6.0f, ram->node->matrix(3, 2)}, camera, widen);
            log_maps(engine, *ram);
            const auto body = bodies.find(ram->node);
            if (!ram->node) s.why = Why::no_node;
            else if (body == bodies.end() || body->second.items == 0) {
                std::string by;
                s.why = blocked(engine, ram->node, by);
                if (!by.empty() && life.blocked_by.find(by) == std::string::npos) life.blocked_by += (life.blocked_by.empty() ? "" : ",") + by;
            } else {
                const auto& b = body->second;
                s.size = b.size();
                s.alpha = b.alpha;
                s.in_view = b.inside * 4 > b.vertices;
                auto& full = full_size_[ram->info_name];
                full = std::max(full, s.size);
                if (b.broken) s.why = Why::broken;
                else if (b.alpha <= kFaded) s.why = Why::faded;
                else if (s.in_view && !drawn.contains(ram->node)) s.why = Why::culled;
                else if (hitland && b.vertices) {
                    // The whole body under a floor.
                    const float x = (b.lo.x + b.hi.x) * 0.5f, z = (b.lo.z + b.hi.z) * 0.5f;
                    const auto land = hitland->world().check_land({x, b.hi.y, z}, 1.0f, 60.0f, 1.0f);
                    if (land.found && land.position.y > b.hi.y) {
                        const auto under = hitland->world().check_land({x, b.lo.y + 1.0f, z}, 1.0f, 2.0f, 60.0f);
                        if (!under.found) s.why = Why::below_floor;
                    }
                }
            }
            life.samples.push_back(s);
        }
    }
    for (auto it = lives_.begin(); it != lives_.end();) {
        if (it->second.alive) {
            ++it;
            continue;
        }
        end(engine, it->second);
        it = lives_.erase(it);
    }
}

void EnemyWatch::end(Engine& engine, Life& life) {
    (void)engine;
    if (!life.samples.empty()) kept_.push_back(std::move(life));
    life = Life{};
}

void EnemyWatch::finish(Engine& engine) {
    for (auto& [key, life] : lives_) end(engine, life);
    lives_.clear();
    for (auto& life : kept_) {
        const float full = full_size_[life.model];
        std::size_t unseen = 0, first = life.samples.size(), longest = 0, later = 0;
        struct Stretch {
            Why why{};
            std::uint16_t place{};
            std::size_t from{}, count{}, view{};
            float nearest{}, farthest{}; // the nearest player's distance while it lasted
        };
        std::vector<Stretch> stretches;
        bool was_shown = false;
        std::size_t run = 0;
        for (std::size_t i = 0; i < life.samples.size(); ++i) {
            auto& s = life.samples[i];
            if (s.why == Why::shown && s.size < full * kSmall) s.why = Why::tiny;
            if (s.why == Why::shown) {
                if (!was_shown) first = i;
                was_shown = true;
                run = 0;
                continue;
            }
            ++unseen;
            if (was_shown) ++later;
            longest = std::max(longest, ++run);
            if (stretches.empty() || stretches.back().why != s.why || stretches.back().place != s.place || stretches.back().from + stretches.back().count != i)
                stretches.push_back({s.why, s.place, i, 0, 0, s.distance, s.distance});
            ++stretches.back().count;
            stretches.back().view += s.in_view ? 1 : 0;
            stretches.back().nearest = std::min(stretches.back().nearest, s.distance);
            stretches.back().farthest = std::max(stretches.back().farthest, s.distance);
        }
        std::string line;
        char head[512];
        std::snprintf(head, sizeof head, "watch %s %s %s>%s#%d life=%u born=%llu at=(%.0f,%.0f,%.0f) seq=%s frames=%zu first=%d unseen=%zu later=%zu longest=%zu full=%.1f",
                      life.stage.c_str(), life.generator.empty() ? "-" : life.generator.c_str(), life.own.empty() ? "-" : life.own.c_str(), life.model.c_str(),
                      life.index, unsigned(life.life), static_cast<unsigned long long>(life.born), life.at.x, life.at.y, life.at.z, life.entry.c_str(),
                      life.samples.size(), first == life.samples.size() ? -1 : int(first), unseen, later, longest, full);
        line = head;
        for (const auto& s : stretches) {
            std::snprintf(head, sizeof head, " | %s %zu+%zu view=%zu d=%.0f..%.0f %s", text(s.why), s.from, s.count, s.view, s.nearest, s.farthest, life.places[s.place].c_str());
            line += head;
        }
        if (!life.blocked_by.empty()) line += " | off: " + life.blocked_by;
        std::printf("%s\n", line.c_str());
    }
    kept_.clear();
    for (const auto& [name, frames] : strays_) std::printf("stray %s %s frames=%d\n", stage_.c_str(), name.c_str(), frames);
    strays_.clear();
    std::fflush(stdout);
}

} // namespace dw4::engine
