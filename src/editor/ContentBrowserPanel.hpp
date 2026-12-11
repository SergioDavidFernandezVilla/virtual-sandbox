#pragma once
#include "editor/AssetOps.hpp"
#include "editor/EditorActions.hpp"
#include <map>
#include <vector>

namespace vsb {
class ContentBrowserPanel {
public:
    void setRoot(std::filesystem::path root);
    void newScene();
    void draw(const std::string& rootName, bool& visible, std::optional<EditorAction>& action);
    const std::filesystem::path& root() const { return root_; }
    const std::filesystem::path& selected() const { return selected_; }
    const std::vector<std::filesystem::path>& experiments() const { return experiments_; }

private:
    struct Entry { std::filesystem::path relative; bool directory; };
    enum class Operation { none, folder, file, scene, rename, remove };
    const std::vector<Entry>& entries(const std::filesystem::path& relative);
    void refresh();
    void navigate(const std::filesystem::path& relative);
    void breadcrumbs(const std::string& rootName);
    void directoryTree(const std::filesystem::path& relative, std::string_view name);
    void list(std::optional<EditorAction>& action);
    void contextMenu(const std::filesystem::path& target, bool directory);
    void beginOperation(Operation operation, const std::filesystem::path& target, FileTemplate type = FileTemplate::Experiment);
    void modal(std::optional<EditorAction>& action);

    std::filesystem::path root_, folder_, selected_, target_;
    std::map<std::filesystem::path, std::vector<Entry>> directories_;
    std::vector<std::filesystem::path> experiments_;
    std::array<char, 256> filter_{}, name_{};
    std::array<char, 4096> pipeline_{};
    std::string error_;
    Operation operation_ = Operation::none;
    FileTemplate fileType_ = FileTemplate::Experiment;
    bool openModal_ = false;
};
}
