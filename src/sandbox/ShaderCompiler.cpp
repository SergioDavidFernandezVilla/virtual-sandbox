#include "sandbox/ShaderCompiler.hpp"
#include "core/Telemetry.hpp"
#include <SDL3/SDL.h>
#include <charconv>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <regex>
#include <sstream>

namespace vsb {
namespace {
std::string compilerPath(const char* tool) {
    const auto* sdk = SDL_getenv("VULKAN_SDK");
#ifdef _WIN32
    const std::string executable = std::string(tool) + ".exe";
    const std::string bin = "Bin";
#else
    const std::string executable = tool;
    const std::string bin = "bin";
#endif
    if (sdk && *sdk) {
        const auto path = shaderPathFromUtf8(sdk) / bin / executable;
        if (std::filesystem::is_regular_file(path))
            return displayPath(path);
    }
    return executable;
}

ShaderError compilerError(const std::filesystem::path& shader, const std::string& output) {
    static const std::regex gcc(R"(^(.+?):([0-9]+):(?:[0-9]+:)?[ \t]*(?:fatal )?error:[ \t]*(.*)$)");
    static const std::regex legacy(R"(^(.+)\(([0-9]+)(?:,[0-9]+)?\):[ \t]*(error.*)$)");
    static const std::regex location(R"(^[ \t]*--> (.+):([0-9]+):[0-9]+.*$)");
    static const std::regex caret(R"(^[ \t]*\|[ \t]*[~^ -]+[ \t]+(.+)$)");
    std::istringstream lines(output);
    ShaderError result{displayPath(shader), 0, "Shader compiler returned no diagnostics"};
    std::string first, headline, line;
    const auto setLocation = [&result](const std::smatch& match) {
        result.file = displayPath(shaderPathFromUtf8(match[1].str()));
        const auto digits = match[2].str();
        std::from_chars(digits.data(), digits.data() + digits.size(), result.line);
    };
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (first.empty())
            first = line;
        std::smatch match;
        if (std::regex_match(line, match, gcc) || std::regex_match(line, match, legacy)) {
            setLocation(match);
            result.message = match[3].str();
            return result;
        }
        if (line.starts_with("error[") || line.starts_with("error:")) {
            if (result.line)
                break;
            headline = line;
        } else if (!headline.empty() && std::regex_match(line, match, location)) {
            setLocation(match);
        } else if (result.line && std::regex_match(line, match, caret)) {
            result.message = match[1].str();
            return result;
        }
    }
    if (!headline.empty())
        result.message = headline;
    else if (!first.empty())
        result.message = first;
    return result;
}

std::optional<ShaderError> runCompiler(const std::filesystem::path& shader, const std::vector<std::string>& arguments,
                                       std::string& warnings) {
    std::vector<const char*> argv;
    for (const auto& argument : arguments)
        argv.push_back(argument.c_str());
    argv.push_back(nullptr);

    const auto props = SDL_CreateProperties();
    const auto dropProps = [props](void*) { SDL_DestroyProperties(props); };
    const std::unique_ptr<void, decltype(dropProps)> scope(props ? &argv : nullptr, dropProps);
    if (!props ||
        !SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data()) ||
        !SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP) ||
        !SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true))
        throw ExperimentError({displayPath(shader), 0, SDL_GetError()});

    std::unique_ptr<SDL_Process, decltype(&SDL_DestroyProcess)> process(
        SDL_CreateProcessWithProperties(props), SDL_DestroyProcess);
    if (!process)
        throw ExperimentError({displayPath(shader), 0, "Cannot start " + arguments.front() + ": " + SDL_GetError()});

    std::size_t length = 0;
    int result = -1;
    std::unique_ptr<void, decltype(&SDL_free)> output(SDL_ReadProcess(process.get(), &length, &result), SDL_free);
    if (!output)
        throw ExperimentError({displayPath(shader), 0, "Cannot read compiler result: " + std::string(SDL_GetError())});
    if (result != 0) {
        const std::string_view detail(static_cast<const char*>(output.get()), length);
        auto error = compilerError(shader, std::string(detail));
        error.code = "shader_compile";
        error.detail = detail.substr(0, 8192);
        return error;
    }
    // Preserve successful compiler diagnostics with the cached binary, including source locations.
    const std::string_view detail(static_cast<const char*>(output.get()), length);
    if (detail.find("warning") != std::string_view::npos || detail.find("Warning") != std::string_view::npos)
        warnings = detail.substr(0, 8192);
    return {};
}
}

ShaderCompiler::ShaderCompiler(const CompiledShaders* previous, const ShaderPaths& changed, Telemetry* telemetry)
    : previous_(previous), telemetry_(telemetry) {
    if (previous_) {
        for (const auto& path : changed) {
            const auto dependents = previous_->dependents.find(path);
            if (dependents == previous_->dependents.end()) {
                previous_ = nullptr;
                break;
            }
            dirty_.insert(dependents->second.begin(), dependents->second.end());
        }
    }
}

namespace {
std::filesystem::path makeCacheDirectory() {
    const auto root = std::filesystem::temp_directory_path();
    std::random_device random;
    for (int attempt = 0; attempt < 8; ++attempt) {
        auto path = root / ("vsb-shaders-" + std::to_string(random()) + "-" + std::to_string(random()));
        if (std::filesystem::create_directory(path))
            return path;
    }
    throw std::runtime_error("Cannot create temporary shader cache");
}
}

ShaderCompiler::~ShaderCompiler() {
    std::error_code error;
    if (!directory_.empty())
        std::filesystem::remove_all(directory_, error);
}

const ShaderBinary& ShaderCompiler::remember(const ShaderKey& key, std::shared_ptr<const ShaderBinary> binary) {
    for (const auto& path : binary->dependencies)
        compiled_.dependents[path].insert(key);
    return *compiled_.binaries.emplace(key, std::move(binary)).first->second;
}

const ShaderBinary& ShaderCompiler::compile(const std::filesystem::path& source, ShaderStage stage) {
    const auto shader = shaderDependencyPath(source);
    const ShaderKey key{shader, stage};
    if (const auto found = compiled_.binaries.find(key); found != compiled_.binaries.end())
        return *found->second;
    if (previous_ && !dirty_.contains(key)) {
        const auto found = previous_->binaries.find(key);
        if (found != previous_->binaries.end())
            return remember(key, found->second);
    }
    const auto name = displayPath(shader.filename());
    const TelemetrySpan compileTime(telemetry_, "shader_compile", name);
    if (!std::filesystem::is_regular_file(shader))
        throw ExperimentError({displayPath(shader), 0, "Shader file does not exist"});
    if (directory_.empty())
        directory_ = makeCacheDirectory();
    const auto output = directory_ / (std::to_string(compiled_.binaries.size()) + ".spv");
    auto depfile = output;
    depfile.replace_extension(".d");
    const bool slang = shader.extension() == ".slang";
    const char* stageName = stage == ShaderStage::vertex ? "vertex" :
                            stage == ShaderStage::fragment ? "fragment" : "compute";
    const char* slangEntry = stage == ShaderStage::vertex ? "vertexMain" :
                             stage == ShaderStage::fragment ? "fragmentMain" : "computeMain";

    std::vector<std::string> arguments{compilerPath(slang ? "slangc" : "glslc"),
                                       displayPath(std::filesystem::absolute(shader))};
    if (slang)
        arguments.insert(arguments.end(), {"-target", "spirv", "-profile", "spirv_1_5",
            "-emit-spirv-directly", "-entry", slangEntry, "-stage", stageName,
            "-fvk-use-entrypoint-name", "-matrix-layout-column-major", "-depfile", displayPath(depfile)});
    else
        arguments.insert(arguments.end(), {"--target-env=vulkan1.3", "--target-spv=spv1.5",
            std::string("-fshader-stage=") + stageName, "-MD", "-MF", displayPath(depfile), "-MT", "vsb"});
    if (surfaceHalf) arguments.push_back("-DNATIVE_HALF");
    if (surfaceMask) arguments.push_back("-DSELECTION");
    arguments.insert(arguments.end(), {"-o", displayPath(output)});
    ShaderBinary binary;
    const auto error = runCompiler(shader, arguments, binary.warnings);
    std::ifstream deps(depfile, std::ios::binary);
    const std::string contents{std::istreambuf_iterator<char>(deps), {}};
    const auto paths = parseShaderDepfile(contents, slang ? DepfileSyntax::make : DepfileSyntax::glslc);
    ShaderPaths dependencies{shader};
    for (const auto& path : paths)
        dependencies.insert(shaderDependencyPath(shaderPathFromUtf8(path)));
    discovered_.insert(dependencies.begin(), dependencies.end());
    if (error) {
        if (error->line && !error->file.empty())
            discovered_.insert(shaderDependencyPath(shaderPathFromUtf8(error->file)));
        throw ExperimentError(*error);
    }
    if (paths.empty())
        throw ExperimentError({displayPath(shader), 0, "Compiler did not produce shader dependency information"});

    std::ifstream file(output, std::ios::binary | std::ios::ate);
    const auto bytes = static_cast<std::streamoff>(file.tellg());
    if (bytes < 20 || bytes % 4 != 0)
        throw ExperimentError({displayPath(shader), 0, "Compiler produced an invalid SPIR-V file"});
    binary.entry = slang ? slangEntry : "main";
    binary.stage = stage;
    binary.source = shader;
    binary.dependencies = std::move(dependencies);
    binary.words.resize(static_cast<std::size_t>(bytes / 4));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(binary.words.data()), bytes))
        throw ExperimentError({displayPath(shader), 0, "Cannot read SPIR-V output"});
    return remember(key, std::make_shared<ShaderBinary>(std::move(binary)));
}
}
