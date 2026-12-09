#pragma once
#include "rhi/Frame.hpp"
#include <array>
#include <memory>

namespace vsb {
class EditorApp;
class ImGuiLayer;
struct Readback;
class SandboxRuntime;
class Swapchain;
class TcpControlServer;
struct DrawImage;
struct Report;

struct PresentFrame {
    Swapchain& chain;
    ImGuiLayer& overlay;
    EditorApp& editor;
    bool& rebuild;
};

class FrameRenderer {
public:
    FrameRenderer(const VulkanContext& gpu, Report& report, bool window, bool mcp,
                  const TcpControlServer* listener);
    bool draw(SandboxRuntime& sandbox, DrawImage* clearImage, float delta,
              Readback* readback = nullptr, PresentFrame* present = nullptr);

private:
    Report& report_;
    bool mcp_;
    const TcpControlServer* listener_;
    std::array<std::unique_ptr<Frame>, MAX_FRAMES_IN_FLIGHT> frames_;
};
}
