#pragma once

#include "Resource.h"

namespace ailo {

namespace gpu {
struct RenderTarget;
struct VertexBufferLayout;

class Program;
struct Buffer;
class DescriptorSet;
class Texture;
struct DescriptorSetLayout;
class SwapChain;
}

using ProgramHandle = Handle<gpu::Program>;
using BufferHandle = Handle<gpu::Buffer>;
using VertexBufferLayoutHandle = Handle<gpu::VertexBufferLayout>;
using DescriptorSetHandle = Handle<gpu::DescriptorSet>;
using TextureHandle = Handle<gpu::Texture>;
using DescriptorSetLayoutHandle = Handle<gpu::DescriptorSetLayout>;
using SwapChainHandle = Handle<gpu::SwapChain>;
using RenderTargetHandle = Handle<gpu::RenderTarget>;

}
