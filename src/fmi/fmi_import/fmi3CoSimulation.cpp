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
#include "fmi3ValueAccess.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace fmi3 {
namespace {
    bool capability(const InterfaceInfo& info, const std::string& name)
    {
        const auto found = info.attributes.find(name);
        return found != info.attributes.end() && (found->second == "true" || found->second == "1");
    }
}  // namespace

struct CoSimulation::Runtime {
    std::shared_ptr<const std::filesystem::path> directory;
    Binary binary;
    std::optional<ScalarFunctions> scalars;
    fmi3FreeInstanceTYPE* freeInstance{nullptr};
    fmi3EnterInitializationModeTYPE* enterInitialization{nullptr};
    fmi3ExitInitializationModeTYPE* exitInitialization{nullptr};
    fmi3DoStepTYPE* doStep{nullptr};
    fmi3TerminateTYPE* terminate{nullptr};
    fmi3GetFMUStateTYPE* getFMUState{nullptr};
    fmi3SetFMUStateTYPE* setFMUState{nullptr};
    fmi3FreeFMUStateTYPE* freeFMUState{nullptr};
    fmi3Instance instance{nullptr};
    Logger logCallback;

    void loadFunctions(bool supportsState)
    {
        freeInstance = binary.requireFunction<fmi3FreeInstanceTYPE>("fmi3FreeInstance");
        enterInitialization =
            binary.requireFunction<fmi3EnterInitializationModeTYPE>("fmi3EnterInitializationMode");
        exitInitialization =
            binary.requireFunction<fmi3ExitInitializationModeTYPE>("fmi3ExitInitializationMode");
        doStep = binary.requireFunction<fmi3DoStepTYPE>("fmi3DoStep");
        terminate = binary.requireFunction<fmi3TerminateTYPE>("fmi3Terminate");
        if (supportsState) {
            getFMUState = binary.requireFunction<fmi3GetFMUStateTYPE>("fmi3GetFMUState");
            setFMUState = binary.requireFunction<fmi3SetFMUStateTYPE>("fmi3SetFMUState");
            freeFMUState = binary.requireFunction<fmi3FreeFMUStateTYPE>("fmi3FreeFMUState");
        }
        scalars.emplace(binary);
    }

    ~Runtime()
    {
        if (instance != nullptr) {
            try {
                freeInstance(instance);
            }
            catch (...) {
                static_cast<void>(std::fputs("Failed to free FMI 3 instance\n", stderr));
            }
        }
    }
};

CoSimulation::CoSimulation(const std::filesystem::path& directory, const std::string& instanceName):
    CoSimulation(std::make_shared<const std::filesystem::path>(directory), instanceName)
{
}

CoSimulation::CoSimulation(std::shared_ptr<const std::filesystem::path> directoryHandle,
                           const std::string& instanceName): runtime(std::make_shared<Runtime>())
{
    if (!directoryHandle) {
        throw std::invalid_argument("Missing FMI 3 co-simulation extraction directory");
    }
    runtime->directory = std::move(directoryHandle);
    const auto& directory = *runtime->directory;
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
    runtime->loadFunctions(capability(*info, "canGetAndSetFMUState"));
    auto resource = std::filesystem::absolute(directory / "resources");
    std::string resourcePath;
    if (std::filesystem::is_directory(resource)) {
        const auto utf8 = resource.generic_u8string();
        resourcePath.assign(reinterpret_cast<const char*>(utf8.data()), utf8.size());
        if (resourcePath.back() != '/') {
            resourcePath.push_back('/');
        }
    }
    instance = runtime->binary.requireFunction<fmi3InstantiateCoSimulationTYPE>(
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
    check(runtime->enterInitialization(instance, fmi3False, 0.0, start, fmi3True, stop),
          "fmi3EnterInitializationMode");
    currentTime = start;
    state = State::initialization;
}

void CoSimulation::exitInitialization()
{
    if (state != State::initialization) {
        throw std::runtime_error("FMI 3 instance is not in initialization mode");
    }
    check(runtime->exitInitialization(instance), "fmi3ExitInitializationMode");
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
    const auto noPriorRestore = runtime->getFMUState == nullptr;
    check(runtime->doStep(instance,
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
    return fmi3::supportsVariable(variable);
}

void CoSimulation::validateVariable(const Variable& variable, bool needsSetter) const
{
    runtime->scalars->validate(variable, needsSetter);
}

Value CoSimulation::get(const Variable& variable)
{
    if (state == State::terminated || state == State::error ||
        (state == State::step && valuesSetInStep)) {
        throw std::runtime_error("Cannot read FMI 3 variable in the current state: " +
                                 variable.name);
    }
    try {
        return runtime->scalars->get(instance, variable);
    }
    catch (const StatusError&) {
        state = State::error;
        throw;
    }
}

void CoSimulation::set(const Variable& variable, const Value& value)
{
    if (state == State::terminated || state == State::error) {
        throw std::runtime_error("Cannot set FMI 3 variable: " + variable.name);
    }
    try {
        runtime->scalars->set(instance, variable, value);
    }
    catch (const StatusError&) {
        state = State::error;
        throw;
    }
    if (state == State::step) {
        valuesSetInStep = true;
    }
}

void CoSimulation::setFromString(const std::string& name, const std::string& value)
{
    const auto* variable = model.findVariable(name);
    if (variable == nullptr) {
        throw std::invalid_argument("Unknown FMI 3 variable: " + name);
    }
    set(*variable, parseValue(*variable, value));
}
void CoSimulation::terminate()
{
    if (state == State::step) {
        check(runtime->terminate(instance), "fmi3Terminate");
        state = State::terminated;
    }
}

SavedState CoSimulation::saveState()
{
    if (state != State::step || runtime->getFMUState == nullptr) {
        throw std::runtime_error("FMI 3 state saving is unavailable in this state");
    }
    fmi3FMUState raw{nullptr};
    check(runtime->getFMUState(instance, &raw), "fmi3GetFMUState");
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
            if (owner->freeFMUState(owner->instance, &ptr) > fmi3Warning) {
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
    check(runtime->setFMUState(instance, saved.state.get()), "fmi3SetFMUState");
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
