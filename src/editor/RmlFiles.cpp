#include "editor/RmlEditor.hpp"
#include "editor/EditorServices.hpp"
#include "editor/AssetOps.hpp"
#include "core/PathText.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include <SDL3/SDL_video.h>
namespace vsb {
namespace fs = std::filesystem;
using namespace rml;
void RmlEditor::files(Panels &p) {
    p.unsaved = leave_.pending.has_value();
    p.hub = !runtime_.active();
    p.dirty = runtime_.playback().active() ? editDirty_ : p.scene && scene_.history().dirty_since_save();
    if (!p.hub) {
        operations(p);
        return;
    }
    if (!catalogReady_) {
        catalogReady_ = true;
        catalog_.clear();
        try {
            for (auto &item : manager_.recent())
                catalog_.push_back({pathText(item.root), item.name, "Recent"});
        } catch (const std::exception &ex) {
            log(true, ex.what());
        }
        for (auto &file : experiments())
            catalog_.push_back({pathText(file),
                                pathText(file.parent_path().filename()) + " / " + pathText(file.filename()),
                                "Experiment"});
    }
    p.catalog = catalog_;
}
void RmlEditor::workflow(const Edit &event) {
    if (runtime_.playback().active() || (viewport_.jobBusy && event.id != "file-exit"))
        return;
    auto request = event;
    auto &id = request.id;
    auto *doc = runtime_.scene();
    if (leave_.pending) {
        if (leave_.pending->generation != runtime_.generation()) {
            leave_.pending.reset();
            throw std::runtime_error("Document changed. Retry the operation.");
        }
        auto next = leave_.decide(id, [&] {
            if (doc)
                save_scene(*doc, doc->path);
        });
        if (next)
            replace(*next);
        return;
    }
    if (id != "file-exit" && event.generation != runtime_.generation())
        return;
    notice_.clear();
    if (doc)
        doc->commands.finishPreview(PreviewSource::inspector);
    if (id == "file-save" || id == "file-save-as") {
        if (!doc)
            return;
        auto dest = doc->path;
        if (id == "file-save-as") {
            if (event.argument.empty())
                throw std::runtime_error("Enter a destination.");
            dest = (scene_.assetRoot / pathFromText(event.argument)).lexically_normal();
            if (!fs::is_directory(dest.parent_path()))
                throw std::runtime_error("Destination directory does not exist.");
            if (project_) {
                auto checked = AssetOps::resolve(project_->root, dest.lexically_relative(project_->root));
                if (!checked)
                    throw std::runtime_error(checked.error);
                dest = checked.path;
            }
            if (fs::exists(dest) && dest != doc->path)
                throw std::runtime_error("File already exists. Choose a new name.");
        }
        save_scene(*doc, dest);
        runtime_.refreshSceneWatch();
        path_ = doc->path;
        syncScene();
        index_.request(scene_.assetRoot);
        return;
    }
    if (!id.starts_with("file-") && !id.starts_with("hub-") && id != "asset-open") {
        if (doc)
            operation(event);
        return;
    }
    request.generation = runtime_.generation();
    if (leave_.request(request, protectUnsaved_ && doc && doc->commands.dirty_since_save(),
                       runtime_.playback().active()))
        replace(request);
    else {
        suspendViewport();
        if (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED)
            SDL_RestoreWindow(window_);
    }
}
void RmlEditor::replace(const Edit &event) {
    const auto &id = event.id;
    if (id == "file-exit") {
        exiting_ = true;
        return;
    }
    auto project = project_;
    if (id == "file-hub") {
        runtime_.unload();
        project.reset();
        catalogReady_ = false;
    } else {
        if (event.argument.empty())
            throw std::runtime_error("Enter a path.");
        auto path = pathFromText(event.argument);
        if (id == "asset-open") {
            if (!scene_.assets || event.listing != scene_.assets->generation)
                throw std::runtime_error("Assets changed. Select again.");
            path = checkedAsset(scene_.assetRoot, path);
        } else if (id == "file-new") {
            path = (scene_.assetRoot / path).lexically_normal();
            const auto base = project ? project->root : path.parent_path();
            auto folder = path.parent_path().lexically_relative(base);
            auto result = AssetOps::create_scene(base, folder == "." ? fs::path{} : folder, pathText(path.filename()),
                                                 pathFromText(event.extra));
            if (!result)
                throw std::runtime_error(result.error);
            path = result.path;
        } else if (id == "hub-create") {
            if (!AssetOps::validName(event.extra) || !fs::is_directory(path))
                throw std::runtime_error("Choose an existing parent and a valid name.");
            auto root = fs::absolute(path) / pathFromText(event.extra);
            if (fs::exists(root))
                throw std::runtime_error("Project directory already exists.");
            project = ProjectManager::create(root, event.extra, projectTemplates.at(size_t(event.value[0])).type);
            path = project->defaultExperiment;
        } else {
            path = fs::absolute(scene_.assetRoot / path).lexically_normal();
            if (fs::is_directory(path) || path.filename() == "project.vsb.toml") {
                project = ProjectManager::open(fs::is_directory(path) ? path : path.parent_path());
                path = project->defaultExperiment;
            } else if (project) {
                auto relative = path.lexically_relative(project->root);
                if (relative.empty() || *relative.begin() == "..")
                    project.reset();
                else
                    path = checkedAsset(project->root, relative);
            }
        }
        if (!runtime_.load(path)) {
            runtime_.suspendFailedLoadWatch();
            throw std::runtime_error("Could not open " + pathText(path));
        }
        if (project)
            try {
                manager_.remember(*project);
            } catch (const std::exception &ex) {
                log(true, ex.what());
            }
    }
    project_ = std::move(project);
    scene_.projectRoot = project_ ? project_->root : fs::path{};
    scene_.standalone.reset();
    scene_.assets.reset();
    scene_.assetRoot.clear();
    if (id == "file-hub") {
        index_.request({});
        optionsKey_.reset();
        components_.clear();
        choices_.clear();
    }
    folder_.clear();
    asset_.clear();
    viewport_.target = {};
    candidate_ = {};
    suspendViewport();
    syncScene();
}
} // namespace vsb
