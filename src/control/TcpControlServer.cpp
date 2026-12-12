#include "control/TcpBridge.hpp"
#include "control/ControlQueue.hpp"
#include "control/McpHandler.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <thread>

namespace vsb {
namespace {
constexpr std::size_t maxClients = 64;
constexpr std::size_t chunkSize = 8192;
constexpr int pollMs = 40;
std::atomic<bool> interrupted{false};
static_assert(std::atomic<bool>::is_always_lock_free);

void stopListener(int) {
    interrupted.store(true, std::memory_order_relaxed);
}

struct ShutdownSignals {
    using Handler = void (*)(int);
    Handler interrupt = std::signal(SIGINT, stopListener);
    Handler terminate = std::signal(SIGTERM, stopListener);
#ifdef _WIN32
    Handler consoleBreak = std::signal(SIGBREAK, stopListener);
#endif

    ShutdownSignals() { interrupted.store(false, std::memory_order_relaxed); }
    ~ShutdownSignals() {
        if (interrupt != SIG_ERR)
            std::signal(SIGINT, interrupt);
        if (terminate != SIG_ERR)
            std::signal(SIGTERM, terminate);
#ifdef _WIN32
        if (consoleBreak != SIG_ERR)
            std::signal(SIGBREAK, consoleBreak);
#endif
    }
};

struct Client {
    Client(LocalSocket connection, ControlQueue& queue)
        : socket(std::move(connection)), handler(std::make_unique<McpHandler>(queue)) {}
    LocalSocket socket;
    std::unique_ptr<McpHandler> handler;
    std::string input;
    std::string output;
    std::size_t written = 0;
    std::optional<McpReply> reply;
    bool eof = false;
    bool dead = false;

    bool idle() const { return !reply && output.empty(); }
    bool bufferedLine() const { return input.find('\n') != std::string::npos; }
};

void receive(Client& client) {
    std::array<char, chunkSize> bytes{};
    const auto result = client.socket.receive(bytes);
    if (result.state == LocalSocket::IoState::closed)
        client.eof = true;
    if (result.state == LocalSocket::IoState::progress) {
        client.input.append(bytes.data(), result.bytes);
        const auto end = client.input.find('\n');
        if (client.input.size() > maxMcpLine && (end == std::string::npos || end > maxMcpLine))
            client.dead = true;
    }
}

void send(Client& client) {
    const auto result = client.socket.send(std::string_view(client.output).substr(client.written));
    if (result.state == LocalSocket::IoState::closed)
        client.dead = true;
    if (result.state == LocalSocket::IoState::progress) {
        client.written += result.bytes;
        if (client.written == client.output.size()) {
            client.output.clear();
            client.written = 0;
        }
    }
}
}

struct TcpControlServer::Impl {
    Impl(ControlQueue& queue, LocalEndpoint endpoint)
        : queue(queue), label(endpoint.label()), listener(LocalSocket::listen(endpoint)),
          worker([this](std::stop_token stop) { run(stop); }) {}

    ~Impl() { worker.request_stop(); }

    ControlQueue& queue;
    std::string label;
    SocketRuntime runtime;
    LocalSocket listener;
    ShutdownSignals signals;
    mutable std::mutex statusMutex;
    std::string lastTool;
    std::string error;
    std::atomic<std::size_t> count{0};
    std::jthread worker;

    void dispatch(Client& client) {
        if (client.idle()) {
            const auto end = client.input.find('\n');
            if (end != std::string::npos) {
                if (end > maxMcpLine) {
                    client.dead = true;
                    return;
                }
                client.reply.emplace(client.handler->handle_line(std::string_view(client.input).substr(0, end)));
                client.input.erase(0, end + 1);
                if (!client.reply->tool.empty()) {
                    const std::scoped_lock lock(statusMutex);
                    lastTool = client.reply->tool;
                }
            }
        }
        if (client.reply && client.reply->ready()) {
            client.output = client.reply->finish();
            client.reply.reset();
            if (client.output.size() > maxMcpLine)
                client.dead = true;
            else if (!client.output.empty())
                client.output.push_back('\n');
        }
        if (client.eof && client.idle() && !client.bufferedLine())
            client.dead = true;
    }

    void run(std::stop_token stop) noexcept {
        try {
            std::vector<Client> clients;
            std::vector<SocketWatch> watches;
            while (!stop.stop_requested() && !queue.stopped()) {
                if (interrupted.load(std::memory_order_relaxed)) {
                    queue.stop();
                    break;
                }

                bool immediate = false;
                watches.clear();
                watches.push_back({&listener, true, false});
                for (auto& client : clients) {
                    dispatch(client);
                    immediate |= client.dead || (client.idle() && client.bufferedLine());
                    watches.push_back({&client.socket, !client.dead && !client.eof && client.idle(),
                                       !client.dead && !client.output.empty()});
                }

                pollSockets(watches, immediate ? 0 : pollMs);
                if (watches.front().error || watches.front().hangup)
                    throw std::runtime_error("MCP listener socket closed");
                for (std::size_t i = 0; i < clients.size(); ++i) {
                    auto& client = clients[i];
                    const auto& watch = watches[i + 1];
                    if (client.dead || watch.error) {
                        client.dead = true;
                        continue;
                    }
                    if (!client.eof && client.idle() && (watch.readable || watch.hangup))
                        receive(client);
                    if (!client.output.empty() && (watch.writable || watch.hangup))
                        send(client);
                }
                const bool accepting = watches.front().readable;
                std::erase_if(clients, [](const Client& client) { return client.dead; });
                if (accepting) {
                    for (int i = 0; i < 16; ++i) {
                        auto socket = listener.accept();
                        if (!socket)
                            break;
                        if (clients.size() < maxClients)
                            clients.emplace_back(std::move(socket), queue);
                    }
                }
                count.store(clients.size(), std::memory_order_relaxed);
            }
        } catch (const std::exception& failure) {
            std::fprintf(stderr, "[vsb] MCP listener: %s\n", failure.what());
            {
                const std::scoped_lock lock(statusMutex);
                error = failure.what();
                count.store(0, std::memory_order_relaxed);
            }
            queue.stop();
        }
        count.store(0, std::memory_order_relaxed);
    }
};

TcpControlServer::TcpControlServer(ControlQueue& queue, LocalEndpoint endpoint)
    : impl_(std::make_unique<Impl>(queue, endpoint)) {}
TcpControlServer::~TcpControlServer() = default;

TcpStatus TcpControlServer::status() const {
    const std::scoped_lock lock(impl_->statusMutex);
    return {impl_->label, impl_->count.load(std::memory_order_relaxed), impl_->lastTool, impl_->error};
}
}
