#include "sandbox/NeuralModel.hpp"
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace vsb {
bool NeuralModel::supportsSdfTraining() const {
    return inputs == 2 && bands == 2 &&
        layers == std::vector<DenseLayer>{{10,16,2,0}, {16,16,2,832}, {16,1,0,1920}};
}

NeuralModel validateModel(std::span<const std::byte> bytes) {
    static_assert(std::endian::native == std::endian::little && sizeof(float) == 4);
    const auto word = [&](std::size_t i) {
        std::uint32_t value;
        std::memcpy(&value, bytes.data() + i * 4, 4);
        return value;
    };
    if (bytes.size() < 32 || word(0) != 0x4e425356 || word(1) != 1 || word(7))
        throw std::runtime_error("Invalid VSBN magic, version or reserved bits");
    const auto count = word(3);
    NeuralModel model{word(4), word(5), word(2), {}};
    if (!count || count > 8 || model.headerBytes != 32 + count * 16 ||
        bytes.size() != std::uint64_t(model.headerBytes) + word(6))
        throw std::runtime_error("Invalid VSBN header or payload size");
    if (!model.inputs || model.inputs > 128 || model.bands > 8)
        throw std::runtime_error("Invalid VSBN inputs or Fourier bands");
    auto width = model.inputs * (1 + 2 * model.bands);
    std::uint32_t offset = 0;
    for (unsigned i = 0; i < count; ++i) {
        const auto k = 8 + i * 4;
        DenseLayer layer{word(k), word(k+1), word(k+2), word(k+3)};
        if (width > 128 || layer.inputs != width || !layer.outputs || layer.outputs > 128 ||
            layer.activation > 3 || layer.offset != offset)
            throw std::runtime_error("Invalid VSBN layer shape, activation or offset");
        // Bounded dimensions keep every partial offset below 529 KiB.
        const auto row = [&](unsigned n) {
            const auto stride = (n + 3u) & ~3u;
            if (offset + stride * 4 > word(6))
                throw std::runtime_error("Truncated VSBN row");
            for (unsigned j = 0; j < stride; ++j) {
                const auto bits = word((model.headerBytes + offset) / 4 + j);
                if (!std::isfinite(std::bit_cast<float>(bits)))
                    throw std::runtime_error("VSBN contains NaN or Inf");
                if (j >= n && bits)
                    throw std::runtime_error("Nonzero VSBN std430 padding");
            }
            offset += stride * 4;
        };
        for (unsigned j = 0; j < layer.outputs; ++j) row(width);
        row(layer.outputs);
        width = layer.outputs;
        model.layers.push_back(layer);
    }
    if (offset != word(6)) throw std::runtime_error("Trailing VSBN data");
    return model;
}
}
