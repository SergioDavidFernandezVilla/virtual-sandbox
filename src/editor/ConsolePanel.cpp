#include "editor/ConsolePanel.hpp"
#include "editor/EditorActions.hpp"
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
    editorTheme::Typeface mono(editorTheme::Font::mono);
    auto text = diagnosticText(error);
    if (ImGui::SmallButton("Copy diagnostic"))
        ImGui::SetClipboardText(text.c_str());
    ImGui::InputTextMultiline("##diagnostic", &text, {-FLT_MIN, ImGui::GetTextLineHeightWithSpacing() * 5},
                              ImGuiInputTextFlags_ReadOnly);
}
}

void ConsolePanel::draw(const Report& report, const Experiment* experiment, PipelineStatus& status, const TcpStatus* listener,
                        bool mcp, std::array<bool,PanelCount>& visible, const ShaderError* currentIssue) {
    const auto panel = [&](Panel id, const char* name, auto drawContents) {
        if (!visible[id]) return;
        if (ImGui::Begin(name,&visible[id],ImGuiWindowFlags_NoFocusOnAppearing)) drawContents();
        ImGui::End();
    };
    panel(Console, "Console", [&] {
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
        editorTheme::Typeface mono(editorTheme::Font::mono);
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
    });
    panel(ShaderErrors, "Shader Errors", [&] {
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
    });
    panel(Pipeline, "Pipeline & Profiler", [&] {
        pipelinePanel(experiment, status);
    });
    panel(Mcp, "MCP", [&] {
        if (const auto& job = status.job) {
            if (ImGui::Button("Cancel"))
                status.cancel = job->id;
            ImGui::SameLine();
            const auto label = std::to_string(job->completed) + " / " + std::to_string(job->total);
            ImGui::ProgressBar(job->total ? float(job->completed) / job->total : 0, {-1,0}, label.c_str());
        }
        ImGui::TextWrapped("%llu calls | ~%llu tokens in / ~%llu out",
            static_cast<unsigned long long>(status.mcp.calls), static_cast<unsigned long long>(status.mcp.input),
            static_cast<unsigned long long>(status.mcp.output));
        drawMcpDetails(listener, mcp);
    });
}
}
