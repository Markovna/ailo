# Render extraction

Status: proposed

## Summary

Split `Renderer::prepare()` in two. A new extraction step is the only render code that reads the ECS: it turns the
scene into a plain `RenderScene` (view, sun, environment, lights, objects, bone matrices). The Renderer then works only
from that `RenderScene`: it computes uniforms, culls, sorts, uploads and records passes. It no longer includes
`ecs/*`, takes a `Scene` or `Query`, or writes into components.

## Motivation

`Renderer::prepare()` (`ailo/render/Renderer.cpp`) currently does all of this in one function:

1. Builds per-view uniforms from `ViewInfo` and from the `SceneLighting` component (through `ViewInfo::lighting`),
   including the IBL fallback.
2. Computes shadow cascades and shadow uniforms (`prepareShadows`).
3. Iterates `PointLight` / `SpotLight` + `TransformComponent`, builds `LightUniform` / `FroxelLight`, frustum-culls,
   keeps the N nearest and froxelizes.
4. Reads the `Skybox` component (through `ViewInfo::skybox`).
5. Grows the per-object UBO and allocates descriptor sets.
6. Per renderable: `scene.tryGet<TransformComponent>`, view and cascade culling, variant selection, per-face
   `MaterialInstance::commit`, sort keys. For skinned renderables it lazily creates `Renderable::descriptorSet` and
   reads `Renderable::boneBuffer`, so it writes renderer state into a gameplay component.
7. Sorts the draw list.
8. Sets up the skybox's object uniforms and material parameter.
9. Uploads every buffer.

`RenderPlugin::updateSkinning` also writes into `Renderable::boneBuffer`.

Problems with this:

- None of the CPU-side logic (culling, sort keys, light selection) can be tested without a Vulkan device and an ECS
  scene.
- `Renderable` mixes gameplay data (mesh, materials, flags, skin, skeleton) with GPU caches (`boneBuffer`,
  `descriptorSet`).
- `ViewInfo` carries pointers to ECS components, so `ShadowMapManager` depends on them indirectly.
- The renderer cannot be driven from anything other than an EnTT scene (tools, previews, tests, multiple views
  later).
- The per-object buffer is sized from `Query<Renderable>::view().size()`, which is why disabled renderables have to be
  filtered inside the loop instead of with `Exclude<Disabled>`.

## Goals

- Exactly one place, `RenderPlugin::render` with the `extract*` functions, reads ECS components for rendering.
- `Renderer.h` / `Renderer.cpp` include no `ecs/` headers and take no `Scene`, `Query` or component types.
- `prepare()` becomes a sequence of small stages with plain inputs.
- The pure CPU logic lives in free functions that unit tests can call without a GPU.
- `Renderable` holds no renderer-owned GPU state.
- Rendering output stays the same in every phase.
- No new per-frame heap allocations. `RenderScene` and the Renderer's scratch containers are members that keep
  their capacity across frames, and helpers such as `selectVisibleLights` write into caller-owned storage instead
  of allocating their own.

## Non-goals

- Multiple views or cameras per frame. The design shouldn't prevent them, but they aren't implemented here.
- Instancing, sorting by material, async loading or post-process materials (see `TODO`).
- Changes to shaders, descriptor set layouts (other than how the bone UBO is fed), or the material system.
- Moving extraction to a different stage or thread.

## Design

### Frame flow

```
Stage::Render
  RenderPlugin::updateSkyboxes
    creates each Skybox's material instance and mesh, keeps the material's cubemap in step
  RenderPlugin::render
    RenderView from the first camera; RenderScene::extractLighting / extractSkybox / extractLights / extractObjects
    Renderer::render(swapChain, RenderScene&, const RenderView&)
      prepare:  prepareView -> prepareShadows -> prepareLights -> prepareObjects -> uploadFrameData
      record:   shadowPass -> colorPass -> tonemapPass -> overlay passes
```

Extraction and rendering run back to back in the same system, and nothing modifies the ECS in between. Raw pointers
and spans in `RenderScene` therefore stay valid for the whole frame. `RenderScene.h` must say this in a comment.

### Data types

New header `ailo/render/RenderScene.h`. It includes only render and asset headers, never `ecs/`.

```cpp
struct RenderView {
  glm::ivec2 extent = glm::ivec2(0);
  glm::mat4 projection = glm::mat4(1.0f);
  glm::mat4 view = glm::mat4(1.0f);
  float nearPlane = 0.1f;
  float farPlane = 1000.0f;
  float exposure = 1.0f;
  // Empty means the swapchain's current image.
  RenderTargetHandle renderTarget {};
};

struct RenderLight {
  enum class Type : uint8_t { Point, Spot };
  Type type = Type::Point;
  glm::vec3 position {};
  glm::vec3 direction { 0.0f, 0.0f, -1.0f };    // spot only, world space, normalized
  glm::vec3 color { 1.0f };
  float intensity = 1.0f;
  float radius = 3.0f;
  float innerAngle = 0.0f;                      // spot only, radians
  float outerAngle = 0.0f;                      // spot only, radians
};

inline constexpr uint8_t kDefaultPriority = 4;
inline constexpr uint8_t kLowestPriority = 7;

struct RenderObject {
  glm::mat4 model = glm::mat4(1.0f);
  const Mesh* mesh = nullptr;
  std::span<const AssetPtr<MaterialInstance>> materials; // one per mesh face
  uint32_t boneOffset = kNoBones;               // first matrix in RenderScene::bones
  bool castShadows = true;
  bool receiveShadows = true;
  bool culling = true;                          // false: never frustum-culled, bounds ignored
  uint8_t priority = kDefaultPriority;          // 0 draws first, kLowestPriority last
  uint32_t debugId = 0;                         // entity integral, for logging only

  static constexpr uint32_t kNoBones = ~0u;
  bool skinned() const { return boneOffset != kNoBones; }
};

// Independent of the view, so one scene can be rendered from several views.
struct RenderScene {
  glm::vec3 sunDirection = glm::vec3(0.0f, 1.0f, 0.0f); // as SceneLighting::lightDirection
  glm::vec3 sunColor = glm::vec3(1.0f);
  float sunIntensity = 1.0f;
  const IndirectLight* indirectLight = nullptr; // null: black IBL fallback
  float iblIntensity = 1.0f;
  std::vector<RenderLight> lights;
  std::vector<RenderObject> objects;
  std::vector<glm::mat4> bones;

  // Resets the contents and keeps the vectors' capacity.
  void clear();
};
```

`RenderPlugin` inserts `RenderScene` as a resource after `Renderer`, so it is reused across frames and other systems
(debug UI, tests) can inspect it.

`ViewInfo` is replaced by `RenderView`. Its only users are `RenderPlugin` and `ShadowMapManager::update`.

`MaterialInstance::commit` is non-const, so `RenderObject::materials` points at mutable instances on purpose (see
"Decisions").

### Extraction

Members of `RenderScene`, in `ailo/render/RenderScene.cpp`:

```cpp
void extractLighting(const SceneLighting*);
void extractSkybox(const Skybox*);
void extractLights(Scene&);
void extractObjects(Scene&);
```

`RenderPlugin::render` clears the scene, takes the first camera from the query and calls them in that order:

- **View**: the plugin fills `RenderView` itself from the camera and the inverse world transform. With no camera the view is identity.
- **Lighting**: the plugin passes `SceneLighting` from the camera entity to `extractLighting`. A missing `SceneLighting`
  uses the `SceneLighting{}` defaults, which replaces the function-local static in `prepare()`.
- **Skybox**: the plugin passes `Skybox` from the camera entity to `extractSkybox`. Once `updateSkyboxes` has made its material and mesh, a `Skybox` with a cubemap becomes one more entry in
  `objects`: the full-screen-triangle mesh, the skybox material, no shadows, `culling = false` and
  `priority = kLowestPriority`. The Renderer draws it like any other object, with no skybox-specific code (see "Skybox
  as a render object").
- **Lights**: `scene.view<PointLight, TransformComponent>()` and `scene.view<SpotLight, TransformComponent>()`.
  Spot direction = world rotation * (0, 0, -1). `Scene::view` already excludes `Disabled`, so the explicit checks go.
- **Objects**: model matrix = world transform, or identity if there is no `TransformComponent`. `castShadows`,
  `receiveShadows`, `culling` and `priority` are copied from the `Renderable`. Skipping disabled
  entities through `Scene::view` (which excludes `Disabled`) is now fine, because the Renderer sizes buffers from `objects.size()`.
- **Skinning** (phase 3): runs `computeBoneMatrices` into `out.bones` and sets `boneOffset`. This replaces
  `RenderPlugin::updateSkinning`.

Extraction does no culling, sorting or GPU work.

### Renderer API

```cpp
class Renderer {
public:
  void render(const Unique<gpu::SwapChain>& swapChain, RenderScene& scene, const RenderView& view);
  void addOverlayPass(OverlayPass pass);

  TextureHandle getShadowMapTexture() const;
  ShadowSettings& shadowSettings();
  FroxelSettings& froxelSettings();

private:
  bool beginFrame(const SwapChainHandle&);
  void prepare(RenderScene&, const RenderView&);
  void prepareView(const RenderScene&, const RenderView&);
  void prepareShadows(const RenderView&, const glm::vec3& sunDirection);
  void prepareLights(std::span<const RenderLight>, const Frustum& view, const glm::vec3& cameraPosition);
  void prepareObjects(std::span<const RenderObject>, std::span<const glm::mat4> bones, const Frustum& view,
                      std::span<const Frustum> cascades);
  void uploadFrameData();
  void shadowPass();
  void colorPass();
  void tonemapPass(const RenderTargetHandle&);
  void endFrame();
};
```

The per-step functions are public today (`beginFrame`, `prepare`, `prepareShadows`, `shadowPass`, ...). Nothing
outside `Renderer` calls them, so they become private.

### Pure CPU helpers

New `ailo/render/RenderPrep.{h,cpp}` with no `RenderAPI` dependency:

```cpp
inline constexpr uint32_t kVisibleInView = 1u << 0;
constexpr uint32_t visibleInCascade(uint32_t cascade);

// `cascades` holds one frustum per active shadow cascade; its size is the cascade count.
// Without culling the bounds are ignored: visible in the view, and in every cascade when castShadows.
// prepareObjects never culls skinned objects: their bind-pose bounds don't follow the animation.
uint32_t computeVisibility(const Aabb& worldBounds, bool castShadows, bool culling, const Frustum& view,
                           std::span<const Frustum> cascades);

// Bits: 63 blended | 62..60 priority | 59 masked | 31..0 depth.
uint64_t makeSortKey(material::BlendingMode, uint8_t priority, float viewDepth);
bool isBlendedSortKey(uint64_t);
bool isMaskedSortKey(uint64_t);

LightUniform toLightUniform(const RenderLight&);
FroxelLight toFroxelLight(const RenderLight&);

// Frustum-culls, then keeps the maxCount lights closest to the camera. Writes indices into lights.
void selectVisibleLights(std::span<const RenderLight> lights, const Frustum&, const glm::vec3& cameraPosition,
                         size_t maxCount, std::vector<uint32_t>& out);
```

Today's static helpers in `Renderer.cpp` (`makeSortKey`, `getSpotLightScaleOffset`, `getSpotFroxelLight`, the
visibility bits) move here.

`boundingSphere` in `ecs/Lights.h` takes component types. Add overloads on plain parameters in `RenderPrep.h`:
`boundingSphere(position, radius)` and `boundingSphere(position, direction, radius, outerAngle)`. Make the component
overloads forward to them, so there is a single implementation.

### Skybox as a render object

Filament draws its skybox as an ordinary renderable, ordered by sort key rather than by a dedicated pass. ailo does
the same:

- **Priority** sits above the masked bit and below the blended bit of the sort key. Opaque and masked draws default
  to priority 4. The skybox has priority 7, so it follows every default-priority opaque and masked draw, whatever
  their depth, and still precedes all blended draws. `colorPass` is a single loop over the sorted draws.
- **Culling** can be turned off per object. The skybox's vertex shader places the full-screen triangle on the far
  plane, so its mesh bounds mean nothing.
- **The material does the rest**: `skybox.mat` has `depthWrite: false`, `depthFunc: lessEqual` and no face culling.
  It only fills pixels no opaque object covered, and blended objects composite over it.
- **The `Skybox` component stays** as the gameplay-facing API (`cubemap`). `RenderPlugin::updateSkyboxes` creates its
  `MaterialInstance` and mesh lazily and updates the cubemap parameter when `cubemap` changes. Extraction only reads
  them, so it still does no GPU work.

The Renderer no longer has `prepareSkybox`, `drawSkybox`, skybox members, or the spare per-object uniform slot.

### Skinning without per-entity GPU state (phase 3)

- The Renderer owns one growable bone UBO. Each frame `uploadFrameData` uploads `RenderScene::bones` into it.
- Every skinned object takes one `BonesUniform`-sized slot (256 matrices, 16 KiB). That is a multiple of every
  `minUniformBufferOffsetAlignment` and within the minimum `maxUniformBufferRange` (16 KiB) for the bound range.
  Assert the alignment at buffer creation.
- `PerObjectDescriptorBindings::BONE_UNIFORMS` is already `eUniformBufferDynamic`. So all objects use the single
  `m_objectDescriptorSet` with dynamic offsets `{ objectOffset, boneSlotOffset }`. Non-skinned objects pass offset 0,
  pointing at a slot of identity matrices that stays at the start of the buffer. This replaces `m_dummyBonesBuffer`.
- `Renderable::boneBuffer` and `Renderable::descriptorSet` are removed, and so is `RenderPlugin::updateSkinning`.
- When the bone UBO grows, rebind it on the object descriptor set (`setBuffer` already happens every frame).

## Phases

Each phase builds, runs and can be landed on its own.

### Phase 1: introduce extraction

- Add `RenderScene.{h,cpp}`. Move the camera loop out of `RenderPlugin::render`.
- Change `Renderer::render` to take `const RenderScene&`. `prepare()` reads from it but keeps its current single-
  function structure.
- Replace `ViewInfo` with `RenderView` everywhere, including `ShadowMapManager::update`.
- Remove the `Scene`, `Query`, `Renderable`, `ecs/Lights.h`, `ecs/SceneLighting.h`, `ecs/Transform.h` and `Skybox.h`
  includes from `Renderer.h` / `Renderer.cpp`.
- Temporary exception: `RenderObject` carries a `Renderable*` so skinned objects can still reach `boneBuffer` and
  `descriptorSet`. Mark it with a comment pointing to phase 3.

Done when: sandbox, sponza and animations render the same as before, and `grep ecs/ ailo/render/Renderer.*` finds
nothing.

### Phase 2: split `prepare()` and extract pure helpers

- Split `prepare()` into the stage functions listed above. Make the step functions private.
- Add `RenderPrep.{h,cpp}` and move the helpers into it. Add the plain `boundingSphere` overloads.
- Add `ailo/test/render_prep_tests.cpp` and wire it into `ailo/test/CMakeLists.txt` and `main.cpp`.

Done when: `prepare()` is a short list of stage calls, the tests pass, and the samples look the same.

### Phase 3: bone arena

- Implement the bone arena described above. Move skinning into extraction.
- Remove `RenderObject::renderable`, `Renderable::boneBuffer`, `Renderable::descriptorSet`,
  `RenderPlugin::updateSkinning` and `m_dummyBonesBuffer`.

Done when: the animations sample plays as before with no validation errors, and `Renderable` has only gameplay
fields.

### Phase 4 (optional): commit each material instance once

- `prepareObjects` commits each distinct `MaterialInstance` once per frame instead of once per face.

### Phase 5: skybox as a render object

- Add `priority` and `culling` to `Renderable` and `RenderObject`, the priority bits to `makeSortKey`, and the
  `culling` parameter to `computeVisibility` (replacing `skinned`).
- Add `RenderPlugin::updateSkyboxes`. Split `extractEnvironment` into `extractLighting` and `extractSkybox`, which emits the skybox object, and drop
  `RenderScene::skybox`.
- Remove the Renderer's skybox path and draw the color pass in one loop.

Done when: the samples' skies look the same, and the Renderer has no skybox-specific code.

## Testing

`render_prep_tests.cpp` (no GPU) covers:

- `computeVisibility`: inside or outside the view, per-cascade bits, `castShadows = false` clears the cascade bits,
  objects without culling get the view bit (and every cascade bit when casting shadows), only the cascades in the
  span are tested.
- `makeSortKey`: opaque < masked < blended. Opaque and masked sort front to back, blended back to front. Negative
  depth clamps to 0. Priority orders before the masked bit and depth but after the blended bit; values above
  `kLowestPriority` clamp.
- `selectVisibleLights`: lights outside the frustum are dropped. Past `maxCount`, the nearest are kept, using the
  distance to the sphere surface.
- `toLightUniform` / `toFroxelLight`: point falloff = 1 / radius², spot scale/offset and angle clamping match today's
  values.
- The `extract*` functions with an in-memory `Scene` (no GPU): disabled entities are skipped, a missing transform gives
  identity, `culling` and `priority` are copied, a missing `SceneLighting` gives the defaults, a missing or empty
  `Skybox` adds no object, spot direction follows the rotation. A skybox that does add an object needs a device for
  its material instance, so that path is checked by running the samples.

Manual: run sandbox, sponza and animations once each after every phase and compare with the previous build. Toggle
the cascade and froxel visualizations in the sponza console.

## Risks

- **Pointer lifetime**: `RenderScene` holds raw pointers into assets and components. This is safe only while
  extraction and rendering share one system. Moving extraction to another stage or thread later would need owning
  handles (`AssetPtr`) instead.
- **Bone arena size**: 16 KiB per skinned object. 100 skinned characters need a 1.6 MiB UBO uploaded every frame. That
  is acceptable now. Packing bones per skin instead of full 256-bone slots is the follow-up if it matters.
- **Behavior drift**: phase 1 changes where data comes from but not the math. Keep phase 1 free of logic changes so
  any visual difference points to an extraction bug.

## Decisions

- **`commit()` stays in prepare.** `RenderObject::materials` points at mutable instances. A separate commit pass isn't
  worth it until material sorting lands.
- **`ViewInfo` is renamed to `RenderView`** rather than trimmed in place, because its meaning changes (no component
  pointers).
- **The skybox's material instance lives on the `Skybox` component.** `RenderObject::materials` is a span, so the
  instance needs an owner that outlives the frame, and the component is the natural one. Like
  `Renderable::boneBuffer`, this puts render-made state on a component; it is written only by `updateSkyboxes`. A
  Renderer-owned instance would keep the component clean, but extraction couldn't reference it.
- **Bone arena rather than a per-entity cache.** A Renderer-owned `entity -> DescriptorSet` map would also empty the
  component, but it needs eviction when entities die and keeps one descriptor set per skinned object.
