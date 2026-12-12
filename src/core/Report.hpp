#pragma once
#include "core/LogBuffer.hpp"
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <atomic>
#include <string>
#include <string_view>
#include <vector>

namespace vsb {
class Telemetry;
struct ShaderError {
    std::string file;
    std::uint32_t line = 0;
    std::string message;
    std::string code{}, pass{}, detail{};
};

struct PassTiming {
    std::string name;
    double totalMs = 0;
    std::uint64_t samples = 0;
};
struct ValidationDetail { std::string message, code{}, pass{}; };

struct Report {
    bool headless = false;
    std::string gpu;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint64_t frames = 0;
    double totalFrameMs = 0;
    std::filesystem::path output;
    bool declarative = false;
    std::string experiment;
    std::vector<PassTiming> passes;
    std::vector<ShaderError> shaderErrors;
    Telemetry* telemetry = nullptr;

    LogBuffer logs;
    void validation(std::string_view message, std::string_view code = {}, std::string_view pass = {});
    void fail(std::string_view message);
    bool ok() const;
    void write(const std::filesystem::path& path) const;
    void printSummary(bool quiet) const;
    std::vector<std::string> validationErrors() const;
    std::vector<ValidationDetail> validationDetails() const;
    std::uint64_t validationCount() const { return validationCount_.load(std::memory_order_relaxed); }

private:
    mutable std::mutex mutex_;
    std::vector<std::string> validationErrors_;
    std::vector<ValidationDetail> validationDetails_;
    std::atomic_uint64_t validationCount_{0};
    std::string failure_;
};
}
