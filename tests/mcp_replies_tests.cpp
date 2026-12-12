#include "TestDirectory.hpp"
#include "control/ControlQueue.hpp"
#include "control/McpHandler.hpp"
#include "control/McpReplies.hpp"
#include <iostream>

using namespace vsb;
using test::check;
using nlohmann::json;

int main() try {
    const std::string multibyte = "\xf0\x9f\x98\x80";
    bool cut = false;
    check(mcp_wire::boundedUtf8(std::string(238, 'x') + multibyte, 240, cut).size() == 238 && cut,
        "Do not split a 4-byte codepoint at the boundary");
    cut = false;
    check(mcp_wire::boundedUtf8(std::string(236, 'x') + multibyte, 240, cut).size() == 240 && !cut,
        "Keep a complete codepoint at the boundary");
    cut = false;
    check(mcp_wire::boundedUtf8("\xed\xa0\x80", 20, cut) == "\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd",
        "Repair invalid surrogate UTF-8 bytes");
    const auto payload = [](const auto& wire) { return json::parse(wire["content"][0]["text"].template get<std::string>()); };
    const std::string summary = std::string(239, 'x') + multibyte + "\nextra";
    LoadResult bad{false, "demo", {"shade"}, {{"shader.glsl", 9, summary, "shader_compile", "shade", summary}}, true};
    auto small = payload(mcp_wire::encode(bad));
    auto full = payload(mcp_wire::encode(bad, true));
    check(small["shader_errors"][0]["message"].get<std::string>().size() == 239, "Compact cut");
    check(small["shader_errors"][0]["truncated"] == true && small["shader_errors"][0]["fallback_active"] == true,
        "Cut and fallback reported");
    check(full["shader_errors"][0]["message"] == summary, "Verbose can recover diagnostics");
    CaptureResult validation{1, {}, {}, {"VUID-example"}, {{std::string("VUID-example ") + summary, "VUID-example", "draw"}}, 10};
    const auto diag = payload(mcp_wire::encode(validation));
    check(diag["validation_errors"][0] == "VUID-example" && diag["validation_diagnostics"]["omitted"] == 9 &&
          diag["validation_diagnostics"]["truncated"] == true &&
          diag["validation_diagnostics"]["entries"][0]["pass"] == "draw", "Validation has limits and compatibility list");

    mcp_wire::Revisions history;
    GetState selection;
    selection.revision = true;
    SceneState state;
    state.generation = 1;
    state.passes = {{"shade", {{"exposure", "float", 1.0}}}};
    auto base = payload(mcp_wire::encode(state, false, &history, &selection));
    selection.since = base["revision"].get<std::string>();
    state.passes[0].params[0].value = 2.0;
    auto incremental = payload(mcp_wire::encode(state, false, &history, &selection));
    check(incremental["diff"]["params"]["shade"]["exposure"] == 2.0, "Only changed values are in diff");
    ++state.generation;
    auto stale = payload(mcp_wire::encode(state, false, &history, &selection));
    check(stale["code"] == "resync_required", "An experiment replacement invalidates the baseline");

    ControlQueue queue;
    McpHandler handler(queue);
    auto response = handler.handle_line(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"get_state"}})");
    auto command = queue.take(false);
    state.experiment = std::string(1100000, 'a');
    command->response.set_value(state);
    check(json::parse(response.finish())["error"]["code"] == -32001, "Oversize response is a short valid JSON-RPC error");
    std::cout << "UTF-8, compact and verbose variants, diffs and wire cap passed\n";
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
