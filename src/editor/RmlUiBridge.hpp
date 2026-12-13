#pragma once

#include <array>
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
inline constexpr std::array inspectedIds{
    "viewport-host", "viewport-image", "btn-play", "btn-pause", "btn-step", "btn-stop", "transport",
    "playback-status", "status-bar", "panel-outliner", "panel-inspector", "panel-bottom", "split-left",
    "split-right", "split-bottom", "menu-file", "menu-view", "reload-ui", "view-target", "experiment-name",
    "experiment-detail", "ui-notice", "outliner-rows"};

struct Point { float x = 0, y = 0; };
struct Size { int width = 0, height = 0; };
struct Rect {
    int x = 0, y = 0, width = 0, height = 0;
    bool contains(float px, float py) const {
        return px >= x && py >= y && px < static_cast<float>(x) + width && py < static_cast<float>(y) + height;
    }
};
struct Vertex { Point position; std::uint8_t color[4]; Point uv; };
struct DomElement {
    std::string text, classes;
    Rect bounds;
    bool visible = false, disabled = false;
};
enum class Mode { edit, play, paused };
enum class Action { play, pause, step, stop, exit };
enum class Cursor { arrow, pointer, text, horizontal, vertical };

struct Model {
    std::string_view name, detail, status, notice, target;
    std::span<const std::string> outliner, targets;
    Size image;
    Mode mode = Mode::edit;
    bool busy = false;
};

class RenderHost {
public:
    virtual ~RenderHost() = default;
    virtual Handle compile(std::span<const Vertex> vertices, std::span<const int> indices) = 0;
    virtual void releaseGeometry(Handle handle) = 0;
    virtual void draw(Handle geometry, Handle texture, Point translation, const Rect* scissor) = 0;
    virtual Handle generate(std::span<const std::uint8_t> rgba, Size size) = 0;
    virtual Handle load(std::string_view path, Size& size) = 0;
    virtual void releaseTexture(Handle handle) = 0;
};

class SystemHost {
public:
    virtual ~SystemHost() = default;
    virtual RenderHost& renderer() = 0;
    virtual double elapsed() const = 0;
    virtual void cursor(Cursor shape) = 0;
    virtual void textInput(bool active) = 0;
    virtual std::string clipboard() = 0;
    virtual void clipboard(const char* text) = 0;
    virtual void log(bool error, std::string_view text) = 0;
    virtual void action(Action action) = 0;
    virtual void select(std::string_view target) = 0;
    virtual void camera(Point delta, bool pan, float wheel) = 0;
};

class Document {
public:
    virtual void destroy() noexcept = 0;
    virtual void dimensions(Size pixels, Point density, float scale) = 0;
    virtual void process(const SDL_Event& event, unsigned modifiers) = 0;
    virtual void suspend() = 0;
    virtual void update(const Model& model) = 0;
    virtual void render() = 0;
    virtual DomElement inspect(const char* id) const = 0;
    virtual bool resizing() const = 0;
    virtual unsigned revision() const = 0;

protected:
    ~Document() = default;
};

using CreateDocument = Document* (*)(SystemHost*, const char*);
inline constexpr const char* createDocumentSymbol = "vsbCreateRmlDocument";
}
