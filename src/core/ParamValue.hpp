#pragma once
#include <cstdint>
#include <variant>
#include <vector>

namespace vsb {
using ParamValue = std::variant<std::monostate, bool, std::int64_t, double, std::vector<double>>;
}
