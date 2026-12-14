#include "editor/RmlEditor.hpp"
#include "control/TcpBridge.hpp"
#include "core/PathText.hpp"
#include "core/Report.hpp"
#include "editor/RmlLayout.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdlib>
#include <format>
#include <stdexcept>

namespace vsb {
RmlEditor::RmlEditor(SDL_Window *window, const VulkanContext &gpu, SandboxRuntime &runtime, Report &report,
                     bool protectUnsaved, const std::filesystem::path &config, std::optional<Project> &project)
    : manager_(config), project_(project), window_(window), runtime_(runtime), report_(report),
      protectUnsaved_(protectUnsaved), render_(gpu) {
    gizmo_.tool = Tool::move;
    const auto *root = SDL_getenv("VSB_RML_ASSETS");
    if (const auto *path = SDL_getenv("VSB_RML_INSPECT"))
        inspection_ = pathFromText(path);
    if (const auto *path = SDL_getenv("VSB_RML_INPUT"); path && !inspection_.empty())
        inputFile_ = pathFromText(path);
    const auto *executable = SDL_GetBasePath();
    if (!executable)
        throw std::runtime_error(SDL_GetError());
    const auto path = pathText(pathFromText(executable) / VSB_RML_MODULE);
    module_ = SDL_LoadObject(path.c_str());
    if (!module_)
        throw std::runtime_error("Could not load RmlUi module " + path + ": " + SDL_GetError());
    try {
        const auto create = reinterpret_cast<rml::CreateDocument>(SDL_LoadFunction(module_, rml::createDocumentSymbol));
        if (!create)
            throw std::runtime_error(SDL_GetError());
        document_ = create(this, root ? root : VSB_RML_ASSET_DIR);
    } catch (...) {
        SDL_UnloadObject(module_);
        SDL_SetCursor(SDL_GetDefaultCursor());
        for (auto *cursor : cursors_)
            if (cursor)
                SDL_DestroyCursor(cursor);
        throw;
    }
}

RmlEditor::~RmlEditor() {
    document_->destroy();
    SDL_UnloadObject(module_);
    SDL_SetCursor(SDL_GetDefaultCursor());
    for (auto *cursor : cursors_)
        if (cursor)
            SDL_DestroyCursor(cursor);
}

double RmlEditor::elapsed() const { return std::chrono::duration<double>(Clock::now() - start_).count(); }
void RmlEditor::cursor(rml::Cursor shape) {
    constexpr std::array types{SDL_SYSTEM_CURSOR_DEFAULT, SDL_SYSTEM_CURSOR_POINTER, SDL_SYSTEM_CURSOR_TEXT,
                               SDL_SYSTEM_CURSOR_EW_RESIZE, SDL_SYSTEM_CURSOR_NS_RESIZE};
    const auto index = static_cast<std::size_t>(shape);
    auto &cursor = cursors_.at(index);
    if (!cursor)
        cursor = SDL_CreateSystemCursor(types[index]);
    if (cursor)
        SDL_SetCursor(cursor);
}
void RmlEditor::textInput(bool active) {
    if (active)
        SDL_StartTextInput(window_);
    else
        SDL_StopTextInput(window_);
}
std::string RmlEditor::clipboard() {
    std::unique_ptr<char, decltype(&SDL_free)> text(SDL_GetClipboardText(), SDL_free);
    return text ? text.get() : "";
}
void RmlEditor::clipboard(const char *text) { SDL_SetClipboardText(text); }
void RmlEditor::log(bool error, std::string_view text) {
    report_.logs.push(error ? LogLevel::error : LogLevel::warning, text);
    notice_ = text;
}

void RmlEditor::process(const SDL_Event &event) {
    const auto id = SDL_GetWindowFromEvent(&event);
    if (id && id != window_)
        return;
    if (event.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED || event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
        int width = 0, height = 0;
        if (SDL_GetWindowSizeInPixels(window_, &width, &height) && width > 0 && height > 0)
            refreshDimensions({static_cast<unsigned>(width), static_cast<unsigned>(height)});
    }
    const auto modifiers =
        event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP ? event.key.mod : SDL_GetModState();
    document_->process(event, modifiers);
}

void RmlEditor::suspendViewport() {
    document_->suspend();
    viewport_.resize.reset();
    requested_ = false;
}

void RmlEditor::update() {
    syncScene();
    if (!inputFile_.empty())
        inspectInput();
    if (interaction_.gesture != Gesture::idle &&
        (viewport_.jobBusy || leave_.pending || dragGeneration_ != runtime_.generation())) cancelDrag();
    if (viewport_.jobBusy)
        scene_.history().cancelPreview(PreviewSource::inspector);
    for (const auto &event : std::exchange(actions_, {})) {
        cancelDrag();
        auto &play = runtime_.playback();
        try {
            if (const auto *change = std::get_if<rml::Edit>(&event)) {
                if (change->op == rml::Op::workflow)
                    workflow(*change);
                else if (!leave_.pending && !viewport_.jobBusy && runtime_.active())
                    apply(*change);
                continue;
            }
            auto value = std::get<rml::Action>(event);
            if (value == rml::Action::exit) {
                if (play.active()) {
                    scene_.selected = runtime_.stop().selection;
                    syncScene();
                }
                workflow({rml::Op::workflow, "file-exit"});
                continue;
            }
            if (leave_.pending || viewport_.jobBusy || !runtime_.active())
                continue;
            switch (value) {
            case rml::Action::play:
                if (play.mode() == Playback::edit) {
                    scene_.history().finishPreview(PreviewSource::inspector);
                    editDirty_ = scene_.history().dirty_since_save();
                    runtime_.play(scene_.selected, false);
                    syncScene();
                } else
                    play.transport(Transport::resume);
                break;
            case rml::Action::pause:
                play.transport(Transport::pause);
                break;
            case rml::Action::step:
                play.transport(Transport::step);
                break;
            case rml::Action::stop:
                if (play.active()) {
                    scene_.selected = runtime_.stop().selection;
                    syncScene();
                }
                break;
            default:
                break;
            }
        } catch (const std::exception &error) {
            syncScene();
            scene_.history().cancelPreview();
            log(true, error.what());
        }
    }
}

void RmlEditor::select(std::string_view target) {
    if (std::ranges::find(viewport_.target.choices, target) != viewport_.target.choices.end())
        viewport_.target.name = target;
}
void RmlEditor::camera(rml::Point delta, bool pan, float wheel) {
    if (!runtime_.active() || viewport_.jobBusy)
        return;
    auto &camera = runtime_.experiment().camera;
    if (pan)
        camera.pan(delta.x, delta.y);
    else if (delta.x || delta.y)
        camera.rotate(-delta.x, -delta.y);
    if (wheel)
        camera.zoom(wheel);
}

void RmlEditor::refreshDimensions(VkExtent2D extent) {
    int width = 0, height = 0;
    SDL_GetWindowSize(window_, &width, &height);
    const float scale = SDL_GetWindowDisplayScale(window_);
    const rml::Point density{static_cast<float>(extent.width) / std::max(1, width),
                             static_cast<float>(extent.height) / std::max(1, height)};
    scale_ = scale > 0 ? scale : 1.f;
    document_->dimensions({static_cast<int>(extent.width), static_cast<int>(extent.height)}, density,
                          std::isfinite(scale) && scale > 0 ? scale : 1.0f);
}

void RmlEditor::updateViewportSize() {
    const auto area = document_->inspect("viewport-host").bounds;
    viewport_.renderedImage = runtime_.active() && document_->inspect("viewport-image").visible;
    if (area.width < rml::minimumViewportPixels || area.height < rml::minimumViewportPixels || !runtime_.active()) {
        viewport_.resize.reset();
        return;
    }
    const std::array measured{static_cast<unsigned>(area.width), static_cast<unsigned>(area.height)};
    if (candidate_ != measured) {
        candidate_ = measured;
        changed_ = Clock::now();
        requested_ = false;
        viewport_.resize.reset();
    }
    if (!requested_ && !leave_.pending && !document_->resizing() && !viewport_.jobBusy &&
        Clock::now() - changed_ >= std::chrono::milliseconds(150)) {
        viewport_.resize = candidate_;
        requested_ = true;
    }
}

void RmlEditor::begin(std::size_t slot, VkExtent2D extent, const TcpStatus *listener, bool mcp, float delta,
                      rml::UiTimings *timings) {
    frameDelta_ = frameDelta_ > 0 ? frameDelta_ * 0.9f + delta * 0.1f : delta;
    render_.begin(slot);
    refreshDimensions(extent);
    const auto playback = runtime_.playback().mode();
    viewport_.mode = playback;
    const auto mode = playback == Playback::edit   ? rml::Mode::edit
                      : playback == Playback::play ? rml::Mode::play
                                                   : rml::Mode::paused;
    std::string resolution = "--", gpu = "--", name = "No experiment", detail;
    rml::Size image;
    if (runtime_.active()) {
        auto &experiment = runtime_.experiment();
        viewport_.target.refresh(experiment.graph());
        const auto &target = experiment.target(viewport_.target.name);
        const auto size =
            target.inspectable && target.layout != VK_IMAGE_LAYOUT_UNDEFINED ? target.extent : experiment.draw.extent;
        image = {static_cast<int>(size.width), static_cast<int>(size.height)};
        resolution = std::format("{} × {}", experiment.draw.extent.width, experiment.draw.extent.height);
        if (experiment.profiler.timestampsAvailable())
            gpu = std::format("{:.2f}", experiment.profiler.last().total);
        if (const auto *scene = runtime_.scene()) {
            name = scene->name;
        } else {
            name = report_.experiment;
        }
    } else if (runtime_.issue()) {
        detail = runtime_.issue()->diagnostic.message;
    }
    constexpr std::uint64_t mib = 1024ull * 1024;
    const auto &metrics = viewport_.status;
    const auto ram = metrics.rss ? std::to_string(*metrics.rss / mib) : "--";
    const auto vram = metrics.memory.available ? std::to_string(metrics.memory.used / mib) : "--";
    const auto connection = listener ? (!listener->error.empty() ? "error"
                                        : listener->clients      ? "connected"
                                                                 : "listening")
                            : mcp    ? "stdio"
                                     : "off";
    auto start = timings ? Clock::now() : Clock::time_point{};
    auto data = panels(listener, mcp);
    files(data);
    if (data.dirty)
        name += " *";
    auto title = std::string(data.dirty ? "virtualSandbox *" : "virtualSandbox");
    if (title_ != title)
        SDL_SetWindowTitle(window_, (title_ = title).c_str());
    if (timings)
        timings->panels = rml::UiTimings::elapsed(start);
    data.status = {resolution, std::format("{:.0f} FPS", frameDelta_ > 0 ? 1.f / frameDelta_ : 0.f), gpu + " ms GPU",
                   "VRAM " + vram + " MiB / RSS " + ram + " MiB", std::string("MCP ") + connection};
    const auto notice = notice_;
    const auto revision = document_->revision();
    document_->update({name, detail, notice, viewport_.target.name, viewport_.target.choices, image, mode,
                       viewport_.jobBusy, &data, timings, int(gizmo_.tool), gizmo_.local, visibleGuides()});
    if (document_->revision() != revision)
        notice_.clear();
    updateViewportSize();
    if (timings)
        start = Clock::now();
    document_->render();
    if (timings)
        timings->geometry = rml::UiTimings::elapsed(start);
    if (visibleGuides()) refreshGuides();
    publishInspection();
}
} // namespace vsb
