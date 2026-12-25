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
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
std::vector<fmi2ValueReference> derivativeReferences(const std::vector<FmiVariable>& vars,
                                                     int order)
{
    if (order < 1) {
        throw std::invalid_argument("Derivative order must be positive");
    }
    std::vector<fmi2ValueReference> refs;
    refs.reserve(vars.size());
    for (const auto& var : vars) {
        if (var.type != +fmi_variable_type::real) {
            throw std::invalid_argument("Derivatives require real variables");
        }
        refs.push_back(var.vRef);
    }
    return refs;
}
}  // namespace

fmi2CoSimObject::fmi2CoSimObject(const std::string& fmuname,
                                 fmi2Component cmp,
                                 std::shared_ptr<const FmiInfo> keyInfo,
                                 std::shared_ptr<const fmiCommonFunctions> comFunc,
                                 std::shared_ptr<const fmiCoSimFunctions> csFunc):
    fmi2Object(fmuname, cmp, std::move(keyInfo), std::move(comFunc)),
    CoSimFunctions(std::move(csFunc))
{
}

void fmi2CoSimObject::setInputDerivatives(int order, const fmi2Real dIdt[])
{
    if (!CoSimFunctions->fmi2SetRealInputDerivatives) {
        throw std::runtime_error("FMI 2 input derivatives are not available");
    }
    const auto refs = derivativeReferences(activeInputs, order);
    const std::vector<fmi2Integer> orders(refs.size(), order);
    auto ret = CoSimFunctions->fmi2SetRealInputDerivatives(
        comp, refs.data(), refs.size(), orders.data(), dIdt);
    if (ret != fmi2Status::fmi2OK) {
        handleNonOKReturnValues(ret);
    }
}
void fmi2CoSimObject::getOutputDerivatives(int order, fmi2Real dOdt[]) const
{
    if (!CoSimFunctions->fmi2GetRealOutputDerivatives) {
        throw std::runtime_error("FMI 2 output derivatives are not available");
    }
    const auto refs = derivativeReferences(activeOutputs, order);
    const std::vector<fmi2Integer> orders(refs.size(), order);
    auto ret = CoSimFunctions->fmi2GetRealOutputDerivatives(
        comp, refs.data(), refs.size(), orders.data(), dOdt);
    if (ret != fmi2Status::fmi2OK) {
        handleNonOKReturnValues(ret);
    }
}
void fmi2CoSimObject::doStep(fmi2Real currentCommunicationPoint,
                             fmi2Real communicationStepSize,
                             bool noSetFMUStatePriorToCurrentPoint)
{
    if (stepPending) {
        throw std::runtime_error("FMI 2 step is still pending");
    }
    auto ret = CoSimFunctions->fmi2DoStep(comp,
                                          currentCommunicationPoint,
                                          communicationStepSize,
                                          noSetFMUStatePriorToCurrentPoint ? fmi2True : fmi2False);
    if (ret != fmi2Status::fmi2OK) {
        if (ret == fmi2Status::fmi2Pending) {
            stepPending = true;
        } else {
            handleNonOKReturnValues(ret);
        }
    } else {
        stepPending = false;
    }
}
void fmi2CoSimObject::cancelStep()
{
    if (!stepPending || !CoSimFunctions->fmi2CancelStep) {
        throw std::runtime_error("FMI 2 step cancellation is not available");
    }
    auto ret = CoSimFunctions->fmi2CancelStep(comp);
    if (ret != fmi2Status::fmi2OK) {
        handleNonOKReturnValues(ret);
    }
    if (ret == fmi2Status::fmi2OK || ret == fmi2Status::fmi2Warning) {
        stepPending = false;
    }
}

fmi2Real fmi2CoSimObject::getLastStepTime() const
{
    if (!CoSimFunctions->fmi2GetRealStatus) {
        throw std::runtime_error("FMI 2 real status is not available");
    }
    fmi2Real lastTime;
    auto ret =
        CoSimFunctions->fmi2GetRealStatus(comp, fmi2StatusKind::fmi2LastSuccessfulTime, &lastTime);
    if (ret != fmi2Status::fmi2OK) {
        handleNonOKReturnValues(ret);
    }
    return lastTime;
}

bool fmi2CoSimObject::isPending()
{
    if (stepPending) {
        if (!CoSimFunctions->fmi2GetStatus) {
            throw std::runtime_error("FMI 2 asynchronous status is not available");
        }
        fmi2Status status;
        auto ret = CoSimFunctions->fmi2GetStatus(comp, fmi2StatusKind::fmi2DoStepStatus, &status);
        if (ret != fmi2Status::fmi2OK) {
            handleNonOKReturnValues(ret);
        }
        if (status == fmi2Status::fmi2Pending) {
            return true;
        }
        stepPending = false;
        handleNonOKReturnValues(status);
        return false;
    }
    return false;
}

std::string fmi2CoSimObject::getStatus() const
{
    if (stepPending) {
        if (!CoSimFunctions->fmi2GetStringStatus) {
            throw std::runtime_error("FMI 2 string status is not available");
        }
        fmi2String status;
        auto ret =
            CoSimFunctions->fmi2GetStringStatus(comp, fmi2StatusKind::fmi2PendingStatus, &status);
        if (ret != fmi2Status::fmi2OK) {
            handleNonOKReturnValues(ret);
        }
        return status != nullptr ? std::string{status} : std::string{};
    }
    return "";
}

void fmi2CoSimObject::setMode(FmuMode mode)
{
    // handle a few mixed modes
    if (mode == FmuMode::CONTINUOUS_TIME) {
        mode = FmuMode::STEP;
    }
    if (mode == FmuMode::EVENT) {
        mode = FmuMode::STEP;
    }
    fmi2Object::setMode(mode);
}
