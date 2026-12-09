#include "control/StdioTransport.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <stdexcept>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#endif

namespace vsb {
namespace {
constexpr auto maxLine = 1024u * 1024u;

#ifndef _WIN32
bool ready(int fd, short events, std::stop_token stop) {
    while (!stop.stop_requested()) {
        pollfd input{fd, events, 0};
        const auto result = ::poll(&input, 1, 50);
        if (result > 0)
            return !(input.revents & POLLNVAL);
        if (result < 0 && errno != EINTR)
            return false;
    }
    return false;
}
#endif
}

StdioTransport::StdioTransport() {
    std::fflush(stdout);
#ifdef _WIN32
    HANDLE protocol = nullptr;
    const auto self = GetCurrentProcess();
    if (!DuplicateHandle(self, GetStdHandle(STD_OUTPUT_HANDLE), self, &protocol, 0, FALSE, DUPLICATE_SAME_ACCESS))
        throw std::runtime_error("Cannot reserve stdout for MCP");
    channel_ = reinterpret_cast<std::intptr_t>(protocol);
    savedStdout_ = _dup(_fileno(stdout));
    if (savedStdout_ >= 0 && _dup2(_fileno(stderr), _fileno(stdout)) == 0 &&
        SetStdHandle(STD_OUTPUT_HANDLE, reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stdout)))))
        return;
#else
    channel_ = ::fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, 3);
    savedStdout_ = ::fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, 3);
    if (channel_ >= 0 && savedStdout_ >= 0) {
        const auto channel = static_cast<int>(channel_);
        channelFlags_ = ::fcntl(channel, F_GETFL);
        if (channelFlags_ >= 0 && ::fcntl(channel, F_SETFL, channelFlags_ | O_NONBLOCK) == 0 &&
            ::dup2(STDERR_FILENO, STDOUT_FILENO) >= 0) {
            oldSigpipe_ = std::signal(SIGPIPE, SIG_IGN);
            signalChanged_ = oldSigpipe_ != SIG_ERR;
            if (signalChanged_)
                return;
        }
    }
#endif
    restore();
    throw std::runtime_error("Cannot redirect engine logs to stderr");
}

StdioTransport::~StdioTransport() {
    restore();
}

void StdioTransport::restore() noexcept {
    std::fflush(stdout);
#ifdef _WIN32
    if (savedStdout_ >= 0) {
        _dup2(savedStdout_, _fileno(stdout));
        SetStdHandle(STD_OUTPUT_HANDLE, reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stdout))));
        _close(savedStdout_);
    }
    if (channel_ != -1)
        CloseHandle(reinterpret_cast<HANDLE>(channel_));
#else
    if (savedStdout_ >= 0) {
        ::dup2(savedStdout_, STDOUT_FILENO);
        ::close(savedStdout_);
    }
    if (channel_ >= 0) {
        const auto channel = static_cast<int>(channel_);
        if (channelFlags_ >= 0)
            ::fcntl(channel, F_SETFL, channelFlags_);
        ::close(channel);
    }
    if (signalChanged_)
        std::signal(SIGPIPE, oldSigpipe_);
#endif
}

std::size_t StdioTransport::readChunk(char* data, std::size_t capacity, std::stop_token stop) const {
#ifdef _WIN32
    DWORD count = 0;
    if (!stop.stop_requested() &&
        ReadFile(GetStdHandle(STD_INPUT_HANDLE), data, static_cast<DWORD>(capacity), &count, nullptr))
        return count;
#else
    while (ready(STDIN_FILENO, POLLIN, stop)) {
        const auto count = ::read(STDIN_FILENO, data, capacity);
        if (count >= 0)
            return static_cast<std::size_t>(count);
        if (errno != EINTR && errno != EAGAIN)
            break;
    }
#endif
    return 0;
}

std::optional<std::string> StdioTransport::readLine(std::stop_token stop) {
    std::array<char, 4096> data{};
    while (!stop.stop_requested()) {
        if (const auto newline = buffer_.find('\n'); newline != std::string::npos) {
            auto line = discarding_ || newline > maxLine ? std::string{} : buffer_.substr(0, newline);
            discarding_ = false;
            buffer_.erase(0, newline + 1);
            return line;
        }
        if (discarding_ || buffer_.size() > maxLine) {
            discarding_ = true;
            buffer_.clear();
        }
        const auto count = readChunk(data.data(), data.size(), stop);
        if (!count) {
            if (!stop.stop_requested() && !buffer_.empty() && !discarding_) {
                auto tail = std::move(buffer_);
                buffer_.clear();
                return tail;
            }
            return std::nullopt;
        }
        buffer_.append(data.data(), count);
    }
    return std::nullopt;
}

bool StdioTransport::writeBytes(std::string_view bytes, std::stop_token stop) const {
    while (!bytes.empty() && !stop.stop_requested()) {
        const auto size = std::min<std::size_t>(bytes.size(), 4096);
#ifdef _WIN32
        DWORD written = 0;
        if (!WriteFile(reinterpret_cast<HANDLE>(channel_), bytes.data(), static_cast<DWORD>(size), &written, nullptr)
            || written == 0)
            return false;
        bytes.remove_prefix(written);
#else
        const auto descriptor = static_cast<int>(channel_);
        if (!ready(descriptor, POLLOUT, stop))
            return false;
        const auto written = ::write(descriptor, bytes.data(), size);
        if (written > 0)
            bytes.remove_prefix(static_cast<std::size_t>(written));
        else if (written == 0 || (errno != EINTR && errno != EAGAIN))
            return false;
#endif
    }
    return bytes.empty();
}

bool StdioTransport::writeLine(std::string_view line, std::stop_token stop) const {
    return writeBytes(line, stop) && writeBytes("\n", stop);
}

void StdioTransport::cancel(std::jthread& worker) const {
#ifdef _WIN32
    // Retry while the worker is alive in case shutdown raced with entering ReadFile.
    while (WaitForSingleObject(worker.native_handle(), 10) == WAIT_TIMEOUT)
        CancelSynchronousIo(worker.native_handle());
#else
    (void)worker;
#endif
}
}
