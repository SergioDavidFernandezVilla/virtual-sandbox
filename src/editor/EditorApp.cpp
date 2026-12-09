#include "editor/EditorApp.hpp"
#include "core/PathText.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include <chrono>
#include <utility>

namespace vsb {
namespace fs = std::filesystem;

EditorApp::EditorApp(SDL_Window* window, const fs::path& config, std::optional<Project>& project, Report& report)
    : window_(window), manager_(config), project_(project), report_(report) {}

void EditorApp::start(SandboxRuntime& runtime, const fs::path& experiment) {
    if (experiment.empty())
        hub(runtime, ProjectHubPanel::Focus::none);
    else
        enterWorkspace(runtime, fs::absolute(experiment).lexically_normal());
}

void EditorApp::hub(SandboxRuntime& runtime, ProjectHubPanel::Focus focus) {
    save();
    inWorkspace_ = false;
    runtime.unload();
    project_.reset();
    hub_.enter(manager_, focus);
}

void EditorApp::enterWorkspace(SandboxRuntime& runtime, const fs::path& experiment) {
    workspace_.enter(project_ ? &*project_ : nullptr, manager_.configDir(), experiment);
    inWorkspace_ = true;
    if (runtime.path() != experiment)
        runtime.load(experiment);
}

fs::path EditorApp::capturePath() const {
    auto directory = manager_.configDir() / "captures";
    if (project_) {
        const auto resolved = AssetOps::resolve(project_->root, "captures");
        if (!resolved)
            throw std::runtime_error(resolved.error);
        directory = resolved.path;
    }
    fs::create_directories(directory);
    const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto basename = "capture-" + std::to_string(stamp);
    auto path = directory / (basename + ".png");
    for (std::size_t suffix = 1; fs::exists(path); ++suffix)
        path = directory / (basename + "-" + std::to_string(suffix) + ".png");
    return path;
}

void EditorApp::handle(SandboxRuntime& runtime, const EditorAction& action) {
    switch (action.kind) {
    case EditorActionKind::hub:
        hub(runtime, ProjectHubPanel::Focus::none);
        break;
    case EditorActionKind::newProject:
        hub(runtime, ProjectHubPanel::Focus::create);
        break;
    case EditorActionKind::openProject:
    case EditorActionKind::createProject:
        if (action.path.empty()) {
            hub(runtime, ProjectHubPanel::Focus::open);
        } else {
            auto project = action.kind == EditorActionKind::createProject ?
                ProjectManager::create(action.path, action.name, action.type) : ProjectManager::open(action.path);
            try {
                manager_.remember(project);
            } catch (const std::exception& error) {
                report_.logs.push(LogLevel::warning, std::string("Recent projects: ") + error.what());
            }
            project_ = std::move(project);
            enterWorkspace(runtime, project_->defaultExperiment);
        }
        break;
    case EditorActionKind::standalone:
        save();
        project_.reset();
        enterWorkspace(runtime, action.path);
        break;
    case EditorActionKind::loadExperiment:
        runtime.load(action.path);
        break;
    case EditorActionKind::reload:
        runtime.reload(true);
        break;
    case EditorActionKind::capture:
        if (runtime.active())
            capture_ = capturePath();
        break;
    case EditorActionKind::exit:
        exiting_ = true;
        break;
    }
}

void EditorApp::update(SandboxRuntime& runtime) {
    const auto action = std::exchange(action_, {});
    try {
        if (action)
            handle(runtime, *action);
        if (!inWorkspace_ && runtime.active())
            enterWorkspace(runtime, runtime.path());
        if (inWorkspace_)
            workspace_.syncRoot(project_ ? &*project_ : nullptr, runtime.path());
    } catch (const std::exception& error) {
        report_.logs.push(LogLevel::error, error.what());
        if (!inWorkspace_)
            hub_.showError(error.what());
    }
}

void EditorApp::draw(SandboxRuntime& runtime, const TcpStatus* listener, bool mcp, std::uint64_t texture, float delta) {
    if (inWorkspace_)
        workspace_.draw(project_ ? &*project_ : nullptr, runtime, report_, listener, mcp, texture, delta, action_);
    else {
        viewport().renderedImage = false;
        hub_.draw(window_, manager_, action_);
    }
}

void EditorApp::save() {
    if (inWorkspace_)
        workspace_.save(report_);
}
}
