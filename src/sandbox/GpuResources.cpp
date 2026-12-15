#include "sandbox/GpuResources.hpp"
#include "sandbox/NeuralSamples.hpp"
#include "rhi/RenderGraphExecutor.hpp"
#include <algorithm>
#include <cmath>

namespace vsb {
GpuImage allocateImage(const VulkanContext& gpu, DeletionQueue& cleanup, VkExtent2D extent,
    VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect, std::uint32_t levels, bool cube) {
    const VkImageCreateFlags flags = cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
    VkImageFormatProperties limits{};
    if (gpu.surface && !(usage & VK_IMAGE_USAGE_SAMPLED_BIT)) {
        VkImageFormatProperties supported{};
        if (vkGetPhysicalDeviceImageFormatProperties(gpu.physical, format, VK_IMAGE_TYPE_2D,
                VK_IMAGE_TILING_OPTIMAL, usage | VK_IMAGE_USAGE_SAMPLED_BIT, flags, &supported) == VK_SUCCESS &&
            extent.width <= supported.maxExtent.width && extent.height <= supported.maxExtent.height)
            usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    }
    VK_CHECK(vkGetPhysicalDeviceImageFormatProperties(gpu.physical, format, VK_IMAGE_TYPE_2D,
        VK_IMAGE_TILING_OPTIMAL, usage, flags, &limits));
    if (extent.width > limits.maxExtent.width || extent.height > limits.maxExtent.height || levels > limits.maxMipLevels || (cube && limits.maxArrayLayers < 6))
        throw std::runtime_error("Image extent exceeds format limits");

    GpuImage image;
    image.extent = extent;
    image.format = format;
    image.inspectable = (usage & VK_IMAGE_USAGE_SAMPLED_BIT) != 0;
    image.aspect = aspect;

    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.flags = flags;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {extent.width, extent.height, 1};
    info.mipLevels = levels;
    info.arrayLayers = cube ? 6 : 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    VmaAllocation allocation = nullptr;
    VK_CHECK(vmaCreateImage(gpu.allocator, &info, &memory, &image.image, &allocation, nullptr));
    cleanup.push([allocator = gpu.allocator, handle = image.image, allocation] {
        vmaDestroyImage(allocator, handle, allocation);
    });

    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = image.image;
    view.viewType = cube ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
    view.format = format;
    view.subresourceRange = {aspect, 0, levels, 0, info.arrayLayers};
    VK_CHECK(vkCreateImageView(gpu.device, &view, nullptr, &image.view));
    cleanup.push([device = gpu.device, handle = image.view] { vkDestroyImageView(device, handle, nullptr); });
    return image;
}

GpuResources::GpuResources(const VulkanContext& gpu, const Manifest& manifest, const DrawImage& draw,
    TextureCache& cache, const GpuResources* previous, bool force) {
    if (std::ranges::any_of(manifest.passes, [](const PassSpec& pass) {
            return pass.render2D || !pass.sampled.empty();
        }))
        fieldSampler = std::make_shared<TextureSampler>(gpu.device, VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 1);
    if (std::ranges::any_of(manifest.passes, &PassSpec::render2D))
        whiteTexture = makeWhiteTexture(gpu, fieldSampler);
    images["final"].images[0] = {draw.image, draw.view(), draw.extent, drawFormat};
    for (const auto& [name, spec] : manifest.resources) {
        auto& resource = images[name];
        resource.pingPong = spec.pingPong;
        const auto format = spec.depth() ? VK_FORMAT_D32_SFLOAT : spec.format == "r32f" ? VK_FORMAT_R32_SFLOAT :
            spec.format == "rgba8" ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_R16G16B16A16_SFLOAT;
        const double width = spec.extent ? (*spec.extent)[0] : std::max(1.0, std::round(draw.extent.width * spec.scale));
        const double height = spec.extent ? (*spec.extent)[1] : std::max(1.0, std::round(draw.extent.height * spec.scale));
        const bool attachment = std::ranges::any_of(manifest.passes, [&](const PassSpec& pass) {
            return pass.graphics && std::ranges::find(pass.outputs, name) != pass.outputs.end();
        });
        VkImageUsageFlags usage = spec.depth() ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT :
                                                   VK_IMAGE_USAGE_STORAGE_BIT;
        if (std::ranges::any_of(manifest.passes, [&](const PassSpec& pass) {
                return std::ranges::find(pass.sampled, name) != pass.sampled.end();
            }))
            usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
        if (spec.depth() && !depthSampler)
            depthSampler = std::make_shared<TextureSampler>(gpu.device, VK_FILTER_NEAREST,
                VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, 1);
        if (attachment)
            usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if (spec.pingPong)
            usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        VkImageFormatProperties limits{};
        VK_CHECK(vkGetPhysicalDeviceImageFormatProperties(gpu.physical, format, VK_IMAGE_TYPE_2D,
            VK_IMAGE_TILING_OPTIMAL, usage, 0, &limits));
        if (width > limits.maxExtent.width || height > limits.maxExtent.height)
            throw ExperimentError({displayPath(manifest.path), spec.line, "Scaled image exceeds GPU size limits"});
        const VkExtent2D extent{static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)};
        resource.images[0] = allocateImage(gpu, cleanup_, extent, format, usage,
            spec.depth() ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT);
        if (spec.pingPong)
            resource.images[1] = allocateImage(gpu, cleanup_, extent, format, usage, VK_IMAGE_ASPECT_COLOR_BIT);
    }

    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(gpu.physical, &properties);
    for (const auto& [name, spec] : manifest.textures) {
        try {
            textures.emplace(name, cache.get(gpu, spec, force));
        } catch (const std::exception& error) {
            throw ExperimentError({displayPath(manifest.path), spec.line,
                "Texture '" + name + "' (" + displayPath(spec.path) + "): " + error.what()});
        }
    }
    for (const auto& [name, spec] : manifest.buffers) {
        auto& buffer = buffers[name];
        buffer.count = spec.count;
        buffer.stride = spec.stride;
        buffer.zero = spec.zero;
        buffer.bytes = VkDeviceSize{spec.count} * spec.stride;
        if (!spec.initFile.empty()) {
            try {
                auto file = assetFile(spec.initFile);
                if (file.bytes % spec.stride)
                    throw std::runtime_error("File size is not a multiple of stride");
                if (spec.count && file.bytes != buffer.bytes)
                    throw std::runtime_error("File size differs from count * stride");
                if (file.bytes > properties.limits.maxStorageBufferRange)
                    throw std::runtime_error("File exceeds maxStorageBufferRange");
                if (previous && !force && !manifest.neuralSdf) {
                    const auto cached = previous->buffers.find(name);
                    if (cached != previous->buffers.end() && cached->second.binary &&
                        cached->second.binary->file == file && cached->second.stride == spec.stride)
                        buffer = cached->second;
                }
                buffer.count = static_cast<std::uint32_t>(file.bytes / spec.stride);
                buffer.bytes = file.bytes;
                const auto relative = spec.initFile.lexically_relative(manifest.path.parent_path());
                buffer.source = displayPath(relative.empty() ? spec.initFile : relative);
                if (!buffer.binary)
                    buffer.binary = std::make_shared<BinaryBuffer>(gpu, std::move(file), spec.stride);
                if (manifest.neuralSdf && name == "weights" &&
                    (!buffer.binary->model || !(manifest.neural3D ?
                        buffer.binary->model->supportsSdf3D() : buffer.binary->model->supportsSdfTraining())))
                    throw std::runtime_error(manifest.neural3D ? "Expected XYZ 27-32-32-1 SiLU VSBN" : "Expected Fourier XY 10-16-16-1 SiLU VSBN model");
                buffer.bytes = buffer.binary->gpuBytes;
                buffer.count = static_cast<std::uint32_t>(buffer.bytes / spec.stride);
                buffer.handle = buffer.binary->deviceBuffer;
            } catch (const std::exception& error) {
                throw ExperimentError({displayPath(manifest.path), spec.line,
                    "Buffer '" + name + "' init_file (" + displayPath(spec.initFile) + "): " + error.what()});
            }
            continue;
        }
        if (manifest.neuralSdf && name == "weights")
            throw ExperimentError({displayPath(manifest.path), spec.line, "Expected VSBN init_file"});
        if (buffer.bytes > properties.limits.maxStorageBufferRange)
            throw ExperimentError({displayPath(manifest.path), spec.line, "Buffer exceeds maxStorageBufferRange"});
        VkBufferCreateInfo create{};
        create.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        create.size = buffer.bytes;
        create.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                       VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        if (manifest.neuralSdf && name == "summary")
            create.usage |= VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        VmaAllocationCreateInfo memory{};
        memory.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        const bool dataset = manifest.neural3D && name == "dataset";
        if (dataset) {
            buffer.zero = false;
            memory.usage = VMA_MEMORY_USAGE_AUTO;
            memory.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
        }
        VmaAllocation allocation = nullptr;
        VK_CHECK(vmaCreateBuffer(gpu.allocator, &create, &memory, &buffer.handle, &allocation, nullptr));
        cleanup_.push([allocator = gpu.allocator, handle = buffer.handle, allocation] {
            vmaDestroyBuffer(allocator, handle, allocation);
        });
        if (dataset) {
            const auto data = neuralSamples(manifest.neuralMesh);
            if (data.size()*sizeof(data.front()) != buffer.bytes) throw std::runtime_error("Invalid dataset size");
            VK_CHECK(vmaCopyMemoryToAllocation(gpu.allocator,data.data(),allocation,0,buffer.bytes));
        }
    }
}

std::vector<rg::UseOf> GpuResources::initialUses(bool force) const {
    std::vector<rg::UseOf> uses;
    for (const auto& [name, buffer] : buffers) {
        if (buffer.binary && (!buffer.initialized || force))
            uses.push_back({name, rg::Use::transfer_dst, rg::copy});
        if (buffer.zero)
            uses.push_back({name, rg::Use::transfer_dst, rg::clear});
    }
    for (const auto& [name, resource] : images) {
        if (resource.pingPong) {
            uses.push_back({name, rg::Use::transfer_dst, rg::clear});
            uses.push_back({name, rg::Use::transfer_dst, rg::clear, false, true});
        }
    }
    return uses;
}

void GpuResources::reset(VkCommandBuffer commands, bool explicitReset, const rg::Graph& graph,
                        rg::Planner& planner, const RenderGraphExecutor& executor) {
    for (auto& [name, resource] : images) {
        if (resource.pingPong)
            planner.current[name] = resource.current = 0;
    }
    executor.apply(commands, planner.before(graph, initialUses(explicitReset)), *this);
    for (auto& [name, buffer] : buffers) {
        if (buffer.binary && (!buffer.initialized || explicitReset)) {
            VkBufferCopy copy{0, 0, buffer.bytes};
            vkCmdCopyBuffer(commands, buffer.binary->initialData, buffer.handle, 1, &copy);
            buffer.initialized = true;
        }
        if (buffer.zero)
            vkCmdFillBuffer(commands, buffer.handle, 0, VK_WHOLE_SIZE, 0);
    }
    for (auto& [name, resource] : images) {
        if (!resource.pingPong)
            continue;
        constexpr VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        constexpr VkClearColorValue zero{};
        for (auto& image : resource.images)
            vkCmdClearColorImage(commands, image.image, image.layout, &zero, 1, &range);
    }
}
}
