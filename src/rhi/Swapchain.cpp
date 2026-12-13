#include "rhi/Swapchain.hpp"
#include <VkBootstrap.h>

namespace vsb {
Swapchain::Swapchain(const VulkanContext& gpu, VkExtent2D requested) : gpu_(gpu) {
    VkSurfaceCapabilitiesKHR caps{};
    VK_CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu.physical, gpu.surface, &caps));
    if (caps.currentExtent.width == 0 || caps.currentExtent.height == 0)
        return;

    vkGetDeviceQueue(gpu.device, gpu.presentFamily, 0, &presentQueue_);
    vkb::SwapchainBuilder builder(gpu.physical, gpu.device, gpu.surface, gpu.queueFamily, gpu.presentFamily);
    builder
        .set_desired_extent(requested.width, requested.height)
        .set_desired_min_image_count(vkb::SwapchainBuilder::DOUBLE_BUFFERING)
        .set_desired_present_mode(VK_PRESENT_MODE_FIFO_KHR)
        .set_desired_format({VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR})
        .add_fallback_format({VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR})
        .set_image_usage_flags(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
    auto result = builder.build();
    if (!result) {
        if (result.vk_result() == VK_ERROR_OUT_OF_DATE_KHR)
            return;
        throw std::runtime_error("Create swapchain: " + result.error().message());
    }

    auto chain = result.value();
    handle_ = chain.swapchain;
    cleanup_.push([chain] { vkb::destroy_swapchain(chain); });


    extent = chain.extent;
    presentMode = chain.present_mode;
    format = chain.image_format;
    auto chainImages = chain.get_images();
    if (!chainImages)
        throw std::runtime_error("Read swapchain images: " + chainImages.error().message());
    images = std::move(chainImages.value());
    auto imageViews = chain.get_image_views();
    if (!imageViews)
        throw std::runtime_error("Create swapchain views: " + imageViews.error().message());
    views = std::move(imageViews.value());
    cleanup_.push([chain, this]() mutable { chain.destroy_image_views(views); });
    finished.reserve(images.size());
    VkSemaphoreCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    for (std::size_t index = 0; index < images.size(); ++index) {
        VkSemaphore signal = VK_NULL_HANDLE;
        VK_CHECK(vkCreateSemaphore(gpu.device, &info, nullptr, &signal));
        cleanup_.push([device = gpu.device, signal] { vkDestroySemaphore(device, signal, nullptr); });
        finished.push_back(signal);
    }
}

VkResult Swapchain::acquire(VkSemaphore available, std::uint32_t& index) const {
    // A finite wait keeps the SDL event loop responsive if presentation stalls.
    constexpr std::uint64_t timeoutNs = 50'000'000;
    return vkAcquireNextImageKHR(gpu_.device, handle_, timeoutNs, available, VK_NULL_HANDLE, &index);
}

VkResult Swapchain::present(std::uint32_t index) const {
    VkPresentInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &finished[index];
    info.swapchainCount = 1;
    info.pSwapchains = &handle_;
    info.pImageIndices = &index;
    return vkQueuePresentKHR(presentQueue_, &info);
}
}
