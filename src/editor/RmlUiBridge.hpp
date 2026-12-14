#pragma once

#include "editor/RmlControls.hpp"
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>

union SDL_Event;

namespace vsb::rml {
using Handle = std::uintptr_t;
inline constexpr Handle viewportTexture = std::numeric_limits<Handle>::max();
inline constexpr std::array tools{"viewport-select","viewport-translate","viewport-rotate","viewport-scale",
                                  "viewport-space","viewport-overlays","viewport-reset"};
inline constexpr std::array inspectedIds{"workspace",
                                         "project-hub",
                                         "modal-unsaved-changes",
                                         "btn-unsaved-save",
                                         "btn-unsaved-discard",
                                         "btn-unsaved-cancel",
                                         "modal-form",
                                         "form-confirm",
                                         "form-cancel",
                                         "form-path",
                                         "form-pipeline",
                                         "form-options",
                                         "form-title",
                                         "hub-create",
                                         "hub-folder",
                                         "hub-name",
                                         "hub-open",
                                         "hub-search",
                                         "hub-results",
                                         "hub-templates",
                                         "template-detail",
                                         "hub-error",
                                         "save-error",
                                         "file-exit",
                                         "file-save",
                                         "file-new",
                                         "file-open",
                                         "file-save-as",
                                         "file-hub",
                                         "file-menu",
                                         "tree-types",
                                         "tree-edit",
                                         "btn-add-component",
                                         "component-actions",
                                         "asset-open",
                                         "asset-create",
                                         "asset-assign",
                                         "dirty-title",
                                         "viewport-host",
                                         "viewport-image",
                                         "btn-play",
                                         "btn-pause",
                                         "btn-step",
                                         "btn-stop",
                                         "transport",
                                         "playback-status",
                                         "status-bar",
                                         "panel-outliner",
                                         "panel-inspector",
                                         "panel-bottom",
                                         "split-left",
                                         "split-right",
                                         "split-bottom",
                                         "menu-file",
                                         "menu-view",
                                         "reload-ui",
                                         "view-target",
                                         "experiment-name",
                                         "experiment-detail",
                                         "ui-notice",
                                         "outliner-rows",
                                         "outliner-header",
                                         "inspector-header",
                                         "viewport-header",
                                         "view-chevron",
                                         "status-message",
                                         "status-metrics",
                                         "status-mcp",
                                         "outliner-search",
                                         "tree-create",
                                         "tree-delete",
                                         "inspector-fields",
                                         "assets-grid",
                                         "assets-list",
                                         "assets-search",
                                         "asset-rows",
                                         "asset-path",
                                         "tab-assets",
                                         "tab-console",
                                         "tab-shader-errors",
                                         "tab-profiler",
                                         "tab-mcp",
                                         "console-search",
                                         "console-clear",
                                         "console-rows",
                                         "shader-errors",
                                         "profiler-metrics",
                                         "gpu-bars",
                                         "loss-sparkline",
                                         "mcp",
                                         "assets",
                                         "console",
                                         "profiler",
                                         "log-0",
                                         "log-1",
                                         "log-2"};

struct Point {
    float x = 0, y = 0;
};
struct Size {
    int width = 0, height = 0;
};
struct Rect {
    int x = 0, y = 0, width = 0, height = 0;
    bool contains(float px, float py) const {
        return px >= x && py >= y && px < static_cast<float>(x) + width && py < static_cast<float>(y) + height;
    }
};
struct Vertex {
    Point position;
    std::uint8_t color[4];
    Point uv;
};
struct DomElement {
    std::string text, classes;
    Rect bounds;
    bool visible = false, disabled = false;
};
enum class Mode { edit, play, paused };
enum class Action { play, pause, step, stop, exit };
enum class Cursor { arrow, pointer, text, horizontal, vertical };

struct UiTimings {
    using Clock = std::chrono::steady_clock;
    double panels = 0, refresh = 0, layout = 0, update = 0, second = 0, geometry = 0;
    unsigned updates = 0, fitReasons = 0;

    static double elapsed(Clock::time_point start) {
        return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }
};

enum class Pointer { down, move, up, cancel, wheel };
struct ViewInput {
    Pointer event;
    Point uv, delta;
    int button;
    float wheel;
    bool inside;
    bool pan = false;
};
struct Model {
    std::string_view name, detail, notice, target;
    std::span<const std::string> targets;
    Size image;
    Mode mode = Mode::edit;
    bool busy = false;
    const Panels *panels = nullptr;
    UiTimings *timings = nullptr;
    int tool = 0;
    bool local = true, guides = false;
};

class RenderHost {
  public:
    virtual ~RenderHost() = default;
    virtual Handle compile(std::span<const Vertex> vertices, std::span<const int> indices) = 0;
    virtual void releaseGeometry(Handle handle) = 0;
    virtual void draw(Handle geometry, Handle texture, Point translation, const Rect *scissor) = 0;
    virtual Handle generate(std::span<const std::uint8_t> rgba, Size size) = 0;
    virtual Handle load(std::string_view path, Size &size) = 0;
    virtual void releaseTexture(Handle handle) = 0;
};

class SystemHost {
  public:
    virtual ~SystemHost() = default;
    virtual RenderHost &renderer() = 0;
    virtual double elapsed() const = 0;
    virtual void cursor(Cursor shape) = 0;
    virtual void textInput(bool active) = 0;
    virtual std::string clipboard() = 0;
    virtual void clipboard(const char *text) = 0;
    virtual void log(bool error, std::string_view text) = 0;
    virtual void edit(Edit) {}
    virtual Handle thumbnail(std::string_view, float &) { return 0; }
    virtual void action(Action action) = 0;
    virtual void select(std::string_view target) = 0;
    virtual void tool(int) {}
    virtual void pointer(ViewInput input) {
        if (input.event == Pointer::move && input.button >= 0)
            camera(input.delta,input.button != 0,0);
        if (input.event == Pointer::wheel) camera({},false,input.wheel);
    }
    virtual void camera(Point delta, bool pan, float wheel) = 0;
};

class Document {
  public:
    virtual void destroy() noexcept = 0;
    virtual void dimensions(Size pixels, Point density, float scale) = 0;
    virtual void process(const SDL_Event &event, unsigned modifiers) = 0;
    virtual void suspend() = 0;
    virtual void update(const Model &model) = 0;
    virtual std::span<const std::string> ids() const = 0;
    virtual void render() = 0;
    virtual DomElement inspect(const char *id) const = 0;
    virtual bool resizing() const = 0;
    virtual unsigned revision() const = 0;

  protected:
    ~Document() = default;
};

using CreateDocument = Document *(*)(SystemHost *, const char *);
inline constexpr const char *createDocumentSymbol = "vsbCreateRmlDocument";
} // namespace vsb::rml
