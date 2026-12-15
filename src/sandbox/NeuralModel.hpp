#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>
#include <array>

namespace vsb {
struct DenseLayer {
    std::uint32_t inputs, outputs, activation, offset;
    bool operator==(const DenseLayer&) const = default;
};
struct NeuralModel {
    std::uint32_t inputs, bands, headerBytes;
    std::vector<DenseLayer> layers;
    std::array<float, 3> lower{-1,-1,0}, upper{1,1,0};
    std::uint32_t dtype = 1;
    bool supportsSdf3D() const;
    bool supportsSdfTraining() const;
};
using ModelBytes = std::vector<std::byte>;
ModelBytes decodeModel(std::span<const std::byte> file, NeuralModel& metadata);
ModelBytes encodeModel(std::span<const std::byte> gpu, const NeuralModel& metadata);
NeuralModel validateModel(std::span<const std::byte> bytes);
}
