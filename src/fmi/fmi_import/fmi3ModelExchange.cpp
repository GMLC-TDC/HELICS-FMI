/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#include "fmi3ModelExchange.h"

#include "fmi/fmi_import/fmi3Binary.h"
#include "fmi/fmi_import/fmi3ModelDescription.h"
#include "fmi/fmi_import/fmi3ValueAccess.h"
#include "fmi3FunctionTypes.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fmi3PlatformTypes.h>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace fmi3 {

namespace {
    template<class Function>
    Function* requireFunction(const Binary& binary, const char* name)
    {
        if (!binary.hasSymbol(name)) {
            throw std::runtime_error(std::string("Missing FMI 3 model exchange function: ") + name);
        }
        return &binary.function<Function>(name);
    }
}  // namespace

struct ModelExchange::Functions {
    Functions(const Binary& binary, bool needsCompletedStep):
        enterInitialization(
            requireFunction<fmi3EnterInitializationModeTYPE>(binary,
                                                             "fmi3EnterInitializationMode")),
        exitInitialization(
            requireFunction<fmi3ExitInitializationModeTYPE>(binary, "fmi3ExitInitializationMode")),
        enterEvent(requireFunction<fmi3EnterEventModeTYPE>(binary, "fmi3EnterEventMode")),
        updateDiscreteStates(
            requireFunction<fmi3UpdateDiscreteStatesTYPE>(binary, "fmi3UpdateDiscreteStates")),
        enterContinuousTime(
            requireFunction<fmi3EnterContinuousTimeModeTYPE>(binary,
                                                             "fmi3EnterContinuousTimeMode")),
        getStateCount(requireFunction<fmi3GetNumberOfContinuousStatesTYPE>(
            binary,
            "fmi3GetNumberOfContinuousStates")),
        getIndicatorCount(
            requireFunction<fmi3GetNumberOfEventIndicatorsTYPE>(binary,
                                                                "fmi3GetNumberOfEventIndicators")),
        setTime(requireFunction<fmi3SetTimeTYPE>(binary, "fmi3SetTime")),
        setStates(requireFunction<fmi3SetContinuousStatesTYPE>(binary, "fmi3SetContinuousStates")),
        getStates(requireFunction<fmi3GetContinuousStatesTYPE>(binary, "fmi3GetContinuousStates")),
        getDerivatives(requireFunction<fmi3GetContinuousStateDerivativesTYPE>(
            binary,
            "fmi3GetContinuousStateDerivatives")),
        getEventIndicators(
            requireFunction<fmi3GetEventIndicatorsTYPE>(binary, "fmi3GetEventIndicators")),
        terminate(requireFunction<fmi3TerminateTYPE>(binary, "fmi3Terminate")),
        freeInstance(requireFunction<fmi3FreeInstanceTYPE>(binary, "fmi3FreeInstance")),
        completedStep(
            needsCompletedStep ?
                requireFunction<fmi3CompletedIntegratorStepTYPE>(binary,
                                                                 "fmi3CompletedIntegratorStep") :
                nullptr)
    {
    }

    fmi3EnterInitializationModeTYPE* enterInitialization;
    fmi3ExitInitializationModeTYPE* exitInitialization;
    fmi3EnterEventModeTYPE* enterEvent;
    fmi3UpdateDiscreteStatesTYPE* updateDiscreteStates;
    fmi3EnterContinuousTimeModeTYPE* enterContinuousTime;
    fmi3GetNumberOfContinuousStatesTYPE* getStateCount;
    fmi3GetNumberOfEventIndicatorsTYPE* getIndicatorCount;
    fmi3SetTimeTYPE* setTime;
    fmi3SetContinuousStatesTYPE* setStates;
    fmi3GetContinuousStatesTYPE* getStates;
    fmi3GetContinuousStateDerivativesTYPE* getDerivatives;
    fmi3GetEventIndicatorsTYPE* getEventIndicators;
    fmi3TerminateTYPE* terminate;
    fmi3FreeInstanceTYPE* freeInstance;
    fmi3CompletedIntegratorStepTYPE* completedStep;
};

ModelExchange::ModelExchange(const std::filesystem::path& directory, const std::string& name):
    ModelExchange(std::make_shared<const std::filesystem::path>(directory), name)
{
}

ModelExchange::ModelExchange(std::shared_ptr<const std::filesystem::path> directoryHandle,
                             const std::string& name): extraction(std::move(directoryHandle))
{
    if (!extraction) {
        throw std::invalid_argument("Missing FMI 3 model exchange extraction directory");
    }
    const auto& directory = *extraction;
    if (!model.load(directory / "modelDescription.xml")) {
        throw std::runtime_error(model.error());
    }
    const auto* info = model.interfaceInfo(InterfaceType::modelExchange);
    if (info == nullptr) {
        throw std::invalid_argument("FMU does not provide FMI 3 model exchange");
    }
    const auto completed = info->attributes.find("needsCompletedIntegratorStep");
    const bool needsCompletedStep = completed != info->attributes.end() &&
        (completed->second == "true" || completed->second == "1");
    for (const auto& variable : model.variables) {
        if (variable.type == "Clock" || variable.causality == "structuralParameter") {
            throw std::invalid_argument(
                "FMI 3 model exchange with clocks or structural parameters is unsupported");
        }
    }
    if (!binary.open(directory, model, InterfaceType::modelExchange)) {
        throw std::runtime_error(binary.error());
    }
    functions = std::make_unique<Functions>(binary, needsCompletedStep);
    std::string resource;
    const auto path = std::filesystem::absolute(directory / "resources");
    if (std::filesystem::is_directory(path)) {
        const auto utf8 = path.generic_u8string();
        resource.assign(reinterpret_cast<const char*>(utf8.data()), utf8.size());
        if (resource.back() != '/') {
            resource.push_back('/');
        }
    }
    instance = binary.function<fmi3InstantiateModelExchangeTYPE>(
        "fmi3InstantiateModelExchange")(name.c_str(),
                                        model.instantiationToken.c_str(),
                                        resource.empty() ? nullptr : resource.c_str(),
                                        fmi3False,
                                        fmi3True,
                                        this,
                                        &ModelExchange::logMessage);
    if (instance == nullptr) {
        throw std::runtime_error("FMI 3 model exchange instantiation failed");
    }
}

ModelExchange::~ModelExchange()
{
    try {
        if (state == State::continuous || state == State::event) {
            terminate();
        }
    }
    catch (...) {
        static_cast<void>(std::fputs("Failed to terminate FMI 3 model exchange\n", stderr));
    }
    logger = {};
    if (instance != nullptr) {
        functions->freeInstance(instance);
    }
}

void ModelExchange::setLogger(Logger callback)
{
    logger = std::move(callback);
}

bool ModelExchange::needsCompletedIntegratorStep() const
{
    return functions->completedStep != nullptr;
}

void ModelExchange::logMessage(fmi3InstanceEnvironment environment,
                               fmi3Status status,
                               fmi3String category,
                               fmi3String message) noexcept
{
    try {
        auto* self = static_cast<ModelExchange*>(environment);
        if (self != nullptr && self->logger) {
            self->logger(status,
                         category == nullptr ? "" : category,
                         message == nullptr ? "" : message);
        }
    }
    catch (...) {
        static_cast<void>(std::fputs("Failed to forward FMI 3 log message\n", stderr));
    }
}

void ModelExchange::check(fmi3Status status, std::string_view operation)
{
    if (status != fmi3OK && status != fmi3Warning) {
        state = State::error;
        throw StatusError(std::string(operation) + " failed with FMI status " +
                          std::to_string(static_cast<int>(status)));
    }
}

void ModelExchange::enterInitialization(double start, double stop)
{
    if (state != State::instantiated || !std::isfinite(start) || !std::isfinite(stop) ||
        stop < start) {
        throw std::invalid_argument("Invalid FMI 3 model exchange initialization interval");
    }
    check(functions->enterInitialization(instance, fmi3False, 0.0, start, fmi3True, stop),
          "fmi3EnterInitializationMode");
    state = State::initialization;
}

EventResult ModelExchange::updateDiscreteStates()
{
    EventResult result;
    for (int iteration = 0; iteration < 1000; ++iteration) {
        fmi3Boolean update{};
        fmi3Boolean terminateSimulation{};
        fmi3Boolean nominalsChanged{};
        fmi3Boolean valuesChanged{};
        fmi3Boolean nextDefined{};
        fmi3Float64 nextTime{};
        check(functions->updateDiscreteStates(instance,
                                              &update,
                                              &terminateSimulation,
                                              &nominalsChanged,
                                              &valuesChanged,
                                              &nextDefined,
                                              &nextTime),
              "fmi3UpdateDiscreteStates");
        result.statesChanged = result.statesChanged || valuesChanged;
        result.nominalsChanged = result.nominalsChanged || nominalsChanged;
        result.terminate = terminateSimulation;
        result.nextEventTime = nextDefined ? std::optional<double>(nextTime) : std::nullopt;
        if (result.terminate || !update) {
            return result;
        }
    }
    state = State::error;
    throw std::runtime_error("FMI 3 discrete state iteration did not converge");
}

EventResult ModelExchange::exitInitialization()
{
    if (state != State::initialization) {
        throw std::logic_error("FMI 3 model exchange is not initializing");
    }
    check(functions->exitInitialization(instance), "fmi3ExitInitializationMode");
    state = State::event;
    check(functions->getStateCount(instance, &states), "fmi3GetNumberOfContinuousStates");
    check(functions->getIndicatorCount(instance, &indicators), "fmi3GetNumberOfEventIndicators");
    return finishEventMode();
}

EventResult ModelExchange::enterEventMode(const std::function<void()>& applyInputs)
{
    requireContinuous();
    check(functions->enterEvent(instance), "fmi3EnterEventMode");
    state = State::event;
    if (applyInputs) {
        applyInputs();
    }
    return finishEventMode();
}

EventResult ModelExchange::finishEventMode()
{
    const auto result = updateDiscreteStates();
    if (!result.terminate) {
        check(functions->enterContinuousTime(instance), "fmi3EnterContinuousTimeMode");
        state = State::continuous;
    }
    return result;
}

void ModelExchange::requireContinuous() const
{
    if (state != State::continuous) {
        throw std::logic_error("FMI 3 model exchange is not in continuous-time mode");
    }
}

void ModelExchange::setTime(double time)
{
    requireContinuous();
    check(functions->setTime(instance, time), "fmi3SetTime");
}

void ModelExchange::setStates(std::span<const double> values)
{
    requireContinuous();
    if (values.size() != states) {
        throw std::invalid_argument("Incorrect FMI 3 continuous state count");
    }
    check(functions->setStates(instance, values.data(), values.size()), "fmi3SetContinuousStates");
}

void ModelExchange::getStates(std::span<double> values)
{
    requireContinuous();
    if (values.size() != states) {
        throw std::invalid_argument("Incorrect FMI 3 continuous state count");
    }
    check(functions->getStates(instance, values.data(), values.size()), "fmi3GetContinuousStates");
}

void ModelExchange::getDerivatives(std::span<double> values)
{
    requireContinuous();
    if (values.size() != states) {
        throw std::invalid_argument("Incorrect FMI 3 derivative count");
    }
    check(functions->getDerivatives(instance, values.data(), values.size()),
          "fmi3GetContinuousStateDerivatives");
}

void ModelExchange::getEventIndicators(std::span<double> values)
{
    requireContinuous();
    if (values.size() != indicators) {
        throw std::invalid_argument("Incorrect FMI 3 event indicator count");
    }
    check(functions->getEventIndicators(instance, values.data(), values.size()),
          "fmi3GetEventIndicators");
}

EventResult ModelExchange::completedIntegratorStep()
{
    requireContinuous();
    EventResult result;
    if (needsCompletedIntegratorStep()) {
        fmi3Boolean enter{};
        fmi3Boolean terminateSimulation{};
        check(functions->completedStep(instance, fmi3False, &enter, &terminateSimulation),
              "fmi3CompletedIntegratorStep");
        result.enterEvent = enter;
        result.terminate = terminateSimulation;
    }
    return result;
}

Value ModelExchange::get(const Variable& variable)
{
    if (state == State::terminated || state == State::error) {
        throw std::logic_error("FMI 3 model exchange cannot read variables in this state");
    }
    try {
        return getValue(binary, instance, variable);
    }
    catch (const StatusError&) {
        state = State::error;
        throw;
    }
}

void ModelExchange::set(const Variable& variable, const Value& value)
{
    if (state == State::terminated || state == State::error) {
        throw std::logic_error("FMI 3 model exchange cannot set variables in this state");
    }
    try {
        setValue(binary, instance, variable, value);
    }
    catch (const StatusError&) {
        state = State::error;
        throw;
    }
}

void ModelExchange::setFromString(const std::string& name, const std::string& value)
{
    const auto* variable = model.findVariable(name);
    if (variable == nullptr) {
        throw std::invalid_argument("Unknown FMI 3 variable: " + name);
    }
    set(*variable, parseValue(*variable, value));
}

void ModelExchange::terminate()
{
    if (state == State::continuous || state == State::event) {
        check(functions->terminate(instance), "fmi3Terminate");
        state = State::terminated;
    }
}

}  // namespace fmi3
