#pragma once

#include "editor/EditorActions.hpp"
#include "editor/ProjectManager.hpp"
#include "editor/LeaveGuard.hpp"
#include "rhi/RmlVulkanRenderInterface.hpp"
#include <chrono>
#include "editor/SceneEditor.hpp"
#include "editor/AssetIndex.hpp"

struct SDL_Cursor;
struct SDL_SharedObject;
struct SDL_Window;

namespace vsb {
class SandboxRuntime;
struct Report;
struct TcpStatus;

class RmlEditor final : private rml::SystemHost {
  public:
    RmlEditor(SDL_Window *window, const VulkanContext &gpu, SandboxRuntime &runtime, Report &report,
              bool protectUnsaved, const std::filesystem::path &, std::optional<Project> &);
    ~RmlEditor();
    void projectRoot(std::filesystem::path root) { scene_.projectRoot = std::move(root); }
    void process(const SDL_Event &event);
    void update();
    void benchmarkSelection(const char* id) { scene_.selected = id; }
    void requestPlay() { action(rml::Action::play); }
    void requestClose() { action(rml::Action::exit); }
    void suspendViewport();
    bool awaitingLeaveDecision() const { return leave_.pending.has_value(); }
    bool exiting() const { return exiting_; }
    ViewportState &viewport() { return viewport_; }
    RmlVulkanRenderInterface &renderInterface() { return render_; }
    std::string selectedSurface() const { return visibleGuides() ? guides_.neural : std::string{}; }
    const GpuImage& compose(VkCommandBuffer, const GpuImage&);
    void begin(std::size_t slot, VkExtent2D extent, const TcpStatus *status, bool mcp, float delta,
               rml::UiTimings *timings = nullptr);

  private:
    using Clock = std::chrono::steady_clock;
    rml::RenderHost &renderer() override { return render_; }
    double elapsed() const override;
    void cursor(rml::Cursor shape) override;
    void textInput(bool active) override;
    std::string clipboard() override;
    void clipboard(const char *text) override;
    void log(bool error, std::string_view text) override;
    void action(rml::Action value) override { actions_.emplace_back(value); }
    void edit(rml::Edit value) override { actions_.emplace_back(std::move(value)); }
    void apply(const rml::Edit &);
    void syncScene();
    std::vector<rml::Field> bindings(const rml::Edit *change = nullptr);
    rml::Panels panels(const TcpStatus *, bool);
    rml::Handle thumbnail(std::string_view, float &) override;
    ProjectManager manager_;
    std::optional<Project> &project_;
    LeaveGuard leave_;
    bool editDirty_ = false, catalogReady_ = false;
    std::vector<rml::Asset> catalog_;
    std::string title_;
    struct OptionsKey {
        std::uint64_t generation, listing;
        std::size_t revision;
        std::string selection;
        bool operator==(const OptionsKey &) const = default;
    };
    std::optional<OptionsKey> optionsKey_;
    std::vector<rml::Choice> choices_;
    std::vector<rml::Asset> components_;
    std::string entityName_;
    void workflow(const rml::Edit &);
    void replace(const rml::Edit &);
    void operations(rml::Panels &);
    void operation(const rml::Edit &);
    void files(rml::Panels &);
    SceneEditor scene_;
    Gizmo gizmo_, drag_;
    Guides guides_;
    Interaction interaction_;
    rml::ViewportPreferences preferences_;
    glm::vec2 pointer_{-100,-100};
    float scale_ = 1;
    std::string dragId_;
    std::uint64_t dragGeneration_{};
    glm::mat4 inverseParent_{1};
    int hover_ = -1;
    bool visibleGuides() const;
    void tool(int) override;
    void pointer(rml::ViewInput) override;
    void cancelDrag();
    void refreshGuides();
    AssetIndex index_;
    std::filesystem::path folder_, asset_, path_;
    std::uint64_t logCursor_{};
    void select(std::string_view target) override;
    void camera(rml::Point delta, bool pan, float wheel) override;
    void refreshDimensions(VkExtent2D extent);
    void publishInspection();
    void inspectInput();
    std::filesystem::path inputFile_;
    uint64_t acknowledged_{};
    void updateViewportSize();

    SDL_Window *window_;
    SandboxRuntime &runtime_;
    Report &report_;
    bool protectUnsaved_, exiting_ = false;
    RmlVulkanRenderInterface render_;
    SDL_SharedObject *module_ = nullptr;
    rml::Document *document_ = nullptr;
    std::array<SDL_Cursor *, 5> cursors_{};
    ViewportState viewport_;
    std::vector<std::variant<rml::Action, rml::Edit>> actions_;
    std::filesystem::path inspection_;
    std::array<std::uint32_t, 2> candidate_{};
    Clock::time_point start_ = Clock::now(), changed_ = start_;
    Clock::time_point nextInspection_{};
    bool requested_ = false;
    std::string notice_;
    float frameDelta_ = 0;
};
} // namespace vsb
