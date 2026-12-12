#include "scene/PlaySession.hpp"
#include "TestDirectory.hpp"

using namespace vsb;
using test::check;

int main() {
    PlaySession session;
    auto doc = std::make_unique<SceneDocument>();
    auto* original = doc.get();
    SceneEntity root;
    root.identity = {"a", "Root"};
    root.sprite2D.emplace();
    auto child = root;
    child.identity = {"b", "Child"};
    child.parent = "a";
    auto& bus = doc->commands;
    bus.execute(BatchCommand{CreateEntity{root}, CreateEntity{child}});
    bus.markSaved();
    bus.execute(SetMetadata{"b","Rename"});
    bus.undo();
    EditSnapshot snapshot;
    snapshot.parameters["pass"] = {{"n", std::int64_t(4)}, {"flag", true}, {"v", std::vector<double>{1,2}}};
    snapshot.camera.position.x = 42;
    snapshot.view.zoom = 3;
    snapshot.selection = "b";
    for (bool dirty : {false, true}) {
        if (dirty)
            bus.redo();
        const auto before = doc->scene.entity("b");
        const auto undo = bus.undoDepth(), redo = bus.redoDepth();
        session.start(doc, PlaySession::copy(doc.get()), snapshot);
        check(doc.get() != original && !doc->commands.can_undo() && doc->scene.entity("b") == before, "copy");
        doc->commands.execute(DeleteEntity{"a"});
        session.transport(Transport::pause);
        check(!session.advance(), "paused");
        session.transport(Transport::step);
        check(session.stepping() && session.advance(), "step");
        session.recorded();
        check(!session.advance() && session.mode() == Playback::paused, "single step");
        session.transport(Transport::resume);
        check(session.advance(), "resume");
        auto saved = session.stop(doc);
        check(saved.parameters == snapshot.parameters && saved.camera == snapshot.camera &&
              saved.view == snapshot.view && saved.selection == "b", "snapshot");
        check(doc.get() == original && doc->scene.entity("b") == before && !session.active(), "restore");
        check(bus.undoDepth() == undo && bus.redoDepth() == redo && bus.dirty_since_save() == dirty, "history");
    }
    check(bus.undo() && !bus.dirty_since_save(), "save point");
    bus.preview(PreviewSource::gizmo, "a", TransformComponent{{1,2,3}});
    bool rejected = false;
    try { PlaySession::copy(doc.get()); } catch (const std::logic_error&) { rejected = true; }
    check(rejected && !session.active(), "preview");
    bus.cancelPreview();
    doc.reset();
    session.start(doc, {}, snapshot);
    check(session.stop(doc).selection.empty() && !doc, "no scene");
}
