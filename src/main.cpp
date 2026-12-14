#include "control/McpServer.hpp"
#include "control/TcpBridge.hpp"
#include "core/CliOptions.hpp"
#include "core/Report.hpp"
#include "core/Telemetry.hpp"
#include "editor/ProjectPaths.hpp"
#include "rhi/Engine.hpp"
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
void rememberProject(const vsb::CliOptions& options, const vsb::Project& project, vsb::Report& report) {
    try {
        vsb::ProjectManager(options.configDir).remember(project);
    } catch (const std::exception& error) {
        report.logs.push(vsb::LogLevel::warning, error.what());
        if (!options.quiet)
            std::cerr << "[vsb] recent projects: " << error.what() << '\n';
    }
}

int run(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << "virtualSandbox [--headless] [--ui=rmlui] [--frames N] [--width W] [--height H]\n"
                     "               [--out PATH.png] [--report PATH.json] [--quiet]\n"
                     "               [--run EXPERIMENT.toml] [--no-hot-reload] [--camera x,y,z:tx,ty,tz]\n"
                     "               [--project DIR] [--config-dir DIR] [--telemetry-dir DIR]\n"
                     "               [--mcp | --listen [host:port] | --mcp-attach [host:port] [--fallback-headless]]\n"
                     "RmlUi is the default windowed editor. --ui=rmlui is optional. Other UI values are rejected.\n"
                     "virtualSandbox --create-project DIR --name NAME [--template blank_compute|sdf_lab|gpu_sim|scene_3d|ecs_scene]\n";
        return 0;
    }

    vsb::CliOptions options;
    vsb::Report report;
    std::unique_ptr<vsb::Telemetry> telemetry;
    bool engineFailed = false;
    try {
        vsb::parseCli(argc, argv, options);
        if (options.attach) {
            if (vsb::run_mcp_attach(*options.attach))
                return 0;
            if (!options.fallbackHeadless) {
                std::cerr << "[vsb] no listener at " << options.attach->label() << '\n';
                return 1;
            }
            std::cerr << "[vsb] no listener at " << options.attach->label()
                      << ", falling back to --mcp --headless\n";
            options.mcp = true;
            options.headless = true;
        }
        report.headless = options.headless;
        if (!report.width)
            report.width = options.width;
        if (!report.height)
            report.height = options.height;
        std::optional<vsb::Project> project;
        if (!options.headless || !options.project.empty() || !options.createProject.empty())
            options.configDir = vsb::editorConfigDir(options.configDir);
        if (!options.createProject.empty()) {
            const auto created = vsb::ProjectManager::create(options.createProject, options.projectName,
                options.projectTemplate.value_or(vsb::ProjectTemplate::blank_compute));
            rememberProject(options, created, report);
            return 0;
        }
        if (options.headless && !options.project.empty()) {
            project = vsb::ProjectManager::open(options.project);
            options.experiment = project->defaultExperiment;
            rememberProject(options, *project, report);
        }
        if (!options.telemetryDir.empty()) {
            telemetry = std::make_unique<vsb::Telemetry>(options.telemetryDir);
            report.telemetry = telemetry.get();
        }
        vsb::Engine engine(options, report, std::move(project));
        if (options.listen) {
            vsb::ControlQueue control(report.telemetry);
            std::unique_ptr<vsb::TcpControlServer> listener;
            vsb::TcpStatus startupError;
            try {
                listener = std::make_unique<vsb::TcpControlServer>(control, *options.listen);
            } catch (const std::exception& error) {
                startupError.endpoint = options.listen->label();
                startupError.error = error.what();
                const auto message = "MCP " + startupError.endpoint + ": " + startupError.error;
                if (options.headless)
                    throw std::runtime_error(message);
                report.logs.push(vsb::LogLevel::error, message);
            }
            if (listener)
                engine.run(&control, listener.get());
            else
                engine.run(nullptr, nullptr, &startupError);
        } else if (options.mcp) {
            vsb::ControlQueue control(report.telemetry);
            const vsb::McpServer server(control);
            engine.run(&control);
        } else {
            engine.run();
        }
    } catch (const std::exception& error) {
        engineFailed = true;
        report.headless = options.headless;
        if (!report.width)
            report.width = options.width;
        if (!report.height)
            report.height = options.height;
        if (report.shaderErrors.empty())
            report.fail(error.what());
    }

    if (!options.report.empty()) {
        try {
            report.write(options.report);
        } catch (const std::exception& error) {
            std::cerr << "Cannot write report " << options.report << ": " << error.what() << '\n';
            return 1;
        }
    }
    report.printSummary(options.quiet);
    if (options.mcp)
        return !engineFailed && report.validationErrors().empty() ? 0 : 1;
    return report.ok() ? 0 : 1;
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        const auto utf8 = std::filesystem::path(argv[i]).u8string();
        args.emplace_back(utf8.begin(), utf8.end());
    }
    std::vector<char*> pointers;
    pointers.reserve(args.size());
    for (auto& arg : args)
        pointers.push_back(arg.data());
    return run(argc, pointers.data());
}
#else
int main(int argc, char** argv) { return run(argc, argv); }
#endif
