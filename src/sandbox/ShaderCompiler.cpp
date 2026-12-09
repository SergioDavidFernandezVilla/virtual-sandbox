#include "sandbox/ShaderCompiler.hpp"
#include <SDL3/SDL.h>
#include <charconv>
#include <fstream>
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

void runCompiler(const std::filesystem::path& shader, const std::vector<std::string>& arguments) {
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
    if (result != 0)
        throw ExperimentError(compilerError(shader, {static_cast<const char*>(output.get()), length}));
}
}

ShaderCompiler::ShaderCompiler() {
    const auto root = std::filesystem::temp_directory_path();
    std::random_device random;
    for (int attempt = 0; attempt < 8; ++attempt) {
        auto path = root / ("vsb-shaders-" + std::to_string(random()) + "-" + std::to_string(random()));
        if (std::filesystem::create_directory(path)) {
            directory_ = std::move(path);
            return;
        }
    }
    throw std::runtime_error("Cannot create temporary shader cache");
}

ShaderCompiler::~ShaderCompiler() {
    std::error_code error;
    std::filesystem::remove_all(directory_, error);
}

const ShaderBinary& ShaderCompiler::compile(const std::filesystem::path& shader, ShaderStage stage) {
    const auto key = std::pair{shader, stage};
    if (const auto found = binaries_.find(key); found != binaries_.end())
        return found->second;
    if (!std::filesystem::is_regular_file(shader))
        throw ExperimentError({displayPath(shader), 0, "Shader file does not exist"});
    const auto output = directory_ / (std::to_string(binaries_.size()) + ".spv");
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
            "-fvk-use-entrypoint-name", "-matrix-layout-column-major"});
    else
        arguments.insert(arguments.end(), {"--target-env=vulkan1.3", "--target-spv=spv1.5",
                                            std::string("-fshader-stage=") + stageName});
    arguments.insert(arguments.end(), {"-o", displayPath(output)});
    runCompiler(shader, arguments);

    std::ifstream file(output, std::ios::binary | std::ios::ate);
    const auto bytes = static_cast<std::streamoff>(file.tellg());
    if (bytes < 20 || bytes % 4 != 0)
        throw ExperimentError({displayPath(shader), 0, "Compiler produced an invalid SPIR-V file"});
    ShaderBinary binary;
    binary.entry = slang ? slangEntry : "main";
    binary.stage = stage;
    binary.source = shader;
    binary.words.resize(static_cast<std::size_t>(bytes / 4));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(binary.words.data()), bytes))
        throw ExperimentError({displayPath(shader), 0, "Cannot read SPIR-V output"});
    return binaries_.emplace(key, std::move(binary)).first->second;
}
}
