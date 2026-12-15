#pragma once
#include <cstdint>
#include <cstddef>
#include <nlohmann/json.hpp>

namespace vsb {
struct alignas(16) NeuralMetrics {
    std::uint32_t step;
    float loss, gradNorm, minimum, maximum;
    std::uint32_t nanCount, infCount;
    float initialLoss;
    float dataLoss{}, eikonalLoss{}, meanGradNorm{}, meanEikonalErr{};
    std::uint32_t hasNanInf{}, reserved[3]{};

    nlohmann::json compact() const {
        return {{"step", step}, {"loss", loss}, {"total_loss", loss}, {"data_loss", dataLoss},
                {"eikonal_loss", eikonalLoss}, {"mean_grad_norm", meanGradNorm},
                {"mean_eikonal_err", meanEikonalErr}, {"mean_eikonal_abs_err", meanEikonalErr},
                {"has_nan_inf", hasNanInf != 0}, {"grad_norm", gradNorm}, {"min", minimum}, {"max", maximum},
                {"nan_count", nanCount}, {"inf_count", infCount}, {"nan_inf_count", nanCount + infCount}};
    }
};
static_assert(sizeof(NeuralMetrics) == 64 && alignof(NeuralMetrics) == 16);
static_assert(offsetof(NeuralMetrics, initialLoss) == 28 && offsetof(NeuralMetrics, dataLoss) == 32 &&
              offsetof(NeuralMetrics, meanEikonalErr) == 44 && offsetof(NeuralMetrics, hasNanInf) == 48);
}
