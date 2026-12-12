#pragma once
#include "control/ControlTypes.hpp"
#include "core/ProcessMetrics.hpp"
#include "core/NeuralMetrics.hpp"
#include "core/TelemetryStats.hpp"
#include <nlohmann/json.hpp>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <thread>
#include <tuple>

namespace vsb {
class Telemetry {
public:
    static constexpr std::size_t maxFrameSamples = 8192;
    Telemetry() = default; // Counters only, no file or writer.
    McpTotals totals() const { std::scoped_lock lock(mutex_); return totals_; }
    explicit Telemetry(const std::filesystem::path& directory);
    ~Telemetry();
    void close() noexcept;
    nlohmann::json summary() const;
    void mcpCall(const RequestContext& context, std::string_view tool, std::size_t in, std::size_t out,
                 double duration, bool ok, std::string_view job = {}) noexcept;
    void modelInput(const RequestContext& context, std::string_view experiment, bool compileFailed,
                    bool compilation = true) noexcept;
    void modelFrame(const RequestContext& context, std::string_view experiment, bool clean) noexcept;
    void renderBatch(const RequestContext& context, std::string_view job, std::string_view experiment,
                     std::uint32_t completed, std::uint32_t total, std::string_view state, const GpuFrameTime& frame,
                     const std::vector<double>& host, const std::vector<double>& gpu, MemoryBudget memory,
                     std::optional<NeuralMetrics> neural = {}, bool cooperative = false,
                     std::optional<std::uint32_t> steps = {}) noexcept;
    void phase(std::string_view event, std::string_view name, double ms, bool ok) noexcept;

private:
    using Json = nlohmann::json;
    struct ModelProgress { std::uint64_t iterations = 0; bool dirty = false, clean = false, compilationFailed = false; };
    using ModelKey = std::tuple<std::uint64_t, std::string, std::string, std::string, std::string>;
    void emitLocked(std::string_view event, const RequestContext& context, Json fields);
    void write() noexcept;
    static ModelKey modelKey(const RequestContext& context, std::string_view experiment);
    ModelProgress& progress(const ModelKey& key);

    std::string id_;
    std::filesystem::path path_;
    std::ofstream output_;
    mutable std::mutex mutex_;
    std::condition_variable available_;
    std::deque<Json> queue_;
    std::map<ModelKey, ModelProgress> models_;
    std::map<std::uint64_t, unsigned> retriesByRequest_;
    bool stopping_ = false;
    std::string error_;
    std::uint64_t dropped_ = 0, errors_ = 0, input_ = 0, outputBytes_ = 0;
    McpTotals totals_;
    std::uint64_t retries_ = 0, cleanRenders_ = 0;
    std::optional<std::uint64_t> latestIterations_;
    double callMs_ = 0, compileMs_ = 0, loadMs_ = 0, resourceMs_ = 0, candidateMs_ = 0;
    Json gpu_ = Json::object();
    Json host_ = Json::object();
    std::thread writer_;
};

class TelemetryRequest {
public:
    explicit TelemetryRequest(const RequestContext& context);
    ~TelemetryRequest();
    TelemetryRequest(const TelemetryRequest&) = delete;
    static const RequestContext& current();
private:
    const RequestContext* previous_;
};

class TelemetrySpan {
public:
    TelemetrySpan(Telemetry* telemetry, std::string_view event, std::string_view name = {})
        : telemetry_(telemetry), event_(event), name_(name), start_(std::chrono::steady_clock::now()),
          exceptions_(std::uncaught_exceptions()) {}
    ~TelemetrySpan();
    void fail() { failed_ = true; }
private:
    Telemetry* telemetry_;
    std::string_view event_, name_;
    std::chrono::steady_clock::time_point start_;
    int exceptions_;
    bool failed_ = false;
};
}
