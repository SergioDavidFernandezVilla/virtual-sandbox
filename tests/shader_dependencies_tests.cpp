#include "TestDirectory.hpp"
#include "sandbox/ShaderCompiler.hpp"
#include <iostream>

using namespace vsb;
using test::check;

int main() {
    try {
        const auto escaped = parseShaderDepfile(
            "C\\:\\\\cache\\\\out.spv: C\\:\\\\Work\\\\Shader\\ Files\\\\main.slang \\\r\n"
            " D:\\Shaders\\shared\\ header.slang\n", DepfileSyntax::make);
        check(escaped == std::vector<std::string>{R"(C:\Work\Shader Files\main.slang)",
            R"(D:\Shaders\shared header.slang)"}, "Escaped spaces, CRLF continuation and Windows drives");
        const auto literal = parseShaderDepfile(
            "vsb: C:/Work/Shader Files/main.comp D:/Shader Files/common shader.glsl\n", DepfileSyntax::glslc);
        check(literal == std::vector<std::string>{"C:/Work/Shader Files/main.comp",
            "D:/Shader Files/common shader.glsl"}, "Literal GLSL spaces and Windows drives");
#ifdef _WIN32
        const auto upper = shaderDependencyPath(R"(C:\Work\Shader Files\NESTED.glsl)");
        const auto lower = shaderDependencyPath(R"(c:/work/shader files/nested.glsl)");
        check(ShaderPaths{upper, lower}.size() == 1, "Windows dependency keys ignore path case");
#endif

        const test::TestDirectory temporary("vsb shader dependencies");
        const auto main = temporary.path / "main.comp";
        const auto other = temporary.path / "other.comp";
        const auto shared = temporary.path / "shared header.glsl";
        const auto nested = temporary.path / "nested header.glsl";
        constexpr auto shader = R"(#version 450
#extension GL_GOOGLE_include_directive : require
#include "shared header.glsl"
layout(local_size_x=1) in;
void main() {}
)";
        test::write(main, shader);
        test::write(other, shader);
        test::write(shared, "#ifndef SHARED\n#define SHARED\n#include \"nested header.glsl\"\n#endif\n");
        test::write(nested, "#include \"shared header.glsl\"\n");
        ShaderCompiler first;
        const auto& oldMain = first.compile(main);
        first.compile(other);
        const auto glsl = first.takeCompiled();
        const auto nestedKey = shaderDependencyPath(nested);
        check(glsl.dependents.at(nestedKey).size() == 2, "Both GLSL roots resolve the nested include");
        ShaderCompiler reuse(&glsl);
        check(&reuse.compile(main) == &oldMain, "An unchanged shader reuses its binary");
        ShaderCompiler reload(&glsl, {nestedKey});
        check(&reload.compile(main) != &oldMain, "An affected shader recompiles");

        const auto slang = temporary.path / "main slang.slang";
        const auto module = temporary.path / "modulefile.slang";
        const auto inner = temporary.path / "nested.slang";
        const auto header = temporary.path / "slang header.slang";
        test::write(slang, "import modulefile; [numthreads(1,1,1)] void computeMain() { float x = value(); }\n");
        test::write(module, "import nested; public float value() { return val(); }\n");
        test::write(inner, "#include \"slang header.slang\"\npublic float val() { return headerValue; }\n");
        test::write(header, "static const float headerValue = 1.0;\n");
        ShaderCompiler slangCompiler;
        const auto& binary = slangCompiler.compile(slang);
        for (const auto& dependency : {slang, module, inner, header})
            check(binary.dependencies.contains(shaderDependencyPath(dependency)), "Missing Slang import/include");

        test::write(inner, "import modulefile; public float val() { return 1.0; }\n");
        bool rejected = false;
        try {
            ShaderCompiler cyclic;
            cyclic.compile(slang);
        } catch (const ExperimentError&) {
            rejected = true;
        }
        check(rejected, "Slang rejects a cyclic import");
        std::cout << "GLSL and Slang dependency checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
