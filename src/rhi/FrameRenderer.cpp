#include "rhi/FrameRenderer.hpp"
#include "rhi/FrameBenchmark.hpp"
#include "control/TcpBridge.hpp"
#include "core/Report.hpp"
#include "editor/EditorApp.hpp"
#include "editor/RmlEditor.hpp"
#include "rhi/ImGuiLayer.hpp"
#include "rhi/Swapchain.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include <chrono>

namespace vsb {
namespace {
bool needsRebuild(VkResult result) {
    return result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR;
}
}

FrameRenderer::FrameRenderer(const VulkanContext& gpu, Report& report, bool window, bool mcp,
                             const TcpControlServer* listener, const TcpStatus* listenerStartupError)
    : report_(report), mcp_(mcp), listener_(listener), listenerStartupError_(listenerStartupError) {
    for (auto& frame : frames_)
        frame = std::make_unique<Frame>(gpu, window);
}

bool FrameRenderer::draw(SandboxRuntime& sandbox, DrawImage* clearImage, float delta,
    Readback* readback, PresentFrame* present, bool cached, bool fixed, bool evaluateOnly) {
    using Clock = std::chrono::steady_clock;
    renderedExperiment_ = false;
    const auto start = Clock::now();
    const auto slot = static_cast<std::size_t>(report_.frames % frames_.size());
    auto& frame = *frames_[slot];
    auto* sample = benchmark && sandbox.active() ? &benchmark->current : nullptr;
    auto mark = start;
    frame.wait();
    if (sample)
        sample->slot = rml::UiTimings::elapsed(start);

    std::uint32_t index = 0;
    VkSemaphore finished = VK_NULL_HANDLE;
    if (present) {
        if (sample)
            mark = Clock::now();
        const auto result = present->chain.acquire(frame.acquired, index);
        if (sample) {
            sample->acquire = rml::UiTimings::elapsed(mark);
            sample->window = present->chain.extent;
            sample->mode = present->chain.presentMode;
        }
        if (result == VK_ERROR_OUT_OF_DATE_KHR) {
            present->rebuild = true;
            return false;
        }
        if (result == VK_TIMEOUT || result == VK_NOT_READY)
            return false;
        present->rebuild = result == VK_SUBOPTIMAL_KHR;
        if (!present->rebuild)
            VK_CHECK(result);
        finished = present->chain.finished[index];
    }

    auto* experiment = sandbox.active() ? &sandbox.experiment() : nullptr;
    ViewportState* viewport = nullptr;
    if (present) {
        const auto status = listener_ ? std::optional(listener_->status()) : std::nullopt;
        const auto* mcpStatus = status ? &*status : listenerStartupError_;
        if (present->rml) {
            if (experiment && !sandbox.playback().active())
                experiment->retainSceneDepth();
            present->rml->begin(slot, present->chain.extent, mcpStatus, mcp_, delta,
                                sample ? &sample->ui : nullptr);
            viewport = &present->rml->viewport();
        } else {
            auto& overlay = *present->overlay;
            overlay.thumbnails->begin(slot);
            overlay.begin();
            const auto texture = experiment ? overlay.viewportTexture(slot, experiment->draw.view()) : 0;
            present->editor->draw(sandbox, mcpStatus, mcp_, texture, *overlay.thumbnails, delta);
            viewport = &present->editor->viewport();
        }
    }

    const auto commands = frame.begin();
    if (sample) {
        benchmark->span.begin(slot, commands);
        benchmark->span.beginPass(slot, commands, 0);
    }
    auto& playback = sandbox.playback();
    const bool advance = !evaluateOnly && (!viewport || playback.advance());
    const bool renderExperiment = experiment && !cached && (advance || experiment->needsFrame());
    if (renderExperiment) {
        experiment->record(slot, commands, viewport && playback.stepping() ? 1.0f / 60.0f : delta,
                           fixed || report_.headless, advance);
        if (viewport)
            playback.recorded();
    } else if (clearImage) {
        clearImage->clear(commands, report_.frames);
    }

    if (readback) {
        if (experiment)
            experiment->prepareReadback(commands);
        readback->copy(commands, experiment ? experiment->draw.image : clearImage->image);
    }

    if (present) {
        if (present->overlay)
            present->overlay->thumbnails->upload(commands);
        if (viewport->renderedImage) {
            const auto& image = experiment->prepareSample(commands, viewport->target.name);
            const bool final = image.image == experiment->draw.image;
            const bool depth = image.aspect == VK_IMAGE_ASPECT_DEPTH_BIT && !viewport->target.name.starts_with('@');
            const bool field = experiment->neural() && viewport->target.name == "field";
            if (present->rml)
                present->rml->renderInterface().bindViewport(present->rml->compose(commands, image), final,
                                                             experiment->premultipliedOutput(), field, depth);
            else
                present->overlay->bindViewport(slot, image, final, experiment->premultipliedOutput(), depth, field);
        }
        const auto destination = present->chain.images[index];
        transition(commands, destination, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        if (sample)
            mark = Clock::now();
        if (present->rml)
            present->rml->renderInterface().render(commands, present->chain.views[index], present->chain.extent);
        else
            present->overlay->render(commands, present->chain.views[index], present->chain.extent);
        if (sample)
            sample->record = rml::UiTimings::elapsed(mark);
        transition(commands, destination, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    }

    if (sample) {
        benchmark->span.endPass(slot, commands);
        mark = Clock::now();
    }
    frame.submit(finished);
    if (sample) {
        sample->submit = rml::UiTimings::elapsed(mark);
        mark = Clock::now();
    }
    if (present) {
        const auto result = present->chain.present(index);
        if (sample)
            sample->present = rml::UiTimings::elapsed(mark);
        if (needsRebuild(result))
            present->rebuild = true;
        else
            VK_CHECK(result);
    }

    // Experiment descriptors and mapped UBOs are updated in place between frames.
    if (sample)
        mark = Clock::now();
    if (!present || experiment || readback)
        frame.wait();
    if (sample) {
        sample->wait = rml::UiTimings::elapsed(mark);
        sample->gpu = benchmark->span.singlePassMs(slot);
    }
    if (renderExperiment) {
        experiment->profiler.collect(slot, report_);
        experiment->collectMetrics(slot);
    }
    if (sample) {
        sample->executed = renderExperiment;
        sample->graph = renderExperiment ? experiment->profiler.lastTotal() : 0;
        sample->image = experiment->draw.extent;
        sample->play = playback.active();
        sample->step = experiment->metrics ? experiment->metrics->step : 0;
        sample->draw = rml::UiTimings::elapsed(start);
    }
    renderedExperiment_ = renderExperiment;
    ++report_.frames;
    report_.totalFrameMs += std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    return true;
}
}
