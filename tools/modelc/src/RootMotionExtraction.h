#pragma once

#include <span>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "render/model/ModelPackage.h"

namespace modelc {

enum class RootTranslation { None, Horizontal, Full };
enum class RootRotation { None, Yaw, Full };

struct RootMotionSettings {
    std::string bone;                                   // whose motion moves the character
    std::vector<std::string> clips;                     // the clips to extract from; empty is every clip
    RootTranslation translation = RootTranslation::Horizontal;
    RootRotation rotation = RootRotation::Yaw;          // yaw is about up
    glm::vec3 up { 0.0f, 1.0f, 0.0f };                  // unit length, in the model's space
};

void extractRootMotion(std::span<const ailo::model::SkeletonNode> skeleton, ailo::model::Clip& clip,
                       const RootMotionSettings& settings);

}
