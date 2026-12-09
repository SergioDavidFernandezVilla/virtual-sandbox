#include "control/LocalSocket.hpp"
#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace vsb {
namespace {
#ifdef _WIN32
using Native = SOCKET;
using PollFd = WSAPOLLFD;
constexpr Native bad = INVALID_SOCKET;
constexpr int sendFlags = 0;
int lastError() { return WSAGetLastError(); }
bool retry(int error) { return error == WSAEWOULDBLOCK || error == WSAEINTR; }
void closeNative(Native handle) { closesocket(handle); }
#else
using Native = int;
using PollFd = pollfd;
constexpr Native bad = -1;
#ifdef MSG_NOSIGNAL
constexpr int sendFlags = MSG_NOSIGNAL;
#else
constexpr int sendFlags = 0;
#endif
int lastError() { return errno; }
bool retry(int error) { return error == EAGAIN || error == EWOULDBLOCK || error == EINTR; }
void closeNative(Native handle) { ::close(handle); }
#endif

[[noreturn]] void fail(const char* action, int code) {
    throw std::runtime_error(std::string(action) + " (socket error " + std::to_string(code) + ")");
}

void option(Native socket, int level, int name) {
    const int one = 1;
    if (::setsockopt(socket, level, name, reinterpret_cast<const char*>(&one), sizeof(one)) != 0)
        fail("setsockopt", lastError());
}

void nonblocking(Native socket) {
#ifdef _WIN32
    u_long enabled = 1;
    if (ioctlsocket(socket, FIONBIO, &enabled) != 0)
        fail("ioctlsocket", lastError());
#else
    const auto flags = fcntl(socket, F_GETFL);
    if (flags < 0 || fcntl(socket, F_SETFL, flags | O_NONBLOCK) != 0 ||
        fcntl(socket, F_SETFD, FD_CLOEXEC) != 0)
        fail("fcntl", lastError());
#ifdef SO_NOSIGPIPE
    option(socket, SOL_SOCKET, SO_NOSIGPIPE);
#endif
#endif
}

sockaddr_in address(LocalEndpoint endpoint) {
    sockaddr_in value{};
    value.sin_family = AF_INET;
    value.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    value.sin_port = htons(endpoint.port);
    return value;
}

LocalSocket::IoResult ioResult(int result) {
    using State = LocalSocket::IoState;
    if (result > 0)
        return {State::progress, static_cast<std::size_t>(result)};
    if (result < 0 && retry(lastError()))
        return {State::again};
    return {State::closed};
}
}

std::string LocalEndpoint::label() const {
    return "127.0.0.1:" + std::to_string(port);
}

LocalEndpoint parseLocalEndpoint(std::string_view text) {
    const auto colon = text.find(':');
    const auto host = text.substr(0, colon);
    if (host != "127.0.0.1" && host != "localhost")
        throw std::runtime_error("MCP TCP only accepts 127.0.0.1 or localhost");
    if (colon == std::string_view::npos)
        return {};
    const auto port = text.substr(colon + 1);
    unsigned number = 0;
    const auto parsed = std::from_chars(port.data(), port.data() + port.size(), number);
    if (parsed.ec != std::errc{} || parsed.ptr != port.data() + port.size() || number == 0 || number > 65535)
        throw std::runtime_error("MCP TCP port must be between 1 and 65535");
    return {static_cast<std::uint16_t>(number)};
}

SocketRuntime::SocketRuntime() {
#ifdef _WIN32
    WSADATA data{};
    if (const auto result = WSAStartup(MAKEWORD(2, 2), &data))
        fail("WSAStartup", result);
#endif
}

SocketRuntime::~SocketRuntime() {
#ifdef _WIN32
    WSACleanup();
#endif
}

LocalSocket LocalSocket::create() {
#ifdef _WIN32
    const auto socket = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, nullptr, 0, WSA_FLAG_NO_HANDLE_INHERIT);
#else
    const auto socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
#endif
    if (socket == bad)
        fail("socket", lastError());
    return LocalSocket(static_cast<std::uintptr_t>(socket));
}

LocalSocket::~LocalSocket() { close(); }
LocalSocket::LocalSocket(LocalSocket&& other) noexcept : handle_(std::exchange(other.handle_, invalid)) {}
LocalSocket& LocalSocket::operator=(LocalSocket&& other) noexcept {
    if (this != &other) {
        close();
        handle_ = std::exchange(other.handle_, invalid);
    }
    return *this;
}
void LocalSocket::close() noexcept {
    if (*this)
        closeNative(static_cast<Native>(std::exchange(handle_, invalid)));
}

LocalSocket LocalSocket::listen(LocalEndpoint endpoint) {
    auto listener = create();
    const auto socket = static_cast<Native>(listener.handle_);
    option(socket, SOL_SOCKET, SO_REUSEADDR);
    const auto local = address(endpoint);
    if (::bind(socket, reinterpret_cast<const sockaddr*>(&local), sizeof(local)) != 0)
        fail("bind loopback listener", lastError());
    if (::listen(socket, SOMAXCONN) != 0)
        fail("listen", lastError());
    nonblocking(socket);
    return listener;
}

LocalSocket LocalSocket::connect(LocalEndpoint endpoint) {
    auto client = create();
    const auto socket = static_cast<Native>(client.handle_);
    nonblocking(socket);
    const auto local = address(endpoint);
    if (::connect(socket, reinterpret_cast<const sockaddr*>(&local), sizeof(local)) != 0) {
        const auto error = lastError();
#ifdef _WIN32
        if (!retry(error))
#else
        if (error != EINPROGRESS && !retry(error))
#endif
            return {};
        SocketWatch watch{&client, false, true};
        pollSockets(std::span(&watch, 1), 150);
        int status = 0;
#ifdef _WIN32
        int length = sizeof(status);
#else
        socklen_t length = sizeof(status);
#endif
        if (!watch.writable || watch.error || watch.hangup ||
            ::getsockopt(socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&status), &length) != 0 || status)
            return {};
    }
    option(socket, IPPROTO_TCP, TCP_NODELAY);
    return client;
}

LocalSocket LocalSocket::accept() const {
    const auto socket = ::accept(static_cast<Native>(handle_), nullptr, nullptr);
    if (socket == bad)
        return {};
    LocalSocket client(static_cast<std::uintptr_t>(socket));
    nonblocking(socket);
    option(socket, IPPROTO_TCP, TCP_NODELAY);
    return client;
}

LocalSocket::IoResult LocalSocket::receive(std::span<char> data) const {
    const auto size = static_cast<int>(std::min<std::size_t>(data.size(), 65536));
    return ioResult(static_cast<int>(::recv(static_cast<Native>(handle_), data.data(), size, 0)));
}

LocalSocket::IoResult LocalSocket::send(std::string_view data) const {
    const auto size = static_cast<int>(std::min<std::size_t>(data.size(), 65536));
    return ioResult(static_cast<int>(::send(static_cast<Native>(handle_), data.data(), size, sendFlags)));
}

void LocalSocket::finishSending() const {
#ifdef _WIN32
    ::shutdown(static_cast<Native>(handle_), SD_SEND);
#else
    ::shutdown(static_cast<Native>(handle_), SHUT_WR);
#endif
}

void pollSockets(std::span<SocketWatch> watches, int milliseconds) {
    std::vector<PollFd> descriptors;
    std::vector<std::size_t> indices;
    descriptors.reserve(watches.size());
    indices.reserve(watches.size());
    for (std::size_t i = 0; i < watches.size(); ++i) {
        auto& watch = watches[i];
        watch.readable = watch.writable = watch.hangup = watch.error = false;
        if (!watch.read && !watch.write)
            continue;
        indices.push_back(i);
        descriptors.push_back({static_cast<Native>(watch.socket->handle_),
            static_cast<short>((watch.read ? POLLIN : 0) | (watch.write ? POLLOUT : 0)), 0});
    }
#ifdef _WIN32
    const auto result = WSAPoll(descriptors.data(), static_cast<ULONG>(descriptors.size()), milliseconds);
#else
    const auto result = ::poll(descriptors.data(), descriptors.size(), milliseconds);
#endif
    if (result < 0 && !retry(lastError()))
        fail("poll sockets", lastError());
    for (std::size_t i = 0; i < descriptors.size(); ++i) {
        const auto events = result > 0 ? descriptors[i].revents : 0;
        auto& watch = watches[indices[i]];
        watch.readable = (events & POLLIN) != 0;
        watch.writable = (events & POLLOUT) != 0;
        watch.hangup = (events & POLLHUP) != 0;
        watch.error = (events & (POLLERR | POLLNVAL)) != 0;
    }
}
}
