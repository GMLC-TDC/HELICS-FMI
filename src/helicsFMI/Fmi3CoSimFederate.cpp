/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#include "Fmi3CoSimFederate.hpp"

#include "FmiHelics.hpp"
#include "fmi/fmi_import/fmi3CoSimulation.h"
#include "fmi/fmi_import/fmi3ModelDescription.h"
#include "fmi3FunctionTypes.h"
#include "helics/application_api/FederateInfo.hpp"
#include "helics/application_api/helicsTypes.hpp"
#include "helics/core/CoreTypes.hpp"
#include "helics/core/helicsTime.hpp"
#include "helics/helics_enums.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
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
}  // namespace

Fmi3CoSimFederate::Fmi3CoSimFederate(std::string_view name,
                                     std::unique_ptr<fmi3::CoSimulation> fmu,
                                     const helics::FederateInfo& info):
    fed(name, info), instance(std::move(fmu))
{
    if (!instance) {
        throw std::invalid_argument("Missing FMI 3 co-simulation instance");
    }
    instance->setLogger(
        [this](fmi3Status status, std::string_view category, std::string_view text) {
            auto level = HELICS_LOG_LEVEL_DEBUG;
            if (status >= fmi3Error) {
                level = HELICS_LOG_LEVEL_ERROR;
            } else if (status == fmi3Warning) {
                level = HELICS_LOG_LEVEL_WARNING;
            }
            fed.logMessage(level, std::string(category) + ": " + std::string(text));
        });
}

void Fmi3CoSimFederate::configure(helics::Time step,
                                  const std::vector<std::string>& selectedInputs,
                                  const std::vector<std::string>& selectedOutputs)
{
    if (configured) {
        return;
    }
    if (step <= helics::timeZero) {
        throw std::invalid_argument("FMI 3 step size must be positive");
    }
    stepTime = step;
    timeUnits = instance->description().timeMapping();
    // Request each communication point explicitly, including shorter grants.
    fed.setProperty(HELICS_PROPERTY_TIME_PERIOD, helics::timeZero);
    const auto& variables = instance->description().variables;
    const auto resolve = [&](const std::vector<std::string>& names, bool input) {
        std::vector<const fmi3::Variable*> selected;
        const auto* const causality = input ? "input" : "output";
        if (names.empty()) {
            for (const auto& variable : variables) {
                if (variable.causality == causality) {
                    if (!fmi3::CoSimulation::supportsVariable(variable)) {
                        fed.logWarningMessage("Skipping unsupported FMI 3 variable: " +
                                              variable.name);
                        continue;
                    }
                    selected.push_back(&variable);
                }
            }
        } else {
            for (const auto& name : names) {
                const auto* variable = instance->description().findVariable(name);
                if (variable == nullptr || variable->causality != causality ||
                    !fmi3::CoSimulation::supportsVariable(*variable)) {
                    throw std::invalid_argument("Invalid or unsupported FMI 3 " +
                                                std::string(causality) + ": " + name);
                }
                selected.push_back(variable);
            }
        }
        for (const auto* variable : selected) {
            instance->validateVariable(*variable, input);
        }
        return selected;
    };
    const auto inputVariables = resolve(selectedInputs, true);
    const auto outputVariables = resolve(selectedOutputs, false);
    inputs.reserve(inputVariables.size());
    outputs.reserve(outputVariables.size());
    for (const auto* variable : inputVariables) {
        inputs.push_back(
            {.variable = variable,
             .input =
                 helics::Input(&fed, variable->name, helicsType(*variable), variable->units.unit)});
    }
    for (const auto* variable : outputVariables) {
        outputs.push_back({.variable = variable,
                           .publication = helics::Publication(
                               &fed, variable->name, helicsType(*variable), variable->units.unit)});
    }
    configured = true;
}

void Fmi3CoSimFederate::set(const std::string& name, const std::string& value)
{
    instance->setFromString(name, value);
}

bool Fmi3CoSimFederate::setFlag(const std::string& name, bool value)
{
    const int index = helics::getFlagIndex(name);
    if (index == HELICS_INVALID_OPTION_INDEX) {
        return false;
    }
    fed.setFlagOption(index, value);
    return true;
}

void Fmi3CoSimFederate::publishOutputs()
{
    for (auto& binding : outputs) {
        std::visit([&](const auto& value) { binding.publication.publish(value); },
                   toInterfaceValue(instance->get(*binding.variable), binding.variable->units));
    }
}

void Fmi3CoSimFederate::readInputs()
{
    for (auto& binding : inputs) {
        if (!binding.input.isUpdated()) {
            continue;
        }
        switch (helicsType(*binding.variable)) {
            case helics::DataType::HELICS_DOUBLE:
                instance->set(*binding.variable,
                              binding.variable->units.toModel(binding.input.getValue<double>()));
                break;
            case helics::DataType::HELICS_BOOL:
                instance->set(*binding.variable, binding.input.getValue<bool>());
                break;
            case helics::DataType::HELICS_STRING:
                instance->set(*binding.variable, binding.input.getValue<std::string>());
                break;
            default:
                instance->set(*binding.variable, binding.input.getValue<std::int64_t>());
                break;
        }
    }
}

bool Fmi3CoSimFederate::run(helics::Time stop)
{
    try {
        if (stop <= helics::timeZero) {
            stop = 30.0;
        }
        fed.enterInitializingMode();
        instance->enterInitialization(timeUnits.toModel(0.0),
                                      timeUnits.toModel(static_cast<double>(stop)));
        for (auto& binding : inputs) {
            std::visit([&](const auto& value) { binding.input.setDefault(value); },
                       toInterfaceValue(instance->get(*binding.variable), binding.variable->units));
        }
        publishOutputs();
        if (fed.enterExecutingMode(helics::IterationRequest::ITERATE_IF_NEEDED) ==
            helics::IterationResult::ITERATING) {
            readInputs();
            fed.enterExecutingMode();
        }
        instance->exitInitialization();
        publishOutputs();
        readInputs();
        helics::Time current = helics::timeZero;
        while (current < stop) {
            const auto target = std::min(current + stepTime, stop);
            const auto granted = fed.requestTime(target);
            if (granted <= current || granted > stop) {
                throw std::runtime_error("HELICS did not grant a valid FMI 3 communication time");
            }
            const auto result =
                instance->step(timeUnits.toModel(static_cast<double>(current)),
                               static_cast<double>(granted - current) / timeUnits.factor);
            current = granted;
            publishOutputs();
            if (result.terminateRequested) {
                break;
            }
            if (current < stop) {
                readInputs();
            }
        }
        instance->terminate();
        fed.finalize();
        return true;
    }
    catch (const std::exception& error) {
        try {
            fed.localError(56, error.what());
            fed.finalize();
        }
        catch (...) {
            static_cast<void>(
                std::fputs("Failed to finalize FMI 3 federate after error\n", stderr));
        }
        return false;
    }
}
}  // namespace helicsfmi
