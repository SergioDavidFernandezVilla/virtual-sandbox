#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vsb {
struct DenseLayer {
    std::uint32_t inputs, outputs, activation, offset;
    bool operator==(const DenseLayer&) const = default;
};
struct NeuralModel {
    std::uint32_t inputs, bands, headerBytes;
    std::vector<DenseLayer> layers;
    bool supportsSdfTraining() const;
};
NeuralModel validateModel(std::span<const std::byte> bytes);
}
