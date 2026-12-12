// ================================
// 	ROBLOX ENGINE REWRITE
//
//	VulkanSwapchain.cpp - Win32 surface/swapchain present chain.
//
//	TODOS: validation-layer pass (see agents/vera.md)
// ================================
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#define VK_USE_PLATFORM_WIN32_KHR 1 // before <vulkan/vulkan.h> via header
#endif
#include "RobloxPlatform/renderer/vulkan/VulkanRenderer.h"
#include "../../assets/TextureLoader.h" // CLAIM #96: GDI+ Studs.png decode (Assets::loadImageRGBA8)
#if defined(_WIN32)
#include <windows.h>
#endif
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>
namespace RobloxPlatform {
namespace Renderer {
namespace {
bool findMemoryType(VkPhysicalDevice phys, std::uint32_t typeBits,
                    VkMemoryPropertyFlags required, std::uint32_t& out) {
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
void imageBarrier(VkCommandBuffer cmd, VkImage image, VkImageLayout oldL, VkImageLayout newL,
                  VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage,
                  VkAccessFlags srcAccess, VkAccessFlags dstAccess) {
    VkImageMemoryBarrier b{}; b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    b.oldLayout = oldL; b.newLayout = newL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image; b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    b.srcAccessMask = srcAccess; b.dstAccessMask = dstAccess;
    vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
}
VkResult makeSwapchainRenderPass(VkDevice dev, VkFormat format, VkRenderPass& out) {
    VkAttachmentDescription att{}; att.format = format; att.samples = VK_SAMPLE_COUNT_1_BIT;
    att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; att.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{}; sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1; sub.pColorAttachments = &ref;
    VkSubpassDependency deps[2]{};
    deps[0] = {VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
               VK_ACCESS_MEMORY_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_DEPENDENCY_BY_REGION_BIT};
    deps[1] = {0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_DEPENDENCY_BY_REGION_BIT};
    VkRenderPassCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    info.attachmentCount = 1; info.pAttachments = &att; info.subpassCount = 1; info.pSubpasses = &sub;
    info.dependencyCount = 2; info.pDependencies = deps;
    return vkCreateRenderPass(dev, &info, nullptr, &out);
}
struct CubePresentVertex { float position[3]; float color[3]; };
static_assert(sizeof(CubePresentVertex) == 24, "vertex stride is pos+color floats");
const CubePresentVertex kCubePresentVertices[24] = {
    {{-0.5f, -0.5f, 0.5f}, {1.0f, 0.5f, 0.1f}}, {{0.5f, -0.5f, 0.5f}, {1.0f, 0.5f, 0.1f}},
    {{0.5f, 0.5f, 0.5f}, {1.0f, 0.5f, 0.1f}}, {{-0.5f, 0.5f, 0.5f}, {1.0f, 0.5f, 0.1f}},
    {{0.5f, -0.5f, -0.5f}, {0.6f, 0.2f, 0.9f}}, {{-0.5f, -0.5f, -0.5f}, {0.6f, 0.2f, 0.9f}},
    {{-0.5f, 0.5f, -0.5f}, {0.6f, 0.2f, 0.9f}}, {{0.5f, 0.5f, -0.5f}, {0.6f, 0.2f, 0.9f}},
    {{0.5f, -0.5f, 0.5f}, {0.9f, 0.1f, 0.1f}}, {{0.5f, -0.5f, -0.5f}, {0.9f, 0.1f, 0.1f}},
    {{0.5f, 0.5f, -0.5f}, {0.9f, 0.1f, 0.1f}}, {{0.5f, 0.5f, 0.5f}, {0.9f, 0.1f, 0.1f}},
    {{-0.5f, -0.5f, -0.5f}, {0.1f, 0.8f, 0.2f}}, {{-0.5f, -0.5f, 0.5f}, {0.1f, 0.8f, 0.2f}},
    {{-0.5f, 0.5f, 0.5f}, {0.1f, 0.8f, 0.2f}}, {{-0.5f, 0.5f, -0.5f}, {0.1f, 0.8f, 0.2f}},
    {{-0.5f, 0.5f, 0.5f}, {0.15f, 0.35f, 1.0f}}, {{0.5f, 0.5f, 0.5f}, {0.15f, 0.35f, 1.0f}},
    {{0.5f, 0.5f, -0.5f}, {0.15f, 0.35f, 1.0f}}, {{-0.5f, 0.5f, -0.5f}, {0.15f, 0.35f, 1.0f}},
    {{-0.5f, -0.5f, -0.5f}, {0.95f, 0.85f, 0.1f}}, {{0.5f, -0.5f, -0.5f}, {0.95f, 0.85f, 0.1f}},
    {{0.5f, -0.5f, 0.5f}, {0.95f, 0.85f, 0.1f}}, {{-0.5f, -0.5f, 0.5f}, {0.95f, 0.85f, 0.1f}},
};
const std::uint16_t kCubePresentIndices[36] = {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7, 8, 9, 10, 8, 10, 11,
                                               12, 13, 14, 12, 14, 15, 16, 17, 18, 16, 18, 19, 20, 21, 22, 20, 22, 23};
bool readSpirvCube(const char* path, std::vector<std::uint32_t>& out) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return false;
    const std::streampos end = file.tellg();
    if (end <= 0 || (end % 4) != 0) return false;
    out.resize(static_cast<std::size_t>(end) / sizeof(std::uint32_t));
    file.seekg(0, std::ios::beg);
    return static_cast<bool>(file.read(reinterpret_cast<char*>(out.data()), end));
}
VkResult createShaderModuleCube(VkDevice dev, const std::vector<std::uint32_t>& code, VkShaderModule& out) {
    if (code.empty() || code[0] != 0x07230203u) return VK_ERROR_INITIALIZATION_FAILED;
    VkShaderModuleCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = code.size() * sizeof(std::uint32_t); info.pCode = code.data();
    return vkCreateShaderModule(dev, &info, nullptr, &out);
}
using CubeMat4 = float[16]; // column-major: m[col*4+row]
void cubeMatIdentity(CubeMat4& m) { std::memset(m, 0, sizeof(m)); m[0] = m[5] = m[10] = m[15] = 1.0f; }
void cubeMatMultiply(CubeMat4& out, const CubeMat4& a, const CubeMat4& b) {
    CubeMat4 r{};
    for (int c = 0; c < 4; ++c) for (int row = 0; row < 4; ++row) {
        float sum = 0.0f; for (int k = 0; k < 4; ++k) sum += a[k * 4 + row] * b[c * 4 + k]; r[c * 4 + row] = sum;
    }
    std::memcpy(out, r, sizeof(r));
}
void cubeMatPerspective(CubeMat4& m, float fovY, float aspect, float nearPlane, float farPlane) {
    std::memset(m, 0, sizeof(m)); const float f = 1.0f / std::tan(fovY * 0.5f);
    m[0] = f / aspect; m[5] = -f; m[10] = farPlane / (nearPlane - farPlane); m[11] = -1.0f;
    m[14] = (farPlane * nearPlane) / (nearPlane - farPlane);
}
void cubeMatRotateX(CubeMat4& m, float angle) {
    cubeMatIdentity(m); const float c = std::cos(angle); const float s = std::sin(angle);
    m[5] = c; m[6] = s; m[9] = -s; m[10] = c;
}
void cubeMatRotateY(CubeMat4& m, float angle) {
    cubeMatIdentity(m); const float c = std::cos(angle); const float s = std::sin(angle);
    m[0] = c; m[2] = -s; m[8] = s; m[10] = c;
}
void makeCubeMvp(CubeMat4& out, float angleY, float aspect) {
    CubeMat4 persp{}; CubeMat4 view{}; CubeMat4 rotY{}; CubeMat4 rotX{}; CubeMat4 model{}; CubeMat4 tmp{};
    cubeMatPerspective(persp, 1.04719755f, aspect, 0.1f, 10.0f);
    cubeMatIdentity(view); view[14] = -3.6f;
    cubeMatRotateY(rotY, angleY); cubeMatRotateX(rotX, -0.34906585f);
    cubeMatMultiply(model, rotY, rotX); cubeMatMultiply(tmp, view, model); cubeMatMultiply(out, persp, tmp);
}
// Wave-8 scene: unit cube pos(loc0)+normal(loc2) (wave-4 positions, per-face normals; colour from push constants).
struct SceneVertex { float position[3]; float normal[3]; };
static_assert(sizeof(SceneVertex) == 24, "scene vertex stride is pos+normal floats");
const SceneVertex kSceneVertices[24] = {
    {{-0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}}, {{0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}}, {{0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}}, {{-0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}},
    {{0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}}, {{-0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}}, {{-0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}}, {{0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}},
    {{0.5f, -0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}}, {{0.5f, -0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}}, {{0.5f, 0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}}, {{0.5f, 0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}},
    {{-0.5f, -0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}}, {{-0.5f, -0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}}, {{-0.5f, 0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}}, {{-0.5f, 0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}},
    {{-0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}}, {{0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}}, {{0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}}, {{-0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}},
    {{-0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}}, {{0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}}, {{0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}}, {{-0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}},
};
// Wave-5 push layout must match scene_vs.hlsl ScenePush exactly (model, viewProj, colour, texParams since CLAIM #96; CLAIM #106 lamp0/lamp1/sunDir appended).
struct ScenePush { CubeMat4 model; CubeMat4 viewProj; float color[4]; float texParams[4]; float lamp0[4]; float lamp1[4]; float sunDir[4]; float camPos[4]; float ambientColor[4]; float fogColor[4]; };
static_assert(sizeof(ScenePush) == 256, "scene push is model@0+viewProj@64+color@128+texParams@144+lamp0@160+lamp1@176+sunDir@192+camPos@208+ambientColor@224+fogColor@240 (256B, CLAIM #111; device maxPushConstantsSize=256 cap - FogParams.z/w ride sunDir.w/camPos.w, see fills)");
// Wave-9 sky push must match sky_vs.hlsl SkyPush exactly (camera basis pre-scaled + sun + gradient colours + CLAIM #102 texParams).
struct SkyPush { float right[4]; float up[4]; float forward[4]; float sunDir[4]; float horizon[4]; float zenith[4]; float texParams[4]; };
static_assert(sizeof(SkyPush) == 112, "sky push constants are 7x float4 (CLAIM #102 texParams appended; wave-9 shaders read only the first 96B)");
// Wave-9 instance push must match scene_inst_vs.hlsl InstPush exactly (viewProj only; model is per-instance data; CLAIM #106 lamp0/lamp1/sunDir appended).
struct InstPush { CubeMat4 viewProj; float texParams[4]; float lamp0[4]; float lamp1[4]; float sunDir[4]; float camPos[4]; float ambientColor[4]; float fogColor[4]; float fogParams[4]; };
static_assert(sizeof(InstPush) == 192, "instance push is viewProj@0+texParams@64+lamp0@80+lamp1@96+sunDir@112+camPos@128+ambientColor@144+fogColor@160+fogParams@176 (192B, CLAIM #111 fog append)");
static_assert(sizeof(SceneInstance) == 96 && offsetof(SceneInstance, color) == 64 && offsetof(SceneInstance, params) == 80, "instance layout is model+color+params");
float sceneFovRad(float fovYDeg) { return (fovYDeg > 0.0f && fovYDeg < 180.0f) ? fovYDeg * 0.0174532925f : 1.04719755f; } // invalid fov falls back to wave-5 60deg
void makeSceneAxes(float xAxis[3], float yAxis[3], float zAxis[3], const float eye[3], const float target[3]) { // right/up/back axes, wave-5 formulas verbatim (x from raw z, then normalize both)
    const float up[3] = {0.0f, 1.0f, 0.0f};
    zAxis[0] = eye[0] - target[0]; zAxis[1] = eye[1] - target[1]; zAxis[2] = eye[2] - target[2];
    xAxis[0] = up[1] * zAxis[2] - up[2] * zAxis[1]; xAxis[1] = up[2] * zAxis[0] - up[0] * zAxis[2]; xAxis[2] = up[0] * zAxis[1] - up[1] * zAxis[0];
    auto normalize3 = [](float v[3]) { const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (len > 0.0f) for (int i = 0; i < 3; ++i) v[i] /= len; return len; };
    if (normalize3(zAxis) <= 0.0f) { zAxis[0] = 0.0f; zAxis[1] = 0.0f; zAxis[2] = 1.0f; } // eye==target: fall back to +Z back-axis
    if (normalize3(xAxis) <= 0.0f) { xAxis[0] = 1.0f; xAxis[1] = 0.0f; xAxis[2] = 0.0f; } // forward parallel to +Y up: fall back to +X right-axis
    yAxis[0] = zAxis[1] * xAxis[2] - zAxis[2] * xAxis[1]; yAxis[1] = zAxis[2] * xAxis[0] - zAxis[0] * xAxis[2]; yAxis[2] = zAxis[0] * xAxis[1] - zAxis[1] * xAxis[0];
}
void makeSceneViewProj(CubeMat4& out, float aspect, const float eye[3], const float target[3], float fovYDeg) { // lookAt(eye,target,+Y up) * perspRH-no(fov,near 1,far 200)
    float xAxis[3]{}; float yAxis[3]{}; float zAxis[3]{};
    makeSceneAxes(xAxis, yAxis, zAxis, eye, target);
    CubeMat4 view{}; CubeMat4 persp{};
    const float axes[3][3] = {{xAxis[0], xAxis[1], xAxis[2]}, {yAxis[0], yAxis[1], yAxis[2]}, {zAxis[0], zAxis[1], zAxis[2]}};
    for (int row = 0; row < 3; ++row) {
        float dot = 0.0f; for (int c = 0; c < 3; ++c) { view[c * 4 + row] = axes[row][c]; dot += axes[row][c] * eye[c]; }
        view[12 + row] = -dot;
    }
    view[15] = 1.0f;
    cubeMatPerspective(persp, sceneFovRad(fovYDeg), aspect, 1.0f, 200.0f);
    cubeMatMultiply(out, persp, view);
}
void makeSkyPush(SkyPush& out, float aspect, const float eye[3], const float target[3], float fovYDeg, float texFlag, const float sunDir[3]) { // basis factors: right=xAxis*(aspect*tan), up=yAxis*tan, forward=-zAxis; colours CLAIM #98 pair (gradient fallback); texFlag.x=1 selects cubemap sampling in sky_ps; sunDir is the CLAIM #106 computeSun direction (was the shared placeholder constant)
    float xAxis[3]{}; float yAxis[3]{}; float zAxis[3]{};
    makeSceneAxes(xAxis, yAxis, zAxis, eye, target);
    const float tanHalf = std::tan(sceneFovRad(fovYDeg) * 0.5f);
    out.right[3] = out.up[3] = out.forward[3] = out.sunDir[3] = 0.0f;
    for (int i = 0; i < 3; ++i) {
        out.right[i] = xAxis[i] * aspect * tanHalf;
        out.up[i] = yAxis[i] * tanHalf;
        out.forward[i] = -zAxis[i];
    }
    out.sunDir[0] = sunDir[0]; out.sunDir[1] = sunDir[1]; out.sunDir[2] = sunDir[2];
    out.horizon[0] = 172.0f / 255.0f; out.horizon[1] = 215.0f / 255.0f; out.horizon[2] = 233.0f / 255.0f; out.horizon[3] = 1.0f; // CLAIM #98 revert: screenshot-measured horizon #ACD7E9 (01-home viewport avg above plate edge); CLAIM #96 raw-face sample #ECF8FE diverged from old renderer atmospheric output; CLAIM #102 gradient fallback only when cubemap faces are missing
    out.zenith[0] = 107.0f / 255.0f; out.zenith[1] = 187.0f / 255.0f; out.zenith[2] = 232.0f / 255.0f; out.zenith[3] = 1.0f; // CLAIM #98 revert: screenshot-measured zenith #6BBBE8 (01-home viewport top avg), matches Gus GL byte-identical; CLAIM #102 gradient fallback only when cubemap faces are missing
    out.texParams[0] = texFlag; out.texParams[1] = out.texParams[2] = out.texParams[3] = 0.0f; // CLAIM #102: 1 = sample the sky cube, 0 = gradient above
}
std::string deriveSpvPath(const std::string& scenePath, const char* fromToken, const char* toToken) { // same-directory sibling derivation; empty when the token is absent
    const std::size_t pos = scenePath.find(fromToken);
    if (pos == std::string::npos) return std::string();
    std::string out = scenePath;
    out.replace(pos, std::string(fromToken).size(), toToken);
    return out;
}
void makeSceneModel(CubeMat4& out, const Runtime::Instance* part, Runtime::Vec3 size) { // T(pos)*R(cframe row-major)*S(size), column-major; size is the shape-effective size (CLAIM #119: Cylinder YZ collapse to min(Y,Z) via effectiveSizeForShape, legacy callers pass partSize verbatim)
    const Runtime::CFrame cf = part->partCFrame();
    const float sizeCol[3] = {size.x, size.y, size.z};
    std::memset(out, 0, sizeof(CubeMat4));
    for (int col = 0; col < 3; ++col) for (int row = 0; row < 3; ++row) out[col * 4 + row] = cf.rotation[row * 3 + col] * sizeCol[col];
    out[12] = cf.position.x; out[13] = cf.position.y; out[14] = cf.position.z; out[15] = 1.0f;
}
VkResult createHostBufferCube(VkDevice dev, VkPhysicalDevice phys, VkDeviceSize size, VkBufferUsageFlags usage,
                              VkBuffer& outBuffer, VkDeviceMemory& outMemory, void*& outMapped) {
    VkBufferCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO; info.size = size;
    info.usage = usage; info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkResult result = vkCreateBuffer(dev, &info, nullptr, &outBuffer);
    if (result == VK_SUCCESS) { VkMemoryRequirements req{}; vkGetBufferMemoryRequirements(dev, outBuffer, &req); result = allocateMemory(dev, phys, req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, outMemory); }
    if (result == VK_SUCCESS) result = vkBindBufferMemory(dev, outBuffer, outMemory, 0);
    if (result == VK_SUCCESS) result = vkMapMemory(dev, outMemory, 0, size, 0, &outMapped);
    return result;
}
} // namespace
void VulkanRenderer::destroySurface(VkInstance instance, VkSurfaceKHR surface) {
    if (instance && surface) vkDestroySurfaceKHR(instance, surface, nullptr);
}
VkResult VulkanRenderer::createInstanceWithSurfaceExtensions() {
    if (instance_) return instanceHasSurfaceExtension_ ? VK_SUCCESS : VK_ERROR_INITIALIZATION_FAILED;
    const char* exts[] = {VK_KHR_SURFACE_EXTENSION_NAME,
#if defined(VK_USE_PLATFORM_WIN32_KHR)
                          VK_KHR_WIN32_SURFACE_EXTENSION_NAME,
#endif
    };
    VkApplicationInfo app{}; app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "RobloxPlatformRendererVulkan"; app.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    app.pEngineName = "RobloxPlatformVulkan"; app.engineVersion = VK_MAKE_VERSION(1, 0, 0);
    app.apiVersion = VK_API_VERSION_1_0; // wave-1 precedent; surface ext is 1.0-era
    VkInstanceCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.pApplicationInfo = &app; info.enabledExtensionCount = 1
#if defined(VK_USE_PLATFORM_WIN32_KHR)
        + 1
#endif
        ;
    info.ppEnabledExtensionNames = exts;
    VkResult result = vkCreateInstance(&info, nullptr, &instance_);
    if (result == VK_SUCCESS) instanceHasSurfaceExtension_ = true;
    return result;
}
VkResult VulkanRenderer::createSurface(Platform::NativeWindowHandle nativeWindow) {
    if (!nativeWindow) return VK_ERROR_INITIALIZATION_FAILED;
    if (surface_) return ensurePresentDevice(); // first handle wins
#if !defined(VK_USE_PLATFORM_WIN32_KHR)
    return VK_ERROR_EXTENSION_NOT_PRESENT;
#else
    // Wave-1 instance lacks surface exts: shutdown + recreate with them.
    if (instance_ && !instanceHasSurfaceExtension_) shutdown();
    VkResult result = createInstanceWithSurfaceExtensions();
    if (result != VK_SUCCESS) return result;
    // Proc-addr fetch: portable form, cannot fail to link on loader variants.
    auto createWin32 = reinterpret_cast<PFN_vkCreateWin32SurfaceKHR>(
        vkGetInstanceProcAddr(instance_, "vkCreateWin32SurfaceKHR"));
    if (!createWin32) return VK_ERROR_EXTENSION_NOT_PRESENT;
    VkWin32SurfaceCreateInfoKHR info{}; info.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
    info.hinstance = GetModuleHandleW(nullptr); info.hwnd = reinterpret_cast<HWND>(nativeWindow);
    result = createWin32(instance_, &info, nullptr, &surface_);
    if (result != VK_SUCCESS) return result;
    nativeWindow_ = nativeWindow;
    result = ensurePresentDevice();
    if (result != VK_SUCCESS) { // keep extensible instance, drop surface for retry
        destroySurface(instance_, surface_); surface_ = VK_NULL_HANDLE; nativeWindow_ = nullptr;
    }
    return result;
#endif
}
VkResult VulkanRenderer::createPresentDevice(Platform::NativeWindowHandle nativeWindow) {
    // Explicit device-first name; createSurface/ensurePresentDevice do the work.
    if (!nativeWindow && !surface_) return VK_ERROR_INITIALIZATION_FAILED;
    return surface_ ? ensurePresentDevice() : createSurface(nativeWindow);
}
VkResult VulkanRenderer::ensurePresentDevice() {
    if (device_ && devicePresentCapable_ && surface_) {
        VkBool32 supported = VK_FALSE;
        if (vkGetPhysicalDeviceSurfaceSupportKHR(physicalDevice_, presentQueueFamily_, surface_, &supported) == VK_SUCCESS && supported)
            return VK_SUCCESS;
    }
    teardownSwapchain(); teardownDeviceObjects(); // keep instance+surface; offscreen lazily recreated
    if (!instance_ || !surface_) return VK_ERROR_INITIALIZATION_FAILED;
    std::uint32_t count = 0;
    VkResult result = vkEnumeratePhysicalDevices(instance_, &count, nullptr);
    if (result != VK_SUCCESS) return result;
    if (!count) return VK_ERROR_INITIALIZATION_FAILED;
    std::vector<VkPhysicalDevice> devices(count);
    result = vkEnumeratePhysicalDevices(instance_, &count, devices.data());
    if (result != VK_SUCCESS) return result;
    struct Candidate { int score; VkPhysicalDevice phys; std::uint32_t family; };
    std::vector<Candidate> candidates;
    for (VkPhysicalDevice phys : devices) {
        VkPhysicalDeviceProperties props{}; vkGetPhysicalDeviceProperties(phys, &props);
        int score = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 4
                  : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 0;
        std::uint32_t qCount = 0; vkGetPhysicalDeviceQueueFamilyProperties(phys, &qCount, nullptr);
        std::vector<VkQueueFamilyProperties> queues(qCount);
        if (qCount) vkGetPhysicalDeviceQueueFamilyProperties(phys, &qCount, queues.data());
        for (std::uint32_t q = 0; q < qCount; ++q) {
            if (!(queues[q].queueFlags & VK_QUEUE_GRAPHICS_BIT)) continue;
            VkBool32 supported = VK_FALSE; // unified graphics+present family only
            if (vkGetPhysicalDeviceSurfaceSupportKHR(phys, q, surface_, &supported) == VK_SUCCESS && supported)
                candidates.push_back({score, phys, q});
            break; // first GRAPHICS family per device (wave-1 precedent)
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
    if (candidates.empty()) return VK_ERROR_EXTENSION_NOT_PRESENT;
    const char* exts[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkResult last = VK_ERROR_INITIALIZATION_FAILED;
    for (const Candidate& cand : candidates) {
        physicalDevice_ = cand.phys; graphicsQueueFamily_ = cand.family; presentQueueFamily_ = cand.family;
        float priority = 1.0f;
        VkDeviceQueueCreateInfo qInfo{}; qInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        qInfo.queueFamilyIndex = cand.family; qInfo.queueCount = 1; qInfo.pQueuePriorities = &priority;
        VkDeviceCreateInfo dInfo{}; dInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        dInfo.queueCreateInfoCount = 1; dInfo.pQueueCreateInfos = &qInfo;
        dInfo.enabledExtensionCount = 1; dInfo.ppEnabledExtensionNames = exts;
        result = vkCreateDevice(cand.phys, &dInfo, nullptr, &device_);
        if (result != VK_SUCCESS) { last = result; continue; }
        devicePresentCapable_ = true; vkGetDeviceQueue(device_, cand.family, 0, &queue_);
        VkCommandPoolCreateInfo pool{}; pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT; pool.queueFamilyIndex = cand.family;
        result = vkCreateCommandPool(device_, &pool, nullptr, &commandPool_);
        if (result == VK_SUCCESS) {
            VkCommandBufferAllocateInfo alloc{}; alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            alloc.commandPool = commandPool_; alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; alloc.commandBufferCount = 1;
            result = vkAllocateCommandBuffers(device_, &alloc, &commandBuffer_);
        }
        if (result == VK_SUCCESS) { VkFenceCreateInfo f{}; f.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO; result = vkCreateFence(device_, &f, nullptr, &fence_); }
        if (result == VK_SUCCESS) { VkSemaphoreCreateInfo s{}; s.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO; result = vkCreateSemaphore(device_, &s, nullptr, &semaphore_); }
        if (result == VK_SUCCESS) return VK_SUCCESS;
        last = result; teardownDeviceObjects();
    }
    physicalDevice_ = VK_NULL_HANDLE; graphicsQueueFamily_ = presentQueueFamily_ = 0;
    return last;
}
VkResult VulkanRenderer::createSwapchain() { return createSwapchain(nativeWindow_); }
VkResult VulkanRenderer::createSwapchain(Platform::NativeWindowHandle nativeWindow) {
    if (swapchain_) return VK_SUCCESS;
    if (nativeWindow) nativeWindow_ = nativeWindow;
    VkResult result = createSurface(nativeWindow_);
    if (result != VK_SUCCESS) return result;
    VkSurfaceCapabilitiesKHR caps{};
    result = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice_, surface_, &caps);
    if (result != VK_SUCCESS) return result;
    std::uint32_t count = 0;
    result = vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice_, surface_, &count, nullptr);
    if (result != VK_SUCCESS || !count) return result != VK_SUCCESS ? result : VK_ERROR_INITIALIZATION_FAILED;
    std::vector<VkSurfaceFormatKHR> formats(count);
    result = vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice_, surface_, &count, formats.data());
    if (result != VK_SUCCESS) return result;
    result = vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice_, surface_, &count, nullptr);
    if (result != VK_SUCCESS || !count) return result != VK_SUCCESS ? result : VK_ERROR_INITIALIZATION_FAILED;
    std::vector<VkPresentModeKHR> modes(count);
    result = vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice_, surface_, &count, modes.data());
    if (result != VK_SUCCESS) return result;
    bool fifo = false; for (auto m : modes) fifo = fifo || m == VK_PRESENT_MODE_FIFO_KHR;
    if (!fifo) return VK_ERROR_EXTENSION_NOT_PRESENT; // spec-guaranteed; be loud anyway
    swapchainFormat_ = VK_FORMAT_B8G8R8A8_UNORM; // prefers UNORM: readback = clear x255 bytes
    VkColorSpaceKHR colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    if (!(formats.size() == 1 && formats[0].format == VK_FORMAT_UNDEFINED)) {
        const VkFormat preferred[] = {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_B8G8R8A8_SRGB};
        bool picked = false;
        for (VkFormat want : preferred) { for (auto& e : formats) if (e.format == want && e.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) { swapchainFormat_ = want; colorSpace = e.colorSpace; picked = true; break; } if (picked) break; }
        if (!picked) { swapchainFormat_ = formats[0].format; colorSpace = formats[0].colorSpace; }
    }
    VkExtent2D extent = caps.currentExtent; // client rect first (valid even hidden), then caps
#if defined(_WIN32)
    if (nativeWindow_) { RECT r{}; if (::GetClientRect(reinterpret_cast<HWND>(nativeWindow_), &r) && r.right > r.left && r.bottom > r.top) extent = {static_cast<std::uint32_t>(r.right - r.left), static_cast<std::uint32_t>(r.bottom - r.top)}; }
#endif
    if (swapchainRequestedExtent_.width && swapchainRequestedExtent_.height) extent = swapchainRequestedExtent_; // explicit recreate size wins over client rect
    swapchainRequestedExtent_ = {0, 0}; // consumed here: later lazy recreates follow the window, not a stale explicit size
    if (!extent.width || extent.width == UINT32_MAX) extent.width = caps.currentExtent.width;
    if (!extent.height || extent.height == UINT32_MAX) extent.height = caps.currentExtent.height;
    extent.width = std::min(std::max(extent.width, caps.minImageExtent.width), caps.maxImageExtent.width ? caps.maxImageExtent.width : extent.width);
    extent.height = std::min(std::max(extent.height, caps.minImageExtent.height), caps.maxImageExtent.height ? caps.maxImageExtent.height : extent.height);
    if (!extent.width || !extent.height) return VK_ERROR_INITIALIZATION_FAILED;
    swapchainExtent_ = extent;
    std::uint32_t imageCount = caps.minImageCount + 1;
    if (caps.maxImageCount) imageCount = std::min(imageCount, caps.maxImageCount);
    const VkImageUsageFlags wantUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    swapchainReadbackSupported_ = (caps.supportedUsageFlags & wantUsage) == wantUsage;
    VkSwapchainCreateInfoKHR info{}; info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = surface_; info.minImageCount = imageCount; info.imageFormat = swapchainFormat_;
    info.imageColorSpace = colorSpace; info.imageExtent = extent; info.imageArrayLayers = 1;
    info.imageUsage = swapchainReadbackSupported_ ? wantUsage : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE; info.preTransform = caps.currentTransform;
    info.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    info.presentMode = VK_PRESENT_MODE_FIFO_KHR; info.clipped = VK_TRUE;
    result = vkCreateSwapchainKHR(device_, &info, nullptr, &swapchain_);
    if (result != VK_SUCCESS) return result;
    result = vkGetSwapchainImagesKHR(device_, swapchain_, &count, nullptr);
    if (result == VK_SUCCESS) { swapchainImages_.resize(count); result = vkGetSwapchainImagesKHR(device_, swapchain_, &count, swapchainImages_.data()); }
    if (result == VK_SUCCESS) {
        swapchainImageViews_.resize(swapchainImages_.size());
        for (std::size_t i = 0; i < swapchainImages_.size() && result == VK_SUCCESS; ++i) {
            VkImageViewCreateInfo v{}; v.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO; v.image = swapchainImages_[i];
            v.viewType = VK_IMAGE_VIEW_TYPE_2D; v.format = swapchainFormat_; v.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            result = vkCreateImageView(device_, &v, nullptr, &swapchainImageViews_[i]);
        }
    }
    if (result == VK_SUCCESS) result = makeSwapchainRenderPass(device_, swapchainFormat_, swapchainRenderPass_);
    if (result == VK_SUCCESS) {
        swapchainFramebuffers_.resize(swapchainImageViews_.size());
        for (std::size_t i = 0; i < swapchainImageViews_.size() && result == VK_SUCCESS; ++i) {
            VkFramebufferCreateInfo fb{}; fb.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            fb.renderPass = swapchainRenderPass_; fb.attachmentCount = 1; fb.pAttachments = &swapchainImageViews_[i];
            fb.width = extent.width; fb.height = extent.height; fb.layers = 1;
            result = vkCreateFramebuffer(device_, &fb, nullptr, &swapchainFramebuffers_[i]);
        }
    }
    if (result == VK_SUCCESS) {
        const std::size_t slots = kFramesInFlight; // wave-6: 2 frames in flight, slots decoupled from swapchain image count
        imageAvailableSemaphores_.assign(slots, VK_NULL_HANDLE);
        renderFinishedSemaphores_.assign(slots, VK_NULL_HANDLE);
        inFlightFences_.assign(slots, VK_NULL_HANDLE);
        for (std::size_t i = 0; i < slots && result == VK_SUCCESS; ++i) {
            VkSemaphoreCreateInfo s{}; s.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            result = vkCreateSemaphore(device_, &s, nullptr, &imageAvailableSemaphores_[i]);
            if (result == VK_SUCCESS) result = vkCreateSemaphore(device_, &s, nullptr, &renderFinishedSemaphores_[i]);
            if (result == VK_SUCCESS) { VkFenceCreateInfo f{}; f.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO; f.flags = VK_FENCE_CREATE_SIGNALED_BIT; result = vkCreateFence(device_, &f, nullptr, &inFlightFences_[i]); }
        }
    }
    if (result == VK_SUCCESS) {
        VkCommandBufferAllocateInfo alloc{}; alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        alloc.commandPool = commandPool_; alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; alloc.commandBufferCount = kFramesInFlight;
        swapchainCommandBuffers_.assign(kFramesInFlight, VK_NULL_HANDLE); // one cmd per slot (wave-6 root-cause fix, see vera.md)
        result = vkAllocateCommandBuffers(device_, &alloc, swapchainCommandBuffers_.data());
    }
    if (result == VK_SUCCESS && swapchainReadbackSupported_) {
        VkBufferCreateInfo buf{}; buf.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        buf.size = static_cast<VkDeviceSize>(extent.width) * extent.height * 4;
        buf.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT; buf.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        result = vkCreateBuffer(device_, &buf, nullptr, &readbackBuffer_);
        if (result == VK_SUCCESS) { VkMemoryRequirements req{}; vkGetBufferMemoryRequirements(device_, readbackBuffer_, &req); result = allocateMemory(device_, physicalDevice_, req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, readbackMemory_); }
        if (result == VK_SUCCESS) result = vkBindBufferMemory(device_, readbackBuffer_, readbackMemory_, 0);
    }
    if (result != VK_SUCCESS) teardownSwapchain();
    return result;
}
VkResult VulkanRenderer::recreateSwapchain(std::uint32_t width, std::uint32_t height) {
    swapchainRequestedExtent_ = (width && height) ? VkExtent2D{width, height} : VkExtent2D{0, 0}; // 0 in either dimension = window client rect in createSwapchain
    teardownSwapchain(); // cube/scene present objects die here; stored .spv paths + camera survive for lazy rebuild
    VkResult result = createSwapchain();
    if (result != VK_SUCCESS) swapchainRequestedExtent_ = {0, 0}; // failed recreate leaves no stale explicit size for the next lazy create
    return result;
}
VkResult VulkanRenderer::renderClearFrame(const ClearColor& clearColor, std::uint32_t* outReadbackAvg) {
    if (outReadbackAvg) *outReadbackAvg = 0;
    if (!swapchain_) { VkResult created = createSwapchain(); if (created != VK_SUCCESS) return created; }
    const bool wantReadback = outReadbackAvg != nullptr;
    if (wantReadback && !swapchainReadbackSupported_) return VK_ERROR_EXTENSION_NOT_PRESENT;
    const std::uint32_t slots = kFramesInFlight;
    if (inFlightFences_.size() != slots || imageAvailableSemaphores_.size() != slots || renderFinishedSemaphores_.size() != slots || swapchainCommandBuffers_.size() != slots) return VK_ERROR_INITIALIZATION_FAILED;
    const std::uint32_t slot = currentFrameSlot_ % slots;
    VkCommandBuffer cmd = swapchainCommandBuffers_[slot]; // per-slot cmd: resetting it only races this slot's waited submit (wave-6)
    VkResult result = vkWaitForFences(device_, 1, &inFlightFences_[slot], VK_TRUE, UINT64_MAX); // wait slot fence BEFORE reusing its semaphores/cmd
    if (result != VK_SUCCESS) return result;
    std::uint32_t imageIndex = 0;
    result = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, imageAvailableSemaphores_[slot], VK_NULL_HANDLE, &imageIndex);
    if (result == VK_ERROR_OUT_OF_DATE_KHR) { teardownSwapchain(); return result; }
    VkResult acquireNote = VK_SUCCESS;
    if (result == VK_SUBOPTIMAL_KHR) acquireNote = result; else if (result != VK_SUCCESS) return result;
    currentImageIndex_ = imageIndex;
    result = vkResetFences(device_, 1, &inFlightFences_[slot]); // reset fence BEFORE the vkQueueSubmit that signals it
    if (result == VK_SUCCESS) result = vkResetCommandBuffer(cmd, 0);
    if (result == VK_SUCCESS) { VkCommandBufferBeginInfo b{}; b.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO; b.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT; result = vkBeginCommandBuffer(cmd, &b); }
    if (result == VK_SUCCESS) {
        VkClearValue clear{}; clear.color = {{clearColor.r, clearColor.g, clearColor.b, clearColor.a}};
        VkRenderPassBeginInfo pass{}; pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        pass.renderPass = swapchainRenderPass_; pass.framebuffer = swapchainFramebuffers_[imageIndex];
        pass.renderArea = {{0, 0}, swapchainExtent_}; pass.clearValueCount = 1; pass.pClearValues = &clear;
        vkCmdBeginRenderPass(cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdEndRenderPass(cmd); // -> PRESENT_SRC_KHR
    }
    if (result == VK_SUCCESS && wantReadback) { // copy BEFORE present, only when avg requested
        imageBarrier(cmd, swapchainImages_[imageIndex], VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                     VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
        VkBufferImageCopy region{}; region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {swapchainExtent_.width, swapchainExtent_.height, 1};
        vkCmdCopyImageToBuffer(cmd, swapchainImages_[imageIndex], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readbackBuffer_, 1, &region);
        imageBarrier(cmd, swapchainImages_[imageIndex], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                     VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0);
    }
    if (result == VK_SUCCESS) result = vkEndCommandBuffer(cmd);
    if (result == VK_SUCCESS) {
        VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo submit{}; submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.waitSemaphoreCount = 1; submit.pWaitSemaphores = &imageAvailableSemaphores_[slot]; submit.pWaitDstStageMask = &waitStage;
        submit.commandBufferCount = 1; submit.pCommandBuffers = &cmd;
        submit.signalSemaphoreCount = 1; submit.pSignalSemaphores = &renderFinishedSemaphores_[slot];
        result = vkQueueSubmit(queue_, 1, &submit, inFlightFences_[slot]);
    }
    if (result == VK_SUCCESS && wantReadback) { // fence-wait here only to read staging back on CPU
        result = vkWaitForFences(device_, 1, &inFlightFences_[slot], VK_TRUE, UINT64_MAX);
        if (result == VK_SUCCESS) {
            const VkDeviceSize size = static_cast<VkDeviceSize>(swapchainExtent_.width) * swapchainExtent_.height * 4;
            void* mapped = nullptr;
            result = vkMapMemory(device_, readbackMemory_, 0, size, 0, &mapped);
            if (result == VK_SUCCESS) {
                const std::uint8_t* pixels = static_cast<const std::uint8_t*>(mapped);
                std::uint64_t sum = 0; for (std::uint64_t i = 0; i < size; ++i) sum += pixels[i];
                *outReadbackAvg = static_cast<std::uint32_t>(sum / size);
                vkUnmapMemory(device_, readbackMemory_);
            }
        }
    }
    if (result == VK_SUCCESS) {
        VkPresentInfoKHR present{}; present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        present.waitSemaphoreCount = 1; present.pWaitSemaphores = &renderFinishedSemaphores_[slot];
        present.swapchainCount = 1; present.pSwapchains = &swapchain_; present.pImageIndices = &imageIndex;
        result = vkQueuePresentKHR(queue_, &present);
    }
    currentFrameSlot_ = (slot + 1) % slots;
    if (result == VK_ERROR_OUT_OF_DATE_KHR) { teardownSwapchain(); return result; }
    return result == VK_SUCCESS && acquireNote == VK_SUBOPTIMAL_KHR ? acquireNote : result;
}
void VulkanRenderer::teardownCubePresent() {
    cubePipelineCreated_ = false;
    if (!device_) {
        cubeFramebuffers_.clear();
        cubePipeline_ = VK_NULL_HANDLE;
        cubePipelineLayout_ = VK_NULL_HANDLE;
        cubeDescriptorPool_ = VK_NULL_HANDLE;
        cubeDescriptorSetLayout_ = VK_NULL_HANDLE;
        cubeDescriptorSets_.clear();
        cubeRenderPass_ = VK_NULL_HANDLE;
        cubeDepthView_ = VK_NULL_HANDLE;
        cubeDepthImage_ = VK_NULL_HANDLE;
        cubeDepthMemory_ = VK_NULL_HANDLE;
        cubeVertexBuffer_ = VK_NULL_HANDLE;
        cubeIndexBuffer_ = VK_NULL_HANDLE;
        cubeUniformBuffers_.clear();
        cubeVertexMemory_ = VK_NULL_HANDLE;
        cubeIndexMemory_ = VK_NULL_HANDLE;
        cubeUniformMemories_.clear();
        cubeVertexMapped_ = cubeIndexMapped_ = nullptr;
        cubeUniformMapped_.clear();
        cubeDepthFormat_ = VK_FORMAT_UNDEFINED;
        return;
    }
    vkDeviceWaitIdle(device_);
    if (cubePipeline_) vkDestroyPipeline(device_, cubePipeline_, nullptr);
    cubePipeline_ = VK_NULL_HANDLE;
    if (cubePipelineLayout_) vkDestroyPipelineLayout(device_, cubePipelineLayout_, nullptr);
    cubePipelineLayout_ = VK_NULL_HANDLE;
    if (cubeDescriptorPool_) vkDestroyDescriptorPool(device_, cubeDescriptorPool_, nullptr);
    cubeDescriptorPool_ = VK_NULL_HANDLE;
    cubeDescriptorSets_.clear(); // sets died with the pool above
    if (cubeDescriptorSetLayout_) vkDestroyDescriptorSetLayout(device_, cubeDescriptorSetLayout_, nullptr);
    cubeDescriptorSetLayout_ = VK_NULL_HANDLE;
    for (auto h : cubeFramebuffers_) if (h) vkDestroyFramebuffer(device_, h, nullptr);
    cubeFramebuffers_.clear();
    if (cubeRenderPass_) vkDestroyRenderPass(device_, cubeRenderPass_, nullptr);
    cubeRenderPass_ = VK_NULL_HANDLE;
    if (cubeDepthView_) vkDestroyImageView(device_, cubeDepthView_, nullptr);
    cubeDepthView_ = VK_NULL_HANDLE;
    if (cubeDepthImage_) vkDestroyImage(device_, cubeDepthImage_, nullptr);
    cubeDepthImage_ = VK_NULL_HANDLE;
    if (cubeDepthMemory_) vkFreeMemory(device_, cubeDepthMemory_, nullptr);
    cubeDepthMemory_ = VK_NULL_HANDLE;
    cubeDepthFormat_ = VK_FORMAT_UNDEFINED;
    auto destroyHostBuffer = [this](VkBuffer& buffer, VkDeviceMemory& memory, void*& mapped) {
        if (buffer) vkDestroyBuffer(device_, buffer, nullptr);
        buffer = VK_NULL_HANDLE;
        if (mapped) vkUnmapMemory(device_, memory);
        mapped = nullptr;
        if (memory) vkFreeMemory(device_, memory, nullptr);
        memory = VK_NULL_HANDLE;
    };
    destroyHostBuffer(cubeVertexBuffer_, cubeVertexMemory_, cubeVertexMapped_);
    destroyHostBuffer(cubeIndexBuffer_, cubeIndexMemory_, cubeIndexMapped_);
    for (std::size_t i = 0; i < cubeUniformBuffers_.size(); ++i) destroyHostBuffer(cubeUniformBuffers_[i], cubeUniformMemories_[i], cubeUniformMapped_[i]); // per-slot UBOs
    cubeUniformBuffers_.clear(); cubeUniformMemories_.clear(); cubeUniformMapped_.clear();
}
VkResult VulkanRenderer::createCubePresentPipeline(const char* vertexSpvPath, const char* fragmentSpvPath) {
    if (!vertexSpvPath || !fragmentSpvPath || !*vertexSpvPath || !*fragmentSpvPath) return VK_ERROR_INITIALIZATION_FAILED;
    const bool samePaths = cubeVertexSpvPath_ == vertexSpvPath && cubeFragmentSpvPath_ == fragmentSpvPath;
    if (cubePipelineCreated_ && samePaths) return VK_SUCCESS;
    if (cubePipelineCreated_) teardownCubePresent();
    cubeVertexSpvPath_ = vertexSpvPath;
    cubeFragmentSpvPath_ = fragmentSpvPath;
    std::vector<std::uint32_t> vertexCode;
    std::vector<std::uint32_t> fragmentCode;
    if (!readSpirvCube(vertexSpvPath, vertexCode) || !readSpirvCube(fragmentSpvPath, fragmentCode)) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult result = createSwapchain();
    if (result != VK_SUCCESS) return result;
    if (!device_ || !swapchain_ || swapchainImageViews_.empty() || !swapchainExtent_.width || !swapchainExtent_.height) return VK_ERROR_INITIALIZATION_FAILED;
    const VkFormat depthCandidates[] = {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT};
    for (VkFormat want : depthCandidates) {
        VkFormatProperties props{}; vkGetPhysicalDeviceFormatProperties(physicalDevice_, want, &props);
        if ((props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0) { cubeDepthFormat_ = want; break; }
    }
    if (cubeDepthFormat_ == VK_FORMAT_UNDEFINED) return VK_ERROR_INITIALIZATION_FAILED;
    VkShaderModule vertexModule = VK_NULL_HANDLE;
    VkShaderModule fragmentModule = VK_NULL_HANDLE;
    result = createShaderModuleCube(device_, vertexCode, vertexModule);
    if (result == VK_SUCCESS) result = createShaderModuleCube(device_, fragmentCode, fragmentModule);
    if (result == VK_SUCCESS) {
        VkImageAspectFlags depthAspect = cubeDepthFormat_ == VK_FORMAT_D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT
            : VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
        VkImageCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        info.imageType = VK_IMAGE_TYPE_2D; info.format = cubeDepthFormat_;
        info.extent = {swapchainExtent_.width, swapchainExtent_.height, 1};
        info.mipLevels = 1; info.arrayLayers = 1; info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL; info.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE; info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        result = vkCreateImage(device_, &info, nullptr, &cubeDepthImage_);
        if (result == VK_SUCCESS) { VkMemoryRequirements req{}; vkGetImageMemoryRequirements(device_, cubeDepthImage_, &req); result = allocateMemory(device_, physicalDevice_, req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, cubeDepthMemory_); }
        if (result == VK_SUCCESS) result = vkBindImageMemory(device_, cubeDepthImage_, cubeDepthMemory_, 0);
        if (result == VK_SUCCESS) {
            VkImageViewCreateInfo view{}; view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            view.image = cubeDepthImage_; view.viewType = VK_IMAGE_VIEW_TYPE_2D; view.format = cubeDepthFormat_;
            view.subresourceRange = {depthAspect, 0, 1, 0, 1};
            result = vkCreateImageView(device_, &view, nullptr, &cubeDepthView_);
        }
    }
    if (result == VK_SUCCESS) {
        VkAttachmentDescription attachments[2]{};
        attachments[0].format = swapchainFormat_;
        attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        attachments[1].format = cubeDepthFormat_;
        attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference depthRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{}; sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1; sub.pColorAttachments = &colorRef; sub.pDepthStencilAttachment = &depthRef;
        VkSubpassDependency deps[2]{};
        deps[0] = {VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_DEPENDENCY_BY_REGION_BIT};
        deps[1] = {0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_DEPENDENCY_BY_REGION_BIT};
        VkRenderPassCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        info.attachmentCount = 2; info.pAttachments = attachments; info.subpassCount = 1; info.pSubpasses = &sub;
        info.dependencyCount = 2; info.pDependencies = deps;
        result = vkCreateRenderPass(device_, &info, nullptr, &cubeRenderPass_);
    }
    if (result == VK_SUCCESS) {
        cubeFramebuffers_.resize(swapchainImageViews_.size());
        for (std::size_t i = 0; i < swapchainImageViews_.size() && result == VK_SUCCESS; ++i) {
            VkImageView views[2] = {swapchainImageViews_[i], cubeDepthView_};
            VkFramebufferCreateInfo fb{}; fb.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            fb.renderPass = cubeRenderPass_; fb.attachmentCount = 2; fb.pAttachments = views;
            fb.width = swapchainExtent_.width; fb.height = swapchainExtent_.height; fb.layers = 1;
            result = vkCreateFramebuffer(device_, &fb, nullptr, &cubeFramebuffers_[i]);
        }
    }
    if (result == VK_SUCCESS) result = createHostBufferCube(device_, physicalDevice_, sizeof(kCubePresentVertices), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, cubeVertexBuffer_, cubeVertexMemory_, cubeVertexMapped_);
    if (result == VK_SUCCESS) {
        std::memcpy(cubeVertexMapped_, kCubePresentVertices, sizeof(kCubePresentVertices));
        result = createHostBufferCube(device_, physicalDevice_, sizeof(kCubePresentIndices), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, cubeIndexBuffer_, cubeIndexMemory_, cubeIndexMapped_);
    }
    if (result == VK_SUCCESS) {
        std::memcpy(cubeIndexMapped_, kCubePresentIndices, sizeof(kCubePresentIndices));
        cubeUniformBuffers_.assign(kFramesInFlight, VK_NULL_HANDLE); cubeUniformMemories_.assign(kFramesInFlight, VK_NULL_HANDLE); cubeUniformMapped_.assign(kFramesInFlight, nullptr); // per-slot UBOs (wave-6)
        for (std::uint32_t i = 0; i < kFramesInFlight && result == VK_SUCCESS; ++i) result = createHostBufferCube(device_, physicalDevice_, sizeof(CubeMat4), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, cubeUniformBuffers_[i], cubeUniformMemories_[i], cubeUniformMapped_[i]);
    }
    if (result == VK_SUCCESS) {
        VkDescriptorSetLayoutBinding binding{}; binding.binding = 0;
        binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; binding.descriptorCount = 1;
        binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
        VkDescriptorSetLayoutCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        info.bindingCount = 1; info.pBindings = &binding;
        result = vkCreateDescriptorSetLayout(device_, &info, nullptr, &cubeDescriptorSetLayout_);
    }
    if (result == VK_SUCCESS) {
        VkDescriptorPoolSize poolSize{}; poolSize.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; poolSize.descriptorCount = kFramesInFlight;
        VkDescriptorPoolCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        info.maxSets = kFramesInFlight; info.poolSizeCount = 1; info.pPoolSizes = &poolSize;
        result = vkCreateDescriptorPool(device_, &info, nullptr, &cubeDescriptorPool_);
    }
    if (result == VK_SUCCESS) {
        VkDescriptorSetAllocateInfo info{}; info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        VkDescriptorSetLayout setLayouts[kFramesInFlight]; for (std::uint32_t i = 0; i < kFramesInFlight; ++i) setLayouts[i] = cubeDescriptorSetLayout_;
        info.descriptorPool = cubeDescriptorPool_; info.descriptorSetCount = kFramesInFlight; info.pSetLayouts = setLayouts;
        cubeDescriptorSets_.assign(kFramesInFlight, VK_NULL_HANDLE);
        result = vkAllocateDescriptorSets(device_, &info, cubeDescriptorSets_.data());
    }
    if (result == VK_SUCCESS) {
        VkDescriptorBufferInfo bufferInfos[kFramesInFlight]; VkWriteDescriptorSet writes[kFramesInFlight];
        for (std::uint32_t i = 0; i < kFramesInFlight; ++i) {
            bufferInfos[i] = {}; bufferInfos[i].buffer = cubeUniformBuffers_[i]; bufferInfos[i].offset = 0; bufferInfos[i].range = VK_WHOLE_SIZE;
            writes[i] = {}; writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = cubeDescriptorSets_[i]; writes[i].dstBinding = 0; writes[i].descriptorCount = 1;
            writes[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; writes[i].pBufferInfo = &bufferInfos[i];
        }
        vkUpdateDescriptorSets(device_, kFramesInFlight, writes, 0, nullptr);
        VkPipelineLayoutCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        info.setLayoutCount = 1; info.pSetLayouts = &cubeDescriptorSetLayout_;
        result = vkCreatePipelineLayout(device_, &info, nullptr, &cubePipelineLayout_);
    }
    if (result == VK_SUCCESS) {
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT; stages[0].module = vertexModule; stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; stages[1].module = fragmentModule; stages[1].pName = "main";
        VkVertexInputBindingDescription bindingDesc{}; bindingDesc.binding = 0;
        bindingDesc.stride = sizeof(CubePresentVertex); bindingDesc.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        VkVertexInputAttributeDescription attributes[2]{};
        attributes[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
        attributes[1] = {1, 0, VK_FORMAT_R32G32B32_SFLOAT, static_cast<std::uint32_t>(offsetof(CubePresentVertex, color))};
        VkPipelineVertexInputStateCreateInfo vertexInput{}; vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vertexInput.vertexBindingDescriptionCount = 1; vertexInput.pVertexBindingDescriptions = &bindingDesc;
        vertexInput.vertexAttributeDescriptionCount = 2; vertexInput.pVertexAttributeDescriptions = attributes;
        VkPipelineInputAssemblyStateCreateInfo inputAssembly{}; inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; inputAssembly.primitiveRestartEnable = VK_FALSE;
        VkViewport viewport{}; viewport.width = static_cast<float>(swapchainExtent_.width); viewport.height = static_cast<float>(swapchainExtent_.height); viewport.maxDepth = 1.0f;
        VkRect2D scissor{}; scissor.extent = swapchainExtent_;
        VkPipelineViewportStateCreateInfo viewportState{}; viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewportState.viewportCount = 1; viewportState.pViewports = &viewport;
        viewportState.scissorCount = 1; viewportState.pScissors = &scissor;
        VkPipelineRasterizationStateCreateInfo rasterizer{}; rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rasterizer.depthClampEnable = VK_FALSE; rasterizer.rasterizerDiscardEnable = VK_FALSE;
        rasterizer.polygonMode = VK_POLYGON_MODE_FILL; rasterizer.cullMode = VK_CULL_MODE_NONE;
        rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rasterizer.depthBiasEnable = VK_FALSE; rasterizer.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo multisample{}; multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo depthStencil{}; depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depthStencil.depthTestEnable = VK_TRUE; depthStencil.depthWriteEnable = VK_TRUE;
        depthStencil.depthCompareOp = VK_COMPARE_OP_LESS; depthStencil.depthBoundsTestEnable = VK_FALSE;
        depthStencil.stencilTestEnable = VK_FALSE;
        VkPipelineColorBlendAttachmentState blendAttachment{};
        blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        blendAttachment.blendEnable = VK_FALSE;
        VkPipelineColorBlendStateCreateInfo blendState{}; blendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        blendState.attachmentCount = 1; blendState.pAttachments = &blendAttachment;
        const VkDynamicState dynamicStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamicState{}; dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamicState.dynamicStateCount = 2; dynamicState.pDynamicStates = dynamicStates;
        VkGraphicsPipelineCreateInfo pipelineInfo{}; pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipelineInfo.stageCount = 2; pipelineInfo.pStages = stages;
        pipelineInfo.pVertexInputState = &vertexInput; pipelineInfo.pInputAssemblyState = &inputAssembly;
        pipelineInfo.pViewportState = &viewportState; pipelineInfo.pRasterizationState = &rasterizer;
        pipelineInfo.pMultisampleState = &multisample; pipelineInfo.pDepthStencilState = &depthStencil;
        pipelineInfo.pColorBlendState = &blendState; pipelineInfo.pDynamicState = &dynamicState;
        pipelineInfo.layout = cubePipelineLayout_; pipelineInfo.renderPass = cubeRenderPass_; pipelineInfo.subpass = 0;
        result = vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &cubePipeline_);
    }
    if (vertexModule) vkDestroyShaderModule(device_, vertexModule, nullptr);
    if (fragmentModule) vkDestroyShaderModule(device_, fragmentModule, nullptr);
    if (result != VK_SUCCESS) { teardownCubePresent(); return result; }
    cubePipelineCreated_ = true;
    return VK_SUCCESS;
}
VkResult VulkanRenderer::renderCubeFrame(const float clearColor[4], float angleY, std::uint8_t* outCenterRGBA) {
    if (outCenterRGBA) { outCenterRGBA[0] = outCenterRGBA[1] = outCenterRGBA[2] = outCenterRGBA[3] = 0; }
    if (!clearColor) return VK_ERROR_INITIALIZATION_FAILED;
    if (!swapchain_) { VkResult created = createSwapchain(); if (created != VK_SUCCESS) return created; }
    if (!cubePipelineCreated_) {
        if (cubeVertexSpvPath_.empty() || cubeFragmentSpvPath_.empty()) return VK_ERROR_INITIALIZATION_FAILED; // lazy rebuild needs only stored paths; teardown cleared the UBO mappings it recreates
        VkResult created = createCubePresentPipeline(cubeVertexSpvPath_.c_str(), cubeFragmentSpvPath_.c_str());
        if (created != VK_SUCCESS) return created;
    }
    if (!swapchain_ || !cubePipeline_ || cubeFramebuffers_.size() != swapchainImages_.size() || cubeDescriptorSets_.size() != kFramesInFlight) return VK_ERROR_INITIALIZATION_FAILED;
    const bool readbackSupported = swapchainReadbackSupported_ && readbackBuffer_ != VK_NULL_HANDLE && readbackMemory_ != VK_NULL_HANDLE;
    if (outCenterRGBA && !readbackSupported) return VK_ERROR_EXTENSION_NOT_PRESENT;
    const bool doCopy = outCenterRGBA != nullptr; // wave-6: 1px copy + same-frame fence-wait only when centre requested
    const std::uint32_t slots = kFramesInFlight;
    if (inFlightFences_.size() != slots || imageAvailableSemaphores_.size() != slots || renderFinishedSemaphores_.size() != slots || swapchainCommandBuffers_.size() != slots) return VK_ERROR_INITIALIZATION_FAILED;
    const std::uint32_t slot = currentFrameSlot_ % slots;
    VkCommandBuffer cmd = swapchainCommandBuffers_[slot]; // per-slot cmd (wave-6)
    VkResult result = vkWaitForFences(device_, 1, &inFlightFences_[slot], VK_TRUE, UINT64_MAX); // wait slot fence BEFORE reusing its semaphores/cmd/UBO
    if (result != VK_SUCCESS) return result;
    std::uint32_t imageIndex = 0;
    result = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, imageAvailableSemaphores_[slot], VK_NULL_HANDLE, &imageIndex);
    if (result == VK_ERROR_OUT_OF_DATE_KHR) { teardownSwapchain(); return result; }
    VkResult acquireNote = VK_SUCCESS;
    if (result == VK_SUBOPTIMAL_KHR) acquireNote = result; else if (result != VK_SUCCESS) return result;
    currentImageIndex_ = imageIndex;
    const float aspect = static_cast<float>(swapchainExtent_.width) / static_cast<float>(swapchainExtent_.height);
    CubeMat4 mvp{}; makeCubeMvp(mvp, angleY, aspect);
    std::memcpy(cubeUniformMapped_[slot], mvp, sizeof(mvp)); // slot fence already waited: this slot's UBO is free, other slot's is untouched
    result = vkResetFences(device_, 1, &inFlightFences_[slot]); // reset fence BEFORE the vkQueueSubmit that signals it
    if (result == VK_SUCCESS) result = vkResetCommandBuffer(cmd, 0);
    if (result == VK_SUCCESS) { VkCommandBufferBeginInfo b{}; b.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO; b.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT; result = vkBeginCommandBuffer(cmd, &b); }
    if (result == VK_SUCCESS) {
        VkClearValue clears[2]{};
        clears[0].color = {{clearColor[0], clearColor[1], clearColor[2], clearColor[3]}};
        clears[1].depthStencil = {1.0f, 0};
        VkRenderPassBeginInfo pass{}; pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        pass.renderPass = cubeRenderPass_; pass.framebuffer = cubeFramebuffers_[imageIndex];
        pass.renderArea = {{0, 0}, swapchainExtent_}; pass.clearValueCount = 2; pass.pClearValues = clears;
        vkCmdBeginRenderPass(cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);
        VkViewport viewport{}; viewport.width = static_cast<float>(swapchainExtent_.width); viewport.height = static_cast<float>(swapchainExtent_.height); viewport.maxDepth = 1.0f;
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        VkRect2D scissor{}; scissor.extent = swapchainExtent_;
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, cubePipeline_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, cubePipelineLayout_, 0, 1, &cubeDescriptorSets_[slot], 0, nullptr);
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &cubeVertexBuffer_, &offset);
        vkCmdBindIndexBuffer(cmd, cubeIndexBuffer_, 0, VK_INDEX_TYPE_UINT16);
        vkCmdDrawIndexed(cmd, 36, 1, 0, 0, 0);
        vkCmdEndRenderPass(cmd);
    }
    if (result == VK_SUCCESS && doCopy) {
        imageBarrier(cmd, swapchainImages_[imageIndex], VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                     VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
        VkBufferImageCopy region{}; region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageOffset = {static_cast<std::int32_t>(swapchainExtent_.width / 2), static_cast<std::int32_t>(swapchainExtent_.height / 2), 0};
        region.imageExtent = {1, 1, 1};
        vkCmdCopyImageToBuffer(cmd, swapchainImages_[imageIndex], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readbackBuffer_, 1, &region);
        imageBarrier(cmd, swapchainImages_[imageIndex], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                     VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0);
    }
    if (result == VK_SUCCESS) result = vkEndCommandBuffer(cmd);
    if (result == VK_SUCCESS) {
        VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo submit{}; submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.waitSemaphoreCount = 1; submit.pWaitSemaphores = &imageAvailableSemaphores_[slot]; submit.pWaitDstStageMask = &waitStage;
        submit.commandBufferCount = 1; submit.pCommandBuffers = &cmd;
        submit.signalSemaphoreCount = 1; submit.pSignalSemaphores = &renderFinishedSemaphores_[slot];
        result = vkQueueSubmit(queue_, 1, &submit, inFlightFences_[slot]);
    }
    if (result == VK_SUCCESS && doCopy) result = vkWaitForFences(device_, 1, &inFlightFences_[slot], VK_TRUE, UINT64_MAX); // only to read staging back
    if (result == VK_SUCCESS && doCopy) {
        void* mapped = nullptr;
        result = vkMapMemory(device_, readbackMemory_, 0, 4, 0, &mapped);
        if (result == VK_SUCCESS) {
            const std::uint8_t* pixels = static_cast<const std::uint8_t*>(mapped);
            const bool bgra = swapchainFormat_ == VK_FORMAT_B8G8R8A8_UNORM || swapchainFormat_ == VK_FORMAT_B8G8R8A8_SRGB;
            outCenterRGBA[0] = bgra ? pixels[2] : pixels[0];
            outCenterRGBA[1] = pixels[1];
            outCenterRGBA[2] = bgra ? pixels[0] : pixels[2];
            outCenterRGBA[3] = pixels[3];
            vkUnmapMemory(device_, readbackMemory_);
        }
    }
    if (result == VK_SUCCESS) {
        VkPresentInfoKHR present{}; present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        present.waitSemaphoreCount = 1; present.pWaitSemaphores = &renderFinishedSemaphores_[slot];
        present.swapchainCount = 1; present.pSwapchains = &swapchain_; present.pImageIndices = &imageIndex;
        result = vkQueuePresentKHR(queue_, &present);
    }
    currentFrameSlot_ = (slot + 1) % slots;
    if (result == VK_ERROR_OUT_OF_DATE_KHR) { teardownSwapchain(); return result; }
    return result == VK_SUCCESS && acquireNote == VK_SUBOPTIMAL_KHR ? acquireNote : result;
}
void VulkanRenderer::destroySkyObjects() { // null-safe, sky pipeline/layout only (skyCube_ is device-lifetime; sky paths stay stored for lazy rebuild)
    skyPipelineCreated_ = false;
    if (!device_) { skyPipeline_ = VK_NULL_HANDLE; skyPipelineLayout_ = VK_NULL_HANDLE; return; }
    if (skyPipeline_) vkDestroyPipeline(device_, skyPipeline_, nullptr);
    skyPipeline_ = VK_NULL_HANDLE;
    if (skyPipelineLayout_) vkDestroyPipelineLayout(device_, skyPipelineLayout_, nullptr);
    skyPipelineLayout_ = VK_NULL_HANDLE;
}
void VulkanRenderer::destroyInstObjects() { // null-safe, inst objects only (inst paths stay stored for lazy rebuild)
    instPipelineCreated_ = false;
    if (!device_) {
        instPipeline_ = VK_NULL_HANDLE;
        instPipelineLayout_ = VK_NULL_HANDLE;
        instBuffers_.clear();
        instMemories_.clear();
        instMapped_.clear();
        return;
    }
    if (instPipeline_) vkDestroyPipeline(device_, instPipeline_, nullptr);
    instPipeline_ = VK_NULL_HANDLE;
    if (instPipelineLayout_) vkDestroyPipelineLayout(device_, instPipelineLayout_, nullptr);
    instPipelineLayout_ = VK_NULL_HANDLE;
    for (std::size_t i = 0; i < instBuffers_.size(); ++i) {
        if (instBuffers_[i]) vkDestroyBuffer(device_, instBuffers_[i], nullptr);
        if (i < instMapped_.size() && instMapped_[i]) vkUnmapMemory(device_, instMemories_[i]);
        if (i < instMemories_.size() && instMemories_[i]) vkFreeMemory(device_, instMemories_[i], nullptr);
    }
    instBuffers_.clear();
    instMemories_.clear();
    instMapped_.clear();
}
void VulkanRenderer::destroyStudTexture() { // null-safe, stud texture/descriptor only (scene paths stay stored for lazy rebuild)
    studTextureReady_ = false;
    if (!device_) {
        studTextureImage_ = VK_NULL_HANDLE;
        studTextureMemory_ = VK_NULL_HANDLE;
        studTextureView_ = VK_NULL_HANDLE;
        studTextureSampler_ = VK_NULL_HANDLE;
        studDescriptorSetLayout_ = VK_NULL_HANDLE;
        studDescriptorPool_ = VK_NULL_HANDLE;
        studDescriptorSet_ = VK_NULL_HANDLE;
        return;
    }
    if (studDescriptorSet_) studDescriptorSet_ = VK_NULL_HANDLE; // sets die with their pool, no individual destroy
    if (studDescriptorPool_) vkDestroyDescriptorPool(device_, studDescriptorPool_, nullptr);
    studDescriptorPool_ = VK_NULL_HANDLE;
    if (studDescriptorSetLayout_) vkDestroyDescriptorSetLayout(device_, studDescriptorSetLayout_, nullptr);
    studDescriptorSetLayout_ = VK_NULL_HANDLE;
    if (studTextureSampler_) vkDestroySampler(device_, studTextureSampler_, nullptr);
    studTextureSampler_ = VK_NULL_HANDLE;
    if (studTextureView_) vkDestroyImageView(device_, studTextureView_, nullptr);
    studTextureView_ = VK_NULL_HANDLE;
    if (studTextureImage_) vkDestroyImage(device_, studTextureImage_, nullptr);
    studTextureImage_ = VK_NULL_HANDLE;
    if (studTextureMemory_) vkFreeMemory(device_, studTextureMemory_, nullptr);
    studTextureMemory_ = VK_NULL_HANDLE;
}
void VulkanRenderer::teardownScenePresent() {
    scenePipelineCreated_ = false;
    if (!device_) {
        destroySkyObjects();
        destroyInstObjects();
        shadow_.destroy(VK_NULL_HANDLE); // CLAIM #113: handle reset only (no device)
        materials_.destroy(VK_NULL_HANDLE); // CLAIM #117: handle reset only (no device)
        shapes_.destroy(VK_NULL_HANDLE); // CLAIM #119: handle reset only (no device)
        destroyStudTexture();
        sceneFramebuffers_.clear();
        scenePipeline_ = VK_NULL_HANDLE;
        scenePipelineLayout_ = VK_NULL_HANDLE;
        sceneRenderPass_ = VK_NULL_HANDLE;
        sceneDepthView_ = VK_NULL_HANDLE;
        sceneDepthImage_ = VK_NULL_HANDLE;
        sceneDepthMemory_ = VK_NULL_HANDLE;
        sceneVertexBuffer_ = VK_NULL_HANDLE;
        sceneIndexBuffer_ = VK_NULL_HANDLE;
        sceneVertexMemory_ = VK_NULL_HANDLE;
        sceneIndexMemory_ = VK_NULL_HANDLE;
        sceneVertexMapped_ = sceneIndexMapped_ = nullptr;
        sceneDepthFormat_ = VK_FORMAT_UNDEFINED;
        return;
    }
    vkDeviceWaitIdle(device_);
    destroySkyObjects();
    destroyInstObjects();
    if (scenePipeline_) vkDestroyPipeline(device_, scenePipeline_, nullptr);
    scenePipeline_ = VK_NULL_HANDLE;
    if (scenePipelineLayout_) vkDestroyPipelineLayout(device_, scenePipelineLayout_, nullptr);
    scenePipelineLayout_ = VK_NULL_HANDLE;
    shadow_.destroy(device_); // CLAIM #113: after both part pipeline layouts die (they reference the shadow set1 layout)
    materials_.destroy(device_); // CLAIM #117: after both pipeline layouts die (they reference the material set2 layout)
    destroyStudTexture(); // after both pipeline layouts die (they reference the stud set layout)
    for (auto h : sceneFramebuffers_) if (h) vkDestroyFramebuffer(device_, h, nullptr);
    sceneFramebuffers_.clear();
    if (sceneRenderPass_) vkDestroyRenderPass(device_, sceneRenderPass_, nullptr);
    sceneRenderPass_ = VK_NULL_HANDLE;
    if (sceneDepthView_) vkDestroyImageView(device_, sceneDepthView_, nullptr);
    sceneDepthView_ = VK_NULL_HANDLE;
    if (sceneDepthImage_) vkDestroyImage(device_, sceneDepthImage_, nullptr);
    sceneDepthImage_ = VK_NULL_HANDLE;
    if (sceneDepthMemory_) vkFreeMemory(device_, sceneDepthMemory_, nullptr);
    sceneDepthMemory_ = VK_NULL_HANDLE;
    sceneDepthFormat_ = VK_FORMAT_UNDEFINED;
    auto destroyHostBuffer = [this](VkBuffer& buffer, VkDeviceMemory& memory, void*& mapped) {
        if (buffer) vkDestroyBuffer(device_, buffer, nullptr);
        buffer = VK_NULL_HANDLE;
        if (mapped) vkUnmapMemory(device_, memory);
        mapped = nullptr;
        if (memory) vkFreeMemory(device_, memory, nullptr);
        memory = VK_NULL_HANDLE;
    };
    destroyHostBuffer(sceneVertexBuffer_, sceneVertexMemory_, sceneVertexMapped_);
    destroyHostBuffer(sceneIndexBuffer_, sceneIndexMemory_, sceneIndexMapped_);
    shapes_.destroy(device_); // CLAIM #119: per-shape buffers die with the scene geometry set (device idle waited above)
}
VkResult VulkanRenderer::createStudTexture() { // CLAIM #96: OLD Studs.png (sibling of scene .spv, else content/shared/textures) uploaded via staging; any PNG miss still yields a valid descriptor over 1x1 grey + procedural flag
    if (studTextureImage_ || studDescriptorSetLayout_) destroyStudTexture();
    if (!device_ || !physicalDevice_ || !commandPool_) return VK_ERROR_INITIALIZATION_FAILED;
    std::string siblingPath = "Studs.png";
    const std::size_t slashPos = sceneVertexSpvPath_.find_last_of("/\\");
    if (slashPos != std::string::npos) siblingPath = sceneVertexSpvPath_.substr(0, slashPos + 1) + "Studs.png";
    const char* candidates[3] = {siblingPath.c_str(), "content/shared/textures/Studs.png", "../content/shared/textures/Studs.png"};
    Assets::LoadedImage loaded{};
    bool haveTexture = false;
    std::string usedPath;
    for (const char* candidate : candidates) {
        if (Assets::loadImageRGBA8(candidate, loaded)) { haveTexture = true; usedPath = candidate; break; }
    }
    std::uint32_t width = 1;
    std::uint32_t height = 1;
    std::vector<std::uint8_t> pixels(4, 128); // 1x1 mid-grey fallback: sampled studs.r*2 ~= 1.0 neutral (flag stays procedural regardless)
    if (haveTexture) { width = loaded.width; height = loaded.height; pixels = loaded.rgba; }
    VkBuffer stagingBuffer = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    void* stagingMapped = nullptr;
    VkResult result = createHostBufferCube(device_, physicalDevice_, static_cast<VkDeviceSize>(pixels.size()), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, stagingBuffer, stagingMemory, stagingMapped);
    if (result == VK_SUCCESS) std::memcpy(stagingMapped, pixels.data(), pixels.size());
    if (result == VK_SUCCESS) {
        VkImageCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        info.imageType = VK_IMAGE_TYPE_2D; info.format = VK_FORMAT_R8G8B8A8_UNORM;
        info.extent = {width, height, 1};
        info.mipLevels = 1; info.arrayLayers = 1; info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL; info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE; info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        result = vkCreateImage(device_, &info, nullptr, &studTextureImage_);
        if (result == VK_SUCCESS) { VkMemoryRequirements req{}; vkGetImageMemoryRequirements(device_, studTextureImage_, &req); result = allocateMemory(device_, physicalDevice_, req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, studTextureMemory_); }
        if (result == VK_SUCCESS) result = vkBindImageMemory(device_, studTextureImage_, studTextureMemory_, 0);
        if (result == VK_SUCCESS) {
            VkImageViewCreateInfo view{}; view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            view.image = studTextureImage_; view.viewType = VK_IMAGE_VIEW_TYPE_2D; view.format = VK_FORMAT_R8G8B8A8_UNORM;
            view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            result = vkCreateImageView(device_, &view, nullptr, &studTextureView_);
        }
    }
    if (result == VK_SUCCESS) { // one-time upload submit (own fence, waited before return)
        VkCommandBufferAllocateInfo alloc{}; alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        alloc.commandPool = commandPool_; alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; alloc.commandBufferCount = 1;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        result = vkAllocateCommandBuffers(device_, &alloc, &cmd);
        VkFence fence = VK_NULL_HANDLE;
        if (result == VK_SUCCESS) { VkFenceCreateInfo fenceInfo{}; fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO; result = vkCreateFence(device_, &fenceInfo, nullptr, &fence); }
        if (result == VK_SUCCESS) { VkCommandBufferBeginInfo begin{}; begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO; begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT; result = vkBeginCommandBuffer(cmd, &begin); }
        if (result == VK_SUCCESS) {
            imageBarrier(cmd, studTextureImage_, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
            VkBufferImageCopy region{}; region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; region.imageExtent = {width, height, 1};
            vkCmdCopyBufferToImage(cmd, stagingBuffer, studTextureImage_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
            imageBarrier(cmd, studTextureImage_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
            result = vkEndCommandBuffer(cmd);
        }
        if (result == VK_SUCCESS) { VkSubmitInfo submit{}; submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO; submit.commandBufferCount = 1; submit.pCommandBuffers = &cmd; result = vkQueueSubmit(queue_, 1, &submit, fence); }
        if (result == VK_SUCCESS) result = vkWaitForFences(device_, 1, &fence, VK_TRUE, UINT64_MAX);
        if (fence) vkDestroyFence(device_, fence, nullptr);
        if (cmd) vkFreeCommandBuffers(device_, commandPool_, 1, &cmd);
    }
    if (result == VK_SUCCESS) { // repeat-linear sampler, no mipmaps in v1 (LINEAR min filter keeps level-0-only sampling complete)
        VkSamplerCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        info.magFilter = VK_FILTER_LINEAR; info.minFilter = VK_FILTER_LINEAR;
        info.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT; info.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT; info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        info.anisotropyEnable = VK_FALSE; info.maxAnisotropy = 1.0f;
        info.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
        info.unnormalizedCoordinates = VK_FALSE;
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST; info.mipLodBias = 0.0f; info.minLod = 0.0f; info.maxLod = 0.0f;
        result = vkCreateSampler(device_, &info, nullptr, &studTextureSampler_);
    }
    if (result == VK_SUCCESS) { // DXC separate descriptors: binding0 sampled image, binding1 sampler (spirv-dis verified)
        VkDescriptorSetLayoutBinding bindings[2]{};
        bindings[0] = {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        bindings[1] = {1, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        info.bindingCount = 2; info.pBindings = bindings;
        result = vkCreateDescriptorSetLayout(device_, &info, nullptr, &studDescriptorSetLayout_);
    }
    if (result == VK_SUCCESS) {
        VkDescriptorPoolSize sizes[2] = {{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1}, {VK_DESCRIPTOR_TYPE_SAMPLER, 1}};
        VkDescriptorPoolCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        info.maxSets = 1; info.poolSizeCount = 2; info.pPoolSizes = sizes;
        result = vkCreateDescriptorPool(device_, &info, nullptr, &studDescriptorPool_);
    }
    if (result == VK_SUCCESS) {
        VkDescriptorSetAllocateInfo alloc{}; alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        alloc.descriptorPool = studDescriptorPool_; alloc.descriptorSetCount = 1; alloc.pSetLayouts = &studDescriptorSetLayout_;
        result = vkAllocateDescriptorSets(device_, &alloc, &studDescriptorSet_);
    }
    if (result == VK_SUCCESS) {
        VkDescriptorImageInfo imageInfo{}; imageInfo.imageView = studTextureView_; imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkDescriptorImageInfo samplerInfo{}; samplerInfo.sampler = studTextureSampler_;
        VkWriteDescriptorSet writes[2]{};
        writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; writes[0].dstSet = studDescriptorSet_; writes[0].dstBinding = 0; writes[0].descriptorCount = 1; writes[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE; writes[0].pImageInfo = &imageInfo;
        writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; writes[1].dstSet = studDescriptorSet_; writes[1].dstBinding = 1; writes[1].descriptorCount = 1; writes[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER; writes[1].pImageInfo = &samplerInfo;
        vkUpdateDescriptorSets(device_, 2, writes, 0, nullptr);
    }
    if (stagingBuffer) vkDestroyBuffer(device_, stagingBuffer, nullptr);
    if (stagingMapped) vkUnmapMemory(device_, stagingMemory);
    if (stagingMemory) vkFreeMemory(device_, stagingMemory, nullptr);
    if (result != VK_SUCCESS) { destroyStudTexture(); return result; }
    studTextureReady_ = haveTexture;
    if (haveTexture) std::fprintf(stderr, "vera-tex: Studs.png %ux%u from %s (texture studs on)\n", width, height, usedPath.c_str());
    else std::fprintf(stderr, "vera-tex: Studs.png not found (tried sibling of %s); procedural studs fallback\n", sceneVertexSpvPath_.c_str());
    return VK_SUCCESS;
}
VkResult VulkanRenderer::createSkyPipeline(const char* vertexSpvPath, const char* fragmentSpvPath) { // empty vertex input, depth ALWAYS + no write (drawn first into the cleared frame)
    if (skyPipelineCreated_) destroySkyObjects();
    if (!vertexSpvPath || !fragmentSpvPath || !device_ || !sceneRenderPass_ || !swapchainExtent_.width || !swapchainExtent_.height) return VK_ERROR_INITIALIZATION_FAILED;
    std::vector<std::uint32_t> vertexCode;
    std::vector<std::uint32_t> fragmentCode;
    if (!readSpirvCube(vertexSpvPath, vertexCode) || !readSpirvCube(fragmentSpvPath, fragmentCode)) return VK_ERROR_INITIALIZATION_FAILED;
    VkShaderModule vertexModule = VK_NULL_HANDLE;
    VkShaderModule fragmentModule = VK_NULL_HANDLE;
    VkResult result = createShaderModuleCube(device_, vertexCode, vertexModule);
    if (result == VK_SUCCESS) result = createShaderModuleCube(device_, fragmentCode, fragmentModule);
    if (result == VK_SUCCESS) { // CLAIM #102: faces are looked up beside the sky .spv (siblingDir), else the prod content roots (VulkanSky::create logs + dummy-cubes on a miss)
        std::string siblingDir;
        const std::size_t slashPos = std::string(vertexSpvPath).find_last_of("/\\");
        if (slashPos != std::string::npos) siblingDir = std::string(vertexSpvPath).substr(0, slashPos + 1);
        result = skyCube_.create(device_, physicalDevice_, queue_, commandPool_, siblingDir);
    }
    if (result == VK_SUCCESS) {
        VkPushConstantRange pushRange{}; pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT; pushRange.offset = 0; pushRange.size = static_cast<std::uint32_t>(sizeof(SkyPush));
        VkDescriptorSetLayout skyLayout = skyCube_.descriptorSetLayout(); // CLAIM #102: set0 = cube sampled image + sampler (the wave-9 PS ignores this layout legally)
        VkPipelineLayoutCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        info.setLayoutCount = 1; info.pSetLayouts = &skyLayout;
        info.pushConstantRangeCount = 1; info.pPushConstantRanges = &pushRange;
        result = vkCreatePipelineLayout(device_, &info, nullptr, &skyPipelineLayout_);
    }
    if (result == VK_SUCCESS) {
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT; stages[0].module = vertexModule; stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; stages[1].module = fragmentModule; stages[1].pName = "main";
        VkPipelineVertexInputStateCreateInfo vertexInput{}; vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        VkPipelineInputAssemblyStateCreateInfo inputAssembly{}; inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; inputAssembly.primitiveRestartEnable = VK_FALSE;
        VkViewport viewport{}; viewport.width = static_cast<float>(swapchainExtent_.width); viewport.height = static_cast<float>(swapchainExtent_.height); viewport.maxDepth = 1.0f;
        VkRect2D scissor{}; scissor.extent = swapchainExtent_;
        VkPipelineViewportStateCreateInfo viewportState{}; viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewportState.viewportCount = 1; viewportState.pViewports = &viewport;
        viewportState.scissorCount = 1; viewportState.pScissors = &scissor;
        VkPipelineRasterizationStateCreateInfo rasterizer{}; rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rasterizer.depthClampEnable = VK_FALSE; rasterizer.rasterizerDiscardEnable = VK_FALSE;
        rasterizer.polygonMode = VK_POLYGON_MODE_FILL; rasterizer.cullMode = VK_CULL_MODE_NONE;
        rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rasterizer.depthBiasEnable = VK_FALSE; rasterizer.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo multisample{}; multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo depthStencil{}; depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depthStencil.depthTestEnable = VK_TRUE; depthStencil.depthWriteEnable = VK_FALSE;
        depthStencil.depthCompareOp = VK_COMPARE_OP_ALWAYS; depthStencil.depthBoundsTestEnable = VK_FALSE;
        depthStencil.stencilTestEnable = VK_FALSE;
        VkPipelineColorBlendAttachmentState blendAttachment{};
        blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        blendAttachment.blendEnable = VK_FALSE;
        VkPipelineColorBlendStateCreateInfo blendState{}; blendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        blendState.attachmentCount = 1; blendState.pAttachments = &blendAttachment;
        const VkDynamicState dynamicStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamicState{}; dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamicState.dynamicStateCount = 2; dynamicState.pDynamicStates = dynamicStates;
        VkGraphicsPipelineCreateInfo pipelineInfo{}; pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipelineInfo.stageCount = 2; pipelineInfo.pStages = stages;
        pipelineInfo.pVertexInputState = &vertexInput; pipelineInfo.pInputAssemblyState = &inputAssembly;
        pipelineInfo.pViewportState = &viewportState; pipelineInfo.pRasterizationState = &rasterizer;
        pipelineInfo.pMultisampleState = &multisample; pipelineInfo.pDepthStencilState = &depthStencil;
        pipelineInfo.pColorBlendState = &blendState; pipelineInfo.pDynamicState = &dynamicState;
        pipelineInfo.layout = skyPipelineLayout_; pipelineInfo.renderPass = sceneRenderPass_; pipelineInfo.subpass = 0;
        result = vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &skyPipeline_);
    }
    if (vertexModule) vkDestroyShaderModule(device_, vertexModule, nullptr);
    if (fragmentModule) vkDestroyShaderModule(device_, fragmentModule, nullptr);
    if (result != VK_SUCCESS) { destroySkyObjects(); return result; }
    skyPipelineCreated_ = true;
    return VK_SUCCESS;
}
VkResult VulkanRenderer::createInstPipeline(const char* vertexSpvPath, const char* fragmentSpvPath) { // binding1 instanced attributes (stride 96B = SceneInstance); chosen over SSBO+SV_InstanceID: core 1.0 vertex-rate path, no descriptor set lifecycle needed
    if (instPipelineCreated_) destroyInstObjects();
    if (!vertexSpvPath || !fragmentSpvPath || !device_ || !sceneRenderPass_ || !swapchainExtent_.width || !swapchainExtent_.height) return VK_ERROR_INITIALIZATION_FAILED;
    std::vector<std::uint32_t> vertexCode;
    std::vector<std::uint32_t> fragmentCode;
    if (!readSpirvCube(vertexSpvPath, vertexCode) || !readSpirvCube(fragmentSpvPath, fragmentCode)) return VK_ERROR_INITIALIZATION_FAILED;
    VkShaderModule vertexModule = VK_NULL_HANDLE;
    VkShaderModule fragmentModule = VK_NULL_HANDLE;
    VkResult result = createShaderModuleCube(device_, vertexCode, vertexModule);
    if (result == VK_SUCCESS) result = createShaderModuleCube(device_, fragmentCode, fragmentModule);
    if (result == VK_SUCCESS) {
        instBuffers_.assign(kFramesInFlight, VK_NULL_HANDLE);
        instMemories_.assign(kFramesInFlight, VK_NULL_HANDLE);
        instMapped_.assign(kFramesInFlight, nullptr);
        const VkDeviceSize instBytes = static_cast<VkDeviceSize>(kMaxSceneParts) * sizeof(SceneInstance);
        for (std::uint32_t slot = 0; slot < kFramesInFlight && result == VK_SUCCESS; ++slot)
            result = createHostBufferCube(device_, physicalDevice_, instBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, instBuffers_[slot], instMemories_[slot], instMapped_[slot]);
    }
    if (result == VK_SUCCESS) {
        VkPushConstantRange pushRange{}; pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT; pushRange.offset = 0; pushRange.size = static_cast<std::uint32_t>(sizeof(InstPush));
        VkDescriptorSetLayout setLayouts[3] = {studDescriptorSetLayout_, shadow_.descriptorSetLayout(), materials_.descriptorSetLayout()}; // CLAIM #113 set0 stud + set1 shadow (dynamic UBO lives there; push is 192B here but the UBO contract is shared with the 256B-full scene push); CLAIM #117 set2 material diffuse array
        VkPipelineLayoutCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        info.setLayoutCount = setLayouts[2] ? 3 : (setLayouts[1] ? 2 : 1); info.pSetLayouts = setLayouts;
        info.pushConstantRangeCount = 1; info.pPushConstantRanges = &pushRange;
        result = vkCreatePipelineLayout(device_, &info, nullptr, &instPipelineLayout_);
    }
    if (result == VK_SUCCESS) {
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT; stages[0].module = vertexModule; stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; stages[1].module = fragmentModule; stages[1].pName = "main";
        VkVertexInputBindingDescription bindings[2]{};
        bindings[0] = {0, sizeof(SceneVertex), VK_VERTEX_INPUT_RATE_VERTEX};
        bindings[1] = {1, static_cast<std::uint32_t>(sizeof(SceneInstance)), VK_VERTEX_INPUT_RATE_INSTANCE};
        VkVertexInputAttributeDescription attributes[8]{};
        attributes[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};                    // pos loc0 binding0 @0
        attributes[1] = {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12};                   // normal loc1 binding0 @12
        attributes[2] = {2, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0};                 // model col0 loc2 binding1 @0
        attributes[3] = {3, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 16};                // model col1 loc3 binding1 @16
        attributes[4] = {4, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 32};                // model col2 loc4 binding1 @32
        attributes[5] = {5, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 48};                // model col3 loc5 binding1 @48
        attributes[6] = {6, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 64};                // colour loc6 binding1 @64
        attributes[7] = {7, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 80};                // params loc7 binding1 @80
        VkPipelineVertexInputStateCreateInfo vertexInput{}; vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vertexInput.vertexBindingDescriptionCount = 2; vertexInput.pVertexBindingDescriptions = bindings;
        vertexInput.vertexAttributeDescriptionCount = 8; vertexInput.pVertexAttributeDescriptions = attributes;
        VkPipelineInputAssemblyStateCreateInfo inputAssembly{}; inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; inputAssembly.primitiveRestartEnable = VK_FALSE;
        VkViewport viewport{}; viewport.width = static_cast<float>(swapchainExtent_.width); viewport.height = static_cast<float>(swapchainExtent_.height); viewport.maxDepth = 1.0f;
        VkRect2D scissor{}; scissor.extent = swapchainExtent_;
        VkPipelineViewportStateCreateInfo viewportState{}; viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewportState.viewportCount = 1; viewportState.pViewports = &viewport;
        viewportState.scissorCount = 1; viewportState.pScissors = &scissor;
        VkPipelineRasterizationStateCreateInfo rasterizer{}; rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rasterizer.depthClampEnable = VK_FALSE; rasterizer.rasterizerDiscardEnable = VK_FALSE;
        rasterizer.polygonMode = VK_POLYGON_MODE_FILL; rasterizer.cullMode = VK_CULL_MODE_NONE;
        rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rasterizer.depthBiasEnable = VK_TRUE; rasterizer.depthBiasConstantFactor = -1.0f; rasterizer.depthBiasSlopeFactor = 0.0f; rasterizer.lineWidth = 1.0f; // depth bias -1 pulls fragments toward camera: kills coplanar z-fight where parts embed into the plate (CLAIM #94)
        VkPipelineMultisampleStateCreateInfo multisample{}; multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo depthStencil{}; depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depthStencil.depthTestEnable = VK_TRUE; depthStencil.depthWriteEnable = VK_TRUE;
        depthStencil.depthCompareOp = VK_COMPARE_OP_LESS; depthStencil.depthBoundsTestEnable = VK_FALSE;
        depthStencil.stencilTestEnable = VK_FALSE;
        VkPipelineColorBlendAttachmentState blendAttachment{};
        blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        blendAttachment.blendEnable = VK_FALSE;
        VkPipelineColorBlendStateCreateInfo blendState{}; blendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        blendState.attachmentCount = 1; blendState.pAttachments = &blendAttachment;
        const VkDynamicState dynamicStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamicState{}; dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamicState.dynamicStateCount = 2; dynamicState.pDynamicStates = dynamicStates;
        VkGraphicsPipelineCreateInfo pipelineInfo{}; pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipelineInfo.stageCount = 2; pipelineInfo.pStages = stages;
        pipelineInfo.pVertexInputState = &vertexInput; pipelineInfo.pInputAssemblyState = &inputAssembly;
        pipelineInfo.pViewportState = &viewportState; pipelineInfo.pRasterizationState = &rasterizer;
        pipelineInfo.pMultisampleState = &multisample; pipelineInfo.pDepthStencilState = &depthStencil;
        pipelineInfo.pColorBlendState = &blendState; pipelineInfo.pDynamicState = &dynamicState;
        pipelineInfo.layout = instPipelineLayout_; pipelineInfo.renderPass = sceneRenderPass_; pipelineInfo.subpass = 0;
        result = vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &instPipeline_);
    }
    if (vertexModule) vkDestroyShaderModule(device_, vertexModule, nullptr);
    if (fragmentModule) vkDestroyShaderModule(device_, fragmentModule, nullptr);
    if (result != VK_SUCCESS) { destroyInstObjects(); return result; }
    instPipelineCreated_ = true;
    return VK_SUCCESS;
}
VkResult VulkanRenderer::createScenePresentPipeline(const char* vertexSpvPath, const char* fragmentSpvPath) {
    if (!vertexSpvPath || !fragmentSpvPath || !*vertexSpvPath || !*fragmentSpvPath) return VK_ERROR_INITIALIZATION_FAILED;
    const bool samePaths = sceneVertexSpvPath_ == vertexSpvPath && sceneFragmentSpvPath_ == fragmentSpvPath;
    if (scenePipelineCreated_ && samePaths) return VK_SUCCESS;
    if (scenePipelineCreated_) teardownScenePresent();
    sceneVertexSpvPath_ = vertexSpvPath;
    sceneFragmentSpvPath_ = fragmentSpvPath;
    skyVertexSpvPath_ = deriveSpvPath(sceneVertexSpvPath_, "scene_vs", "sky_vs"); // wave-9: sibling derivation keeps createScenePresentPipeline's signature unchanged
    skyFragmentSpvPath_ = deriveSpvPath(sceneFragmentSpvPath_, "scene_ps", "sky_ps");
    sceneInstVertexSpvPath_ = deriveSpvPath(sceneVertexSpvPath_, "scene_vs", "scene_inst_vs");
    sceneInstFragmentSpvPath_ = deriveSpvPath(sceneFragmentSpvPath_, "scene_ps", "scene_inst_ps");
    std::vector<std::uint32_t> vertexCode;
    std::vector<std::uint32_t> fragmentCode;
    if (!readSpirvCube(vertexSpvPath, vertexCode) || !readSpirvCube(fragmentSpvPath, fragmentCode)) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult result = createSwapchain();
    if (result != VK_SUCCESS) return result;
    if (!device_ || !swapchain_ || swapchainImageViews_.empty() || !swapchainExtent_.width || !swapchainExtent_.height) return VK_ERROR_INITIALIZATION_FAILED;
    VkPhysicalDeviceProperties physProps{}; vkGetPhysicalDeviceProperties(physicalDevice_, &physProps);
    if (physProps.limits.maxPushConstantsSize < sizeof(ScenePush)) return VK_ERROR_INITIALIZATION_FAILED; // 256B push needs device support (CLAIM #111; fogColor appended last, FogParams.z/w in sunDir.w/camPos.w)
    const VkFormat depthCandidates[] = {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT};
    for (VkFormat want : depthCandidates) {
        VkFormatProperties props{}; vkGetPhysicalDeviceFormatProperties(physicalDevice_, want, &props);
        if ((props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0) { sceneDepthFormat_ = want; break; }
    }
    if (sceneDepthFormat_ == VK_FORMAT_UNDEFINED) return VK_ERROR_INITIALIZATION_FAILED;
    VkShaderModule vertexModule = VK_NULL_HANDLE;
    VkShaderModule fragmentModule = VK_NULL_HANDLE;
    result = createShaderModuleCube(device_, vertexCode, vertexModule);
    if (result == VK_SUCCESS) result = createShaderModuleCube(device_, fragmentCode, fragmentModule);
    if (result == VK_SUCCESS) {
        VkImageAspectFlags depthAspect = sceneDepthFormat_ == VK_FORMAT_D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT
            : VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
        VkImageCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        info.imageType = VK_IMAGE_TYPE_2D; info.format = sceneDepthFormat_;
        info.extent = {swapchainExtent_.width, swapchainExtent_.height, 1};
        info.mipLevels = 1; info.arrayLayers = 1; info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL; info.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE; info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        result = vkCreateImage(device_, &info, nullptr, &sceneDepthImage_);
        if (result == VK_SUCCESS) { VkMemoryRequirements req{}; vkGetImageMemoryRequirements(device_, sceneDepthImage_, &req); result = allocateMemory(device_, physicalDevice_, req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, sceneDepthMemory_); }
        if (result == VK_SUCCESS) result = vkBindImageMemory(device_, sceneDepthImage_, sceneDepthMemory_, 0);
        if (result == VK_SUCCESS) {
            VkImageViewCreateInfo view{}; view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            view.image = sceneDepthImage_; view.viewType = VK_IMAGE_VIEW_TYPE_2D; view.format = sceneDepthFormat_;
            view.subresourceRange = {depthAspect, 0, 1, 0, 1};
            result = vkCreateImageView(device_, &view, nullptr, &sceneDepthView_);
        }
    }
    if (result == VK_SUCCESS) {
        VkAttachmentDescription attachments[2]{};
        attachments[0].format = swapchainFormat_;
        attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        attachments[1].format = sceneDepthFormat_;
        attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference depthRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{}; sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1; sub.pColorAttachments = &colorRef; sub.pDepthStencilAttachment = &depthRef;
        VkSubpassDependency deps[2]{};
        deps[0] = {VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_DEPENDENCY_BY_REGION_BIT};
        deps[1] = {0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_DEPENDENCY_BY_REGION_BIT};
        VkRenderPassCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        info.attachmentCount = 2; info.pAttachments = attachments; info.subpassCount = 1; info.pSubpasses = &sub;
        info.dependencyCount = 2; info.pDependencies = deps;
        result = vkCreateRenderPass(device_, &info, nullptr, &sceneRenderPass_);
    }
    if (result == VK_SUCCESS) {
        sceneFramebuffers_.resize(swapchainImageViews_.size());
        for (std::size_t i = 0; i < swapchainImageViews_.size() && result == VK_SUCCESS; ++i) {
            VkImageView views[2] = {swapchainImageViews_[i], sceneDepthView_};
            VkFramebufferCreateInfo fb{}; fb.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            fb.renderPass = sceneRenderPass_; fb.attachmentCount = 2; fb.pAttachments = views;
            fb.width = swapchainExtent_.width; fb.height = swapchainExtent_.height; fb.layers = 1;
            result = vkCreateFramebuffer(device_, &fb, nullptr, &sceneFramebuffers_[i]);
        }
    }
    if (result == VK_SUCCESS) result = createHostBufferCube(device_, physicalDevice_, sizeof(kSceneVertices), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, sceneVertexBuffer_, sceneVertexMemory_, sceneVertexMapped_);
    if (result == VK_SUCCESS) {
        std::memcpy(sceneVertexMapped_, kSceneVertices, sizeof(kSceneVertices));
        result = createHostBufferCube(device_, physicalDevice_, sizeof(kCubePresentIndices), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, sceneIndexBuffer_, sceneIndexMemory_, sceneIndexMapped_);
    }
    if (result == VK_SUCCESS) {
        std::memcpy(sceneIndexMapped_, kCubePresentIndices, sizeof(kCubePresentIndices));
    }
    if (result == VK_SUCCESS) result = shapes_.create(device_, physicalDevice_); // CLAIM #119: per-shape Block/Ball/Cylinder/Wedge/CornerWedge buffers (same pos+normal stride as the cube above; instanced draws bind per shape group, no new pipeline)
    if (result == VK_SUCCESS) result = createStudTexture(); // CLAIM #96: must precede both part pipeline layouts (they embed the stud set layout)
    if (result == VK_SUCCESS) { // CLAIM #117: material array (set2) must also precede both part pipeline layouts; hint = scene .spv sibling dir (first diffuse search root)
        std::string hintDir;
        const std::size_t slashPos = sceneVertexSpvPath_.find_last_of("/\\");
        if (slashPos != std::string::npos) hintDir = sceneVertexSpvPath_.substr(0, slashPos + 1);
        result = materials_.create(device_, physicalDevice_, queue_, commandPool_, hintDir);
    }
    if (result == VK_SUCCESS) { // CLAIM #113: shadow resources + depth pipelines (best-effort pipelines inside); must precede both part pipeline layouts (they embed the set1 layout). Paths are sibling derivations like sky/inst.
        const std::string shadowInstVsPath = deriveSpvPath(sceneInstVertexSpvPath_, "scene_inst_vs", "shadow_inst_vs");
        const std::string shadowLegacyVsPath = deriveSpvPath(sceneVertexSpvPath_, "scene_vs", "shadow_vs");
        const std::string shadowPsPath = deriveSpvPath(sceneFragmentSpvPath_, "scene_ps", "shadow_ps");
        result = shadow_.create(device_, physicalDevice_, queue_, commandPool_, kFramesInFlight, shadowInstVsPath.c_str(), shadowLegacyVsPath.c_str(), shadowPsPath.c_str());
    }
    if (result == VK_SUCCESS) {
        VkPushConstantRange pushRange{}; pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT; pushRange.offset = 0; pushRange.size = static_cast<std::uint32_t>(sizeof(ScenePush));
        VkDescriptorSetLayout setLayouts[3] = {studDescriptorSetLayout_, shadow_.descriptorSetLayout(), materials_.descriptorSetLayout()}; // CLAIM #113 set0 stud + set1 shadow (lightVP dynamic UBO - push 256B FULL); CLAIM #117 set2 material diffuse array
        VkPipelineLayoutCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        info.setLayoutCount = setLayouts[2] ? 3 : (setLayouts[1] ? 2 : 1); info.pSetLayouts = setLayouts;
        info.pushConstantRangeCount = 1; info.pPushConstantRanges = &pushRange;
        result = vkCreatePipelineLayout(device_, &info, nullptr, &scenePipelineLayout_);
    }
    if (result == VK_SUCCESS) {
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT; stages[0].module = vertexModule; stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; stages[1].module = fragmentModule; stages[1].pName = "main";
        VkVertexInputBindingDescription bindingDesc{}; bindingDesc.binding = 0;
        bindingDesc.stride = sizeof(SceneVertex); bindingDesc.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        VkVertexInputAttributeDescription attributes[2]{};
        attributes[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}; attributes[1] = {2, 0, VK_FORMAT_R32G32B32_SFLOAT, 12}; // pos loc0 @0, normal loc2 @12 (wave-8)
        VkPipelineVertexInputStateCreateInfo vertexInput{}; vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vertexInput.vertexBindingDescriptionCount = 1; vertexInput.pVertexBindingDescriptions = &bindingDesc;
        vertexInput.vertexAttributeDescriptionCount = 2; vertexInput.pVertexAttributeDescriptions = attributes;
        VkPipelineInputAssemblyStateCreateInfo inputAssembly{}; inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; inputAssembly.primitiveRestartEnable = VK_FALSE;
        VkViewport viewport{}; viewport.width = static_cast<float>(swapchainExtent_.width); viewport.height = static_cast<float>(swapchainExtent_.height); viewport.maxDepth = 1.0f;
        VkRect2D scissor{}; scissor.extent = swapchainExtent_;
        VkPipelineViewportStateCreateInfo viewportState{}; viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewportState.viewportCount = 1; viewportState.pViewports = &viewport;
        viewportState.scissorCount = 1; viewportState.pScissors = &scissor;
        VkPipelineRasterizationStateCreateInfo rasterizer{}; rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rasterizer.depthClampEnable = VK_FALSE; rasterizer.rasterizerDiscardEnable = VK_FALSE;
        rasterizer.polygonMode = VK_POLYGON_MODE_FILL; rasterizer.cullMode = VK_CULL_MODE_NONE;
        rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rasterizer.depthBiasEnable = VK_TRUE; rasterizer.depthBiasConstantFactor = -1.0f; rasterizer.depthBiasSlopeFactor = 0.0f; rasterizer.lineWidth = 1.0f; // depth bias -1 pulls fragments toward camera: kills coplanar z-fight where parts embed into the plate (CLAIM #94)
        VkPipelineMultisampleStateCreateInfo multisample{}; multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo depthStencil{}; depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depthStencil.depthTestEnable = VK_TRUE; depthStencil.depthWriteEnable = VK_TRUE;
        depthStencil.depthCompareOp = VK_COMPARE_OP_LESS; depthStencil.depthBoundsTestEnable = VK_FALSE;
        depthStencil.stencilTestEnable = VK_FALSE;
        VkPipelineColorBlendAttachmentState blendAttachment{};
        blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        blendAttachment.blendEnable = VK_FALSE;
        VkPipelineColorBlendStateCreateInfo blendState{}; blendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        blendState.attachmentCount = 1; blendState.pAttachments = &blendAttachment;
        const VkDynamicState dynamicStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamicState{}; dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamicState.dynamicStateCount = 2; dynamicState.pDynamicStates = dynamicStates;
        VkGraphicsPipelineCreateInfo pipelineInfo{}; pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipelineInfo.stageCount = 2; pipelineInfo.pStages = stages;
        pipelineInfo.pVertexInputState = &vertexInput; pipelineInfo.pInputAssemblyState = &inputAssembly;
        pipelineInfo.pViewportState = &viewportState; pipelineInfo.pRasterizationState = &rasterizer;
        pipelineInfo.pMultisampleState = &multisample; pipelineInfo.pDepthStencilState = &depthStencil;
        pipelineInfo.pColorBlendState = &blendState; pipelineInfo.pDynamicState = &dynamicState;
        pipelineInfo.layout = scenePipelineLayout_; pipelineInfo.renderPass = sceneRenderPass_; pipelineInfo.subpass = 0;
        result = vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &scenePipeline_);
    }
    if (vertexModule) vkDestroyShaderModule(device_, vertexModule, nullptr);
    if (fragmentModule) vkDestroyShaderModule(device_, fragmentModule, nullptr);
    if (result != VK_SUCCESS) { teardownScenePresent(); return result; }
    scenePipelineCreated_ = true;
    if (!skyVertexSpvPath_.empty() && !skyFragmentSpvPath_.empty()) { // wave-9 sky is best-effort: missing .spv keeps the flat clear, scene still renders
        const VkResult skyResult = createSkyPipeline(skyVertexSpvPath_.c_str(), skyFragmentSpvPath_.c_str());
        if (skyResult != VK_SUCCESS) std::fprintf(stderr, "vera-sky: sky pipeline unavailable (%d) from %s; rendering without sky pass\n", static_cast<int>(skyResult), skyVertexSpvPath_.c_str());
    } else {
        std::fprintf(stderr, "vera-sky: no sky .spv path derivable from scene paths; rendering without sky pass\n");
    }
    if (!sceneInstVertexSpvPath_.empty() && !sceneInstFragmentSpvPath_.empty()) { // wave-9 instanced pipeline is best-effort here: missing .spv keeps the legacy push draw for Workspace
        const VkResult instResult = createInstPipeline(sceneInstVertexSpvPath_.c_str(), sceneInstFragmentSpvPath_.c_str());
        if (instResult != VK_SUCCESS) std::fprintf(stderr, "vera-inst: instanced pipeline unavailable (%d) from %s; Workspace falls back to per-part push draw\n", static_cast<int>(instResult), sceneInstVertexSpvPath_.c_str());
    }
    return VK_SUCCESS;
}
void VulkanRenderer::setSceneCamera(const float eye[3], const float target[3], float fovYDeg) { // null arrays ignored, fov stored as given
    if (eye) std::memcpy(sceneCameraEye_, eye, sizeof(sceneCameraEye_));
    if (target) std::memcpy(sceneCameraTarget_, target, sizeof(sceneCameraTarget_));
    sceneCameraFovYDeg_ = fovYDeg;
}
void VulkanRenderer::getSceneCamera(float eye[3], float target[3], float* outFovYDeg) const { // null outs ignored
    if (eye) std::memcpy(eye, sceneCameraEye_, sizeof(sceneCameraEye_));
    if (target) std::memcpy(target, sceneCameraTarget_, sizeof(sceneCameraTarget_));
    if (outFovYDeg) *outFovYDeg = sceneCameraFovYDeg_;
}
void VulkanRenderer::setLightingProps(const LightingProps& props) { lightingProps_ = props; } // stored R2 props, used by the next scene/sky frames
LightingProps VulkanRenderer::getLightingProps() const { return lightingProps_; } // stored props (fixture overrides are per-frame only, not written back)
void VulkanRenderer::setLightingClockTime(float clockTimeHours) { lightingProps_.clockTime = clockTimeHours; } // wraps in computeSun
float VulkanRenderer::getLightingClockTime() const { return lightingProps_.clockTime; } // stored hours as set (unwrapped)
void VulkanRenderer::setFog(float fogBegin, float fogEnd, const float fogColor[3]) { // CLAIM #111: stored pattern like setLightingClockTime; raw values (old Lighting fog setters store as given, no clamp); Core packFog runs per frame
    lightingProps_.fogBegin = fogBegin; lightingProps_.fogEnd = fogEnd;
    for (int c = 0; c < 3; ++c) lightingProps_.fogColor[c] = fogColor ? fogColor[c] : 0.75f;
}
void VulkanRenderer::setGlobalShadows(bool enabled) { lightingProps_.globalShadows = enabled; } // CLAIM #113: stored pattern like setFog; old default false (Lighting.cpp:67), proof/test enables explicitly
bool VulkanRenderer::getGlobalShadows() const { return lightingProps_.globalShadows; }
SunSolution VulkanRenderer::getSunSolution() const { return computeSun(lightingProps_); } // stored-props solution; no fixture (needs a Workspace parent)
LightingProps VulkanRenderer::resolveLightingProps(const Runtime::Workspace* workspace) const { // fixture precedence: a Lighting sibling of workspace (its parent DataModel) overrides stored props per-present-property
    LightingProps props = lightingProps_;
    if (!workspace || !workspace->parent()) return props;
    const Runtime::Instance* lighting = workspace->parent()->findFirstChildOfClass("Lighting");
    if (!lighting) return props;
    if (lighting->hasProperty("ClockTime")) props.clockTime = static_cast<float>(lighting->getNumber("ClockTime", props.clockTime));
    if (lighting->hasProperty("Brightness")) props.brightness = static_cast<float>(lighting->getNumber("Brightness", props.brightness));
    if (lighting->hasProperty("GeographicLatitude")) props.geographicLatitude = static_cast<float>(lighting->getNumber("GeographicLatitude", props.geographicLatitude));
    if (lighting->hasProperty("ColorShift_Top")) { const Runtime::Color3 c = lighting->getColor("ColorShift_Top", {}); props.colorShiftTop[0] = c.r; props.colorShiftTop[1] = c.g; props.colorShiftTop[2] = c.b; }
    if (lighting->hasProperty("ColorShift_Bottom")) { const Runtime::Color3 c = lighting->getColor("ColorShift_Bottom", {}); props.colorShiftBottom[0] = c.r; props.colorShiftBottom[1] = c.g; props.colorShiftBottom[2] = c.b; }
    if (lighting->hasProperty("FogStart")) props.fogBegin = static_cast<float>(lighting->getNumber("FogStart", props.fogBegin)); // CLAIM #111: old Lighting fog props (Lighting.cpp desc_FogStart/FogEnd/FogColor)
    if (lighting->hasProperty("FogEnd")) props.fogEnd = static_cast<float>(lighting->getNumber("FogEnd", props.fogEnd));
    if (lighting->hasProperty("FogColor")) { const Runtime::Color3 c = lighting->getColor("FogColor", {}); props.fogColor[0] = c.r; props.fogColor[1] = c.g; props.fogColor[2] = c.b; }
    if (lighting->hasProperty("GlobalShadows")) props.globalShadows = lighting->getBool("GlobalShadows", props.globalShadows); // CLAIM #113: old Lighting GlobalShadows bool overlay (same per-property pattern as fog)
    return props;
}
VkResult VulkanRenderer::renderSceneCoreImpl(const float clearColor[4], std::uint8_t* outCenterRGBA, std::uint8_t* outFullRGBA, const SceneInstance* instances, std::uint32_t instanceCount, const Runtime::Workspace* workspace, const LightingProps& lightingProps) { // workspace==nullptr selects instanced mode (instances may be null only when count==0), else legacy per-part push mode; lightingProps fixture-resolved by caller (CLAIM #106)
    if (!clearColor) return VK_ERROR_INITIALIZATION_FAILED;
    const bool useInstances = workspace == nullptr;
    if (useInstances && instanceCount > 0 && !instances) return VK_ERROR_INITIALIZATION_FAILED;
    if (!swapchain_) { VkResult created = createSwapchain(); if (created != VK_SUCCESS) return created; }
    if (!scenePipelineCreated_) {
        if (sceneVertexSpvPath_.empty() || sceneFragmentSpvPath_.empty()) return VK_ERROR_INITIALIZATION_FAILED; // lazy rebuild needs only stored paths; teardown nulled the mappings it recreates
        VkResult created = createScenePresentPipeline(sceneVertexSpvPath_.c_str(), sceneFragmentSpvPath_.c_str());
        if (created != VK_SUCCESS) return created;
    }
    if (useInstances && !instPipelineCreated_) return VK_ERROR_INITIALIZATION_FAILED; // direct instanced callers fail loud; the push fallback exists only for the Workspace path (wrapper chooses it)
    if (!swapchain_ || !scenePipeline_ || sceneFramebuffers_.size() != swapchainImages_.size()) return VK_ERROR_INITIALIZATION_FAILED;
    std::vector<Runtime::Instance*> parts;
    std::size_t partCount = 0;
    if (useInstances) {
        partCount = instanceCount;
        if (partCount > kMaxSceneParts) { // loud clamp, never upload past the per-slot instance buffer
            std::fprintf(stderr, "vera-inst: %u instances exceeds cap %u, clamping\n", instanceCount, kMaxSceneParts);
            partCount = kMaxSceneParts;
        }
        if (instBuffers_.size() != kFramesInFlight || instMapped_.size() != kFramesInFlight) return VK_ERROR_INITIALIZATION_FAILED;
    } else {
        parts = workspace->parts();
        partCount = parts.size();
        if (partCount > kMaxSceneParts) { // loud clamp, never silently draw past the cap
            std::fprintf(stderr, "vera-scene: %zu parts exceeds cap %u, clamping\n", partCount, kMaxSceneParts);
            partCount = kMaxSceneParts;
        }
    }
    if (useInstances && materials_.ready()) { // CLAIM #117: lazily upload diffuse layers this frame samples (before fence wait/acquire/record; own waited submit, queue-ordered after any in-flight frame)
        bool wanted[kMaterialLayerCount] = {};
        for (std::size_t i = 0; i < partCount; ++i) {
            const float* p = instances[i].params;
            if (p[0] == 0.0f && p[1] == 0.0f && p[2] == 0.0f && p[3] == 0.0f) continue; // pre-R5 all-zero sentinel samples the white layer, nothing to load
            int layer = static_cast<int>(p[2] + 0.5f);
            if (layer < 0) layer = 0;
            if (layer >= kMaterialLayerCount) layer = kMaterialWhiteLayer;
            wanted[layer] = true;
        }
        for (int layer = 0; layer < kMaterialLayerCount; ++layer) {
            if (!wanted[layer]) continue;
            const VkResult ensureResult = materials_.ensureLayer(device_, queue_, commandPool_, layer);
            if (ensureResult != VK_SUCCESS) return ensureResult;
        }
    }
    const bool readbackSupported = swapchainReadbackSupported_ && readbackBuffer_ != VK_NULL_HANDLE && readbackMemory_ != VK_NULL_HANDLE;
    if ((outCenterRGBA || outFullRGBA) && !readbackSupported) return VK_ERROR_EXTENSION_NOT_PRESENT;
    const bool doCopy = outCenterRGBA != nullptr || outFullRGBA != nullptr; // wave-6: copy + same-frame fence-wait only when readback requested; wave-8: outFullRGBA = debug full-frame copy
    const std::uint32_t slots = kFramesInFlight;
    if (inFlightFences_.size() != slots || imageAvailableSemaphores_.size() != slots || renderFinishedSemaphores_.size() != slots || swapchainCommandBuffers_.size() != slots) return VK_ERROR_INITIALIZATION_FAILED;
    const std::uint32_t slot = currentFrameSlot_ % slots;
    VkCommandBuffer cmd = swapchainCommandBuffers_[slot]; // per-slot cmd (wave-6)
    VkResult result = vkWaitForFences(device_, 1, &inFlightFences_[slot], VK_TRUE, UINT64_MAX); // wait slot fence BEFORE reusing its semaphores/cmd
    if (result != VK_SUCCESS) return result;
    std::uint32_t imageIndex = 0;
    result = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, imageAvailableSemaphores_[slot], VK_NULL_HANDLE, &imageIndex);
    if (result == VK_ERROR_OUT_OF_DATE_KHR) { teardownSwapchain(); return result; }
    VkResult acquireNote = VK_SUCCESS;
    if (result == VK_SUBOPTIMAL_KHR) acquireNote = result; else if (result != VK_SUCCESS) return result;
    currentImageIndex_ = imageIndex;
    const float aspect = static_cast<float>(swapchainExtent_.width) / static_cast<float>(swapchainExtent_.height);
    CubeMat4 viewProj{}; makeSceneViewProj(viewProj, aspect, sceneCameraEye_, sceneCameraTarget_, sceneCameraFovYDeg_);
    const SunSolution sun = computeSun(lightingProps); // CLAIM #106: one solution per frame feeds sky glow + both scene lamp pushes (texParams.y/z = spec power/strength)
    const FogPack fog = computeFogPack(lightingProps); // CLAIM #111: Core packFog per frame (old SceneManager::setFog pack); parts only, sky push untouched
    // CLAIM #113 shadow fit: centre/radius from the drawn parts (translation AABB mid + worst-case
    // centre distance + per-part sphere radius; legacy uses Part Size column lengths, instances use
    // model column lengths). Degenerate/empty -> fixed 128-stud box (r=64 around the camera target, task v1).
    // Old reference: shadowRadius = 1024*0.2/2 = 102.4 around pointOfInterest (SceneManager.cpp:1361-1366);
    // v1 fit-adaptive radius replaces the fixed texel product (texel = 2*radius/1024 reported in the UBO).
    float shadowLightVP[16]{};
    float shadowCentre[3] = {sceneCameraTarget_[0], sceneCameraTarget_[1], sceneCameraTarget_[2]};
    float shadowRadius = 64.0f;
    if (partCount > 0) {
        float mn[3] = {1e30f, 1e30f, 1e30f};
        float mx[3] = {-1e30f, -1e30f, -1e30f};
        std::vector<float> partRadius(partCount, 0.0f);
        std::vector<float> partCentre(partCount * 3, 0.0f);
        for (std::size_t i = 0; i < partCount; ++i) {
            float c[3]{}; float r = 0.0f;
            if (useInstances) {
                const SceneInstance& inst = instances[i];
                c[0] = inst.model[12]; c[1] = inst.model[13]; c[2] = inst.model[14];
                for (int col = 0; col < 3; ++col) r += std::sqrt(inst.model[col * 4] * inst.model[col * 4] + inst.model[col * 4 + 1] * inst.model[col * 4 + 1] + inst.model[col * 4 + 2] * inst.model[col * 4 + 2]);
                r *= 0.5f; // unit-cube corner bound (triangle inequality over the three scaled axes)
            } else {
                const Runtime::Vec3 pos = parts[i]->partCFrame().position;
                const Runtime::Vec3 size = parts[i]->partSize();
                c[0] = pos.x; c[1] = pos.y; c[2] = pos.z;
                r = 0.5f * (std::fabs(size.x) + std::fabs(size.y) + std::fabs(size.z)); // rotation preserves column lengths (=|size| components)
            }
            partRadius[i] = r;
            partCentre[i * 3] = c[0]; partCentre[i * 3 + 1] = c[1]; partCentre[i * 3 + 2] = c[2];
            for (int a = 0; a < 3; ++a) { mn[a] = std::min(mn[a], c[a]); mx[a] = std::max(mx[a], c[a]); }
        }
        for (int a = 0; a < 3; ++a) shadowCentre[a] = (mn[a] + mx[a]) * 0.5f;
        float fit = 0.0f;
        for (std::size_t i = 0; i < partCount; ++i) {
            const float dx = partCentre[i * 3] - shadowCentre[0], dy = partCentre[i * 3 + 1] - shadowCentre[1], dz = partCentre[i * 3 + 2] - shadowCentre[2];
            fit = std::max(fit, std::sqrt(dx * dx + dy * dy + dz * dz) + partRadius[i]);
        }
        if (std::isfinite(fit) && fit >= 0.5f) shadowRadius = fit; // else keeps the 128-stud fallback above
    }
    computeShadowLightVP(sun.sunDirWorld, shadowCentre, shadowRadius, shadowLightVP);
    const bool shadowsEnabled = lightingProps.globalShadows && shadow_.pipelinesReady(); // CLAIM #113: GlobalShadows=false (old default) skips the depth pass entirely
    shadow_.writeUniforms(slot, shadowLightVP, shadowsEnabled ? 1.0f : 0.0f, 2.0f * shadowRadius / static_cast<float>(VulkanShadow::kShadowMapSize)); // slot fence already waited above
    result = vkResetFences(device_, 1, &inFlightFences_[slot]); // reset fence BEFORE the vkQueueSubmit that signals it
    if (result == VK_SUCCESS) result = vkResetCommandBuffer(cmd, 0);
    if (result == VK_SUCCESS) { VkCommandBufferBeginInfo b{}; b.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO; b.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT; result = vkBeginCommandBuffer(cmd, &b); }
    // CLAIM #119 shape grouping (instanced path only): stable-partition instances by shapeIndexFromParams
    // (params[3] bits 16..18) so each shape is one contiguous firstInstance range in the slot buffer;
    // relative order inside a shape is preserved, and Block-only frames produce one group identical in
    // order+bytes to the pre-#119 single draw. Computed once here because both the shadow pre-pass and
    // the main pass upload from the same grouped copy.
    struct ShapeGroupRange { int shape; std::uint32_t firstInstance; std::uint32_t instanceCount; };
    std::vector<SceneInstance> groupedInstances;
    std::vector<ShapeGroupRange> shapeGroups;
    if (useInstances && partCount > 0) {
        groupedInstances.reserve(partCount);
        for (int shape = kShapeBlock; shape < kShapeCount; ++shape) {
            const std::uint32_t first = static_cast<std::uint32_t>(groupedInstances.size());
            for (std::size_t i = 0; i < partCount; ++i)
                if (shapeIndexFromParams(instances[i].params) == shape) groupedInstances.push_back(instances[i]);
            const std::uint32_t count = static_cast<std::uint32_t>(groupedInstances.size()) - first;
            if (count > 0) shapeGroups.push_back(ShapeGroupRange{shape, first, count});
        }
    }
    if (result == VK_SUCCESS && shadowsEnabled && partCount > 0) { // CLAIM #113 depth pre-pass (same cmd/submit/fence as the main pass; ends in SHADER_READ_ONLY for the PS tap)
        if (useInstances) {
            std::memcpy(instMapped_[slot], groupedInstances.data(), partCount * sizeof(SceneInstance)); // grouped copy (CLAIM #119): shadow draws read the same firstInstance ranges as the main pass; pre-pass fill refilled identically below
            if (shapes_.ready()) {
                VulkanShadow::DrawGroup shadowGroups[kShapeCount]{};
                std::uint32_t shadowGroupCount = 0;
                for (const ShapeGroupRange& g : shapeGroups)
                    shadowGroups[shadowGroupCount++] = VulkanShadow::DrawGroup{shapes_.vertexBuffer(g.shape), shapes_.indexBuffer(g.shape), shapes_.indexCount(g.shape), g.instanceCount, g.firstInstance};
                shadow_.recordInstancedGrouped(cmd, instBuffers_[slot], shadowGroups, shadowGroupCount, shadowLightVP);
            } else {
                shadow_.recordInstanced(cmd, sceneVertexBuffer_, instBuffers_[slot], sceneIndexBuffer_, static_cast<std::uint32_t>(partCount), shadowLightVP); // shapes upload failed earlier (createScenePresentPipeline would have errored); cube-cast fallback keeps the pass valid
            }
        } else {
            std::vector<float> models(partCount * 16);
            for (std::size_t i = 0; i < partCount; ++i) { float m[16]{}; makeSceneModel(m, parts[i], parts[i]->partSize()); std::memcpy(models.data() + i * 16, m, sizeof(m)); } // legacy shadow casters are cubes (legacy path is Block-only, CLAIM #119)
            shadow_.recordLegacy(cmd, sceneVertexBuffer_, sceneIndexBuffer_, models.data(), static_cast<std::uint32_t>(partCount), shadowLightVP);
        }
    }
    if (result == VK_SUCCESS) {
        VkClearValue clears[2]{};
        clears[0].color = {{clearColor[0], clearColor[1], clearColor[2], clearColor[3]}};
        clears[1].depthStencil = {1.0f, 0};
        VkRenderPassBeginInfo pass{}; pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        pass.renderPass = sceneRenderPass_; pass.framebuffer = sceneFramebuffers_[imageIndex];
        pass.renderArea = {{0, 0}, swapchainExtent_}; pass.clearValueCount = 2; pass.pClearValues = clears;
        vkCmdBeginRenderPass(cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);
        VkViewport viewport{}; viewport.width = static_cast<float>(swapchainExtent_.width); viewport.height = static_cast<float>(swapchainExtent_.height); viewport.maxDepth = 1.0f;
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        VkRect2D scissor{}; scissor.extent = swapchainExtent_;
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        if (skyPipelineCreated_) { // wave-9 sky first (depth cleared to 1.0, sky depth ALWAYS + no write, parts pass over it); CLAIM #102 samples the cube when texFlag=1, else the gradient; CLAIM #111: sky NEVER fogged (parts only - sky is the horizon backdrop distant parts fade toward; fogging the sky itself would double-fade the horizon band)
            SkyPush sky{};
            makeSkyPush(sky, aspect, sceneCameraEye_, sceneCameraTarget_, sceneCameraFovYDeg_, skyCube_.ready() ? 1.0f : 0.0f, sun.sunDirWorld); // CLAIM #106: sky sun glow dir from the same computeSun solution as the scene lamps
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, skyPipeline_);
            VkDescriptorSet skySet = skyCube_.descriptorSet(); // CLAIM #102 cube descriptor (set0 of the sky layout)
            if (skySet) vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, skyPipelineLayout_, 0, 1, &skySet, 0, nullptr);
            vkCmdPushConstants(cmd, skyPipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, static_cast<std::uint32_t>(sizeof(sky)), &sky);
            vkCmdDraw(cmd, 3, 1, 0, 0);
        }
        if (useInstances) { // wave-9 instanced draw + CLAIM #119: one indexed draw per shape group (same inst pipeline/shaders; per-group vertex+index binds, firstInstance into the grouped slot buffer)
            if (partCount > 0) std::memcpy(instMapped_[slot], groupedInstances.data(), partCount * sizeof(SceneInstance)); // grouped copy (CLAIM #119); this slot's fence was waited at frame start, its buffer cannot be in flight
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, instPipeline_);
            InstPush instPush{};
            std::memcpy(instPush.viewProj, viewProj, sizeof(viewProj));
            instPush.texParams[0] = studTextureReady_ ? 1.0f : 0.0f; // CLAIM #96: 1 = sample Studs.png, 0 = procedural studs (PS reads this)
            instPush.texParams[1] = kSceneSpecPower; instPush.texParams[2] = kSceneSpecStrength; // CLAIM #106: v1 global HQ specular power/strength (PS falls back to 64/0.35 when zero, stale-shader compat)
            for (int c = 0; c < 3; ++c) { instPush.lamp0[c] = sun.sunColor[c]; instPush.lamp1[c] = sun.fillColor[c]; instPush.sunDir[c] = sun.sunDirWorld[c]; instPush.ambientColor[c] = sun.ambientColor[c]; } // Lamp0 key / Lamp1 fill / to-source dir / AmbientColor (old Lamp0Dir = -sunDirWorld, so ndotl = dot(N, sunDirWorld))
            instPush.lamp0[3] = instPush.lamp1[3] = instPush.sunDir[3] = instPush.ambientColor[3] = 0.0f;
            for (int c = 0; c < 3; ++c) instPush.fogColor[c] = fog.color[c]; instPush.fogColor[3] = 0.0f; // CLAIM #111: FogColor rgb + FogParams (0,begin,end,1/(end-begin)) appended @160/@176
            for (int c = 0; c < 4; ++c) instPush.fogParams[c] = fog.params[c];
            for (int c = 0; c < 3; ++c) instPush.camPos[c] = sceneCameraEye_[c]; instPush.camPos[3] = 0.0f; // VS ViewDir = camPos-worldPos (old default.hlsl:98)
            if (studDescriptorSet_) vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, instPipelineLayout_, 0, 1, &studDescriptorSet_, 0, nullptr);
            if (shadow_.descriptorSet()) { VkDescriptorSet shadowSet = shadow_.descriptorSet(); const std::uint32_t dynOffset = shadow_.uniformOffset(slot); vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, instPipelineLayout_, 1, 1, &shadowSet, 1, &dynOffset); } // CLAIM #113 set1 binding2 dynamic UBO at slot pitch
            if (materials_.descriptorSet()) { VkDescriptorSet matSet = materials_.descriptorSet(); vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, instPipelineLayout_, 2, 1, &matSet, 0, nullptr); } // CLAIM #117 set2 diffuse array
            vkCmdPushConstants(cmd, instPipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, static_cast<std::uint32_t>(sizeof(instPush)), &instPush);
            if (shapes_.ready() && partCount > 0) {
                for (const ShapeGroupRange& g : shapeGroups) { // CLAIM #119 draw switch: geometry by shape, instances by firstInstance range over the grouped buffer
                    const VkBuffer vertexBuffers[2] = {shapes_.vertexBuffer(g.shape), instBuffers_[slot]};
                    const VkDeviceSize vertexOffsets[2] = {0, 0};
                    vkCmdBindVertexBuffers(cmd, 0, 2, vertexBuffers, vertexOffsets);
                    vkCmdBindIndexBuffer(cmd, shapes_.indexBuffer(g.shape), 0, VK_INDEX_TYPE_UINT16);
                    vkCmdDrawIndexed(cmd, shapes_.indexCount(g.shape), g.instanceCount, 0, 0, g.firstInstance);
                }
            } else if (partCount > 0) { // shapes unavailable (create() failure is a hard error upstream, so this is the partCount==0 guard shape): pre-#119 single cube draw
                const VkBuffer vertexBuffers[2] = {sceneVertexBuffer_, instBuffers_[slot]};
                const VkDeviceSize vertexOffsets[2] = {0, 0};
                vkCmdBindVertexBuffers(cmd, 0, 2, vertexBuffers, vertexOffsets);
                vkCmdBindIndexBuffer(cmd, sceneIndexBuffer_, 0, VK_INDEX_TYPE_UINT16);
                vkCmdDrawIndexed(cmd, 36, static_cast<std::uint32_t>(partCount), 0, 0, 0);
            }
        } else { // legacy per-part push draw (pre-instanced-pipeline compat path, behaviour identical to wave-5..8)
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, scenePipeline_);
            if (studDescriptorSet_) vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, scenePipelineLayout_, 0, 1, &studDescriptorSet_, 0, nullptr);
            if (shadow_.descriptorSet()) { VkDescriptorSet shadowSet = shadow_.descriptorSet(); const std::uint32_t dynOffset = shadow_.uniformOffset(slot); vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, scenePipelineLayout_, 1, 1, &shadowSet, 1, &dynOffset); } // CLAIM #113 set1 (shared with the per-part loop below)
            if (materials_.descriptorSet()) { VkDescriptorSet matSet = materials_.descriptorSet(); vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, scenePipelineLayout_, 2, 1, &matSet, 0, nullptr); } // CLAIM #117 set2 (legacy PS samples the white layer only; per-part material needs instance data the 256B push has no room for)
            const VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &sceneVertexBuffer_, &offset);
            vkCmdBindIndexBuffer(cmd, sceneIndexBuffer_, 0, VK_INDEX_TYPE_UINT16);
            for (std::size_t i = 0; i < partCount; ++i) { // one push+draw per part: model T*R*S + viewProj + colour
                ScenePush push{};
                makeSceneModel(push.model, parts[i], parts[i]->partSize()); // CLAIM #119: legacy push path is Block-only by design (256B push has no shape slot and this loop binds only the cube buffers); Ball/Wedge/etc parts render as cubes here — shape geometry lives exclusively in the instanced path above
                std::memcpy(push.viewProj, viewProj, sizeof(viewProj));
                const Runtime::Color3 partColor = parts[i]->partColor();
                push.color[0] = partColor.r; push.color[1] = partColor.g; push.color[2] = partColor.b; push.color[3] = 1.0f;
                push.texParams[0] = studTextureReady_ ? 1.0f : 0.0f; // CLAIM #96: PS stud-texture flag
                push.texParams[1] = kSceneSpecPower; push.texParams[2] = kSceneSpecStrength; // CLAIM #106: v1 global HQ specular power/strength (PS falls back to 64/0.35 when zero)
                for (int c = 0; c < 3; ++c) { push.lamp0[c] = sun.sunColor[c]; push.lamp1[c] = sun.fillColor[c]; push.sunDir[c] = sun.sunDirWorld[c]; push.ambientColor[c] = sun.ambientColor[c]; } // Lamp0 key / Lamp1 fill / to-source dir / AmbientColor, same solution as the instanced push
                push.lamp0[3] = push.lamp1[3] = push.sunDir[3] = push.ambientColor[3] = 0.0f;
                for (int c = 0; c < 3; ++c) push.fogColor[c] = fog.color[c]; push.fogColor[3] = 0.0f; // CLAIM #111: FogColor rgb appended @240 (256B device cap, no room for a fogParams[4] member)
                for (int c = 0; c < 3; ++c) push.camPos[c] = sceneCameraEye_[c]; push.camPos[3] = 0.0f; // VS ViewDir = camPos-worldPos (old default.hlsl:98)
                push.sunDir[3] = fog.params[2]; push.camPos[3] = fog.params[3]; // after the zeroing above: FogParams.z (end) + .w (1/(end-begin)) ride the otherwise-unused sunDir.w/camPos.w slots; old shader reads only .z/.w (default.hlsl:96), .x=0/.y=begin stay CPU-side in Core::FogPack
                vkCmdPushConstants(cmd, scenePipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, static_cast<std::uint32_t>(sizeof(push)), &push);
                vkCmdDrawIndexed(cmd, 36, 1, 0, 0, 0);
            }
        }
        vkCmdEndRenderPass(cmd);
    }
    if (result == VK_SUCCESS && doCopy) {
        imageBarrier(cmd, swapchainImages_[imageIndex], VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                     VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
        VkBufferImageCopy region{}; region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; // wave-8: full-frame copy when outFullRGBA, else 1px centre copy
        if (outFullRGBA) { region.imageOffset = {0, 0, 0}; region.imageExtent = {swapchainExtent_.width, swapchainExtent_.height, 1}; }
        else { region.imageOffset = {static_cast<std::int32_t>(swapchainExtent_.width / 2), static_cast<std::int32_t>(swapchainExtent_.height / 2), 0}; region.imageExtent = {1, 1, 1}; }
        vkCmdCopyImageToBuffer(cmd, swapchainImages_[imageIndex], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readbackBuffer_, 1, &region);
        imageBarrier(cmd, swapchainImages_[imageIndex], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                     VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0);
    }
    if (result == VK_SUCCESS) result = vkEndCommandBuffer(cmd);
    if (result == VK_SUCCESS) {
        VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo submit{}; submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.waitSemaphoreCount = 1; submit.pWaitSemaphores = &imageAvailableSemaphores_[slot]; submit.pWaitDstStageMask = &waitStage;
        submit.commandBufferCount = 1; submit.pCommandBuffers = &cmd;
        submit.signalSemaphoreCount = 1; submit.pSignalSemaphores = &renderFinishedSemaphores_[slot];
        result = vkQueueSubmit(queue_, 1, &submit, inFlightFences_[slot]);
    }
    if (result == VK_SUCCESS && doCopy) result = vkWaitForFences(device_, 1, &inFlightFences_[slot], VK_TRUE, UINT64_MAX); // only to read staging back
    if (result == VK_SUCCESS && doCopy) {
        void* mapped = nullptr;
        const VkDeviceSize mapSize = outFullRGBA ? static_cast<VkDeviceSize>(swapchainExtent_.width) * swapchainExtent_.height * 4 : 4; // caller sizes outFullRGBA to extent*4 bytes
        result = vkMapMemory(device_, readbackMemory_, 0, mapSize, 0, &mapped);
        if (result == VK_SUCCESS) {
            const std::uint8_t* pixels = static_cast<const std::uint8_t*>(mapped);
            const bool bgra = swapchainFormat_ == VK_FORMAT_B8G8R8A8_UNORM || swapchainFormat_ == VK_FORMAT_B8G8R8A8_SRGB;
            if (outFullRGBA) { // wave-8 debug path: whole frame, BGRA->RGBA swizzle per pixel
                const std::uint32_t pixelCount = swapchainExtent_.width * swapchainExtent_.height;
                for (std::uint32_t i = 0; i < pixelCount; ++i) {
                    outFullRGBA[i * 4] = bgra ? pixels[i * 4 + 2] : pixels[i * 4];
                    outFullRGBA[i * 4 + 1] = pixels[i * 4 + 1];
                    outFullRGBA[i * 4 + 2] = bgra ? pixels[i * 4] : pixels[i * 4 + 2];
                    outFullRGBA[i * 4 + 3] = pixels[i * 4 + 3];
                }
            }
            if (outCenterRGBA) {
                const std::uint8_t* centerPixel = outFullRGBA ? pixels + (static_cast<std::size_t>(swapchainExtent_.height / 2) * swapchainExtent_.width + swapchainExtent_.width / 2) * 4 : pixels;
                outCenterRGBA[0] = bgra ? centerPixel[2] : centerPixel[0];
                outCenterRGBA[1] = centerPixel[1];
                outCenterRGBA[2] = bgra ? centerPixel[0] : centerPixel[2];
                outCenterRGBA[3] = centerPixel[3];
            }
            vkUnmapMemory(device_, readbackMemory_);
        }
    }
    if (result == VK_SUCCESS) {
        VkPresentInfoKHR present{}; present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        present.waitSemaphoreCount = 1; present.pWaitSemaphores = &renderFinishedSemaphores_[slot];
        present.swapchainCount = 1; present.pSwapchains = &swapchain_; present.pImageIndices = &imageIndex;
        result = vkQueuePresentKHR(queue_, &present);
    }
    currentFrameSlot_ = (slot + 1) % slots;
    if (result == VK_ERROR_OUT_OF_DATE_KHR) { teardownSwapchain(); return result; }
    return result == VK_SUCCESS && acquireNote == VK_SUBOPTIMAL_KHR ? acquireNote : result;
}
VkResult VulkanRenderer::renderSceneFrame(const Runtime::Workspace* workspace, const float clearColor[4], std::uint8_t* outCenterRGBA, std::uint8_t* outFullRGBA) { // wave-9: builds one SceneInstance per Part (params[0]=1 opts into studs) and delegates to the instanced core; legacy push draw only when no instanced pipeline exists
    if (outCenterRGBA) { outCenterRGBA[0] = outCenterRGBA[1] = outCenterRGBA[2] = outCenterRGBA[3] = 0; }
    if (!clearColor || !workspace) return VK_ERROR_INITIALIZATION_FAILED;
    if (!swapchain_) { VkResult created = createSwapchain(); if (created != VK_SUCCESS) return created; }
    if (!scenePipelineCreated_) {
        if (sceneVertexSpvPath_.empty() || sceneFragmentSpvPath_.empty()) return VK_ERROR_INITIALIZATION_FAILED;
        VkResult created = createScenePresentPipeline(sceneVertexSpvPath_.c_str(), sceneFragmentSpvPath_.c_str());
        if (created != VK_SUCCESS) return created;
    }
    if (!instPipelineCreated_) return renderSceneCoreImpl(clearColor, outCenterRGBA, outFullRGBA, nullptr, 0, workspace, resolveLightingProps(workspace)); // CLAIM #106: fixture Lighting (parent sibling) overrides stored props for this frame
    std::vector<Runtime::Instance*> parts = workspace->parts();
    std::vector<SceneInstance> instances;
    instances.reserve(parts.size());
    for (Runtime::Instance* part : parts) {
        SceneInstance instance{};
        const int shape = shapeIndexForPart(part); // CLAIM #119: "Shape" modern enum, else lowercase "shape" 2016 legacy enum, else Block (VulkanShapes.h cites)
        makeSceneModel(instance.model, part, effectiveSizeForShape(shape, part->partSize())); // Cylinder collapses YZ to min(Y,Z) (old radius rule); Ball stays an ellipsoid of Size/2 radii
        const Runtime::Color3 partColor = part->partColor();
        instance.color[0] = partColor.r; instance.color[1] = partColor.g; instance.color[2] = partColor.b; instance.color[3] = 1.0f;
        const int partMaterial = part->hasProperty("Material") ? static_cast<int>(part->getNumber("Material", 0x0100)) : 0x0100; // CLAIM #121: read once for stud gating + material params below (absent = old default Plastic 0x0100)
        instance.params[0] = (shape == kShapeBlock && materialDefForPartMaterial(partMaterial)->textured) ? 1.0f : 0.0f; // CLAIM #121: studs opt-in only for Plastic + textured-set Blocks (old plastic.hlsl:38/material.hlsl:79 studs.r*2 on textured tops); SmoothPlastic/Neon/Glass/Air color-only skip (white pseudo-def textured=false); non-Block shapes stay plain
        materialParamsForPartMaterial(partMaterial, instance.params); // CLAIM #117: PartMaterial enum prop (int64 per RbxlReader) -> tiling/layer/spec
        setShapeInParams(instance.params, shape); // CLAIM #119: params[3] bits 16..18 (spec bits 0..15 untouched)
        instances.push_back(instance);
    }
    return renderSceneCoreImpl(clearColor, outCenterRGBA, outFullRGBA, instances.data(), static_cast<std::uint32_t>(instances.size()), nullptr, resolveLightingProps(workspace)); // CLAIM #106: resolve before the Workspace->instances conversion drops the parent chain
}
VkResult VulkanRenderer::renderInstancesFrame(const SceneInstance* instances, std::uint32_t count, const float clearColor[4], std::uint8_t* outCenterRGBA, std::uint8_t* outFullRGBA) { // wave-9 follow-up: direct instanced entry point (sky + sun diffuse shared; studs only via params[0]==1)
    if (outCenterRGBA) { outCenterRGBA[0] = outCenterRGBA[1] = outCenterRGBA[2] = outCenterRGBA[3] = 0; }
    if (!clearColor || (count > 0 && !instances)) return VK_ERROR_INITIALIZATION_FAILED;
    return renderSceneCoreImpl(clearColor, outCenterRGBA, outFullRGBA, instances, count, nullptr, lightingProps_); // CLAIM #106: no Workspace parent chain here, stored props apply as-is
}
void VulkanRenderer::teardownSwapchain() {
    if (!device_) { teardownCubePresent(); teardownScenePresent(); swapchainImages_.clear(); swapchainImageViews_.clear(); swapchainFramebuffers_.clear(); imageAvailableSemaphores_.clear(); renderFinishedSemaphores_.clear(); inFlightFences_.clear(); swapchain_ = VK_NULL_HANDLE; swapchainCommandBuffers_.clear(); swapchainRenderPass_ = VK_NULL_HANDLE; swapchainFormat_ = VK_FORMAT_UNDEFINED; swapchainExtent_ = {0, 0}; swapchainReadbackSupported_ = false; readbackBuffer_ = VK_NULL_HANDLE; readbackMemory_ = VK_NULL_HANDLE; currentImageIndex_ = currentFrameSlot_ = 0; return; } // requested extent + stored .spv paths deliberately survive (recreateSwapchain sets requested before this)
    vkDeviceWaitIdle(device_);
    teardownCubePresent();
    teardownScenePresent();
    if (!swapchainCommandBuffers_.empty() && commandPool_) vkFreeCommandBuffers(device_, commandPool_, static_cast<std::uint32_t>(swapchainCommandBuffers_.size()), swapchainCommandBuffers_.data());
    swapchainCommandBuffers_.clear();
    for (auto h : swapchainFramebuffers_) if (h) vkDestroyFramebuffer(device_, h, nullptr);
    for (auto h : swapchainImageViews_) if (h) vkDestroyImageView(device_, h, nullptr);
    swapchainFramebuffers_.clear(); swapchainImageViews_.clear(); swapchainImages_.clear();
    if (swapchainRenderPass_) vkDestroyRenderPass(device_, swapchainRenderPass_, nullptr);
    swapchainRenderPass_ = VK_NULL_HANDLE;
    if (readbackBuffer_) vkDestroyBuffer(device_, readbackBuffer_, nullptr);
    if (readbackMemory_) vkFreeMemory(device_, readbackMemory_, nullptr);
    readbackBuffer_ = VK_NULL_HANDLE; readbackMemory_ = VK_NULL_HANDLE;
    for (auto h : imageAvailableSemaphores_) if (h) vkDestroySemaphore(device_, h, nullptr);
    for (auto h : renderFinishedSemaphores_) if (h) vkDestroySemaphore(device_, h, nullptr);
    for (auto h : inFlightFences_) if (h) vkDestroyFence(device_, h, nullptr);
    imageAvailableSemaphores_.clear(); renderFinishedSemaphores_.clear(); inFlightFences_.clear();
    if (swapchain_) vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE; swapchainFormat_ = VK_FORMAT_UNDEFINED; swapchainExtent_ = {0, 0};
    swapchainReadbackSupported_ = false; currentImageIndex_ = currentFrameSlot_ = 0;
}
} // namespace Renderer
} // namespace RobloxPlatform
