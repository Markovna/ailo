#include "VulkanPlatform.h"
#include "VulkanPlatformUtils.h"

#include <vulkan/vulkan_android.h>

namespace ailo::vk_platform {

std::vector<const char*> instanceExtensions(std::span<const vk::ExtensionProperties> available) {
    requireExtension(available, VK_KHR_SURFACE_EXTENSION_NAME);
    requireExtension(available, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME);
    return { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME };
}

vk::SurfaceKHR createSurface(vk::Instance instance, const NativeWindow& window) {
    VkAndroidSurfaceCreateInfoKHR createInfo { VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR };
    createInfo.window = static_cast<ANativeWindow*>(window.window);

    VkSurfaceKHR surface = VK_NULL_HANDLE;
    checkSurface(loadFunction<PFN_vkCreateAndroidSurfaceKHR>(instance, "vkCreateAndroidSurfaceKHR")(
        instance, &createInfo, nullptr, &surface));
    return surface;
}

}
