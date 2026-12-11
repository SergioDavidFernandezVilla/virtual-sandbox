#pragma once
#include <array>
#include <string>

struct ImVec4;

namespace vsb {
struct Report;
struct GpuFrameTime;
struct TcpStatus;
struct ShaderError;
enum class ConsoleTab { none, shader, mcp };

std::string mcpStatusText(const TcpStatus* listener, bool mcp);
ImVec4 mcpStatusColor(const TcpStatus* listener, bool mcp);
void drawMcpDetails(const TcpStatus* listener, bool mcp);
std::string diagnosticText(const ShaderError& error);

class ConsolePanel {
public:
    void draw(const Report& report, const GpuFrameTime& timings, const TcpStatus* listener, bool mcp, bool& visible,
              const ShaderError* currentIssue, ConsoleTab& requestedTab);

private:
    std::array<char, 256> filter_{};
    int level_ = 0;
};
}
