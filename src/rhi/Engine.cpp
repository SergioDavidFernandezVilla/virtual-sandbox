#include "rhi/Engine.hpp"
#include "control/ControlQueue.hpp"
#include "control/TcpBridge.hpp"
#include "core/PathText.hpp"
#include "core/Report.hpp"
#include "core/Telemetry.hpp"
#include "editor/EditorApp.hpp"
#include "editor/RmlEditor.hpp"
#include "rhi/EditorWindow.hpp"
#include "rhi/EngineControl.hpp"
#include "rhi/FrameRenderer.hpp"
#include "rhi/FrameBenchmark.hpp"
#include "rhi/ImGuiLayer.hpp"
#include "rhi/Swapchain.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
namespace vsb {

void Engine::run(ControlQueue* control, const TcpControlServer* listener, const TcpStatus* listenerStartupError) {
    std::optional<Manifest> manifest;
    std::unique_ptr<SceneDocument> scene;
    VkExtent2D extent{options_.width, options_.height};
    if (options_.headless && !options_.experiment.empty()) {
        report_.declarative = true;
        try {
            const TelemetrySpan load(report_.telemetry, "scene_load");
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
    auto* window = options_.headless ? nullptr : openEditorWindow(extent, windowCleanup);
    VulkanContext gpu(window, report_);
    SandboxRuntime sandbox(gpu, options_, report_, manifest ? &*manifest : nullptr, std::move(scene));

    std::unique_ptr<DrawImage> clearImage;
    if (!window && !sandbox.active() && !control)
        clearImage = std::make_unique<DrawImage>(gpu, extent);
    std::unique_ptr<ImGuiLayer> overlay;
    std::optional<EditorApp> editor;
    std::unique_ptr<RmlEditor> rml;
    const bool protectUnsaved = window && options_.frames == 0;
    if (window && options_.ui == UiBackend::rmlui) {
        rml = std::make_unique<RmlEditor>(window, gpu, sandbox, report_, protectUnsaved, options_.configDir, project_);
        sandbox.beforeReplace([&] { rml->renderInterface().releaseViewport(); });
        if (!options_.project.empty()) {
            project_ = ProjectManager::open(options_.project);
            rml->projectRoot(project_->root);
            sandbox.load(project_->defaultExperiment);
        } else if (!options_.experiment.empty()) {
            sandbox.load(std::filesystem::absolute(options_.experiment).lexically_normal());
        }
    } else if (window) {
        overlay = std::make_unique<ImGuiLayer>(window, gpu);
        sandbox.beforeReplace([&] { overlay->releaseViewport(); });
        editor.emplace(window, options_.configDir, project_, report_, protectUnsaved);
        editor->start(sandbox, options_.experiment, options_.project);
    }
    std::unique_ptr<Readback> readback;
    if (!control && !options_.output.empty())
        readback = std::make_unique<Readback>(gpu.allocator, extent);

    std::unique_ptr<Swapchain> chain;
    FrameRenderer renderer(gpu, report_, window != nullptr, control != nullptr, listener, listenerStartupError);
    const auto* profilePath = SDL_getenv("VSB_FRAME_CSV");
    std::optional<FrameBenchmark> profile;
    if (profilePath && !control && options_.frames && !options_.experiment.empty()) {
        profile.emplace(gpu);
        renderer.benchmark = &*profile;
    }
    EngineControl handler(gpu, sandbox, renderer, report_, control, project_,
                          protectUnsaved && editor ? &*editor : nullptr, protectUnsaved && bool(rml));
    // Wait before any resources are destroyed, including an exceptional exit.
    DeletionQueue drain;
    drain.push([&handler] { handler.stopJobs(); });
    drain.push([&gpu] { vkDeviceWaitIdle(gpu.device); });

    const auto processCommands = [&](bool wait) {
        for (int i = 0; i < 8; ++i) {
            auto command = control->take(wait && i == 0);
            if (!command)
                break;
            handler.process(*command);
        }
    };

    if (control && !window) {
        while (!control->stopped()) {
            processCommands(!handler.hasJobs());
            handler.tickJob();
        }
        return;
    }

    bool rebuild = window != nullptr;
    using Clock = std::chrono::steady_clock;
    auto previous = Clock::now();
    bool displayed = false;
    std::filesystem::path capture;
    std::vector<double> cliHostMs, cliGpuMs;
    GpuFrameTime cliGpu;
    std::vector<double> viewportHostMs, viewportGpuMs;
    GpuFrameTime viewportGpu;
    std::optional<NeuralMetrics> viewportMetrics;
    std::string viewportExperiment;
    std::uint64_t viewportGeneration = 0;
    std::uint32_t viewportStartStep = 0;
    const auto flushViewportMetrics = [&] {
        if (viewportHostMs.empty())
            return;
        const auto frames = static_cast<std::uint32_t>(viewportHostMs.size());
        const auto steps = viewportMetrics ? viewportMetrics->step - viewportStartStep : 0u;
        report_.telemetry->renderBatch({}, {}, viewportExperiment, frames, frames, "completed", viewportGpu,
                                       viewportHostMs, viewportGpuMs, gpu.memoryBudget(), viewportMetrics, gpu.cooperativeMatrix, steps);
        if (viewportMetrics) viewportStartStep = viewportMetrics->step;
        viewportHostMs.clear();
        viewportGpuMs.clear();
    };
    auto nextMetrics = Clock::now();
    const auto viewportState = [&]() -> ViewportState& { return rml ? rml->viewport() : editor->viewport(); };
    const auto suspendViewport = [&] {
        if (rml)
            rml->suspendViewport();
        else
            editor->suspendViewport(sandbox);
    };
    while (control || options_.frames == 0 || report_.frames < options_.frames) {
        if (control) {
            processCommands(false);
            if (control->stopped()) {
                if (!window || !listener)
                    break;
                const auto status = listener->status();
                if (status.error.empty())
                    break;
                report_.logs.push(LogLevel::error, "MCP " + status.endpoint + ": " + status.error);
                handler.stopJobs();
                control = nullptr;
            }
        }
        if (window) {
            SDL_Event event;
            bool closing = false;
            bool focusLost = false;
            while (SDL_PollEvent(&event)) {
                if (rml)
                    rml->process(event);
                else
                    overlay->process(event);
                closing |= event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED;
                focusLost |= event.type == SDL_EVENT_WINDOW_FOCUS_LOST;
                rebuild |= windowSizeChanged(event);
            }
            if (closing) {
                if (rml)
                    rml->requestClose();
                else
                    editor->requestClose();
            }
            auto& status = viewportState().status;
            if (!status.cancel.empty())
                handler.cancelJob(std::exchange(status.cancel, {}));
            status.job = handler.currentJob();
            if (control)
                status.mcp = control->telemetry()->totals();
            if (Clock::now() >= nextMetrics) {
                status.memory = gpu.memoryBudget();
                status.rss = sampleProcess().rssBytes;
                nextMetrics = Clock::now() + std::chrono::milliseconds(500);
            }
            viewportState().jobBusy = handler.hasJobs();
            if (rml)
                rml->update();
            else
                editor->update(sandbox);
            if (rml ? rml->exiting() : editor->exiting())
                break;
            if (focusLost)
                suspendViewport();
            if (editor)
                if (auto requested = editor->takeCapture(); !requested.empty())
                    capture = std::move(requested);
            if (!sandbox.active())
                capture.clear();
            const auto swapExtent = windowExtent(window);
            if (!swapExtent.width || !swapExtent.height) {
                handler.tickJob();
                suspendViewport();
                rebuild = true;
                SDL_Delay(16);
                continue;
            }
            if (!sandbox.path().empty())
                sandbox.reload(false);
            if (rebuild) {
                VK_CHECK(vkDeviceWaitIdle(gpu.device));
                chain.reset();
                chain = std::make_unique<Swapchain>(gpu, swapExtent);
                rebuild = !chain->ready();
                if (rebuild) {
                    handler.tickJob();
                    SDL_Delay(16);
                    continue;
                }
                if (rml)
                    rml->renderInterface().configure(chain->format);
                else
                    overlay->configure(chain->format, static_cast<std::uint32_t>(chain->images.size()));
            }
        }

        const bool steppedJob = handler.tickJob();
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
            PresentFrame present{*chain, rebuild, overlay.get(), editor ? &*editor : nullptr, rml.get()};
            const auto validationBefore = report_.validationCount();
            if (!renderer.draw(sandbox, nullptr, delta, screenshot.get(), &present, steppedJob))
                continue;
            if (report_.telemetry && renderer.renderedExperiment()) {
                handler.previewFrame(validationBefore);
                const auto& current = sandbox.experiment().metrics;
                if (viewportGeneration != sandbox.generation() ||
                    (current && viewportMetrics && current->step < viewportMetrics->step)) {
                    flushViewportMetrics();
                    viewportStartStep = 0;
                    viewportGeneration = sandbox.generation();
                    viewportExperiment = report_.experiment;
                }
                viewportHostMs.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
                auto& profiler = sandbox.experiment().profiler;
                viewportMetrics = sandbox.experiment().metrics;
                viewportGpu = profiler.last();
                if (profiler.timestampsAvailable()) viewportGpuMs.push_back(viewportGpu.total);
                if (viewportHostMs.size() >= 120) flushViewportMetrics();
            }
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
            auto& viewport = viewportState();
            if (const auto size = viewport.resize; size && !sandbox.playback().active() && windowExtent(window).width) {
                viewport.resize.reset();
                VkPhysicalDeviceProperties properties{};
                vkGetPhysicalDeviceProperties(gpu.physical, &properties);
                const auto limit = properties.limits.maxImageDimension2D;
                viewport.resizeFailed = !sandbox.resize({std::min((*size)[0], limit), std::min((*size)[1], limit)});
            }
        } else {
            renderer.draw(sandbox, clearImage.get(), delta, save ? readback.get() : nullptr);
            if (!control && report_.telemetry && cliHostMs.size() < Telemetry::maxFrameSamples) {
                cliHostMs.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
                if (sandbox.active()) {
                    auto& experiment = sandbox.experiment();
                    cliGpu = experiment.profiler.last();
                    if (experiment.profiler.timestampsAvailable()) cliGpuMs.push_back(cliGpu.total);
                }
            }
        }
        if (profile)
            profile->finish(gpu);
        previous = start;
        displayed = true;
        if (save) {
            readback->save(options_.output);
            report_.output = options_.output;
        }
    }
    if (profile)
        profile->save(profilePath);
    if (editor)
        editor->save();
    flushViewportMetrics();
    if (report_.telemetry && options_.headless && !cliHostMs.empty()) {
        report_.telemetry->modelFrame({}, report_.experiment, report_.ok());
        report_.telemetry->renderBatch({}, {}, report_.experiment, static_cast<std::uint32_t>(report_.frames),
            options_.frames, report_.ok() ? "completed" : "failed", cliGpu, cliHostMs, cliGpuMs, gpu.memoryBudget(),
            sandbox.active() ? sandbox.experiment().metrics : std::nullopt, gpu.cooperativeMatrix);
    }
}
}
