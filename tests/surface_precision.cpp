#include "core/Report.hpp"
#include "rhi/Frame.hpp"
#include "sandbox/GraphicsPipeline.hpp"
#include "sandbox/NeuralSurface.hpp"
#include <cstring>
#include <glm/gtc/packing.hpp>
#include <iostream>
#include <random>

using namespace vsb;
namespace fs = std::filesystem;
constexpr unsigned count = 4096;
using Samples = std::vector<std::array<float, 32>>;

void dispatch(VulkanContext &gpu, const fs::path &root,
              const NeuralSurface &model, Samples &data) {
  ShaderCompiler compiler;
  compiler.surfaceHalf = gpu.surfaceHalf;
  const auto &binary = compiler.compile(root / "tests/surface_precision.slang");
  DeletionQueue cleanup;
  const auto device = gpu.device;
  const auto stage = VK_SHADER_STAGE_COMPUTE_BIT;
  VkDescriptorType types[]{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                           gpu.surfaceHalf ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                                           : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER};
  VkDescriptorPoolSize sizes[]{{types[0], 1}, {types[1], 1}};
  VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pi.maxSets = pi.poolSizeCount = 2;
  pi.pPoolSizes = sizes;
  VkDescriptorPool pool{};
  VK_CHECK(vkCreateDescriptorPool(device, &pi, nullptr, &pool));
  cleanup.push([=] { vkDestroyDescriptorPool(device, pool, nullptr); });
  VkDescriptorSetLayout layouts[2]{};
  VkDescriptorSet sets[2]{};
  VmaAllocation memory[2]{};
  void *mapped[2]{};
  for (unsigned i = 0; i < 2; i++) {
    VkDescriptorSetLayoutBinding binding{i, types[i], 1, stage, nullptr};
    VkDescriptorSetLayoutCreateInfo li{
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 1;
    li.pBindings = &binding;
    VK_CHECK(vkCreateDescriptorSetLayout(device, &li, nullptr, &layouts[i]));
    cleanup.push([device, l = layouts[i]] {
      vkDestroyDescriptorSetLayout(device, l, nullptr);
    });
    VkDescriptorSetAllocateInfo ai{
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = pool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &layouts[i];
    VK_CHECK(vkAllocateDescriptorSets(device, &ai, &sets[i]));
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = i ? 4048 : data.size() * sizeof(data[0]);
    bi.usage = i && gpu.surfaceHalf ? VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT
                                    : VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    VmaAllocationCreateInfo request{};
    request.usage = VMA_MEMORY_USAGE_AUTO;
    request.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT |
                    VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo info{};
    VkBuffer buffer{};
    VK_CHECK(vmaCreateBuffer(gpu.allocator, &bi, &request, &buffer, &memory[i],
                             &info));
    cleanup.push([a = gpu.allocator, buffer, m = memory[i]] {
      vmaDestroyBuffer(a, buffer, m);
    });
    mapped[i] = info.pMappedData;
    if (i)
      std::memcpy(mapped[i], model.packed.data(), sizeof(model.packed));
    else
      std::memcpy(mapped[i], data.data(), bi.size);
    VK_CHECK(vmaFlushAllocation(gpu.allocator, memory[i], 0, VK_WHOLE_SIZE));
    VkDescriptorBufferInfo range{buffer, 0, bi.size};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = sets[i];
    write.dstBinding = i;
    write.descriptorType = types[i];
    write.descriptorCount = 1;
    write.pBufferInfo = &range;
    vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
  }
  VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  li.setLayoutCount = 2;
  li.pSetLayouts = layouts;
  VkPipelineLayout layout{};
  VK_CHECK(vkCreatePipelineLayout(device, &li, nullptr, &layout));
  cleanup.push([=] { vkDestroyPipelineLayout(device, layout, nullptr); });
  VkComputePipelineCreateInfo ci{
      VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
  ci.layout = layout;
  ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  ci.stage.stage = stage;
  ci.stage.module = shaderModule(gpu, cleanup, binary);
  ci.stage.pName = binary.entry;
  VkPipeline pipeline{};
  VK_CHECK(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr,
                                    &pipeline));
  cleanup.push([=] { vkDestroyPipeline(device, pipeline, nullptr); });
  Frame frame(gpu, false);
  auto cmd = frame.begin();
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 2,
                          sets, 0, nullptr);
  vkCmdDispatch(cmd, count / 64, 1, 1);
  frame.submit();
  frame.wait();
  VK_CHECK(vmaInvalidateAllocation(gpu.allocator, memory[0], 0, VK_WHOLE_SIZE));
  std::memcpy(data.data(), mapped[0], data.size() * sizeof(data[0]));
}

int main(int, char **argv) try {
  const fs::path root = argv[2];
  NeuralSurface model(root / "experiments/neural_pbr_showcase/torus.vsbnn");
  const std::string mode = argv[1];
  if (mode == "tracing") {
    NeuralSdfComponent options;
    options.relaxation = 1.3f;
    unsigned hits = 0;
    for (int i = -40; i <= 40; i++) {
      glm::vec3 o{i / 50.f, 1.f, 0.f}, d{0, -1, 0};
      float t = model.trace(options, o, d, 3);
      for (int k = 0; k <= 1000; k++) {
        const float ref = k * .002f;
        if (model.distance(o + ref * d) < 0) {
          if (t > ref + .002f ||
              std::abs(model.distance(o + t * d)) > options.epsilon)
            throw std::runtime_error("Missed first surface");
          ++hits;
          break;
        }
      }
    }
    std::cout << "First hits " << hits << std::endl;
    return hits < 20;
  }
  Report report{};
  VulkanContext gpu(nullptr, report);
  Samples data(count);
  std::mt19937 rng(42);
  std::uniform_real_distribution<float> coordinate(-1, 1);
  for (auto &row : data)
    for (int i = 0; i < 3; i++)
      row[i] = coordinate(rng);
  data.front() = {-1, 0, 1};
  dispatch(gpu, root, model, data);
  float fourier = 0, rounded = 0, error = 0;
  double mean = 0;
  for (auto &row : data) {
    for (float v : row)
      if (!std::isfinite(v))
        return 1;
    for (int i = 0; i < 24; i++) {
      float a = row[i / 2 % 3] * (3.14159265359f * float(1 << (i / 6)));
      const float direct = i % 2 ? std::cos(a) : std::sin(a);
      fourier = std::max(fourier, std::abs(row[i + 3] - direct));
      const auto pair =
          glm::unpackHalf2x16(glm::packHalf2x16({row[i + 3], direct}));
      rounded = std::max(rounded, std::abs(pair.x - pair.y));
    }
    float delta = std::abs(row[27] - model.distance({row[0], row[1], row[2]}));
    mean += delta / count;
    error = std::max(error, delta);
  }
  std::cout << "Native half " << gpu.surfaceHalf << " Fourier max " << fourier
            << " rounded " << rounded << " distance max " << error << " MAE "
            << mean << std::endl;
  return report.validationCount() ||
         (mode == "fourier" ? fourier > 1e-5f || rounded > .00049f
                            : error > .003f || mean > .0005);
} catch (const std::exception &e) {
  std::cerr << e.what();
  return 1;
}
