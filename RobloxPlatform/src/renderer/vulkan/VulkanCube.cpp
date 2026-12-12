// ================================
// 	ROBLOX ENGINE REWRITE
//
//	VulkanCube.cpp - cube pipeline/draw into own 256x256 offscreen target + readback proof.
//
//	TODOS: textures/lighting, shared target (see agents/vera.md)
// ================================

#include "RobloxPlatform/renderer/vulkan/VulkanCube.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

namespace RobloxPlatform {
namespace Renderer {
namespace {

struct CubeVertex {
    float position[3];
    float color[3];
};
static_assert(sizeof(CubeVertex) == 24, "vertex stride is pos+color floats");

// Per-face solid colours; front +Z faces the fixed 45-degree camera first.
const CubeVertex kCubeVertices[24] = {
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
const std::uint16_t kCubeIndices[36] = {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7, 8, 9, 10, 8, 10, 11,
                                        12, 13, 14, 12, 14, 15, 16, 17, 18, 16, 18, 19, 20, 21, 22, 20, 22, 23};

// First memory type in typeBits carrying all `required` flags (wave-1 helper shape).
bool findMemoryType(VkPhysicalDevice phys, std::uint32_t typeBits,
                    VkMemoryPropertyFlags required, std::uint32_t& out) {
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(phys, &props);
    for (std::uint32_t i = 0; i < props.memoryTypeCount; ++i) {
        if ((typeBits & (1u << i)) != 0 &&
            (props.memoryTypes[i].propertyFlags & required) == required) {
            out = i;
            return true;
        }
    }
    return false;
}

VkResult allocateMemory(VkDevice device, VkPhysicalDevice phys,
                        const VkMemoryRequirements& requirements,
                        VkMemoryPropertyFlags required, VkDeviceMemory& out) {
    std::uint32_t typeIndex = 0;
    if (!findMemoryType(phys, requirements.memoryTypeBits, required, typeIndex))
        return VK_ERROR_INITIALIZATION_FAILED;
    VkMemoryAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = requirements.size;
    allocInfo.memoryTypeIndex = typeIndex;
    return vkAllocateMemory(device, &allocInfo, nullptr, &out);
}

// Host-visible/coherent buffer, persistently mapped until shutdown.
VkResult createHostBuffer(VkDevice device, VkPhysicalDevice phys, VkDeviceSize size,
                          VkBufferUsageFlags usage, VkBuffer& outBuffer,
                          VkDeviceMemory& outMemory, void*& outMapped) {
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = size;
    bufferInfo.usage = usage;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkResult result = vkCreateBuffer(device, &bufferInfo, nullptr, &outBuffer);
    if (result == VK_SUCCESS) {
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device, outBuffer, &requirements);
        result = allocateMemory(device, phys, requirements,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                outMemory);
    }
    if (result == VK_SUCCESS)
        result = vkBindBufferMemory(device, outBuffer, outMemory, 0);
    if (result == VK_SUCCESS)
        result = vkMapMemory(device, outMemory, 0, size, 0, &outMapped);
    return result;
}

// DEVICE_LOCAL optimal-tiled image + view (color or D32 depth).
VkResult createDeviceImage(VkDevice device, VkPhysicalDevice phys, std::uint32_t size, VkFormat format,
                           VkImageUsageFlags usage, VkImageAspectFlags aspect, VkImage& outImage,
                           VkDeviceMemory& outMemory, VkImageView& outView) {
    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = format;
    imageInfo.extent = {size, size, 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = usage;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkResult result = vkCreateImage(device, &imageInfo, nullptr, &outImage);
    if (result == VK_SUCCESS) {
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device, outImage, &requirements);
        result = allocateMemory(device, phys, requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, outMemory);
    }
    if (result == VK_SUCCESS)
        result = vkBindImageMemory(device, outImage, outMemory, 0);
    if (result == VK_SUCCESS) {
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = outImage;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = format;
        viewInfo.subresourceRange = {aspect, 0, 1, 0, 1};
        result = vkCreateImageView(device, &viewInfo, nullptr, &outView);
    }
    return result;
}

// Whole-image barrier for the single-mip/single-layer color target.
void colorBarrier(VkCommandBuffer cmd, VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout,
                  VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage, VkAccessFlags srcAccess,
                  VkAccessFlags dstAccess) {
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.baseMipLevel = 0;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = 1;
    barrier.srcAccessMask = srcAccess;
    barrier.dstAccessMask = dstAccess;
    vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
}

// Loads a .spv fixture (word-aligned, nonempty).
bool readSpirv(const char* path, std::vector<std::uint32_t>& out) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
        return false;
    const std::streampos end = file.tellg();
    if (end <= 0 || (end % 4) != 0)
        return false;
    out.resize(static_cast<std::size_t>(end) / sizeof(std::uint32_t));
    file.seekg(0, std::ios::beg);
    return static_cast<bool>(file.read(reinterpret_cast<char*>(out.data()), end));
}

// SPIR-V magic check + module create (old ShaderVulkan.cpp:223-245 shape, VkResult not throw).
VkResult createShaderModule(VkDevice device, const std::vector<std::uint32_t>& code, VkShaderModule& out) {
    if (code.empty() || code[0] != 0x07230203u)
        return VK_ERROR_INITIALIZATION_FAILED;
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = code.size() * sizeof(std::uint32_t);
    info.pCode = code.data();
    return vkCreateShaderModule(device, &info, nullptr, &out);
}

using Mat4 = float[16]; // column-major: m[col*4+row]

void matIdentity(Mat4& m) {
    std::memset(m, 0, sizeof(m));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

// out = a * b (b applied first); alias-safe via temp.
void matMultiply(Mat4& out, const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k)
                sum += a[k * 4 + row] * b[c * 4 + k];
            r[c * 4 + row] = sum;
        }
    std::memcpy(out, r, sizeof(r));
}

// RH perspective looking down -Z, depth [0,1], m[5] negated for Vulkan's Y-down NDC.
void matPerspective(Mat4& m, float fovY, float aspect, float nearPlane, float farPlane) {
    std::memset(m, 0, sizeof(m));
    const float f = 1.0f / std::tan(fovY * 0.5f);
    m[0] = f / aspect;
    m[5] = -f;
    m[10] = farPlane / (nearPlane - farPlane);
    m[11] = -1.0f;
    m[14] = (farPlane * nearPlane) / (nearPlane - farPlane);
}

void matRotateX(Mat4& m, float angle) {
    matIdentity(m);
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    m[5] = c;
    m[6] = s;
    m[9] = -s;
    m[10] = c;
}

void matRotateY(Mat4& m, float angle) {
    matIdentity(m);
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    m[0] = c;
    m[2] = -s;
    m[8] = s;
    m[10] = c;
}

// MVP = persp(60deg,1,0.1,10) * translate(0,0,-3.6) * rotY(angleY) * rotX(-20deg).
void makeMvp(Mat4& out, float angleY) {
    Mat4 persp{};
    Mat4 view{};
    Mat4 rotY{};
    Mat4 rotX{};
    Mat4 model{};
    Mat4 tmp{};
    matPerspective(persp, 1.04719755f, 1.0f, 0.1f, 10.0f);
    matIdentity(view);
    view[14] = -3.6f;
    matRotateY(rotY, angleY);
    matRotateX(rotX, -0.34906585f);
    matMultiply(model, rotY, rotX);
    matMultiply(tmp, view, model);
    matMultiply(out, persp, tmp);
}

} // namespace

VulkanCube::VulkanCube(VulkanRenderer& renderer) : renderer_(renderer) {}

VulkanCube::~VulkanCube() {
    shutdown();
}

VkResult VulkanCube::createCubeTarget() {
    if (targetCreated_)
        return VK_SUCCESS;
    VkResult result = renderer_.createDevice();
    if (result != VK_SUCCESS)
        return result;
    const VkDevice device = renderer_.device();
    const VkPhysicalDevice phys = renderer_.physicalDevice();
    const std::uint32_t size = kCubeTargetSize;

    result = createDeviceImage(device, phys, size, VK_FORMAT_R8G8B8A8_UNORM,
                               VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                               VK_IMAGE_ASPECT_COLOR_BIT, colorImage_, colorMemory_, colorView_);
    if (result == VK_SUCCESS)
        result = createDeviceImage(device, phys, size, VK_FORMAT_D32_SFLOAT,
                                   VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT,
                                   depthImage_, depthMemory_, depthView_);

    if (result == VK_SUCCESS) {
        VkAttachmentDescription attachments[2]{};
        attachments[0].format = VK_FORMAT_R8G8B8A8_UNORM;
        attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[0].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        attachments[1].format = VK_FORMAT_D32_SFLOAT;
        attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        VkAttachmentReference colorRef{};
        colorRef.attachment = 0;
        colorRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        VkAttachmentReference depthRef{};
        depthRef.attachment = 1;
        depthRef.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &colorRef;
        subpass.pDepthStencilAttachment = &depthRef;

        VkSubpassDependency deps[2]{};
        deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        deps[0].dstSubpass = 0;
        deps[0].srcStageMask = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
        deps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        deps[0].srcAccessMask = VK_ACCESS_MEMORY_READ_BIT;
        deps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        deps[0].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
        deps[1].srcSubpass = 0;
        deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        deps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        deps[1].dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        deps[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_SHADER_READ_BIT;
        deps[1].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;

        VkRenderPassCreateInfo renderPassInfo{};
        renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        renderPassInfo.attachmentCount = 2;
        renderPassInfo.pAttachments = attachments;
        renderPassInfo.subpassCount = 1;
        renderPassInfo.pSubpasses = &subpass;
        renderPassInfo.dependencyCount = 2;
        renderPassInfo.pDependencies = deps;
        result = vkCreateRenderPass(device, &renderPassInfo, nullptr, &renderPass_);
    }
    if (result == VK_SUCCESS) {
        VkImageView views[2] = {colorView_, depthView_};
        VkFramebufferCreateInfo framebufferInfo{};
        framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        framebufferInfo.renderPass = renderPass_;
        framebufferInfo.attachmentCount = 2;
        framebufferInfo.pAttachments = views;
        framebufferInfo.width = size;
        framebufferInfo.height = size;
        framebufferInfo.layers = 1;
        result = vkCreateFramebuffer(device, &framebufferInfo, nullptr, &framebuffer_);
    }

    // Staging + geometry/UBO are host-mapped for this proof (no staging-copy path yet).
    if (result == VK_SUCCESS)
        result = createHostBuffer(device, phys, static_cast<VkDeviceSize>(size) * size * 4,
                                  VK_BUFFER_USAGE_TRANSFER_DST_BIT, stagingBuffer_, stagingMemory_, stagingMapped_);
    if (result == VK_SUCCESS)
        result = createHostBuffer(device, phys, sizeof(kCubeVertices), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                  vertexBuffer_, vertexMemory_, vertexMapped_);
    if (result == VK_SUCCESS) {
        std::memcpy(vertexMapped_, kCubeVertices, sizeof(kCubeVertices));
        result = createHostBuffer(device, phys, sizeof(kCubeIndices), VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                                  indexBuffer_, indexMemory_, indexMapped_);
    }
    if (result == VK_SUCCESS) {
        std::memcpy(indexMapped_, kCubeIndices, sizeof(kCubeIndices));
        result = createHostBuffer(device, phys, sizeof(Mat4), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                  uniformBuffer_, uniformMemory_, uniformMapped_);
    }

    if (result == VK_SUCCESS) {
        VkCommandPoolCreateInfo poolInfo{};
        poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = renderer_.graphicsQueueFamily();
        result = vkCreateCommandPool(device, &poolInfo, nullptr, &commandPool_);
    }
    if (result == VK_SUCCESS) {
        VkCommandBufferAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocInfo.commandPool = commandPool_;
        allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocInfo.commandBufferCount = 1;
        result = vkAllocateCommandBuffers(device, &allocInfo, &commandBuffer_);
    }
    if (result == VK_SUCCESS) {
        VkFenceCreateInfo fenceInfo{};
        fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        result = vkCreateFence(device, &fenceInfo, nullptr, &fence_);
    }

    if (result != VK_SUCCESS) {
        shutdown();
        return result;
    }
    targetCreated_ = true;
    return VK_SUCCESS;
}

VkResult VulkanCube::createPipeline(const char* vertexSpvPath, const char* fragmentSpvPath) {
    if (pipelineCreated_)
        return VK_SUCCESS;
    const VkDevice device = renderer_.device();
    std::vector<std::uint32_t> vertexCode;
    std::vector<std::uint32_t> fragmentCode;
    if (!readSpirv(vertexSpvPath, vertexCode) || !readSpirv(fragmentSpvPath, fragmentCode))
        return VK_ERROR_INITIALIZATION_FAILED;

    VkShaderModule vertexModule = VK_NULL_HANDLE;
    VkShaderModule fragmentModule = VK_NULL_HANDLE;
    VkResult result = createShaderModule(device, vertexCode, vertexModule);
    if (result == VK_SUCCESS)
        result = createShaderModule(device, fragmentCode, fragmentModule);

    if (result == VK_SUCCESS) {
        VkDescriptorSetLayoutBinding binding{};
        binding.binding = 0;
        binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        binding.descriptorCount = 1;
        binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
        VkDescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        layoutInfo.bindingCount = 1;
        layoutInfo.pBindings = &binding;
        result = vkCreateDescriptorSetLayout(device, &layoutInfo, nullptr, &descriptorSetLayout_);
    }
    if (result == VK_SUCCESS) {
        VkDescriptorPoolSize poolSize{};
        poolSize.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        poolSize.descriptorCount = 1;
        VkDescriptorPoolCreateInfo poolInfo{};
        poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        poolInfo.maxSets = 1;
        poolInfo.poolSizeCount = 1;
        poolInfo.pPoolSizes = &poolSize;
        result = vkCreateDescriptorPool(device, &poolInfo, nullptr, &descriptorPool_);
    }
    if (result == VK_SUCCESS) {
        VkDescriptorSetAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocInfo.descriptorPool = descriptorPool_;
        allocInfo.descriptorSetCount = 1;
        allocInfo.pSetLayouts = &descriptorSetLayout_;
        result = vkAllocateDescriptorSets(device, &allocInfo, &descriptorSet_);
    }
    if (result == VK_SUCCESS) {
        VkDescriptorBufferInfo bufferInfo{};
        bufferInfo.buffer = uniformBuffer_;
        bufferInfo.offset = 0;
        bufferInfo.range = VK_WHOLE_SIZE;
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = descriptorSet_;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.pBufferInfo = &bufferInfo;
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
        VkPipelineLayoutCreateInfo layoutInfo{};
        layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &descriptorSetLayout_;
        result = vkCreatePipelineLayout(device, &layoutInfo, nullptr, &pipelineLayout_);
    }

    if (result == VK_SUCCESS) {
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vertexModule;
        stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fragmentModule;
        stages[1].pName = "main";

        VkVertexInputBindingDescription bindingDesc{};
        bindingDesc.binding = 0;
        bindingDesc.stride = sizeof(CubeVertex);
        bindingDesc.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        VkVertexInputAttributeDescription attributes[2]{};
        attributes[0].location = 0;
        attributes[0].binding = 0;
        attributes[0].format = VK_FORMAT_R32G32B32_SFLOAT;
        attributes[0].offset = 0;
        attributes[1].location = 1;
        attributes[1].binding = 0;
        attributes[1].format = VK_FORMAT_R32G32B32_SFLOAT;
        attributes[1].offset = offsetof(CubeVertex, color);
        VkPipelineVertexInputStateCreateInfo vertexInput{};
        vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vertexInput.vertexBindingDescriptionCount = 1;
        vertexInput.pVertexBindingDescriptions = &bindingDesc;
        vertexInput.vertexAttributeDescriptionCount = 2;
        vertexInput.pVertexAttributeDescriptions = attributes;

        VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
        inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        inputAssembly.primitiveRestartEnable = VK_FALSE;

        VkViewport viewport{};
        viewport.width = static_cast<float>(kCubeTargetSize);
        viewport.height = static_cast<float>(kCubeTargetSize);
        viewport.maxDepth = 1.0f;
        VkRect2D scissor{};
        scissor.extent = {kCubeTargetSize, kCubeTargetSize};
        VkPipelineViewportStateCreateInfo viewportState{};
        viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewportState.viewportCount = 1;
        viewportState.pViewports = &viewport;
        viewportState.scissorCount = 1;
        viewportState.pScissors = &scissor;

        // Cull off: winding-proof for the first cube (front faces not yet signature-checked).
        VkPipelineRasterizationStateCreateInfo rasterizer{};
        rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rasterizer.depthClampEnable = VK_FALSE;
        rasterizer.rasterizerDiscardEnable = VK_FALSE;
        rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
        rasterizer.cullMode = VK_CULL_MODE_NONE;
        rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rasterizer.depthBiasEnable = VK_FALSE;
        rasterizer.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo multisample{};
        multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo depthStencil{};
        depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depthStencil.depthTestEnable = VK_TRUE;
        depthStencil.depthWriteEnable = VK_TRUE;
        depthStencil.depthCompareOp = VK_COMPARE_OP_LESS;
        depthStencil.depthBoundsTestEnable = VK_FALSE;
        depthStencil.stencilTestEnable = VK_FALSE;

        VkPipelineColorBlendAttachmentState blendAttachment{};
        blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                         VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        blendAttachment.blendEnable = VK_FALSE;
        VkPipelineColorBlendStateCreateInfo blendState{};
        blendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        blendState.attachmentCount = 1;
        blendState.pAttachments = &blendAttachment;

        const VkDynamicState dynamicStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamicState{};
        dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamicState.dynamicStateCount = 2;
        dynamicState.pDynamicStates = dynamicStates;

        VkGraphicsPipelineCreateInfo pipelineInfo{};
        pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipelineInfo.stageCount = 2;
        pipelineInfo.pStages = stages;
        pipelineInfo.pVertexInputState = &vertexInput;
        pipelineInfo.pInputAssemblyState = &inputAssembly;
        pipelineInfo.pViewportState = &viewportState;
        pipelineInfo.pRasterizationState = &rasterizer;
        pipelineInfo.pMultisampleState = &multisample;
        pipelineInfo.pDepthStencilState = &depthStencil;
        pipelineInfo.pColorBlendState = &blendState;
        pipelineInfo.pDynamicState = &dynamicState;
        pipelineInfo.layout = pipelineLayout_;
        pipelineInfo.renderPass = renderPass_;
        pipelineInfo.subpass = 0;
        result = vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline_);
    }

    if (vertexModule != VK_NULL_HANDLE) // modules are copied into the pipeline at create
        vkDestroyShaderModule(device, vertexModule, nullptr);
    if (fragmentModule != VK_NULL_HANDLE)
        vkDestroyShaderModule(device, fragmentModule, nullptr);
    if (result != VK_SUCCESS) {
        destroyPipelineObjects();
        return result;
    }
    pipelineCreated_ = true;
    return VK_SUCCESS;
}

// Reverse of createPipeline (pipeline, layout, pool/set, set layout).
void VulkanCube::destroyPipelineObjects() {
    const VkDevice device = renderer_.device();
    if (device == VK_NULL_HANDLE) {
        pipeline_ = VK_NULL_HANDLE;
        pipelineLayout_ = VK_NULL_HANDLE;
        descriptorPool_ = VK_NULL_HANDLE;
        descriptorSet_ = VK_NULL_HANDLE;
        descriptorSetLayout_ = VK_NULL_HANDLE;
        pipelineCreated_ = false;
        return;
    }
    if (pipeline_ != VK_NULL_HANDLE)
        vkDestroyPipeline(device, pipeline_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
    if (pipelineLayout_ != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(device, pipelineLayout_, nullptr);
    pipelineLayout_ = VK_NULL_HANDLE;
    if (descriptorPool_ != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(device, descriptorPool_, nullptr);
    descriptorPool_ = VK_NULL_HANDLE;
    descriptorSet_ = VK_NULL_HANDLE; // freed with its pool
    if (descriptorSetLayout_ != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(device, descriptorSetLayout_, nullptr);
    descriptorSetLayout_ = VK_NULL_HANDLE;
    pipelineCreated_ = false;
}

VkResult VulkanCube::runCubeProof(const char* vertexSpvPath, const char* fragmentSpvPath, float angleY) {
    VkResult result = createCubeTarget();
    if (result == VK_SUCCESS)
        result = createPipeline(vertexSpvPath, fragmentSpvPath);
    std::uint32_t center[4] = {0, 0, 0, 0};
    std::uint32_t corner[4] = {0, 0, 0, 0};
    std::uint32_t distinct = 0;

    if (result == VK_SUCCESS) {
        Mat4 mvp{};
        makeMvp(mvp, angleY);
        std::memcpy(uniformMapped_, mvp, sizeof(mvp));
        result = vkResetCommandBuffer(commandBuffer_, 0);
    }
    if (result == VK_SUCCESS) {
        VkCommandBufferBeginInfo beginInfo{};
        beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        result = vkBeginCommandBuffer(commandBuffer_, &beginInfo);
    }
    if (result == VK_SUCCESS) {
        VkClearValue clears[2]{};
        clears[0].color = {{1.0f, 1.0f, 1.0f, 1.0f}}; // opaque white, as wave-1
        clears[1].depthStencil = {1.0f, 0};
        VkRenderPassBeginInfo passInfo{};
        passInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        passInfo.renderPass = renderPass_;
        passInfo.framebuffer = framebuffer_;
        passInfo.renderArea = {{0, 0}, {kCubeTargetSize, kCubeTargetSize}};
        passInfo.clearValueCount = 2;
        passInfo.pClearValues = clears;
        vkCmdBeginRenderPass(commandBuffer_, &passInfo, VK_SUBPASS_CONTENTS_INLINE);

        VkViewport viewport{};
        viewport.width = static_cast<float>(kCubeTargetSize);
        viewport.height = static_cast<float>(kCubeTargetSize);
        viewport.maxDepth = 1.0f;
        vkCmdSetViewport(commandBuffer_, 0, 1, &viewport);
        VkRect2D scissor{};
        scissor.extent = {kCubeTargetSize, kCubeTargetSize};
        vkCmdSetScissor(commandBuffer_, 0, 1, &scissor);
        vkCmdBindPipeline(commandBuffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
        vkCmdBindDescriptorSets(commandBuffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_, 0, 1,
                                &descriptorSet_, 0, nullptr);
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(commandBuffer_, 0, 1, &vertexBuffer_, &offset);
        vkCmdBindIndexBuffer(commandBuffer_, indexBuffer_, 0, VK_INDEX_TYPE_UINT16);
        vkCmdDrawIndexed(commandBuffer_, 36, 1, 0, 0, 0);
        vkCmdEndRenderPass(commandBuffer_); // color -> SHADER_READ_ONLY_OPTIMAL
    }
    if (result == VK_SUCCESS) {
        colorBarrier(commandBuffer_, colorImage_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                     VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                     VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_ACCESS_TRANSFER_READ_BIT);
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {kCubeTargetSize, kCubeTargetSize, 1};
        vkCmdCopyImageToBuffer(commandBuffer_, colorImage_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               stagingBuffer_, 1, &region);
        colorBarrier(commandBuffer_, colorImage_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
                     VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT);
        result = vkEndCommandBuffer(commandBuffer_);
    }
    if (result == VK_SUCCESS) {
        VkSubmitInfo submitInfo{};
        submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submitInfo.commandBufferCount = 1;
        submitInfo.pCommandBuffers = &commandBuffer_;
        VkQueue queue = VK_NULL_HANDLE; // no queue accessor on VulkanRenderer; derive from public state
        vkGetDeviceQueue(renderer_.device(), renderer_.graphicsQueueFamily(), 0, &queue);
        result = vkQueueSubmit(queue, 1, &submitInfo, fence_);
    }
    if (result == VK_SUCCESS)
        result = vkWaitForFences(renderer_.device(), 1, &fence_, VK_TRUE, UINT64_MAX);
    if (result == VK_SUCCESS) {
        vkResetFences(renderer_.device(), 1, &fence_);
        const std::uint8_t* pixels = static_cast<const std::uint8_t*>(stagingMapped_);
        const std::uint32_t half = kCubeTargetSize / 2;
        const std::uint32_t centerOffset = (half * kCubeTargetSize + half) * 4;
        for (std::uint32_t c = 0; c < 4; ++c) {
            center[c] = pixels[centerOffset + c];
            corner[c] = pixels[c];
        }
        std::vector<std::uint32_t> packed;
        packed.reserve(static_cast<std::size_t>(kCubeTargetSize) * kCubeTargetSize);
        for (std::uint32_t i = 0; i < kCubeTargetSize * kCubeTargetSize; ++i) {
            std::uint32_t key = 0;
            std::memcpy(&key, pixels + i * 4, sizeof(key));
            packed.push_back(key);
        }
        std::sort(packed.begin(), packed.end());
        packed.erase(std::unique(packed.begin(), packed.end()), packed.end());
        distinct = static_cast<std::uint32_t>(packed.size());
    }

    std::printf("VERA_CUBE center=%u,%u,%u,%u corner=%u,%u,%u,%u distinct=%u result=%d\n", center[0],
                center[1], center[2], center[3], corner[0], corner[1], corner[2], corner[3], distinct,
                static_cast<int>(result));
    std::fflush(stdout);
    return result;
}

// Reverse order: pipeline, buffers, framebuffer/renderpass, images, pool/cmd, fence.
void VulkanCube::shutdown() {
    destroyPipelineObjects();
    const VkDevice device = renderer_.device();
    if (device == VK_NULL_HANDLE) {
        commandPool_ = VK_NULL_HANDLE;
        commandBuffer_ = VK_NULL_HANDLE;
        fence_ = VK_NULL_HANDLE;
        colorImage_ = VK_NULL_HANDLE;
        colorMemory_ = VK_NULL_HANDLE;
        colorView_ = VK_NULL_HANDLE;
        depthImage_ = VK_NULL_HANDLE;
        depthMemory_ = VK_NULL_HANDLE;
        depthView_ = VK_NULL_HANDLE;
        renderPass_ = VK_NULL_HANDLE;
        framebuffer_ = VK_NULL_HANDLE;
        stagingBuffer_ = VK_NULL_HANDLE;
        stagingMemory_ = VK_NULL_HANDLE;
        stagingMapped_ = nullptr;
        vertexBuffer_ = VK_NULL_HANDLE;
        vertexMemory_ = VK_NULL_HANDLE;
        vertexMapped_ = nullptr;
        indexBuffer_ = VK_NULL_HANDLE;
        indexMemory_ = VK_NULL_HANDLE;
        indexMapped_ = nullptr;
        uniformBuffer_ = VK_NULL_HANDLE;
        uniformMemory_ = VK_NULL_HANDLE;
        uniformMapped_ = nullptr;
        targetCreated_ = false;
        return;
    }
    vkDeviceWaitIdle(device);
    if (uniformBuffer_ != VK_NULL_HANDLE)
        vkDestroyBuffer(device, uniformBuffer_, nullptr);
    if (uniformMapped_ != nullptr)
        vkUnmapMemory(device, uniformMemory_);
    if (uniformMemory_ != VK_NULL_HANDLE)
        vkFreeMemory(device, uniformMemory_, nullptr);
    uniformBuffer_ = VK_NULL_HANDLE;
    uniformMemory_ = VK_NULL_HANDLE;
    uniformMapped_ = nullptr;
    if (indexBuffer_ != VK_NULL_HANDLE)
        vkDestroyBuffer(device, indexBuffer_, nullptr);
    if (indexMapped_ != nullptr)
        vkUnmapMemory(device, indexMemory_);
    if (indexMemory_ != VK_NULL_HANDLE)
        vkFreeMemory(device, indexMemory_, nullptr);
    indexBuffer_ = VK_NULL_HANDLE;
    indexMemory_ = VK_NULL_HANDLE;
    indexMapped_ = nullptr;
    if (vertexBuffer_ != VK_NULL_HANDLE)
        vkDestroyBuffer(device, vertexBuffer_, nullptr);
    if (vertexMapped_ != nullptr)
        vkUnmapMemory(device, vertexMemory_);
    if (vertexMemory_ != VK_NULL_HANDLE)
        vkFreeMemory(device, vertexMemory_, nullptr);
    vertexBuffer_ = VK_NULL_HANDLE;
    vertexMemory_ = VK_NULL_HANDLE;
    vertexMapped_ = nullptr;
    if (framebuffer_ != VK_NULL_HANDLE)
        vkDestroyFramebuffer(device, framebuffer_, nullptr);
    framebuffer_ = VK_NULL_HANDLE;
    if (renderPass_ != VK_NULL_HANDLE)
        vkDestroyRenderPass(device, renderPass_, nullptr);
    renderPass_ = VK_NULL_HANDLE;
    if (depthView_ != VK_NULL_HANDLE)
        vkDestroyImageView(device, depthView_, nullptr);
    depthView_ = VK_NULL_HANDLE;
    if (depthImage_ != VK_NULL_HANDLE)
        vkDestroyImage(device, depthImage_, nullptr);
    depthImage_ = VK_NULL_HANDLE;
    if (depthMemory_ != VK_NULL_HANDLE)
        vkFreeMemory(device, depthMemory_, nullptr);
    depthMemory_ = VK_NULL_HANDLE;
    if (colorView_ != VK_NULL_HANDLE)
        vkDestroyImageView(device, colorView_, nullptr);
    colorView_ = VK_NULL_HANDLE;
    if (colorImage_ != VK_NULL_HANDLE)
        vkDestroyImage(device, colorImage_, nullptr);
    colorImage_ = VK_NULL_HANDLE;
    if (colorMemory_ != VK_NULL_HANDLE)
        vkFreeMemory(device, colorMemory_, nullptr);
    colorMemory_ = VK_NULL_HANDLE;
    if (stagingBuffer_ != VK_NULL_HANDLE)
        vkDestroyBuffer(device, stagingBuffer_, nullptr);
    if (stagingMapped_ != nullptr)
        vkUnmapMemory(device, stagingMemory_);
    if (stagingMemory_ != VK_NULL_HANDLE)
        vkFreeMemory(device, stagingMemory_, nullptr);
    stagingBuffer_ = VK_NULL_HANDLE;
    stagingMemory_ = VK_NULL_HANDLE;
    stagingMapped_ = nullptr;
    if (commandPool_ != VK_NULL_HANDLE && commandBuffer_ != VK_NULL_HANDLE)
        vkFreeCommandBuffers(device, commandPool_, 1, &commandBuffer_);
    commandBuffer_ = VK_NULL_HANDLE;
    if (commandPool_ != VK_NULL_HANDLE)
        vkDestroyCommandPool(device, commandPool_, nullptr);
    commandPool_ = VK_NULL_HANDLE;
    if (fence_ != VK_NULL_HANDLE)
        vkDestroyFence(device, fence_, nullptr);
    fence_ = VK_NULL_HANDLE;
    targetCreated_ = false;
}

} // namespace Renderer
} // namespace RobloxPlatform
