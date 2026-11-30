#include "render/RenderAPI.h"
#include "Testing.h"

#include <iostream>
#include <memory>
#include <stdexcept>

using namespace ailo;

namespace {

// Needs a Vulkan device but no window. Returns null, so the tests are skipped, on machines without one.
std::unique_ptr<RenderAPI> makeRenderAPI() {
    try {
        return std::make_unique<RenderAPI>();
    } catch (const std::exception& e) {
        std::cout << "  skipped: no Vulkan device (" << e.what() << ")\n";
        return nullptr;
    }
}

constexpr uint32_t kSize = 64;

void clearPass(RenderAPI& api, const RenderTargetHandle& target) {
    RenderPassDescription description {};
    description.color[0] = { vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eStore };
    api.beginRenderPass(target, description, Color { 1.0f, 0.0f, 0.0f, 1.0f });
    api.endRenderPass();
}

void testHeadlessSwapChain() {
    auto api = makeRenderAPI();
    if (!api) return;

    auto swapChain = api->createHeadlessSwapChain();
    CHECK(swapChain->isHeadless());
}

// A headless frame acquires and presents nothing, but still submits what it recorded.
void testHeadlessFrames() {
    auto api = makeRenderAPI();
    if (!api) return;

    auto swapChain = api->createHeadlessSwapChain();
    auto color = api->createTexture(TextureType::Texture2D, TextureFormat::RGBA8,
        TextureUsage::ColorAttachment | TextureUsage::Sampled, kSize, kSize);
    auto target = api->createRenderTarget({ color.getHandle() }, {}, kSize, kSize);

    for (int i = 0; i < 3; i++) {
        CHECK(api->beginFrame(swapChain.getHandle()));
        clearPass(*api, target.getHandle());
        api->endFrame();
    }
    CHECK(color->getLayout(0) == vk::ImageLayout::eShaderReadOnlyOptimal);

    // Hangs here if a submitted frame never completed.
    api->waitIdle();

    target.reset();
    color.reset();
    swapChain.reset();
    api->waitIdle();
}

// Frames can switch between headless swapchains without a window in between.
void testTwoHeadlessSwapChains() {
    auto api = makeRenderAPI();
    if (!api) return;

    auto first = api->createHeadlessSwapChain();
    auto second = api->createHeadlessSwapChain();
    auto color = api->createTexture(TextureType::Texture2D, TextureFormat::RGBA8,
        TextureUsage::ColorAttachment, kSize, kSize);
    auto target = api->createRenderTarget({ color.getHandle() }, {}, kSize, kSize);

    CHECK(api->beginFrame(first.getHandle()));
    clearPass(*api, target.getHandle());
    api->endFrame();

    CHECK(api->beginFrame(second.getHandle()));
    clearPass(*api, target.getHandle());
    api->endFrame();

    api->waitIdle();
}

}

void runRenderFrameTests() {
    ailo::test::run("render_frame/testHeadlessSwapChain", testHeadlessSwapChain);
    ailo::test::run("render_frame/testHeadlessFrames", testHeadlessFrames);
    ailo::test::run("render_frame/testTwoHeadlessSwapChains", testTwoHeadlessSwapChains);
}
