#pragma once
#include <cstdint>
#include <nlohmann/json.hpp>

namespace vsb {
struct NeuralMetrics {
    std::uint32_t step;
    float loss, gradNorm, minimum, maximum;
    std::uint32_t nanCount, infCount;
    float initialLoss;

    nlohmann::json compact() const {
        return {{"step", step}, {"loss", loss}, {"grad_norm", gradNorm}, {"min", minimum}, {"max", maximum},
                {"nan_count", nanCount}, {"inf_count", infCount}, {"nan_inf_count", nanCount + infCount}};
    }
};
static_assert(sizeof(NeuralMetrics) == 32);
}
