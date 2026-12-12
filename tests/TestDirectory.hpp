#pragma once
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string_view>

namespace vsb::test {
struct TestDirectory {
    std::filesystem::path path;

    explicit TestDirectory(std::string_view label) {
        namespace fs = std::filesystem;
        const auto root = fs::temp_directory_path();
        std::random_device random;
        for (int attempt = 0; attempt < 16; ++attempt) {
            const auto candidate = root / (std::string(label) + ' ' + std::to_string(random()) + '-' +
                                            std::to_string(random()));
            std::error_code error;
            if (fs::create_directory(candidate, error)) {
                path = candidate;
                return;
            }
            if (error && error != std::errc::file_exists)
                throw fs::filesystem_error("Create test directory", candidate, error);
        }
        throw std::runtime_error("Could not reserve a unique test directory");
    }
    TestDirectory(const TestDirectory&) = delete;
    TestDirectory& operator=(const TestDirectory&) = delete;
    void cleanup() {
        std::filesystem::remove_all(path);
        path.clear();
    }
    ~TestDirectory() {
        std::error_code ignored;
        if (!path.empty())
            std::filesystem::remove_all(path, ignored);
    }
};

inline void write(const std::filesystem::path& path, std::string_view contents) {
    std::ofstream output;
    output.exceptions(std::ios::failbit | std::ios::badbit);
    output.open(path, std::ios::binary);
    output << contents;
    output.close();
}

inline void check(bool value, std::string_view description) {
    if (!value)
        throw std::runtime_error(std::string(description));
}
}
