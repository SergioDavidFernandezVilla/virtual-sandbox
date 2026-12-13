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
    std::uint64_t serial{};
};

class LogBuffer {
public:
    void push(LogLevel level, std::string_view message);
    std::string latest() const;
    std::vector<LogEntry> snapshot(std::uint64_t after = 0) const;

private:
    mutable std::mutex mutex_;
    std::array<LogEntry, 256> entries_{};
    std::uint64_t serial_ = 0;
    std::size_t next_ = 0;
    std::size_t size_ = 0;
};
}
