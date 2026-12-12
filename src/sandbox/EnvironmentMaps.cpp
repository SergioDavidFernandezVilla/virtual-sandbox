#include "sandbox/EnvironmentMaps.hpp"
#include "sandbox/GraphicsPipeline.hpp"
#include "scene/SceneSerializer.hpp"
#include "rhi/Frame.hpp"
#include <glm/geometric.hpp>
#include <algorithm>

namespace vsb {
namespace {
struct Product {
    std::shared_ptr<TextureAsset> texture;
    VkImage image;
};

Product allocate(const VulkanContext& gpu, std::uint32_t size, VkFormat format, std::uint32_t levels, bool cube) {
    auto texture = std::make_shared<TextureAsset>();
    texture->extent = {size, size};
    texture->format = format;
    texture->levels = levels;
    texture->cube = cube;
    const auto image = allocateImage(gpu, texture->cleanup, texture->extent, format,
        VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, levels, cube);
    texture->view = image.view;
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(gpu.physical, format, &properties);
    const auto filter = properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT ?
        VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    texture->sampler = std::make_shared<TextureSampler>(gpu.device, filter, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, levels);
    return {std::move(texture), image.image};
}

VkImageView writable(const VulkanContext& gpu, DeletionQueue& cleanup, const Product& product, unsigned mip) {
    VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    info.image = product.image;
    info.viewType = product.texture->cube ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
    info.format = product.texture->format;
    info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 1, 0, product.texture->cube ? 6u : 1u};
    VkImageView view = VK_NULL_HANDLE;
    VK_CHECK(vkCreateImageView(gpu.device, &info, nullptr, &view));
    cleanup.push([device = gpu.device, view] { vkDestroyImageView(device, view, nullptr); });
    return view;
}

void barrier(VkCommandBuffer commands, const Product& image, bool complete, bool intermediate) {
    VkImageMemoryBarrier2 transition{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    transition.srcStageMask = complete ? VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT : VK_PIPELINE_STAGE_2_NONE;
    transition.srcAccessMask = complete ? VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT : VK_ACCESS_2_NONE;
    transition.dstStageMask = complete && !intermediate ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT :
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | (complete ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT : 0);
    transition.dstAccessMask = complete ? VK_ACCESS_2_SHADER_SAMPLED_READ_BIT : VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    transition.oldLayout = complete ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED;
    transition.newLayout = complete ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_GENERAL;
    transition.srcQueueFamilyIndex = transition.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    transition.image = image.image;
    transition.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, image.texture->levels, 0, image.texture->cube ? 6u : 1u};
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &transition;
    vkCmdPipelineBarrier2(commands, &dependency);
}

struct Compute {
    VkDescriptorSetLayout set = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
};

Compute makeCompute(const VulkanContext& gpu, DeletionQueue& cleanup, ShaderCompiler& compiler,
                    const char* shader, bool sampled) {
    const VkDescriptorSetLayoutBinding bindings[]{
        {0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};
    Compute result;
    VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    set.bindingCount = sampled ? 2 : 1;
    set.pBindings = bindings;
    VK_CHECK(vkCreateDescriptorSetLayout(gpu.device, &set, nullptr, &result.set));
    cleanup.push([device = gpu.device, handle = result.set] { vkDestroyDescriptorSetLayout(device, handle, nullptr); });
    const VkPushConstantRange push{VK_SHADER_STAGE_COMPUTE_BIT, 0, 16};
    VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &result.set;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    VK_CHECK(vkCreatePipelineLayout(gpu.device, &layout, nullptr, &result.layout));
    cleanup.push([device = gpu.device, handle = result.layout] { vkDestroyPipelineLayout(device, handle, nullptr); });
    const auto& binary = compiler.compile(shaderPathFromUtf8(VSB_RENDER_2D_SHADER_DIR) / shader);
    VkComputePipelineCreateInfo pipeline{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    pipeline.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    pipeline.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    pipeline.stage.module = shaderModule(gpu, cleanup, binary);
    pipeline.stage.pName = binary.entry;
    pipeline.layout = result.layout;
    VK_CHECK(vkCreateComputePipelines(gpu.device, VK_NULL_HANDLE, 1, &pipeline, nullptr, &result.pipeline));
    cleanup.push([device = gpu.device, handle = result.pipeline] { vkDestroyPipeline(device, handle, nullptr); });
    return result;
}

void dispatch(const VulkanContext& gpu, VkCommandBuffer commands, DeletionQueue& cleanup, VkDescriptorPool pool,
              const Compute& compute, const Product& output, unsigned mip, const TextureAsset* input, glm::vec4 param) {
    VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocate.descriptorPool = pool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &compute.set;
    VkDescriptorSet set = VK_NULL_HANDLE;
    VK_CHECK(vkAllocateDescriptorSets(gpu.device, &allocate, &set));
    VkDescriptorImageInfo views[2]{{VK_NULL_HANDLE, writable(gpu, cleanup, output, mip), VK_IMAGE_LAYOUT_GENERAL}, {}};
    if (input)
        views[1] = {input->sampler->handle, input->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet writes[2]{};
    for (unsigned i = 0; i < 2; ++i) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = set;
        writes[i].dstBinding = i;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = i ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        writes[i].pImageInfo = &views[i];
    }
    vkUpdateDescriptorSets(gpu.device, input ? 2 : 1, writes, 0, nullptr);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, compute.pipeline);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, compute.layout, 0, 1, &set, 0, nullptr);
    vkCmdPushConstants(commands, compute.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 16, &param);
    const auto size = std::max(1u, output.texture->extent.width >> mip);
    vkCmdDispatch(commands, (size + 7) / 8, (size + 7) / 8, output.texture->cube ? 6 : 1);
}
}

std::shared_ptr<EnvironmentMaps> TextureCache::environment(const VulkanContext& gpu, ShaderCompiler& compiler,
                                                           EnvironmentKey key, bool force) {
    std::erase_if(environments_, [](const auto& entry) { return entry.expired(); });
    if (!force)
        for (auto it = environments_.rbegin(); it != environments_.rend(); ++it)
            if (auto maps = it->lock(); maps && maps->source == key)
                return maps;
    auto maps = std::make_shared<EnvironmentMaps>(gpu, *this, compiler, std::move(key));
    environments_.push_back(maps);
    return maps;
}

EnvironmentKey EnvironmentMaps::key(SceneDocument& scene) {
    EnvironmentKey result;
    if (!scene.renderSettings.hdr.empty()) {
        result.hdr = assetFile(scene.source.parent_path() / shaderPathFromUtf8(scene.renderSettings.hdr));
        return result;
    }
    scene.scene.update_world_transforms();
    auto ids = scene.scene.orderedIds();
    std::ranges::sort(ids);
    bool found = false;
    for (const auto& id : ids) {
        const auto entity = scene.scene.entity(id);
        if (!entity.light || entity.light->type != LightComponent::Directional || entity.light->intensity <= 0)
            continue;
        if (!found || entity.light->castsShadow)
            result.toSun = glm::normalize(glm::vec3(scene.scene.world(id).world_matrix * glm::vec4(0, 0, 1, 0)));
        found = true;
        if (entity.light->castsShadow)
            break;
    }
    return result;
}

EnvironmentMaps::EnvironmentMaps(const VulkanContext& gpu, TextureCache& cache, ShaderCompiler& compiler, EnvironmentKey key)
    : source(std::move(key)) {
    auto cube = allocate(gpu, 128, VK_FORMAT_R16G16B16A16_SFLOAT, 1, true);
    auto diffuse = allocate(gpu, 16, VK_FORMAT_R16G16B16A16_SFLOAT, 1, true);
    constexpr unsigned specularLevels = 7;
    auto specular = allocate(gpu, 64, VK_FORMAT_R16G16B16A16_SFLOAT, specularLevels, true);
    auto brdf = allocate(gpu, 64, VK_FORMAT_R16G16B16A16_SFLOAT, 1, false);
    std::shared_ptr<TextureAsset> input;
    if (source.hdr) {
        TextureSpec spec;
        spec.path = source.hdr->path;
        spec.mipmaps = false;
        spec.repeat = true;
        input = cache.get(gpu, spec, false);
    } else {
        input = makeWhiteTexture(gpu, brdf.texture->sampler);
    }
    DeletionQueue temporary;
    const auto convert = makeCompute(gpu, temporary, compiler, "environment_cube.comp", true);
    const auto filter = makeCompute(gpu, temporary, compiler, "environment_filter.comp", true);
    const auto integrate = makeCompute(gpu, temporary, compiler, "environment_brdf.comp", false);
    constexpr unsigned count = specularLevels + 3;
    const VkDescriptorPoolSize sizes[]{{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, count},
                                       {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, count - 1}};
    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.maxSets = count;
    poolInfo.poolSizeCount = 2;
    poolInfo.pPoolSizes = sizes;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VK_CHECK(vkCreateDescriptorPool(gpu.device, &poolInfo, nullptr, &pool));
    temporary.push([device = gpu.device, pool] { vkDestroyDescriptorPool(device, pool, nullptr); });
    Frame frame(gpu, false);
    const auto commands = frame.begin();
    barrier(commands, cube, false, false);
    dispatch(gpu, commands, temporary, pool, convert, cube, 0, input.get(), glm::vec4(source.toSun, source.hdr ? 1 : 0));
    barrier(commands, cube, true, true);
    barrier(commands, diffuse, false, false);
    dispatch(gpu, commands, temporary, pool, filter, diffuse, 0, cube.texture.get(), glm::vec4(-1, 0, 0, 0));
    barrier(commands, diffuse, true, false);
    barrier(commands, specular, false, false);
    for (unsigned mip = 0; mip < specularLevels; ++mip) {
        const float roughness = static_cast<float>(mip) / (specularLevels - 1);
        dispatch(gpu, commands, temporary, pool, filter, specular, mip, cube.texture.get(), glm::vec4(roughness, 0, 0, 0));
    }
    barrier(commands, specular, true, false);
    barrier(commands, brdf, false, false);
    dispatch(gpu, commands, temporary, pool, integrate, brdf, 0, nullptr, glm::vec4(0));
    barrier(commands, brdf, true, false);
    frame.submit();
    frame.wait();
    maps = {std::move(cube.texture), std::move(diffuse.texture), std::move(specular.texture), std::move(brdf.texture)};
}
}
