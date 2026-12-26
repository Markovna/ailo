#pragma once

#include "Renderable.h"
#include "Renderer.h"

namespace ailo {

class App;

struct WindowSwapChain {
    Unique<gpu::SwapChain> swapChain;
};

// Requires: PlatformPlugin (Window), AssetPlugin (AssetServer).
// Optional: VulkanSharedContext, to render with Vulkan objects created by someone else (e.g. an OpenXR runtime);
//           without it the RenderAPI creates its own.
// Resources: RenderAPI, WindowSwapChain, AssetStorage<T> for Texture, Material, Mesh, Skin, AnimationClip, MaterialInstance, Model
//            and IndirectLight, DefaultAssets, Renderer, SceneRenderer. Registers the asset loaders, chosen by the key's extension:
//            Texture (.tex, or an image: .png, .jpg, .jpeg, .tga, .bmp, .hdr), Material (.mat), Model
//            (.model) and IndirectLight (.light).
// Window:   Creates the WindowSwapChain when the window's surface is created, and releases it when the surface is lost.
// SceneRenderer::render: uploads the bone matrices of skinned Renderables from their Skeletons, then extracts a
//           RenderScene and a RenderView (from the first entity with Camera + TransformComponent, identity view if
//           none) and passes them to Renderer::render, which draws to the WindowSwapChain.
// Teardown: the World clears the scene, then destroys resources in reverse insertion order: the Renderer and the
//           DefaultAssets (dropping their asset references), the asset storages, the WindowSwapChain and finally ~RenderAPI, which waits
//           for the GPU and destroys the device (a shared device is left to its creator, whose resources must
//           therefore be inserted before this plugin is built).
//           GPU objects are owned through Unique handles, whose destruction the RenderAPI defers until the GPU is done
//           with them, so they can be released at any point, as long as it is before the RenderAPI is destroyed:
//           own them through resources inserted after the RenderAPI (or release them in Game::stop).
struct RenderPlugin {
    RendererSettings settings;

    void build(App& app);
};

}
