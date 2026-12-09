#pragma once
#include "control/ControlQueue.hpp"
#include "control/StdioTransport.hpp"

namespace vsb {
class McpServer {
public:
    explicit McpServer(ControlQueue& queue);
    ~McpServer();

private:
    void serve(std::stop_token stop) noexcept;
    ControlQueue& queue_;
    StdioTransport transport_;
    std::jthread worker_;
};
}
