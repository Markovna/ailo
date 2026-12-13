#include "RenderScene.h"

#include "Renderable.h"
#include "Skybox.h"
#include "common/BoundingSphere.h"
#include "ecs/Lights.h"
#include "ecs/SceneLighting.h"
#include "ecs/Transform.h"

namespace ailo {

void RenderScene::extractLighting(const SceneLighting* lighting) {
  static const SceneLighting kDefaultLighting {};
  if (!lighting) {
    lighting = &kDefaultLighting;
  }
  sunDirection = lighting->lightDirection;
  sunColor = lighting->color;
  sunIntensity = lighting->sunIntensity;
  indirectLight = lighting->indirectLight ? lighting->indirectLight.get() : nullptr;
  iblIntensity = lighting->iblIntensity;
}

void RenderScene::extractSkybox(const Skybox* skybox) {
  if (!skybox || !skybox->cubemap() || !skybox->material() || !skybox->mesh()) return;

  RenderObject& object = objects.emplace_back();
  object.mesh = skybox->mesh().get();
  object.materials = std::span(&skybox->material(), 1);
  object.castShadows = false;
  object.receiveShadows = false;
  object.culling = false;
  object.priority = kLowestPriority;
}

void RenderScene::extractLights(Scene& scene) {
  for (auto&& [entity, light, tr] : scene.view<PointLight, TransformComponent>().each()) {
    const glm::vec3& position = tr.world().position;
    lights.push_back({
      .type = RenderLight::Type::Point,
      .position = position,
      .color = light.color,
      .intensity = light.intensity,
      .radius = light.radius,
      .sphere = boundingSphere(position, light.radius),
    });
  }

  for (auto&& [entity, light, tr] : scene.view<SpotLight, TransformComponent>().each()) {
    const Transform& world = tr.world();
    const glm::vec3 direction = world.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
    lights.push_back({
      .type = RenderLight::Type::Spot,
      .position = world.position,
      .direction = direction,
      .color = light.color,
      .intensity = light.intensity,
      .radius = light.radius,
      .innerAngle = light.innerAngle,
      .outerAngle = light.outerAngle,
      .sphere = boundingSphere(world.position, direction, light.radius, light.outerAngle),
    });
  }
}

void RenderScene::extractObjects(Scene& scene) {
  for (auto&& [entity, renderable] : scene.view<Renderable>().each()) {
    const auto* tr = scene.tryGet<TransformComponent>(entity);
    RenderObject& object = objects.emplace_back();
    object.model = tr ? tr->world().toMatrix() : glm::mat4(1.0f);
    object.mesh = renderable.mesh.get();
    object.materials = renderable.materials;
    object.castShadows = renderable.castShadows;
    object.receiveShadows = renderable.receiveShadows;
    object.culling = renderable.culling;
    object.priority = renderable.priority;
    if (renderable.skin) {
      object.boneBuffer = renderable.boneBuffer.getHandle();
      object.boneDescriptorSet = &renderable.descriptorSet;
    }
    object.debugId = entt::to_integral(entity);
  }
}

}
