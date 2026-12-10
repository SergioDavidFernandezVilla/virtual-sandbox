#include "rhi/Engine.hpp"
#include "control/ControlQueue.hpp"
#include "core/PathText.hpp"
#include "core/Report.hpp"
#include "editor/EditorApp.hpp"
#include "rhi/EngineControl.hpp"
#include "rhi/FrameRenderer.hpp"
#include "rhi/ImGuiLayer.hpp"
#include "rhi/Swapchain.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>

namespace vsb {
namespace {
bool sizeChanged(const SDL_Event& event) {
    return event.type == SDL_EVENT_WINDOW_RESIZED ||
           event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
           event.type == SDL_EVENT_WINDOW_MINIMIZED || event.type == SDL_EVENT_WINDOW_RESTORED;
}

VkExtent2D windowExtent(SDL_Window* window) {
    int width = 0;
    int height = 0;
    if (!SDL_GetWindowSizeInPixels(window, &width, &height))
        throw std::runtime_error(SDL_GetError());
    if (width <= 0 || height <= 0 || (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED))
        return {};
    return {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)};
}

SDL_Window* openWindow(VkExtent2D extent, DeletionQueue& cleanup) {
    if (!SDL_Init(SDL_INIT_VIDEO))
        throw std::runtime_error(SDL_GetError());
    cleanup.push([] { SDL_Quit(); });
    auto* window = SDL_CreateWindow("virtualSandbox", static_cast<int>(extent.width),
        static_cast<int>(extent.height), SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!window)
        throw std::runtime_error(SDL_GetError());
    cleanup.push([window] { SDL_DestroyWindow(window); });
    SDL_SetWindowMinimumSize(window, 580, 400);
    return window;
}
}

void Engine::run(ControlQueue* control, const TcpControlServer* listener) {
    std::optional<Manifest> manifest;
    std::unique_ptr<SceneDocument> scene;
    VkExtent2D extent{options_.width, options_.height};
    if (options_.headless && !options_.experiment.empty()) {
        report_.declarative = true;
        try {
            manifest = readSandboxManifest(options_.experiment, scene);
        } catch (const ExperimentError& error) {
            report_.shaderErrors.push_back(error.detail);
            throw;
        }
        extent = experimentExtent(*manifest, options_);
        report_.experiment = manifest->name;
        report_.width = extent.width;
        report_.height = extent.height;
    }

    DeletionQueue windowCleanup;
    auto* window = options_.headless ? nullptr : openWindow(extent, windowCleanup);
    VulkanContext gpu(window, report_);
    SandboxRuntime sandbox(gpu, options_, report_, manifest ? &*manifest : nullptr, std::move(scene));

    std::unique_ptr<DrawImage> clearImage;
    if (!window && !sandbox.active() && !control)
        clearImage = std::make_unique<DrawImage>(gpu, extent);
    std::unique_ptr<ImGuiLayer> overlay;
    std::optional<EditorApp> editor;
    if (window) {
        overlay = std::make_unique<ImGuiLayer>(window, gpu);
        sandbox.beforeReplace([&] { overlay->releaseViewport(); });
        editor.emplace(window, options_.configDir, project_, report_);
        editor->start(sandbox, options_.experiment);
    }
    std::unique_ptr<Readback> readback;
    if (!control && !options_.output.empty())
        readback = std::make_unique<Readback>(gpu.allocator, extent);

    std::unique_ptr<Swapchain> chain;
    FrameRenderer renderer(gpu, report_, window != nullptr, control != nullptr, listener);
    EngineControl handler(gpu, sandbox, renderer, report_, control, project_);
    // Wait before any resources are destroyed, including an exceptional exit.
    DeletionQueue drain;
    drain.push([&gpu] { vkDeviceWaitIdle(gpu.device); });

    if (control && !window) {
        while (auto command = control->take(true))
            handler.process(*command);
        return;
    }

    bool rebuild = window != nullptr;
    using Clock = std::chrono::steady_clock;
    auto previous = Clock::now();
    bool displayed = false;
    std::filesystem::path capture;
    while (control || options_.frames == 0 || report_.frames < options_.frames) {
        if (control) {
            if (auto command = control->take(false))
                handler.process(*command);
            if (control->stopped())
                break;
        }
        if (window) {
            SDL_Event event;
            bool closing = false;
            while (SDL_PollEvent(&event)) {
                overlay->process(event);
                closing |= event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED;
                rebuild |= sizeChanged(event);
            }
            if (closing)
                break;
            editor->update(sandbox);
            if (editor->exiting())
                break;
            if (auto requested = editor->takeCapture(); !requested.empty())
                capture = std::move(requested);
            const auto size = std::exchange(editor->viewport().resize, {});
            if (sandbox.active() && size) {
                VkPhysicalDeviceProperties properties{};
                vkGetPhysicalDeviceProperties(gpu.physical, &properties);
                const auto limit = properties.limits.maxImageDimension2D;
                sandbox.resize({std::clamp((*size)[0], 64u, limit), std::clamp((*size)[1], 64u, limit)});
            } else if (!sandbox.path().empty()) {
                sandbox.reload(false);
            }
            if (!sandbox.active())
                capture.clear();
            const auto swapExtent = windowExtent(window);
            if (!swapExtent.width || !swapExtent.height) {
                rebuild = true;
                SDL_Delay(16);
                continue;
            }
            if (rebuild) {
                VK_CHECK(vkDeviceWaitIdle(gpu.device));
                chain.reset();
                chain = std::make_unique<Swapchain>(gpu, swapExtent);
                rebuild = !chain->ready();
                if (rebuild) {
                    SDL_Delay(16);
                    continue;
                }
                overlay->configure(chain->format, static_cast<std::uint32_t>(chain->images.size()));
            }
        }

        constexpr float fixedDelta = 1.0f / 60.0f;
        const auto start = Clock::now();
        const auto delta = window && displayed ? std::chrono::duration<float>(start - previous).count() : fixedDelta;
        const bool save = readback && report_.frames + 1 == options_.frames;
        if (chain) {
            std::unique_ptr<Readback> screenshot;
            if (!capture.empty()) {
                try {
                    screenshot = std::make_unique<Readback>(gpu.allocator, sandbox.experiment().draw.extent);
                } catch (const std::exception& error) {
                    report_.logs.push(LogLevel::error, error.what());
                    capture.clear();
                }
            }
            PresentFrame present{*chain, *overlay, *editor, rebuild};
            if (!renderer.draw(sandbox, nullptr, delta, screenshot.get(), &present))
                continue;
            if (screenshot) {
                try {
                    screenshot->save(capture);
                    report_.output = capture;
                    report_.logs.push(LogLevel::info, "Saved " + pathText(capture));
                } catch (const std::exception& error) {
                    report_.logs.push(LogLevel::error, error.what());
                }
                capture.clear();
            }
        } else {
            renderer.draw(sandbox, clearImage.get(), delta, save ? readback.get() : nullptr);
        }
        previous = start;
        displayed = true;
        if (save) {
            readback->save(options_.output);
            report_.output = options_.output;
        }
    }
    if (editor)
        editor->save();
}
}
