#pragma once

// Test tool (DW4_TRACE_ENEMIES=1, test runs only): which generated enemies are
// not to be seen, for how long and why. After every step each enemy that is
// generated is looked up in the scene twice, on picture-only passes that
// change nothing (Engine::watch_items): once without any culling (is there a
// body at all: drawn items, their fade, the size of the skinned body) and once
// as this machine's picture has it (a body inside the camera's view that the
// cull leaves out). One line per life when it ends or the run does:
//   watch STAGE GENERATOR own>model#i life=N born=F seq=S frames=N unseen=N ...
// followed by the stretches without a body with their reason, sequence and
// action. See docs/DEVELOPMENT.md, "Randomizer".

#include "dw4/engine/managers.hpp"
#include "dw4/engine/math.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace dw4::engine {

class Engine;
struct Node;
struct PictureView;

class EnemyWatch {
public:
    static bool wanted();
    // `view`: what the host asks of its pictures (Engine::render).
    void frame(Engine& engine, const PictureView& view);
    void finish(Engine& engine);

    enum class Why : std::uint8_t {
        shown, no_node, no_scene, switched_off, hidden_node, no_items, faded, broken, tiny, culled, below_floor, count
    };
    static const char* text(Why why);

private:
    struct Sample {
        Why why{};
        bool in_view{};
        float size{}, alpha{}, distance{}; // (distance: to the nearest player)
        std::uint16_t place{}; // index into Life::places ("sequence/action")
    };
    struct Life {
        std::string stage, generator, own, model, entry;
        int index{};
        std::uint32_t life{};
        std::uint64_t born{};
        Vec3f at{};
        std::vector<std::string> places;
        std::vector<Sample> samples;
        std::string blocked_by;
        bool alive{};
    };
    void end(Engine& engine, Life& life);
    void log_layers(Engine& engine);
    void log_maps(Engine& engine, const ModelCtrlManager::ModelRam& ram);
    std::map<std::pair<std::string, int>, Life> lives_;
    std::map<std::string, float> full_size_; // the largest body per family so far
    std::vector<Life> kept_;                 // ended before the family's size was known
    std::map<std::string, std::string> maps_; // the ranges of each family's AI maps, logged when they change
    std::map<std::string, int> strays_; // other generated models (effects, objects) outside the scene: how many frames
    std::string stage_, layers_;
};

} // namespace dw4::engine
