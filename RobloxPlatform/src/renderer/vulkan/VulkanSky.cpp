// ================================
// 	ROBLOX ENGINE REWRITE
//
//	VulkanSky.cpp - Loads the 6 OLD plainsky faces and uploads one cube image.
//
//	TODOS: cubemap mipmaps (see agents/vera.md CLAIM #102)
// ================================
#include "RobloxPlatform/renderer/vulkan/VulkanSky.h"
#include "../../assets/TextureLoader.h" // CLAIM #96 GDI+ loader (RGBA8 top-down)

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace RobloxPlatform {
namespace Renderer {
namespace {

bool findMemoryType(VkPhysicalDevice phys, std::uint32_t typeBits, VkMemoryPropertyFlags required, std::uint32_t& out) { // first type carrying all required flags
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(phys, &props);
    for (std::uint32_t i = 0; i < props.memoryTypeCount; ++i)
        if ((typeBits & (1u << i)) && (props.memoryTypes[i].propertyFlags & required) == required) { out = i; return true; }
    return false;
}
VkResult allocateMemory(VkDevice dev, VkPhysicalDevice phys, const VkMemoryRequirements& req, VkMemoryPropertyFlags required, VkDeviceMemory& out) { // DEVICE_LOCAL for the cube image, HOST_VISIBLE for staging
    std::uint32_t typeIndex = 0;
    if (!findMemoryType(phys, req.memoryTypeBits, required, typeIndex)) return VK_ERROR_INITIALIZATION_FAILED;
    VkMemoryAllocateInfo info{}; info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    info.allocationSize = req.size; info.memoryTypeIndex = typeIndex;
    return vkAllocateMemory(dev, &info, nullptr, &out);
}
bool createHostBuffer(VkDevice dev, VkPhysicalDevice phys, VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer& outBuffer, VkDeviceMemory& outMemory, void*& outMapped) { // one-shot staging for the cube upload (mirrors the wave-4 host-buffer helper)
    VkBufferCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO; info.size = size;
    info.usage = usage; info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkResult result = vkCreateBuffer(dev, &info, nullptr, &outBuffer);
    if (result == VK_SUCCESS) { VkMemoryRequirements req{}; vkGetBufferMemoryRequirements(dev, outBuffer, &req); result = allocateMemory(dev, phys, req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, outMemory); }
    if (result == VK_SUCCESS) result = vkBindBufferMemory(dev, outBuffer, outMemory, 0);
    if (result == VK_SUCCESS) result = vkMapMemory(dev, outMemory, 0, size, 0, &outMapped);
    return result == VK_SUCCESS;
}
void imageBarrierCube(VkCommandBuffer cmd, VkImage image, VkImageLayout oldL, VkImageLayout newL, VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage, VkAccessFlags srcAccess, VkAccessFlags dstAccess) { // whole cube (6 layers, 1 mip)
    VkImageMemoryBarrier b{}; b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    b.oldLayout = oldL; b.newLayout = newL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image; b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 6};
    b.srcAccessMask = srcAccess; b.dstAccessMask = dstAccess;
    vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
}
// Face table in Vulkan cube layer order; rotate verbatim-per-face upload turns (square faces only, see vera.md CLAIM #102 edge analysis).
struct SkyFace { const char* file; std::uint32_t layer; int rotate; }; // rotate 0 = identity, 1 = +Y turn (dst(x,y)=src(y,N-1-x)), 3 = -Y turn (dst(x,y)=src(N-1-y,x))
const SkyFace kSkyFaces[6] = {
    {"null_plainsky512_rt.jpg", 0, 0}, // layer0 +X = SkyboxRt (old Sky.cpp:350 NORM_X)
    {"null_plainsky512_lf.jpg", 1, 0}, // layer1 -X = SkyboxLf (old Sky.cpp:353 NORM_X_NEG)
    {"null_plainsky512_up.jpg", 2, 1}, // layer2 +Y = SkyboxUp (old Sky.cpp:351 NORM_Y), uploaded rotated so its edges meet the side faces (PIL-measured: all 12 cube edges MAD<=4.6)
    {"null_plainsky512_dn.jpg", 3, 3}, // layer3 -Y = SkyboxDn (old Sky.cpp:354 NORM_Y_NEG), uploaded rotated (same measurement)
    {"null_plainsky512_bk.jpg", 4, 0}, // layer4 +Z = SkyboxBk (old Sky.cpp:352 NORM_Z)
    {"null_plainsky512_ft.jpg", 5, 0}, // layer5 -Z = SkyboxFt (old Sky.cpp:355 NORM_Z_NEG)
};
bool loadFace(const std::string& siblingDir, const char* file, Assets::LoadedImage& out, std::string& usedPath) { // sibling of the sky .spv first, then the prod content roots (studs precedent)
    std::string candidates[7];
    std::size_t count = 0;
    if (!siblingDir.empty()) candidates[count++] = siblingDir + file;
    candidates[count++] = std::string("content/shared/sky/") + file;
    candidates[count++] = std::string("content/shared/textures/") + file;
    candidates[count++] = std::string("../content/shared/sky/") + file;
    candidates[count++] = std::string("../content/shared/textures/") + file;
    candidates[count++] = std::string("../../content/shared/sky/") + file;
    candidates[count++] = std::string("../../../../content/shared/sky/") + file;
    for (std::size_t i = 0; i < count; ++i)
        if (Assets::loadImageRGBA8(candidates[i].c_str(), out)) { usedPath = candidates[i]; return true; }
    return false;
}
void rotatedCopy(const Assets::LoadedImage& src, std::uint8_t* dst, int rotate) { // writes one W*H RGBA8 layer; rotate 1/3 formulas measured against the authored cube net (see vera.md)
    const std::uint32_t n = src.width;
    for (std::uint32_t y = 0; y < src.height; ++y) {
        for (std::uint32_t x = 0; x < src.width; ++x) {
            std::uint32_t sx = x;
            std::uint32_t sy = y;
            if (rotate == 1) { sx = y; sy = n - 1 - x; } // +Y: dst(x,y)=src(y,N-1-x)
            else if (rotate == 3) { sx = n - 1 - y; sy = x; } // -Y: dst(x,y)=src(N-1-y,x)
            const std::uint8_t* s = &src.rgba[(static_cast<std::size_t>(sy) * src.width + sx) * 4];
            std::uint8_t* d = dst + (static_cast<std::size_t>(y) * src.width + x) * 4;
            d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
        }
    }
}

} // namespace

VkResult VulkanSky::create(VkDevice device, VkPhysicalDevice physicalDevice, VkQueue queue, VkCommandPool commandPool, const std::string& siblingDirIn) {
    if (image_ != VK_NULL_HANDLE) return VK_SUCCESS; // device-lifetime cache: swapchain recreates reuse the uploaded cube
    if (!device || !physicalDevice || queue == VK_NULL_HANDLE || commandPool == VK_NULL_HANDLE) return VK_ERROR_INITIALIZATION_FAILED;
    std::string siblingDir = siblingDirIn;
    if (!siblingDir.empty() && siblingDir.back() != '/' && siblingDir.back() != '\\') siblingDir += '/';
    Assets::LoadedImage faces[6];
    std::string usedPaths[6];
    bool haveFaces = true;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    for (const SkyFace& face : kSkyFaces) {
        Assets::LoadedImage& slot = faces[face.layer];
        if (!loadFace(siblingDir, face.file, slot, usedPaths[face.layer])) { haveFaces = false; std::fprintf(stderr, "vera-sky: face %s not found (sibling %s + content/shared/sky); cubemap unavailable\n", face.file, siblingDir.c_str()); continue; }
        if (slot.width != slot.height) { haveFaces = false; std::fprintf(stderr, "vera-sky: face %s is %ux%u (not square); cubemap unavailable\n", face.file, slot.width, slot.height); continue; }
        if (width == 0) { width = slot.width; height = slot.height; }
        else if (slot.width != width || slot.height != height) { haveFaces = false; std::fprintf(stderr, "vera-sky: face %s size %ux%u != first face %ux%u; cubemap unavailable\n", face.file, slot.width, slot.height, width, height); }
    }
    if (!haveFaces) { std::fprintf(stderr, "vera-sky: cubemap faces incomplete; gradient fallback active (texParams.x=0)\n"); width = 1; height = 1; }
    const VkDeviceSize layerBytes = static_cast<VkDeviceSize>(width) * height * 4;
    const VkDeviceSize imageBytes = layerBytes * 6;
    VkBuffer stagingBuffer = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    void* stagingMapped = nullptr;
    VkResult result = createHostBuffer(device, physicalDevice, imageBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, stagingBuffer, stagingMemory, stagingMapped) ? VK_SUCCESS : VK_ERROR_INITIALIZATION_FAILED;
    if (result == VK_SUCCESS) {
        std::uint8_t* staging = static_cast<std::uint8_t*>(stagingMapped);
        if (haveFaces) {
            for (const SkyFace& face : kSkyFaces) rotatedCopy(faces[face.layer], staging + static_cast<std::size_t>(face.layer) * static_cast<std::size_t>(layerBytes), face.rotate);
        } else { // dummy 1x1 cube (horizon bytes): the descriptor must stay legal while the PS gradient branch runs (it is never sampled in fallback)
            for (std::uint32_t layer = 0; layer < 6; ++layer) { std::uint8_t* d = staging + static_cast<std::size_t>(layer) * 4; d[0] = 172; d[1] = 215; d[2] = 233; d[3] = 255; }
        }
    }
    if (result == VK_SUCCESS) {
        VkImageCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        info.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
        info.imageType = VK_IMAGE_TYPE_2D; info.format = VK_FORMAT_R8G8B8A8_UNORM;
        info.extent = {width, height, 1};
        info.mipLevels = 1; info.arrayLayers = 6; info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL; info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE; info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        result = vkCreateImage(device, &info, nullptr, &image_);
        if (result == VK_SUCCESS) { VkMemoryRequirements req{}; vkGetImageMemoryRequirements(device, image_, &req); result = allocateMemory(device, physicalDevice, req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, memory_); }
        if (result == VK_SUCCESS) result = vkBindImageMemory(device, image_, memory_, 0);
        if (result == VK_SUCCESS) {
            VkImageViewCreateInfo view{}; view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            view.image = image_; view.viewType = VK_IMAGE_VIEW_TYPE_CUBE; view.format = VK_FORMAT_R8G8B8A8_UNORM;
            view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 6};
            result = vkCreateImageView(device, &view, nullptr, &view_);
        }
    }
    if (result == VK_SUCCESS) { // one-time upload submit (own fence, waited before return; mirrors the stud upload)
        VkCommandBufferAllocateInfo alloc{}; alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        alloc.commandPool = commandPool; alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; alloc.commandBufferCount = 1;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        result = vkAllocateCommandBuffers(device, &alloc, &cmd);
        VkFence fence = VK_NULL_HANDLE;
        if (result == VK_SUCCESS) { VkFenceCreateInfo fenceInfo{}; fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO; result = vkCreateFence(device, &fenceInfo, nullptr, &fence); }
        if (result == VK_SUCCESS) { VkCommandBufferBeginInfo begin{}; begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO; begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT; result = vkBeginCommandBuffer(cmd, &begin); }
        if (result == VK_SUCCESS) {
            imageBarrierCube(cmd, image_, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
            VkBufferImageCopy regions[6]{};
            for (std::uint32_t layer = 0; layer < 6; ++layer) { regions[layer].bufferOffset = static_cast<VkDeviceSize>(layer) * layerBytes; regions[layer].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, layer, 1}; regions[layer].imageExtent = {width, height, 1}; }
            vkCmdCopyBufferToImage(cmd, stagingBuffer, image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 6, regions);
            imageBarrierCube(cmd, image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
            result = vkEndCommandBuffer(cmd);
        }
        if (result == VK_SUCCESS) { VkSubmitInfo submit{}; submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO; submit.commandBufferCount = 1; submit.pCommandBuffers = &cmd; result = vkQueueSubmit(queue, 1, &submit, fence); }
        if (result == VK_SUCCESS) result = vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX);
        if (fence) vkDestroyFence(device, fence, nullptr);
        if (cmd) vkFreeCommandBuffers(device, commandPool, 1, &cmd);
    }
    if (result == VK_SUCCESS) { // LINEAR + CLAMP_TO_EDGE (old Sky.cpp:262 SamplerState Linear/Clamp), no mipmaps in v1
        VkSamplerCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        info.magFilter = VK_FILTER_LINEAR; info.minFilter = VK_FILTER_LINEAR;
        info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.anisotropyEnable = VK_FALSE; info.maxAnisotropy = 1.0f;
        info.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
        info.unnormalizedCoordinates = VK_FALSE;
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST; info.mipLodBias = 0.0f; info.minLod = 0.0f; info.maxLod = 0.0f;
        result = vkCreateSampler(device, &info, nullptr, &sampler_);
    }
    if (result == VK_SUCCESS) { // DXC separate descriptors: binding0 sampled cube image, binding1 sampler (runtime-proven by the sky bat sampling + fallback runs)
        VkDescriptorSetLayoutBinding bindings[2]{};
        bindings[0] = {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        bindings[1] = {1, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        info.bindingCount = 2; info.pBindings = bindings;
        result = vkCreateDescriptorSetLayout(device, &info, nullptr, &descriptorSetLayout_);
    }
    if (result == VK_SUCCESS) {
        VkDescriptorPoolSize sizes[2] = {{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1}, {VK_DESCRIPTOR_TYPE_SAMPLER, 1}};
        VkDescriptorPoolCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        info.maxSets = 1; info.poolSizeCount = 2; info.pPoolSizes = sizes;
        result = vkCreateDescriptorPool(device, &info, nullptr, &descriptorPool_);
    }
    if (result == VK_SUCCESS) {
        VkDescriptorSetAllocateInfo alloc{}; alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        alloc.descriptorPool = descriptorPool_; alloc.descriptorSetCount = 1; alloc.pSetLayouts = &descriptorSetLayout_;
        result = vkAllocateDescriptorSets(device, &alloc, &descriptorSet_);
    }
    if (result == VK_SUCCESS) {
        VkDescriptorImageInfo imageInfo{}; imageInfo.imageView = view_; imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkDescriptorImageInfo samplerInfo{}; samplerInfo.sampler = sampler_;
        VkWriteDescriptorSet writes[2]{};
        writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; writes[0].dstSet = descriptorSet_; writes[0].dstBinding = 0; writes[0].descriptorCount = 1; writes[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE; writes[0].pImageInfo = &imageInfo;
        writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; writes[1].dstSet = descriptorSet_; writes[1].dstBinding = 1; writes[1].descriptorCount = 1; writes[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER; writes[1].pImageInfo = &samplerInfo;
        vkUpdateDescriptorSets(device, 2, writes, 0, nullptr);
    }
    if (stagingBuffer) vkDestroyBuffer(device, stagingBuffer, nullptr);
    if (stagingMapped) vkUnmapMemory(device, stagingMemory);
    if (stagingMemory) vkFreeMemory(device, stagingMemory, nullptr);
    if (result != VK_SUCCESS) { destroy(device); return result; }
    ready_ = haveFaces;
    width_ = width;
    height_ = height;
    if (haveFaces) std::fprintf(stderr, "vera-sky: cubemap %ux%u from %s (faces rt,lf,up,dn,bk,ft; up/dn uploaded rotated, see vera.md)\n", width, height, usedPaths[2].c_str());
    else std::fprintf(stderr, "vera-sky: cubemap dummy 1x1 uploaded; gradient fallback active (texParams.x=0)\n");
    return VK_SUCCESS;
}

void VulkanSky::destroy(VkDevice device) { // reverse order; descriptor set dies with its pool
    ready_ = false;
    width_ = 0;
    height_ = 0;
    if (!device) {
        image_ = VK_NULL_HANDLE; memory_ = VK_NULL_HANDLE; view_ = VK_NULL_HANDLE; sampler_ = VK_NULL_HANDLE;
        descriptorSetLayout_ = VK_NULL_HANDLE; descriptorPool_ = VK_NULL_HANDLE; descriptorSet_ = VK_NULL_HANDLE;
        return;
    }
    if (descriptorPool_) vkDestroyDescriptorPool(device, descriptorPool_, nullptr);
    descriptorPool_ = VK_NULL_HANDLE;
    descriptorSet_ = VK_NULL_HANDLE;
    if (descriptorSetLayout_) vkDestroyDescriptorSetLayout(device, descriptorSetLayout_, nullptr);
    descriptorSetLayout_ = VK_NULL_HANDLE;
    if (sampler_) vkDestroySampler(device, sampler_, nullptr);
    sampler_ = VK_NULL_HANDLE;
    if (view_) vkDestroyImageView(device, view_, nullptr);
    view_ = VK_NULL_HANDLE;
    if (image_) vkDestroyImage(device, image_, nullptr);
    image_ = VK_NULL_HANDLE;
    if (memory_) vkFreeMemory(device, memory_, nullptr);
    memory_ = VK_NULL_HANDLE;
}

} // namespace Renderer
} // namespace RobloxPlatform
