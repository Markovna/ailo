#pragma once

#include <glm/vec2.hpp>

#include "app/System.h"
#include "RenderScene.h"

namespace ailo {

class Scene;
struct Camera;
struct Disabled;
struct Renderable;
class TransformComponent;

// The view comes from the first entity with Camera + TransformComponent (identity view if none), its sun and IBL from
// that entity's SceneLighting and its sky from its Skybox.
void extractRenderScene(Scene& scene, Query<Renderable, Exclude<Disabled>>& renderables,
                        Query<Camera, TransformComponent>& cameras, glm::ivec2 extent, RenderScene& out);

}
