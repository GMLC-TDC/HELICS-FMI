/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "fmi/fmi_import/fmi3CoSimulation.h"
#include "fmi/fmi_import/fmiEnumDefinitions.h"
#include "fmi/fmi_import/fmiImport.h"
#include "fmi/fmi_import/fmiInfo.h"
#include "fmi/fmi_import/fmiObjects.h"
#include "fmi2FunctionTypes.h"
#include "temporaryFmuDirectory.h"
#include "utilities/zipUtilities.h"

#include "gtest/gtest.h"
#include <boost/dll/shared_library.hpp>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>

TEST(fmi2Capabilities, keepsInterfaceFlagsSeparate)
{
    const TemporaryFmuDirectory directory;
    const auto file = directory.path() / "modelDescription.xml";
    std::ofstream(file) << R"(<fmiModelDescription fmiVersion="2.0" modelName="M" guid="g">
      <ModelExchange modelIdentifier="M" canGetAndSetFMUstate="1"
        providesDirectionalDerivative="true"/>
      <CoSimulation modelIdentifier="M" canGetAndSetFMUstate="false"
        canHandleVariableCommunicationStepSize="true" canRunAsynchronuously="true"/>
      <ModelVariables/><ModelStructure/>
    </fmiModelDescription>)";
    FmiInfo info;
    ASSERT_EQ(info.loadFile(file.string()), 0);
    EXPECT_TRUE(info.checkFlag(canGetAndSetFMUstate, fmu_type::modelExchange));
    EXPECT_FALSE(info.checkFlag(canGetAndSetFMUstate, fmu_type::cosimulation));
    EXPECT_TRUE(info.checkFlag(providesDirectionalDerivative, fmu_type::modelExchange));
    EXPECT_FALSE(info.checkFlag(providesDirectionalDerivative, fmu_type::cosimulation));
    EXPECT_TRUE(info.checkFlag(canHandleVariableCommunicationStepSize, fmu_type::cosimulation));
    EXPECT_TRUE(info.checkFlag(canRunAsynchronously, fmu_type::cosimulation));
    EXPECT_FALSE(info.checkFlag(canHandleVariableCommunicationStepSize, fmu_type::modelExchange));
    EXPECT_TRUE(info.checkFlag(canGetAndSetFMUstate));
}

TEST(fmi2Binary, rejectsPathTraversalInModelIdentifier)
{
    const TemporaryFmuDirectory directory;
    std::ofstream(directory.path() / "modelDescription.xml")
        << R"(<fmiModelDescription fmiVersion="2.0" modelName="M" guid="g">
          <CoSimulation modelIdentifier="../outside"/>
          <ModelVariables/><ModelStructure/>
        </fmiModelDescription>)";
    FmiLibrary library;
    ASSERT_TRUE(library.loadFMU(directory.path().string()));
    library.loadSharedLibrary(fmu_type::cosimulation);
    EXPECT_FALSE(library.isSoLoaded());
}

TEST(fmi2Capabilities, onlyRequiresAdvertisedStateFunctions)
{
    auto library = std::make_shared<boost::dll::shared_library>(FMI2_MINIMAL_BINARY);
    const fmiCommonFunctions functions(library, false, false, false);
    EXPECT_TRUE(static_cast<bool>(functions.fmi2FreeInstance));
    EXPECT_FALSE(static_cast<bool>(functions.fmi2GetFMUstate));
    EXPECT_FALSE(static_cast<bool>(functions.fmi2GetDirectionalDerivative));
    EXPECT_THROW(static_cast<void>(fmiCommonFunctions(library, true, false, false)),
                 std::exception);
    EXPECT_THROW(static_cast<void>(fmiCommonFunctions(library, false, true, false)),
                 std::exception);
    EXPECT_THROW(static_cast<void>(fmiCommonFunctions(library, false, false, true)),
                 std::exception);
}

TEST(fmi2State, restoresAndKeepsInstanceAlive)
{
    const TemporaryFmuDirectory directory;
    std::unique_ptr<fmi2CoSimObject> object;
    std::unique_ptr<fmi2CoSimObject> other;
    {
        FmiLibrary library;
        ASSERT_TRUE(
            library.loadFMU((std::filesystem::path(FMI_REFERENCE_DIR) / "Feedthrough.fmu").string(),
                            directory.path().string()));
        object = library.createCoSimulationObject("state");
        other = library.createCoSimulationObject("other");
    }
    ASSERT_TRUE(object);
    ASSERT_TRUE(other);
    object->setupExperiment();
    object->setMode(FmuMode::INITIALIZATION);
    object->setMode(FmuMode::STEP);
    object->set("Float64_continuous_input", 1.0);
    object->doStep(0.0, 0.1, true);
    auto saved = object->saveState();
    ASSERT_TRUE(saved);
    EXPECT_THROW(other->restoreState(saved), std::invalid_argument);
    object->set("Float64_continuous_input", 2.0);
    object->doStep(0.1, 0.1, true);
    object->restoreState(saved);
    EXPECT_DOUBLE_EQ(object->get<double>("Float64_continuous_output"), 1.0);
    object->doStep(0.1, 0.1, true);
    object = nullptr;
    other = nullptr;
    saved = Fmi2SavedState{};
}

TEST(fmi3State, restoresAndKeepsInstanceAlive)
{
    const TemporaryFmuDirectory directory;
    const auto archive = std::filesystem::path(FMI3_REFERENCE_DIR) / "Feedthrough.fmu";
    ASSERT_EQ(utilities::unzip(archive.string(), directory.path().string()), 0);
    auto object = std::make_unique<fmi3::CoSimulation>(directory.path(), "state");
    auto other = std::make_unique<fmi3::CoSimulation>(directory.path(), "other");
    object->enterInitialization(0.0, 1.0);
    object->exitInitialization();
    object->setFromString("Float64_continuous_input", "1");
    object->step(0.0, 0.1);
    auto saved = object->saveState();
    ASSERT_TRUE(saved);
    other->enterInitialization(0.0, 1.0);
    other->exitInitialization();
    EXPECT_THROW(other->restoreState(saved), std::invalid_argument);
    object->setFromString("Float64_continuous_input", "2");
    object->step(0.1, 0.1);
    object->restoreState(saved);
    const auto* output = object->description().findVariable("Float64_continuous_output");
    ASSERT_NE(output, nullptr);
    EXPECT_DOUBLE_EQ(std::get<double>(object->get(*output)), 1.0);
    object->step(0.1, 0.1);
    object.reset();
    other.reset();
    saved = fmi3::SavedState{};
}

TEST(fmi3State, rejectsUnadvertisedStateSupport)
{
    const TemporaryFmuDirectory directory;
    const auto archive = std::filesystem::path(FMI3_REFERENCE_DIR) / "Feedthrough.fmu";
    ASSERT_EQ(utilities::unzip(archive.string(), directory.path().string()), 0);
    const auto description = directory.path() / "modelDescription.xml";
    std::ifstream input(description);
    std::string xml{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    input.close();
    const std::string enabled = "canGetAndSetFMUState=\"true\"";
    const std::string disabled = "canGetAndSetFMUState=\"false\"";
    const auto coSimulation = xml.find("<CoSimulation");
    ASSERT_NE(coSimulation, std::string::npos);
    const auto pos = xml.find(enabled, coSimulation);
    ASSERT_NE(pos, std::string::npos);
    xml.replace(pos, enabled.size(), disabled);
    std::ofstream(description) << xml;
    fmi3::CoSimulation object(directory.path(), "no_state");
    object.enterInitialization(0.0, 1.0);
    object.exitInitialization();
    EXPECT_THROW(object.saveState(), std::runtime_error);
}

TEST(fmi2State, rejectsUnadvertisedStateSupport)
{
    auto info = std::make_shared<FmiInfo>();
    auto common = std::make_shared<fmiCommonFunctions>();
    fmi2Object object("no_state", nullptr, info, common);
    EXPECT_THROW(object.saveState(), std::runtime_error);
    EXPECT_THROW(object.restoreState(Fmi2SavedState{}), std::invalid_argument);
    EXPECT_THROW(object.serializedStateSize(nullptr), std::runtime_error);
}

TEST(fmi2Callbacks, exceptionsDoNotCrossTheFmiBoundary)
{
    FmiLogger logger;
    logger.setLoggerCallback([](auto, auto) { throw std::runtime_error("callback failed"); });
    EXPECT_NO_THROW(loggerFunc(&logger, "instance", fmi2Warning, "test", "%s", "message"));
}

TEST(fmi2CoSimulation, pollsPendingStepsAndRejectsMissingStatus)
{
    auto info = std::make_shared<FmiInfo>();
    auto common = std::make_shared<fmiCommonFunctions>();
    auto functions = std::make_shared<fmiCoSimFunctions>();
    int polls = 0;
    functions->fmi2DoStep = [](auto, auto, auto, auto) { return fmi2Pending; };
    functions->fmi2GetStatus = [&](auto, auto, auto* status) {
        *status = ++polls == 1 ? fmi2Pending : fmi2OK;
        return fmi2OK;
    };
    fmi2CoSimObject object("async", nullptr, info, common, functions);
    object.doStep(0.0, 0.1, true);
    EXPECT_TRUE(object.isPending());
    EXPECT_THROW(object.doStep(0.0, 0.1, true), std::runtime_error);
    EXPECT_FALSE(object.isPending());
    functions->fmi2GetStatus = {};
    object.doStep(0.1, 0.1, true);
    EXPECT_THROW(object.isPending(), std::runtime_error);
}
