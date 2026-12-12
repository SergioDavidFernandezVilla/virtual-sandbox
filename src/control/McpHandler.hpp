#pragma once
#include "control/ControlTypes.hpp"
#include <future>
#include <chrono>

namespace vsb {
class ControlQueue;
namespace mcp_wire { class Revisions; }
bool isMcpResponse(std::string_view line);

struct McpReply {
    std::string line;
    std::string id;
    std::string tool;
    std::future<ControlReply> response;
    RequestContext context{};
    std::size_t inputBytes = 0;
    std::chrono::steady_clock::time_point start{};
    Telemetry* telemetry = nullptr;
    bool verbose = false;
    std::optional<GetState> selection{};
    std::shared_ptr<mcp_wire::Revisions> revisions{};

    bool ready() const;
    std::string finish();
};

class McpHandler {
public:
    explicit McpHandler(ControlQueue& queue);
    McpReply handle_line(std::string_view line);
private:
    ControlQueue& queue_;
    std::uint64_t client_;
    SessionContext model_;
    std::shared_ptr<mcp_wire::Revisions> revisions_;
};
}
