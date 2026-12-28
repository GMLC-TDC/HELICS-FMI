/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC.  See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "FmiModelExchangeFederate.hpp"

#include "FmiHelics.hpp"
#include "fmi/fmi_import/fmi3ModelDescription.h"
#include "fmi/fmi_import/fmi3ModelExchange.h"
#include "fmi/fmi_import/fmi3ValueAccess.h"
#include "fmi/fmi_import/fmiEnumDefinitions.h"
#include "fmi/fmi_import/fmiImport.h"
#include "fmi/fmi_import/fmiInfo.h"
#include "fmi/fmi_import/fmiObjects.h"
#include "helics/application_api/Federate.hpp"
#include "helics/application_api/FederateInfo.hpp"
#include "helics/application_api/helicsTypes.hpp"
#include "helics/core/CoreTypes.hpp"
#include "helics/core/helicsTime.hpp"
#include "helics/helics_enums.h"
#include "solvers/ModelExchangeIntegrator.h"
#include "solvers/SolverMode.hpp"
#include "solvers/solver_definitions.hpp"
#include "utilities/MatrixData.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <fmi2FunctionTypes.h>
#include <fmi2TypesPlatform.h>
#include <fmi3FunctionTypes.h>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace helicsfmi {
namespace {
    helics::DataType helicsType(const fmi3::Variable& variable)
    {
        if (variable.type == "Float32" || variable.type == "Float64") {
            return helics::DataType::HELICS_DOUBLE;
        }
        if (variable.type == "Boolean") {
            return helics::DataType::HELICS_BOOL;
        }
        if (variable.type == "String") {
            return helics::DataType::HELICS_STRING;
        }
        return helics::DataType::HELICS_INT;
    }

    griddyn::ExchangeEvent exchangeEvent(const fmi2EventInfo& info)
    {
        return {.enterEvent = false,
                .terminate = static_cast<bool>(info.terminateSimulation),
                .nextTime = (info.nextEventTimeDefined != 0) ?
                    std::optional<double>(info.nextEventTime) :
                    std::nullopt};
    }

    griddyn::ExchangeEvent exchangeEvent(const fmi3::EventResult& info)
    {
        return {.enterEvent = info.enterEvent,
                .terminate = info.terminate,
                .nextTime = info.nextEventTime};
    }
}  // namespace

FmiModelExchangeFederate::FmiModelExchangeFederate(const std::string& name,
                                                   const std::string& fmu,
                                                   const helics::FederateInfo& fedInfo):
    fed(name, fedInfo)
{
    loadModel(fmu, name);
}

FmiModelExchangeFederate::FmiModelExchangeFederate(const std::string& name,
                                                   std::shared_ptr<fmi2ModelExchangeObject> obj,
                                                   const helics::FederateInfo& fedInfo)
try: fed(name, fedInfo), me(std::move(obj)) {
    loadFMUInformation();
}
catch (const std::exception& e) {
    std::cout << "error in constructor of federate:" << e.what() << '\n';
    std::cout.flush();
    throw;
}

FmiModelExchangeFederate::FmiModelExchangeFederate(const std::string& name,
                                                   std::unique_ptr<fmi3::ModelExchange> obj,
                                                   const helics::FederateInfo& fedInfo):
    fed(name, fedInfo), me3(std::move(obj))
{
    loadFMUInformation();
}

FmiModelExchangeFederate::FmiModelExchangeFederate(const std::string& name,
                                                   helics::CoreApp& core,
                                                   const std::string& fmu,
                                                   const helics::FederateInfo& fedInfo):
    fed(name, core, fedInfo)
{
    loadModel(fmu, name);
}

FmiModelExchangeFederate::FmiModelExchangeFederate(const std::string& name,
                                                   std::shared_ptr<fmi2ModelExchangeObject> obj,
                                                   helics::CoreApp& core,
                                                   const helics::FederateInfo& fedInfo)
try: fed(name, core, fedInfo), me(std::move(obj)) {
    loadFMUInformation();
}
catch (const std::exception& e) {
    std::cout << "error in constructor of federate:" << e.what() << '\n';
    std::cout.flush();
    throw;
}

FmiModelExchangeFederate::~FmiModelExchangeFederate()
{
    if (me) {
        me->setLoggingCallback({});
    }
}

void FmiModelExchangeFederate::loadModel(const std::string& fmu, const std::string& name)
{
    FmiLibrary library;
    library.deleteFMUdirectory();
    if (library.loadFMU(fmu)) {
        me = library.createModelExchangeObject(name);
    } else if (library.getErrorCode() == FmiInfo::unsupportedVersion &&
               library.getInfo()->getString("fmiVersion") == "3.0") {
        me3 = std::make_unique<fmi3::ModelExchange>(library.shareExtractionDirectory(), name);
    } else {
        throw std::runtime_error("Unable to load model exchange FMU: " + fmu);
    }
    loadFMUInformation();
}

void FmiModelExchangeFederate::loadFMUInformation()
{
    if (me) {
        me->getLogger()->setLoggerCallback(
            [this](std::string_view category, std::string_view message) {
                fed.logMessage(fmiCategory2HelicsLogLevel(category), message);
            });
        input_list = me->getInputNames();
        output_list = me->getOutputNames();
    } else if (me3) {
        me3->setLogger(
            [this](fmi3Status status, std::string_view category, std::string_view message) {
                auto level = HELICS_LOG_LEVEL_DEBUG;
                if (status >= fmi3Error) {
                    level = HELICS_LOG_LEVEL_ERROR;
                } else if (status == fmi3Warning) {
                    level = HELICS_LOG_LEVEL_WARNING;
                }
                fed.logMessage(level, std::string(category) + ": " + std::string(message));
            });
        for (const auto& variable : me3->description().variables) {
            if (fmi3::supportsVariable(variable)) {
                if (variable.causality == "input") {
                    input_list.push_back(variable.name);
                } else if (variable.causality == "output") {
                    output_list.push_back(variable.name);
                }
            }
        }
    } else {
        throw std::invalid_argument("Missing model exchange instance");
    }
}

void FmiModelExchangeFederate::configure(helics::Time step, helics::Time startTime)
{
    if (configured) {
        return;
    }
    timeBias = startTime;
    logLevel = fed.getIntegerProperty(HELICS_PROPERTY_INT_LOG_LEVEL);
    if (me) {
        me->setInputVariables(input_list);
        me->setOutputVariables(output_list);
        if (me->inputSize() != static_cast<int>(input_list.size()) ||
            me->outputSize() != static_cast<int>(output_list.size())) {
            throw std::invalid_argument("Invalid FMI 2 model exchange input or output");
        }
        inputs.reserve(input_list.size());
        pubs.reserve(output_list.size());
        for (std::size_t index = 0; index < input_list.size(); ++index) {
            const auto& variable = me->getInput(static_cast<int>(index));
            inputUnits.push_back(me->fmuInformation().unitMapping(variable));
            inputs.emplace_back(&fed,
                                input_list[index],
                                getHelicsType(variable.type),
                                inputUnits.back().unit);
        }
        for (std::size_t index = 0; index < output_list.size(); ++index) {
            const auto& variable = me->getOutput(static_cast<int>(index));
            outputUnits.push_back(me->fmuInformation().unitMapping(variable));
            pubs.emplace_back(&fed,
                              output_list[index],
                              getHelicsType(variable.type),
                              outputUnits.back().unit);
        }
        if (step <= helics::timeZero) {
            step = me->fmuInformation().getExperiment().stepSize;
        }
    } else {
        timeUnits = me3->description().timeMapping();
        std::unordered_map<std::string_view, const fmi3::Variable*> variables;
        for (const auto& variable : me3->description().variables) {
            if (variable.causality == "input" || variable.causality == "output") {
                variables.emplace(variable.name, &variable);
            }
        }
        const auto resolve = [&](const std::vector<std::string>& names,
                                 std::string_view causality) {
            std::vector<const fmi3::Variable*> selected;
            selected.reserve(names.size());
            for (const auto& name : names) {
                const auto found = variables.find(name);
                if (found == variables.end() || found->second->causality != causality ||
                    !fmi3::supportsVariable(*found->second)) {
                    throw std::invalid_argument("Invalid FMI 3 model exchange variable: " + name);
                }
                me3->validateVariable(*found->second, causality == "input");
                selected.push_back(found->second);
            }
            return selected;
        };
        inputs3 = resolve(input_list, "input");
        outputs3 = resolve(output_list, "output");
        inputs.reserve(inputs3.size());
        pubs.reserve(outputs3.size());
        for (const auto* variable : inputs3) {
            inputs.emplace_back(&fed, variable->name, helicsType(*variable), variable->units.unit);
        }
        for (const auto* variable : outputs3) {
            pubs.emplace_back(&fed, variable->name, helicsType(*variable), variable->units.unit);
        }
    }
    if (step <= helics::timeZero) {
        auto tstep = fed.getTimeProperty(HELICS_PROPERTY_TIME_PERIOD);
        step = (tstep > helics::timeEpsilon) ? tstep : helics::Time(0.2);
    }
    fed.setProperty(HELICS_PROPERTY_TIME_PERIOD, helics::timeZero);
    stepTime = step;
    configured = true;
}

void FmiModelExchangeFederate::setInputs(std::vector<std::string> input_names)
{
    input_list = std::move(input_names);
}
void FmiModelExchangeFederate::setOutputs(std::vector<std::string> output_names)
{
    output_list = std::move(output_names);
}
void FmiModelExchangeFederate::setConnections(std::vector<std::string> conn)
{
    connections = std::move(conn);
}

void FmiModelExchangeFederate::addInput(const std::string& input_name)
{
    input_list.push_back(input_name);
}

void FmiModelExchangeFederate::addOutput(const std::string& output_name)
{
    output_list.push_back(output_name);
}

void FmiModelExchangeFederate::addConnection(const std::string& conn)
{
    connections.push_back(conn);
}

bool FmiModelExchangeFederate::setFlag(const std::string& flag, bool val)
{
    if (me && me->setFlag(flag, val)) {
        return true;
    }
    const int param = helics::getFlagIndex(flag);
    if (param != HELICS_INVALID_OPTION_INDEX) {
        fed.setFlagOption(param, val);
        return true;
    }
    return false;
}

void FmiModelExchangeFederate::logMessage(int helicsLogLevel, std::string_view message)
{
    fed.logMessage(helicsLogLevel, message);
}

void FmiModelExchangeFederate::setFmi3(const std::string& name, const std::string& value)
{
    me3->setFromString(name, value);
}

void FmiModelExchangeFederate::publishOutputs()
{
    for (std::size_t index = 0; index < pubs.size(); ++index) {
        if (me) {
            publishOutput(pubs[index],
                          me.get(),
                          index,
                          logLevel >= HELICS_LOG_LEVEL_DATA,
                          outputUnits[index]);
        } else {
            std::visit([&](const auto& value) { pubs[index].publish(value); },
                       toInterfaceValue(me3->get(*outputs3[index]), outputs3[index]->units));
        }
    }
}

bool FmiModelExchangeFederate::inputsUpdated() const
{
    return std::ranges::any_of(inputs, [](const auto& input) { return input.isUpdated(); });
}

void FmiModelExchangeFederate::readInputs()
{
    for (std::size_t index = 0; index < inputs.size(); ++index) {
        if (me) {
            grabInput(inputs[index],
                      me.get(),
                      index,
                      logLevel >= HELICS_LOG_LEVEL_DATA,
                      inputUnits[index]);
        } else if (inputs[index].isUpdated()) {
            const auto& variable = *inputs3[index];
            switch (helicsType(variable)) {
                case helics::DataType::HELICS_DOUBLE:
                    me3->set(variable, variable.units.toModel(inputs[index].getValue<double>()));
                    break;
                case helics::DataType::HELICS_BOOL:
                    me3->set(variable, inputs[index].getValue<bool>());
                    break;
                case helics::DataType::HELICS_STRING:
                    me3->set(variable, inputs[index].getValue<std::string>());
                    break;
                default:
                    me3->set(variable, inputs[index].getValue<std::int64_t>());
                    break;
            }
        }
    }
}

void FmiModelExchangeFederate::terminateModel()
{
    if (me) {
        me->setMode(FmuMode::TERMINATED);
    } else {
        me3->terminate();
    }
}

void FmiModelExchangeFederate::setPoint(double time, std::span<const double> states)
{
    if (me) {
        me->setTime(time);
        if (!states.empty()) {
            me->setStates(states.data());
        }
    } else {
        me3->setTime(time);
        if (!states.empty()) {
            me3->setStates(states);
        }
    }
}

void FmiModelExchangeFederate::getStates(std::span<double> states)
{
    if (!states.empty()) {
        if (me) {
            me->getStates(states.data());
        } else {
            me3->getStates(states);
        }
    }
}

void FmiModelExchangeFederate::getDerivatives(std::span<double> values)
{
    if (!values.empty()) {
        if (me) {
            me->getDerivatives(values.data());
        } else {
            me3->getDerivatives(values);
        }
    }
}

void FmiModelExchangeFederate::getEventIndicators(std::span<double> values)
{
    if (!values.empty()) {
        if (me) {
            me->getEventIndicators(values.data());
        } else {
            me3->getEventIndicators(values);
        }
    }
}

bool FmiModelExchangeFederate::run(helics::Time stop)
{
    try {
        return runSimulation(stop);
    }
    catch (const std::exception& error) {
        try {
            fed.localError(56, error.what());
            fed.finalize();
        }
        catch (...) {
            static_cast<void>(
                std::fputs("Failed to finalize model exchange federate after error\n", stderr));
        }
        return false;
    }
}

bool FmiModelExchangeFederate::runSimulation(helics::Time stop)
{
    if (!configured) {
        throw std::logic_error("Model exchange federate is not configured");
    }
    if (stop <= helics::timeZero && me) {
        stop = me->fmuInformation().getExperiment().stopTime;
    }
    if (stop <= helics::timeZero) {
        stop = 30.0;
    }
    // CVODE uses the FMU's time coordinate, so derivatives and scheduled
    // events from the FMU can be passed through in their native units.
    const auto start = timeUnits.toModel(static_cast<double>(timeBias));
    const auto end = timeUnits.toModel(static_cast<double>(timeBias + stop));
    fed.enterInitializingMode();
    if (me) {
        me->setupExperiment(false, 0.0, start, true, end);
        me->setMode(FmuMode::INITIALIZATION);
    } else {
        me3->enterInitialization(start, end);
    }
    for (std::size_t index = 0; index < inputs.size(); ++index) {
        if (me) {
            setDefault(inputs[index], me.get(), index, inputUnits[index]);
        } else {
            std::visit([&](const auto& value) { inputs[index].setDefault(value); },
                       toInterfaceValue(me3->get(*inputs3[index]), inputs3[index]->units));
        }
    }
    publishOutputs();
    if (fed.enterExecutingMode(helics::IterationRequest::ITERATE_IF_NEEDED) ==
        helics::IterationResult::ITERATING) {
        readInputs();
        fed.enterExecutingMode();
    }

    griddyn::ExchangeEvent initial;
    if (me) {
        me->setMode(FmuMode::EVENT);
        initial = exchangeEvent(me->finishEventIteration());
    } else {
        initial = exchangeEvent(me3->exitInitialization());
    }
    if (initial.terminate) {
        terminateModel();
        fed.finalize();
        return true;
    }

    griddyn::ExchangeCallbacks callbacks;
    callbacks.states = me ? me->getNumberOfStates() : me3->stateCount();
    callbacks.indicators = me ? me->getNumberOfIndicators() : me3->indicatorCount();
    callbacks.setPoint = [this](double time, std::span<const double> states) {
        setPoint(time, states);
    };
    callbacks.getStates = [this](std::span<double> states) { getStates(states); };
    callbacks.derivatives = [this](std::span<double> values) { getDerivatives(values); };
    callbacks.eventIndicators = [this](std::span<double> values) { getEventIndicators(values); };
    if (me &&
        !me->fmuInformation().checkFlag(fmuCapabilityFlags::completedIntegratorStepNotNeeded,
                                        fmu_type::modelExchange)) {
        callbacks.completedStep = [this]() -> griddyn::ExchangeEvent {
            fmi2Boolean enter{};
            fmi2Boolean terminate{};
            me->completedIntegratorStep(fmi2False, &enter, &terminate);
            return {.enterEvent = static_cast<bool>(enter),
                    .terminate = static_cast<bool>(terminate),
                    .nextTime = std::nullopt};
        };
    } else if (me3 && me3->needsCompletedIntegratorStep()) {
        callbacks.completedStep = [this]() {
            return exchangeEvent(me3->completedIntegratorStep());
        };
    }
    callbacks.handleEvent = [this](const std::function<void()>& applyInputs) {
        if (!me) {
            return exchangeEvent(me3->enterEventMode(applyInputs));
        }
        me->setMode(FmuMode::EVENT);
        if (applyInputs) {
            applyInputs();
        }
        return exchangeEvent(me->finishEventIteration());
    };
    griddyn::ModelExchangeIntegrator integrator(std::move(callbacks));
    integrator.initialize(start, initial.nextTime);
    const auto applyInputs = [this]() { readInputs(); };
    if (!(inputsUpdated() ? integrator.inputEvent(applyInputs) : integrator.advance(start))) {
        terminateModel();
        fed.finalize();
        return true;
    }
    publishOutputs();
    helics::Time current = helics::timeZero;
    while (current < stop) {
        const auto granted = fed.requestTime(std::min(current + stepTime, stop));
        if (granted <= current || granted > stop) {
            throw std::runtime_error("HELICS did not grant a valid model exchange time");
        }
        if (!integrator.advance(timeUnits.toModel(static_cast<double>(timeBias + granted)))) {
            break;
        }
        current = granted;
        if (inputsUpdated() && !integrator.inputEvent(applyInputs)) {
            break;
        }
        publishOutputs();
    }
    terminateModel();
    fed.finalize();
    return true;
}

solver_index_type
    FmiModelExchangeFederate::jacobianSize([[maybe_unused]] const griddyn::SolverMode& sMode) const
{
    return 0;
}

void FmiModelExchangeFederate::guessCurrentValue([[maybe_unused]] double time,
                                                 double state[],
                                                 double dstate_dt[],
                                                 [[maybe_unused]] const griddyn::SolverMode& sMode)
{
    const auto count = me ? me->getNumberOfStates() : me3->stateCount();
    if (hasDifferential(sMode) || !isDynamic(sMode)) {
        getStates({state, count});
        if (hasDifferential(sMode)) {
            getDerivatives({dstate_dt, count});
        }
    }
}

int FmiModelExchangeFederate::residualFunction(double time,
                                               const double state[],
                                               const double dstate_dt[],
                                               double resid[],
                                               const griddyn::SolverMode& sMode) noexcept

{
    if (hasDifferential(sMode)) {
        const int result = derivativeFunction(time, state, resid, sMode);
        if (result != 0) {
            return result;
        }
        const auto count = me ? me->getNumberOfStates() : me3->stateCount();
        for (std::size_t ii = 0; ii < count; ++ii) {
            resid[ii] -= dstate_dt[ii];
        }
    } else if (!isDynamic(sMode)) {
        return derivativeFunction(time, state, resid, sMode);
    }
    return 0;
}

int FmiModelExchangeFederate::derivativeFunction(
    double time,
    const double state[],
    double dstate_dt[],
    [[maybe_unused]] const griddyn::SolverMode& sMode) noexcept
{
    try {
        const auto count = me ? me->getNumberOfStates() : me3->stateCount();
        setPoint(time, {state, count});
        getDerivatives({dstate_dt, count});
        return 0;
    }
    catch (...) {
        return -1;
    }
}

int FmiModelExchangeFederate::algUpdateFunction([[maybe_unused]] double time,
                                                [[maybe_unused]] const double state[],
                                                [[maybe_unused]] double update[],
                                                [[maybe_unused]] const griddyn::SolverMode& sMode,
                                                [[maybe_unused]] double alpha) noexcept
{
    return 0;
}

int FmiModelExchangeFederate::jacobianFunction(
    [[maybe_unused]] double time,
    [[maybe_unused]] const double state[],
    [[maybe_unused]] const double dstate_dt[],
    [[maybe_unused]] MatrixData<double>& matrix,
    [[maybe_unused]] double jacConst,
    [[maybe_unused]] const griddyn::SolverMode& sMode) noexcept
{
    return 0;
}

int FmiModelExchangeFederate::rootFindingFunction(
    double time,
    const double state[],
    [[maybe_unused]] const double dstate_dt[],
    double roots[],
    [[maybe_unused]] const griddyn::SolverMode& sMode) noexcept
{
    try {
        const auto stateCount = me ? me->getNumberOfStates() : me3->stateCount();
        const auto indicatorCount = me ? me->getNumberOfIndicators() : me3->indicatorCount();
        setPoint(time, {state, stateCount});
        getEventIndicators({roots, indicatorCount});
        return 0;
    }
    catch (...) {
        return -1;
    }
}

int FmiModelExchangeFederate::dynAlgebraicSolve(
    [[maybe_unused]] double time,
    [[maybe_unused]] const double diffState[],
    [[maybe_unused]] const double deriv[],
    [[maybe_unused]] const griddyn::SolverMode& sMode) noexcept
{
    return 0;
}

}  // namespace helicsfmi
