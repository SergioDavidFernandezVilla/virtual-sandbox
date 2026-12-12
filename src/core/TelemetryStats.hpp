#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace vsb {
constexpr std::size_t estimatedTokens(std::size_t bytes) { return bytes / 4 + (bytes % 4 != 0); }
struct McpTotals {
    std::uint64_t calls = 0, input = 0, output = 0;
    void add(std::size_t in, std::size_t out) {
        ++calls;
        input += estimatedTokens(in);
        output += estimatedTokens(out);
    }
};
struct Percentiles { std::optional<double> p50, p95; };
Percentiles percentiles(std::vector<double> samples);

struct MemoryBudget {
    bool available = false;
    unsigned long long capacity = 0;
    unsigned long long used = 0;
    unsigned long long budget = 0;
};
}
