/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "fmi/fmi_import/fmi3Binary.h"
#include "fmi/fmi_import/fmi3CoSimulation.h"
#include "fmi/fmi_import/fmi3ModelDescription.h"
#include "fmi3FunctionTypes.h"
#include "temporaryFmuDirectory.h"
#include "utilities/zipUtilities.h"

#include "gtest/gtest.h"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace {
void extractReference(const std::string& model, const std::filesystem::path& destination)
{
    const auto fmu = std::filesystem::path(FMI3_REFERENCE_DIR) / (model + ".fmu");
    ASSERT_TRUE(std::filesystem::is_regular_file(fmu));
    ASSERT_EQ(utilities::unzip(fmu.string(), destination.string()), 0);
}
}  // namespace

TEST(fmi3Metadata, readsReferenceFmuAndValueReferenceDependencies)
{
    const TemporaryFmuDirectory directory;
    extractReference("BouncingBall", directory.path());
    fmi3::ModelDescription model;
    ASSERT_TRUE(model.load(directory.path() / "modelDescription.xml")) << model.error();
    EXPECT_EQ(model.modelName, "BouncingBall");
    EXPECT_EQ(model.instantiationToken, "{1AE5E10D-9521-4DE3-80B9-D0EAAA7D5AF1}");
    const auto* coSimulation = model.interfaceInfo(fmi3::InterfaceType::coSimulation);
    ASSERT_NE(coSimulation, nullptr);
    EXPECT_EQ(coSimulation->modelIdentifier, "BouncingBall");
    EXPECT_EQ(coSimulation->attributes.at("hasEventMode"), "true");
    ASSERT_NE(model.interfaceInfo(fmi3::InterfaceType::modelExchange), nullptr);

    const auto* derivative = model.findVariable("der(h)");
    ASSERT_NE(derivative, nullptr);
    ASSERT_TRUE(derivative->derivative.has_value());
    EXPECT_EQ(derivative->derivative.value_or(0), 1U);
    EXPECT_EQ(derivative->valueReference, 2U);
    EXPECT_EQ(derivative->type, "Float64");
    const auto* time = model.findVariable("time");
    ASSERT_NE(time, nullptr);
    EXPECT_EQ(time->valueReference, 0U);
    ASSERT_FALSE(model.structure.empty());
    EXPECT_EQ(model.structure.front().valueReference, 1U);
    ASSERT_TRUE(model.structure.front().dependencies.has_value());
    EXPECT_TRUE(
        model.structure.front().dependencies.value_or(std::vector<std::uint32_t>{1}).empty());
    const auto stateDerivative = std::ranges::find_if(model.structure, [](const auto& entry) {
        return entry.type == "ContinuousStateDerivative" && entry.valueReference == 2U;
    });
    ASSERT_NE(stateDerivative, model.structure.end());
    ASSERT_TRUE(stateDerivative->dependencies.has_value());
    ASSERT_EQ(stateDerivative->dependencies.value_or(std::vector<std::uint32_t>{}).size(), 1U);
    EXPECT_EQ(stateDerivative->dependencies.value_or(std::vector<std::uint32_t>{}).at(0), 3U);
}

TEST(fmi3Metadata, convertsAbsoluteAndRelativeTemperatureFromDeclaredType)
{
    const TemporaryFmuDirectory directory;
    const auto file = directory.path() / "modelDescription.xml";
    std::ofstream(file)
        << R"(<fmiModelDescription fmiVersion="3.0" modelName="M" instantiationToken="token">
      <CoSimulation modelIdentifier="M"/>
      <UnitDefinitions>
        <Unit name="customTemperature"><BaseUnit K="1" factor="2" offset="273.15"/>
          <DisplayUnit name="unusedDisplay" factor="10" offset="15"/>
        </Unit>
      </UnitDefinitions>
      <TypeDefinitions><Float64Type name="Temp" unit="customTemperature"
                                      displayUnit="unusedDisplay" relativeQuantity="true"/></TypeDefinitions>
      <ModelVariables>
        <Float64 name="delta" valueReference="1" declaredType="Temp"/>
        <Float64 name="absolute" valueReference="2" declaredType="Temp" relativeQuantity="false"/>
        <Float64 name="independent" valueReference="3" causality="independent" declaredType="Temp"/>
      </ModelVariables>
      <ModelStructure/>
    </fmiModelDescription>)";
    fmi3::ModelDescription info;
    ASSERT_TRUE(info.load(file)) << info.error();
    const auto* delta = info.findVariable("delta");
    const auto* absolute = info.findVariable("absolute");
    ASSERT_NE(delta, nullptr);
    ASSERT_NE(absolute, nullptr);
    EXPECT_EQ(delta->units.unit, "K");
    EXPECT_EQ(absolute->units.unit, "K");
    EXPECT_DOUBLE_EQ(delta->units.toInterface(10.0), 20.0);
    EXPECT_DOUBLE_EQ(absolute->units.toInterface(10.0), 293.15);
    EXPECT_NEAR(absolute->units.toModel(293.15), 10.0, 1e-12);
    EXPECT_THROW(static_cast<void>(info.timeMapping()), std::invalid_argument);
}

TEST(fmi3Metadata, preservesArrayDimensionsAndOmittedDependencies)
{
    const auto file =
        std::filesystem::path(TEST_DIR) / "../../ThirdParty/reference/StateSpace/FMI3.xml";
    fmi3::ModelDescription model;
    ASSERT_TRUE(model.load(file)) << model.error();
    const auto* matrix = model.findVariable("A");
    ASSERT_NE(matrix, nullptr);
    ASSERT_EQ(matrix->dimensions.size(), 2U);
    ASSERT_TRUE(matrix->dimensions[0].valueReference.has_value());
    EXPECT_EQ(matrix->dimensions[0].valueReference.value_or(0), 2U);
    EXPECT_FALSE(matrix->dimensions[0].start.has_value());
    ASSERT_TRUE(matrix->start.has_value());
    EXPECT_EQ(matrix->start.value_or(""), "1 0 0 0 1 0 0 0 1");
    ASSERT_FALSE(model.structure.empty());
    EXPECT_FALSE(model.structure.front().dependencies.has_value());
}

TEST(fmi3Metadata, rejectsInvalidDescriptionsAndClearsPriorMetadata)
{
    const TemporaryFmuDirectory directory;
    const auto file = directory.path() / "modelDescription.xml";
    const auto write = [&](const std::string& text) {
        std::ofstream stream(file);
        stream << text;
    };
    fmi3::ModelDescription model;
    const auto reference =
        std::filesystem::path(TEST_DIR) / "../../ThirdParty/reference/Feedthrough/FMI3.xml";
    ASSERT_TRUE(model.load(reference)) << model.error();
    const auto* const prefix =
        R"(<fmiModelDescription fmiVersion="3.0" modelName="M" instantiationToken="token"><CoSimulation modelIdentifier="M"/><ModelVariables>)";
    const auto* const suffix = "</ModelVariables></fmiModelDescription>";
    write(std::string(prefix) + R"(<Float64 name="x" valueReference="4294967296"/>)" + suffix);
    EXPECT_FALSE(model.load(file));
    EXPECT_TRUE(model.variables.empty());
    EXPECT_TRUE(model.interfaces.empty());
    EXPECT_FALSE(model.error().empty());
    write(
        std::string(prefix) +
        R"(<Float64 name="x" valueReference="1"><Dimension start="2" valueReference="0"/></Float64>)" +
        suffix);
    EXPECT_FALSE(model.load(file));
    write(R"(<fmiModelDescription fmiVersion="2.0"/>)");
    EXPECT_FALSE(model.load(file));
    write(R"(<fmiModelDescription fmiVersion="3.0" modelName="M"/>)");
    EXPECT_FALSE(model.load(file));
}

TEST(fmi3Binary, opensNativeReferenceBinaryForBothInterfaces)
{
    const TemporaryFmuDirectory directory;
    extractReference("Feedthrough", directory.path());
    fmi3::ModelDescription model;
    ASSERT_TRUE(model.load(directory.path() / "modelDescription.xml")) << model.error();
    fmi3::Binary binary;
    ASSERT_FALSE(fmi3::Binary::nativePlatformTuple().empty());
    ASSERT_TRUE(binary.open(directory.path(), model, fmi3::InterfaceType::coSimulation))
        << binary.error();
    EXPECT_TRUE(binary.isOpen());
    EXPECT_EQ(binary.version(), "3.0");
    EXPECT_TRUE(binary.hasSymbol("fmi3InstantiateCoSimulation"));
    EXPECT_TRUE(binary.hasSymbol("fmi3DoStep"));
    ASSERT_TRUE(binary.open(directory.path(), model, fmi3::InterfaceType::modelExchange))
        << binary.error();
    EXPECT_TRUE(binary.hasSymbol("fmi3InstantiateModelExchange"));
    EXPECT_FALSE(binary.open(directory.path(), model, fmi3::InterfaceType::scheduledExecution));
    EXPECT_FALSE(binary.isOpen());
    EXPECT_TRUE(binary.version().empty());
}

TEST(fmi3Binary, opensAllFmi3ReferenceModels)
{
    for (const auto* name :
         {"BouncingBall", "Dahlquist", "Feedthrough", "Resource", "Stair", "VanDerPol"}) {
        SCOPED_TRACE(name);
        const TemporaryFmuDirectory directory;
        extractReference(name, directory.path());
        fmi3::ModelDescription model;
        ASSERT_TRUE(model.load(directory.path() / "modelDescription.xml")) << model.error();
        fmi3::Binary binary;
        ASSERT_TRUE(binary.open(directory.path(), model, fmi3::InterfaceType::coSimulation))
            << binary.error();
        EXPECT_EQ(binary.version(), "3.0");
    }
}

TEST(fmi3Binary, rejectsMissingUnsafeAndIncompleteBinaries)
{
    const TemporaryFmuDirectory directory;
    fmi3::ModelDescription model;
    const auto reference =
        std::filesystem::path(TEST_DIR) / "../../ThirdParty/reference/Feedthrough/FMI3.xml";
    ASSERT_TRUE(model.load(reference)) << model.error();
    fmi3::Binary binary;
    EXPECT_FALSE(binary.open(directory.path(), model, fmi3::InterfaceType::coSimulation));
    EXPECT_NE(binary.error().find("not found"), std::string::npos);
    model.interfaces.at(fmi3::InterfaceType::coSimulation).modelIdentifier = "../outside";
    EXPECT_FALSE(binary.open(directory.path(), model, fmi3::InterfaceType::coSimulation));
    EXPECT_NE(binary.error().find("modelIdentifier"), std::string::npos);
    model.interfaces.at(fmi3::InterfaceType::coSimulation).modelIdentifier = "Feedthrough";
    const auto binaryDir = directory.path() / "binaries" / fmi3::Binary::nativePlatformTuple();
    std::filesystem::create_directories(binaryDir);
    const auto source = std::filesystem::path(FMI3_INCOMPLETE_BINARY);
    std::filesystem::copy_file(source, binaryDir / ("Feedthrough" + source.extension().string()));
    EXPECT_FALSE(binary.open(directory.path(), model, fmi3::InterfaceType::coSimulation));
    EXPECT_NE(binary.error().find("entry point"), std::string::npos);
    EXPECT_FALSE(binary.isOpen());
}

TEST(fmi3CoSimulation, initializesStepsAndExchangesScalarValues)
{
    const TemporaryFmuDirectory directory;
    extractReference("Feedthrough", directory.path());
    fmi3::CoSimulation model(directory.path(), "feedthrough");
    const auto& metadata = model.description();
    const auto* input = metadata.findVariable("Float64_continuous_input");
    const auto* output = metadata.findVariable("Float64_continuous_output");
    const auto* intInput = metadata.findVariable("Int32_input");
    const auto* intOutput = metadata.findVariable("Int32_output");
    const auto* boolInput = metadata.findVariable("Boolean_input");
    const auto* boolOutput = metadata.findVariable("Boolean_output");
    const auto* stringInput = metadata.findVariable("String_input");
    const auto* stringOutput = metadata.findVariable("String_output");
    ASSERT_NE(input, nullptr);
    ASSERT_NE(output, nullptr);
    ASSERT_NE(intInput, nullptr);
    ASSERT_NE(intOutput, nullptr);
    ASSERT_NE(boolInput, nullptr);
    ASSERT_NE(boolOutput, nullptr);
    ASSERT_NE(stringInput, nullptr);
    ASSERT_NE(stringOutput, nullptr);
    model.enterInitialization(0.0, 1.0);
    model.set(*input, 12.5);
    model.set(*intInput, std::int64_t{42});
    model.set(*boolInput, true);
    model.set(*stringInput, std::string("hello FMI 3"));
    model.exitInitialization();
    EXPECT_DOUBLE_EQ(std::get<double>(model.get(*output)), 12.5);
    EXPECT_EQ(std::get<std::int64_t>(model.get(*intOutput)), 42);
    EXPECT_TRUE(std::get<bool>(model.get(*boolOutput)));
    EXPECT_EQ(std::get<std::string>(model.get(*stringOutput)), "hello FMI 3");
    model.set(*input, 8.25);
    EXPECT_THROW(model.get(*output), std::runtime_error);
    const auto step = model.step(0.0, 0.1);
    EXPECT_DOUBLE_EQ(step.time, 0.1);
    EXPECT_FALSE(step.terminateRequested);
    EXPECT_DOUBLE_EQ(std::get<double>(model.get(*output)), 8.25);
    EXPECT_THROW(model.step(0.0, 0.1), std::runtime_error);
    model.terminate();
}

TEST(fmi3CoSimulation, checksScalarTypesAndPreservesFullUInt64Range)
{
    const TemporaryFmuDirectory directory;
    extractReference("Feedthrough", directory.path());
    fmi3::CoSimulation model(directory.path(), "scalar-ranges");
    const auto& metadata = model.description();
    const auto* small = metadata.findVariable("Int8_input");
    const auto* real = metadata.findVariable("Float32_continuous_input");
    const auto* wide = metadata.findVariable("UInt64_input");
    const auto* output = metadata.findVariable("UInt64_output");
    ASSERT_NE(small, nullptr);
    ASSERT_NE(real, nullptr);
    ASSERT_NE(wide, nullptr);
    ASSERT_NE(output, nullptr);
    model.validateVariable(*wide, true);
    model.validateVariable(*output, false);
    model.enterInitialization(0.0, 1.0);
    EXPECT_THROW(model.set(*small, std::int64_t{128}), std::out_of_range);
    EXPECT_THROW(model.set(*small, 1.0), std::invalid_argument);
    EXPECT_THROW(model.set(*real, std::numeric_limits<double>::max()), std::out_of_range);
    EXPECT_THROW(model.set(*wide, std::int64_t{-1}), std::out_of_range);
    EXPECT_THROW(model.setFromString(wide->name, "18446744073709551616"), std::out_of_range);
    constexpr auto max = std::numeric_limits<std::uint64_t>::max();
    model.setFromString(wide->name, std::to_string(max));
    model.exitInitialization();
    auto result = model.get(*output);
    const auto* unsignedResult = std::get_if<std::uint64_t>(&result);
    ASSERT_NE(unsignedResult, nullptr);
    EXPECT_EQ(*unsignedResult, max);
    model.set(*wide, std::int64_t{42});
    model.step(0.0, 0.1);
    EXPECT_EQ(std::get<std::uint64_t>(model.get(*output)), 42U);
    model.terminate();
}

TEST(fmi3CoSimulation, resolvesResourcePath)
{
    const TemporaryFmuDirectory directory;
    extractReference("Resource", directory.path());
    fmi3::CoSimulation model(directory.path(), "resource");
    model.enterInitialization(0.0, 1.0);
    model.exitInitialization();
    const auto* output = model.description().findVariable("y");
    ASSERT_NE(output, nullptr);
    EXPECT_EQ(std::get<std::int64_t>(model.get(*output)), static_cast<std::int64_t>('a'));
    model.step(0.0, 1.0);
}

TEST(fmi3CoSimulation, bouncingBallHandlesInternalEvents)
{
    const TemporaryFmuDirectory directory;
    extractReference("BouncingBall", directory.path());
    fmi3::CoSimulation model(directory.path(), "bouncing_ball");
    model.enterInitialization(0.0, 1.0);
    model.exitInitialization();
    const auto* height = model.description().findVariable("h");
    ASSERT_NE(height, nullptr);
    double previous = std::get<double>(model.get(*height));
    bool rebounded = false;
    for (int i = 0; i < 10; ++i) {
        const auto result = model.step(static_cast<double>(i) * 0.1, 0.1);
        ASSERT_FALSE(result.terminateRequested);
        const double current = std::get<double>(model.get(*height));
        rebounded |= current > previous;
        previous = current;
    }
    EXPECT_TRUE(rebounded);
}

TEST(fmi3CoSimulation, rejectsClockedModels)
{
    const TemporaryFmuDirectory directory;
    const auto reference =
        std::filesystem::path(TEST_DIR) / "../../ThirdParty/reference/Clocks/FMI3.xml";
    std::filesystem::copy_file(reference, directory.path() / "modelDescription.xml");
    EXPECT_THROW(fmi3::CoSimulation(directory.path(), "clocked"), std::runtime_error);
}

TEST(fmi3CoSimulation, forwardsFmuErrorCallbacks)
{
    const TemporaryFmuDirectory directory;
    extractReference("Feedthrough", directory.path());
    fmi3::CoSimulation model(directory.path(), "logging");
    std::string message;
    fmi3Status status = fmi3OK;
    model.setLogger([&](fmi3Status code, std::string_view, std::string_view text) {
        status = code;
        message = text;
    });
    const auto* output = model.description().findVariable("Float64_continuous_output");
    ASSERT_NE(output, nullptr);
    auto variable = *output;
    variable.valueReference = 999999;
    EXPECT_THROW(model.get(variable), std::runtime_error);
    EXPECT_EQ(status, fmi3Error);
    EXPECT_FALSE(message.empty());
}
