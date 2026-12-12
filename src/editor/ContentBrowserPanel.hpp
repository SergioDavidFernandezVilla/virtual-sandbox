#pragma once
#include "editor/AssetIndex.hpp"
#include "editor/AssetOps.hpp"
#include "editor/EditorActions.hpp"
#include <map>
#include "editor/EditorLayout.hpp"
#include <vector>

namespace vsb {
struct SceneEditor;
class Experiment;
class ContentBrowserPanel {
public:
    void setRoot(std::filesystem::path root);
    void poll();
    std::shared_ptr<const AssetListing> listing() const { return snapshot_; }
    const AssetListing& index() const { return *snapshot_; }
    void newScene();
    void draw(bool project, SceneEditor& scene, Experiment* experiment, bool& visible, std::optional<EditorAction>& action);
    const std::filesystem::path& root() const { return root_; }
    const std::filesystem::path& selected() const { return selected_; }
    const std::vector<std::filesystem::path>& experiments() const { return snapshot_->experiments; }

private:
    using Entry = AssetEntry;
    enum class Operation { none, folder, file, scene, rename, remove };
    const std::vector<Entry>& entries(const std::filesystem::path& relative);
    void refresh();
    void navigate(const std::filesystem::path& relative);
    void breadcrumbs(const std::string& rootName);
    void directoryTree(const std::filesystem::path& relative, std::string_view name);
    void list(SceneEditor& scene, std::optional<EditorAction>& action);
    void contextMenu(const std::filesystem::path& target, bool directory);
    void beginOperation(Operation operation, const std::filesystem::path& target, FileTemplate type = FileTemplate::Experiment);
    void modal(std::optional<EditorAction>& action);

    std::filesystem::path root_, folder_, selected_, target_;
    AssetIndex index_;
    AssetView view_;
    std::filesystem::path scope_, cachedFolder_;
    std::weak_ptr<const AssetListing> cached_;
    std::string cachedFilter_;
    std::vector<Entry> rows_;
    std::shared_ptr<const AssetListing> snapshot_ = std::make_shared<AssetListing>();
    std::array<char, 256> filter_{}, name_{};
    std::array<char, 4096> pipeline_{};
    std::string error_;
    Operation operation_ = Operation::none;
    FileTemplate fileType_ = FileTemplate::Experiment;
    bool openModal_ = false;
};
}
