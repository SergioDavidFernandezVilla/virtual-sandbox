#pragma once
#include <array>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace vsb {
enum class LogLevel { info, warning, error };

struct LogEntry {
    LogLevel level;
    std::string text;
};

class LogBuffer {
public:
    void push(LogLevel level, std::string_view message);
    std::string latest() const;
    std::vector<LogEntry> snapshot() const;

private:
    mutable std::mutex mutex_;
    std::array<LogEntry, 256> entries_{};
    std::size_t next_ = 0;
    std::size_t size_ = 0;
};
}
