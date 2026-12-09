#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace vsb {
inline constexpr std::size_t maxMcpLine = 1024u * 1024u;

struct LocalEndpoint {
    std::uint16_t port = 7777;
    std::string label() const;
};
LocalEndpoint parseLocalEndpoint(std::string_view text);

class SocketRuntime {
public:
    SocketRuntime();
    ~SocketRuntime();
    SocketRuntime(const SocketRuntime&) = delete;
    SocketRuntime& operator=(const SocketRuntime&) = delete;
};

struct SocketWatch;

class LocalSocket {
public:
    LocalSocket() = default;
    ~LocalSocket();
    LocalSocket(LocalSocket&& other) noexcept;
    LocalSocket& operator=(LocalSocket&& other) noexcept;
    explicit operator bool() const { return handle_ != invalid; }

    static LocalSocket listen(LocalEndpoint endpoint);
    static LocalSocket connect(LocalEndpoint endpoint);
    LocalSocket accept() const;

    enum class IoState { progress, again, closed };
    struct IoResult { IoState state; std::size_t bytes = 0; };
    IoResult receive(std::span<char> data) const;
    IoResult send(std::string_view data) const;
    void finishSending() const;

private:
    static constexpr auto invalid = ~std::uintptr_t{0};
    explicit LocalSocket(std::uintptr_t handle) : handle_(handle) {}
    static LocalSocket create();
    void close() noexcept;
    std::uintptr_t handle_ = invalid;
    friend void pollSockets(std::span<SocketWatch> watches, int milliseconds);
};

struct SocketWatch {
    const LocalSocket* socket;
    bool read;
    bool write;
    bool readable = false;
    bool writable = false;
    bool hangup = false;
    bool error = false;
};
void pollSockets(std::span<SocketWatch> watches, int milliseconds);
}
