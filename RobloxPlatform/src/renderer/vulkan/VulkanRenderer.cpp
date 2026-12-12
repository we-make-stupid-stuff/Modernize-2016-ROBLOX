// ================================
// 	ROBLOX ENGINE REWRITE
//
//	VulkanRenderer.cpp - offscreen device/target creation and clear proof.
//
//	TODOS: submit-failure fence recovery (see agents/vera.md)
// ================================

#include "RobloxPlatform/renderer/vulkan/VulkanRenderer.h"

#include <cstdint>
#include <cstdio>
#include <vector>

namespace RobloxPlatform {
namespace Renderer {
namespace {

// First memory type in typeBits carrying all `required` flags.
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

// Whole-image barrier (offscreen target is 1 mip x 1 layer, aspect COLOR).
void imageBarrier(VkCommandBuffer cmd, VkImage image, VkImageLayout oldLayout,
                  VkImageLayout newLayout, VkPipelineStageFlags srcStage,
                  VkPipelineStageFlags dstStage, VkAccessFlags srcAccess,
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
    vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1,
                         &barrier);
}

} // namespace

VulkanRenderer::VulkanRenderer() = default;

VulkanRenderer::~VulkanRenderer() {
    shutdown();
}

VkResult VulkanRenderer::createInstance() {
    if (instance_ != VK_NULL_HANDLE)
        return VK_SUCCESS;

    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "RobloxPlatformRendererVulkan";
    appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.pEngineName = "RobloxPlatformVulkan";
    appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.apiVersion = VK_API_VERSION_1_0; // old-tree precedent

    VkInstanceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.pApplicationInfo = &appInfo;
    // No extensions/layers: no surface in this skeleton.
    return vkCreateInstance(&info, nullptr, &instance_);
}

VkResult VulkanRenderer::createDevice() {
    if (device_ != VK_NULL_HANDLE)
        return VK_SUCCESS;
    VkResult result = createInstance();
    if (result != VK_SUCCESS)
        return result;

    std::uint32_t deviceCount = 0;
    result = vkEnumeratePhysicalDevices(instance_, &deviceCount, nullptr);
    if (result != VK_SUCCESS)
        return result;
    if (deviceCount == 0)
        return VK_ERROR_INITIALIZATION_FAILED;
    std::vector<VkPhysicalDevice> devices(deviceCount);
    result = vkEnumeratePhysicalDevices(instance_, &deviceCount, devices.data());
    if (result != VK_SUCCESS)
        return result;

    // Score DISCRETE+4/INTEGRATED+2, first GRAPHICS family, no present query.
    int bestScore = -1;
    VkPhysicalDevice best = VK_NULL_HANDLE;
    std::uint32_t bestFamily = 0;
    for (VkPhysicalDevice phys : devices) {
        std::uint32_t queueCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(phys, &queueCount, nullptr);
        std::vector<VkQueueFamilyProperties> queues(queueCount);
        if (queueCount != 0)
            vkGetPhysicalDeviceQueueFamilyProperties(phys, &queueCount, queues.data());
        for (std::uint32_t q = 0; q < queueCount; ++q) {
            if ((queues[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0)
                continue;
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(phys, &props);
            int score = 0;
            if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
                score += 4;
            else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU)
                score += 2;
            if (score > bestScore) {
                bestScore = score;
                best = phys;
                bestFamily = q;
            }
            break; // first GRAPHICS family per device is enough (old tree)
        }
    }
    if (best == VK_NULL_HANDLE)
        return VK_ERROR_INITIALIZATION_FAILED;
    physicalDevice_ = best;
    graphicsQueueFamily_ = bestFamily;

    float priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo{};
    queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queueInfo.queueFamilyIndex = graphicsQueueFamily_;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;

    VkDeviceCreateInfo deviceInfo{};
    deviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    deviceInfo.queueCreateInfoCount = 1;
    deviceInfo.pQueueCreateInfos = &queueInfo;
    // No device extensions (no swapchain without a surface), no features.
    result = vkCreateDevice(physicalDevice_, &deviceInfo, nullptr, &device_);
    if (result != VK_SUCCESS) {
        physicalDevice_ = VK_NULL_HANDLE;
        return result;
    }
    vkGetDeviceQueue(device_, graphicsQueueFamily_, 0, &queue_);

    // Pool/cmd/fence/semaphore; any failure tears down to clean state.
    VkCommandPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolInfo.queueFamilyIndex = graphicsQueueFamily_;
    result = vkCreateCommandPool(device_, &poolInfo, nullptr, &commandPool_);
    if (result == VK_SUCCESS) {
        VkCommandBufferAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocInfo.commandPool = commandPool_;
        allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocInfo.commandBufferCount = 1;
        result = vkAllocateCommandBuffers(device_, &allocInfo, &commandBuffer_);
    }
    if (result == VK_SUCCESS) {
        VkFenceCreateInfo fenceInfo{};
        fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        result = vkCreateFence(device_, &fenceInfo, nullptr, &fence_);
    }
    if (result == VK_SUCCESS) {
        VkSemaphoreCreateInfo semaphoreInfo{};
        semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        result = vkCreateSemaphore(device_, &semaphoreInfo, nullptr, &semaphore_);
    }
    if (result != VK_SUCCESS)
        shutdown();
    return result;
}

VkResult VulkanRenderer::createOffscreenTarget() {
    if (image_ != VK_NULL_HANDLE)
        return VK_SUCCESS;
    VkResult result = createDevice();
    if (result != VK_SUCCESS)
        return result;

    const VkDeviceSize stagingSize =
        static_cast<VkDeviceSize>(kOffscreenSize) * kOffscreenSize * 4;

    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
    imageInfo.extent = {kOffscreenSize, kOffscreenSize, 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                      VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                      VK_IMAGE_USAGE_SAMPLED_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    result = vkCreateImage(device_, &imageInfo, nullptr, &image_);
    if (result == VK_SUCCESS) {
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device_, image_, &requirements);
        result = allocateMemory(device_, physicalDevice_, requirements,
                                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, imageMemory_);
    }
    if (result == VK_SUCCESS)
        result = vkBindImageMemory(device_, image_, imageMemory_, 0);
    if (result == VK_SUCCESS) {
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = image_;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
        viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        result = vkCreateImageView(device_, &viewInfo, nullptr, &imageView_);
    }

    if (result == VK_SUCCESS) {
        VkAttachmentDescription attachment{};
        attachment.format = VK_FORMAT_R8G8B8A8_UNORM;
        attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachment.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        VkAttachmentReference colorRef{};
        colorRef.attachment = 0;
        colorRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &colorRef;

        // External sync both ways for the following transfer copy.
        VkSubpassDependency deps[2]{};
        deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        deps[0].dstSubpass = 0;
        deps[0].srcStageMask = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
        deps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        deps[0].srcAccessMask = VK_ACCESS_MEMORY_READ_BIT;
        deps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        deps[0].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
        deps[1].srcSubpass = 0;
        deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        deps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        deps[1].dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT;
        deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        deps[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        deps[1].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;

        VkRenderPassCreateInfo renderPassInfo{};
        renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        renderPassInfo.attachmentCount = 1;
        renderPassInfo.pAttachments = &attachment;
        renderPassInfo.subpassCount = 1;
        renderPassInfo.pSubpasses = &subpass;
        renderPassInfo.dependencyCount = 2;
        renderPassInfo.pDependencies = deps;
        result = vkCreateRenderPass(device_, &renderPassInfo, nullptr, &renderPass_);
    }
    if (result == VK_SUCCESS) {
        VkFramebufferCreateInfo framebufferInfo{};
        framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        framebufferInfo.renderPass = renderPass_;
        framebufferInfo.attachmentCount = 1;
        framebufferInfo.pAttachments = &imageView_;
        framebufferInfo.width = kOffscreenSize;
        framebufferInfo.height = kOffscreenSize;
        framebufferInfo.layers = 1;
        result = vkCreateFramebuffer(device_, &framebufferInfo, nullptr, &framebuffer_);
    }

    if (result == VK_SUCCESS) {
        VkBufferCreateInfo bufferInfo{};
        bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bufferInfo.size = stagingSize;
        bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        result = vkCreateBuffer(device_, &bufferInfo, nullptr, &stagingBuffer_);
    }
    if (result == VK_SUCCESS) {
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device_, stagingBuffer_, &requirements);
        result = allocateMemory(device_, physicalDevice_, requirements,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                stagingMemory_);
    }
    if (result == VK_SUCCESS)
        result = vkBindBufferMemory(device_, stagingBuffer_, stagingMemory_, 0);

    if (result != VK_SUCCESS)
        shutdown();
    return result;
}

VkResult VulkanRenderer::runOffscreenClearProof() {
    VkResult result = createOffscreenTarget();
    std::uint32_t clearAvg = 0;
    std::uint32_t center[4] = {0, 0, 0, 0};

    if (result == VK_SUCCESS)
        result = vkResetCommandBuffer(commandBuffer_, 0);
    if (result == VK_SUCCESS) {
        VkCommandBufferBeginInfo beginInfo{};
        beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        result = vkBeginCommandBuffer(commandBuffer_, &beginInfo);
    }
    if (result == VK_SUCCESS) {
        VkClearValue clearValue{};
        clearValue.color = {{1.0f, 1.0f, 1.0f, 1.0f}}; // opaque white
        VkRenderPassBeginInfo passInfo{};
        passInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        passInfo.renderPass = renderPass_;
        passInfo.framebuffer = framebuffer_;
        passInfo.renderArea = {{0, 0}, {kOffscreenSize, kOffscreenSize}};
        passInfo.clearValueCount = 1;
        passInfo.pClearValues = &clearValue;
        vkCmdBeginRenderPass(commandBuffer_, &passInfo,
                             VK_SUBPASS_CONTENTS_INLINE);
        vkCmdEndRenderPass(commandBuffer_); // -> SHADER_READ_ONLY_OPTIMAL
    }
    if (result == VK_SUCCESS) {
        // Clear wrote as COLOR_ATTACHMENT; hand off to the transfer copy.
        imageBarrier(commandBuffer_, image_,
                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                     VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                     VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                     VK_PIPELINE_STAGE_TRANSFER_BIT,
                     VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_ACCESS_TRANSFER_READ_BIT);
        VkBufferImageCopy region{};
        region.bufferOffset = 0;
        region.bufferRowLength = 0; // tightly packed
        region.bufferImageHeight = 0;
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {kOffscreenSize, kOffscreenSize, 1};
        vkCmdCopyImageToBuffer(commandBuffer_, image_,
                               VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               stagingBuffer_, 1, &region);
        imageBarrier(commandBuffer_, image_,
                     VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                     VK_PIPELINE_STAGE_TRANSFER_BIT,
                     VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                     VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT);
        result = vkEndCommandBuffer(commandBuffer_);
    }
    if (result == VK_SUCCESS) {
        VkSubmitInfo submitInfo{};
        submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submitInfo.commandBufferCount = 1;
        submitInfo.pCommandBuffers = &commandBuffer_;
        const bool signalSemaphore = !semaphoreSignalled_;
        if (signalSemaphore) { // binary semaphore signals once (header)
            submitInfo.signalSemaphoreCount = 1;
            submitInfo.pSignalSemaphores = &semaphore_;
        }
        result = vkQueueSubmit(queue_, 1, &submitInfo, fence_);
        if (result == VK_SUCCESS && signalSemaphore)
            semaphoreSignalled_ = true;
    }
    if (result == VK_SUCCESS)
        result = vkWaitForFences(device_, 1, &fence_, VK_TRUE, UINT64_MAX);
    if (result == VK_SUCCESS) {
        vkResetFences(device_, 1, &fence_);
        const VkDeviceSize stagingSize =
            static_cast<VkDeviceSize>(kOffscreenSize) * kOffscreenSize * 4;
        void* mapped = nullptr;
        result = vkMapMemory(device_, stagingMemory_, 0, stagingSize, 0, &mapped);
        if (result == VK_SUCCESS) {
            const std::uint8_t* pixels = static_cast<const std::uint8_t*>(mapped);
            std::uint64_t sum = 0;
            const std::uint32_t byteCount = kOffscreenSize * kOffscreenSize * 4;
            for (std::uint32_t i = 0; i < byteCount; ++i)
                sum += pixels[i];
            clearAvg = static_cast<std::uint32_t>(sum / byteCount);
            const std::uint32_t half = kOffscreenSize / 2;
            const std::uint32_t centerOffset =
                (half * kOffscreenSize + half) * 4;
            for (std::uint32_t c = 0; c < 4; ++c)
                center[c] = pixels[centerOffset + c];
            vkUnmapMemory(device_, stagingMemory_);
        }
    }

    std::printf("VERA_SKELETON clearAvg=%u center=%u,%u,%u,%u result=%d\n",
                clearAvg, center[0], center[1], center[2], center[3],
                static_cast<int>(result));
    std::fflush(stdout);
    return result;
}

void VulkanRenderer::shutdown() {
    // Teardown order: swapchain, device, surface, instance.
    teardownSwapchain();
    teardownDeviceObjects();
    destroySurface(instance_, surface_);
    surface_ = VK_NULL_HANDLE;
    nativeWindow_ = nullptr;
    if (instance_ != VK_NULL_HANDLE) {
        vkDestroyInstance(instance_, nullptr);
        instance_ = VK_NULL_HANDLE;
    }
    instanceHasSurfaceExtension_ = false;
}

void VulkanRenderer::teardownDeviceObjects() {
    if (device_ != VK_NULL_HANDLE)
        vkDeviceWaitIdle(device_);
    if (device_ != VK_NULL_HANDLE && commandPool_ != VK_NULL_HANDLE &&
        commandBuffer_ != VK_NULL_HANDLE)
        vkFreeCommandBuffers(device_, commandPool_, 1, &commandBuffer_);
    commandBuffer_ = VK_NULL_HANDLE;

    if (device_ != VK_NULL_HANDLE) {
        if (stagingBuffer_ != VK_NULL_HANDLE)
            vkDestroyBuffer(device_, stagingBuffer_, nullptr);
        stagingBuffer_ = VK_NULL_HANDLE;
        if (stagingMemory_ != VK_NULL_HANDLE)
            vkFreeMemory(device_, stagingMemory_, nullptr);
        stagingMemory_ = VK_NULL_HANDLE;
        if (framebuffer_ != VK_NULL_HANDLE)
            vkDestroyFramebuffer(device_, framebuffer_, nullptr);
        framebuffer_ = VK_NULL_HANDLE;
        if (renderPass_ != VK_NULL_HANDLE)
            vkDestroyRenderPass(device_, renderPass_, nullptr);
        renderPass_ = VK_NULL_HANDLE;
        if (imageView_ != VK_NULL_HANDLE)
            vkDestroyImageView(device_, imageView_, nullptr);
        imageView_ = VK_NULL_HANDLE;
        if (image_ != VK_NULL_HANDLE)
            vkDestroyImage(device_, image_, nullptr);
        image_ = VK_NULL_HANDLE;
        if (imageMemory_ != VK_NULL_HANDLE)
            vkFreeMemory(device_, imageMemory_, nullptr);
        imageMemory_ = VK_NULL_HANDLE;
        if (semaphore_ != VK_NULL_HANDLE)
            vkDestroySemaphore(device_, semaphore_, nullptr);
        semaphore_ = VK_NULL_HANDLE;
        semaphoreSignalled_ = false;
        if (fence_ != VK_NULL_HANDLE)
            vkDestroyFence(device_, fence_, nullptr);
        fence_ = VK_NULL_HANDLE;
        if (commandPool_ != VK_NULL_HANDLE)
            vkDestroyCommandPool(device_, commandPool_, nullptr);
        commandPool_ = VK_NULL_HANDLE;
        skyCube_.destroy(device_); // CLAIM #102: device-lifetime sky cube dies just before the device
        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
    }
    queue_ = VK_NULL_HANDLE;
    physicalDevice_ = VK_NULL_HANDLE;
    graphicsQueueFamily_ = 0;
    presentQueueFamily_ = 0;
    devicePresentCapable_ = false;
    // instance_/surface_ survive for the present-device recreate path.
}

} // namespace Renderer
} // namespace RobloxPlatform
