#pragma once
#include <array>
#include <string>

struct ImVec4;

namespace vsb {
struct Report;
class Experiment;
struct PipelineStatus;
void pipelinePanel(const Experiment*, PipelineStatus&);
struct TcpStatus;
struct ShaderError;
enum Panel { Viewport, Outliner, Inspector, Assets, Console, ShaderErrors, Pipeline, Mcp, PanelCount };

std::string mcpStatusText(const TcpStatus* listener, bool mcp);
ImVec4 mcpStatusColor(const TcpStatus* listener, bool mcp);
void drawMcpDetails(const TcpStatus* listener, bool mcp);
std::string diagnosticText(const ShaderError& error);

class ConsolePanel {
public:
    void draw(const Report& report, const Experiment* experiment, PipelineStatus& status, const TcpStatus* listener, bool mcp, std::array<bool,PanelCount>& visible,
              const ShaderError* currentIssue);

private:
    std::array<char, 256> filter_{};
    int level_ = 0;
};
}
