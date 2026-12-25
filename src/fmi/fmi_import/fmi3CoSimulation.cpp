/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#include "fmi3CoSimulation.h"

#include "fmi3Binary.h"
#include "fmi3FunctionTypes.h"
#include "fmi3ModelDescription.h"
#include "fmi3PlatformTypes.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace fmi3 {
namespace {
    bool capability(const InterfaceInfo& info, const std::string& name)
    {
        const auto found = info.attributes.find(name);
        return found != info.attributes.end() && (found->second == "true" || found->second == "1");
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

struct CoSimulation::Runtime {
    Binary binary;
    fmi3Instance instance{nullptr};
    Logger logCallback;

    ~Runtime()
    {
        if (instance != nullptr) {
            try {
                binary.function<fmi3FreeInstanceTYPE>("fmi3FreeInstance")(instance);
            }
            catch (...) {
                static_cast<void>(std::fputs("Failed to free FMI 3 instance\n", stderr));
            }
        }
    }
};

CoSimulation::CoSimulation(const std::filesystem::path& directory, const std::string& instanceName):
    runtime(std::make_shared<Runtime>())
{
    if (!model.load(directory / "modelDescription.xml")) {
        throw std::runtime_error(model.error());
    }
    const auto* info = model.interfaceInfo(InterfaceType::coSimulation);
    if (info == nullptr) {
        throw std::runtime_error("FMU does not provide FMI 3 co-simulation");
    }
    if (std::ranges::any_of(model.variables,
                            [](const auto& variable) { return variable.type == "Clock"; })) {
        throw std::runtime_error("FMI 3 co-simulation with clocks is not supported");
    }
    variableStep = capability(*info, "canHandleVariableCommunicationStepSize");
    if (!runtime->binary.open(directory, model, InterfaceType::coSimulation)) {
        throw std::runtime_error(runtime->binary.error());
    }
    if (capability(*info, "canGetAndSetFMUState") &&
        (!runtime->binary.hasSymbol("fmi3GetFMUState") ||
         !runtime->binary.hasSymbol("fmi3SetFMUState") ||
         !runtime->binary.hasSymbol("fmi3FreeFMUState"))) {
        throw std::runtime_error(
            "FMI 3 FMU advertises state support but is missing state functions");
    }
    auto resource = std::filesystem::absolute(directory / "resources");
    std::string resourcePath;
    if (std::filesystem::is_directory(resource)) {
        const auto utf8 = resource.generic_u8string();
        resourcePath.assign(reinterpret_cast<const char*>(utf8.data()), utf8.size());
        if (resourcePath.back() != '/') {
            resourcePath.push_back('/');
        }
    }
    instance = runtime->binary.function<fmi3InstantiateCoSimulationTYPE>(
        "fmi3InstantiateCoSimulation")(instanceName.c_str(),
                                       model.instantiationToken.c_str(),
                                       resourcePath.empty() ? nullptr : resourcePath.c_str(),
                                       fmi3False,
                                       fmi3True,
                                       fmi3False,
                                       fmi3False,
                                       nullptr,
                                       0,
                                       runtime.get(),
                                       &CoSimulation::logMessage,
                                       &CoSimulation::intermediateUpdate);
    if (instance == nullptr) {
        throw std::runtime_error("FMI 3 co-simulation instantiation failed");
    }
    runtime->instance = instance;
}

void CoSimulation::setLogger(Logger logger)
{
    runtime->logCallback = std::move(logger);
}

CoSimulation::~CoSimulation()
{
    if (instance != nullptr) {
        try {
            if (state == State::step) {
                terminate();
            }
        }
        catch (...) {
            static_cast<void>(std::fputs("Failed to terminate FMI 3 instance\n", stderr));
        }
    }
    runtime->logCallback = {};
}

void CoSimulation::check(fmi3Status status, std::string_view operation)
{
    if (status != fmi3OK && status != fmi3Warning) {
        state = State::error;
        throw std::runtime_error(std::string(operation) + " failed with FMI status " +
                                 std::to_string(static_cast<int>(status)));
    }
}

void CoSimulation::enterInitialization(double start, double stop)
{
    if (state != State::instantiated || !std::isfinite(start) || !std::isfinite(stop) ||
        stop < start) {
        throw std::runtime_error("Invalid FMI 3 initialization state or time interval");
    }
    check(runtime->binary.function<fmi3EnterInitializationModeTYPE>(
              "fmi3EnterInitializationMode")(instance, fmi3False, 0.0, start, fmi3True, stop),
          "fmi3EnterInitializationMode");
    currentTime = start;
    state = State::initialization;
}

void CoSimulation::exitInitialization()
{
    if (state != State::initialization) {
        throw std::runtime_error("FMI 3 instance is not in initialization mode");
    }
    check(runtime->binary.function<fmi3ExitInitializationModeTYPE>("fmi3ExitInitializationMode")(
              instance),
          "fmi3ExitInitializationMode");
    state = State::step;
    valuesSetInStep = false;
}

StepResult CoSimulation::step(double current, double stepSize)
{
    const auto tolerance = 1e-12 * std::max(1.0, std::abs(currentTime));
    if (state != State::step || !std::isfinite(current) || !std::isfinite(stepSize) ||
        stepSize <= 0.0 || std::abs(current - currentTime) > tolerance) {
        throw std::runtime_error("Invalid FMI 3 co-simulation step or communication point");
    }
    if (!variableStep && fixedStep &&
        std::abs(stepSize - *fixedStep) > 1e-12 * std::max(1.0, std::abs(*fixedStep))) {
        throw std::runtime_error("FMI 3 FMU does not support variable communication step sizes");
    }
    if (!fixedStep) {
        fixedStep = stepSize;
    }
    fmi3Boolean eventNeeded = false;
    fmi3Boolean terminateRequested = false;
    fmi3Boolean earlyReturn = false;
    fmi3Float64 lastSuccessfulTime = current;
    const auto* info = model.interfaceInfo(InterfaceType::coSimulation);
    const auto noPriorRestore =
        info != nullptr && capability(*info, "canGetAndSetFMUState") ? fmi3False : fmi3True;
    check(runtime->binary.function<fmi3DoStepTYPE>("fmi3DoStep")(instance,
                                                                 current,
                                                                 stepSize,
                                                                 noPriorRestore,
                                                                 &eventNeeded,
                                                                 &terminateRequested,
                                                                 &earlyReturn,
                                                                 &lastSuccessfulTime),
          "fmi3DoStep");
    if (earlyReturn) {
        state = State::error;
        throw std::runtime_error("FMI 3 FMU returned early although early return was not enabled");
    }
    const double expectedTime = current + stepSize;
    if (!std::isfinite(lastSuccessfulTime) ||
        std::abs(lastSuccessfulTime - expectedTime) >
            std::max(1e-9, 1e-12 * std::abs(expectedTime))) {
        state = State::error;
        throw std::runtime_error("FMI 3 FMU did not reach the HELICS communication time");
    }
    currentTime = expectedTime;
    valuesSetInStep = false;
    if (eventNeeded) {
        state = State::error;
        throw std::runtime_error("FMI 3 FMU requested event handling without event mode");
    }
    return {.time = currentTime, .terminateRequested = terminateRequested};
}

bool CoSimulation::supportsVariable(const Variable& variable)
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

Value CoSimulation::get(const Variable& variable)
{
    if (!supportsVariable(variable) || state == State::terminated || state == State::error ||
        (state == State::step && valuesSetInStep)) {
        throw std::runtime_error("Cannot read FMI 3 variable in the current state: " +
                                 variable.name);
    }
    const auto ref = static_cast<fmi3ValueReference>(variable.valueReference);
    const auto& binary = runtime->binary;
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

void CoSimulation::set(const Variable& variable, const Value& value)
{
    if (!supportsVariable(variable) || state == State::terminated || state == State::error) {
        throw std::runtime_error("Cannot set FMI 3 variable: " + variable.name);
    }
    const auto ref = static_cast<fmi3ValueReference>(variable.valueReference);
    const auto& binary = runtime->binary;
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
    if (state == State::step) {
        valuesSetInStep = true;
    }
}

void CoSimulation::setFromString(const std::string& name, const std::string& value)
{
    const auto* variable = model.findVariable(name);
    if (variable == nullptr || !supportsVariable(*variable)) {
        throw std::runtime_error("Unknown or unsupported FMI 3 variable: " + name);
    }
    if (variable->type == "String") {
        set(*variable, value);
    } else if (variable->type == "Boolean") {
        if (value != "true" && value != "false" && value != "1" && value != "0") {
            throw std::runtime_error("Invalid FMI 3 Boolean value: " + value);
        }
        set(*variable, value == "true" || value == "1");
    } else if (variable->type == "Float32" || variable->type == "Float64") {
        std::size_t consumed = 0;
        const double parsed = std::stod(value, &consumed);
        if (consumed != value.size()) {
            throw std::runtime_error("Invalid FMI 3 floating-point value: " + value);
        }
        set(*variable, parsed);
    } else {
        std::int64_t parsed{};
        const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
        if (result.ec != std::errc{} || result.ptr != value.data() + value.size()) {
            throw std::runtime_error("Invalid FMI 3 integer value: " + value);
        }
        set(*variable, parsed);
    }
}

void CoSimulation::terminate()
{
    if (state == State::step) {
        check(runtime->binary.function<fmi3TerminateTYPE>("fmi3Terminate")(instance),
              "fmi3Terminate");
        state = State::terminated;
    }
}

SavedState CoSimulation::saveState()
{
    const auto* info = model.interfaceInfo(InterfaceType::coSimulation);
    if (state != State::step || info == nullptr || !capability(*info, "canGetAndSetFMUState")) {
        throw std::runtime_error("FMI 3 state saving is unavailable in this state");
    }
    fmi3FMUState raw{nullptr};
    check(runtime->binary.function<fmi3GetFMUStateTYPE>("fmi3GetFMUState")(instance, &raw),
          "fmi3GetFMUState");
    if (raw == nullptr) {
        throw std::runtime_error("FMI 3 returned a null FMU state");
    }
    SavedState saved;
    saved.instance = instance;
    saved.time = currentTime;
    saved.valuesSet = valuesSetInStep;
    saved.fixedStep = fixedStep;
    saved.state = std::shared_ptr<void>(raw, [owner = runtime](void* ptr) {
        try {
            if (owner->binary.function<fmi3FreeFMUStateTYPE>(
                    "fmi3FreeFMUState")(owner->instance, &ptr) > fmi3Warning) {
                static_cast<void>(std::fputs("Failed to free FMI 3 state\n", stderr));
            }
        }
        catch (...) {
            static_cast<void>(std::fputs("Failed to free FMI 3 state\n", stderr));
        }
    });
    return saved;
}

void CoSimulation::restoreState(const SavedState& saved)
{
    if (state != State::step || !saved || saved.instance != instance) {
        throw std::invalid_argument(
            "FMI 3 state belongs to a different instance or is unavailable");
    }
    check(runtime->binary.function<fmi3SetFMUStateTYPE>("fmi3SetFMUState")(instance,
                                                                           saved.state.get()),
          "fmi3SetFMUState");
    currentTime = saved.time;
    valuesSetInStep = saved.valuesSet;
    fixedStep = saved.fixedStep;
}

void CoSimulation::logMessage(fmi3InstanceEnvironment environment,
                              fmi3Status status,
                              fmi3String category,
                              fmi3String message) noexcept
{
    try {
        auto* self = static_cast<Runtime*>(environment);
        if (self != nullptr && self->logCallback) {
            self->logCallback(status,
                              category == nullptr ? "" : category,
                              message == nullptr ? "" : message);
        }
    }
    catch (...) {
        static_cast<void>(std::fputs("Failed to forward FMI 3 log message\n", stderr));
    }
}

void CoSimulation::intermediateUpdate(fmi3InstanceEnvironment /*environment*/,
                                      fmi3Float64 /*time*/,
                                      fmi3Boolean /*setRequested*/,
                                      fmi3Boolean /*getAllowed*/,
                                      fmi3Boolean /*stepFinished*/,
                                      fmi3Boolean /*canReturnEarly*/,
                                      fmi3Boolean* earlyReturnRequested,
                                      fmi3Float64* earlyReturnTime) noexcept
{
    if (earlyReturnRequested != nullptr) {
        *earlyReturnRequested = false;
    }
    if (earlyReturnTime != nullptr) {
        *earlyReturnTime = 0.0;
    }
}
}  // namespace fmi3
