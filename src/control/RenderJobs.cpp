#include "control/RenderJobs.hpp"
#include <algorithm>

namespace vsb {
RenderJobs::~RenderJobs() { stop(); }

ControlReply RenderJobs::enqueue(StartRenderJob request, RequestContext context, std::uint64_t generation,
                                 std::optional<std::promise<ControlReply>>* legacy) {
    if (pending_.size() >= 32)
        return ControlError{"Render job queue is full", "job_queue_full"};
    if (!request.capture.frames)
        return ControlError{"Expected at least one frame", "invalid_frames"};
    JobInfo info{std::to_string(++next_), JobState::queued, 0, request.capture.frames, {}, {}};
    pending_.push_back({info, std::move(request), std::move(context), generation, {}});
    if (legacy)
        pending_.back().legacy = std::move(*legacy);
    return info;
}

ControlReply RenderJobs::get(std::string_view id) const {
    for (const auto& work : pending_)
        if (work.info.id == id)
            return work.info;
    for (const auto& job : terminal_)
        if (job.id == id)
            return job;
    return ControlError{"Unknown or expired job", "job_not_found"};
}

ControlReply RenderJobs::cancel(std::string_view id) {
    const std::string key(id);
    const auto found = std::ranges::find_if(pending_, [&](const auto& work) { return work.info.id == key; });
    if (found != pending_.end())
        finish(found, JobState::cancelled, "Cancelled");
    return get(key);
}

void RenderJobs::advance(const std::function<std::optional<CaptureResult>(const Work&)>& frame) {
    if (!pending())
        return;
    auto& work = pending_.front();
    work.info.state = JobState::running;
    try {
        work.info.result = frame(work);
        ++work.info.completed;
    } catch (const std::exception& error) {
        finish(pending_.begin(), JobState::failed, error.what());
        return;
    }
    if (work.info.completed == work.info.total)
        finish(pending_.begin(), JobState::completed);
}

void RenderJobs::stop() {
    while (pending())
        finish(pending_.begin(), JobState::cancelled, "Engine is stopping");
}

void RenderJobs::finish(std::deque<Work>::iterator work, JobState state, std::string error) {
    work->info.state = state;
    work->info.error = std::move(error);
    if (work->legacy) {
        if (work->info.result && state == JobState::completed)
            work->legacy->set_value(*work->info.result);
        else
            work->legacy->set_value(ControlError{work->info.error});
    }
    if (finished_)
        finished_(*work);
    terminal_.push_back(std::move(work->info));
    pending_.erase(work);
    if (terminal_.size() > 128)
        terminal_.pop_front();
}
}
