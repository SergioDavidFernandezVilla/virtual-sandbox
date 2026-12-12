#include "TestDirectory.hpp"
#include "sandbox/Manifest.hpp"
#include <iostream>

using namespace vsb;
using test::check;

int main() {
    try {
        const test::TestDirectory temporary("vsb manifest");
        const auto file = temporary.path / "pipeline.toml";
        constexpr auto prefix = R"([scene]
name = "manifest test"
resolution = [64, 64]
[resources]
hdr = { format = "rgba16f" }
ldr = { format = "rgba8" }
[buffers]
data = { count = 1, stride = 4 }
[meshes]
cube = { path = "cube.gltf" }
[[pass]]
name = "graphics"
type = "graphics"
vertex = "mesh.vert"
fragment = "mesh.frag"
mesh = "cube"
)";
        constexpr auto clear = "clear_color = [0, 0, 0, 1]\n";
        constexpr auto combine = R"(
[[pass]]
name = "combine"
type = "compute"
shader = "combine.comp"
inputs = ["hdr", "ldr"]
outputs = ["final"]
)";
        const auto parse = [&](std::string_view outputs, bool clearTargets, std::string_view later = {}) {
            test::write(file, std::string(prefix) + (clearTargets ? clear : "") +
                              "outputs = " + std::string(outputs) + '\n' + std::string(later));
            return readManifest(file);
        };
        const auto legacy = parse(R"(["final"])", true);
        check(legacy.passes[0].outputs == std::vector<std::string>{"final"}, "Legacy output");
        const auto mrt = parse(R"(["ldr", "hdr"])", true, combine);
        check(mrt.passes[0].outputs == std::vector<std::string>{"ldr", "hdr"}, "MRT order");
        check(mrt.passes[1].inputs == std::vector<std::string>{"hdr", "ldr"}, "Read both MRT images");
        const auto reject = [&](std::string_view outputs, bool clearTargets, std::string_view error) {
            try {
                parse(outputs, clearTargets, combine);
            } catch (const ExperimentError& invalid) {
                check(invalid.detail.message.find(error) != std::string::npos, invalid.what());
                return;
            }
            throw std::runtime_error("Invalid graphics outputs were accepted");
        };
        reject("[]", true, "at least one output");
        reject(R"(["hdr", "hdr"])", true, "repeated output");
        reject(R"(["hdr", "missing"])", true, "Unknown or repeated output");
        reject(R"(["hdr", "data"])", true, "must be color images");
        reject(R"(["hdr", "ldr"])", false, "Graphics LOAD");
        std::cout << "Legacy and MRT manifest checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
