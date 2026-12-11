#pragma once
#include "editor/ProjectTemplates.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace vsb {
enum class EditorActionKind {
    hub, newProject, openProject, createProject, standalone, loadExperiment, reload, capture, exit
};

struct EditorAction {
    EditorActionKind kind;
    std::filesystem::path path{};
    std::string name{};
    ProjectTemplate type = ProjectTemplate::blank_compute;
};

struct ViewportState {
    bool playing = true;
    bool step = false;
    bool renderedImage = false;
    bool resizeFailed = false;
    std::optional<std::array<std::uint32_t, 2>> resize;
};
}
