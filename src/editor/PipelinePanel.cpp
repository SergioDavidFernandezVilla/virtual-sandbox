#include "editor/ConsolePanel.hpp"
#include "editor/EditorActions.hpp"
#include "sandbox/Experiment.hpp"
#include <imgui.h>
#include <cstdio>

namespace vsb {
void pipelinePanel(const Experiment* experiment, PipelineStatus& status) {
    constexpr double mib = 1024.0 * 1024;
    const auto& memory = status.memory;
    if (memory.available)
        ImGui::Text("VRAM %.1f / %.1f MiB", memory.used / mib, memory.budget / mib);
    else
        ImGui::TextDisabled("VRAM unavailable");
    if (ImGui::GetContentRegionAvail().x > 31 * ImGui::GetFontSize()) ImGui::SameLine();
    if (status.rss) ImGui::Text("RSS %.1f MiB", *status.rss / mib);
    else ImGui::TextDisabled("RSS unavailable");
    if (!experiment) return;
    const auto times = experiment->profiler.snapshot();
    const bool ready = times.samples && experiment->profiler.timestampsAvailable();
    if (ready)
        ImGui::TextWrapped("GPU %.3f ms | mean %.3f ms (%zu frames)", times.last.total, times.average.total, times.samples);
    else
        ImGui::TextDisabled("GPU timestamps unavailable");
    if (ImGui::BeginTable("pass-timings", 2, ImGuiTableFlags_RowBg)) {
        for (const auto& pass : times.last.passes) {
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(pass.name.c_str());
            ImGui::TableNextColumn();
            if (!ready || !pass.executed) {
                ImGui::TextDisabled("%s", ready ? "Skipped" : "N/A");
                continue;
            }
            char label[64];
            const auto fraction = passFraction(pass.ms, times.last.total);
            std::snprintf(label, sizeof(label), "%.3f ms  %.1f%%", pass.ms, 100 * fraction);
            ImGui::ProgressBar(static_cast<float>(fraction), {-1,0}, label);
        }
        ImGui::EndTable();
    }
}
}
