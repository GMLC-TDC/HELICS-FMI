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

TEST(fmi2Metadata, preservesInheritedTemperatureUnitWithNominalAndDisplayUnits)
{
    const TemporaryFmuDirectory directory;
    const auto file = directory.path() / "modelDescription.xml";
    std::ofstream(file) << R"(<fmiModelDescription fmiVersion="2.0" modelName="M" guid="g">
      <CoSimulation modelIdentifier="M"/>
      <UnitDefinitions>
        <Unit name="customTemperature"><BaseUnit K="1" offset="273.15"/>
          <DisplayUnit name="unusedDisplay"/>
        </Unit>
      </UnitDefinitions>
      <TypeDefinitions><SimpleType name="Temp"><Real unit="customTemperature" nominal="300"
         relativeQuantity="true" displayUnit="unusedDisplay"/></SimpleType></TypeDefinitions>
      <ModelVariables>
        <ScalarVariable name="delta" valueReference="1"><Real declaredType="Temp"/></ScalarVariable>
        <ScalarVariable name="absolute" valueReference="2">
           <Real declaredType="Temp" relativeQuantity="false"/>
        </ScalarVariable>
      </ModelVariables><ModelStructure/>
    </fmiModelDescription>)";
    FmiInfo info;
    ASSERT_EQ(info.loadFile(file.string()), 0);
    const auto delta = info.unitMapping(info.getVariableInfo("delta"));
    const auto absolute = info.unitMapping(info.getVariableInfo("absolute"));
    EXPECT_EQ(delta.unit, "K");
    EXPECT_EQ(absolute.unit, "K");
    EXPECT_DOUBLE_EQ(delta.toInterface(10.0), 10.0);
    EXPECT_DOUBLE_EQ(absolute.toInterface(10.0), 283.15);
    EXPECT_NEAR(absolute.toModel(283.15), 10.0, 1e-12);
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

TEST(fmi2Binary, reportsMissingRequiredCoSimulationSymbol)
{
    auto library = std::make_shared<boost::dll::shared_library>(FMI2_MINIMAL_BINARY);
    try {
        const fmiCoSimFunctions functions(library, false, 0, false);
        FAIL() << "Expected rejection before executing the FMU";
    }
    catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("fmi2DoStep"), std::string::npos);
    }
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

TEST(fmiArchive, separatesSameNamedArchivesAndRetainsLiveResources)
{
    const TemporaryFmuDirectory directory;
    const auto firstArchive = directory.path() / "first" / "model.fmu";
    const auto secondArchive = directory.path() / "second" / "model.fmu";
    std::filesystem::create_directories(firstArchive.parent_path());
    std::filesystem::create_directories(secondArchive.parent_path());
    std::filesystem::copy_file(std::filesystem::path(FMI_REFERENCE_DIR) / "Resource.fmu",
                               firstArchive);
    std::filesystem::copy_file(std::filesystem::path(FMI_REFERENCE_DIR) / "Feedthrough.fmu",
                               secondArchive);
    // This unrelated description used to take precedence over both archives.
    std::ofstream(directory.path() / "modelDescription.xml") << "<unrelated/>";

    std::unique_ptr<fmi2CoSimObject> resource;
    std::filesystem::path resourceDirectory;
    {
        FmiLibrary library;
        library.deleteFMUdirectory();
        ASSERT_TRUE(library.loadFMU(firstArchive.string(), directory.path().string()));
        resourceDirectory = library.getExtractionDirectory();
        resource = library.createCoSimulationObject("resource");
        ASSERT_TRUE(resource);
        ASSERT_TRUE(library.loadFMU(secondArchive.string(), directory.path().string()));
        EXPECT_NE(resourceDirectory, library.getExtractionDirectory());
        EXPECT_EQ(library.getInfo()->getString("modelName"), "Feedthrough");
    }
    EXPECT_TRUE(std::filesystem::exists(resourceDirectory / "resources" / "y.txt"));
    resource.reset();
    EXPECT_FALSE(std::filesystem::exists(resourceDirectory));
    EXPECT_TRUE(std::filesystem::exists(directory.path() / "modelDescription.xml"));
}

TEST(fmi3State, restoresAndKeepsInstanceAlive)
{
    const TemporaryFmuDirectory directory;
    std::filesystem::path extraction;
    std::unique_ptr<fmi3::CoSimulation> object;
    std::unique_ptr<fmi3::CoSimulation> other;
    {
        FmiLibrary library;
        library.deleteFMUdirectory();
        EXPECT_FALSE(
            library.loadFMU(FMI3_REFERENCE_DIR "Feedthrough.fmu", directory.path().string()));
        ASSERT_EQ(library.getErrorCode(), FmiInfo::unsupportedVersion);
        extraction = library.getExtractionDirectory();
        object = std::make_unique<fmi3::CoSimulation>(library.shareExtractionDirectory(), "state");
        other = std::make_unique<fmi3::CoSimulation>(library.shareExtractionDirectory(), "other");
    }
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
    EXPECT_TRUE(std::filesystem::exists(extraction / "modelDescription.xml"));
    saved = fmi3::SavedState{};
    EXPECT_FALSE(std::filesystem::exists(extraction));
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
