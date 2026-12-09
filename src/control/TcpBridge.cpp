#include "control/TcpBridge.hpp"
#include "control/McpHandler.hpp"
#include "control/StdioTransport.hpp"
#include <array>
#include <chrono>
#include <cstdio>

namespace vsb {
namespace {
constexpr int pollMs = 50;

bool sendLine(const LocalSocket& socket, std::string line, std::stop_token stop) {
    line.push_back('\n');
    std::string_view pending(line);
    while (!pending.empty() && !stop.stop_requested()) {
        const auto result = socket.send(pending);
        if (result.state == LocalSocket::IoState::closed)
            return false;
        if (result.state == LocalSocket::IoState::progress) {
            pending.remove_prefix(result.bytes);
            continue;
        }
        SocketWatch watch{&socket, false, true};
        pollSockets(std::span(&watch, 1), pollMs);
        if (watch.error || watch.hangup)
            return false;
    }
    return pending.empty();
}

void forwardInput(const LocalSocket& socket, StdioTransport& transport, std::stop_token stop) {
    try {
        while (auto line = transport.readLine(stop)) {
            if (!sendLine(socket, std::move(*line), stop))
                break;
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "[vsb] MCP attach input: %s\n", error.what());
    }
    // Keep reading replies to already submitted requests after stdin reaches EOF.
    socket.finishSending();
}

void forwardReplies(const LocalSocket& socket, const StdioTransport& transport) {
    std::array<char, 8192> bytes{};
    std::string input;
    while (true) {
        SocketWatch watch{&socket, true, false};
        pollSockets(std::span(&watch, 1), pollMs);
        if (watch.error)
            return;
        if (!watch.readable && !watch.hangup)
            continue;
        const auto result = socket.receive(bytes);
        if (result.state == LocalSocket::IoState::closed)
            return;
        if (result.state != LocalSocket::IoState::progress)
            continue;

        input.append(bytes.data(), result.bytes);
        for (auto end = input.find('\n'); end != std::string::npos; end = input.find('\n')) {
            const auto line = std::string_view(input).substr(0, end);
            if (line.size() > maxMcpLine || !isMcpResponse(line))
                throw std::runtime_error("Invalid JSON-RPC response from local listener");
            if (!transport.writeLine(line, {}))
                return;
            input.erase(0, end + 1);
        }
        if (input.size() > maxMcpLine)
            throw std::runtime_error("MCP response exceeded the line limit");
    }
}
}

bool run_mcp_attach(LocalEndpoint endpoint) {
    SocketRuntime runtime;
    LocalSocket socket;
    for (int attempt = 0; attempt < 3 && !socket; ++attempt) {
        if (attempt != 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        socket = LocalSocket::connect(endpoint);
    }
    if (!socket)
        return false;

    StdioTransport transport;
    std::jthread input([&](std::stop_token stop) { forwardInput(socket, transport, stop); });
    const auto stopInput = [&] {
        input.request_stop();
        transport.cancel(input);
    };
    try {
        forwardReplies(socket, transport);
    } catch (...) {
        stopInput();
        throw;
    }
    stopInput();
    return true;
}
}
