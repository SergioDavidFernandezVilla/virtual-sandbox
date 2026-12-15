#include "editor/EditorServices.hpp"
#include "core/PathText.hpp"
#include "sandbox/Experiment.hpp"
namespace vsb {
namespace fs = std::filesystem;
std::vector<fs::path> experiments() {
    std::vector<fs::path> standalone_;
    std::error_code error;
    auto root = pathFromText(VSB_EXPERIMENTS_DIR);
    if (!fs::is_directory(root, error))
        root = fs::current_path() / "experiments";
    fs::directory_iterator it(root, error), end;
    for (; it != end && !error; it.increment(error)) {
        std::error_code typeError;
        if (!it->is_directory(typeError))
            continue;
        fs::directory_iterator candidate(it->path(), typeError);
        for (; candidate != end && !typeError; candidate.increment(typeError)) {
            const auto &path = candidate->path();
            if ((path.filename() == "experiment.toml" ||
                 (path.filename() != "project.vsb.toml" && isScenePath(path))) &&
                candidate->is_regular_file(typeError))
                standalone_.push_back(path);
        }
    }
    std::ranges::sort(standalone_);
    return standalone_;
}
void assign(SceneEditor &editor, const fs::path &path, bool create) {
    auto &doc = *editor.document;
    // Normalize both existing bases, including Windows short names and drive casing.
    const auto base = fs::canonical(doc.source.parent_path());
    const auto relative = pathText(path.lexically_relative(base));
    if (relative.empty())
        throw std::invalid_argument("Cannot make a scene-relative reference");
    const auto model = assetKind(path) == AssetKind::model;
    auto item = create ? SceneEntity{} : doc.scene.entity(editor.selected);
    const bool neural = assetKind(path) == AssetKind::neural;
    if (neural) {
        if (!item.neural) item.neural.emplace();
        item.neural->model = relative;
    } else if (model) {
        if (!item.mesh)
            item.mesh.emplace();
        item.mesh->mesh = relative;
    } else {
        if (!item.sprite2D)
            item.sprite2D.emplace().size = {64, 64};
        auto &sprite = *item.sprite2D;
        sprite.kind = Shape2D::quad;
        sprite.texture.clear();
        sprite.textureFile = relative;
    }
    if (create) {
        item.identity.name = pathText(path.stem());
        editor.select(doc.commands.execute(CreateEntity{item}).front());
    } else if (neural) {
        doc.commands.execute(SetNeural{editor.selected, item.neural});
    } else if (model) {
        doc.commands.execute(SetMesh{editor.selected, MeshEdit{relative, {}, {}}});
    } else {
        doc.commands.execute(SetSprite2D{editor.selected, item.sprite2D});
    }
}
bool compatible(const Experiment &experiment, AssetKind kind) {
    return kind == AssetKind::model || kind == AssetKind::neural ||
           (kind == AssetKind::texture &&
            std::ranges::any_of(experiment.graph().passes, [](const auto &p) { return p.type == "render_2d"; }));
}

} // namespace vsb
