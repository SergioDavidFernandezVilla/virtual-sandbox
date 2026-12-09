#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace vsb {
class StdioTransport {
public:
    StdioTransport();
    ~StdioTransport();
    StdioTransport(const StdioTransport&) = delete;
    StdioTransport& operator=(const StdioTransport&) = delete;

    std::optional<std::string> readLine(std::stop_token stop);
    bool writeLine(std::string_view line, std::stop_token stop) const;
    void cancel(std::jthread& worker) const;

private:
    std::size_t readChunk(char* data, std::size_t capacity, std::stop_token stop) const;
    bool writeBytes(std::string_view bytes, std::stop_token stop) const;
    void restore() noexcept;

    std::intptr_t channel_ = -1;
    int savedStdout_ = -1;
#ifndef _WIN32
    int channelFlags_ = -1;
    void (*oldSigpipe_)(int) = nullptr;
    bool signalChanged_ = false;
#endif
    std::string buffer_;
    bool discarding_ = false;
};
}
