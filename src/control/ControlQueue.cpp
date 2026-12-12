#include "control/ControlQueue.hpp"
#include "core/Telemetry.hpp"

namespace vsb {
ControlQueue::ControlQueue(Telemetry* telemetry)
    : counters_(telemetry ? nullptr : std::make_unique<Telemetry>()),
      telemetry_(telemetry ? telemetry : counters_.get()) {}
ControlQueue::~ControlQueue() = default;

std::future<ControlReply> ControlQueue::submit(ControlRequest request, RequestContext context) {
    auto command = std::make_unique<ControlCommand>();
    command->request = std::move(request);
    command->context = std::move(context);
    auto response = command->response.get_future();
    {
        const std::scoped_lock lock(mutex_);
        if (stopped_) {
            command->response.set_value(ControlError{"Engine is stopping"});
            return response;
        }
        pending_.push_back(std::move(command));
    }
    available_.notify_one();
    return response;
}

std::unique_ptr<ControlCommand> ControlQueue::take(bool wait) {
    std::unique_lock lock(mutex_);
    if (wait)
        available_.wait(lock, [this] { return stopped_ || !pending_.empty(); });
    if (pending_.empty())
        return {};
    auto result = std::move(pending_.front());
    pending_.pop_front();
    return result;
}

bool ControlQueue::stopped() const {
    const std::scoped_lock lock(mutex_);
    return stopped_;
}

void ControlQueue::stop() {
    {
        const std::scoped_lock lock(mutex_);
        stopped_ = true;
        for (const auto& command : pending_)
            command->response.set_value(ControlError{"Engine is stopping"});
        pending_.clear();
    }
    available_.notify_all();
}
}
