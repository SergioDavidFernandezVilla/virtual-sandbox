#include "editor/RmlEditor.hpp"
#include "core/PathText.hpp"
#include "core/Report.hpp"
#include "control/TcpBridge.hpp"
#include "sandbox/SandboxRuntime.hpp"
namespace vsb {
using namespace rml;
namespace {
std::string diagnosticText(const ShaderError& error) {
    auto text = error.file;
    if (error.line)
        text += ':' + std::to_string(error.line);
    if (!text.empty())
        text += '\n';
    return text + error.message;
}
}
void RmlEditor::syncScene() {
    scene_.runtime = &runtime_;
    scene_.document = runtime_.scene();
    if (!scene_.standalone || path_ != runtime_.path()) {
        scene_.standalone = std::make_shared<SceneDocument>();
        scene_.selected.clear();
        path_ = runtime_.path();
    }
    if (scene_.document && !scene_.document->scene.contains(scene_.selected))
        scene_.selected.clear();
    if (scene_.generation != runtime_.generation()) {
        scene_.generation = runtime_.generation();
        scene_.history().cancelPreview(PreviewSource::inspector);
    }
    auto root = scene_.projectRoot.empty() ? path_.parent_path() : scene_.projectRoot;
    if (root != scene_.assetRoot) {
        scene_.assetRoot = root;
        folder_.clear();
        asset_.clear();
        scene_.assets.reset();
        if (!root.empty())
            index_.request(root);
    }
    if (auto list = index_.take(); list && !root.empty()) {
        scene_.assets = list;
        if (!list->folders.contains(folder_))
            folder_.clear();
    }
}

void RmlEditor::apply(const Edit& e) {
    if (e.generation != runtime_.generation() || runtime_.playback().active())
        return;
    auto& bus = scene_.history();
    auto* doc = scene_.document;
    if (e.op == Op::asset || e.op == Op::open) {
        if (!scene_.assets || e.listing != scene_.assets->generation)
            return;
        auto file = pathFromText(e.id);
        if (scene_.assets->folders.contains(file)) {
            folder_ = file;
            asset_.clear();
            return;
        }
        asset_ = file;
        if (e.op == Op::open && (assetKind(file) == AssetKind::scene || file.filename() == "experiment.toml")) {
            workflow({Op::workflow, "asset-open", {}, e.generation, e.listing, e.id});
        }
        return;
    }
    switch (e.op) {
    case Op::undo:
        bus.undo();
        break;
    case Op::redo:
        bus.redo();
        break;
    case Op::cancel:
        bus.cancelPreview(PreviewSource::inspector);
        break;
    case Op::preview:
        bindings(&e);
        break;
    case Op::reset:
        bindings(&e);
        [[fallthrough]];
    case Op::finish:
        bus.finishPreview(PreviewSource::inspector);
        break;
    case Op::create:
        if (doc) {
            SceneEntity entity{};
            entity.identity = {doc->scene.availableId(), "New entity"};
            bus.execute(CreateEntity{entity});
            scene_.select(entity.identity.id);
        }
        break;
    case Op::select:
        if (doc && doc->scene.contains(e.id))
            scene_.select(e.id);
        break;
    case Op::remove:
        if (doc && doc->scene.contains(e.id)) {
            bus.execute(DeleteEntity{e.id});
            scene_.select({});
        }
        break;
    case Op::visible:
        if (doc && doc->scene.contains(e.id)) {
            auto entity = doc->scene.entity(e.id);
            BatchCommand batch;
            bool shown = (entity.mesh && entity.mesh->visible) || (entity.sprite2D && entity.sprite2D->visible);
            if (auto n = entity.neural) {
                n->visible = !n->visible;
                batch.push_back(SetNeural{e.id, n});
            }
            if (entity.mesh)
                batch.push_back(SetMesh{e.id, MeshEdit{{}, {}, !shown}});
            if (auto sprite = entity.sprite2D) {
                sprite->visible = !shown;
                batch.push_back(SetSprite2D{e.id, *sprite});
            }
            if (!batch.empty())
                bus.execute(batch);
        }
        break;
    default:
        break;
    }
    syncScene();
}

Handle RmlEditor::thumbnail(std::string_view id, float& aspect) {
    if (!scene_.assets)
        return 0;
    auto result = render_.thumbnails().request(scene_.assetRoot, pathFromText(id), scene_.assets);
    aspect = result.aspect;
    return result.texture;
}

Panels RmlEditor::panels(const TcpStatus* listener, bool mcp) {
    syncScene();
    Panels p;
    p.generation = runtime_.generation();
    p.locked = runtime_.playback().active() || viewport_.jobBusy;
    p.mcp =
        listener
            ? std::format("TCP    {}    /    {} clients    /    {}    {}", listener->endpoint, listener->clients,
                          listener->error.empty() ? (listener->clients ? "Connected" : "Listening") : listener->error,
                          listener->lastTool)
        : mcp ? "stdio"
              : "Server offline";
    if (runtime_.playback().active())
        p.mcp += "    /    Read only during Play";
    if (auto& issue = runtime_.issue())
        p.diagnostics = diagnosticText(issue->diagnostic);
    for (auto& error : report_.shaderErrors) {
        auto line = diagnosticText(error);
        if (p.diagnostics.find(line) == std::string::npos)
            p.diagnostics += "\n" + line;
    }
    for (auto& [key, binary] : runtime_.compiledShaders().binaries)
        if (!binary->warnings.empty() && p.diagnostics.find(binary->warnings) == std::string::npos)
            p.diagnostics += "\n" + binary->warnings;
    if (p.diagnostics.empty())
        p.diagnostics = "Compilation clean";
    for (auto& item : report_.logs.snapshot(logCursor_)) {
        logCursor_ = item.serial;
        p.logs.push_back({item.serial, int(item.level), std::move(item.text)});
    }
    if (auto list = scene_.assets) {
        p.listing = list->generation;
        p.asset = pathText(asset_);
        p.crumbs.push_back({"", pathText(scene_.assetRoot.filename()), ""});
        std::filesystem::path current;
        for (auto& part : folder_) {
            current /= part;
            p.crumbs.push_back({pathText(current), pathText(part), ""});
        }
        if (auto it = list->folders.find(folder_); it != list->folders.end())
            for (auto& entry : it->second) {
                auto& file = entry.relative;
                auto kind = assetKind(file);
                auto badge = entry.directory             ? "DIR"
                             : kind == AssetKind::neural ? neuralBadge
                                                         : pathText(file.extension());
                p.files.push_back({pathText(file), pathText(file.filename()), badge,
                                   !entry.directory && (kind == AssetKind::neural || kind == AssetKind::texture)});
            }
        std::stable_partition(p.files.begin(), p.files.end(), [](auto& a) { return a.preview; });
    }
    if (!runtime_.active())
        return p;
    auto& exp = runtime_.experiment();
    if (auto* doc = scene_.document) {
        p.scene = true;
        p.selection = scene_.selected;
        for (auto& id : doc->scene.orderedIds()) {
            auto e = doc->scene.entity(id);
            p.tree.push_back({id, e.identity.name, e.parent,
                              e.mesh || e.sprite2D || e.neural
                                  ? int((e.neural && e.neural->visible) || (e.mesh && e.mesh->visible) || (e.sprite2D && e.sprite2D->visible))
                                  : -1});
        }
    } else {
        for (auto i : exp.graph().order) {
            auto name = exp.graph().passes[i].name;
            p.tree.push_back({"pass-" + name, name, {}});
        }
        for (auto& [key, resource] : exp.graph().resources)
            p.tree.push_back({"resource-" + key, "/ " + key, {}});
    }
    p.fields = bindings();
    if (exp.profiler.timestampsAvailable()) {
        const auto frame = exp.profiler.last();
        p.total = frame.total;
        for (auto& pass : frame.passes)
            if (pass.executed)
                p.passes.emplace_back(pass.name, pass.ms);
        if (exp.sceneGpu() && !exp.sceneGpu()->surfaces.empty())
            std::stable_partition(p.passes.begin(), p.passes.end(), [](const auto& item) {
                return item.first == "neural_shadow" || item.first == "neural_forward";
            });
    }
    if (auto m = exp.metrics) {
        p.neural = true;
        p.loss = m->loss;
        p.step = m->step;
        p.metrics = std::format("Step {}   Total {:.4g}   Data MSE {:.4g}   Eikonal {:.4g}   Mean |grad| {:.4f}   Error {:.4f}   NaN/Inf {}",
                                m->step, m->loss, m->dataLoss, m->eikonalLoss, m->meanGradNorm,
                                m->meanEikonalErr, m->nanCount + m->infCount);
    }
    return p;
}
} // namespace vsb
