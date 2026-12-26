#include "AnimationPlugin.h"

#include "AnimationSystem.h"
#include "AnimatorComponent.h"
#include "Transform.h"
#include "app/App.h"
#include "assets/AssetPlugin.h"
#include "render/Skeleton.h"
#include "utils/Tracing.h"

namespace ailo {

namespace {

class AnimGraphSystem final : public AnimationSystem {
public:
    explicit AnimGraphSystem(Scene& scene) : m_scene(scene) {}

    void update(float dt) override {
        AILO_TRACING(AILO_TRACING_CATEGORY_ANIMATION);

        for (auto [entity, animator, skeleton] : m_scene.view<AnimatorComponent, Skeleton>().each()) {
            if (!animator.playing || !animator.graph) {
                continue;
            }

            if (!animator.manualUpdate) {
                animator.update(dt);
            }
            animator.graph->evaluate(skeleton, m_poses, skeleton.pose);
            skeleton.updateModelPose();
        }
    }

private:
    Scene& m_scene;
    PosePool m_poses;
};

}

void AnimationPlugin::build(App& app) {
    addAssetType<AnimGraph>(app);
    app.insertResourceAs<AnimationSystem, AnimGraphSystem>(app.world().scene());
}

}
