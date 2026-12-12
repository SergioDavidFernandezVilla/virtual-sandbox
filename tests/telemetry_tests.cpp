#include "TestDirectory.hpp"
#include "core/Telemetry.hpp"
#include <iostream>

using namespace vsb;
using test::check;
using nlohmann::json;

int main() try {
    const test::TestDirectory temporary("vsb telemetry");
    const auto destination = temporary.path / "new parent" / "session logs";
    Telemetry telemetry(destination);
    check(estimatedTokens(0) == 0 && estimatedTokens(4) == 1 && estimatedTokens(5) == 2, "Deterministic byte estimate");
    check(!percentiles({}).p50 && percentiles({3, 1, 2, 4}).p50 == 2 && percentiles({3, 1, 2, 4}).p95 == 4,
        "Nearest-rank percentiles");
    const RequestContext first{1, 1, {"test-session", "test-model", "test-task"}};
    const RequestContext second{1, 2, first.model};
    telemetry.modelInput(first, "demo", true);
    telemetry.mcpCall(first, "load_experiment", 5, 9, 1, false);
    telemetry.modelInput(second, "demo", false);
    telemetry.modelFrame(second, "demo", true);
    telemetry.mcpCall(second, "reload_experiment", 4, 5, 2, true);
    telemetry.phase("shader_compile", "shader.comp", 3.5, true);
    telemetry.renderBatch(second, "7", "demo", 4, 4, "completed", {3, {{"draw", 2}}}, {1, 2, 3, 4},
                          {0.1, 0.2, 0.3, 0.4}, {false, 1024, 0, 0});
    auto summary = telemetry.summary();
    const auto path = std::filesystem::u8path(summary["jsonl_path"].get<std::string>());
    {
        std::jthread one([&] { for (int i = 0; i < 20; ++i) telemetry.mcpCall(first, "get_state", 1, 2, 1, true); });
        std::jthread two([&] { for (int i = 0; i < 20; ++i) telemetry.mcpCall(second, "get_job", 2, 3, 1, true); });
    }
    telemetry.close();
    auto file = std::ifstream(path, std::ios::binary);
    std::size_t calls = 0;
    std::string line, last;
    while (std::getline(file, line)) {
        const auto event = json::parse(line);
        check(event["schema_version"] == 1 && event["engine_session_id"] == summary["engine_session_id"], "JSONL schema");
        last = event["event"].get<std::string>();
        if (last == "mcp_call") ++calls;
    }
    file.close();
    summary = telemetry.summary();
    check(calls == 42 && last == "session_end" && summary["mcp"]["calls"] == calls, "Serialized complete events");
    check(summary["mcp"]["compile_retries"] == 1 && summary["model"]["iterations_to_clean_render"] == 2,
        "Retry and clean render correlation");
    check(summary["gpu"]["vram"]["used_bytes"].is_null() && summary["gpu"]["vram"]["heap_bytes"] == 1024,
        "Safe memory budget fallback");
    check(summary["host"]["shader_compile_ms"] == 3.5, "Host compile metric");
#ifdef _WIN32
    check(summary["host"]["rss_bytes"].get<std::uint64_t>() > 0 && summary["host"]["cpu_ms"].is_number(), "Win32 process metrics");
#else
    check(summary["host"]["rss_bytes"].is_null(), "Unsupported platform process fallback");
#endif
    std::cout << "JSONL flush, concurrent producers, tokens, percentiles, correlation and host metrics passed\n";
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
