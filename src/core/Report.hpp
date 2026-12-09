#pragma once
#include "core/LogBuffer.hpp"
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace vsb {
struct ShaderError {
    std::string file;
    std::uint32_t line = 0;
    std::string message;
};

struct PassTiming {
    std::string name;
    double totalMs = 0;
    std::uint64_t samples = 0;
};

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

    LogBuffer logs;
    void validation(std::string_view message);
    void fail(std::string_view message);
    bool ok() const;
    void write(const std::filesystem::path& path) const;
    void printSummary(bool quiet) const;
    std::vector<std::string> validationErrors() const;

private:
    mutable std::mutex mutex_;
    std::vector<std::string> validationErrors_;
    std::string failure_;
};
}
