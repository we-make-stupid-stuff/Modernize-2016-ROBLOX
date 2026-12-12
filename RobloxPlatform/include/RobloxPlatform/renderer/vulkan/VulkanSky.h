// ================================
// 	ROBLOX ENGINE REWRITE
//
//	VulkanSky.h - sky cubemap faces (null_plainsky512) GPU image + descriptor.
//
//	TODOS: mipmaps for cubemap (see agents/vera.md CLAIM #102)
// ================================
#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>
#include <string>

namespace RobloxPlatform {
namespace Renderer {

// Skybox cubemap (CLAIM #102): 6 plainsky512 faces into a VkImage cube (layer order +X,-X,+Y,-Y,+Z,-Z = rt,lf,up,dn,bk,ft); device-lifetime, destroy() before vkDestroyDevice.
class VulkanSky {
public:
    VkResult create(VkDevice device, VkPhysicalDevice physicalDevice, VkQueue queue, VkCommandPool commandPool, const std::string& siblingDir); // idempotent (existing image = reuse); missing faces -> dummy cube + ready_=false + VK_SUCCESS (gradient fallback), GPU failure = error code
    void destroy(VkDevice device); // null-safe; caller owns DeviceWaitIdle (like stud texture)

    bool ready() const { return ready_; } // true only when all 6 real faces uploaded
    std::uint32_t width() const { return width_; }
    std::uint32_t height() const { return height_; }
    VkDescriptorSetLayout descriptorSetLayout() const { return descriptorSetLayout_; }
    VkDescriptorSet descriptorSet() const { return descriptorSet_; }

private:
    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptorSetLayout_ = VK_NULL_HANDLE; // binding0 sampled cube image + binding1 sampler (DXC separate descriptors)
    VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;
    VkDescriptorSet descriptorSet_ = VK_NULL_HANDLE;
    bool ready_ = false;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
};

} // namespace Renderer
} // namespace RobloxPlatform
