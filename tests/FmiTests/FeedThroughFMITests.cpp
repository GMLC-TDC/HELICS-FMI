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
#include "fmi2TypesPlatform.h"

#include "gtest/gtest.h"
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace {
constexpr char fmuName[] = "Feedthrough";
const std::string& inputFile()
{
    static const std::string file = std::string(FMI_REFERENCE_DIR) + fmuName + ".fmu";
    return file;
}
}  // namespace

TEST(feedthrough, ExtractFMU)
{
    FmiLibrary fmi;

    EXPECT_TRUE(std::filesystem::exists(inputFile()));
    ASSERT_TRUE(fmi.loadFMU(inputFile()));

    EXPECT_TRUE(fmi.isXmlLoaded());
    EXPECT_FALSE(fmi.isSoLoaded());

    auto dir = std::string(FMI_REFERENCE_DIR) + fmuName;
    EXPECT_TRUE(std::filesystem::exists(dir));

    fmi.close();
    std::filesystem::remove_all(dir);
}

TEST(feedthrough, loadXML)
{
    auto fmi = std::make_shared<FmiLibrary>();
    ASSERT_TRUE(fmi->loadFMU(inputFile()));

    auto info = fmi->getInfo();

    EXPECT_TRUE(info->checkFlag(modelExchangeCapable));
    EXPECT_TRUE(info->checkFlag(coSimulationCapable));

    EXPECT_EQ(info->getString("modelName"), fmuName);
    EXPECT_EQ(info->getCounts(fmiVariableType::input), 6);
    EXPECT_EQ(info->getCounts(fmiVariableType::output), 6);
    EXPECT_EQ(info->getCounts(fmiVariableType::parameter), 2);
    EXPECT_EQ(info->getCounts(fmiVariableType::any), 15);
    EXPECT_EQ(info->getCounts(fmiVariableType::state), 0);
    EXPECT_EQ(info->getCounts(fmiVariableType::local), 0);
    EXPECT_EQ(info->getCounts(fmiVariableType::units), 0);

    EXPECT_EQ(info->getCounts(fmiVariableType::meObject), 1);
    EXPECT_EQ(info->getCounts(fmiVariableType::csObject), 1);

    EXPECT_DOUBLE_EQ(info->getReal("version"), 2.0);
    fmi->deleteFMUdirectory();

    fmi.reset();
}

namespace {
bool variableCheck(const std::shared_ptr<FmiInfo>& info,
                   const std::string& variableName,
                   fmi_causality causality,
                   fmi_variability variability,
                   fmi_variable_type type)
{
    const auto& vinfo = info->getVariableInfo(variableName);
    bool ret = true;
    EXPECT_EQ(vinfo.causality, causality)
        << std::to_string(static_cast<int>(ret = false)) << " " << causality._to_string()
        << " does not match variable causality which is " << vinfo.causality._to_string();
    EXPECT_EQ(vinfo.variability, variability)
        << std::to_string(static_cast<int>(ret = false)) << " " << variability._to_string()
        << " does not match variable variability " << vinfo.variability._to_string();
    EXPECT_EQ(vinfo.type, type) << std::to_string(static_cast<int>(ret = false)) << " "
                                << type._to_string() << " does not match variable type "
                                << vinfo.type._to_string();
    return ret;
}
}  // namespace

TEST(feedthrough, variableTypes)
{
    auto fmi = std::make_shared<FmiLibrary>();
    ASSERT_TRUE(fmi->loadFMU(inputFile()));

    auto info = fmi->getInfo();
    EXPECT_TRUE(variableCheck(info,
                              "time",
                              fmi_causality::independent,
                              fmi_variability::continuous,
                              fmi_variable_type::real));
    {
        const auto& vinfo = info->getVariableInfo("time");
        EXPECT_EQ(vinfo.derivative, false);
        EXPECT_EQ(vinfo.isAlias, false);
    }
    EXPECT_TRUE(variableCheck(info,
                              "Float64_fixed_parameter",
                              fmi_causality::parameter,
                              fmi_variability::fixed,
                              fmi_variable_type::real));
    EXPECT_TRUE(variableCheck(info,
                              "Float64_tunable_parameter",
                              fmi_causality::parameter,
                              fmi_variability::tunable,
                              fmi_variable_type::real));
    EXPECT_TRUE(variableCheck(info,
                              "Float64_continuous_input",
                              fmi_causality::input,
                              fmi_variability::continuous,
                              fmi_variable_type::real));
    EXPECT_TRUE(variableCheck(info,
                              "Float64_continuous_output",
                              fmi_causality::output,
                              fmi_variability::continuous,
                              fmi_variable_type::real));

    EXPECT_TRUE(variableCheck(info,
                              "Float64_discrete_input",
                              fmi_causality::input,
                              fmi_variability::discrete,
                              fmi_variable_type::real));
    EXPECT_TRUE(variableCheck(info,
                              "Float64_discrete_output",
                              fmi_causality::output,
                              fmi_variability::discrete,
                              fmi_variable_type::real));

    EXPECT_TRUE(variableCheck(info,
                              "Int32_input",
                              fmi_causality::input,
                              fmi_variability::discrete,
                              fmi_variable_type::integer));
    EXPECT_TRUE(variableCheck(info,
                              "Int32_output",
                              fmi_causality::output,
                              fmi_variability::discrete,
                              fmi_variable_type::integer));

    EXPECT_TRUE(variableCheck(info,
                              "Boolean_input",
                              fmi_causality::input,
                              fmi_variability::discrete,
                              fmi_variable_type::boolean));
    EXPECT_TRUE(variableCheck(info,
                              "Boolean_output",
                              fmi_causality::output,
                              fmi_variability::discrete,
                              fmi_variable_type::boolean));

    EXPECT_TRUE(variableCheck(info,
                              "String_input",
                              fmi_causality::input,
                              fmi_variability::discrete,
                              fmi_variable_type::string));
    EXPECT_TRUE(variableCheck(info,
                              "String_output",
                              fmi_causality::output,
                              fmi_variability::discrete,
                              fmi_variable_type::string));

    EXPECT_TRUE(variableCheck(info,
                              "Enumeration_input",
                              fmi_causality::input,
                              fmi_variability::discrete,
                              fmi_variable_type::enumeration));
    EXPECT_TRUE(variableCheck(info,
                              "Enumeration_output",
                              fmi_causality::output,
                              fmi_variability::discrete,
                              fmi_variable_type::enumeration));

    fmi->deleteFMUdirectory();

    fmi.reset();
}

TEST(feedthrough, loadSharedME)
{
    auto fmi = std::make_shared<FmiLibrary>();
    ASSERT_TRUE(fmi->loadFMU(inputFile()));

    auto fmiObj = fmi->createModelExchangeObject("model1");
    ASSERT_TRUE(fmiObj);
    EXPECT_EQ(fmiObj->getName(), "model1");

    EXPECT_EQ(fmiObj->getCurrentMode(), FmuMode::INSTANTIATED);
    auto str = fmiObj->getInputNames();

    fmiObj->setMode(FmuMode::TERMINATED);
    EXPECT_EQ(fmiObj->getCurrentMode(), FmuMode::TERMINATED);
    fmiObj = nullptr;
    fmi.reset();
}

TEST(feedthrough, variableNames)
{
    FmiLibrary fmi;
    ASSERT_TRUE(fmi.loadFMU(inputFile()));
    const auto info = fmi.getInfo();
    const std::vector<std::string> expectedInputs{"Float64_continuous_input",
                                                  "Float64_discrete_input",
                                                  "Int32_input",
                                                  "Boolean_input",
                                                  "String_input",
                                                  "Enumeration_input"};
    const std::vector<std::string> expectedOutputs{"Float64_continuous_output",
                                                   "Float64_discrete_output",
                                                   "Int32_output",
                                                   "Boolean_output",
                                                   "String_output",
                                                   "Enumeration_output"};
    EXPECT_EQ(info->getVariableNames("input"), expectedInputs);
    EXPECT_EQ(info->getVariableNames("output"), expectedOutputs);
    EXPECT_TRUE(info->getVariableNames("state").empty());
    EXPECT_EQ(info->getVariableNames("any").size(), 15U);

    auto object = fmi.createCoSimulationObject("names");
    ASSERT_TRUE(object);
    EXPECT_EQ(object->getInputNames(), expectedInputs);
    EXPECT_EQ(object->getOutputNames(), expectedOutputs);

    const std::vector<std::string> selectedInputs{"Enumeration_input", "Float64_continuous_input"};
    const std::vector<std::string> selectedOutputs{"Boolean_output", "Int32_output"};
    object->setInputVariables(selectedInputs);
    object->setOutputVariables(selectedOutputs);
    EXPECT_EQ(object->getInputNames(), selectedInputs);
    EXPECT_EQ(object->getOutputNames(), selectedOutputs);
}

TEST(feedthrough, loadSharedCS)
{
    auto fmi = std::make_shared<FmiLibrary>();
    ASSERT_TRUE(fmi->loadFMU(inputFile()));

    auto fmiObj = fmi->createCoSimulationObject("model_cs");
    ASSERT_TRUE(fmiObj);
    EXPECT_EQ(fmiObj->getName(), "model_cs");

    EXPECT_EQ(fmiObj->getCurrentMode(), FmuMode::INSTANTIATED);
    auto str = fmiObj->getInputNames();

    fmiObj->setMode(FmuMode::TERMINATED);
    EXPECT_EQ(fmiObj->getCurrentMode(), FmuMode::TERMINATED);
    fmiObj = nullptr;

    fmi->deleteFMUdirectory();

    fmi.reset();

    auto dir = std::string(FMI_REFERENCE_DIR) + fmuName;
    // this is true since we didn'time open the directory in this test
    EXPECT_TRUE(std::filesystem::exists(dir));

    std::filesystem::remove_all(dir);
}

TEST(feedthrough, runModeSequence)
{
    auto fmi = std::make_shared<FmiLibrary>();
    ASSERT_TRUE(fmi->loadFMU(inputFile()));

    auto fmiObj = fmi->createCoSimulationObject("model_cs");
    ASSERT_TRUE(fmiObj);
    EXPECT_EQ(fmiObj->getName(), "model_cs");

    EXPECT_EQ(fmiObj->getCurrentMode(), FmuMode::INSTANTIATED);
    auto str = fmiObj->getInputNames();

    fmiObj->setMode(FmuMode::INITIALIZATION);
    EXPECT_EQ(fmiObj->getCurrentMode(), FmuMode::INITIALIZATION);

    fmiObj->setMode(FmuMode::CONTINUOUS_TIME);  // this mode is not valid for cosim object so
                                                // going to stepMode
    EXPECT_EQ(fmiObj->getCurrentMode(), FmuMode::STEP);

    fmiObj->setMode(FmuMode::TERMINATED);
    EXPECT_EQ(fmiObj->getCurrentMode(), FmuMode::TERMINATED);
    fmiObj = nullptr;

    fmi->deleteFMUdirectory();

    fmi.reset();
}

TEST(feedthrough, csExecution)
{
    auto fmi = std::make_shared<FmiLibrary>();
    ASSERT_TRUE(fmi->loadFMU(inputFile()));

    auto fmiObj = fmi->createCoSimulationObject("model_cs");
    ASSERT_TRUE(fmiObj);
    EXPECT_EQ(fmiObj->getName(), "model_cs");

    EXPECT_EQ(fmiObj->getCurrentMode(), FmuMode::INSTANTIATED);
    fmiObj->setupExperiment(fmi2False, 0.0, 0.0, fmi2True, 11.0);

    fmiObj->setMode(FmuMode::INITIALIZATION);
    EXPECT_EQ(fmiObj->getCurrentMode(), FmuMode::INITIALIZATION);

    fmiObj->setMode(FmuMode::CONTINUOUS_TIME);  // this mode is not valid for cosim object so
                                                // going to stepMode
    EXPECT_EQ(fmiObj->getCurrentMode(), FmuMode::STEP);

    double time = 0;
    while (time < 10.0) {
        fmiObj->doStep(time, 1.0, fmi2True);
        time = time + 1.0;
    }
    fmiObj->setMode(FmuMode::TERMINATED);
    EXPECT_EQ(fmiObj->getCurrentMode(), FmuMode::TERMINATED);
    fmiObj = nullptr;

    fmi->deleteFMUdirectory();

    fmi.reset();
}

TEST(feedthrough, stringRoundTrip)
{
    FmiLibrary fmi;
    ASSERT_TRUE(fmi.loadFMU(inputFile()));
    auto object = fmi.createCoSimulationObject("string_test");
    ASSERT_TRUE(object) << "library loaded: " << fmi.isSoLoaded(fmu_type::cosimulation);

    object->setupExperiment();
    object->setMode(FmuMode::INITIALIZATION);
    EXPECT_EQ(object->get<std::string>(object->getInput(4)), "Set me!");
    object->set("String_input", std::string{"Hello FMI"});
    EXPECT_EQ(object->get<std::string>(object->getOutput(4)), "Hello FMI");
    object->setMode(FmuMode::CONTINUOUS_TIME);
    object->doStep(0.0, 0.1, fmi2True);
    EXPECT_EQ(object->get<std::string>(object->getOutput(4)), "Hello FMI");
    object->setMode(FmuMode::TERMINATED);
}
