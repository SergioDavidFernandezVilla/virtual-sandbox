#include "editor/EditorApp.hpp"
#include "core/PathText.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include <SDL3/SDL_video.h>
#include <imgui.h>
#include <chrono>
#include <utility>

namespace vsb {
namespace fs = std::filesystem;
namespace {
bool replacesDocument(EditorActionKind kind) {
    return kind != EditorActionKind::reload && kind != EditorActionKind::capture;
}
}

EditorApp::EditorApp(SDL_Window* window, const fs::path& config, std::optional<Project>& project,
                     Report& report, bool protectUnsaved)
    : window_(window), manager_(config), project_(project), report_(report), protectUnsaved_(protectUnsaved) {}

void EditorApp::start(SandboxRuntime& runtime, const fs::path& experiment, const fs::path& project) {
    hub_.enter(manager_, ProjectHubPanel::Focus::none);
    if (!project.empty())
        action_ = EditorAction{EditorActionKind::openProject, project};
    else if (!experiment.empty())
        action_ = EditorAction{EditorActionKind::standalone, experiment};
    update(runtime);
}

void EditorApp::hub(SandboxRuntime& runtime, ProjectHubPanel::Focus focus) {
    save();
    inWorkspace_ = false;
    runtime.unload();
    project_.reset();
    hub_.enter(manager_, focus);
}

void EditorApp::enterWorkspace(const fs::path& experiment) {
    workspace_.enter(project_ ? &*project_ : nullptr, manager_.configDir(), experiment);
    inWorkspace_ = true;
}

void EditorApp::showLoadFailure(SandboxRuntime& runtime, EditorAction retry, std::string message) {
    if (runtime.issue())
        message += '\n' + diagnosticText(runtime.issue()->diagnostic);
    hub_.showError(std::move(message), std::move(retry));
    runtime.suspendFailedLoadWatch();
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
            if (!runtime.load(project.defaultExperiment)) {
                const auto message = action.kind == EditorActionKind::createProject ?
                    "Project created, but its scene could not be loaded." : "Could not open the project's default scene.";
                showLoadFailure(runtime, EditorAction{EditorActionKind::openProject, project.root}, message);
                break;
            }
            try {
                manager_.remember(project);
            } catch (const std::exception& error) {
                report_.logs.push(LogLevel::warning, std::string("Recent projects: ") + error.what());
            }
            project_ = std::move(project);
            enterWorkspace(runtime.path());
        }
        break;
    case EditorActionKind::standalone: {
        const auto path = fs::absolute(action.path).lexically_normal();
        if (!runtime.load(path)) {
            showLoadFailure(runtime, action, "Could not open " + pathText(path));
            break;
        }
        save();
        project_.reset();
        enterWorkspace(runtime.path());
        break;
    }
    case EditorActionKind::loadExperiment:
        // Resolve again after any unsaved-changes decision. The entry may have been replaced.
        if (!action.assetRoot.empty())
            runtime.load(checkedAsset(action.assetRoot, action.path));
        else if (project_)
            runtime.load(checkedAsset(project_->root, action.path.lexically_relative(project_->root)));
        else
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

void EditorApp::requestClose() {
    if (!pendingLeave_)
        action_ = EditorAction{EditorActionKind::exit};
}

void EditorApp::suspendViewport(SandboxRuntime& runtime) {
    workspace_.suspendViewport(runtime.scene());
}

void EditorApp::update(SandboxRuntime& runtime) {
    auto action = std::exchange(action_, {});
    const auto command = std::exchange(viewport().request, Transport::none);
    try {
        if (runtime.playback().active() && action && action->kind == EditorActionKind::exit)
            workspace_.transport(runtime, Transport::stop);
        else if (!pendingLeave_ && !action && command != Transport::none)
            workspace_.transport(runtime, command);
        if (runtime.playback().active() && action && action->kind != EditorActionKind::capture)
            throw std::logic_error("Stop Play before replacing or reloading the experiment");
        if (pendingLeave_) {
            const auto decision = std::exchange(leaveDecision_, {});
            if (!decision)
                return;
            if (*decision == LeaveDecision::save) {
                try {
                    if (auto* doc = runtime.scene())
                        save_scene(*doc, doc->path);
                } catch (const std::exception& error) {
                    saveError_ = error.what();
                    report_.logs.push(LogLevel::error, saveError_);
                    return;
                }
            }
            action = std::exchange(pendingLeave_, {});
            saveError_.clear();
            if (*decision == LeaveDecision::cancel)
                return;
        } else if (action && protectUnsaved_ && replacesDocument(action->kind)) {
            if (auto* doc = runtime.scene()) {
                doc->commands.finishPreview(PreviewSource::inspector);
                doc->commands.finishPreview(PreviewSource::gizmo);
                suspendViewport(runtime);
                if (doc->commands.dirty_since_save()) {
                    pendingLeave_ = std::move(action);
                    if (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED)
                        SDL_RestoreWindow(window_);
                    return;
                }
            }
        }
        if (action)
            handle(runtime, *action);
        if (!inWorkspace_ && runtime.active())
            enterWorkspace(runtime.path());
        if (inWorkspace_)
            workspace_.syncRoot(project_ ? &*project_ : nullptr, runtime.path());
    } catch (const std::exception& error) {
        report_.logs.push(LogLevel::error, error.what());
        if (!inWorkspace_)
            hub_.showError(error.what(), action);
    }
}

void EditorApp::drawUnsaved(SandboxRuntime& runtime) {
    constexpr auto title = "Unsaved scene";
    if (!ImGui::IsPopupOpen(title))
        ImGui::OpenPopup(title);
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetFontSize() * 28);
    const auto* doc = runtime.scene();
    ImGui::TextWrapped("Save changes to %s before leaving?", doc ? doc->name.c_str() : "the scene");
    if (!saveError_.empty())
        ImGui::TextWrapped("Could not save: %s", saveError_.c_str());
    ImGui::PopTextWrapPos();
    if (ImGui::Button("Save"))
        leaveDecision_ = LeaveDecision::save;
    ImGui::SameLine();
    if (ImGui::Button("Discard"))
        leaveDecision_ = LeaveDecision::discard;
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        leaveDecision_ = LeaveDecision::cancel;
    if (ImGui::IsWindowAppearing())
        ImGui::SetItemDefaultFocus();
    if (leaveDecision_)
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void EditorApp::draw(SandboxRuntime& runtime, const TcpStatus* listener, bool mcp, std::uint64_t texture, ThumbnailSource& previews, float delta) {
    if (pendingLeave_)
        drawUnsaved(runtime);
    if (inWorkspace_)
        workspace_.draw(project_ ? &*project_ : nullptr, runtime, report_, listener, mcp, texture, previews, delta, action_);
    else {
        viewport().renderedImage = false;
        hub_.draw(window_, manager_, listener, mcp, action_);
    }
    if (pendingLeave_)
        action_.reset();
}

void EditorApp::save() {
    if (inWorkspace_)
        workspace_.save(report_);
}
}
