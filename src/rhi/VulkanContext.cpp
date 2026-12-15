#include "rhi/VulkanContext.hpp"
#include "core/Report.hpp"
#include <SDL3/SDL_vulkan.h>
#include <VkBootstrap.h>

namespace vsb {
namespace {
template<class T>
T require(vkb::Result<T> result, const char* operation) {
    if (!result)
        throw std::runtime_error(std::string(operation) + ": " + result.error().message());
    return std::move(result.value());
}

VKAPI_ATTR VkBool32 VKAPI_CALL onValidation(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT type, const VkDebugUtilsMessengerCallbackDataEXT* data,
    void* user) noexcept {
    // Other layers and the loader can issue compatibility warnings unrelated to this engine.
    if (severity == VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ||
        (type & (VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                 VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT))) {
        try {
            const auto* pass = data->cmdBufLabelCount ? data->pCmdBufLabels[0].pLabelName : nullptr;
            static_cast<Report*>(user)->validation(data->pMessage, data->pMessageIdName ? data->pMessageIdName : "",
                                                   pass ? pass : "");
        } catch (...) {
            return VK_FALSE;
        }
    }
    return VK_FALSE;
}
}

VulkanContext::VulkanContext(SDL_Window* window, Report& report) {
    VK_CHECK(volkInitialize());
    vkb::InstanceBuilder builder(vkGetInstanceProcAddr);
    builder.set_app_name("virtualSandbox").require_api_version(1, 3, 0)
        .set_headless(window == nullptr)
        .enable_validation_layers()
        .set_debug_callback(onValidation)
        .set_debug_callback_user_data_pointer(&report)
        .set_debug_messenger_severity(VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                      VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
        .set_debug_messenger_type(VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                                  VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                  VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT)
        .add_validation_feature_enable(VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT);
    if (window) {
        Uint32 count = 0;
        const auto extensions = SDL_Vulkan_GetInstanceExtensions(&count);
        if (!extensions)
            throw std::runtime_error(SDL_GetError());
        builder.enable_extensions(count, extensions);
    }

    const auto builtInstance = require(builder.build(), "Create Vulkan 1.3 instance");
    instance = builtInstance.instance;
    volkLoadInstance(instance);
    cleanup_.push([builtInstance] { vkb::destroy_instance(builtInstance); });

    if (window) {
        if (!SDL_Vulkan_CreateSurface(window, instance, nullptr, &surface))
            throw std::runtime_error(SDL_GetError());
        cleanup_.push([this] { SDL_Vulkan_DestroySurface(instance, surface, nullptr); });
    }

    VkPhysicalDeviceVulkan12Features features12{};
    features12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    features12.bufferDeviceAddress = VK_TRUE;
    features12.descriptorIndexing = VK_TRUE;
    VkPhysicalDeviceVulkan13Features features13{};
    features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    features13.dynamicRendering = VK_TRUE;
    features13.synchronization2 = VK_TRUE;

    vkb::PhysicalDeviceSelector selector(builtInstance);
    selector.set_minimum_version(1, 3)
        .require_present(window != nullptr)
        .set_required_features_12(features12)
        .set_required_features_13(features13);
    if (window)
        selector.set_surface(surface);

    auto selected = require(selector.select(vkb::DeviceSelectionMode::only_fully_suitable),
                                  "Select Vulkan 1.3 device");
    if (window || report.telemetry || SDL_getenv("VSB_FRAME_CSV"))
        memoryBudgetSupported_ = selected.enable_extension_if_present(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    physical = selected.physical_device;
    vkGetPhysicalDeviceProperties(physical, &adapterProperties);
    cooperativeMatrix = selected.is_extension_present("VK_KHR_cooperative_matrix");
    VkPhysicalDeviceVulkan11Features access{};
    access.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
    access.storageBuffer16BitAccess = access.uniformAndStorageBuffer16BitAccess = VK_TRUE;
    features12.shaderFloat16 = VK_TRUE;
    // vk-bootstrap queries support before merging each feature node.
    surfaceHalf = !SDL_getenv("VSB_SURFACE_FP32") &&
                  selected.enable_extension_features_if_present(access) &&
                  selected.enable_extension_features_if_present(features12);
    report.gpu = selected.name;
    const auto builtDevice = require(vkb::DeviceBuilder(selected).build(), "Create Vulkan device");
    device = builtDevice.device;
    volkLoadDevice(device);
    cleanup_.push([builtDevice] { vkb::destroy_device(builtDevice); });
    queue = require(builtDevice.get_queue(vkb::QueueType::graphics), "Find graphics queue");
    queueFamily = require(builtDevice.get_queue_index(vkb::QueueType::graphics), "Find graphics queue family");
    if (window)
        presentFamily = require(builtDevice.get_queue_index(vkb::QueueType::present), "Find present queue family");

    VmaVulkanFunctions functions{};
    functions.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
    functions.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
    VmaAllocatorCreateInfo info{};
    info.flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
    info.instance = instance;
    info.physicalDevice = physical;
    info.device = device;
    info.vulkanApiVersion = VK_API_VERSION_1_3;
    info.pVulkanFunctions = &functions;
    VK_CHECK(vmaCreateAllocator(&info, &allocator));
    cleanup_.push([this] { vmaDestroyAllocator(allocator); });
}

VulkanContext::~VulkanContext() {
    if (device)
        vkDeviceWaitIdle(device);
}

MemoryBudget VulkanContext::memoryBudget() const {
    VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{};
    budget.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT;
    VkPhysicalDeviceMemoryProperties2 properties{};
    properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2;
    if (memoryBudgetSupported_)
        properties.pNext = &budget;
    vkGetPhysicalDeviceMemoryProperties2(physical, &properties);
    MemoryBudget result;
    result.available = memoryBudgetSupported_;
    for (std::uint32_t i = 0; i < properties.memoryProperties.memoryHeapCount; ++i) {
        const auto& heap = properties.memoryProperties.memoryHeaps[i];
        if (heap.flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) {
            result.capacity += heap.size;
            if (memoryBudgetSupported_) {
                result.used += budget.heapUsage[i];
                result.budget += budget.heapBudget[i];
            }
        }
    }
    return result;
}
}
