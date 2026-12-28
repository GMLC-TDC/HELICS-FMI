/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#include "fmi3ValueAccess.h"

#include "fmi3Binary.h"
#include "fmi3FunctionTypes.h"
#include "fmi3ModelDescription.h"
#include "fmi3PlatformTypes.h"
#include "fmiNumericCast.h"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <system_error>
#include <type_traits>
#include <variant>

namespace fmi3 {
namespace {
    void check(fmi3Status status, const char* operation)
    {
        if (status != fmi3OK && status != fmi3Warning) {
            throw StatusError(std::string(operation) + " failed with FMI status " +
                              std::to_string(static_cast<int>(status)));
        }
    }

    template<class Function>
    Function* requireAccess(Function* function, const char* symbol, const Variable& variable)
    {
        if (function == nullptr) {
            throw std::runtime_error(std::string("Missing required FMI 3 symbol ") + symbol +
                                     " for variable " + variable.name);
        }
        return function;
    }

    template<class T>
    const T& valueAs(const Value& value, const Variable& variable)
    {
        const auto* typed = std::get_if<T>(&value);
        if (typed == nullptr) {
            throw std::invalid_argument("Expected FMI 3 " + variable.type + " value for " +
                                        variable.name);
        }
        return *typed;
    }

    template<class T>
    T nativeValue(const Value& value, const Variable& variable)
    {
        if constexpr (std::is_same_v<T, fmi3String>) {
            return valueAs<std::string>(value, variable).c_str();
        } else if constexpr (std::is_same_v<T, fmi3Boolean>) {
            return valueAs<bool>(value, variable);
        } else if constexpr (std::is_floating_point_v<T>) {
            return fmi_detail::checkedNumericCast<T>(valueAs<double>(value, variable),
                                                     variable.name);
        } else {
            if constexpr (std::is_same_v<T, fmi3UInt64>) {
                if (const auto* wide = std::get_if<std::uint64_t>(&value)) {
                    return *wide;
                }
            }
            return fmi_detail::checkedNumericCast<T>(valueAs<std::int64_t>(value, variable),
                                                     variable.name);
        }
    }

    template<class T>
    T parseInteger(const Variable& variable, const std::string& text)
    {
        T parsed{};
        const auto end = text.data() + text.size();
        const auto result = std::from_chars(text.data(), end, parsed);
        if (result.ec == std::errc::result_out_of_range && result.ptr == end) {
            throw std::out_of_range("FMI 3 integer value is out of range for " + variable.name);
        }
        if (result.ec != std::errc{} || result.ptr != end) {
            throw std::invalid_argument("Invalid FMI 3 integer value for " + variable.name);
        }
        return parsed;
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

template<class T>
ScalarFunctions::Access<T>::Access(const Binary& binary,
                                   const char* getterSymbol,
                                   const char* setterSymbol):
    getter(binary.optionalFunction<Getter>(getterSymbol)),
    setter(binary.optionalFunction<Setter>(setterSymbol)), getterName(getterSymbol),
    setterName(setterSymbol)
{
}

ScalarFunctions::ScalarFunctions(const Binary& binary):
    float32(binary, "fmi3GetFloat32", "fmi3SetFloat32"),
    float64(binary, "fmi3GetFloat64", "fmi3SetFloat64"), int8(binary, "fmi3GetInt8", "fmi3SetInt8"),
    uint8(binary, "fmi3GetUInt8", "fmi3SetUInt8"), int16(binary, "fmi3GetInt16", "fmi3SetInt16"),
    uint16(binary, "fmi3GetUInt16", "fmi3SetUInt16"), int32(binary, "fmi3GetInt32", "fmi3SetInt32"),
    uint32(binary, "fmi3GetUInt32", "fmi3SetUInt32"), int64(binary, "fmi3GetInt64", "fmi3SetInt64"),
    uint64(binary, "fmi3GetUInt64", "fmi3SetUInt64"),
    boolean(binary, "fmi3GetBoolean", "fmi3SetBoolean"),
    string(binary, "fmi3GetString", "fmi3SetString")
{
}

template<class Operation>
decltype(auto) ScalarFunctions::dispatch(const Variable& variable, Operation operation) const
{
    if (!variable.dimensions.empty()) {
        throw std::invalid_argument("Unsupported FMI 3 array variable: " + variable.name);
    }
    const auto& type = variable.type;
    if (type == "Float32") {
        return operation(float32);
    }
    if (type == "Float64") {
        return operation(float64);
    }
    if (type == "Int8") {
        return operation(int8);
    }
    if (type == "UInt8") {
        return operation(uint8);
    }
    if (type == "Int16") {
        return operation(int16);
    }
    if (type == "UInt16") {
        return operation(uint16);
    }
    if (type == "Int32") {
        return operation(int32);
    }
    if (type == "UInt32") {
        return operation(uint32);
    }
    if (type == "Int64" || type == "Enumeration") {
        return operation(int64);
    }
    if (type == "UInt64") {
        return operation(uint64);
    }
    if (type == "Boolean") {
        return operation(boolean);
    }
    if (type == "String") {
        return operation(string);
    }
    throw std::invalid_argument("Unsupported FMI 3 variable: " + variable.name);
}

void ScalarFunctions::validate(const Variable& variable, bool needsSetter) const
{
    dispatch(variable, [&](const auto& access) {
        requireAccess(access.getter, access.getterName, variable);
        if (needsSetter) {
            requireAccess(access.setter, access.setterName, variable);
        }
    });
}

Value ScalarFunctions::get(fmi3Instance instance, const Variable& variable) const
{
    return dispatch(variable, [&]<class T>(const Access<T>& access) -> Value {
        T result{};
        const auto get = requireAccess(access.getter, access.getterName, variable);
        check(get(instance, &variable.valueReference, 1, &result, 1), access.getterName);
        if constexpr (std::is_same_v<T, fmi3String>) {
            return std::string(result == nullptr ? "" : result);
        } else if constexpr (std::is_floating_point_v<T>) {
            return static_cast<double>(result);
        } else if constexpr (std::is_same_v<T, fmi3Boolean> || std::is_same_v<T, fmi3UInt64>) {
            return result;
        } else {
            return static_cast<std::int64_t>(result);
        }
    });
}

void ScalarFunctions::set(fmi3Instance instance, const Variable& variable, const Value& value) const
{
    dispatch(variable, [&]<class T>(const Access<T>& access) {
        const auto converted = nativeValue<T>(value, variable);
        const auto set = requireAccess(access.setter, access.setterName, variable);
        check(set(instance, &variable.valueReference, 1, &converted, 1), access.setterName);
    });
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
    if (variable.type == "UInt64") {
        if (value.starts_with('-')) {
            return fmi_detail::checkedNumericCast<std::uint64_t>(
                parseInteger<std::int64_t>(variable, value), variable.name);
        }
        return parseInteger<std::uint64_t>(variable, value);
    }
    return parseInteger<std::int64_t>(variable, value);
}
}  // namespace fmi3
