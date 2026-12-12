#pragma once
#include "core/Camera.hpp"
#include "scene/CommandBus.hpp"
#include <array>
#include <filesystem>
#include <stdexcept>

namespace vsb {
struct SceneDocument {
    SceneDocument() { commands.bindRenderSettings(renderSettings); }
    SceneDocument(const SceneDocument&) = delete;
    SceneDocument& operator=(const SceneDocument&) = delete;

    std::filesystem::path path;
    std::filesystem::path source;
    std::filesystem::path pipeline;
    std::string inlinePipeline;
    std::string name;
    std::array<unsigned, 2> resolution{1280, 720};
    CameraConfig camera;
    Camera2D camera2D;
    Scene scene;
    RenderSettings renderSettings;
    CommandBus commands{scene};
};

struct SceneFileError : std::runtime_error {
    SceneFileError(unsigned line, const std::string& message) : std::runtime_error(message), line(line) {}
    unsigned line;
};

bool isScenePath(const std::filesystem::path& path);
bool isMeshPath(std::string_view mesh);
std::unique_ptr<SceneDocument> load_scene(const std::filesystem::path& path);
void save_scene(SceneDocument& document, const std::filesystem::path& path);
}
