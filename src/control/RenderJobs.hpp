#pragma once
#include "control/ControlTypes.hpp"
#include <deque>
#include <future>
#include <functional>

namespace vsb {
// All operations run on the engine thread, between completed GPU submissions.
class RenderJobs {
public:
    struct Work {
        JobInfo info;
        StartRenderJob request;
        RequestContext context;
        std::uint64_t generation = 0;
        std::optional<std::promise<ControlReply>> legacy;
    };
    using Finished = std::function<void(const Work&)>;
    explicit RenderJobs(Finished finished = {}) : finished_(std::move(finished)) {}
    ~RenderJobs();
    bool pending() const { return !pending_.empty(); }
    Work* front() { return pending() ? &pending_.front() : nullptr; }
    ControlReply enqueue(StartRenderJob request, RequestContext context, std::uint64_t generation,
                         std::optional<std::promise<ControlReply>>* legacy = nullptr);
    ControlReply get(std::string_view id) const;
    ControlReply cancel(std::string_view id);
    void advance(const std::function<std::optional<CaptureResult>(const Work&)>& frame);
    void stop();

private:
    void finish(std::deque<Work>::iterator work, JobState state, std::string error = {});
    std::deque<Work> pending_;
    std::deque<JobInfo> terminal_;
    std::uint64_t next_ = 0;
    Finished finished_;
};
}
