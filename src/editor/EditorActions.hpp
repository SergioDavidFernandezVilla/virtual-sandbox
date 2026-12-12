#pragma once
#include "core/TelemetryStats.hpp"
#include "control/ControlTypes.hpp"
#include "editor/TargetSelection.hpp"
#include "editor/ProjectTemplates.hpp"
#include "scene/PlaySession.hpp"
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
    std::filesystem::path assetRoot{};
};

struct PipelineStatus {
    MemoryBudget memory;
    std::optional<std::uint64_t> rss;
    McpTotals mcp;
    std::optional<JobInfo> job;
    std::string cancel;
};
struct ViewportState {
    PipelineStatus status;
    TargetSelection target;
    Playback mode = Playback::edit;
    Transport request = Transport::none;
    bool jobBusy = false;
    bool renderedImage = false;
    bool resizeFailed = false;
    std::optional<std::array<std::uint32_t, 2>> resize;
};
}
