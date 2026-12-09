#pragma once
#include <array>

namespace vsb {
struct Report;
struct GpuFrameTime;
struct TcpStatus;

class ConsolePanel {
public:
    void draw(const Report& report, const GpuFrameTime& timings, const TcpStatus* listener, bool mcp, bool& visible);

private:
    std::array<char, 256> filter_{};
    int level_ = 0;
};
}
