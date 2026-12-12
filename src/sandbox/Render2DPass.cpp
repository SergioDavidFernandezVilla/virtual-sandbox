#include "sandbox/Render2DPass.hpp"
#include "sandbox/BatchRenderer2D.hpp"
#include <algorithm>
#include <cstring>

namespace vsb {
namespace {
struct View2D { glm::vec2 center, pixelToClip; float inverseZoom; };
static_assert(sizeof(View2D) == 20 && offsetof(View2D, inverseZoom) == 16);
}

Render2DPass::Render2DPass(const VulkanContext& gpu, const Manifest& manifest, const PassSpec& pass, PassShaders shaders,
                           GpuResources& resources, SceneDocument& scene)
    : gpu_(gpu), resources_(resources), scene_(scene), target_(resources.images.at(pass.outputs.front())),
      config_(*pass.graphics), textures_(static_cast<std::uint32_t>(pass.inputs.size() + 1)) {
    if (config_.clear)
        for (std::size_t channel = 0; channel < 3; ++channel)
            (*config_.clear)[channel] *= (*config_.clear)[3];
    const auto format = target_.images[0].format;
    VkFormatProperties formatProperties{};
    vkGetPhysicalDeviceFormatProperties(gpu.physical, format, &formatProperties);
    if (!(formatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT))
        throw ExperimentError({displayPath(manifest.path), pass.line, "2D target does not support blending",
                               "graph_unsupported_format", pass.name});
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(gpu.physical, &properties);
    capacity_ = std::min(4096u, properties.limits.maxStorageBufferRange / static_cast<unsigned>(sizeof(Instance2D)));

    constexpr VkDescriptorSetLayoutBinding bindings[]{
        {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    VkDescriptorSetLayoutCreateInfo set{};
    set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set.bindingCount = 2;
    set.pBindings = bindings;
    VK_CHECK(vkCreateDescriptorSetLayout(gpu.device, &set, nullptr, &descriptors_));
    cleanup_.push([this] { vkDestroyDescriptorSetLayout(gpu_.device, descriptors_, nullptr); });
    constexpr VkPushConstantRange push{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(View2D)};
    VkPipelineLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &descriptors_;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    VK_CHECK(vkCreatePipelineLayout(gpu.device, &layout, nullptr, &layout_));
    cleanup_.push([this] { vkDestroyPipelineLayout(gpu_.device, layout_, nullptr); });
    pipeline_ = graphicsPipeline(gpu, layout_, config_, shaders.first, *shaders.fragment, {}, {&format, 1}, true);
    cleanup_.push([this] { vkDestroyPipeline(gpu_.device, pipeline_, nullptr); });
}

std::unique_ptr<Render2DPass::Page> Render2DPass::allocatePage() const {
    auto page = std::make_unique<Page>();
    VkBufferCreateInfo buffer{};
    buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer.size = VkDeviceSize{capacity_} * sizeof(Instance2D);
    buffer.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO;
    memory.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo allocation{};
    VK_CHECK(vmaCreateBuffer(gpu_.allocator, &buffer, &memory, &page->buffer, &page->allocation, &allocation));
    page->cleanup.push([allocator = gpu_.allocator, handle = page->buffer, memory = page->allocation] {
        vmaDestroyBuffer(allocator, handle, memory);
    });
    page->mapped = allocation.pMappedData;
    addPool(*page);
    return page;
}

void Render2DPass::addPool(Page& target) const {
    auto* page = &target;
    const VkDescriptorPoolSize sizes[]{
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, textures_}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, textures_}};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = textures_;
    pool.poolSizeCount = 2;
    pool.pPoolSizes = sizes;
    VK_CHECK(vkCreateDescriptorPool(gpu_.device, &pool, nullptr, &page->pool));
    page->cleanup.push([device = gpu_.device, handle = page->pool] { vkDestroyDescriptorPool(device, handle, nullptr); });
}

VkDescriptorSet Render2DPass::descriptor(Page& page, const std::string& texture) const {
    if (!page.sets.contains(texture) && !page.sets.empty() && page.sets.size() % textures_ == 0)
        addPool(page);
    auto [entry, inserted] = page.sets.try_emplace(texture, VK_NULL_HANDLE);
    if (inserted) {
        VkDescriptorSetAllocateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        info.descriptorPool = page.pool;
        info.descriptorSetCount = 1;
        info.pSetLayouts = &descriptors_;
        VK_CHECK(vkAllocateDescriptorSets(gpu_.device, &info, &entry->second));
    }
    VkDescriptorImageInfo image{};
    if (const auto found = resources_.images.find(texture); found != resources_.images.end()) {
        const auto& sampled = found->second.images[found->second.current];
        image = {resources_.fieldSampler->handle, sampled.view, sampled.layout};
    } else {
        const auto& asset = texture.empty() ? resources_.whiteTexture : resources_.textures.at(texture);
        image = {asset->sampler->handle, asset->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    }
    const VkDescriptorBufferInfo buffer{page.buffer, 0, VkDeviceSize{capacity_} * sizeof(Instance2D)};
    VkWriteDescriptorSet writes[2]{};
    for (unsigned i = 0; i < 2; ++i) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = entry->second;
        writes[i].dstBinding = i;
        writes[i].descriptorCount = 1;
    }
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[0].pBufferInfo = &buffer;
    writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[1].pImageInfo = &image;
    vkUpdateDescriptorSets(gpu_.device, 2, writes, 0, nullptr);
    return entry->second;
}

void Render2DPass::record(VkCommandBuffer commands, const Camera2D& camera) {
    const auto batches = packSprites2D(collectSprites2D(scene_.scene), capacity_);
    while (pages_.size() < batches.size())
        pages_.push_back(allocatePage());
    std::vector<std::map<std::string, VkDescriptorSet>> bindings(batches.size());
    for (std::size_t i = 0; i < batches.size(); ++i) {
        const auto& batch = batches[i];
        auto& page = *pages_[i];
        const auto bytes = batch.instances.size() * sizeof(Instance2D);
        std::memcpy(page.mapped, batch.instances.data(), bytes);
        VK_CHECK(vmaFlushAllocation(gpu_.allocator, page.allocation, 0, bytes));
        for (const auto& draw : batch.draws)
            if (!bindings[i].contains(draw.texture))
                bindings[i].emplace(draw.texture, descriptor(page, draw.texture));
    }

    // FrameRenderer waits for the previous experiment submission. Queue submission
    // makes these flushed host writes available to the vertex stage.
    const auto extent = target_.images[0].extent;
    auto* target = &target_;
    beginGraphics(commands, {&target, 1}, nullptr, config_, extent);
    if (!batches.empty()) {
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
        const View2D view{camera.pos, {camera.zoom * (2.0f / static_cast<float>(extent.width)),
                                      camera.zoom * (-2.0f / static_cast<float>(extent.height))}, 1.0f / camera.zoom};
        vkCmdPushConstants(commands, layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(view), &view);
        for (std::size_t i = 0; i < batches.size(); ++i)
            for (const auto& draw : batches[i].draws) {
                const auto set = bindings[i].at(draw.texture);
                vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &set, 0, nullptr);
                vkCmdDraw(commands, 6, draw.count, 0, draw.first);
            }
    }
    vkCmdEndRendering(commands);
}
}
