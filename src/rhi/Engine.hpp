#pragma once
#include "core/CliOptions.hpp"
#include "editor/ProjectManager.hpp"

namespace vsb {
struct Report;
class ControlQueue;
class TcpControlServer;
struct TcpStatus;
class Engine {
public:
    Engine(const CliOptions& options, Report& report, std::optional<Project> project)
        : options_(options), report_(report), project_(std::move(project)) {}
    void run(ControlQueue* control = nullptr, const TcpControlServer* listener = nullptr,
             const TcpStatus* listenerStartupError = nullptr);

private:
    const CliOptions& options_;
    Report& report_;
    std::optional<Project> project_;
};
}
