/*
Copyright (c) 2017-2023,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC.  See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "fmi/fmi_import/fmiEnumDefinitions.h"
#include "fmi/fmi_import/fmiImport.h"
#include "fmi/fmi_import/fmiInfo.h"
#include "fmi/fmi_import/fmiObjects.h"
#include "fmi2FunctionTypes.h"
#include "fmi2TypesPlatform.h"

#include "gtest/gtest.h"
#include <cstddef>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
std::shared_ptr<FmiInfo> referenceInfo(const char* model)
{
    auto info = std::make_shared<FmiInfo>();
    auto file = std::filesystem::path(TEST_DIR) / "../../ThirdParty/reference" / model / "FMI2.xml";
    if (info->loadFile(file.string()) != 0) {
        throw std::runtime_error("Unable to load reference model description");
    }
    return info;
}
}  // namespace

TEST(wrapper, integerBatchUsesSetter)
{
    auto common = std::make_shared<fmiCommonFunctions>();
    int gets = 0;
    int sets = 0;
    common->fmi2GetInteger = [&](auto, const auto* refs, size_t n, auto* values) {
        ++gets;
        EXPECT_EQ(n, 2U);
        EXPECT_EQ(refs[0], 0U);
        values[0] = 12;
        values[1] = 13;
        return fmi2OK;
    };
    common->fmi2SetInteger = [&](auto, const auto* refs, size_t n, const auto* values) {
        ++sets;
        EXPECT_EQ(n, 2U);
        EXPECT_EQ(refs[0], 0U);
        EXPECT_EQ(values[0], 4);
        EXPECT_EQ(values[1], 5);
        return fmi2OK;
    };
    fmi2Object object("mock", nullptr, std::make_shared<FmiInfo>(), common);
    FmiVariableSet refs(0);
    refs.push(7);
    fmi2Integer values[]{4, 5};
    object.set(refs, values);
    EXPECT_EQ(sets, 1);
    EXPECT_EQ(gets, 0);
    object.get(refs, values);
    EXPECT_EQ(gets, 1);
    EXPECT_EQ(values[0], 12);
}

TEST(wrapper, metadataAndZeroReference)
{
    auto info = referenceInfo("BouncingBall");
    EXPECT_EQ(info->getCounts(fmiVariableType::event), 1);
    EXPECT_EQ(info->getVariableNames("state"), (std::vector<std::string>{"h", "v"}));
    EXPECT_EQ(info->getVariableSet("time").getVRcount(), 1U);
    EXPECT_EQ(info->getVariableSet("time").getValueRef()[0], 0U);
    EXPECT_EQ(info->getVariableSet("missing").getVRcount(), 0U);
    EXPECT_EQ(info->getReferenceSet({"time", "missing", "h"}).getVRcount(), 2U);
    auto file = std::filesystem::path(TEST_DIR) / "../../ThirdParty/reference/Feedthrough/FMI2.xml";
    ASSERT_EQ(info->loadFile(file.string()), 0);
    EXPECT_TRUE(info->getVariableNames("state").empty());
    EXPECT_EQ(info->getCounts(fmiVariableType::event), 0);
}

TEST(wrapper, derivativeCallsUseSelectedReferences)
{
    auto info = referenceInfo("Feedthrough");
    auto common = std::make_shared<fmiCommonFunctions>();
    auto coSimulation = std::make_shared<fmiCoSimFunctions>();
    int calls = 0;
    coSimulation->fmi2SetRealInputDerivatives =
        [&](auto, const auto* refs, size_t n, const auto* orders, const auto* values) {
            ++calls;
            EXPECT_EQ(n, 2U);
            EXPECT_EQ(refs[0], 7U);
            EXPECT_EQ(refs[1], 9U);
            EXPECT_EQ(orders[0], 2);
            EXPECT_EQ(orders[1], 2);
            EXPECT_DOUBLE_EQ(values[1], 3.0);
            return fmi2OK;
        };
    coSimulation->fmi2GetRealOutputDerivatives =
        [&](auto, const auto* refs, size_t n, const auto* orders, auto* values) {
            ++calls;
            EXPECT_EQ(n, 1U);
            EXPECT_EQ(refs[0], 8U);
            EXPECT_EQ(orders[0], 1);
            values[0] = 6.0;
            return fmi2OK;
        };
    fmi2CoSimObject object("mock", nullptr, info, common, coSimulation);
    object.setInputVariables(
        std::vector<std::string>{"Float64_continuous_input", "Float64_discrete_input"});
    object.setOutputVariables(std::vector<std::string>{"Float64_continuous_output"});
    const fmi2Real input[]{2.0, 3.0};
    fmi2Real output{};
    object.setInputDerivatives(2, input);
    object.getOutputDerivatives(1, &output);
    EXPECT_EQ(calls, 2);
    EXPECT_DOUBLE_EQ(output, 6.0);
    bool rejectedOrder = false;
    try {
        object.setInputDerivatives(0, input);
    }
    catch (const std::invalid_argument&) {
        rejectedOrder = true;
    }
    EXPECT_TRUE(rejectedOrder);
}

TEST(wrapper, modelExchangeInitializationAndEvents)
{
    auto info = referenceInfo("Feedthrough");
    auto common = std::make_shared<fmiCommonFunctions>();
    auto modelExchange = std::make_shared<fmiModelExchangeFunctions>();
    std::vector<int> calls;
    common->fmi2EnterInitializationMode = [&](auto) {
        calls.push_back(1);
        return fmi2OK;
    };
    common->fmi2ExitInitializationMode = [&](auto) {
        calls.push_back(2);
        return fmi2OK;
    };
    modelExchange->fmi2NewDiscreteStates = [&](auto, auto* event) {
        calls.push_back(3);
        event->newDiscreteStatesNeeded = calls.size() == 3 ? fmi2True : fmi2False;
        return fmi2OK;
    };
    modelExchange->fmi2EnterContinuousTimeMode = [&](auto) {
        calls.push_back(4);
        return fmi2OK;
    };
    modelExchange->fmi2EnterEventMode = [&](auto) {
        calls.push_back(5);
        return fmi2OK;
    };
    fmi2ModelExchangeObject object("mock", nullptr, info, common, modelExchange);
    object.setMode(FmuMode::CONTINUOUS_TIME);
    EXPECT_EQ(calls, (std::vector<int>{1, 2, 3, 3, 4}));
    object.setMode(FmuMode::CONTINUOUS_TIME);
    object.setMode(FmuMode::EVENT);
    object.setMode(FmuMode::EVENT);
    object.setMode(FmuMode::CONTINUOUS_TIME);
    EXPECT_EQ(calls, (std::vector<int>{1, 2, 3, 3, 4, 5, 3, 4}));
}

TEST(wrapper, createBothInterfacesFromOneLibrary)
{
    FmiLibrary library;
    ASSERT_TRUE(library.loadFMU(std::string(FMI_REFERENCE_DIR) + "BouncingBall.fmu"));
    auto modelExchange = library.createModelExchangeObject("me");
    ASSERT_TRUE(modelExchange);
    auto coSimulation = library.createCoSimulationObject("cs");
    ASSERT_TRUE(coSimulation);
    modelExchange->setMode(FmuMode::CONTINUOUS_TIME);
    coSimulation->setMode(FmuMode::STEP);
    modelExchange->setMode(FmuMode::TERMINATED);
    coSimulation->setMode(FmuMode::TERMINATED);
    modelExchange = nullptr;
    coSimulation = nullptr;
    library.deleteFMUdirectory();
}
