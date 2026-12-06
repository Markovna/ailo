#include "RenderExtract.h"

#include "Renderable.h"
#include "Skybox.h"
#include "ecs/Camera.h"
#include "ecs/Lights.h"
#include "ecs/SceneLighting.h"
#include "ecs/Transform.h"

namespace ailo {

namespace {

void extractView(Scene& scene, Query<Camera, TransformComponent>& cameras, glm::ivec2 extent, RenderScene& out) {
  out.view.extent = extent;

  const SceneLighting* lighting = nullptr;
  for (auto&& [entity, camera, transform] : cameras.each()) {
    out.view.view = glm::inverse(transform.world().toMatrix());
    out.view.nearPlane = camera.nearPlane;
    out.view.farPlane = camera.farPlane;
    out.view.exposure = camera.exposure;
    out.view.projection = camera.projection(static_cast<float>(extent.x) / static_cast<float>(extent.y));

    if (const Skybox* skybox = scene.tryGet<Skybox>(entity); skybox && skybox->cubemap) {
      out.environment.skybox = &skybox->cubemap;
    }
    lighting = scene.tryGet<SceneLighting>(entity);
    break;
  }

  static const SceneLighting kDefaultLighting {};
  if (!lighting) {
    lighting = &kDefaultLighting;
  }
  out.sun = {
    .direction = lighting->lightDirection,
    .color = lighting->color,
    .intensity = lighting->sunIntensity,
  };
  out.environment.indirectLight = lighting->indirectLight ? lighting->indirectLight.get() : nullptr;
  out.environment.iblIntensity = lighting->iblIntensity;
}

void extractLights(Scene& scene, RenderScene& out) {
  for (auto&& [entity, light, tr] : scene.view<PointLight, TransformComponent>().each()) {
    out.lights.push_back({
      .type = RenderLight::Type::Point,
      .position = tr.world().position,
      .color = light.color,
      .intensity = light.intensity,
      .radius = light.radius,
    });
  }

  for (auto&& [entity, light, tr] : scene.view<SpotLight, TransformComponent>().each()) {
    const Transform& world = tr.world();
    out.lights.push_back({
      .type = RenderLight::Type::Spot,
      .position = world.position,
      .direction = world.rotation * glm::vec3(0.0f, 0.0f, -1.0f),
      .color = light.color,
      .intensity = light.intensity,
      .radius = light.radius,
      .innerAngle = light.innerAngle,
      .outerAngle = light.outerAngle,
    });
  }
}

void extractObjects(Scene& scene, Query<Renderable, Exclude<Disabled>>& renderables, RenderScene& out) {
  for (auto&& [entity, renderable] : renderables.each()) {
    const auto* tr = scene.tryGet<TransformComponent>(entity);
    RenderObject& object = out.objects.emplace_back();
    object.model = tr ? tr->world().toMatrix() : glm::mat4(1.0f);
    object.mesh = renderable.mesh.get();
    object.materials = renderable.materials;
    object.castShadows = renderable.castShadows;
    object.receiveShadows = renderable.receiveShadows;
    if (renderable.skin) {
      object.boneBuffer = renderable.boneBuffer.getHandle();
      object.boneDescriptorSet = &renderable.descriptorSet;
    }
    object.debugId = entt::to_integral(entity);
  }
}

}

void extractRenderScene(Scene& scene, Query<Renderable, Exclude<Disabled>>& renderables,
                        Query<Camera, TransformComponent>& cameras, glm::ivec2 extent, RenderScene& out) {
  out.clear();
  extractView(scene, cameras, extent, out);
  extractLights(scene, out);
  extractObjects(scene, renderables, out);
}

}
