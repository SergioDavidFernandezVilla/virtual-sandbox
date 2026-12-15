#include "sandbox/NeuralSurface.hpp"
#include "sandbox/NeuralModel.hpp"
#include "core/PathText.hpp"
#include <glm/gtc/packing.hpp>
#include <fstream>
#include <cstring>
#include <cmath>

namespace vsb {
std::shared_ptr<const NeuralSurface> SurfaceCache::load(const std::filesystem::path& file) {
    const auto path = std::filesystem::weakly_canonical(file);
    if (auto it = models_.find(path); it != models_.end())
        if (auto existing = it->second.lock())
            return existing;
    auto model = std::make_shared<NeuralSurface>(path);
    models_[path] = model;
    return model;
}

void SurfaceCache::prune() {
    std::erase_if(models_, [](const auto& item) { return item.second.expired(); });
}

NeuralSurface::NeuralSurface(const std::filesystem::path& file) try {
    std::ifstream stream(file, std::ios::binary | std::ios::ate);
    if (!stream)
        throw std::runtime_error("Cannot open model");
    if (stream.tellg() != 4432 && stream.tellg() != 8208)
        throw std::runtime_error("Expected VSBN v2 3D FP16 or FP32");
    ModelBytes bytes(static_cast<size_t>(stream.tellg()));
    stream.seekg(0);
    if (!stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("Incomplete model");
    NeuralModel m{};
    auto decoded = decodeModel(bytes, m);
    if (bytes[4] != std::byte{2} || !m.supportsSdf3D() || decoded.size() != m.headerBytes + sizeof(weights))
        throw std::runtime_error("Unsupported VSBN topology or domain");
    std::memcpy(weights.data(), decoded.data() + m.headerBytes, sizeof(weights));
    for (size_t i = 0; i < packed.size(); ++i) {
        auto* w = weights.data() + 2 * i;
        if (!(std::abs(w[0]) <= 65504 && std::abs(w[1]) <= 65504))
            throw std::runtime_error("Invalid FP16 weights");
        packed[i] = glm::packHalf2x16({w[0], w[1]});
        auto pair = glm::unpackHalf2x16(packed[i]);
        w[0] = pair.x;
        w[1] = pair.y;
    }
} catch (const std::exception& e) {
    throw std::invalid_argument("Neural SDF " + pathText(file) + " - " + e.what());
}

float NeuralSurface::distance(glm::vec3 p) const {
    float x[28]{p.x, p.y, p.z}, hidden[32];
    for (int k = 0; k < 4; ++k)
        for (int a = 0; a < 3; ++a) {
            const float angle = p[a] * (3.14159265359f * float(1 << k));
            x[3 + 6 * k + 2 * a] = std::sin(angle);
            x[4 + 6 * k + 2 * a] = std::cos(angle);
        }
    auto silu = [](float v) { return v / (1.f + std::exp(-v)); };
    for (int j = 0; j < 32; ++j) {
        float v = weights[896 + j];
        for (int i = 0; i < 27; ++i)
            v += weights[j * 28 + i] * x[i];
        hidden[j] = silu(v);
    }
    float f = weights[2016];
    for (int j = 0; j < 32; ++j) {
        float v = weights[1952 + j];
        for (int i = 0; i < 32; ++i)
            v += weights[928 + j * 32 + i] * hidden[i];
        f += weights[1984 + j] * silu(v);
    }
    return f;
}

float NeuralSurface::trace(const NeuralSdfComponent& n, glm::vec3 o, glm::vec3 d, float limit) const {
    const float scale = glm::length(d);
    d /= scale;
    float t = 0, end = limit * scale;
    for (int i = 0; i < 3; ++i) {
        if (d[i] == 0) {
            if (std::abs(o[i]) > 1)
                return limit;
            continue;
        }
        float a = (-1 - o[i]) / d[i], b = (1 - o[i]) / d[i];
        t = std::max(t, std::min(a, b));
        end = std::min(end, std::max(a, b));
    }
    float factor = n.relaxation, previous = 0, last = t;
    bool trial = false;
    for (int step = 0; step < n.maxSteps && t <= end; ++step) {
        const float value = distance(o + t * d);
        const float f = std::abs(value);
        if (trial && (previous * value < 0 || std::abs(previous) + f < t - last)) {
            factor = .75f;
            t = last + factor * std::abs(previous);
            trial = false;
            continue;
        }
        if (f <= n.epsilon)
            return t / scale;
        previous = value;
        last = t;
        if (t + factor * f > end && factor > 1) factor = .75f;
        trial = factor > 1;
        t += factor * f;
    }
    return limit;
}
} // namespace vsb
