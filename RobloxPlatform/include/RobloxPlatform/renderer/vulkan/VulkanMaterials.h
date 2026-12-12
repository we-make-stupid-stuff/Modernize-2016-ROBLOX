// ================================
// 	ROBLOX ENGINE REWRITE
//
//	VulkanMaterials.h - PartMaterial diffuse texture array (Tier-B scalar spec).
//
//	TODOS: normal/specular maps Tier-C (see agents/vera.md CLAIM #117)
// ================================
#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>
#include <string>

namespace RobloxPlatform {
namespace Renderer {

// One PartMaterial row (CLAIM #117): layer is the compact Texture2DArray index the PS samples via instance params[2].
struct MaterialDef {
    const char* name;          // lowercase content dir (null for the white fallback pseudo-def)
    int partMaterial;          // old PartMaterial.h hex enum value
    int layer;                 // 0..17 textured, 18 = white fallback (color-only materials)
    float specPower;           // Tier-B scalar gloss (old getSpecular.y, research-materials-map sec5.2)
    float specStrength;        // Tier-B scalar strength (old getSpecular.x/255)
    float tiling;              // old getTiling (uv scale per world unit)
    bool textured;             // true only when a diffuse.dds layer exists (17 complex + plastic)
};

constexpr int kMaterialLayerSize = 512;   // every diffuse normalized to 512x512 at load (Vulkan array layers share extent)
constexpr int kMaterialWhiteLayer = 18;   // plain white layer: SmoothPlastic/Neon/air/water/terrain-enum/unknown
constexpr int kMaterialLayerCount = 19;   // 17 complex + plastic + white
constexpr int kTexturedMaterialCount = 18;

const MaterialDef* materialDefForPartMaterial(int partMaterialEnum); // table hit -> textured def; color-only/terrain/air/water/legacy/unknown -> white pseudo-def (never null)
const MaterialDef* materialDefForLayer(int layer);                   // 0..18 -> def; out of range -> white pseudo-def
int layerIndexForPartMaterial(int partMaterialEnum);                 // compact layer for params[2] (raw hex enum cannot index the array)
float packMaterialSpec(float specPower, float specStrength);         // bits: strengthByte | powerByte<<8 (old getSpecular quantization), read back via asuint in the PS
void materialParamsForPartMaterial(int partMaterialEnum, float params[4]); // sets params[1]=tiling [2]=layer [3]=packed spec; params[0] (studs) untouched

// Material diffuse array (CLAIM #117): one 512x512x19 R8G8B8A8 image, lazily filled per used layer from content/shared/materials/<name>/diffuse.dds (DDS BC1/BC3 CPU-decoded mip0 via Assets::loadImageDDSRGBA8, bilinear-normalized to the layer size); destroyed with the scene pipeline set (stud-texture precedent).
class VulkanMaterials {
public:
    VkResult create(VkDevice device, VkPhysicalDevice physicalDevice, VkQueue queue, VkCommandPool commandPool, const std::string& searchHintDir); // idempotent; allocates the white-filled array + sampler + set2 descriptor; GPU failure = error code, missing DDS files stay white layers + loud log
    VkResult ensureLayer(VkDevice device, VkQueue queue, VkCommandPool commandPool, int layer); // loads+uploads one textured layer once (attempted layers never retry); untextured/white/ready layers are no-ops
    void destroy(VkDevice device); // null-safe (device==VK_NULL_HANDLE resets handles only); caller owns DeviceWaitIdle

    bool ready() const { return image_ != VK_NULL_HANDLE; }
    bool layerFilled(int layer) const { return layer >= 0 && layer < kMaterialLayerCount && filled_[layer]; }
    int filledLayerCount() const { int n = 0; for (int i = 0; i < kMaterialLayerCount; ++i) if (filled_[i]) ++n; return n; }
    VkDescriptorSetLayout descriptorSetLayout() const { return descriptorSetLayout_; }
    VkDescriptorSet descriptorSet() const { return descriptorSet_; }

private:
    VkResult uploadLayer(VkDevice device, VkQueue queue, VkCommandPool commandPool, int baseLayer, int layerCount, const std::uint8_t* pixels); // one-time staging submit for a contiguous layer range
    VkPhysicalDevice phys_ = VK_NULL_HANDLE; // stored at create() for later lazy layer uploads
    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkImageView arrayView_ = VK_NULL_HANDLE;
    VkImageView layerViews_[kMaterialLayerCount] = {};
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptorSetLayout_ = VK_NULL_HANDLE; // set2: binding0 sampled array image + binding1 sampler (DXC separate descriptors)
    VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;
    VkDescriptorSet descriptorSet_ = VK_NULL_HANDLE;
    bool filled_[kMaterialLayerCount] = {};
    bool attempted_[kMaterialLayerCount] = {};
    std::string hintDir_; // scene .spv sibling dir (first diffuse search root, then content/shared/materials upward candidates)
};

} // namespace Renderer
} // namespace RobloxPlatform
