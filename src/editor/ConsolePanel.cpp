#include "editor/ConsolePanel.hpp"
#include "editor/EditorTheme.hpp"
#include "control/TcpBridge.hpp"
#include "core/GpuTimings.hpp"
#include "core/Report.hpp"
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

namespace vsb {
std::string mcpStatusText(const TcpStatus* listener, bool mcp) {
    if (!listener)
        return mcp ? "MCP: stdio" : "MCP: off";
    if (!listener->error.empty())
        return "MCP: listener error";
    return listener->clients == 0 ? "MCP: listening (0 clients)" :
        "MCP: " + std::to_string(listener->clients) + " connected";
}

ImVec4 mcpStatusColor(const TcpStatus* listener, bool mcp) {
    if (!listener)
        return mcp ? editorTheme::connected : editorTheme::secondary;
    if (!listener->error.empty())
        return editorTheme::error;
    return listener->clients ? editorTheme::connected : editorTheme::focus;
}

void drawMcpDetails(const TcpStatus* listener, bool mcp) {
    if (!listener) {
        ImGui::TextDisabled("%s", mcp ? "MCP active over stdio" : "MCP listener disabled");
        return;
    }
    ImGui::TextWrapped("%s", listener->endpoint.c_str());
    if (ImGui::SmallButton("Copy endpoint"))
        ImGui::SetClipboardText(listener->endpoint.c_str());
    if (!listener->error.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, editorTheme::error);
        ImGui::TextWrapped("%s", listener->error.c_str());
        ImGui::PopStyleColor();
    } else if (!listener->lastTool.empty()) {
        ImGui::TextWrapped("Last tool: %s", listener->lastTool.c_str());
    }
}

std::string diagnosticText(const ShaderError& error) {
    auto text = error.file;
    if (error.line)
        text += ':' + std::to_string(error.line);
    if (!text.empty())
        text += '\n';
    return text + error.message;
}

namespace {
void drawDiagnostic(const ShaderError& error) {
    auto text = diagnosticText(error);
    if (ImGui::SmallButton("Copy diagnostic"))
        ImGui::SetClipboardText(text.c_str());
    ImGui::InputTextMultiline("##diagnostic", &text, {-FLT_MIN, ImGui::GetTextLineHeightWithSpacing() * 5},
                              ImGuiInputTextFlags_ReadOnly);
}
}

void ConsolePanel::draw(const Report& report, const GpuFrameTime& timings, const TcpStatus* listener,
                        bool mcp, bool& visible, const ShaderError* currentIssue, ConsoleTab& requestedTab) {
    if (!visible)
        return;
    if (ImGui::Begin("Console & Profiler", &visible, ImGuiWindowFlags_NoFocusOnAppearing) &&
        ImGui::BeginTabBar("diagnostic-tabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
        if (ImGui::BeginTabItem("Console")) {
            const float levelWidth = ImGui::CalcTextSize("All levels").x + ImGui::GetFrameHeight() +
                                     2 * ImGui::GetStyle().FramePadding.x;
            const bool inlineFilter = ImGui::GetContentRegionAvail().x >= levelWidth + 12 * ImGui::GetFontSize();
            ImGui::SetNextItemWidth(levelWidth);
            ImGui::Combo("##level", &level_, "All levels\0Warnings\0Errors\0");
            if (inlineFilter)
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
                const auto color = entry.level == LogLevel::error ? editorTheme::error :
                    entry.level == LogLevel::warning ? editorTheme::warning : editorTheme::secondary;
                ImGui::PushStyleColor(ImGuiCol_Text, color);
                ImGui::TextWrapped("[%s] %s", label, entry.text.c_str());
                ImGui::PopStyleColor();
            }
            ImGui::EndTabItem();
        }
        const auto shaderFlags = requestedTab == ConsoleTab::shader ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem("Shader Errors", nullptr, shaderFlags)) {
            if (requestedTab == ConsoleTab::shader)
                requestedTab = ConsoleTab::none;
            if (currentIssue) {
                drawDiagnostic(*currentIssue);
            } else if (report.shaderErrors.empty()) {
                ImGui::TextDisabled("No shader errors.");
            } else {
                for (std::size_t i = 0; i < report.shaderErrors.size(); ++i) {
                    ImGui::PushID(static_cast<int>(i));
                    drawDiagnostic(report.shaderErrors[i]);
                    ImGui::PopID();
                }
            }
            ImGui::EndTabItem();
        }
        const auto mcpFlags = requestedTab == ConsoleTab::mcp ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem("GPU & MCP", nullptr, mcpFlags)) {
            if (requestedTab == ConsoleTab::mcp)
                requestedTab = ConsoleTab::none;
            drawMcpDetails(listener, mcp);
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
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}
}
