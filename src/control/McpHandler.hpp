#pragma once
#include "control/ControlTypes.hpp"
#include <future>

namespace vsb {
class ControlQueue;
bool isMcpResponse(std::string_view line);

struct McpReply {
    std::string line;
    std::string id;
    std::string tool;
    std::future<ControlReply> response;

    bool ready() const;
    std::string finish();
};

class McpHandler {
public:
    explicit McpHandler(ControlQueue& queue) : queue_(queue) {}
    McpReply handle_line(std::string_view line);
private:
    ControlQueue& queue_;
};
}
