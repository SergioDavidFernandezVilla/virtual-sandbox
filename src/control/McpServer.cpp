#include "control/McpServer.hpp"
#include "control/McpHandler.hpp"
#include <cstdio>

namespace vsb {
McpServer::McpServer(ControlQueue& queue)
    : queue_(queue), worker_([this](std::stop_token stop) { serve(stop); }) {}

McpServer::~McpServer() {
    queue_.stop();
    worker_.request_stop();
    transport_.cancel(worker_);
}

void McpServer::serve(std::stop_token stop) noexcept {
    McpHandler handler(queue_);
    try {
        while (const auto line = transport_.readLine(stop)) {
            auto reply = handler.handle_line(*line).finish();
            if (!reply.empty() && !transport_.writeLine(reply, stop))
                break;
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "MCP transport: %s\n", error.what());
    }
    queue_.stop();
}
}
