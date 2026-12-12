// ================================
// 	ROBLOX ENGINE REWRITE
//
//	VulkanShadow.cpp - directional shadow map depth pass + set1 descriptors (CLAIM #113, research R4).
//
//	Old-code contract (agents/research-renderer-oldcode.md R4, Hm/ROBLOX2016 tree):
//	- Write (shaders/source/shadow.hlsl:40-50): VS passes shadowPrepareSample(posWorld) (common.h:228-233),
//	  PS writes float4(depth,1,0,0), depth = lpos.z (common.h:235-238) into an RGBA8 map + blur post-pass.
//	  V1 DIVERGENCE (task-prescribed): this TU writes a real D32 depth attachment instead (no color
//	  target, no blur yet); the PS still consumes only the depth term of that contract.
//	- Sample (common.h:240-252): single tap, no PCF; shadowStep(d,z)=step(d,z)*saturate(9-20|z-0.5|),
//	  visibility = 1 - shadowStep * stored.g * strength. V1: stored.g/strength collapse to params.x
//	  (enabled) and the factor multiplies ONLY the Lamp0 diffuse term (task; old :293 multiplied the
//	  whole diffuseIntensity incl. Lamp1 and :297 specular - see agents/vera.md gaps).
//	- Sizes (SceneManager.cpp:646-661,1479-1488): desktop RGBA8 256/512/1024, texel 0.2, picked by
//	  qualityLevel (>=14 -> 1024). V1: fixed 1024 (top tier) - this renderer has no quality level yet.
//	- Camera (SceneManager.cpp:1361-1366,1407-1433): centre = pointOfInterest, shadowRadius =
//	  size*texelSize/2 (=102.4 at 1024), shadowDepthRadius = 64, ortho proj x/y = 1/radius, plus a
//	  tx/ty texel-rounding term (snap). V1 fit: sphere around the fitted scene centre with
//	  half-extent = fitted radius (degenerate -> fixed 128-stud box, radius 64, per task), no snap
//	  (snap only matters when the camera moves texel-by-texel; documented gap).
//	- Blur (SceneManager.cpp:1440-1472): two ShadowBlurFS separable passes - NOT in v1 (task: document).
//
//	Descriptor design: the scene push block is already 256B == the probed device
//	maxPushConstantsSize (CLAIM #111, RTX 5060), so lightVP cannot ride push constants there.
//	V1 puts lightVP+params in a UNIFORM BUFFER_DYNAMIC (one buffer, per-frame-slot pitch =
//	minUniformBufferOffsetAlignment-rounded sizeof(ShadowUniforms)) bound as set1 binding2 next to
//	the depth image (b0) + sampler (b1). Pipeline layouts for scene/inst become {set0 stud, set1 shadow}.
//
//	TODOS: ShadowBlurFS 2-pass blur + RGBA8 depth-capable target, cascades, quality sizes, texel snap
// ================================
#include "RobloxPlatform/renderer/vulkan/VulkanShadow.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

namespace RobloxPlatform {
namespace Renderer {
namespace {

bool findMemoryType(VkPhysicalDevice phys, std::uint32_t typeBits, VkMemoryPropertyFlags required, std::uint32_t& out) {
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(phys, &props);
    for (std::uint32_t i = 0; i < props.memoryTypeCount; ++i)
        if ((typeBits & (1u << i)) && (props.memoryTypes[i].propertyFlags & required) == required) { out = i; return true; }
    return false;
}
VkResult allocateMemory(VkDevice dev, VkPhysicalDevice phys, const VkMemoryRequirements& req,
                        VkMemoryPropertyFlags required, VkDeviceMemory& out) {
    std::uint32_t typeIndex = 0;
    if (!findMemoryType(phys, req.memoryTypeBits, required, typeIndex)) return VK_ERROR_INITIALIZATION_FAILED;
    VkMemoryAllocateInfo info{}; info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    info.allocationSize = req.size; info.memoryTypeIndex = typeIndex;
    return vkAllocateMemory(dev, &info, nullptr, &out);
}
bool readSpirvFile(const char* path, std::vector<std::uint32_t>& out) {
    if (!path || !*path) return false;
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return false;
    const std::streampos end = file.tellg();
    if (end <= 0 || (end % 4) != 0) return false;
    out.resize(static_cast<std::size_t>(end) / sizeof(std::uint32_t));
    file.seekg(0, std::ios::beg);
    return static_cast<bool>(file.read(reinterpret_cast<char*>(out.data()), end));
}
VkResult createShaderModule(VkDevice dev, const std::vector<std::uint32_t>& code, VkShaderModule& out) {
    if (code.empty() || code[0] != 0x07230203u) return VK_ERROR_INITIALIZATION_FAILED;
    VkShaderModuleCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = code.size() * sizeof(std::uint32_t); info.pCode = code.data();
    return vkCreateShaderModule(dev, &info, nullptr, &out);
}
// Column-major mat4 helpers (same convention as VulkanSwapchain.cpp CubeMat4, duplicated to keep this TU modular).
using Mat4 = float[16];
void matIdentity(Mat4& m) { std::memset(m, 0, sizeof(m)); m[0] = m[5] = m[10] = m[15] = 1.0f; }
void matMultiply(Mat4& out, const Mat4& a, const Mat4& b) { // out = a*b, column-major
    Mat4 r{};
    for (int c = 0; c < 4; ++c) for (int row = 0; row < 4; ++row) {
        float sum = 0.0f;
        for (int k = 0; k < 4; ++k) sum += a[k * 4 + row] * b[c * 4 + k];
        r[c * 4 + row] = sum;
    }
    std::memcpy(out, r, sizeof(r));
}
float length3(const float v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
void normalize3(float v[3], const float fallback[3]) {
    const float len = length3(v);
    if (len > 0.0f && std::isfinite(len)) { v[0] /= len; v[1] /= len; v[2] /= len; }
    else { v[0] = fallback[0]; v[1] = fallback[1]; v[2] = fallback[2]; }
}
struct LegacyPush { float model[16]; float lightVP[16]; };
static_assert(sizeof(LegacyPush) == 128, "legacy shadow push is model@0 + lightVP@64 (128B)");

} // namespace

void computeShadowLightVP(const float sunDir[3], const float centre[3], float radius, float lightVP[16]) {
    // Degenerate guards: bad dir -> +Y (straight down shadow), bad radius -> fixed 128-stud box (r=64, task v1 fallback).
    float dir[3] = {0.0f, 1.0f, 0.0f};
    if (sunDir) { dir[0] = sunDir[0]; dir[1] = sunDir[1]; dir[2] = sunDir[2]; }
    const float upFallback[3] = {0.0f, 1.0f, 0.0f};
    normalize3(dir, upFallback);
    const float centreSafe[3] = {centre && std::isfinite(centre[0]) ? centre[0] : 0.0f,
                                 centre && std::isfinite(centre[1]) ? centre[1] : 0.0f,
                                 centre && std::isfinite(centre[2]) ? centre[2] : 0.0f};
    if (!std::isfinite(radius) || radius < 0.5f) radius = 64.0f; // fixed 128-stud box (diameter 128)
    // Eye along +sunDir from centre so the view looks along -sunDir (light travel direction),
    // old getShadowCamera lookAt(pointOfInterest - Lamp0Dir) with Lamp0Dir = -sunDir (SceneManager.cpp:1412).
    const float dist = radius * 2.0f + 8.0f;
    const float eye[3] = {centreSafe[0] + dir[0] * dist, centreSafe[1] + dir[1] * dist, centreSafe[2] + dir[2] * dist};
    // View axes (RH lookAt, same construction as makeSceneViewProj): zBack = eye-centre = sunDir.
    float zAxis[3] = {dir[0], dir[1], dir[2]};
    float upHint[3] = {0.0f, 1.0f, 0.0f};
    if (std::fabs(zAxis[1]) > 0.9f) { upHint[0] = 1.0f; upHint[1] = 0.0f; upHint[2] = 0.0f; } // sun near zenith: pick a non-parallel hint
    float xAxis[3] = {upHint[1] * zAxis[2] - upHint[2] * zAxis[1], upHint[2] * zAxis[0] - upHint[0] * zAxis[2], upHint[0] * zAxis[1] - upHint[1] * zAxis[0]};
    normalize3(xAxis, upFallback);
    if (std::fabs(xAxis[1]) > 0.999f) { xAxis[0] = 1.0f; xAxis[1] = 0.0f; xAxis[2] = 0.0f; } // hint==dir degenerate safety
    float yAxis[3] = {zAxis[1] * xAxis[2] - zAxis[2] * xAxis[1], zAxis[2] * xAxis[0] - zAxis[0] * xAxis[2], zAxis[0] * xAxis[1] - zAxis[1] * xAxis[0]};
    Mat4 view{}; matIdentity(view);
    const float axes[3][3] = {{xAxis[0], xAxis[1], xAxis[2]}, {yAxis[0], yAxis[1], yAxis[2]}, {zAxis[0], zAxis[1], zAxis[2]}};
    for (int row = 0; row < 3; ++row) {
        float dot = 0.0f;
        for (int c = 0; c < 3; ++c) { view[c * 4 + row] = axes[row][c]; dot += axes[row][c] * eye[c]; }
        view[12 + row] = -dot;
    }
    // Ortho (Vulkan clip z [0,1], RH view looking down -Z): half-extent = radius (sphere fit),
    // near/far bracket the fit sphere along the light dir with 2 studs of slack each side.
    const float nearPlane = std::max(0.5f, dist - radius - 2.0f);
    const float farPlane = dist + radius + 2.0f;
    Mat4 ortho{}; matIdentity(ortho);
    ortho[0] = 1.0f / radius;
    ortho[5] = 1.0f / radius;
    ortho[10] = -1.0f / (farPlane - nearPlane);
    ortho[14] = -nearPlane / (farPlane - nearPlane);
    Mat4 vp{};
    matMultiply(vp, ortho, view);
    std::memcpy(lightVP, vp, sizeof(Mat4));
}

VkResult VulkanShadow::create(VkDevice device, VkPhysicalDevice physicalDevice, VkQueue queue, VkCommandPool commandPool,
                              std::uint32_t framesInFlight, const char* instVsSpvPath, const char* legacyVsSpvPath, const char* psSpvPath) {
    if (!device || !physicalDevice || !queue || !commandPool || framesInFlight == 0) return VK_ERROR_INITIALIZATION_FAILED;
    if (created()) { vkDeviceWaitIdle(device); destroy(device); } // re-create path (teardown normally owns this)
    framesInFlight_ = framesInFlight;
    VkResult result = VK_SUCCESS;
    // --- depth image (D32 preferred, task) ---
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    const VkFormat candidates[] = {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT};
    for (VkFormat want : candidates) {
        VkFormatProperties props{};
        vkGetPhysicalDeviceFormatProperties(physicalDevice, want, &props);
        const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        if ((props.optimalTilingFeatures & need) == need) { depthFormat = want; break; }
    }
    if (depthFormat == VK_FORMAT_UNDEFINED) return VK_ERROR_INITIALIZATION_FAILED;
    {
        VkImageCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        info.imageType = VK_IMAGE_TYPE_2D; info.format = depthFormat;
        info.extent = {kShadowMapSize, kShadowMapSize, 1};
        info.mipLevels = 1; info.arrayLayers = 1; info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE; info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        result = vkCreateImage(device, &info, nullptr, &image_);
        if (result == VK_SUCCESS) { VkMemoryRequirements req{}; vkGetImageMemoryRequirements(device, image_, &req); result = allocateMemory(device, physicalDevice, req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, imageMemory_); }
        if (result == VK_SUCCESS) result = vkBindImageMemory(device, image_, imageMemory_, 0);
        if (result == VK_SUCCESS) {
            VkImageViewCreateInfo view{}; view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            view.image = image_; view.viewType = VK_IMAGE_VIEW_TYPE_2D; view.format = depthFormat;
            view.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
            result = vkCreateImageView(device, &view, nullptr, &imageView_);
        }
    }
    if (result == VK_SUCCESS) { // bilinear sample (old s3 Linear/Clamp, MaterialGenerator.cpp setupCommonTextures via spec R4/R3.3), no compare (raw depth .r)
        VkSamplerCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        info.magFilter = VK_FILTER_LINEAR; info.minFilter = VK_FILTER_LINEAR;
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST; info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.mipLodBias = 0.0f; info.anisotropyEnable = VK_FALSE; info.maxAnisotropy = 1.0f;
        info.compareEnable = VK_FALSE; info.minLod = 0.0f; info.maxLod = 0.0f; info.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
        result = vkCreateSampler(device, &info, nullptr, &sampler_);
    }
    if (result == VK_SUCCESS) { // depth-only render pass; final layout = shader-read for the main PS tap
        VkAttachmentDescription att{}; att.format = depthFormat; att.samples = VK_SAMPLE_COUNT_1_BIT;
        att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; att.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkAttachmentReference depthRef{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{}; sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.pDepthStencilAttachment = &depthRef;
        VkSubpassDependency deps[2]{};
        deps[0] = {VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
                   VK_ACCESS_MEMORY_READ_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_DEPENDENCY_BY_REGION_BIT};
        deps[1] = {0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                   VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_DEPENDENCY_BY_REGION_BIT};
        VkRenderPassCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        info.attachmentCount = 1; info.pAttachments = &att; info.subpassCount = 1; info.pSubpasses = &sub;
        info.dependencyCount = 2; info.pDependencies = deps;
        result = vkCreateRenderPass(device, &info, nullptr, &renderPass_);
    }
    if (result == VK_SUCCESS) {
        VkFramebufferCreateInfo fb{}; fb.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fb.renderPass = renderPass_; fb.attachmentCount = 1; fb.pAttachments = &imageView_;
        fb.width = kShadowMapSize; fb.height = kShadowMapSize; fb.layers = 1;
        result = vkCreateFramebuffer(device, &fb, nullptr, &framebuffer_);
    }
    // --- dynamic UBO (one buffer, slot pitch) ---
    if (result == VK_SUCCESS) {
        VkPhysicalDeviceProperties physProps{};
        vkGetPhysicalDeviceProperties(physicalDevice, &physProps);
        const std::uint32_t align = physProps.limits.minUniformBufferOffsetAlignment > 0 ? static_cast<std::uint32_t>(physProps.limits.minUniformBufferOffsetAlignment) : 1;
        uniformStride_ = static_cast<std::uint32_t>(((sizeof(ShadowUniforms) + static_cast<std::size_t>(align) - 1) / align) * align);
        const VkDeviceSize bytes = static_cast<VkDeviceSize>(uniformStride_) * framesInFlight_;
        VkBufferCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        info.size = bytes; info.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT; info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        result = vkCreateBuffer(device, &info, nullptr, &uniformBuffer_);
        if (result == VK_SUCCESS) { VkMemoryRequirements req{}; vkGetBufferMemoryRequirements(device, uniformBuffer_, &req); result = allocateMemory(device, physicalDevice, req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, uniformMemory_); }
        if (result == VK_SUCCESS) result = vkBindBufferMemory(device, uniformBuffer_, uniformMemory_, 0);
        if (result == VK_SUCCESS) result = vkMapMemory(device, uniformMemory_, 0, bytes, 0, &uniformMapped_);
        if (result == VK_SUCCESS && uniformMapped_) std::memset(uniformMapped_, 0, static_cast<std::size_t>(bytes));
    }
    // --- set1 descriptor (layout/pool/set) ---
    if (result == VK_SUCCESS) {
        VkDescriptorSetLayoutBinding bindings[3]{};
        bindings[0] = {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        bindings[1] = {1, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        bindings[2] = {2, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        info.bindingCount = 3; info.pBindings = bindings;
        result = vkCreateDescriptorSetLayout(device, &info, nullptr, &descriptorSetLayout_);
    }
    if (result == VK_SUCCESS) {
        VkDescriptorPoolSize sizes[3] = {{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1}, {VK_DESCRIPTOR_TYPE_SAMPLER, 1}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1}};
        VkDescriptorPoolCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        info.maxSets = 1; info.poolSizeCount = 3; info.pPoolSizes = sizes;
        result = vkCreateDescriptorPool(device, &info, nullptr, &descriptorPool_);
    }
    if (result == VK_SUCCESS) {
        VkDescriptorSetAllocateInfo alloc{}; alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        alloc.descriptorPool = descriptorPool_; alloc.descriptorSetCount = 1; alloc.pSetLayouts = &descriptorSetLayout_;
        result = vkAllocateDescriptorSets(device, &alloc, &descriptorSet_);
    }
    if (result == VK_SUCCESS) {
        VkDescriptorImageInfo imageInfo{}; imageInfo.imageView = imageView_; imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkDescriptorImageInfo samplerInfo{}; samplerInfo.sampler = sampler_;
        VkDescriptorBufferInfo bufferInfo{}; bufferInfo.buffer = uniformBuffer_; bufferInfo.offset = 0; bufferInfo.range = sizeof(ShadowUniforms);
        VkWriteDescriptorSet writes[3]{};
        writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; writes[0].dstSet = descriptorSet_; writes[0].dstBinding = 0; writes[0].descriptorCount = 1; writes[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE; writes[0].pImageInfo = &imageInfo;
        writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; writes[1].dstSet = descriptorSet_; writes[1].dstBinding = 1; writes[1].descriptorCount = 1; writes[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER; writes[1].pImageInfo = &samplerInfo;
        writes[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; writes[2].dstSet = descriptorSet_; writes[2].dstBinding = 2; writes[2].descriptorCount = 1; writes[2].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC; writes[2].pBufferInfo = &bufferInfo;
        vkUpdateDescriptorSets(device, 3, writes, 0, nullptr);
    }
    if (result == VK_SUCCESS) { // one-time transition so the descriptor's SHADER_READ_ONLY layout is already true before any frame binds set1 (depth pass may be skipped for many frames)
        VkCommandBufferAllocateInfo alloc{}; alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        alloc.commandPool = commandPool; alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; alloc.commandBufferCount = 1;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        result = vkAllocateCommandBuffers(device, &alloc, &cmd);
        VkFence fence = VK_NULL_HANDLE;
        if (result == VK_SUCCESS) { VkFenceCreateInfo fenceInfo{}; fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO; result = vkCreateFence(device, &fenceInfo, nullptr, &fence); }
        if (result == VK_SUCCESS) { VkCommandBufferBeginInfo begin{}; begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO; begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT; result = vkBeginCommandBuffer(cmd, &begin); }
        if (result == VK_SUCCESS) {
            VkImageMemoryBarrier b{}; b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = image_; b.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
            b.srcAccessMask = 0; b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
            result = vkEndCommandBuffer(cmd);
        }
        if (result == VK_SUCCESS) { VkSubmitInfo submit{}; submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO; submit.commandBufferCount = 1; submit.pCommandBuffers = &cmd; result = vkQueueSubmit(queue, 1, &submit, fence); }
        if (result == VK_SUCCESS) result = vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX);
        if (fence) vkDestroyFence(device, fence, nullptr);
        if (cmd) vkFreeCommandBuffers(device, commandPool, 1, &cmd);
    }
    if (result != VK_SUCCESS) { destroy(device); return result; }
    // Pipelines are best-effort: resources above are valid either way (PS samples with enabled=0).
    const VkResult pipeResult = createPipelines(device, instVsSpvPath, legacyVsSpvPath, psSpvPath);
    if (pipeResult != VK_SUCCESS)
        std::fprintf(stderr, "vera-shadow: depth pipelines unavailable (%d); shadows disabled this run (resources kept, PS taps gated off)\n", static_cast<int>(pipeResult));
    return VK_SUCCESS;
}

VkResult VulkanShadow::createPipelines(VkDevice device, const char* instVsSpvPath, const char* legacyVsSpvPath, const char* psSpvPath) {
    std::vector<std::uint32_t> instVsCode, legacyVsCode, psCode;
    if (!readSpirvFile(instVsSpvPath, instVsCode) || !readSpirvFile(legacyVsSpvPath, legacyVsCode) || !readSpirvFile(psSpvPath, psCode)) {
        std::fprintf(stderr, "vera-shadow: shadow .spv missing (inst=%s legacy=%s ps=%s)\n",
                     instVsSpvPath ? instVsSpvPath : "(null)", legacyVsSpvPath ? legacyVsSpvPath : "(null)", psSpvPath ? psSpvPath : "(null)");
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    VkShaderModule instVs = VK_NULL_HANDLE, legacyVs = VK_NULL_HANDLE, psModule = VK_NULL_HANDLE;
    VkResult result = createShaderModule(device, instVsCode, instVs);
    if (result == VK_SUCCESS) result = createShaderModule(device, legacyVsCode, legacyVs);
    if (result == VK_SUCCESS) result = createShaderModule(device, psCode, psModule);
    auto makePipeline = [&](VkShaderModule vsModule, const VkVertexInputBindingDescription* bindings, std::uint32_t bindingCount,
                            const VkVertexInputAttributeDescription* attributes, std::uint32_t attributeCount,
                            std::uint32_t pushSize, VkPipelineLayout& outLayout, VkPipeline& outPipeline) -> VkResult {
        VkPushConstantRange pushRange{}; pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT; pushRange.offset = 0; pushRange.size = pushSize;
        VkPipelineLayoutCreateInfo layoutInfo{}; layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        layoutInfo.pushConstantRangeCount = 1; layoutInfo.pPushConstantRanges = &pushRange;
        VkResult r = vkCreatePipelineLayout(device, &layoutInfo, nullptr, &outLayout);
        if (r != VK_SUCCESS) return r;
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT; stages[0].module = vsModule; stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; stages[1].module = psModule; stages[1].pName = "main";
        VkPipelineVertexInputStateCreateInfo vertexInput{}; vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vertexInput.vertexBindingDescriptionCount = bindingCount; vertexInput.pVertexBindingDescriptions = bindings;
        vertexInput.vertexAttributeDescriptionCount = attributeCount; vertexInput.pVertexAttributeDescriptions = attributes;
        VkPipelineInputAssemblyStateCreateInfo inputAssembly{}; inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkViewport viewport{}; viewport.width = static_cast<float>(kShadowMapSize); viewport.height = static_cast<float>(kShadowMapSize); viewport.maxDepth = 1.0f;
        VkRect2D scissor{}; scissor.extent = {kShadowMapSize, kShadowMapSize};
        VkPipelineViewportStateCreateInfo viewportState{}; viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewportState.viewportCount = 1; viewportState.pViewports = &viewport;
        viewportState.scissorCount = 1; viewportState.pScissors = &scissor;
        VkPipelineRasterizationStateCreateInfo rasterizer{}; rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rasterizer.depthClampEnable = VK_FALSE; rasterizer.rasterizerDiscardEnable = VK_FALSE;
        rasterizer.polygonMode = VK_POLYGON_MODE_FILL; rasterizer.cullMode = VK_CULL_MODE_NONE;
        rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rasterizer.lineWidth = 1.0f;
        rasterizer.depthBiasEnable = VK_TRUE; rasterizer.depthBiasConstantFactor = -1.0f; rasterizer.depthBiasSlopeFactor = 0.0f; // task: bias -1 (pulls casters toward the light; main pipelines carry the same -1, CLAIM #94)
        VkPipelineMultisampleStateCreateInfo multisample{}; multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo depthStencil{}; depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depthStencil.depthTestEnable = VK_TRUE; depthStencil.depthWriteEnable = VK_TRUE;
        depthStencil.depthCompareOp = VK_COMPARE_OP_LESS; // closest-to-light caster wins (clear 1.0)
        VkPipelineColorBlendStateCreateInfo blendState{}; blendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        blendState.attachmentCount = 0; // depth-only pass: no color attachments (D32 divergent from old RGBA8, see header)
        const VkDynamicState dynamicStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamicState{}; dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamicState.dynamicStateCount = 2; dynamicState.pDynamicStates = dynamicStates;
        VkGraphicsPipelineCreateInfo pipelineInfo{}; pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipelineInfo.stageCount = 2; pipelineInfo.pStages = stages;
        pipelineInfo.pVertexInputState = &vertexInput; pipelineInfo.pInputAssemblyState = &inputAssembly;
        pipelineInfo.pViewportState = &viewportState; pipelineInfo.pRasterizationState = &rasterizer;
        pipelineInfo.pMultisampleState = &multisample; pipelineInfo.pDepthStencilState = &depthStencil;
        pipelineInfo.pColorBlendState = &blendState; pipelineInfo.pDynamicState = &dynamicState;
        pipelineInfo.layout = outLayout; pipelineInfo.renderPass = renderPass_; pipelineInfo.subpass = 0;
        return vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &outPipeline);
    };
    if (result == VK_SUCCESS) { // instanced: binding0 pos(loc0,12B stride24 like SceneVertex) + binding1 model cols (loc2-5, 96B SceneInstance)
        VkVertexInputBindingDescription bindings[2]{};
        bindings[0] = {0, 24, VK_VERTEX_INPUT_RATE_VERTEX};
        bindings[1] = {1, 96, VK_VERTEX_INPUT_RATE_INSTANCE};
        VkVertexInputAttributeDescription attributes[5]{};
        attributes[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
        attributes[1] = {2, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0};
        attributes[2] = {3, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 16};
        attributes[3] = {4, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 32};
        attributes[4] = {5, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 48};
        result = makePipeline(instVs, bindings, 2, attributes, 5, 64, instPipelineLayout_, instPipeline_);
    }
    if (result == VK_SUCCESS) { // legacy: binding0 pos only, model ride push with lightVP
        VkVertexInputBindingDescription binding{}; binding.binding = 0; binding.stride = 24; binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        VkVertexInputAttributeDescription attribute{}; attribute = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
        result = makePipeline(legacyVs, &binding, 1, &attribute, 1, static_cast<std::uint32_t>(sizeof(LegacyPush)), legacyPipelineLayout_, legacyPipeline_);
    }
    if (instVs) vkDestroyShaderModule(device, instVs, nullptr);
    if (legacyVs) vkDestroyShaderModule(device, legacyVs, nullptr);
    if (psModule) vkDestroyShaderModule(device, psModule, nullptr);
    if (result != VK_SUCCESS) { destroyPipelines(device); return result; }
    return VK_SUCCESS;
}

void VulkanShadow::destroyPipelines(VkDevice device) {
    if (!device) { instPipeline_ = legacyPipeline_ = VK_NULL_HANDLE; instPipelineLayout_ = legacyPipelineLayout_ = VK_NULL_HANDLE; return; }
    if (instPipeline_) vkDestroyPipeline(device, instPipeline_, nullptr);
    instPipeline_ = VK_NULL_HANDLE;
    if (legacyPipeline_) vkDestroyPipeline(device, legacyPipeline_, nullptr);
    legacyPipeline_ = VK_NULL_HANDLE;
    if (instPipelineLayout_) vkDestroyPipelineLayout(device, instPipelineLayout_, nullptr);
    instPipelineLayout_ = VK_NULL_HANDLE;
    if (legacyPipelineLayout_) vkDestroyPipelineLayout(device, legacyPipelineLayout_, nullptr);
    legacyPipelineLayout_ = VK_NULL_HANDLE;
}

void VulkanShadow::destroy(VkDevice device) {
    if (!device) {
        image_ = VK_NULL_HANDLE; imageView_ = VK_NULL_HANDLE; sampler_ = VK_NULL_HANDLE;
        renderPass_ = VK_NULL_HANDLE; framebuffer_ = VK_NULL_HANDLE;
        descriptorSetLayout_ = VK_NULL_HANDLE; descriptorPool_ = VK_NULL_HANDLE; descriptorSet_ = VK_NULL_HANDLE;
        uniformBuffer_ = VK_NULL_HANDLE; uniformMapped_ = nullptr; framesInFlight_ = 0;
        destroyPipelines(nullptr);
        return;
    }
    destroyPipelines(device);
    if (framebuffer_) vkDestroyFramebuffer(device, framebuffer_, nullptr);
    framebuffer_ = VK_NULL_HANDLE;
    if (renderPass_) vkDestroyRenderPass(device, renderPass_, nullptr);
    renderPass_ = VK_NULL_HANDLE;
    if (descriptorPool_) vkDestroyDescriptorPool(device, descriptorPool_, nullptr); // set dies with pool
    descriptorPool_ = VK_NULL_HANDLE; descriptorSet_ = VK_NULL_HANDLE;
    if (descriptorSetLayout_) vkDestroyDescriptorSetLayout(device, descriptorSetLayout_, nullptr);
    descriptorSetLayout_ = VK_NULL_HANDLE;
    if (sampler_) vkDestroySampler(device, sampler_, nullptr);
    sampler_ = VK_NULL_HANDLE;
    if (imageView_) vkDestroyImageView(device, imageView_, nullptr);
    imageView_ = VK_NULL_HANDLE;
    if (image_) vkDestroyImage(device, image_, nullptr);
    image_ = VK_NULL_HANDLE;
    if (imageMemory_) vkFreeMemory(device, imageMemory_, nullptr);
    imageMemory_ = VK_NULL_HANDLE;
    if (uniformBuffer_) vkDestroyBuffer(device, uniformBuffer_, nullptr);
    uniformBuffer_ = VK_NULL_HANDLE;
    if (uniformMapped_) vkUnmapMemory(device, uniformMemory_);
    uniformMapped_ = nullptr;
    if (uniformMemory_) vkFreeMemory(device, uniformMemory_, nullptr);
    uniformMemory_ = VK_NULL_HANDLE;
    framesInFlight_ = 0;
}

void VulkanShadow::writeUniforms(std::uint32_t slot, const float lightVP[16], float enabled, float texelWorldSize) const {
    if (!uniformMapped_ || slot >= framesInFlight_) return;
    ShadowUniforms u{};
    if (lightVP) std::memcpy(u.lightVP, lightVP, sizeof(u.lightVP));
    else { for (int i = 0; i < 16; i += 5) u.lightVP[i] = 1.0f; } // identity fallback (gated off anyway)
    u.params[0] = enabled;
    u.params[1] = static_cast<float>(kShadowMapSize);
    u.params[2] = texelWorldSize;
    u.params[3] = 0.0f;
    std::memcpy(static_cast<char*>(uniformMapped_) + static_cast<std::size_t>(slot) * uniformStride_, &u, sizeof(u));
}

void VulkanShadow::beginPass(VkCommandBuffer cmd) const {
    VkRenderPassBeginInfo pass{}; pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    pass.renderPass = renderPass_; pass.framebuffer = framebuffer_;
    pass.renderArea = {{0, 0}, {kShadowMapSize, kShadowMapSize}};
    VkClearValue clear{}; clear.depthStencil = {1.0f, 0}; // old clear depth 1.0 (SceneManager.cpp:1385 clearFramebuffer(...,1.f,0) analogue)
    pass.clearValueCount = 1; pass.pClearValues = &clear;
    vkCmdBeginRenderPass(cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);
    VkViewport viewport{}; viewport.width = static_cast<float>(kShadowMapSize); viewport.height = static_cast<float>(kShadowMapSize); viewport.maxDepth = 1.0f;
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    VkRect2D scissor{}; scissor.extent = {kShadowMapSize, kShadowMapSize};
    vkCmdSetScissor(cmd, 0, 1, &scissor);
}

void VulkanShadow::recordInstancedGrouped(VkCommandBuffer cmd, VkBuffer instanceBuffer, const DrawGroup* groups,
                                          std::uint32_t groupCount, const float lightVP[16]) const {
    if (!pipelinesReady() || !cmd || !instanceBuffer || !groups || groupCount == 0 || !lightVP) return;
    beginPass(cmd);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, instPipeline_);
    vkCmdPushConstants(cmd, instPipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, 64, lightVP);
    for (std::uint32_t g = 0; g < groupCount; ++g) { // CLAIM #119: per-shape geometry, firstInstance into the shared instance buffer
        const DrawGroup& group = groups[g];
        if (!group.vertexBuffer || !group.indexBuffer || group.indexCount == 0 || group.instanceCount == 0) continue;
        const VkBuffer buffers[2] = {group.vertexBuffer, instanceBuffer};
        const VkDeviceSize offsets[2] = {0, 0};
        vkCmdBindVertexBuffers(cmd, 0, 2, buffers, offsets);
        vkCmdBindIndexBuffer(cmd, group.indexBuffer, 0, VK_INDEX_TYPE_UINT16);
        vkCmdDrawIndexed(cmd, group.indexCount, group.instanceCount, 0, 0, group.firstInstance);
    }
    vkCmdEndRenderPass(cmd); // -> SHADER_READ_ONLY_OPTIMAL for the main PS tap (pass finalLayout)
}

void VulkanShadow::recordInstanced(VkCommandBuffer cmd, VkBuffer vertexBuffer, VkBuffer instanceBuffer, VkBuffer indexBuffer,
                                   std::uint32_t instanceCount, const float lightVP[16]) const {
    const DrawGroup group{vertexBuffer, indexBuffer, 36, instanceCount, 0}; // single-group delegate (legacy cube callers)
    recordInstancedGrouped(cmd, instanceBuffer, &group, 1, lightVP);
}

void VulkanShadow::recordLegacy(VkCommandBuffer cmd, VkBuffer vertexBuffer, VkBuffer indexBuffer,
                                const float* models, std::uint32_t instanceCount, const float lightVP[16]) const {
    if (!pipelinesReady() || !cmd || !vertexBuffer || !indexBuffer || !models || instanceCount == 0 || !lightVP) return;
    beginPass(cmd);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, legacyPipeline_);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer, &offset);
    vkCmdBindIndexBuffer(cmd, indexBuffer, 0, VK_INDEX_TYPE_UINT16);
    for (std::uint32_t i = 0; i < instanceCount; ++i) {
        LegacyPush push{};
        std::memcpy(push.model, models + static_cast<std::size_t>(i) * 16, sizeof(push.model));
        std::memcpy(push.lightVP, lightVP, sizeof(push.lightVP));
        vkCmdPushConstants(cmd, legacyPipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, static_cast<std::uint32_t>(sizeof(push)), &push);
        vkCmdDrawIndexed(cmd, 36, 1, 0, 0, 0);
    }
    vkCmdEndRenderPass(cmd);
}

} // namespace Renderer
} // namespace RobloxPlatform
