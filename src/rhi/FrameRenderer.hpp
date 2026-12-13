#pragma once
#include "rhi/Frame.hpp"
#include <array>
#include <memory>

namespace vsb {
class EditorApp;
class ImGuiLayer;
class RmlEditor;
struct Readback;
class SandboxRuntime;
class Swapchain;
class TcpControlServer;
struct DrawImage;
struct Report;
struct TcpStatus;

struct FrameBenchmark;
struct PresentFrame {
    Swapchain& chain;
    bool& rebuild;
    ImGuiLayer* overlay = nullptr;
    EditorApp* editor = nullptr;
    RmlEditor* rml = nullptr;
};

class FrameRenderer {
public:
    FrameRenderer(const VulkanContext& gpu, Report& report, bool window, bool mcp,
                  const TcpControlServer* listener, const TcpStatus* listenerStartupError = nullptr);
    bool draw(SandboxRuntime& sandbox, DrawImage* clearImage, float delta,
              Readback* readback = nullptr, PresentFrame* present = nullptr, bool cached = false, bool fixed = false, bool evaluateOnly = false);
    FrameBenchmark* benchmark = nullptr;
    bool renderedExperiment() const { return renderedExperiment_; }

private:
    Report& report_;
    bool mcp_;
    const TcpControlServer* listener_;
    const TcpStatus* listenerStartupError_;
    bool renderedExperiment_ = false;
    std::array<std::unique_ptr<Frame>, MAX_FRAMES_IN_FLIGHT> frames_;
};
}
