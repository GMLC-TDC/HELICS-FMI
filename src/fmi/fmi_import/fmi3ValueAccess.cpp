/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#include "fmi3ValueAccess.h"

#include "fmi/fmi_import/fmi3Binary.h"
#include "fmi/fmi_import/fmi3ModelDescription.h"
#include "fmi3FunctionTypes.h"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fmi3PlatformTypes.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace fmi3 {
namespace {
    void check(fmi3Status status, std::string_view operation)
    {
        if (status != fmi3OK && status != fmi3Warning) {
            throw StatusError(std::string(operation) + " failed with FMI status " +
                              std::to_string(static_cast<int>(status)));
        }
    }

    template<class T>
    T integerValue(const Value& value)
    {
        const auto source = std::get<std::int64_t>(value);
        if (!std::in_range<T>(source)) {
            throw std::out_of_range("FMI 3 integer value is out of range");
        }
        return static_cast<T>(source);
    }
}  // namespace

bool supportsVariable(const Variable& variable)
{
    if (!variable.dimensions.empty()) {
        return false;
    }
    const auto& type = variable.type;
    return type == "Float32" || type == "Float64" || type == "Int8" || type == "UInt8" ||
        type == "Int16" || type == "UInt16" || type == "Int32" || type == "UInt32" ||
        type == "Int64" || type == "UInt64" || type == "Enumeration" || type == "Boolean" ||
        type == "String";
}

Value getValue(const Binary& binary, fmi3Instance instance, const Variable& variable)
{
    if (!supportsVariable(variable)) {
        throw std::invalid_argument("Unsupported FMI 3 variable: " + variable.name);
    }
    const auto ref = static_cast<fmi3ValueReference>(variable.valueReference);
#define FMI3_GET_FLOAT(NAME, CTYPE)                                                                \
    if (variable.type == #NAME) {                                                                  \
        CTYPE result{};                                                                            \
        check(binary.function<fmi3Get##NAME##TYPE>(                                                \
                  "fmi3Get" #NAME)(instance, &ref, 1, &result, 1),                                 \
              "fmi3Get" #NAME);                                                                    \
        return static_cast<double>(result);                                                        \
    }
#define FMI3_GET_INT(NAME, CTYPE)                                                                  \
    if (variable.type == #NAME) {                                                                  \
        CTYPE result{};                                                                            \
        check(binary.function<fmi3Get##NAME##TYPE>(                                                \
                  "fmi3Get" #NAME)(instance, &ref, 1, &result, 1),                                 \
              "fmi3Get" #NAME);                                                                    \
        if (!std::in_range<std::int64_t>(result)) {                                                \
            throw std::out_of_range("FMI 3 value exceeds HELICS integer range");                   \
        }                                                                                          \
        return static_cast<std::int64_t>(result);                                                  \
    }
    FMI3_GET_FLOAT(Float32, fmi3Float32)
    FMI3_GET_FLOAT(Float64, fmi3Float64)
    FMI3_GET_INT(Int8, fmi3Int8)
    FMI3_GET_INT(UInt8, fmi3UInt8)
    FMI3_GET_INT(Int16, fmi3Int16)
    FMI3_GET_INT(UInt16, fmi3UInt16)
    FMI3_GET_INT(Int32, fmi3Int32)
    FMI3_GET_INT(UInt32, fmi3UInt32)
    FMI3_GET_INT(Int64, fmi3Int64)
    FMI3_GET_INT(UInt64, fmi3UInt64)
#undef FMI3_GET_FLOAT
#undef FMI3_GET_INT
    if (variable.type == "Enumeration") {
        fmi3Int64 result{};
        check(binary.function<fmi3GetInt64TYPE>("fmi3GetInt64")(instance, &ref, 1, &result, 1),
              "fmi3GetInt64");
        return static_cast<std::int64_t>(result);
    }
    if (variable.type == "Boolean") {
        fmi3Boolean result{};
        check(binary.function<fmi3GetBooleanTYPE>("fmi3GetBoolean")(instance, &ref, 1, &result, 1),
              "fmi3GetBoolean");
        return static_cast<bool>(result);
    }
    fmi3String result{};
    check(binary.function<fmi3GetStringTYPE>("fmi3GetString")(instance, &ref, 1, &result, 1),
          "fmi3GetString");
    return std::string(result == nullptr ? "" : result);
}

void setValue(const Binary& binary,
              fmi3Instance instance,
              const Variable& variable,
              const Value& value)
{
    if (!supportsVariable(variable)) {
        throw std::invalid_argument("Unsupported FMI 3 variable: " + variable.name);
    }
    const auto ref = static_cast<fmi3ValueReference>(variable.valueReference);
#define FMI3_SET_FLOAT(NAME, CTYPE)                                                                \
    if (variable.type == #NAME) {                                                                  \
        const auto source = std::get<double>(value);                                               \
        const auto converted = static_cast<CTYPE>(source);                                         \
        if (std::isfinite(source) && !std::isfinite(converted)) {                                  \
            throw std::out_of_range("FMI 3 floating-point value is out of range");                 \
        }                                                                                          \
        check(binary.function<fmi3Set##NAME##TYPE>(                                                \
                  "fmi3Set" #NAME)(instance, &ref, 1, &converted, 1),                              \
              "fmi3Set" #NAME);                                                                    \
    }
#define FMI3_SET_INT(NAME, CTYPE)                                                                  \
    if (variable.type == #NAME) {                                                                  \
        const auto converted = integerValue<CTYPE>(value);                                         \
        check(binary.function<fmi3Set##NAME##TYPE>(                                                \
                  "fmi3Set" #NAME)(instance, &ref, 1, &converted, 1),                              \
              "fmi3Set" #NAME);                                                                    \
    }
    FMI3_SET_FLOAT(Float32, fmi3Float32)
    FMI3_SET_FLOAT(Float64, fmi3Float64)
    FMI3_SET_INT(Int8, fmi3Int8)
    FMI3_SET_INT(UInt8, fmi3UInt8)
    FMI3_SET_INT(Int16, fmi3Int16)
    FMI3_SET_INT(UInt16, fmi3UInt16)
    FMI3_SET_INT(Int32, fmi3Int32)
    FMI3_SET_INT(UInt32, fmi3UInt32)
    FMI3_SET_INT(Int64, fmi3Int64)
    FMI3_SET_INT(UInt64, fmi3UInt64)
#undef FMI3_SET_FLOAT
#undef FMI3_SET_INT
    if (variable.type == "Enumeration") {
        const auto converted = integerValue<fmi3Int64>(value);
        check(binary.function<fmi3SetInt64TYPE>("fmi3SetInt64")(instance, &ref, 1, &converted, 1),
              "fmi3SetInt64");
    } else if (variable.type == "Boolean") {
        const fmi3Boolean converted = std::get<bool>(value);
        check(binary.function<fmi3SetBooleanTYPE>(
                  "fmi3SetBoolean")(instance, &ref, 1, &converted, 1),
              "fmi3SetBoolean");
    } else if (variable.type == "String") {
        const auto& string = std::get<std::string>(value);
        const fmi3String converted = string.c_str();
        check(binary.function<fmi3SetStringTYPE>("fmi3SetString")(instance, &ref, 1, &converted, 1),
              "fmi3SetString");
    }
}

Value parseValue(const Variable& variable, const std::string& value)
{
    if (!supportsVariable(variable)) {
        throw std::invalid_argument("Unsupported FMI 3 variable: " + variable.name);
    }
    if (variable.type == "String") {
        return value;
    }
    if (variable.type == "Boolean") {
        if (value != "true" && value != "false" && value != "1" && value != "0") {
            throw std::invalid_argument("Invalid FMI 3 Boolean value: " + value);
        }
        return value == "true" || value == "1";
    }
    if (variable.type == "Float32" || variable.type == "Float64") {
        std::size_t consumed = 0;
        const double parsed = std::stod(value, &consumed);
        if (consumed != value.size()) {
            throw std::invalid_argument("Invalid FMI 3 floating-point value: " + value);
        }
        return parsed;
    }
    std::int64_t parsed{};
    const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size()) {
        throw std::invalid_argument("Invalid FMI 3 integer value: " + value);
    }
    return parsed;
}
}  // namespace fmi3
