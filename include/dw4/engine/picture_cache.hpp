#pragma once

// What one engine's pictures keep between them (docs/ROLLBACK_D2.md, "The
// picture writes nothing"): host memory beside the engine, outside the rollback
// arena. Nothing here is ever read by the simulation, so no restore has to put
// it back, and a picture may be drawn once, never or five times a step without
// a trace in the state.
//
// The keys are addresses of the state (nodes, action RAMs). After a restore an
// address may belong to something else: that is harmless, because every value
// is made anew at each use. They lie in scratch memory (HostScratchAlloc), which
// the detectors' root scan leaves out.

#include "dw4/engine/actor.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/host_alloc.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace dw4::engine {

// A pose for a picture of an actor the step did not traverse
// (ActionManager::peek_pose).
struct ActionPeek {
    ActorPose pose;
    std::vector<Mat4> locals;
};

class PictureCache {
public:
    PictureCache() = default;
    PictureCache(const PictureCache&) = delete;
    PictureCache& operator=(const PictureCache&) = delete;

    // The buffer of a particle timer's quads, one for each of its records. It
    // keeps its address for the node's life (the smooth motion finds an item of
    // the step before by its node and geometry); the picture writes it anew.
    GeometryData& particles(const Node* node, std::size_t index);
    // The pose of one action RAM's actor: good until the next call for the same.
    ActionPeek& peek(const void* action);
    // The stage's nodes and RAMs go: so do their buffers.
    void new_stage();

    // The renderer's widescreen widening (Engine::set_picture_widen).
    float widen = 1.0f;
    // Development measurement (DW4_TRACE_TRAVERSAL_TIME): the traversals'
    // accumulated CPU time in ns and their count: [0] the combined pass
    // (render, the original), [1] traverse_scene (the original), [2] the
    // union simulation pass, [3] the picture-only pass. Counted only while
    // that variable is set.
    std::array<std::uint64_t, 4> traversal_ns{}, traversal_count{};

private:
    template <class Key, class Value>
    using Buffers = std::map<Key, Value, std::less<Key>, HostScratchAlloc<std::pair<const Key, Value>>>;
    Buffers<std::pair<const Node*, std::size_t>, GeometryData> particles_;
    Buffers<const void*, ActionPeek> peeks_;
};

// Made and ended on the host heap, whatever scope is open (the engine is made
// and destroyed in the arena's).
std::unique_ptr<PictureCache, PictureCacheEnd> make_picture_cache();

} // namespace dw4::engine
