#pragma once
#include "control/ControlTypes.hpp"
#include <nlohmann/json.hpp>
#include <deque>

namespace vsb::mcp_wire {
class Revisions {
public:
    nlohmann::json update(nlohmann::json result, const GetState& request, std::uint64_t generation);
private:
    struct Snapshot { std::string id; std::uint64_t generation; nlohmann::json filters, values; };
    std::deque<Snapshot> history_;
    std::uint64_t next_ = 0;
};
nlohmann::json tools();
ControlRequest decode(std::string_view name, const nlohmann::json& arguments);
nlohmann::json encode(const ControlReply& response, bool verbose = false, Revisions* history = nullptr,
                      const GetState* selection = nullptr);
std::string boundedUtf8(std::string_view text, std::size_t bytes, bool& truncated);
}
