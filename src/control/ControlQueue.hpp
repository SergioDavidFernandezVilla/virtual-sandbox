#pragma once
#include "control/ControlTypes.hpp"
#include <condition_variable>
#include <deque>
#include <future>
#include <memory>

namespace vsb {
struct ControlCommand {
    ControlRequest request;
    std::promise<ControlReply> response;
    RequestContext context;
};

class ControlQueue {
public:
    explicit ControlQueue(Telemetry* telemetry = nullptr);
    ~ControlQueue();
    Telemetry* telemetry() const { return telemetry_; }
    std::future<ControlReply> submit(ControlRequest request, RequestContext context = {});
    std::unique_ptr<ControlCommand> take(bool wait);
    bool stopped() const;
    void stop();

private:
    std::unique_ptr<Telemetry> counters_;
    Telemetry* telemetry_;
    mutable std::mutex mutex_;
    std::condition_variable available_;
    std::deque<std::unique_ptr<ControlCommand>> pending_;
    bool stopped_ = false;
};
}
