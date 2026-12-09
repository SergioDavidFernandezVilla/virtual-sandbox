#include "editor/AssetOps.hpp"
#include "editor/ProjectManager.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
using namespace vsb;

void check(bool value, std::string_view description) {
    if (!value)
        throw std::runtime_error(std::string(description));
}

struct TestDirectory {
    const fs::path path = fs::current_path() / ("vsb_editor_" + std::to_string(
        std::chrono::high_resolution_clock::now().time_since_epoch().count()));
    TestDirectory() { check(fs::create_directory(path), "Create temporary test directory"); }
    ~TestDirectory() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

void testProjects(const fs::path& path) {
    const auto configDir = path / "custom-config";
    const ProjectManager manager(configDir);
    for (const auto& type : projectTemplates) {
        const auto root = path / type.id;
        const auto project = ProjectManager::create(root, "Demo Project", type.type);
        check(project.root == fs::weakly_canonical(root), "Project root must be canonical");
        check(fs::is_regular_file(root / "project.vsb.toml"), "Missing project manifest");
        check(fs::is_regular_file(project.defaultExperiment), "Missing default experiment");
        for (const auto* required : {".vsb", "experiments/main", "assets/textures", "assets/meshes",
                                     "assets/models", "captures"})
            check(fs::is_directory(root / required), required);
        check(ProjectManager::open(root).name == "Demo Project", "Round-trip project name");
        manager.remember(project);
    }
    const auto recent = ProjectManager(configDir).recent();
    check(recent.size() == 4 && recent.front().root.filename() == "scene_3d", "Recents must persist in newest order");
    check(recent.front().available && recent.front().lastOpened > 0, "Recent metadata was lost");
    manager.remember(ProjectManager::open(recent.back().root));
    auto updated = manager.recent();
    check(updated.size() == 4 && updated.front().root == recent.back().root, "Recents must deduplicate");
    manager.forget(recent.front().root);
    check(manager.recent().size() == 3, "Remove recent entry");
    fs::remove(recent.back().root / "project.vsb.toml");
    updated = manager.recent();
    check(!updated.front().available, "Missing projects must be marked unavailable");

    const auto invalid = path / "invalid";
    fs::create_directory(invalid);
    std::ofstream(invalid / "project.vsb.toml") << R"([project]
name = "Invalid"
engine_version = "0.6.0"
default_experiment = "../gpu_sim/experiments/main/experiment.toml"
)";
    bool rejected = false;
    try {
        ProjectManager::open(invalid);
    } catch (const std::exception&) {
        rejected = true;
    }
    check(rejected, "Project manifest traversal must be rejected");
    for (int i = 0; i < 14; ++i) {
        const auto root = path / ("recent-" + std::to_string(i));
        manager.remember({root.filename().string(), root, {}});
    }
    updated = manager.recent();
    check(updated.size() == 12 && updated.front().root.filename() == "recent-13", "Limit recents to twelve");
}

void testAssets(const fs::path& path) {
    const auto root = path / "assets-project";
    fs::create_directory(root);
    check(bool(AssetOps::create_folder(root, {}, "materials")), "Create folder");
    check(!AssetOps::create_folder(root, {}, "materials"), "Reject existing folder");
    const auto shader = AssetOps::create_file_from_template(root, "materials", "example", FileTemplate::ComputeShader);
    check(shader && shader.path.extension() == ".comp" && fs::file_size(shader.path) > 0, "Create shader");
    check(!AssetOps::create_file_from_template(root, "materials", "example", FileTemplate::ComputeShader),
        "Reject duplicate file creation");
    check(bool(AssetOps::rename_entry(root, "materials/example.comp", "moved.comp")), "Rename file");
    check(!fs::exists(shader.path) && fs::exists(root / "materials/moved.comp"), "Verify rename");
    const auto experiment = AssetOps::create_file_from_template(root, "materials", "test", FileTemplate::Experiment);
    check(experiment && fs::is_regular_file(experiment.path.parent_path() / "main.comp"), "Scaffold experiment");
    check(bool(AssetOps::delete_entry(root, "materials")), "Delete files and folder");
    check(!fs::exists(root / "materials"), "Verify deletion");

    for (const auto* name : {"", ".", "..", "bad:name", "a/b", "a\\b", "aux.txt", "bad."})
        check(!AssetOps::create_folder(root, {}, name), "Reject invalid Windows name");
    check(!AssetOps::create_folder(root, "../escape", "foo"), "Reject traversal during creation");
    check(!AssetOps::create_file_from_template(root, "..", "outside", FileTemplate::FragmentShader),
        "Reject traversal during file creation");
    check(!AssetOps::rename_entry(root, "../escape", "foo"), "Reject traversal during rename");
    check(!AssetOps::delete_entry(root, "../escape"), "Reject traversal during delete");
    check(!AssetOps::delete_entry(root, {}), "Reject root deletion");
    check(!AssetOps::resolve(root, fs::absolute(path)), "Reject absolute paths");

    fs::create_directory(path / "outside");
    std::ofstream(path / "outside/untouched.txt") << "outside";
    std::error_code error;
    fs::create_directory_symlink(path / "outside", root / "linked", error);
    if (!error) {
        check(!AssetOps::delete_entry(root, "linked/untouched.txt"), "Reject symlink escape");
        check(fs::exists(path / "outside/untouched.txt"), "Outside file was changed");
    }
}
}

int main() {
    try {
        const TestDirectory temporary;
        testProjects(temporary.path);
        testAssets(temporary.path);
        std::cout << "ProjectManager and AssetOps checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
