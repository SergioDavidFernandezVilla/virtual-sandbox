#include "rhi/ImGuiLayer.hpp"
#include "core/PathText.hpp"
#include <SDL3/SDL_stdinc.h>
#include <imgui.h>
#include <ImGuizmo.h>
#include <backends/imgui_impl_sdl3.h>
#include <backends/imgui_impl_vulkan.h>

namespace vsb {
namespace {
void loadEditorFont(ImGuiIO& io) {
#ifdef _WIN32
    const auto* windows = SDL_getenv("SystemRoot");
    const auto font = windows ? pathFromText(windows) / "Fonts/segoeui.ttf" : std::filesystem::path{};
#elif defined(__APPLE__)
    const std::filesystem::path font = "/System/Library/Fonts/Supplemental/Arial.ttf";
#else
    const std::filesystem::path font = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";
#endif
    std::error_code error;
    if (std::filesystem::is_regular_file(font, error))
        io.Fonts->AddFontFromFileTTF(pathText(font).c_str(), 15.0f);
}

void applyEditorTheme() {
    ImGui::StyleColorsDark();
    auto& style = ImGui::GetStyle();
    style.WindowPadding = {12, 10};
    style.FramePadding = {8, 5};
    style.ItemSpacing = {8, 7};
    style.ItemInnerSpacing = {6, 5};
    style.WindowRounding = 5;
    style.ChildRounding = 5;
    style.PopupRounding = 5;
    style.FrameRounding = 4;
    style.TabRounding = 4;
    style.ScrollbarRounding = 6;
    style.WindowBorderSize = 1;
    style.ChildBorderSize = 1;
    style.TabBorderSize = 0;
    style.DockingSeparatorSize = 2;
    style.WindowMinSize = {96, 64};
    auto& colors = style.Colors;
    colors[ImGuiCol_Text] = {0.91f, 0.93f, 0.96f, 1};
    colors[ImGuiCol_TextDisabled] = {0.59f, 0.64f, 0.71f, 1};
    colors[ImGuiCol_WindowBg] = {0.108f, 0.121f, 0.143f, 1};
    colors[ImGuiCol_ChildBg] = {0.087f, 0.098f, 0.117f, 1};
    colors[ImGuiCol_PopupBg] = {0.125f, 0.143f, 0.169f, 1};
    colors[ImGuiCol_Border] = {0.23f, 0.27f, 0.32f, 1};
    colors[ImGuiCol_FrameBg] = {0.152f, 0.173f, 0.205f, 1};
    colors[ImGuiCol_MenuBarBg] = {0.138f, 0.154f, 0.180f, 1};
    colors[ImGuiCol_DockingEmptyBg] = {0.064f, 0.072f, 0.088f, 1};
    colors[ImGuiCol_DockingPreview] = {0.41f, 0.65f, 0.91f, 0.65f};
    colors[ImGuiCol_TitleBg] = colors[ImGuiCol_ChildBg];
    colors[ImGuiCol_TitleBgActive] = colors[ImGuiCol_MenuBarBg];
    colors[ImGuiCol_Button] = colors[ImGuiCol_FrameBg];
    colors[ImGuiCol_Tab] = colors[ImGuiCol_ChildBg];
    colors[ImGuiCol_TabSelected] = colors[ImGuiCol_FrameBg];
    colors[ImGuiCol_TabSelectedOverline] = {0.41f, 0.65f, 0.91f, 1};
    colors[ImGuiCol_Header] = {0.178f, 0.29f, 0.41f, 1};
    colors[ImGuiCol_HeaderHovered] = colors[ImGuiCol_ButtonHovered] = colors[ImGuiCol_TabHovered] =
        colors[ImGuiCol_FrameBgHovered] = {0.23f, 0.35f, 0.49f, 1};
    colors[ImGuiCol_HeaderActive] = colors[ImGuiCol_ButtonActive] = colors[ImGuiCol_FrameBgActive] =
        {0.27f, 0.40f, 0.55f, 1};
}

void checkBackend(VkResult result) {
    VK_CHECK(result);
}
}

ImGuiLayer::ImGuiLayer(SDL_Window* window, const VulkanContext& gpu) : gpu_(gpu) {
    IMGUI_CHECKVERSION();
    if (!ImGui::CreateContext())
        throw std::runtime_error("Cannot create ImGui context");
    cleanup_.push([] { ImGui::DestroyContext(); });
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    loadEditorFont(io);
    applyEditorTheme();
    if (!ImGui_ImplSDL3_InitForVulkan(window))
        throw std::runtime_error("Cannot initialize SDL for ImGui");
    cleanup_.push([] { ImGui_ImplSDL3_Shutdown(); });

    VkSamplerCreateInfo sampler{};
    sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VK_CHECK(vkCreateSampler(gpu_.device, &sampler, nullptr, &sampler_));
    cleanup_.push([this] { vkDestroySampler(gpu_.device, sampler_, nullptr); });
}

ImGuiLayer::~ImGuiLayer() {
    if (vulkanReady_) {
        releaseViewport();
        ImGui_ImplVulkan_Shutdown();
    }
}

void ImGuiLayer::configure(VkFormat format, std::uint32_t imageCount) {
    if (vulkanReady_ && format == format_ && imageCount == imageCount_)
        return;
    if (vulkanReady_) {
        releaseViewport();
        ImGui_ImplVulkan_Shutdown();
        vulkanReady_ = false;
    }
    format_ = format;
    imageCount_ = imageCount;

    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = VK_API_VERSION_1_3;
    info.Instance = gpu_.instance;
    info.PhysicalDevice = gpu_.physical;
    info.Device = gpu_.device;
    info.QueueFamily = gpu_.queueFamily;
    info.Queue = gpu_.queue;
    info.MinImageCount = 2;
    info.ImageCount = imageCount_;
    info.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    info.DescriptorPoolSize = 16;
    info.CheckVkResultFn = checkBackend;
    info.UseDynamicRendering = true;
    info.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    info.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    info.PipelineRenderingCreateInfo.pColorAttachmentFormats = &format_;
    if (imageCount_ < info.MinImageCount || !ImGui_ImplVulkan_Init(&info))
        throw std::runtime_error("Cannot initialize dynamic rendering for ImGui");
    vulkanReady_ = true;
}

std::uint64_t ImGuiLayer::viewportTexture(VkImageView view) {
    if (!viewport_)
        viewport_ = ImGui_ImplVulkan_AddTexture(sampler_, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    return (ImTextureID)viewport_;
}

void ImGuiLayer::releaseViewport() {
    if (viewport_) {
        ImGui_ImplVulkan_RemoveTexture(viewport_);
        viewport_ = VK_NULL_HANDLE;
    }
}

void ImGuiLayer::process(const SDL_Event& event) {
    ImGui_ImplSDL3_ProcessEvent(&event);
}

void ImGuiLayer::begin() {
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    ImGuizmo::BeginFrame();
}

void ImGuiLayer::render(VkCommandBuffer commands, VkImageView target, VkExtent2D extent) {
    ImGui::Render();
    VkRenderingAttachmentInfo color{};
    color.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    color.imageView = target;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.clearValue.color = {{0.064f, 0.072f, 0.088f, 1.0f}};
    VkRenderingInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    info.renderArea.extent = extent;
    info.layerCount = 1;
    info.colorAttachmentCount = 1;
    info.pColorAttachments = &color;
    vkCmdBeginRendering(commands, &info);
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), commands);
    vkCmdEndRendering(commands);
}
}
