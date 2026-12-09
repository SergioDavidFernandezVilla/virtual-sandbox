#include "sandbox/ExperimentPass.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace vsb {
namespace {
[[noreturn]] void invalid(const Manifest& manifest, const PassSpec& pass, std::string error) {
    throw ExperimentError({displayPath(manifest.path), pass.line, std::move(error)});
}

template<class T>
void store(std::byte* address, const T& value) {
    std::memcpy(address, &value, sizeof(value));
}

template<class T>
T read(const std::byte* address) {
    T result{};
    std::memcpy(&result, address, sizeof(result));
    return result;
}

bool floatValue(double value, std::byte* address) {
    if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max())
        return false;
    store(address, static_cast<float>(value));
    return true;
}

bool storeValue(const ParamMember& member, const ParamValue& value, std::byte* address) {
    const auto* integer = std::get_if<std::int64_t>(&value);
    switch (member.kind) {
    case ParamKind::boolean:
        if (const auto* boolean = std::get_if<bool>(&value)) {
            store(address, std::uint32_t{*boolean});
            return true;
        }
        return false;
    case ParamKind::integer:
        if (!integer || *integer < std::numeric_limits<std::int32_t>::min() ||
            *integer > std::numeric_limits<std::int32_t>::max())
            return false;
        store(address, static_cast<std::int32_t>(*integer));
        return true;
    case ParamKind::unsignedInteger:
        if (!integer || *integer < 0 || *integer > std::numeric_limits<std::uint32_t>::max())
            return false;
        store(address, static_cast<std::uint32_t>(*integer));
        return true;
    case ParamKind::floating:
        if (integer)
            return floatValue(static_cast<double>(*integer), address);
        if (const auto* number = std::get_if<double>(&value))
            return floatValue(*number, address);
        return false;
    default:
        const auto* vector = std::get_if<std::vector<double>>(&value);
        if (!vector || vector->size() * sizeof(float) != member.size)
            return false;
        for (std::size_t i = 0; i < vector->size(); ++i) {
            if (!floatValue((*vector)[i], address + i * sizeof(float)))
                return false;
        }
        return true;
    }
}
}

void initializeParams(const PassSpec& spec, const Manifest& manifest, const ShaderLayout& layout,
                      std::byte* bytes) {
    if (layout.paramBytes)
        std::memset(bytes, 0, layout.paramBytes);
    for (const auto& [paramName, value] : spec.params) {
        const auto member = std::ranges::find(layout.members, paramName, &ParamMember::name);
        if (member == layout.members.end())
            invalid(manifest, spec, "Unknown Params member '" + paramName + "'");
        if (!storeValue(*member, value, bytes + member->offset))
            invalid(manifest, spec, "Incompatible value for Params." + paramName);
    }
}

ParamValue ExperimentPass::value(const ParamMember& member) const {
    const auto* address = paramData(member);
    switch (member.kind) {
    case ParamKind::boolean:
        return read<std::uint32_t>(address) != 0;
    case ParamKind::integer:
        return static_cast<std::int64_t>(read<std::int32_t>(address));
    case ParamKind::unsignedInteger:
        return static_cast<std::int64_t>(read<std::uint32_t>(address));
    case ParamKind::floating:
        return static_cast<double>(read<float>(address));
    default: {
        std::vector<double> values;
        for (std::size_t offset = 0; offset < member.size; offset += sizeof(float))
            values.push_back(read<float>(address + offset));
        return values;
    }
    }
}

bool ExperimentPass::set(const ParamMember& member, const ParamValue& value) {
    std::array<std::byte, 16> replacement{};
    if (!storeValue(member, value, replacement.data()))
        return false;
    std::memcpy(paramData(member), replacement.data(), member.size);
    return true;
}
}
