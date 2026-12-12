#include "scene/PlaySession.hpp"
#include "TestDirectory.hpp"
using namespace vsb;
using test::check;
int main() {
    auto doc = std::make_unique<SceneDocument>();
    auto& bus = doc->commands;
    SceneEntity e;
    e.identity = {"e","Entity"};
    doc->scene.insert(e);
    Sprite2DComponent s;
    s.textureFile = "folder with spaces/test.png";
    s.size = {24,37};
    s.layer = 9;
    s.zOrder = 4;
    s.color.a = .4f;
    bus.execute(BatchCommand{SetMesh{"e",MeshEdit{"cube",glm::vec4(.5f),false}},
        SetLight{"e",LightEdit{LightComponent::Point,glm::vec3(.3f),3.f,7.f}}, SetSprite2D{"e",s}});
    auto saved = doc->scene.entity("e");
    const BatchCommand remove{SetMesh{"e",{}},SetLight{"e",{}},SetSprite2D{"e",{}}};
    bus.execute(remove);
    check(doc->scene.entity("e")==e && bus.undo() && doc->scene.entity("e")==saved,"remove restores exact values");
    check(bus.redo() && bus.undo(),"redo");
    test::TestDirectory tmp("component test");
    doc->name = "Assets";
    doc->pipeline = tmp.path/"pipeline.toml";
    doc->source = tmp.path/"demo.vsb.toml";
    save_scene(*doc,doc->source);
    check(load_scene(doc->source)->scene.entity("e")==saved,"TOML");
    for (bool dirty : {false,true}) {
        if (dirty) bus.execute(SetMetadata{"e","Dirty"});
        auto before = doc->scene.entity("e");
        PlaySession session;
        session.start(doc,PlaySession::copy(doc.get()),{});
        doc->commands.execute(remove);
        doc->commands.execute(SetSprite2D{"e",Sprite2DComponent{}});
        session.stop(doc);
        check(doc->scene.entity("e")==before && bus.dirty_since_save()==dirty,"isolation");
    }
    auto depth = bus.undoDepth();
    for (int i=0;i<4;++i) {
        s.layer = i;
        bus.preview(PreviewSource::inspector,SetSprite2D{"e",s});
    }
    bus.finishPreview(PreviewSource::inspector);
    check(bus.undoDepth()==depth+1 && bus.undo() && doc->scene.entity("e").sprite2D==saved.sprite2D,"gesture");
    s.size.x = -1;
    try { bus.execute(BatchCommand{SetLight{"e",{}},SetSprite2D{"e",s}}); } catch (const std::invalid_argument&) {}
    check(doc->scene.entity("e").light==saved.light,"rollback");
}
