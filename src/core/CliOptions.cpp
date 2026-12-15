#include "core/CliOptions.hpp"
#include "core/PathText.hpp"
#include <charconv>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace vsb {
namespace {
std::array<float, 6> cameraValues(std::string_view input) {
    std::array<float, 6> result{};
    for (std::size_t i = 0; i < result.size(); ++i) {
        const auto separator = input.find_first_of(i == 2 ? ",:" : ",");
        const auto value = input.substr(0, separator);
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result[i]);
        if (value.empty() || parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
            !std::isfinite(result[i]) || (separator == std::string_view::npos) != (i + 1 == result.size()))
            throw std::runtime_error("Expected --camera x,y,z:tx,ty,tz");
        if (separator != std::string_view::npos)
            input.remove_prefix(separator + 1);
    }
    return result;
}

std::uint32_t positive(std::string_view text, std::string_view flag, std::uint32_t max) {
    std::uint32_t number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error != std::errc{} || end != text.data() + text.size() || number == 0 || number > max)
        throw std::runtime_error("Invalid value for " + std::string(flag));
    return number;
}

std::filesystem::path outputIdentity(const std::filesystem::path& path) {
    namespace fs = std::filesystem;
    auto ancestor = fs::absolute(path);
    fs::path suffix;
    while (!fs::exists(ancestor) && ancestor != ancestor.root_path()) {
        if (!ancestor.filename().empty())
            suffix = suffix.empty() ? ancestor.filename() : ancestor.filename() / suffix;
        ancestor = ancestor.parent_path();
    }
    const auto base = fs::exists(ancestor) ? fs::canonical(ancestor) : ancestor;
    return (suffix.empty() ? base : base / suffix).lexically_normal();
}
}

void parseCli(int argc, char** argv, CliOptions& options) {
    for (int index = 1; index < argc; ++index) {
        const std::string_view flag = argv[index];
        options.mcp |= flag == "--mcp";
        options.quiet |= flag == "--quiet" || flag == "--mcp" || flag == "--mcp-attach";
    }
    for (int index = 1; index < argc; ++index) {
        const std::string_view flag = argv[index];
        const auto value = [&]() -> std::string_view {
            if (++index >= argc || std::string_view(argv[index]).empty() ||
                std::string_view(argv[index]).starts_with("--"))
                throw std::runtime_error("Missing value for " + std::string(flag));
            return argv[index];
        };
        const auto endpoint = [&] {
            if (index + 1 < argc && !std::string_view(argv[index + 1]).starts_with("--"))
                return parseLocalEndpoint(argv[++index]);
            return LocalEndpoint{};
        };
        if (flag == "--headless")
            options.headless = true;
        else if (flag == "--ui=rmlui")
            continue; // Compatibility alias for the only windowed editor.
        else if (flag == "--ui" || flag.starts_with("--ui="))
            throw std::runtime_error("Unsupported UI backend. Omit --ui to use RmlUi or specify --ui=rmlui.");
        else if (flag == "--mcp") {
            options.mcp = true;
            options.quiet = true;
        }
        else if (flag == "--listen")
            options.listen = endpoint();
        else if (flag == "--mcp-attach")
            options.attach = endpoint();
        else if (flag == "--fallback-headless")
            options.fallbackHeadless = true;
        else if (flag == "--quiet")
            options.quiet = true;
        else if (flag == "--no-hot-reload")
            options.hotReload = false;
        else if (flag == "--run")
            options.experiment = pathFromText(value());
        else if (flag == "--project")
            options.project = pathFromText(value());
        else if (flag == "--create-project")
            options.createProject = pathFromText(value());
        else if (flag == "--config-dir")
            options.configDir = pathFromText(value());
        else if (flag == "--telemetry-dir")
            options.telemetryDir = pathFromText(value());
        else if (flag == "--name")
            options.projectName = value();
        else if (flag == "--template") {
            const auto id = value();
            const auto entry = std::ranges::find(projectTemplates, id, &TemplateInfo::id);
            if (entry == projectTemplates.end())
                throw std::runtime_error("Unknown project template: " + std::string(id));
            options.projectTemplate = entry->type;
        }
        else if (flag == "--camera")
            options.camera = cameraValues(value());
        else if (flag == "--frames")
            options.frames = positive(value(), flag, std::numeric_limits<std::uint32_t>::max());
        else if (flag == "--width") {
            options.width = positive(value(), flag, std::numeric_limits<int>::max() / 4);
            options.widthSpecified = true;
        } else if (flag == "--height") {
            options.height = positive(value(), flag, std::numeric_limits<int>::max());
            options.heightSpecified = true;
        }
        else if (flag == "--model-dtype") {
            const auto type = value();
            if (type != "fp32" && type != "fp16") throw std::runtime_error("Expected fp32 or fp16");
            options.modelDtype = type == "fp16" ? 2u : 1u;
        }
        else if (flag == "--save-model")
            options.saveModel = pathFromText(value());
        else if (flag == "--out")
            options.output = pathFromText(value());
        else if (flag == "--report")
            options.report = pathFromText(value());
        else
            throw std::runtime_error("Unknown option: " + std::string(flag));
    }

    if (static_cast<int>(options.mcp) + static_cast<int>(options.listen.has_value()) +
        static_cast<int>(options.attach.has_value()) > 1)
        throw std::runtime_error("--mcp, --listen and --mcp-attach are mutually exclusive");
    if (options.fallbackHeadless && !options.attach)
        throw std::runtime_error("--fallback-headless requires --mcp-attach");
    if (options.modelDtype && options.saveModel.empty()) throw std::runtime_error("--model-dtype requires --save-model");
    if (!options.saveModel.empty() && (!options.headless || options.experiment.empty() || options.mcp ||
        options.listen || options.attach || options.saveModel.extension() != ".vsbnn"))
        throw std::runtime_error("--save-model requires --headless --run and a .vsbnn destination");
    if (options.headless && options.frames == 0)
        options.frames = 1;
    if (!options.headless && !options.output.empty())
        throw std::runtime_error("--out requires --headless");
    if (!options.project.empty() && !options.experiment.empty())
        throw std::runtime_error("Choose either --project or --run.");
    if (options.createProject.empty() && (!options.projectName.empty() || options.projectTemplate))
        throw std::runtime_error("--name and --template require --create-project.");
    if (!options.createProject.empty() && (options.projectName.empty() || !options.project.empty() ||
        !options.experiment.empty() || options.mcp || options.attach || options.listen))
        throw std::runtime_error("--create-project requires --name and cannot be combined with rendering or MCP modes.");
    if (options.camera && options.experiment.empty() && options.project.empty())
        throw std::runtime_error("--camera requires --run or --project.");
    if (!options.output.empty() && !options.report.empty() &&
        outputIdentity(options.output) == outputIdentity(options.report)) {
        options.report.clear();
        throw std::runtime_error("--out and --report must name different files");
    }
}
}
