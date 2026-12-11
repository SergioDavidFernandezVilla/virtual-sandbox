#pragma once
#include "control/LocalSocket.hpp"
#include <memory>

namespace vsb {
class ControlQueue;

struct TcpStatus {
    std::string endpoint;
    std::size_t clients = 0;
    std::string lastTool;
    std::string error;
};

class TcpControlServer {
public:
    TcpControlServer(ControlQueue& queue, LocalEndpoint endpoint);
    ~TcpControlServer();
    TcpStatus status() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Returns false only when a listener could not be reached.
bool run_mcp_attach(LocalEndpoint endpoint);
}
