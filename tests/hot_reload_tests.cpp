#include "TestDirectory.hpp"
#include "core/CliOptions.hpp"
#include "rhi/Frame.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include <iostream>
#include <iterator>
#include <thread>

using namespace vsb;
using test::check;
using namespace std::chrono_literals;

int main() {
    try {
        const test::TestDirectory temporary("vsb hot reload");
        const auto root = temporary.path;
        const auto manifestPath = root / "experiment.toml";
        const auto header = root / "nested color.glsl";
        test::write(manifestPath, R"([scene]
name = "reload test"
resolution = [8, 8]
[[pass]]
name = "draw"
type = "compute"
shader = "main.comp"
outputs = ["final"]
)");
        test::write(root / "main.comp", R"(#version 450
#extension GL_GOOGLE_include_directive : require
#include "color.glsl"
layout(local_size_x=8, local_size_y=8) in;
layout(set=0, binding=0, rgba8) uniform writeonly image2D final_image;
void main() { imageStore(final_image, ivec2(gl_GlobalInvocationID.xy), color); }
)");
        test::write(root / "color.glsl", "#include \"nested color.glsl\"\n");
        test::write(header, "const vec4 color = vec4(1, 0, 0, 1);\n");

        Report report;
        VulkanContext gpu(nullptr, report);
        // Drive the windowed watcher path with an offscreen GPU context.
        CliOptions options;
        options.quiet = true;
        Frame frame(gpu, false);
        const auto manifest = readManifest(manifestPath);
        SandboxRuntime runtime(gpu, options, report, &manifest);
        const auto render = [&] {
            const auto commands = frame.begin();
            auto& experiment = runtime.experiment();
            Readback readback(gpu.allocator, experiment.draw.extent);
            experiment.record(0, commands, 1.0f / 60.0f, true);
            experiment.prepareReadback(commands);
            readback.copy(commands, experiment.draw.image);
            frame.submit();
            frame.wait();
            const auto png = root / "frame.png";
            readback.save(png);
            std::ifstream input(png, std::ios::binary);
            check(bool(input), "Missing hot-reload capture");
            return std::string{std::istreambuf_iterator<char>(input), {}};
        };
        const auto waitFor = [&](const auto& done) {
            const auto deadline = std::chrono::steady_clock::now() + 5s;
            do {
                runtime.reload(false);
                if (done())
                    return;
                std::this_thread::sleep_for(10ms);
            } while (std::chrono::steady_clock::now() < deadline);
            throw std::runtime_error("Timed out waiting for automatic shader reload");
        };

        const auto original = render();
        const auto* active = &runtime.experiment();
        test::write(header, "invalid header;\n");
        waitFor([&] { return !report.shaderErrors.empty(); });
        check(shaderDependencyPath(shaderPathFromUtf8(report.shaderErrors.front().file)) ==
              shaderDependencyPath(header), "Diagnostic names the included header");
        check(&runtime.experiment() == active && render() == original, "Failed reload preserves the active render");
        test::write(header, "const vec4 color = vec4(0.0, 1.0, 0.0, 1.0);\n");
        waitFor([&] { return report.shaderErrors.empty(); });
        check(&runtime.experiment() != active && render() != original, "Fixing only the header reloads the render");
        const auto* recovered = &runtime.experiment();
        for (const auto end = std::chrono::steady_clock::now() + 450ms; std::chrono::steady_clock::now() < end;) {
            check(!runtime.reload(false), "The same change reloaded more than once");
            std::this_thread::sleep_for(10ms);
        }
        check(&runtime.experiment() == recovered, "Recovered experiment remains active");
        for (const auto& error : report.validationErrors())
            std::cerr << error << '\n';
        check(report.validationErrors().empty(), "Hot reload produced Vulkan validation errors");
        std::cout << "Nested include failure retained the active render and recovered automatically\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
