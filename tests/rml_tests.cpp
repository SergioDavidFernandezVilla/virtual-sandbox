#include "editor/RmlDocument.hpp"
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace vsb::rml;
void check(bool valid, const char* message) {
    if (!valid)
        throw std::runtime_error(message);
}

struct Host final : SystemHost, RenderHost {
    RenderHost& renderer() override { return *this; }
    double elapsed() const override { return 0; }
    void cursor(Cursor) override {}
    void textInput(bool) override {}
    std::string clipboard() override { return {}; }
    void clipboard(const char*) override {}
    void log(bool, std::string_view message) override { std::cerr << message << '\n'; }
    void action(Action value) override { actions.push_back(value); }
    void select(std::string_view) override {}
    void camera(Point point, bool, float) override { cameraDelta.x += point.x; cameraDelta.y += point.y; }
    Handle compile(std::span<const Vertex>, std::span<const int>) override { return ++next; }
    void releaseGeometry(Handle) override {}
    void draw(Handle, Handle texture, Point, const Rect*) override { viewport |= texture == viewportTexture; }
    Handle generate(std::span<const std::uint8_t>, Size) override { return ++next; }
    Handle load(std::string_view, Size&) override { return 0; }
    void releaseTexture(Handle) override {}
    std::vector<Action> actions;
    Point cameraDelta;
    Handle next = 0;
    bool viewport = false;
};

void layoutCase() {
    const auto normal = layout({1280, 720}, 1.0f, {});
    check(normal.left == 210 && normal.right == 244 && normal.bottom == 146, "default split positions");
    for (const float scale : {1.0f, 1.5f, 2.0f}) {
        const auto small = layout({580, 400}, scale, {7000, 8000, 1000});
        check(small.left >= 0 && small.right >= 0 && small.bottom >= 0, "negative clamped pane");
        check(580 - small.left - small.right - 2 * small.gap >= minimumViewportPixels, "viewport width collapsed");
        const auto large = layout({1200, 800}, scale, {-1, -1, -1});
        check(large.left > 0 && large.right > 0 && large.bottom > 0, "minimum panel size");
    }
}

void domCase(const char* path) {
    Host host;
    ShellDocument document(host, path);
    const std::array rows{std::string("pbr_hdr")}, targets{std::string("final")};
    const Model model{"PBR Showcase", "1 render pass", "800 × 480", "", "final", rows, targets, {800, 480}};
    document.dimensions({1280, 720}, {1, 1}, 1);
    document.update(model);
    check(document.revision() == 1, "document did not load");
    check(document.inspect("experiment-name").text == "PBR Showcase", "missing DOM text");
    for (const auto* id : {"viewport-host", "btn-play", "btn-pause", "btn-step", "btn-stop", "status-bar"}) {
        const auto item = document.inspect(id);
        check(item.visible && item.bounds.width > 0 && item.bounds.height > 0, id);
    }
    check(document.inspect("btn-pause").disabled && !document.inspect("btn-play").disabled, "Edit transport state");
    document.render();
    check(host.viewport, "RML image did not render using the engine texture handle");
    const auto play = document.inspect("btn-play").bounds;
    SDL_Event event{};
    event.button.x = static_cast<float>(play.x + play.width / 2);
    event.button.y = static_cast<float>(play.y + play.height / 2);
    event.button.button = SDL_BUTTON_LEFT;
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    document.process(event, 0);
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    document.process(event, 0);
    check(host.actions == std::vector{Action::play}, "DOM click did not dispatch Play");
    const auto image = document.inspect("viewport-image").bounds;
    const float x = static_cast<float>(image.x + image.width / 2), y = static_cast<float>(image.y + image.height / 2);
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.x = x;
    event.button.y = y;
    document.process(event, 0);
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.x = x + 10;
    event.motion.y = y + 15;
    document.process(event, 0);
    check(host.cameraDelta.x == 10 && host.cameraDelta.y == 15, "viewport drag was not routed to the camera");
    document.suspend();
    document.dimensions({1280, 720}, {1.5f, 1.5f}, 1.5f);
    document.update(model);
    check(document.inspect("status-bar").bounds.height == 41, "status bar did not scale in dp");
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_R;
    event.key.repeat = false;
    document.process(event, SDL_KMOD_CTRL);
    document.update(model);
    check(document.revision() == 2, "reload after resize did not commit the new document");
}
}

int main(int argc, char** argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected layout or the RML asset root");
        if (std::string_view(argv[1]) == "layout")
            layoutCase();
        else
            domCase(argv[1]);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
