#include "editor/LeaveGuard.hpp"
#include "editor/ProjectManager.hpp"
#include "editor/AssetOps.hpp"
#include "scene/SceneSerializer.hpp"
#include <iostream>
#include <chrono>
using namespace vsb;
namespace fs = std::filesystem;
void check(bool ok) {
    if (!ok)
        throw std::runtime_error("workflow assertion failed");
}
void leave() {
    LeaveGuard guard;
    rml::Edit edit{rml::Op::workflow, "file-hub"};
    check(!guard.request(edit, true, true) && !guard.pending);
    check(guard.request(edit, false, false));
    check(!guard.request(edit, true, false));
    bool saved = false;
    auto save = [&] { saved = true; };
    check(!guard.decide("btn-unsaved-cancel", save) && !saved && !guard.pending);
    guard.request(edit, true, false);
    check(guard.decide("btn-unsaved-discard", save)->id == edit.id && !saved);
    guard.request(edit, true, false);
    try {
        guard.decide("btn-unsaved-save", [] { throw std::runtime_error("disk"); });
    } catch (const std::runtime_error &) {
    }
    check(guard.pending.has_value());
    check(guard.decide("btn-unsaved-save", save)->id == edit.id && saved && !guard.pending);
}
void hierarchy() {
    SceneDocument doc;
    auto &bus = doc.commands;
    auto &scene = doc.scene;
    SceneEntity root;
    root.identity = {"root", "Root"};
    bus.execute(CreateEntity{root});
    bus.markSaved();
    bus.execute(SetLight{"root", LightEdit{}});
    bus.execute(SetMetadata{"root", "Changed"});
    auto duplicate = bus.execute(duplicateSubtree(scene, "root")).front();
    bus.execute(ReparentEntity{duplicate, "root"});
    auto after = scene.entity(duplicate);
    check(after.parent == "root" && after.light.has_value());
    for (auto parent : {duplicate, std::string("root")}) {
        bool rejected = false;
        try {
            bus.execute(ReparentEntity{"root", parent});
        } catch (const std::invalid_argument &) {
            rejected = true;
        }
        check(rejected && bus.undoDepth() == 5);
    }
    bus.execute(SetLight{duplicate, {}});
    check(!scene.entity(duplicate).light);
    for (int i = 0; i < 5; ++i)
        check(bus.undo());
    check(!bus.dirty_since_save() && scene.entity("root") == root && !scene.contains(duplicate));
    for (int i = 0; i < 5; ++i)
        check(bus.redo());
    check(bus.undo() && scene.entity(duplicate) == after);
}
void hub() {
    auto dir = fs::temp_directory_path() /
               ("vsb hub " + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    ProjectManager manager(dir / "test config");
    check(!AssetOps::validName("../bad") && AssetOps::validName("Test Project"));
    auto project = manager.create(dir / "Test Project", "Test Project", ProjectTemplate::ecs_scene);
    manager.remember(project);
    manager.remember(project);
    check(manager.recent().size() == 1);
    auto doc = load_scene(manager.open(project.root).defaultExperiment);
    doc->commands.execute(SetMetadata{"pedestal", "New name"});
    auto file = project.root / "Saved scene.vsb.toml";
    save_scene(*doc, file);
    check(!doc->commands.dirty_since_save() && load_scene(file)->scene.entity("pedestal").identity.name == "New name");
    manager.forget(project.root);
    check(manager.recent().empty());
    fs::remove_all(dir);
}
int main(int argc, char **argv) {
    try {
        check(argc == 2);
        std::string name = argv[1];
        if (name == "leave")
            leave();
        else if (name == "hub")
            hub();
        else
            hierarchy();
    } catch (const std::exception &ex) {
        std::cerr << ex.what();
        return 1;
    }
}
