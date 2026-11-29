#pragma once

#include <cassert>
#include <optional>
#include <utility>
#include <vector>

#include "AnimGraph.h"
#include "assets/AssetServer.h"
#include "render/Animation.h"

namespace ailo {

struct AccumulatedRootMotion {
    RootMotionDelta delta;
    float time = 0.0f;  // seconds of graph updates it covers
};

struct AnimatorComponent {
    std::vector<AssetPtr<AnimationClip>> clips;
    bool playing = true;
    bool manualUpdate = false;
    std::optional<AnimGraphRunner> graph;
    AccumulatedRootMotion rootMotion;

    // Starts in the root machine's entry state, without a fade. Throws std::invalid_argument if a clip node's clip
    // isn't in clips.
    void setGraph(AssetPtr<AnimGraph> definition) {
        graph.emplace(std::move(definition), clips);
        rootMotion = {};
    }

    void update(float dt) {
        assert(graph);
        graph->update(dt);
        rootMotion.delta = rootMotion.delta.then(graph->rootMotion());
        rootMotion.time += dt;
    }

    AccumulatedRootMotion resetRootMotion() { return std::exchange(rootMotion, {}); }
};

} // namespace ailo
