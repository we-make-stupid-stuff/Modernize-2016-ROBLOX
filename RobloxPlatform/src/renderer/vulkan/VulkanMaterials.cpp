// ================================
// 	ROBLOX ENGINE REWRITE
//
//	VulkanMaterials.cpp - PartMaterial table + lazy diffuse layer uploads.
//
//	TODOS: mip0-only upload (no mip chain v1), normal/spec Tier-C (see agents/vera.md CLAIM #117)
// ================================
#include "RobloxPlatform/renderer/vulkan/VulkanMaterials.h"
#include "../../assets/TextureLoader.h" // CLAIM #116 DDS BC1/BC2/BC3 mip0 -> RGBA8 (Gus-landed, Vera-verified)

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace RobloxPlatform {
namespace Renderer {
namespace {

const MaterialDef kMaterialTable[kTexturedMaterialCount] = { // research-materials-map sec5.2: getSpecular (x/255, y) + getTiling per material
    {"wood",         0x0200,  0,  32.0f,  64.0f / 255.0f, 0.2f,   true},
    {"woodplanks",   0x0210,  1,  53.0f,  71.0f / 255.0f, 0.2f,   true},
    {"marble",       0x0310,  2,  54.0f, 179.0f / 255.0f, 0.1f,   true},
    {"slate",        0x0320,  3,  20.0f,  36.0f / 255.0f, 0.1f,   true},
    {"concrete",     0x0330,  4,  22.0f,  38.0f / 255.0f, 0.15f,  true},
    {"granite",      0x0340,  5,  24.0f,  48.0f / 255.0f, 0.1f,   true},
    {"brick",        0x0350,  6,  44.0f,  33.0f / 255.0f, 0.125f, true},
    {"pebble",       0x0360,  7,  22.0f,  18.0f / 255.0f, 0.1f,   true},
    {"cobblestone",  0x0370,  8,  22.0f,  54.0f / 255.0f, 0.2f,   true}, // wang tiling 0.0675 gap (wangIndex not bound v1)
    {"rust",         0x0410,  9, 103.0f,  89.0f / 255.0f, 0.1f,   true},
    {"diamondplate", 0x0420, 10, 160.0f, 230.0f / 255.0f, 0.2f,   true},
    {"aluminum",     0x0430, 11, 240.0f, 238.0f / 255.0f, 0.1f,   true}, // diffuse is a 4x4 placeholder slot (map sec4a)
    {"metal",        0x0440, 12, 120.0f, 204.0f / 255.0f, 0.2f,   true},
    {"grass",        0x0500, 13,  18.0f,  43.0f / 255.0f, 0.15f,  true},
    {"sand",         0x0510, 14,   6.0f,  18.0f / 255.0f, 0.1f,   true},
    {"fabric",       0x0520, 15,  16.0f,   8.0f / 255.0f, 0.15f,  true},
    {"ice",          0x0600, 16, 190.0f, 255.0f / 255.0f, 0.1f,   true}, // diffuse is a 4x4 placeholder slot (map sec4a)
    {"plastic",      0x0100, 17,   9.0f, 102.0f / 255.0f, 1.3f,   true}, // diffuse 128x2048 atlas strip squashed to the square layer (map sec4b)
};
const MaterialDef kWhiteDef = {nullptr, 0, kMaterialWhiteLayer, 50.0f, 0.0f, 1.0f, false};                    // old default-branch scalar (0,50) + tiling 1 (map sec5.2)
const MaterialDef kSmoothPlasticDef = {nullptr, 0x0110, kMaterialWhiteLayer, 81.0f, 191.0f / 255.0f, 1.0f, false}; // color-only, LQ scalar (map sec6)
const MaterialDef kNeonDef = {nullptr, 0x0120, kMaterialWhiteLayer, 50.0f, 0.0f, 1.0f, false};                 // unlit in old (PIN_NEON); v1 stays lit + white (gap documented in vera.md)

bool findMemoryTypeMat(VkPhysicalDevice phys, std::uint32_t typeBits, VkMemoryPropertyFlags required, std::uint32_t& out) { // first type carrying all required flags
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(phys, &props);
    for (std::uint32_t i = 0; i < props.memoryTypeCount; ++i)
        if ((typeBits & (1u << i)) && (props.memoryTypes[i].propertyFlags & required) == required) { out = i; return true; }
    return false;
}
VkResult allocateMemoryMat(VkDevice dev, VkPhysicalDevice phys, const VkMemoryRequirements& req, VkMemoryPropertyFlags required, VkDeviceMemory& out) {
    std::uint32_t typeIndex = 0;
    if (!findMemoryTypeMat(phys, req.memoryTypeBits, required, typeIndex)) return VK_ERROR_INITIALIZATION_FAILED;
    VkMemoryAllocateInfo info{}; info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    info.allocationSize = req.size; info.memoryTypeIndex = typeIndex;
    return vkAllocateMemory(dev, &info, nullptr, &out);
}
bool createStagingMat(VkDevice dev, VkPhysicalDevice phys, VkDeviceSize size, VkBuffer& outBuffer, VkDeviceMemory& outMemory, void*& outMapped) { // one-shot host staging (stud/sky precedent)
    VkBufferCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO; info.size = size;
    info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT; info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkResult result = vkCreateBuffer(dev, &info, nullptr, &outBuffer);
    if (result == VK_SUCCESS) { VkMemoryRequirements req{}; vkGetBufferMemoryRequirements(dev, outBuffer, &req); result = allocateMemoryMat(dev, phys, req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, outMemory); }
    if (result == VK_SUCCESS) result = vkBindBufferMemory(dev, outBuffer, outMemory, 0);
    if (result == VK_SUCCESS) result = vkMapMemory(dev, outMemory, 0, size, 0, &outMapped);
    return result == VK_SUCCESS;
}
void resampleBilinear512(const Assets::LoadedImage& src, std::uint8_t* dst) { // center-aligned bilinear src -> 512x512 RGBA8, alpha forced opaque
    const int sw = static_cast<int>(src.width);
    const int sh = static_cast<int>(src.height);
    for (int y = 0; y < kMaterialLayerSize; ++y) {
        const float fy = std::clamp((static_cast<float>(y) + 0.5f) * static_cast<float>(sh) / static_cast<float>(kMaterialLayerSize) - 0.5f, 0.0f, static_cast<float>(sh - 1));
        const int y0 = static_cast<int>(fy);
        const int y1 = std::min(y0 + 1, sh - 1);
        const float ty = fy - static_cast<float>(y0);
        for (int x = 0; x < kMaterialLayerSize; ++x) {
            const float fx = std::clamp((static_cast<float>(x) + 0.5f) * static_cast<float>(sw) / static_cast<float>(kMaterialLayerSize) - 0.5f, 0.0f, static_cast<float>(sw - 1));
            const int x0 = static_cast<int>(fx);
            const int x1 = std::min(x0 + 1, sw - 1);
            const float tx = fx - static_cast<float>(x0);
            const std::uint8_t* p00 = &src.rgba[(static_cast<std::size_t>(y0) * sw + x0) * 4];
            const std::uint8_t* p01 = &src.rgba[(static_cast<std::size_t>(y0) * sw + x1) * 4];
            const std::uint8_t* p10 = &src.rgba[(static_cast<std::size_t>(y1) * sw + x0) * 4];
            const std::uint8_t* p11 = &src.rgba[(static_cast<std::size_t>(y1) * sw + x1) * 4];
            std::uint8_t* d = dst + (static_cast<std::size_t>(y) * kMaterialLayerSize + x) * 4;
            for (int c = 0; c < 3; ++c) {
                const float top = p00[c] * (1.0f - tx) + p01[c] * tx;
                const float bot = p10[c] * (1.0f - tx) + p11[c] * tx;
                d[c] = static_cast<std::uint8_t>(std::clamp(top * (1.0f - ty) + bot * ty + 0.5f, 0.0f, 255.0f));
            }
            d[3] = 255;
        }
    }
}

} // namespace

const MaterialDef* materialDefForPartMaterial(int partMaterialEnum) {
    for (const MaterialDef& def : kMaterialTable)
        if (def.partMaterial == partMaterialEnum) return &def;
    if (partMaterialEnum == 0x0110) return &kSmoothPlasticDef; // SMOOTH_PLASTIC_MATERIAL
    if (partMaterialEnum == 0x0120) return &kNeonDef;          // NEON_MATERIAL
    return &kWhiteDef; // terrain-only 8 / AIR / WATER / LEGACY / unknown (map sec6 Tier-B fallback row)
}
const MaterialDef* materialDefForLayer(int layer) {
    if (layer >= 0 && layer < kTexturedMaterialCount) return &kMaterialTable[layer];
    return &kWhiteDef;
}
int layerIndexForPartMaterial(int partMaterialEnum) { return materialDefForPartMaterial(partMaterialEnum)->layer; }
float packMaterialSpec(float specPower, float specStrength) { // strength byte + power byte (old getSpecular x/255 quantization is exact for table values)
    const std::uint32_t strengthByte = static_cast<std::uint32_t>(std::clamp(static_cast<int>(specStrength * 255.0f + 0.5f), 0, 255));
    const std::uint32_t powerByte = static_cast<std::uint32_t>(std::clamp(static_cast<int>(specPower + 0.5f), 0, 255));
    const std::uint32_t bits = strengthByte | (powerByte << 8);
    float packed = 0.0f;
    std::memcpy(&packed, &bits, sizeof(packed));
    return packed;
}
void materialParamsForPartMaterial(int partMaterialEnum, float params[4]) {
    const MaterialDef* def = materialDefForPartMaterial(partMaterialEnum);
    params[1] = def->tiling;
    params[2] = static_cast<float>(def->layer);
    params[3] = packMaterialSpec(def->specPower, def->specStrength);
}

VkResult VulkanMaterials::create(VkDevice device, VkPhysicalDevice physicalDevice, VkQueue queue, VkCommandPool commandPool, const std::string& searchHintDir) {
    if (image_ != VK_NULL_HANDLE) return VK_SUCCESS; // scene-lifetime: teardownScenePresent destroys, createScenePresentPipeline recreates
    if (!device || !physicalDevice || queue == VK_NULL_HANDLE || commandPool == VK_NULL_HANDLE) return VK_ERROR_INITIALIZATION_FAILED;
    hintDir_ = searchHintDir;
    if (!hintDir_.empty() && hintDir_.back() != '/' && hintDir_.back() != '\\') hintDir_ += '/';
    phys_ = physicalDevice;
    VkResult result = VK_SUCCESS;
    { // 512x512x19 sampled array image (single shared extent forces the CPU normalize in ensureLayer)
        VkImageCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        info.imageType = VK_IMAGE_TYPE_2D; info.format = VK_FORMAT_R8G8B8A8_UNORM;
        info.extent = {static_cast<std::uint32_t>(kMaterialLayerSize), static_cast<std::uint32_t>(kMaterialLayerSize), 1};
        info.mipLevels = 1; info.arrayLayers = kMaterialLayerCount; info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL; info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE; info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        result = vkCreateImage(device, &info, nullptr, &image_);
        if (result == VK_SUCCESS) { VkMemoryRequirements req{}; vkGetImageMemoryRequirements(device, image_, &req); result = allocateMemoryMat(device, physicalDevice, req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, memory_); }
        if (result == VK_SUCCESS) result = vkBindImageMemory(device, image_, memory_, 0);
        if (result == VK_SUCCESS) { // full-array view (what the PS samples) + cached single-layer views (18 layers max is the task cache contract)
            VkImageViewCreateInfo view{}; view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            view.image = image_; view.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY; view.format = VK_FORMAT_R8G8B8A8_UNORM;
            view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, static_cast<std::uint32_t>(kMaterialLayerCount)};
            result = vkCreateImageView(device, &view, nullptr, &arrayView_);
            for (int layer = 0; result == VK_SUCCESS && layer < kMaterialLayerCount; ++layer) {
                VkImageViewCreateInfo layerView{}; layerView.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
                layerView.image = image_; layerView.viewType = VK_IMAGE_VIEW_TYPE_2D; layerView.format = VK_FORMAT_R8G8B8A8_UNORM;
                layerView.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, static_cast<std::uint32_t>(layer), 1};
                result = vkCreateImageView(device, &layerView, nullptr, &layerViews_[layer]);
            }
        }
    }
    if (result == VK_SUCCESS) { // repeat-linear sampler, level0 only (LINEAR min keeps the mip-less image complete, stud precedent)
        VkSamplerCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        info.magFilter = VK_FILTER_LINEAR; info.minFilter = VK_FILTER_LINEAR;
        info.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT; info.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT; info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        info.anisotropyEnable = VK_FALSE; info.maxAnisotropy = 1.0f;
        info.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
        info.unnormalizedCoordinates = VK_FALSE;
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST; info.mipLodBias = 0.0f; info.minLod = 0.0f; info.maxLod = 0.0f;
        result = vkCreateSampler(device, &info, nullptr, &sampler_);
    }
    if (result == VK_SUCCESS) { // set2 layout: binding0 array image + binding1 sampler (shadow precedent for explicit set numbers)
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
        VkDescriptorImageInfo imageInfo{}; imageInfo.imageView = arrayView_; imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkDescriptorImageInfo samplerInfo{}; samplerInfo.sampler = sampler_;
        VkWriteDescriptorSet writes[2]{};
        writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; writes[0].dstSet = descriptorSet_; writes[0].dstBinding = 0; writes[0].descriptorCount = 1; writes[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE; writes[0].pImageInfo = &imageInfo;
        writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; writes[1].dstSet = descriptorSet_; writes[1].dstBinding = 1; writes[1].descriptorCount = 1; writes[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER; writes[1].pImageInfo = &samplerInfo;
        vkUpdateDescriptorSets(device, 2, writes, 0, nullptr);
    }
    if (result == VK_SUCCESS) { // white-fill every layer once so unfilled/failed layers sample neutral (albedo = Color * 1)
        const VkDeviceSize imageBytes = static_cast<VkDeviceSize>(kMaterialLayerSize) * kMaterialLayerSize * 4u * static_cast<std::uint32_t>(kMaterialLayerCount);
        std::vector<std::uint8_t> white(static_cast<std::size_t>(imageBytes), 255);
        result = uploadLayer(device, queue, commandPool, 0, kMaterialLayerCount, white.data());
    }
    if (result != VK_SUCCESS) { destroy(device); return result; }
    for (int i = 0; i < kMaterialLayerCount; ++i) { filled_[i] = false; attempted_[i] = false; }
    filled_[kMaterialWhiteLayer] = true;
    attempted_[kMaterialWhiteLayer] = true;
    std::fprintf(stderr, "vera-mat: material array %dx%dx%d ready (white-filled, layers load lazily)\n", kMaterialLayerSize, kMaterialLayerSize, kMaterialLayerCount);
    return VK_SUCCESS;
}

VkResult VulkanMaterials::uploadLayer(VkDevice device, VkQueue queue, VkCommandPool commandPool, int baseLayer, int layerCount, const std::uint8_t* pixels) { // one-time staging submit, waited before return (stud precedent)
    if (!device || !phys_ || queue == VK_NULL_HANDLE || commandPool == VK_NULL_HANDLE || !image_ || !pixels || layerCount <= 0) return VK_ERROR_INITIALIZATION_FAILED;
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(kMaterialLayerSize) * kMaterialLayerSize * 4u * static_cast<std::uint32_t>(layerCount);
    VkBuffer stagingBuffer = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    void* stagingMapped = nullptr;
    VkResult result = createStagingMat(device, phys_, bytes, stagingBuffer, stagingMemory, stagingMapped) ? VK_SUCCESS : VK_ERROR_INITIALIZATION_FAILED;
    if (result == VK_SUCCESS) std::memcpy(stagingMapped, pixels, static_cast<std::size_t>(bytes));
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    if (result == VK_SUCCESS) { // barrier only the touched layer range (whole image on the initial white fill, baseLayer 0)
        VkCommandBufferAllocateInfo alloc{}; alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        alloc.commandPool = commandPool; alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; alloc.commandBufferCount = 1;
        result = vkAllocateCommandBuffers(device, &alloc, &cmd);
        VkFenceCreateInfo fenceInfo{}; fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        if (result == VK_SUCCESS) result = vkCreateFence(device, &fenceInfo, nullptr, &fence);
        VkCommandBufferBeginInfo begin{}; begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO; begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if (result == VK_SUCCESS) result = vkBeginCommandBuffer(cmd, &begin);
        auto barrier = [&](VkImageLayout oldL, VkImageLayout newL, VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage, VkAccessFlags srcAccess, VkAccessFlags dstAccess) {
            VkImageMemoryBarrier b{}; b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            b.oldLayout = oldL; b.newLayout = newL;
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = image_;
            b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, static_cast<std::uint32_t>(baseLayer), static_cast<std::uint32_t>(layerCount)};
            b.srcAccessMask = srcAccess; b.dstAccessMask = dstAccess;
            vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
        };
        if (result == VK_SUCCESS) {
            const bool initialFill = baseLayer == 0 && layerCount == kMaterialLayerCount; // image still UNDEFINED on the white fill; lazy fills transition from SHADER_READ_ONLY
            barrier(initialFill ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, initialFill ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, initialFill ? 0 : VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
            VkBufferImageCopy region{}; region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, static_cast<std::uint32_t>(baseLayer), static_cast<std::uint32_t>(layerCount)}; region.imageExtent = {static_cast<std::uint32_t>(kMaterialLayerSize), static_cast<std::uint32_t>(kMaterialLayerSize), 1};
            vkCmdCopyBufferToImage(cmd, stagingBuffer, image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
            barrier(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
            result = vkEndCommandBuffer(cmd);
        }
        if (result == VK_SUCCESS) { VkSubmitInfo submit{}; submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO; submit.commandBufferCount = 1; submit.pCommandBuffers = &cmd; result = vkQueueSubmit(queue, 1, &submit, fence); }
        if (result == VK_SUCCESS) result = vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX);
        if (fence) vkDestroyFence(device, fence, nullptr);
        if (cmd) vkFreeCommandBuffers(device, commandPool, 1, &cmd);
    }
    if (stagingBuffer) vkDestroyBuffer(device, stagingBuffer, nullptr);
    if (stagingMapped) vkUnmapMemory(device, stagingMemory);
    if (stagingMemory) vkFreeMemory(device, stagingMemory, nullptr);
    return result;
}

VkResult VulkanMaterials::ensureLayer(VkDevice device, VkQueue queue, VkCommandPool commandPool, int layer) { // lazy once-only fill; called by the renderer before recording a frame that samples the layer (never mid-frame)
    const MaterialDef* def = materialDefForLayer(layer);
    if (!ready() || !device || !def->textured) return VK_SUCCESS; // white/untextured layers are pre-filled and never load
    if (filled_[layer] || attempted_[layer]) return VK_SUCCESS;
    attempted_[layer] = true;
    const std::string rel = std::string("materials/") + def->name + "/diffuse.dds";
    std::string candidates[8];
    std::size_t count = 0;
    if (!hintDir_.empty()) candidates[count++] = hintDir_ + rel; // spv-sibling staging root (bat-copied layouts)
    if (!hintDir_.empty()) candidates[count++] = hintDir_ + std::string(def->name) + "/diffuse.dds";
    candidates[count++] = std::string("content/shared/") + rel;
    candidates[count++] = std::string("../content/shared/") + rel;
    candidates[count++] = std::string("../../content/shared/") + rel;
    candidates[count++] = std::string("../../../content/shared/") + rel;
    candidates[count++] = std::string("../../../../content/shared/") + rel;
    candidates[count++] = std::string("../../../../../content/shared/") + rel;
    Assets::LoadedImage loaded{};
    std::string usedPath;
    bool haveTexture = false;
    for (std::size_t i = 0; i < count; ++i)
        if (Assets::loadImageDDSRGBA8(candidates[i].c_str(), loaded)) { haveTexture = true; usedPath = candidates[i]; break; }
    if (!haveTexture) {
        std::fprintf(stderr, "vera-mat: %s diffuse.dds not found (layer %d stays white)\n", def->name, layer);
        return VK_SUCCESS;
    }
    std::vector<std::uint8_t> layerPixels(static_cast<std::size_t>(kMaterialLayerSize) * kMaterialLayerSize * 4u);
    resampleBilinear512(loaded, layerPixels.data());
    const VkResult result = uploadLayer(device, queue, commandPool, layer, 1, layerPixels.data());
    if (result != VK_SUCCESS) {
        std::fprintf(stderr, "vera-mat: %s layer upload failed (%d); layer stays white\n", def->name, static_cast<int>(result));
        return result;
    }
    filled_[layer] = true;
    std::fprintf(stderr, "vera-mat: %s diffuse %ux%u -> layer %d from %s\n", def->name, loaded.width, loaded.height, layer, usedPath.c_str());
    return VK_SUCCESS;
}

void VulkanMaterials::destroy(VkDevice device) {
    if (!device) {
        phys_ = VK_NULL_HANDLE;
        image_ = VK_NULL_HANDLE; memory_ = VK_NULL_HANDLE; arrayView_ = VK_NULL_HANDLE; sampler_ = VK_NULL_HANDLE;
        descriptorSetLayout_ = VK_NULL_HANDLE; descriptorPool_ = VK_NULL_HANDLE; descriptorSet_ = VK_NULL_HANDLE;
        for (int i = 0; i < kMaterialLayerCount; ++i) { layerViews_[i] = VK_NULL_HANDLE; filled_[i] = false; attempted_[i] = false; }
        return;
    }
    if (descriptorSet_) descriptorSet_ = VK_NULL_HANDLE; // set dies with its pool
    if (descriptorPool_) vkDestroyDescriptorPool(device, descriptorPool_, nullptr);
    descriptorPool_ = VK_NULL_HANDLE;
    if (descriptorSetLayout_) vkDestroyDescriptorSetLayout(device, descriptorSetLayout_, nullptr);
    descriptorSetLayout_ = VK_NULL_HANDLE;
    if (sampler_) vkDestroySampler(device, sampler_, nullptr);
    sampler_ = VK_NULL_HANDLE;
    if (arrayView_) vkDestroyImageView(device, arrayView_, nullptr);
    arrayView_ = VK_NULL_HANDLE;
    for (int i = 0; i < kMaterialLayerCount; ++i) {
        if (layerViews_[i]) vkDestroyImageView(device, layerViews_[i], nullptr);
        layerViews_[i] = VK_NULL_HANDLE; filled_[i] = false; attempted_[i] = false;
    }
    if (image_) vkDestroyImage(device, image_, nullptr);
    image_ = VK_NULL_HANDLE;
    if (memory_) vkFreeMemory(device, memory_, nullptr);
    memory_ = VK_NULL_HANDLE;
    phys_ = VK_NULL_HANDLE;
}

} // namespace Renderer
} // namespace RobloxPlatform
