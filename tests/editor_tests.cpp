#include "editor/AssetOps.hpp"
#include "editor/ProjectManager.hpp"
#include "TestDirectory.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
using namespace vsb;
constexpr auto skillPath = ".agents/skills/project-architecture/SKILL.md";

void check(bool value, std::string_view description) {
    if (!value)
        throw std::runtime_error(std::string(description));
}

std::string readSkill(const fs::path& root) {
    std::ifstream input(root / skillPath, std::ios::binary);
    check(bool(input), "Missing project architecture skill");
    return {std::istreambuf_iterator<char>(input), {}};
}

void testProjects(const fs::path& path) {
    const auto configDir = path / "custom-config";
    const ProjectManager manager(configDir);
    for (const auto& type : projectTemplates) {
        const auto root = path / type.id;
        const auto project = ProjectManager::create(root, "Demo Project", type.type);
        check(project.root == fs::canonical(root), "Project root must be canonical");
        check(fs::is_regular_file(root / "project.vsb.toml"), "Missing project manifest");
        check(fs::is_regular_file(project.defaultExperiment), "Missing default experiment");
        for (const auto* required : {".vsb", "experiments/main", "assets/textures", "assets/meshes",
                                     "assets/models", "captures"})
            check(fs::is_directory(root / required), required);
        const auto skill = readSkill(root);
        for (const auto* required : {"name: project-architecture", "experiments/", "assets/", "captures/", "main/"})
            check(skill.find(required) != std::string::npos, required);
        check(skill.find(".vsb/") == std::string::npos, "Exclude editor state from architecture skill");
        check(ProjectManager::open(root).name == "Demo Project", "Round-trip project name");
        manager.remember(project);
    }
    const auto recent = ProjectManager(configDir).recent();
    check(recent.size() == projectTemplates.size() && recent.front().root.filename() == "ecs_scene",
        "Recents must persist in newest order");
    check(ProjectManager::open(recent.front().root).defaultExperiment.filename() == "scene.vsb.toml",
        "ECS projects must open the scene as the default experiment");
    check(recent.front().available && recent.front().lastOpened > 0, "Recent metadata was lost");
    manager.remember(ProjectManager::open(recent.back().root));
    auto updated = manager.recent();
    check(updated.size() == projectTemplates.size() && updated.front().root == recent.back().root, "Recents must deduplicate");
    manager.forget(recent.front().root);
    check(manager.recent().size() == projectTemplates.size() - 1, "Remove recent entry");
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
    const auto nested = path / "new parent" / "nested project";
    const auto nestedProject = ProjectManager::create(nested, "Nested Project", ProjectTemplate::blank_compute);
    check(nestedProject.root == fs::canonical(nested), "Create project under a new parent with spaces");
}

void testAssets(const fs::path& path) {
    const auto root = path / "assets-project";
    fs::create_directories(root / ".git/hooks");
    check(bool(AssetOps::create_folder(root, {}, "materials")), "Create folder");
    check(bool(AssetOps::resolve(root, "materials/missing asset.comp")), "Resolve a new asset without opening it");
    const auto initialSkill = readSkill(root);
    check(initialSkill.find("materials/") != std::string::npos, "Add folder to architecture skill");
    check(initialSkill.find(".git/") == std::string::npos, "Exclude .git from architecture skill");
    std::ofstream(root / skillPath, std::ios::binary | std::ios::app) << "\nManual note.\n";
    check(!AssetOps::create_folder(root, {}, "materials"), "Reject existing folder");
    const auto shader = AssetOps::create_file_from_template(root, "materials", "example", FileTemplate::ComputeShader);
    check(shader && shader.path.extension() == ".comp" && fs::file_size(shader.path) > 0, "Create shader");
    check(!AssetOps::create_file_from_template(root, "materials", "example", FileTemplate::ComputeShader),
        "Reject duplicate file creation");
    const auto skill = root / skillPath;
    fs::last_write_time(skill, fs::file_time_type::clock::now() - std::chrono::hours(24));
    const auto timestamp = fs::last_write_time(skill);
    check(bool(AssetOps::rename_entry(root, "materials/example.comp", "moved.comp")), "Rename file");
    check(!fs::exists(shader.path) && fs::exists(root / "materials/moved.comp"), "Verify rename");
    check(fs::last_write_time(skill) == timestamp, "Keep skill timestamp when the tree has not changed");
    const auto experiment = AssetOps::create_file_from_template(root, "materials", "test", FileTemplate::Experiment);
    check(experiment && fs::is_regular_file(experiment.path.parent_path() / "main.comp"), "Scaffold experiment");
    check(readSkill(root).find("test/") != std::string::npos, "Add scaffolded experiment to architecture skill");
    const auto renamed = AssetOps::rename_entry(root, "materials", "surfaces");
    check(bool(renamed), "Rename folder: " + renamed.error);
    const auto renamedSkill = readSkill(root);
    check(renamedSkill.find("materials/") == std::string::npos && renamedSkill.find("surfaces/") != std::string::npos,
        "Rename folder in architecture skill");
    check(bool(AssetOps::delete_entry(root, "surfaces")), "Delete files and folder");
    check(!fs::exists(root / "surfaces"), "Verify deletion");
    const auto finalSkill = readSkill(root);
    check(finalSkill.find("surfaces/") == std::string::npos && finalSkill.find("test/") == std::string::npos,
        "Delete folder and descendants from architecture skill");
    check(finalSkill.ends_with("<!-- AUTO-ARCH:END -->\n\nManual note.\n"), "Preserve manual notes");

    for (const auto* name : {"", ".", "..", "bad:name", "a/b", "a\\b", "aux.txt", "bad."})
        check(!AssetOps::create_folder(root, {}, name), "Reject invalid Windows name");
    check(!AssetOps::create_folder(root, "../escape", "foo"), "Reject traversal during creation");
    check(!AssetOps::create_file_from_template(root, "..", "outside", FileTemplate::FragmentShader),
        "Reject traversal during file creation");
    check(!AssetOps::rename_entry(root, "../escape", "foo"), "Reject traversal during rename");
    check(!AssetOps::delete_entry(root, "../escape"), "Reject traversal during delete");
    check(!AssetOps::delete_entry(root, {}), "Reject root deletion");
    check(!AssetOps::resolve(root, fs::absolute(path)), "Reject absolute paths");

    const auto scene = AssetOps::create_scene(root, {}, "Stage");
    check(scene && scene.path.filename() == "Stage.vsb.toml" &&
        fs::is_regular_file(root / "Stage.assets/pipeline.toml"), "Scaffold an empty ECS scene and its pipeline");
    check(bool(AssetOps::create_scene(root, {}, "Shot.vsb.toml", "Stage.assets/pipeline.toml")),
        "Reuse an existing pipeline for a second scene");
    check(!AssetOps::create_scene(root, {}, "Stage.vsb.toml"), "Never overwrite a scene");
    check(!AssetOps::create_scene(root, {}, "PROJECT.vsb.toml"), "Protect the project manifest");
    check(!AssetOps::create_scene(root, {}, "bad.toml"), "Reject an invalid scene filename");
    check(!AssetOps::create_scene(root, {}, "Broken", "../outside.toml"), "Reject an external pipeline");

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
        test::TestDirectory temporary("vsb editor");
        testProjects(temporary.path);
        testAssets(temporary.path);
        temporary.cleanup();
        std::cout << "ProjectManager and AssetOps checks passed\n";
    } catch (const fs::filesystem_error& error) {
        std::cerr << error.what() << " [" << error.code().category().name() << ':' << error.code().value()
                  << "] path=" << error.path1() << '\n';
        return 1;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
