#include "core/Telemetry.hpp"
#include "core/PathText.hpp"
#include <ctime>
#include <iomanip>
#include <random>
#include <sstream>

namespace vsb {
namespace {
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
thread_local const RequestContext* activeRequest = nullptr;
template<class T> Json nullable(const std::optional<T>& value) { return value ? Json(*value) : Json(nullptr); }

std::string utc() {
    const auto time = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm utcTime{};
#ifdef _WIN32
    gmtime_s(&utcTime, &time);
#else
    gmtime_r(&time, &utcTime);
#endif
    std::ostringstream text;
    text << std::put_time(&utcTime, "%FT%TZ");
    return text.str();
}

Json statistics(const std::vector<double>& samples, std::uint32_t completed) {
    const auto result = percentiles(samples);
    return {{"samples", samples.size()}, {"p50_ms", nullable(result.p50)}, {"p95_ms", nullable(result.p95)},
            {"sampled", !samples.empty() && samples.size() < completed}};
}

Json modelFields(const RequestContext& context) {
    const auto field = [](const std::string& value) { return value.empty() ? Json(nullptr) : Json(value); };
    return {{"session_id", field(context.model.session)}, {"model_id", field(context.model.model)},
            {"task_id", field(context.model.task)}};
}
}

Telemetry::Telemetry(const std::filesystem::path& directory) {
    try {
        const auto base = std::filesystem::absolute(directory).lexically_normal();
        std::filesystem::create_directories(base);
        std::random_device random;
        id_ = std::to_string(random()) + "-" + std::to_string(random()) + "-" + std::to_string(random());
        path_ = base / (id_ + ".jsonl");
        if (std::filesystem::exists(path_))
            throw std::runtime_error("Telemetry session ID collision");
        output_.open(path_, std::ios::binary | std::ios::out);
        if (!output_)
            throw std::runtime_error("Cannot open telemetry JSONL file");
        emitLocked("session_start", {}, Json::object());
        writer_ = std::thread([this] { write(); });
    } catch (const std::exception& error) {
        error_ = error.what();
    }
}

Telemetry::~Telemetry() { close(); }

void Telemetry::close() noexcept {
    {
        const std::scoped_lock lock(mutex_);
        if (!stopping_ && writer_.joinable()) {
            // Preserve a terminal event even if the producer queue is saturated.
            if (queue_.size() >= 2048) {
                queue_.pop_back();
                ++dropped_;
            }
            emitLocked("session_end", {}, {{"mcp_calls", totals_.calls}, {"dropped_events", dropped_}});
        }
        stopping_ = true;
    }
    available_.notify_one();
    if (writer_.joinable())
        writer_.join();
}

void Telemetry::emitLocked(std::string_view event, const RequestContext& context, Json fields) {
    if (stopping_ || !error_.empty())
        return;
    if (queue_.size() >= 2048) {
        ++dropped_;
        return;
    }
    fields.update({{"schema_version", 1}, {"event", event}, {"ts_utc", utc()}, {"engine_session_id", id_},
                   {"model", modelFields(context)}});
    if (context.client)
        fields["client_id"] = context.client;
    if (context.request)
        fields["request_id"] = context.request;
    queue_.push_back(std::move(fields));
    available_.notify_one();
}

void Telemetry::write() noexcept {
    try {
        Clock::time_point sampledAt{};
        ProcessMetrics previous;
        for (;;) {
            Json event;
            {
                std::unique_lock lock(mutex_);
                available_.wait(lock, [&] { return stopping_ || !queue_.empty(); });
                if (queue_.empty())
                    break;
                event = std::move(queue_.front());
                queue_.pop_front();
            }
            const auto now = Clock::now();
            if (sampledAt == Clock::time_point{} || now - sampledAt >= std::chrono::seconds(1) ||
                event["event"] == "render_batch" || event["event"] == "session_end") {
                const auto sample = sampleProcess();
                std::optional<double> cpu;
                const auto wall = std::chrono::duration<double, std::milli>(now - sampledAt).count();
                if (previous.cpuMs && sample.cpuMs && wall > 0)
                    cpu = (*sample.cpuMs - *previous.cpuMs) * 100 / wall;
                event["host"] = {{"rss_bytes", nullable(sample.rssBytes)}, {"cpu_ms", nullable(sample.cpuMs)},
                                 {"cpu_percent", nullable(cpu)}};
                const std::scoped_lock lock(mutex_);
                host_ = event["host"];
                sampledAt = now;
                previous = sample;
            }
            output_ << event.dump(-1, ' ', false, Json::error_handler_t::replace) << '\n' << std::flush;
            if (!output_)
                throw std::runtime_error("Cannot write telemetry JSONL event");
        }
    } catch (const std::exception& error) {
        const std::scoped_lock lock(mutex_);
        error_ = error.what();
        dropped_ += queue_.size();
        queue_.clear();
    }
}

nlohmann::json Telemetry::summary() const {
    const std::scoped_lock lock(mutex_);
    auto host = host_;
    host.update({{"shader_compile_ms", compileMs_}, {"scene_load_ms", loadMs_},
                 {"resource_load_ms", resourceMs_}, {"candidate_build_ms", candidateMs_}});
    return {{"enabled", true}, {"engine_session_id", id_}, {"jsonl_path", path_.empty() ? Json(nullptr) : Json(pathText(path_))},
        {"write_error", error_.empty() ? Json(nullptr) : Json(error_)}, {"dropped_events", dropped_},
        {"mcp", {{"calls", totals_.calls}, {"errors", errors_}, {"input_bytes", input_}, {"output_bytes", outputBytes_},
                 {"input_tokens_est", totals_.input}, {"output_tokens_est", totals_.output}, {"compile_retries", retries_},
                 {"duration_ms", callMs_}}},
        {"model", {{"clean_renders", cleanRenders_}, {"iterations_to_clean_render", nullable(latestIterations_)}}},
        {"gpu", gpu_}, {"host", std::move(host)}};
}

void Telemetry::mcpCall(const RequestContext& context, std::string_view tool, std::size_t in, std::size_t out,
                        double duration, bool ok, std::string_view job) noexcept try {
    const std::scoped_lock lock(mutex_);
    totals_.add(in, out);
    if (path_.empty()) return;
    errors_ += !ok;
    input_ += in;
    outputBytes_ += out;
    callMs_ += duration;
    const auto retry = retriesByRequest_.extract(context.request);
    auto event = Json{{"tool", tool}, {"input_bytes", in}, {"output_bytes", out},
        {"input_tokens_est", estimatedTokens(in)}, {"output_tokens_est", estimatedTokens(out)},
        {"token_estimator", "utf8_bytes_div_4_ceil"}, {"duration_ms", duration}, {"status", ok ? "ok" : "error"},
        {"compile_retries", retry.empty() ? 0u : retry.mapped()}};
    if (!job.empty()) event["job_id"] = job;
    emitLocked("mcp_call", context, std::move(event));
} catch (...) {}

void Telemetry::phase(std::string_view event, std::string_view name, double ms, bool ok) noexcept try {
    const std::scoped_lock lock(mutex_);
    if (event == "shader_compile") compileMs_ += ms;
    if (event == "scene_load") loadMs_ += ms;
    if (event == "resource_load") resourceMs_ += ms;
    if (event == "candidate_build") candidateMs_ += ms;
    emitLocked(event, TelemetryRequest::current(), {{"name", name}, {"duration_ms", ms}, {"status", ok ? "ok" : "error"}});
} catch (...) {}

void Telemetry::renderBatch(const RequestContext& context, std::string_view job, std::string_view experiment,
    std::uint32_t completed, std::uint32_t total, std::string_view state, const GpuFrameTime& frame,
    const std::vector<double>& host, const std::vector<double>& gpu, MemoryBudget memory,
    std::optional<NeuralMetrics> neural, bool cooperative, std::optional<std::uint32_t> steps) noexcept try {
    auto passes = Json::object();
    if (!gpu.empty())
        for (const auto& pass : frame.passes)
            passes[pass.name] = pass.ms;
    Json measurements{{"passes_ms", std::move(passes)}, {"frame_time", {{"gpu", statistics(gpu, completed)},
        {"host", statistics(host, completed)}}}, {"vram", {{"available", memory.available},
        {"heap_bytes", memory.capacity}, {"used_bytes", memory.available ? Json(memory.used) : Json(nullptr)},
        {"budget_bytes", memory.available ? Json(memory.budget) : Json(nullptr)}}}};
    const std::scoped_lock lock(mutex_);
    if (neural) {
        auto data = neural->compact();
        data["loss_initial"] = neural->initialLoss;
        data["loss_final"] = neural->loss;
        data["steps"] = steps.value_or(std::min(completed, neural->step));
        data["cooperative_matrix"] = cooperative;
        measurements["neural"] = std::move(data);
    }
    gpu_ = measurements;
    emitLocked("render_batch", context, {{"job_id", job.empty() ? Json(nullptr) : Json(job)}, {"experiment", experiment},
        {"state", state}, {"completed_frames", completed}, {"total_frames", total}, {"gpu", std::move(measurements)}});
} catch (...) {}

TelemetryRequest::TelemetryRequest(const RequestContext& context) : previous_(activeRequest) { activeRequest = &context; }
TelemetryRequest::~TelemetryRequest() { activeRequest = previous_; }
const RequestContext& TelemetryRequest::current() {
    static const RequestContext none;
    return activeRequest ? *activeRequest : none;
}

TelemetrySpan::~TelemetrySpan() {
    if (telemetry_)
        telemetry_->phase(event_, name_, std::chrono::duration<double, std::milli>(Clock::now() - start_).count(),
                          !failed_ && std::uncaught_exceptions() == exceptions_);
}
}
