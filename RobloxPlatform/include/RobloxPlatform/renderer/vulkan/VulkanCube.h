// ================================
// 	ROBLOX ENGINE REWRITE
//
//	VulkanCube.h - offscreen cube proof: 256x256 RGBA8+D32, SPIR-V pipeline, indexed draw.
//
//	TODOS: textures/lighting, shared offscreen target (see agents/vera.md)
// ================================
#pragma once

#include "RobloxPlatform/renderer/vulkan/VulkanRenderer.h"

#include <vulkan/vulkan.h>

#include <cstdint>

namespace RobloxPlatform {
namespace Renderer {

class VulkanCube {
public:
    // Proof target size; wave-1 64x64 clear target stays untouched (vera.md).
    static constexpr std::uint32_t kCubeTargetSize = 256;

    explicit VulkanCube(VulkanRenderer& renderer); // borrowed; declare after renderer
    ~VulkanCube(); // shutdown()

    VulkanCube(const VulkanCube&) = delete;
    VulkanCube& operator=(const VulkanCube&) = delete;

    // 256x256 RGBA8+D32 target + staging + own pool/cmd/fence; ensures renderer device.
    VkResult createCubeTarget();

    // Draws one cube (24 verts, 36 indices, MVP uniform); prints VERA_CUBE center/corner/distinct/result.
    VkResult runCubeProof(const char* vertexSpvPath, const char* fragmentSpvPath,
                          float angleY = 0.785398185f);

    void shutdown(); // idempotent; call before renderer_.shutdown()
    bool hasTarget() const { return targetCreated_; }

private:
    VkResult createPipeline(const char* vertexSpvPath, const char* fragmentSpvPath);
    void destroyPipelineObjects();

    VulkanRenderer& renderer_;
    bool targetCreated_ = false;
    bool pipelineCreated_ = false;

    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    VkCommandBuffer commandBuffer_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;

    VkImage colorImage_ = VK_NULL_HANDLE;
    VkDeviceMemory colorMemory_ = VK_NULL_HANDLE;
    VkImageView colorView_ = VK_NULL_HANDLE;
    VkImage depthImage_ = VK_NULL_HANDLE;
    VkDeviceMemory depthMemory_ = VK_NULL_HANDLE;
    VkImageView depthView_ = VK_NULL_HANDLE;
    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    VkFramebuffer framebuffer_ = VK_NULL_HANDLE;

    VkBuffer stagingBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory_ = VK_NULL_HANDLE;
    void* stagingMapped_ = nullptr;
    VkBuffer vertexBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory vertexMemory_ = VK_NULL_HANDLE;
    void* vertexMapped_ = nullptr;
    VkBuffer indexBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory indexMemory_ = VK_NULL_HANDLE;
    void* indexMapped_ = nullptr;
    VkBuffer uniformBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory uniformMemory_ = VK_NULL_HANDLE;
    void* uniformMapped_ = nullptr;

    VkDescriptorSetLayout descriptorSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;
    VkDescriptorSet descriptorSet_ = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

} // namespace Renderer
} // namespace RobloxPlatform
