#include "core/Report.hpp"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <stdexcept>

namespace vsb {
namespace {
void quote(std::ostream& out, std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    out << '"';
    for (const unsigned char byte : value) {
        if (byte == '"' || byte == '\\')
            out << '\\' << static_cast<char>(byte);
        else if (byte < 32)
            out << "\\u00" << hex[byte >> 4] << hex[byte & 15];
        else
            out << static_cast<char>(byte);
    }
    out << '"';
}
}

void Report::validation(std::string_view message, std::string_view code, std::string_view pass) {
    validationCount_.fetch_add(1, std::memory_order_relaxed);
    constexpr std::size_t maxLength = 320;
    auto size = std::min(message.size(), maxLength);
    while (size < message.size() && (static_cast<unsigned char>(message[size]) & 0xc0) == 0x80)
        --size;
    const auto shortened = message.substr(0, size);
    const std::scoped_lock lock(mutex_);
    auto detailSize = std::min<std::size_t>(message.size(), 4096);
    while (detailSize < message.size() && (static_cast<unsigned char>(message[detailSize]) & 0xc0) == 0x80)
        --detailSize;
    const auto detail = message.substr(0, detailSize);
    if (validationDetails_.size() < 32 &&
        std::ranges::none_of(validationDetails_, [&](const auto& item) { return item.message == detail && item.pass == pass; }))
        validationDetails_.push_back({std::string(detail), std::string(code.substr(0, 128)), std::string(pass.substr(0, 128))});
    if (validationErrors_.size() < 10 &&
        std::find(validationErrors_.begin(), validationErrors_.end(), shortened) == validationErrors_.end()) {
        validationErrors_.emplace_back(shortened);
        logs.push(LogLevel::error, shortened);
    }
}

void Report::fail(std::string_view message) {
    const std::scoped_lock lock(mutex_);
    failure_ = message;
}

bool Report::ok() const {
    const std::scoped_lock lock(mutex_);
    return failure_.empty() && validationErrors_.empty() && shaderErrors.empty();
}

std::vector<std::string> Report::validationErrors() const {
    const std::scoped_lock lock(mutex_);
    return validationErrors_;
}

std::vector<ValidationDetail> Report::validationDetails() const {
    const std::scoped_lock lock(mutex_);
    return validationDetails_;
}

void Report::write(const std::filesystem::path& path) const {
    const std::scoped_lock lock(mutex_);
    std::ofstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.open(path, std::ios::binary);
    out.imbue(std::locale::classic());
    out << R"({"status":)";
    quote(out, failure_.empty() && validationErrors_.empty() && shaderErrors.empty() ? "ok" : "error");
    out << R"(,"mode":)";
    quote(out, headless ? "headless" : "window");
    if (declarative) {
        out << R"(,"experiment":)";
        quote(out, experiment);
    }
    out << R"(,"gpu":)";
    quote(out, gpu);
    out << R"(,"resolution":[)" << width << ',' << height << ']'
        << R"(,"frames_rendered":)" << frames
        << R"(,"avg_frame_ms":)" << std::fixed << std::setprecision(3)
        << (frames ? totalFrameMs / static_cast<double>(frames) : 0);
    if (declarative) {
        out << R"(,"passes":[)";
        for (std::size_t i = 0; i < passes.size(); ++i) {
            if (i)
                out << ',';
            out << R"({"name":)";
            quote(out, passes[i].name);
            out << R"(,"ms":)" << (passes[i].samples ? passes[i].totalMs /
                static_cast<double>(passes[i].samples) : 0) << '}';
        }
        out << ']';
    }
    out << R"(,"output_image":)";
    const auto outputUtf8 = output.u8string();
    quote(out, {reinterpret_cast<const char*>(outputUtf8.data()), outputUtf8.size()});
    if (declarative) {
        out << R"(,"shader_errors":[)";
        for (std::size_t i = 0; i < shaderErrors.size(); ++i) {
            if (i)
                out << ',';
            const auto& error = shaderErrors[i];
            out << R"({"file":)";
            quote(out, error.file);
            out << R"(,"line":)" << error.line << R"(,"message":)";
            quote(out, error.message);
            out << '}';
        }
        out << ']';
    }
    out << R"(,"validation_errors":[)";
    for (std::size_t i = 0; i < validationErrors_.size(); ++i) {
        if (i != 0)
            out << ',';
        quote(out, validationErrors_[i]);
    }
    out << "]}\n";
    out.close();
}

void Report::printSummary(bool quiet) const {
    const std::scoped_lock lock(mutex_);
    if (!failure_.empty())
        std::cerr << failure_ << '\n';
    if (!quiet) {
        std::cout << frames << " frame(s) rendered on " << gpu << '\n';
        for (const auto& error : shaderErrors)
            std::cerr << error.file << ':' << error.line << ": " << error.message << '\n';
        for (const auto& error : validationErrors_)
            std::cerr << error << '\n';
    }
}
}
