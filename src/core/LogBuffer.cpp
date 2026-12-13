#include "core/LogBuffer.hpp"
#include <algorithm>

namespace vsb {
void LogBuffer::push(LogLevel level, std::string_view message) {
    const std::scoped_lock lock(mutex_);
    entries_[next_] = {level, std::string(message), ++serial_};
    next_ = (next_ + 1) % entries_.size();
    size_ = std::min(size_ + 1, entries_.size());
}

std::string LogBuffer::latest() const {
    const std::scoped_lock lock(mutex_);
    return size_ ? entries_[(next_+entries_.size()-1)%entries_.size()].text : std::string{};
}

std::vector<LogEntry> LogBuffer::snapshot(std::uint64_t after) const {
    const std::scoped_lock lock(mutex_);
    std::vector<LogEntry> result;
    if (after >= serial_)
        return result;
    result.reserve(size_);
    const auto start = (next_ + entries_.size() - size_) % entries_.size();
    for (std::size_t i = 0; i < size_; ++i)
        if (const auto& entry = entries_[(start + i) % entries_.size()]; entry.serial > after)
            result.push_back(entry);
    return result;
}
}
