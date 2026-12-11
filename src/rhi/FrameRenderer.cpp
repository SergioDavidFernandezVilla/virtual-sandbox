#include "rhi/FrameRenderer.hpp"
#include "control/TcpBridge.hpp"
#include "core/Report.hpp"
#include "editor/EditorApp.hpp"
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
    Readback* readback, PresentFrame* present) {
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    const auto slot = static_cast<std::size_t>(report_.frames % frames_.size());
    auto& frame = *frames_[slot];
    frame.wait();

    std::uint32_t index = 0;
    VkSemaphore finished = VK_NULL_HANDLE;
    if (present) {
        const auto result = present->chain.acquire(frame.acquired, index);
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
        present->overlay.begin();
        const auto status = listener_ ? std::optional(listener_->status()) : std::nullopt;
        const auto texture = experiment ? present->overlay.viewportTexture(experiment->draw.view()) : 0;
        present->editor.draw(sandbox, status ? &*status : listenerStartupError_, mcp_, texture, delta);
        viewport = &present->editor.viewport();
    }

    const auto commands = frame.begin();
    const bool advance = !viewport || viewport->playing || viewport->step;
    const bool renderExperiment = experiment && (advance || experiment->needsFrame());
    if (renderExperiment) {
        experiment->record(slot, commands, viewport && viewport->step ? 1.0f / 60.0f : delta,
                           report_.headless, advance);
        if (viewport)
            viewport->step = false;
    } else if (clearImage) {
        clearImage->clear(commands, report_.frames);
    }

    if (readback) {
        if (experiment)
            experiment->prepareReadback(commands);
        readback->copy(commands, experiment ? experiment->draw.image : clearImage->image);
    }

    if (present) {
        if (viewport->renderedImage)
            experiment->prepareSample(commands);
        const auto destination = present->chain.images[index];
        transition(commands, destination, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        present->overlay.render(commands, present->chain.views[index], present->chain.extent);
        transition(commands, destination, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    }

    frame.submit(finished);
    if (present) {
        const auto result = present->chain.present(index);
        if (needsRebuild(result))
            present->rebuild = true;
        else
            VK_CHECK(result);
    }

    // Experiment descriptors and mapped UBOs are updated in place between frames.
    if (!present || experiment || readback)
        frame.wait();
    if (renderExperiment)
        experiment->profiler.collect(slot, report_);
    ++report_.frames;
    report_.totalFrameMs += std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    return true;
}
}
