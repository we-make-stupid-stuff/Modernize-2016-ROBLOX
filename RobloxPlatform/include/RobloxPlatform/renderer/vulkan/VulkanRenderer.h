// ================================
// 	ROBLOX ENGINE REWRITE
//
//	VulkanRenderer.h - Vulkan renderer API: offscreen proof + present chain.
//
//	TODOS: distinct-family present (see agents/vera.md)
// ================================
#pragma once

#include "RobloxPlatform/platform/Input.h" // NativeWindowHandle = void*
#include "RobloxPlatform/renderer/vulkan/VulkanLighting.h" // CLAIM #106 R2 two-lamp LightingProps/computeSun
#include "RobloxPlatform/renderer/vulkan/VulkanMaterials.h" // CLAIM #117 R5 material diffuse array + PartMaterial table
#include "RobloxPlatform/renderer/vulkan/VulkanShadow.h" // CLAIM #113 directional shadow map (depth pass + set1 UBO/descriptor)
#include "RobloxPlatform/renderer/vulkan/VulkanShapes.h" // CLAIM #119 Part.Shape geometry buffers + params[3] shape bits
#include "RobloxPlatform/renderer/vulkan/VulkanSky.h" // CLAIM #102 sky cubemap (faces+descriptor)
#include "RobloxPlatform/runtime/DataModel.h" // Runtime::Workspace (scene parts)

#include <vulkan/vulkan.h>

#include <cstdint>
#include <string>
#include <vector>

namespace RobloxPlatform {
namespace Renderer {

// Linear float RGBA clear colour for renderClearFrame().
struct ClearColor {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

// One shader object rendered N times from a host-visible instance buffer (wave-9 follow-up): model is column-major float4x4 (same layout makeSceneModel emits), studs are skipped unless params[0] == 1 (Workspace-built instances set it). CLAIM #117 material params: params[1]=diffuse tiling (0 = 1.0), params[2]=compact material layer via layerIndexForPartMaterial (PartMaterial hex enum -> 0..18, 18=white), params[3]=packMaterialSpec bits (0 = global texParams spec); ALL-zero params = pre-R5 caller sentinel (white layer + global spec, byte-identical legacy centers). CLAIM #119 shape: params[3] bits 16..18 (spare above the 16-bit spec pack) = PartShape 0..4 via setShapeInParams/shapeIndexFromParams (VulkanShapes.h); the scene core stable-groups instances by shape and draws each group from that shape's geometry buffer, same shaders/layout.
struct SceneInstance {
    float model[16];
    float color[4];
    float params[4];
};
static_assert(sizeof(SceneInstance) == 96, "scene instance is model+color+params floats (96B)");

class VulkanRenderer {
public:
    // Offscreen proof target: 64x64 RGBA8, cleared to opaque white.
    static constexpr std::uint32_t kOffscreenSize = 64;

    VulkanRenderer();
    ~VulkanRenderer(); // shutdown()

    VulkanRenderer(const VulkanRenderer&) = delete;
    VulkanRenderer& operator=(const VulkanRenderer&) = delete;

    // Vulkan 1.0 instance, no extensions (wave-1 offscreen path).
    VkResult createInstance();

    // Best-scored device, first GRAPHICS family, no present query; idempotent.
    VkResult createDevice();

    // 64x64 RGBA8 offscreen target + staging readback buffer.
    VkResult createOffscreenTarget();

    // One white-clear frame read back; prints VERA_SKELETON clearAvg/center/result.
    VkResult runOffscreenClearProof();

    // Win32 surface from NativeWindowHandle; ensures present device.
    VkResult createSurface(Platform::NativeWindowHandle nativeWindow);

    // Recreate path: best unified GRAPHICS+present device with VK_KHR_swapchain.
    VkResult createPresentDevice(Platform::NativeWindowHandle nativeWindow);

    // FIFO swapchain, extent from window client rect clamped to caps.
    VkResult createSwapchain();
    VkResult createSwapchain(Platform::NativeWindowHandle nativeWindow);

    // Explicit resize: teardown swapchain+dependents (stored .spv paths kept), recreate at width x height (0 in either = window client rect); pipelines rebuild lazily on next render*Frame.
    VkResult recreateSwapchain(std::uint32_t width, std::uint32_t height);

    // One presented clear frame; needs createSurface() first, optional pre-present readback avg.
    VkResult renderClearFrame(const ClearColor& clearColor,
                              std::uint32_t* outReadbackAvg = nullptr);

    // Cube-present pipeline from SPIR-V files; ensures swapchain; paths kept for lazy rebuild after swapchain recreate.
    VkResult createCubePresentPipeline(const char* vertexSpvPath, const char* fragmentSpvPath);

    // One presented cube frame; centre-pixel readback only when outCenterRGBA != nullptr.
    VkResult renderCubeFrame(const float clearColor[4], float angleY, std::uint8_t* outCenterRGBA = nullptr);

    // Scene part cap per frame (clamped + logged in renderSceneFrame).
    static constexpr std::uint32_t kMaxSceneParts = 512;

    // Scene pipeline from SPIR-V files; ensures swapchain; paths kept for lazy rebuild after swapchain recreate.
    VkResult createScenePresentPipeline(const char* vertexSpvPath, const char* fragmentSpvPath);

    // One presented scene frame: Workspace Parts as instances (wave-9 sky pass first: CLAIM #102 cubemap sampling with gradient fallback + sun glow, studs on +Y top faces); centre readback only when requested, optional debug full-frame readback into an extent-sized RGBA8 buffer when outFullRGBA != nullptr.
    VkResult renderSceneFrame(const Runtime::Workspace* workspace, const float clearColor[4], std::uint8_t* outCenterRGBA = nullptr, std::uint8_t* outFullRGBA = nullptr);

    // Instance count is clamped (logged) to kMaxSceneParts; needs createScenePresentPipeline() first (instanced pipeline is derived from its paths; VK_ERROR_INITIALIZATION_FAILED when unavailable to direct callers).
    VkResult renderInstancesFrame(const SceneInstance* instances, std::uint32_t count, const float clearColor[4], std::uint8_t* outCenterRGBA = nullptr, std::uint8_t* outFullRGBA = nullptr);

    // Stored scene camera (eye/target/fovYDeg); used by renderSceneFrame, defaults eye(24,18,24) target origin fov 60.
    void setSceneCamera(const float eye[3], const float target[3], float fovYDeg);
    void getSceneCamera(float eye[3], float target[3], float* outFovYDeg) const;

    // Stored R2 lighting props (default = old Lighting defaults, ClockTime 14); scene+sky lamps compute from these unless a fixture Lighting overrides per frame.
    void setLightingProps(const LightingProps& props);
    LightingProps getLightingProps() const;

    // Convenience clock-time accessors (hours, wraps in computeSun); mirror names for the GL backend.
    void setLightingClockTime(float clockTimeHours);
    float getLightingClockTime() const;

    // CLAIM #111 fog setter (mirrors setLightingClockTime stored pattern; old combined SceneManager::setFog(color,begin,end) SceneManager.cpp:1194): stores raw begin/end/color into lightingProps_; per-frame Core::packFog packs (0,begin,end,1/(end-begin)). Defaults = old Lighting FogStart 0/FogEnd 100000/FogColor .75 grey (fog off). Parts only; sky never fogged.
    void setFog(float fogBegin, float fogEnd, const float fogColor[3]);

    // CLAIM #113 GlobalShadows gate (old default FALSE, Lighting.cpp:67): stored like setFog; per-frame fixture Lighting overlay in resolveLightingProps wins for Workspace frames. When false the depth pass is skipped entirely and the PS shadow factor is 1.
    void setGlobalShadows(bool enabled);
    bool getGlobalShadows() const;

    // Sun/lamp solution for the stored props (no fixture override); renderSceneFrame lamp values come from resolveLightingProps(workspace).
    SunSolution getSunSolution() const;

    // Idempotent teardown: swapchain, device, surface, instance.
    void shutdown();

    bool isInitialized() const { return device_ != VK_NULL_HANDLE; }
    VkPhysicalDevice physicalDevice() const { return physicalDevice_; }
    VkDevice device() const { return device_; }
    std::uint32_t graphicsQueueFamily() const { return graphicsQueueFamily_; }

    // Wave-2 accessors (state only, no new lifetime ownership).
    bool hasSurface() const { return surface_ != VK_NULL_HANDLE; }
    bool hasSwapchain() const { return swapchain_ != VK_NULL_HANDLE; }
    bool isPresentCapable() const { return devicePresentCapable_; }
    std::uint32_t presentQueueFamily() const { return presentQueueFamily_; }
    VkSurfaceKHR surface() const { return surface_; }
    VkSwapchainKHR swapchain() const { return swapchain_; }
    VkFormat swapchainFormat() const { return swapchainFormat_; }
    VkExtent2D swapchainExtent() const { return swapchainExtent_; }
    bool shapesReady() const { return shapes_.ready(); } // CLAIM #119: per-shape geometry buffers uploaded (instanced shape draws need this; legacy push path is Block-only regardless)
    std::uint32_t shapeIndexCount(int shape) const { return shapes_.indexCount(shape); } // CLAIM #119 diagnostic (0 = unknown shape / not ready)
    bool skyCubemapReady() const { return skyCube_.ready(); } // false = gradient fallback (faces missing)
    bool materialArrayReady() const { return materials_.ready(); } // CLAIM #117: diffuse array allocated (layers still fill lazily)
    int materialLayersFilled() const { return materials_.filledLayerCount(); } // CLAIM #117: includes the pre-filled white layer

private:
    // Wave-2 helpers (see VulkanSwapchain.cpp).
    VkResult createInstanceWithSurfaceExtensions();
    VkResult ensurePresentDevice();
    void teardownSwapchain();     // swapchain+views/fbs/sync/readback only
    void teardownCubePresent();   // cube pipeline/depth/fbs/host buffers only (called from teardownSwapchain)
    void teardownScenePresent();  // scene+sky+inst pipelines/depth/fbs/host buffers only (called from teardownSwapchain)
    VkResult renderSceneCoreImpl(const float clearColor[4], std::uint8_t* outCenterRGBA, std::uint8_t* outFullRGBA, const SceneInstance* instances, std::uint32_t instanceCount, const Runtime::Workspace* workspace, const LightingProps& lightingProps); // shared present core: instances != nullptr uses the instanced draw, else legacy per-part push draw; lightingProps already fixture-resolved by the caller
    LightingProps resolveLightingProps(const Runtime::Workspace* workspace) const; // stored props overlaid with a sibling Lighting instance (workspace parent) ClockTime/Brightness/GeographicLatitude/ColorShift_* when present
    VkResult createSkyPipeline(const char* vertexSpvPath, const char* fragmentSpvPath); // fullscreen-triangle cubemap sky (CLAIM #102; ensures skyCube_) for sceneRenderPass_; failure cleans up only sky objects
    VkResult createInstPipeline(const char* vertexSpvPath, const char* fragmentSpvPath); // instanced scene pipeline + per-slot instance buffers; failure cleans up only inst objects
    VkResult createStudTexture();       // loads Studs.png next to the scene .spv (else 1x1 grey + procedural flag); descriptor always valid on success
    void destroyStudTexture();          // stud image/view/sampler/set/pool/layout only (caller owns WaitIdle)
    void destroySkyObjects();     // sky pipeline/layout only (caller owns WaitIdle)
    void destroyInstObjects();    // inst pipeline/layout + per-slot instance buffers only (caller owns WaitIdle)
    void teardownDeviceObjects(); // offscreen+pool/device objects only
    static void destroySurface(VkInstance instance, VkSurfaceKHR surface);
    VkInstance instance_ = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    std::uint32_t graphicsQueueFamily_ = 0;

    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    VkCommandBuffer commandBuffer_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;
    VkSemaphore semaphore_ = VK_NULL_HANDLE;
    bool semaphoreSignalled_ = false; // binary semaphore: signal once, ever

    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory imageMemory_ = VK_NULL_HANDLE;
    VkImageView imageView_ = VK_NULL_HANDLE;
    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    VkFramebuffer framebuffer_ = VK_NULL_HANDLE;
    VkBuffer stagingBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory_ = VK_NULL_HANDLE;

    // --- Wave-2 present-chain state ---
    bool instanceHasSurfaceExtension_ = false;
    bool devicePresentCapable_ = false; // device_ has VK_KHR_swapchain
    Platform::NativeWindowHandle nativeWindow_ = nullptr; // first surface wins
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    std::uint32_t presentQueueFamily_ = 0;

    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat swapchainFormat_ = VK_FORMAT_UNDEFINED;
    VkExtent2D swapchainExtent_ = {0, 0};
    VkExtent2D swapchainRequestedExtent_ = {0, 0}; // recreateSwapchain-set explicit size, consumed+cleared by next createSwapchain extent pick; teardown never touches it
    std::vector<VkImage> swapchainImages_;
    std::vector<VkImageView> swapchainImageViews_;
    std::vector<VkFramebuffer> swapchainFramebuffers_;
    VkRenderPass swapchainRenderPass_ = VK_NULL_HANDLE;
    static constexpr std::uint32_t kFramesInFlight = 2; // per-slot fence/semaphores/cmd below, wait fence before slot reuse
    std::vector<VkCommandBuffer> swapchainCommandBuffers_; // one per frame slot, never reset while its slot submit is in flight
    std::vector<VkSemaphore> imageAvailableSemaphores_;
    std::vector<VkSemaphore> renderFinishedSemaphores_;
    std::vector<VkFence> inFlightFences_; // created SIGNALED
    VkBuffer readbackBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory readbackMemory_ = VK_NULL_HANDLE;
    bool swapchainReadbackSupported_ = false;
    std::uint32_t currentImageIndex_ = 0;
    std::uint32_t currentFrameSlot_ = 0; // sync-object slot, rotates per frame

    // --- Wave-4 presented-cube state (built for swapchain renderpass/format/extent) ---
    std::string cubeVertexSpvPath_;
    std::string cubeFragmentSpvPath_;
    bool cubePipelineCreated_ = false;
    VkFormat cubeDepthFormat_ = VK_FORMAT_UNDEFINED;
    VkImage cubeDepthImage_ = VK_NULL_HANDLE;
    VkDeviceMemory cubeDepthMemory_ = VK_NULL_HANDLE;
    VkImageView cubeDepthView_ = VK_NULL_HANDLE;
    VkRenderPass cubeRenderPass_ = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> cubeFramebuffers_;
    VkBuffer cubeVertexBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory cubeVertexMemory_ = VK_NULL_HANDLE;
    void* cubeVertexMapped_ = nullptr;
    VkBuffer cubeIndexBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory cubeIndexMemory_ = VK_NULL_HANDLE;
    void* cubeIndexMapped_ = nullptr;
    std::vector<VkBuffer> cubeUniformBuffers_; // per frame slot (wave-6): in-flight frame never sees another slot's UBO write
    std::vector<VkDeviceMemory> cubeUniformMemories_;
    std::vector<void*> cubeUniformMapped_;
    VkDescriptorSetLayout cubeDescriptorSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool cubeDescriptorPool_ = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> cubeDescriptorSets_; // per frame slot, write[k] points at cubeUniformBuffers_[k]
    VkPipelineLayout cubePipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline cubePipeline_ = VK_NULL_HANDLE;

    // --- Wave-5 presented-scene state (push constants, no descriptor/UBO) ---
    std::string sceneVertexSpvPath_;
    std::string sceneFragmentSpvPath_;
    bool scenePipelineCreated_ = false;
    VkFormat sceneDepthFormat_ = VK_FORMAT_UNDEFINED;
    VkImage sceneDepthImage_ = VK_NULL_HANDLE;
    VkDeviceMemory sceneDepthMemory_ = VK_NULL_HANDLE;
    VkImageView sceneDepthView_ = VK_NULL_HANDLE;
    VkRenderPass sceneRenderPass_ = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> sceneFramebuffers_;
    VkBuffer sceneVertexBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory sceneVertexMemory_ = VK_NULL_HANDLE;
    void* sceneVertexMapped_ = nullptr;
    VkBuffer sceneIndexBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory sceneIndexMemory_ = VK_NULL_HANDLE;
    void* sceneIndexMapped_ = nullptr;
    VkPipelineLayout scenePipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline scenePipeline_ = VK_NULL_HANDLE;
    std::string skyVertexSpvPath_;     // derived from scene paths at createScenePresentPipeline; empty = no sky pass
    std::string skyFragmentSpvPath_;
    bool skyPipelineCreated_ = false;
    VkPipelineLayout skyPipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline skyPipeline_ = VK_NULL_HANDLE;
    VulkanSky skyCube_; // CLAIM #102: plainsky512 cube image+sampler+descriptor (device-lifetime; destroyed in teardownDeviceObjects, survives swapchain recreates)
    std::string sceneInstVertexSpvPath_;   // derived from scene paths; empty/missing .spv = instanced path unavailable (legacy push fallback for Workspace only)
    std::string sceneInstFragmentSpvPath_;
    bool instPipelineCreated_ = false;
    VkPipelineLayout instPipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline instPipeline_ = VK_NULL_HANDLE;
    std::vector<VkBuffer> instBuffers_;        // per frame slot: host-visible instance vertex buffers, written after that slot's fence wait
    std::vector<VkDeviceMemory> instMemories_;
    std::vector<void*> instMapped_;
    VkImage studTextureImage_ = VK_NULL_HANDLE; // CLAIM #96: OLD Studs.png (+Y tops) or 1x1 grey fallback; texParams.x push flag selects texture vs procedural
    VkDeviceMemory studTextureMemory_ = VK_NULL_HANDLE;
    VkImageView studTextureView_ = VK_NULL_HANDLE;
    VkSampler studTextureSampler_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout studDescriptorSetLayout_ = VK_NULL_HANDLE; // binding0 sampled image + binding1 sampler (DXC separate descriptors)
    VkDescriptorPool studDescriptorPool_ = VK_NULL_HANDLE;
    VkDescriptorSet studDescriptorSet_ = VK_NULL_HANDLE;
    bool studTextureReady_ = false; // true only when the real Studs.png uploaded; false = procedural flag path
    VulkanShadow shadow_; // CLAIM #113: 1024 D32 depth image + depth pipelines + set1 (dynamic UBO); created in createScenePresentPipeline after the stud texture, destroyed in teardownScenePresent after both part pipeline layouts die
    VulkanMaterials materials_; // CLAIM #117: 512x512x19 diffuse array + set2 descriptor; created in createScenePresentPipeline after the stud texture, destroyed in teardownScenePresent after both part pipeline layouts die (stud-texture lifetime)
    VulkanShapes shapes_; // CLAIM #119: per-shape pos+normal geometry buffers (Block/Ball/Cylinder/Wedge/CornerWedge); created with the scene buffers in createScenePresentPipeline, destroyed in teardownScenePresent
    float sceneCameraEye_[3] = {24.0f, 18.0f, 24.0f}; // setSceneCamera/getSceneCamera storage (wave-6)
    float sceneCameraTarget_[3] = {0.0f, 0.0f, 0.0f};
    float sceneCameraFovYDeg_ = 60.0f;
    LightingProps lightingProps_; // CLAIM #106: stored R2 props (default old Lighting defaults); fixture Lighting overrides resolved per renderSceneFrame call
};

} // namespace Renderer
} // namespace RobloxPlatform
