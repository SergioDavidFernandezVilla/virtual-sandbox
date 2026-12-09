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
};

class ControlQueue {
public:
    std::future<ControlReply> submit(ControlRequest request);
    std::unique_ptr<ControlCommand> take(bool wait);
    bool stopped() const;
    void stop();

private:
    mutable std::mutex mutex_;
    std::condition_variable available_;
    std::deque<std::unique_ptr<ControlCommand>> pending_;
    bool stopped_ = false;
};
}
