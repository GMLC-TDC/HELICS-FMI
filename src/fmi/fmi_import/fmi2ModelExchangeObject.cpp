/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC.  See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "fmi/fmi_import/fmiEnumDefinitions.h"
#include "fmi/fmi_import/fmiImport.h"
#include "fmi/fmi_import/fmiInfo.h"
#include "fmi2FunctionTypes.h"
#include "fmi2TypesPlatform.h"
#include "fmiObjects.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

fmi2ModelExchangeObject::fmi2ModelExchangeObject(
    const std::string& fmuname,
    fmi2Component cmp,
    std::shared_ptr<const FmiInfo> keyInfo,
    std::shared_ptr<const fmiCommonFunctions> comFunc,
    std::shared_ptr<const fmiModelExchangeFunctions> meFunc):
    fmi2Object(fmuname, cmp, std::move(keyInfo), std::move(comFunc)),
    ModelExchangeFunctions(std::move(meFunc))
{
    numIndicators = info->getCounts(fmiVariableType::event);
    numStates = info->getCounts(fmiVariableType::state);
}

void fmi2ModelExchangeObject::setMode(FmuMode mode)
{
    if (mode == currentMode) {
        return;
    }
    if (mode == FmuMode::CONTINUOUS_TIME) {
        if (currentMode == FmuMode::INSTANTIATED || currentMode == FmuMode::INITIALIZATION) {
            // Exiting initialization enters Event Mode for Model Exchange.
            fmi2Object::setMode(FmuMode::EVENT);
        }
        if (currentMode != FmuMode::EVENT) {
            throw fmiErrorException();
        }
        const auto eventInfo = finishEventIteration();
        if (eventInfo.terminateSimulation != 0) {
            throw fmiErrorException();
        }
        return;
    }
    if (currentMode == FmuMode::CONTINUOUS_TIME && mode == FmuMode::EVENT) {
        auto ret = ModelExchangeFunctions->fmi2EnterEventMode(comp);
        handleNonOKReturnValues(ret);
        currentMode = mode;
        return;
    }
    fmi2Object::setMode(mode);
}

fmi2EventInfo fmi2ModelExchangeObject::finishEventIteration()
{
    if (currentMode != FmuMode::EVENT) {
        throw fmiErrorException();
    }
    fmi2EventInfo result{};
    for (int iteration = 0; iteration < 1000; ++iteration) {
        fmi2EventInfo update{};
        newDiscreteStates(&update);
        result.nominalsOfContinuousStatesChanged =
            (result.nominalsOfContinuousStatesChanged != fmi2False ||
             update.nominalsOfContinuousStatesChanged != fmi2False) ?
            fmi2True :
            fmi2False;
        result.valuesOfContinuousStatesChanged =
            (result.valuesOfContinuousStatesChanged != fmi2False ||
             update.valuesOfContinuousStatesChanged != fmi2False) ?
            fmi2True :
            fmi2False;
        result.newDiscreteStatesNeeded = update.newDiscreteStatesNeeded;
        result.terminateSimulation = update.terminateSimulation;
        result.nextEventTimeDefined = update.nextEventTimeDefined;
        result.nextEventTime = update.nextEventTime;
        if (result.terminateSimulation != 0) {
            return result;
        }
        if (result.newDiscreteStatesNeeded == 0) {
            handleNonOKReturnValues(ModelExchangeFunctions->fmi2EnterContinuousTimeMode(comp));
            currentMode = FmuMode::CONTINUOUS_TIME;
            return result;
        }
    }
    throw fmiErrorException();
}

void fmi2ModelExchangeObject::newDiscreteStates(fmi2EventInfo* fmi2eventInfo)
{
    auto ret = ModelExchangeFunctions->fmi2NewDiscreteStates(comp, fmi2eventInfo);
    if (ret != fmi2Status::fmi2OK) {
        handleNonOKReturnValues(ret);
    }
}
void fmi2ModelExchangeObject::completedIntegratorStep(fmi2Boolean noSetFMUStatePriorToCurrentPoint,
                                                      fmi2Boolean* enterEventMode,
                                                      fmi2Boolean* terminatesSimulation)
{
    auto ret = ModelExchangeFunctions->fmi2CompletedIntegratorStep(comp,
                                                                   noSetFMUStatePriorToCurrentPoint,
                                                                   enterEventMode,
                                                                   terminatesSimulation);
    if (ret != fmi2Status::fmi2OK) {
        handleNonOKReturnValues(ret);
    }
}
void fmi2ModelExchangeObject::setTime(fmi2Real time)
{
    auto ret = ModelExchangeFunctions->fmi2SetTime(comp, time);
    if (ret != fmi2Status::fmi2OK) {
        handleNonOKReturnValues(ret);
    }
}
void fmi2ModelExchangeObject::setStates(const fmi2Real states[])
{
    auto ret = ModelExchangeFunctions->fmi2SetContinuousStates(comp, states, numStates);
    if (ret != fmi2Status::fmi2OK) {
        handleNonOKReturnValues(ret);
    }
}
void fmi2ModelExchangeObject::getDerivatives(fmi2Real derivatives[]) const
{
    auto ret = ModelExchangeFunctions->fmi2GetDerivatives(comp, derivatives, numStates);
    if (ret != fmi2Status::fmi2OK) {
        handleNonOKReturnValues(ret);
    }
}
void fmi2ModelExchangeObject::getEventIndicators(fmi2Real eventIndicators[]) const
{
    auto ret = ModelExchangeFunctions->fmi2GetEventIndicators(comp, eventIndicators, numIndicators);
    if (ret != fmi2Status::fmi2OK) {
        handleNonOKReturnValues(ret);
    }
}
void fmi2ModelExchangeObject::getStates(fmi2Real states[]) const
{
    auto ret = ModelExchangeFunctions->fmi2GetContinuousStates(comp, states, numStates);
    if (ret != fmi2Status::fmi2OK) {
        handleNonOKReturnValues(ret);
    }
}
void fmi2ModelExchangeObject::getNominalsOfContinuousStates(fmi2Real nominalValues[]) const
{
    auto ret =
        ModelExchangeFunctions->fmi2GetNominalsOfContinuousStates(comp, nominalValues, numStates);
    if (ret != fmi2Status::fmi2OK) {
        handleNonOKReturnValues(ret);
    }
}

std::vector<std::string> fmi2ModelExchangeObject::getStateNames() const
{
    return info->getVariableNames("state");
}
