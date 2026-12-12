// ================================
// 	ROBLOX ENGINE REWRITE
//
//	VulkanShadow.h - directional shadow map (CLAIM #113, research R4): 1024x1024 depth texture rendered from the sun POV, sampled single-tap in the scene PS.
//
//	TODOS: ShadowBlurFS 2-pass separable blur (old SceneManager::blurShadowMap), cascades, quality-tier sizes 256/512 (see agents/vera.md)
// ================================
#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>

namespace RobloxPlatform {
namespace Renderer {

// Per-frame-slot shadow uniforms, bound as descriptor set1 binding2 (UNIFORM_BUFFER_DYNAMIC).
// lightVP is column-major float4x4 world->light-clip; params.x = shadows enabled (1/0, from
// LightingProps.globalShadows resolved per frame), params.y = shadow map size (1024, the old
// quality>=14 desktop tier, SceneManager.cpp:1481), params.z = texel world size (2*radius/size,
// informational for the future blur pass; the old fixed texel was 0.2 desktop, SceneManager.cpp:651),
// params.w = reserved (0).
struct ShadowUniforms {
    float lightVP[16];
    float params[4];
};
static_assert(sizeof(ShadowUniforms) == 80, "shadow UBO is lightVP@0 (64B) + params@64 (16B)");

// Sun POV matrix (column-major): lookAt(centre + sunDir*dist -> centre) * ortho(+-radius, near, far)
// fitted to a sphere of `radius` around `centre` (caller fits radius to scene bounds; degenerate
// radius falls back to the fixed 128-stud box, radius 64, documented in agents/vera.md CLAIM #113).
// sunDir is the direction TO the active source (Core computeSunSolution sunDir / Renderer SunSolution
// sunDirWorld); it is re-normalized here and a zero/garbage dir falls back to +Y.
void computeShadowLightVP(const float sunDir[3], const float centre[3], float radius, float lightVP[16]);

// Owns the shadow depth image/view/sampler, depth render pass + framebuffer, both depth pipelines
// (instanced + legacy push), the set1 descriptor layout/pool/set and the per-slot dynamic UBO.
// Pipelines are best-effort (missing shadow .spv = shadows unavailable, main render unaffected,
// like the sky pass); image/UBO/descriptor creation failure is a hard VkResult error.
class VulkanShadow {
public:
    static constexpr std::uint32_t kShadowMapSize = 1024; // old desktop top tier (quality>=14 -> [2], SceneManager.cpp:1481-1482)

    VulkanShadow() = default;
    ~VulkanShadow() = default; // destroy(device) is explicit (teardown owns the WaitIdle)

    VulkanShadow(const VulkanShadow&) = delete;
    VulkanShadow& operator=(const VulkanShadow&) = delete;

    // Creates all resources; `framesInFlight` UBO slots at uniformStride() pitch in one buffer.
    // instVsSpv/legacyVsSpv/psSpv may be null/empty/missing (best-effort pipelines, see above).
    // queue/commandPool are used once to transition the depth image UNDEFINED -> SHADER_READ_ONLY so
    // the set1 descriptor is layout-valid even on frames where the depth pass is skipped (shadows off).
    VkResult create(VkDevice device, VkPhysicalDevice physicalDevice, VkQueue queue, VkCommandPool commandPool,
                    std::uint32_t framesInFlight, const char* instVsSpvPath, const char* legacyVsSpvPath, const char* psSpvPath);

    // Destroys everything (caller must have waited for device idle; null-safe, idempotent).
    void destroy(VkDevice device);

    bool created() const { return image_ != VK_NULL_HANDLE; }
    bool pipelinesReady() const { return instPipeline_ != VK_NULL_HANDLE && legacyPipeline_ != VK_NULL_HANDLE; }
    VkDescriptorSetLayout descriptorSetLayout() const { return descriptorSetLayout_; }
    VkDescriptorSet descriptorSet() const { return descriptorSet_; }
    std::uint32_t uniformStride() const { return uniformStride_; } // dynamic-offset pitch (minUniformBufferOffsetAlignment-rounded)
    std::uint32_t uniformOffset(std::uint32_t slot) const { return slot * uniformStride_; }

    // Host write for one frame slot (caller waited that slot's fence first, like instMapped_ fills).
    void writeUniforms(std::uint32_t slot, const float lightVP[16], float enabled, float texelWorldSize) const;

    // Records the depth pass into an already-begun command buffer (before the main render pass).
    // Instanced: reuses the main pass per-slot instance buffer (binding1, 96B SceneInstance layout).
    void recordInstanced(VkCommandBuffer cmd, VkBuffer vertexBuffer, VkBuffer instanceBuffer, VkBuffer indexBuffer,
                         std::uint32_t instanceCount, const float lightVP[16]) const;
    // CLAIM #119 grouped instanced depth draws: one depth draw per geometry-shape group over the
    // same per-slot instance buffer (instances already stable-grouped by shape, firstInstance
    // offsets into binding1). recordInstanced above is the single-group (36-index cube) delegate.
    struct DrawGroup {
        VkBuffer vertexBuffer = VK_NULL_HANDLE;
        VkBuffer indexBuffer = VK_NULL_HANDLE;
        std::uint32_t indexCount = 0;
        std::uint32_t instanceCount = 0;
        std::uint32_t firstInstance = 0;
    };
    void recordInstancedGrouped(VkCommandBuffer cmd, VkBuffer instanceBuffer, const DrawGroup* groups,
                                std::uint32_t groupCount, const float lightVP[16]) const;
    // Legacy: `models` is instanceCount column-major float4x4s (built by the caller, who owns makeSceneModel).
    void recordLegacy(VkCommandBuffer cmd, VkBuffer vertexBuffer, VkBuffer indexBuffer,
                      const float* models, std::uint32_t instanceCount, const float lightVP[16]) const;

private:
    void beginPass(VkCommandBuffer cmd) const;
    VkResult createPipelines(VkDevice device, const char* instVsSpvPath, const char* legacyVsSpvPath, const char* psSpvPath);
    void destroyPipelines(VkDevice device);

    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory imageMemory_ = VK_NULL_HANDLE;
    VkImageView imageView_ = VK_NULL_HANDLE;
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    VkFramebuffer framebuffer_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptorSetLayout_ = VK_NULL_HANDLE; // set1: b0 sampled image, b1 sampler, b2 dynamic UBO (fragment)
    VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;
    VkDescriptorSet descriptorSet_ = VK_NULL_HANDLE;
    VkBuffer uniformBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory uniformMemory_ = VK_NULL_HANDLE;
    void* uniformMapped_ = nullptr;
    std::uint32_t uniformStride_ = sizeof(ShadowUniforms);
    std::uint32_t framesInFlight_ = 0;
    VkPipelineLayout instPipelineLayout_ = VK_NULL_HANDLE; // push: lightVP[16] only (vertex)
    VkPipeline instPipeline_ = VK_NULL_HANDLE;
    VkPipelineLayout legacyPipelineLayout_ = VK_NULL_HANDLE; // push: model[16] + lightVP[16] (vertex)
    VkPipeline legacyPipeline_ = VK_NULL_HANDLE;
};

} // namespace Renderer
} // namespace RobloxPlatform
