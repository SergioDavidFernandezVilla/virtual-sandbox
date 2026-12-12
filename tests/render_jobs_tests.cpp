#include "TestDirectory.hpp"
#include "control/RenderJobs.hpp"
#include <iostream>

using namespace vsb;
using test::check;

int main() try {
    std::vector<std::string> completed;
    RenderJobs jobs([&](const auto& work) { completed.push_back(work.info.id); });
    std::optional<std::promise<ControlReply>> legacy(std::in_place);
    auto future = legacy->get_future();
    const auto first = std::get<JobInfo>(jobs.enqueue({{3, {}, false}, {}}, {}, 1, &legacy));
    const auto next = std::get<JobInfo>(jobs.enqueue({{4, {}, false}, {}}, {}, 1));
    const auto cancelled = std::get<JobInfo>(jobs.enqueue({{4, {}, false}, {}}, {}, 1));
    check(std::get<JobInfo>(jobs.cancel(cancelled.id)).state == JobState::cancelled, "Cancel queued work");
    auto one = [&](const RenderJobs::Work& work) -> std::optional<CaptureResult> {
        check(std::get<JobInfo>(jobs.get(work.info.id)).state == JobState::running, "Read progress during a tick");
        if (work.info.completed + 1 == work.info.total)
            return CaptureResult{work.info.total, {}, {}, {}};
        return {};
    };
    jobs.advance(one);
    check(std::get<JobInfo>(jobs.get(first.id)).completed == 1, "Exactly one frame per advance");
    check(future.wait_for(std::chrono::seconds(0)) == std::future_status::timeout, "Legacy response remains pending");
    jobs.advance(one);
    jobs.advance(one);
    check(std::get<CaptureResult>(future.get()).frame == 3, "Legacy receives final capture");
    jobs.advance(one);
    auto partial = std::get<JobInfo>(jobs.cancel(next.id));
    check(partial.state == JobState::cancelled && partial.completed == 1, "Cancel only at the next frame boundary");
    check(std::get<JobInfo>(jobs.cancel(next.id)).completed == 1, "Cancellation is idempotent");
    auto bad = std::get<JobInfo>(jobs.enqueue({{2, {}, false}, {}}, {}, 1));
    jobs.advance([](auto&) -> std::optional<CaptureResult> { throw std::runtime_error("frame failed"); });
    check(std::get<JobInfo>(jobs.get(bad.id)).state == JobState::failed, "Frame failure reaches terminal state");
    for (int i = 0; i < 32; ++i)
        check(std::holds_alternative<JobInfo>(jobs.enqueue({{1, {}, false}, {}}, {}, 1)), "Queue capacity");
    check(std::holds_alternative<ControlError>(jobs.enqueue({{1, {}, false}, {}}, {}, 1)), "Reject over capacity");
    jobs.stop();
    std::optional<std::promise<ControlReply>> stopping(std::in_place);
    auto stopped = stopping->get_future();
    jobs.enqueue({{9, {}, false}, {}}, {}, 1, &stopping);
    jobs.stop();
    check(std::holds_alternative<ControlError>(stopped.get()), "Shutdown resolves deferred legacy reply");
    for (int i = 0; i < 129; ++i) {
        const auto job = std::get<JobInfo>(jobs.enqueue({{1, {}, false}, {}}, {}, 1));
        jobs.cancel(job.id);
    }
    check(std::holds_alternative<ControlError>(jobs.get(first.id)), "Old terminal results expire");
    std::cout << "FIFO, one frame per tick, legacy completion, cancellation and retention passed\n";
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
