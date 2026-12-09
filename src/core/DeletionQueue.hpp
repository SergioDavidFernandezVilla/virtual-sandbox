#pragma once
#include <functional>
#include <utility>
#include <vector>

namespace vsb {
class DeletionQueue {
public:
    DeletionQueue() = default;
    DeletionQueue(const DeletionQueue&) = delete;
    DeletionQueue& operator=(const DeletionQueue&) = delete;
    ~DeletionQueue() { flush(); }

    template<class Cleanup>
    void push(Cleanup cleanup) {
        try {
            actions_.emplace_back(cleanup);
        } catch (...) {
            cleanup();
            throw;
        }
    }

    void flush() noexcept {
        while (!actions_.empty()) {
            actions_.back()();
            actions_.pop_back();
        }
    }

private:
    std::vector<std::function<void()>> actions_;
};
}
