#pragma once
#include "core/Report.hpp"
#include "core/Camera.hpp"
#include "core/ParamValue.hpp"
#include "sandbox/RenderGraph.hpp"
#include <array>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <variant>

namespace vsb {
class ExperimentError : public std::runtime_error {
public:
    explicit ExperimentError(ShaderError diagnostic)
        : std::runtime_error(diagnostic.message), detail(std::move(diagnostic)) {}
    ShaderError detail;
};

struct ResourceSpec {
    std::string format;
    double scale = 1;
    std::uint32_t line = 0;
    bool pingPong = false;
};

struct BufferSpec {
    std::uint32_t count = 0;
    std::uint32_t stride = 0;
    bool zero = true;
    std::uint32_t line = 0;
    std::filesystem::path initFile;
};

struct TextureSpec {
    std::filesystem::path path;
    std::optional<bool> srgb;
    bool mipmaps = true;
    bool linear = true;
    std::optional<bool> repeat;
    std::optional<bool> fullPrecision;
    std::uint32_t line = 0;
};

enum class CullMode { back, front, none };

struct SceneDocument;

struct GraphicsSpec {
    std::filesystem::path vertex;
    std::filesystem::path fragment;
    std::string mesh;
    bool sceneSource = false;
    bool depth = true;
    CullMode cull = CullMode::back;
    std::optional<std::array<float, 4>> clear;
};

struct PassSpec {
    std::string name;
    std::filesystem::path shader;
    std::optional<GraphicsSpec> graphics;
    bool render2D = false;
    bool once = false;
    std::variant<std::monostate, std::string, std::array<std::uint32_t, 3>> dispatch;
    std::optional<std::array<std::uint32_t, 3>> workgroup;
    std::vector<std::string> inputs;
    std::vector<std::string> outputs;
    std::vector<std::string> sampled;
    std::vector<std::string> after;
    std::map<std::string, ParamValue> params;
    std::uint32_t line = 0;
};

struct Manifest {
    std::filesystem::path path;
    std::string name;
    std::array<std::uint32_t, 2> resolution{};
    CameraConfig camera;
    std::map<std::string, ResourceSpec> resources;
    std::map<std::string, BufferSpec> buffers;
    std::map<std::string, TextureSpec> textures;
    std::map<std::string, std::filesystem::path> meshes;
    std::vector<PassSpec> passes;
    rg::Graph graph;
};

inline std::string depthResource(const PassSpec& pass) { return "@depth:" + pass.name; }
inline std::string instanceResource(const PassSpec& pass) { return "@instances:" + pass.name; }
std::string displayPath(const std::filesystem::path& path);
std::filesystem::path shaderPathFromUtf8(std::string_view text);
Manifest readManifest(const std::filesystem::path& path, const SceneDocument* scene = nullptr);
}
