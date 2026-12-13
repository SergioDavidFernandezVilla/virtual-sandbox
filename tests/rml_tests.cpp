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
    std::vector<Edit> edits;
    void edit(Edit item) override { edits.push_back(std::move(item)); }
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
    const std::array targets{std::string("final")};
    Panels data;
    data.scene = true;
    data.tree = {{"root", "Root", ""}, {"metal", "Polished copper", "root", 1}};
    data.selection = "metal";
    data.fields = {{"Transform", "transform-position", "Position", {1, 2, 3}, 3},
                   {"PBR Material", "pbr-albedo", "Albedo", {1, .5, 0, 1}, 4, .01, 0, 1, true}};
    data.files = {{"a.vsbnn", "a.vsbnn", "MLP", true}};
    data.logs = {{1, 0, "one"}, {2, 1, "two"}};
    data.passes = {{"draw", 1.}};
    data.total = 2;
    Model model{"PBR Showcase", "1 render pass", "", "final", targets, {800, 480}};
    model.panels = &data;
    document.dimensions({1280, 720}, {1, 1}, 1);
    document.update(model);
    check(document.inspect("entity-metal").text == "Polished copper", "real hierarchy");
    check(matches("Polished copper", "COPPER") && !matches("Root", "metal"), "tree filter");
    check(document.inspect("transform-position-x").text == "X 1", "vector");
    check(document.inspect("pbr-albedo").visible, "swatch");
    check(document.inspect("asset-a_2evsbnn").text.find("MLP") != std::string::npos, "badge");
    check(document.inspect("console-rows").text == "onetwo", "log");
    data.logs.push_back({3, 2, "three"});
    document.update(model);
    check(document.inspect("console-rows").text == "onetwothree", "incremental log");
    check(document.inspect("gpu-bars").text.find("50.0%") != std::string::npos, "gpu bar");
    check(document.inspect("outliner-header").bounds.height == document.inspect("viewport-header").bounds.height,
          "align");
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
    SDL_Event event{};
    auto click = [&](const char* id) {
        const auto rect = document.inspect(id).bounds;
        event.button.x = static_cast<float>(rect.x + rect.width / 2);
        event.button.y = static_cast<float>(rect.y + rect.height / 2);
        event.button.button = SDL_BUTTON_LEFT;
        event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        document.process(event, 0);
        event.type = SDL_EVENT_MOUSE_BUTTON_UP;
        document.process(event, 0);
        document.update(model);
    };
    click("entity-root");
    check(host.edits.size() == 1 && host.edits.front().op == Op::select && host.edits.front().id == "root",
          "entity selection did not use stable ID");
    click("assets-list");
    check(document.inspect("asset-a_2evsbnn").classes.find("list") != std::string::npos, "list view");
    click("assets-grid");
    check(document.inspect("asset-a_2evsbnn").classes.find("list") == std::string::npos, "grid view");
    click("tab-console");
    click("console-clear");
    check(document.inspect("console-rows").text.empty(), "clear log cursor");
    data.logs = {{4, 2, "next"}};
    document.update(model);
    check(document.inspect("console-rows").text == "next", "new log after clear");
    click("btn-play");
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
        if(argc==3 && std::string_view(argv[1])=="workflow"){
            Host host;
            ShellDocument document(host,argv[2]);
            Panels data;
            Model model{};
            model.panels=&data;
            data.hub=true;
            document.update(model);
            check(document.inspect("project-hub").visible && document.inspect("hub-create").visible,"Hub");
            check(!document.inspect("viewport-image").visible,"Hub viewport");
            UiTimings timings;
            model.timings=&timings;
            document.update(model);
            check(timings.updates==1,"stable Hub");
            data.hub=false;
            data.unsaved=true;
            document.update(model);
            for(auto id:{"modal-unsaved-changes","btn-unsaved-save","btn-unsaved-discard","btn-unsaved-cancel"})
                check(document.inspect(id).visible,id);
            timings={};
            document.update(model);
            check(timings.updates==1,"stable modal");
            return 0;
        }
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
