#pragma once
#include "control/LocalSocket.hpp"
#include "editor/ProjectTemplates.hpp"
#include <cstdint>
#include <filesystem>
#include <array>
#include <optional>

namespace vsb {
enum class UiBackend { imgui, rmlui };

struct CliOptions {
    UiBackend ui = UiBackend::imgui;
    bool headless = false;
    bool mcp = false;
    bool fallbackHeadless = false;
    std::optional<LocalEndpoint> listen;
    std::optional<LocalEndpoint> attach;
    bool quiet = false;
    bool hotReload = true;
    bool widthSpecified = false;
    bool heightSpecified = false;
    std::uint32_t width = 1280;
    std::uint32_t height = 720;
    std::uint32_t frames = 0;
    std::filesystem::path output;
    std::filesystem::path report;
    std::filesystem::path experiment;
    std::filesystem::path project;
    std::filesystem::path createProject;
    std::filesystem::path configDir;
    std::filesystem::path telemetryDir;
    std::string projectName;
    std::optional<ProjectTemplate> projectTemplate;
    std::optional<std::array<float, 6>> camera;
};

void parseCli(int argc, char** argv, CliOptions& options);
}
