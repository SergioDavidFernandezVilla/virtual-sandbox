#include "rhi/ImGuiLayer.hpp"
#include "rhi/ViewportComposite.hpp"
#include "sandbox/GpuResources.hpp"
#include "core/PathText.hpp"
#include "editor/EditorTheme.hpp"
#include <SDL3/SDL_video.h>
#include <SDL3/SDL_events.h>
#include <imgui.h>
#include <ImGuizmo.h>
#include <backends/imgui_impl_sdl3.h>
#include <backends/imgui_impl_vulkan.h>
#include <cmath>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace vsb {
namespace {
ImFont* loadEditorFont(ImFontAtlas& atlas, float size, float density, editorTheme::Font role) {
    const bool heading = role == editorTheme::Font::heading || role == editorTheme::Font::strong;
    const bool mono = role == editorTheme::Font::mono;
#ifdef _WIN32
    wchar_t windows[MAX_PATH]{};
    const auto length = GetSystemWindowsDirectoryW(windows, MAX_PATH);
    const auto directory = length && length < MAX_PATH ? std::filesystem::path(windows) / "Fonts" : std::filesystem::path{};
    const auto font = directory.empty() ? directory : directory / (mono ? "consola.ttf" : heading ? "seguisb.ttf" : "segoeui.ttf");
#elif defined(__APPLE__)
    const std::filesystem::path font = mono ? "/System/Library/Fonts/Monaco.ttf" : heading ? "/System/Library/Fonts/Supplemental/Arial Bold.ttf" :
        "/System/Library/Fonts/Supplemental/Arial.ttf";
#else
    const std::filesystem::path font = mono ? "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf" : heading ? "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf" :
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";
#endif
    ImFontConfig config;
    config.SizePixels = size;
    config.RasterizerDensity = density;
    std::error_code error;
    if (std::filesystem::is_regular_file(font, error))
        if (auto* loaded = atlas.AddFontFromFileTTF(pathText(font).c_str(), size, &config))
            return loaded;
    return atlas.AddFontDefault(&config);
}

void applyEditorTheme(float scale) {
    using namespace editorTheme;
    auto& style = ImGui::GetStyle();
    style = ImGuiStyle{};
    ImGui::StyleColorsDark(&style);
    style.WindowPadding = {10, 8};
    style.FramePadding = {6, 4};
    style.ItemSpacing = {6, 4};
    style.ItemInnerSpacing = {6, 5};
    style.WindowRounding = 4;
    style.ChildRounding = 3;
    style.PopupRounding = 4;
    style.FrameRounding = 4;
    style.TabRounding = 3;
    style.ScrollbarRounding = 4;
    style.WindowBorderSize = 0;
    style.ChildBorderSize = 0;
    style.PopupBorderSize = 1;
    style.TabBarBorderSize = 1;
    style.TabBarOverlineSize = 1;
    style.DockingSeparatorSize = 2;
    style.DisabledAlpha = 0.68f;
    style.WindowMinSize = {96, 64};
    style.ScaleAllSizes(scale);
    auto& colors = style.Colors;
    colors[ImGuiCol_Text] = text;
    colors[ImGuiCol_TextDisabled] = secondary;
    colors[ImGuiCol_WindowBg] = colors[ImGuiCol_TabDimmed] = panel;
    colors[ImGuiCol_ChildBg] = panel;
    colors[ImGuiCol_DockingEmptyBg] = canvas;
    colors[ImGuiCol_PopupBg] = colors[ImGuiCol_MenuBarBg] = elevated;
    colors[ImGuiCol_Border] = border;
    colors[ImGuiCol_Separator] = colors[ImGuiCol_TableBorderLight] = separator;
    colors[ImGuiCol_SeparatorHovered] = inactiveFocus;
    colors[ImGuiCol_SeparatorActive] = focus;
    colors[ImGuiCol_TableBorderStrong] = border;
    colors[ImGuiCol_DockingPreview] = rgb(0x86A5C1, 0.65f);
    colors[ImGuiCol_TitleBg] = colors[ImGuiCol_TitleBgCollapsed] = panel;
    colors[ImGuiCol_TitleBgActive] = elevated;
    colors[ImGuiCol_Button] = colors[ImGuiCol_FrameBg] = field;
    colors[ImGuiCol_Tab] = panel;
    colors[ImGuiCol_TabSelected] = selectedTab;
    colors[ImGuiCol_TabDimmedSelected] = field;
    colors[ImGuiCol_TabSelectedOverline] = colors[ImGuiCol_NavCursor] = focus;
    colors[ImGuiCol_TabDimmedSelectedOverline] = inactiveFocus;
    colors[ImGuiCol_CheckMark] = colors[ImGuiCol_SliderGrab] = focus;
    colors[ImGuiCol_SliderGrabActive] = text;
    colors[ImGuiCol_ScrollbarBg] = panel;
    colors[ImGuiCol_ScrollbarGrab] = separator;
    colors[ImGuiCol_ScrollbarGrabHovered] = border;
    colors[ImGuiCol_ScrollbarGrabActive] = inactiveFocus;
    colors[ImGuiCol_ResizeGrip] = separator;
    colors[ImGuiCol_ResizeGripHovered] = inactiveFocus;
    colors[ImGuiCol_ResizeGripActive] = focus;
    colors[ImGuiCol_Header] = selection;
    colors[ImGuiCol_HeaderHovered] = colors[ImGuiCol_ButtonHovered] = colors[ImGuiCol_TabHovered] =
        colors[ImGuiCol_FrameBgHovered] = hovered;
    colors[ImGuiCol_HeaderActive] = colors[ImGuiCol_ButtonActive] = colors[ImGuiCol_FrameBgActive] = selection;
    colors[ImGuiCol_TextSelectedBg] = rgb(0x86A5C1, 0.30f);
}

void checkBackend(VkResult result) {
    VK_CHECK(result);
}
}

ImGuiLayer::ImGuiLayer(SDL_Window* window, const VulkanContext& gpu) : gpu_(gpu), window_(window) {
    IMGUI_CHECKVERSION();
    if (!ImGui::CreateContext())
        throw std::runtime_error("Cannot create ImGui context");
    cleanup_.push([] { ImGui::DestroyContext(); });
    auto& io = ImGui::GetIO();
    io.UserData = this;
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    refreshScale();
    if (!ImGui_ImplSDL3_InitForVulkan(window))
        throw std::runtime_error("Cannot initialize SDL for ImGui");
    cleanup_.push([] { ImGui_ImplSDL3_Shutdown(); });

    VkSamplerCreateInfo sampler{};
    sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VK_CHECK(vkCreateSampler(gpu_.device, &sampler, nullptr, &sampler_));
    cleanup_.push([this] { vkDestroySampler(gpu_.device, sampler_, nullptr); });
    sampler.magFilter = sampler.minFilter = VK_FILTER_NEAREST;
    VK_CHECK(vkCreateSampler(gpu_.device, &sampler, nullptr, &nearest_));
    cleanup_.push([this] { vkDestroySampler(gpu_.device, nearest_, nullptr); });
}

ImGuiLayer::~ImGuiLayer() {
    if (vulkanReady_) {
        thumbnails.reset();
        releaseViewport();
        ImGui_ImplVulkan_Shutdown();
    }
}

void ImGuiLayer::configure(VkFormat format, std::uint32_t imageCount) {
    if (vulkanReady_ && format == format_ && imageCount == imageCount_)
        return;
    if (vulkanReady_) {
        thumbnails.reset();
        releaseViewport();
        ImGui_ImplVulkan_Shutdown();
        vulkanReady_ = false;
    }
    format_ = format;
    imageCount_ = imageCount;
    viewportPipelineCleanup_.flush();
    composites_ = {};
    activeComposite_ = VK_NULL_HANDLE;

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
    info.DescriptorPoolSize = 96;
    info.CheckVkResultFn = checkBackend;
    info.UseDynamicRendering = true;
    info.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    info.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    info.PipelineRenderingCreateInfo.pColorAttachmentFormats = &format_;
    if (imageCount_ < info.MinImageCount || !ImGui_ImplVulkan_Init(&info))
        throw std::runtime_error("Cannot initialize dynamic rendering for ImGui");
    vulkanReady_ = true;
    thumbnails = std::make_unique<Thumbnails>(gpu_, sampler_);
}

std::uint64_t ImGuiLayer::viewportTexture(std::size_t slot, VkImageView view) {
    auto& set = viewports_.at(slot);
    if (!set)
        set = ImGui_ImplVulkan_AddTexture(sampler_, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    return (ImTextureID)set;
}

// The slot fence has signalled. Resolve ping-pong after record, before ImGui records any binds.
void ImGuiLayer::bindViewport(std::size_t slot, const GpuImage& image, bool final, bool premultiplied, bool orthographicDepth, bool signedField) {
    VkDescriptorImageInfo info{final ? sampler_ : nearest_, image.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = viewports_.at(slot);
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &info;
    vkUpdateDescriptorSets(gpu_.device, 1, &write, 0, nullptr);
    activeComposite_ = VK_NULL_HANDLE;
    const bool srgbTarget = format_ == VK_FORMAT_B8G8R8A8_SRGB || format_ == VK_FORMAT_R8G8B8A8_SRGB ||
                            format_ == VK_FORMAT_A8B8G8R8_SRGB_PACK32;
    if (final && !premultiplied && !srgbTarget)
        return;
    const unsigned mode = signedField ? 6 : final ? (srgbTarget ? 5 : 0) : orthographicDepth ? 4 : image.format == VK_FORMAT_R16G16B16A16_SFLOAT ? 1 :
        image.format == VK_FORMAT_R8G8B8A8_UNORM ? 2 : 3;
    constexpr const char* shaders[]{"viewport_composite.frag","viewport_hdr.frag","viewport_rgb.frag","viewport_scalar.frag","viewport_depth.frag","viewport_srgb.frag","viewport_field.frag"};
    auto& pipeline = composites_[mode];
    if (!pipeline)
        pipeline = createViewportComposite(gpu_, format_, viewportPipelineCleanup_, shaders[mode]);
    activeComposite_ = pipeline;
}

void ImGuiLayer::drawViewportImage(std::uint64_t texture, ImVec2 size) {
    auto& layer = *static_cast<ImGuiLayer*>(ImGui::GetIO().UserData);
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddCallback([](const ImDrawList*, const ImDrawCmd* command) {
        const auto& state = *static_cast<ImGui_ImplVulkan_RenderState*>(ImGui::GetPlatformIO().Renderer_RenderState);
        const auto& viewport = *static_cast<const ImGuiLayer*>(command->UserCallbackData);
        if (viewport.activeComposite_)
            vkCmdBindPipeline(state.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, viewport.activeComposite_);
    }, &layer);
    ImGui::Image(texture, size);
    draw->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
}

void ImGuiLayer::releaseViewport() {
    for (auto& set : viewports_) {
        if (set)
            ImGui_ImplVulkan_RemoveTexture(set);
        set = VK_NULL_HANDLE;
    }
}

void ImGuiLayer::process(const SDL_Event& event) {
    ImGui_ImplSDL3_ProcessEvent(&event);
    if ((event.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED || event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) &&
        event.window.windowID == SDL_GetWindowID(window_))
        scaleDirty_ = true;
}

void ImGuiLayer::refreshScale() {
    const float reportedDensity = SDL_GetWindowPixelDensity(window_);
    const float density = std::isfinite(reportedDensity) && reportedDensity > 0 ? reportedDensity : 1.0f;
    const float displayScale = SDL_GetWindowDisplayScale(window_);
    const float scale = std::isfinite(displayScale) && displayScale > 0 ? displayScale / density : 1.0f;
    scaleDirty_ = false;
    if (scale == uiScale_ && density == pixelDensity_)
        return;

    // Frames can still be using the old atlas when the Hub has no active experiment.
    if (vulkanReady_) {
        VK_CHECK(vkDeviceWaitIdle(gpu_.device));
        ImGui_ImplVulkan_DestroyFontsTexture();
    }
    auto& io = ImGui::GetIO();
    io.FontDefault = nullptr;
    io.Fonts->Clear();
    io.FontDefault = loadEditorFont(*io.Fonts, std::round(editorTheme::bodySize * scale), density, editorTheme::Font::regular);
    loadEditorFont(*io.Fonts, std::round(editorTheme::headingSize * scale), density, editorTheme::Font::heading);
    loadEditorFont(*io.Fonts, std::round(editorTheme::bodySize * scale), density, editorTheme::Font::strong);
    loadEditorFont(*io.Fonts, std::round(14.f * scale), density, editorTheme::Font::mono);
    applyEditorTheme(scale);
    uiScale_ = scale;
    pixelDensity_ = density;
}

void ImGuiLayer::begin() {
    if (scaleDirty_)
        refreshScale();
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
    constexpr auto background = editorTheme::canvas;
    color.clearValue.color = {{background.x, background.y, background.z, background.w}};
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
