#include "editor/ConsolePanel.hpp"
#include "control/TcpBridge.hpp"
#include "core/GpuTimings.hpp"
#include "core/Report.hpp"
#include <imgui.h>

namespace vsb {
void ConsolePanel::draw(const Report& report, const GpuFrameTime& timings, const TcpStatus* listener,
                        bool mcp, bool& visible) {
    if (!visible)
        return;
    if (ImGui::Begin("Console & Profiler", &visible) && ImGui::BeginTabBar("diagnostic-tabs")) {
        if (ImGui::BeginTabItem("Console")) {
            ImGui::SetNextItemWidth(105);
            ImGui::Combo("##level", &level_, "All levels\0Warnings\0Errors\0");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##logs", "Filter log messages", filter_.data(), filter_.size());
            const ImGuiTextFilter filter(filter_.data());
            const auto logs = report.logs.snapshot();
            if (logs.empty())
                ImGui::TextDisabled("No log messages yet.");
            for (const auto& entry : logs) {
                if (static_cast<int>(entry.level) < level_ || !filter.PassFilter(entry.text.c_str()))
                    continue;
                const char* label = entry.level == LogLevel::error ? "Error" :
                    entry.level == LogLevel::warning ? "Warning" : "Info";
                ImGui::TextWrapped("[%s] %s", label, entry.text.c_str());
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Shader Errors")) {
            if (report.shaderErrors.empty())
                ImGui::TextDisabled("No shader errors.");
            for (const auto& error : report.shaderErrors) {
                ImGui::SeparatorText(error.file.empty() ? "Experiment" : error.file.c_str());
                ImGui::TextWrapped("Line %u  %s", error.line, error.message.c_str());
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("GPU & MCP")) {
            ImGui::Text("GPU total  %.3f ms", timings.total);
            if (ImGui::BeginTable("gpu-passes", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Pass", ImGuiTableColumnFlags_WidthStretch, 3);
                ImGui::TableSetupColumn("GPU ms", ImGuiTableColumnFlags_WidthStretch, 1);
                ImGui::TableHeadersRow();
                for (const auto& pass : timings.passes) {
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(pass.name.c_str());
                    ImGui::TableNextColumn();
                    ImGui::Text("%.3f", pass.ms);
                }
                ImGui::EndTable();
            }
            if (listener)
                ImGui::TextWrapped("MCP Listen %s  |  %zu client(s)  |  Last: %s", listener->endpoint.c_str(),
                    listener->clients, listener->lastTool.empty() ? "-" : listener->lastTool.c_str());
            else
                ImGui::TextDisabled("%s", mcp ? "MCP active over stdio" : "MCP Listen disabled");
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}
}
