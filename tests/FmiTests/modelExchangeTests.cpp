/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#include "fmi/fmi_import/fmi3Binary.h"
#include "fmi/fmi_import/fmi3CoSimulation.h"
#include "fmi/fmi_import/fmi3ModelDescription.h"
#include "fmi/fmi_import/fmi3ModelExchange.h"
#include "fmi/fmi_import/fmi3ValueAccess.h"
#include "fmi/fmi_import/fmiImport.h"
#include "fmi/fmi_import/fmiInfo.h"
#include "fmi/fmi_import/fmiObjects.h"
#include "fmi3FunctionTypes.h"
#include "temporaryFmuDirectory.h"
#include "utilities/zipUtilities.h"

#include "gtest/gtest.h"
#include <array>
#include <filesystem>
#include <fstream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

TEST(fmi3ModelExchange, initializesEvaluatesAndHandlesStateEvents)
{
    const TemporaryFmuDirectory directory;
    const auto archive = std::filesystem::path(FMI3_REFERENCE_DIR) / "BouncingBall.fmu";
    ASSERT_EQ(utilities::unzip(archive.string(), directory.path().string()), 0);
    fmi3::ModelExchange model(directory.path(), "ball");
    EXPECT_THROW(model.setTime(0.0), std::logic_error);
    model.enterInitialization(0.0, 2.0);
    ASSERT_FALSE(model.exitInitialization().terminate);
    ASSERT_EQ(model.stateCount(), 2U);
    ASSERT_EQ(model.indicatorCount(), 1U);
    std::array<double, 2> states{};
    std::array<double, 2> derivatives{};
    model.getStates(states);
    EXPECT_DOUBLE_EQ(states[0], 1.0);
    model.getDerivatives(derivatives);
    EXPECT_DOUBLE_EQ(derivatives[1], -9.81);
    model.setTime(0.5);
    states = {0.0, -2.0};
    model.setStates(states);
    std::array<double, 1> indicators{};
    model.getEventIndicators(indicators);
    EXPECT_DOUBLE_EQ(indicators[0], 0.0);
    const auto event = model.enterEventMode({});
    EXPECT_FALSE(event.terminate);
    EXPECT_TRUE(event.statesChanged);
    model.getStates(states);
    EXPECT_NEAR(states[1], 1.4, 1e-12);
    EXPECT_THROW(model.setStates(std::span<const double>(states.data(), 1)), std::invalid_argument);
    model.terminate();
    EXPECT_THROW(model.getStates(states), std::logic_error);
}

TEST(fmi2ModelExchange, handlesEventIterationAndTime)
{
    const TemporaryFmuDirectory directory;
    FmiLibrary library;
    ASSERT_TRUE(
        library.loadFMU((std::filesystem::path(FMI_REFERENCE_DIR) / "BouncingBall.fmu").string(),
                        directory.path().string()));
    auto model = library.createModelExchangeObject("ball");
    ASSERT_TRUE(model);
    model->setupExperiment(false, 0.0, 0.0, true, 2.0);
    model->setMode(FmuMode::INITIALIZATION);
    model->setMode(FmuMode::EVENT);
    ASSERT_FALSE(model->finishEventIteration().terminateSimulation);
    ASSERT_EQ(model->getNumberOfStates(), 2U);
    model->setTime(0.5);
    const std::array<double, 2> impact{0.0, -2.0};
    model->setStates(impact.data());
    model->setMode(FmuMode::EVENT);
    const auto event = model->finishEventIteration();
    EXPECT_TRUE(event.valuesOfContinuousStatesChanged);
    std::array<double, 2> states{};
    model->getStates(states.data());
    EXPECT_NEAR(states[1], 1.4, 1e-12);
    model->setMode(FmuMode::TERMINATED);
}

namespace {
class ModelExchangeFixture {
  public:
    explicit ModelExchangeFixture(std::string_view mode, bool completedStep = true)
    {
        const auto source = std::filesystem::path(FMI3_ME_TEST_BINARY);
        const auto binaries = directory.path() / "binaries" / fmi3::Binary::nativePlatformTuple();
        std::filesystem::create_directories(binaries);
        std::filesystem::copy_file(source, binaries / ("fixture" + source.extension().string()));
        std::ofstream xml(directory.path() / "modelDescription.xml");
        xml << R"(<fmiModelDescription fmiVersion="3.0" modelName="Fixture" instantiationToken=")"
            << mode
            << R"("><ModelExchange modelIdentifier="fixture" needsCompletedIntegratorStep=")"
            << (completedStep ? "true" : "false")
            << R"("/><CoSimulation modelIdentifier="fixture"/>
                <ModelVariables><Float64 name="value" valueReference="1" causality="input"/>
                <Int16 name="count" valueReference="2" causality="output"/></ModelVariables>
                <ModelStructure/></fmiModelDescription>)";
        xml.close();
        fmi3::ModelDescription description;
        if (!description.load(directory.path() / "modelDescription.xml") ||
            !binary.open(directory.path(), description, fmi3::InterfaceType::modelExchange)) {
            throw std::runtime_error("Cannot load FMI 3 test fixture: " + binary.error());
        }
    }

    [[nodiscard]] const std::filesystem::path& path() const { return directory.path(); }
    [[nodiscard]] int live() const { return binary.function<int()>("testFmi3LiveInstances")(); }
    [[nodiscard]] int terminated() const
    {
        return binary.function<int()>("testFmi3Terminations")();
    }
    [[nodiscard]] int coSimulationInstantiations() const
    {
        return binary.function<int()>("testFmi3CoSimulationInstantiations")();
    }

  private:
    TemporaryFmuDirectory directory;
    fmi3::Binary binary;
};
}  // namespace

TEST(fmi3CoSimulation, reportsMissingStepSymbolBeforeInstantiation)
{
    const ModelExchangeFixture fixture("missing-step");
    try {
        const fmi3::CoSimulation model(fixture.path(), "fixture");
        FAIL() << "Expected rejection before instantiating the FMU";
    }
    catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("fmi3DoStep"), std::string::npos);
    }
    EXPECT_EQ(fixture.coSimulationInstantiations(), 0);
}

TEST(fmi3ModelExchange, validatesOnlyTheRequestedScalarAccess)
{
    const ModelExchangeFixture fixture("bindings");
    const fmi3::ModelExchange model(fixture.path(), "fixture");
    const auto* value = model.description().findVariable("value");
    const auto* count = model.description().findVariable("count");
    ASSERT_NE(value, nullptr);
    ASSERT_NE(count, nullptr);
    EXPECT_NO_THROW(model.validateVariable(*value, false));
    try {
        model.validateVariable(*value, true);
        ADD_FAILURE() << "Expected rejection of the missing setter";
    }
    catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("fmi3SetFloat64"), std::string::npos);
    }
    try {
        model.validateVariable(*count, false);
        ADD_FAILURE() << "Expected rejection of the missing getter";
    }
    catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("fmi3GetInt16"), std::string::npos);
    }
}

TEST(fmi3ModelExchange, iteratesEventsAndForwardsWarningsAndCallbacks)
{
    const ModelExchangeFixture fixture("warning");
    {
        fmi3::ModelExchange model(fixture.path(), "fixture");
        EXPECT_EQ(fixture.live(), 1);
        int messages = 0;
        fmi3Status loggedStatus = fmi3OK;
        std::string loggedCategory;
        std::string loggedMessage;
        model.setLogger(
            [&](fmi3Status status, std::string_view category, std::string_view message) {
                loggedStatus = status;
                loggedCategory = category;
                loggedMessage = message;
                ++messages;
            });
        model.enterInitialization(0.0, 1.0);
        EXPECT_EQ(messages, 1);
        EXPECT_EQ(loggedStatus, fmi3Warning);
        EXPECT_EQ(loggedCategory, "fixture");
        EXPECT_EQ(loggedMessage, "initializing");
        const auto initial = model.exitInitialization();
        EXPECT_FALSE(initial.terminate);
        EXPECT_TRUE(initial.statesChanged);
        EXPECT_TRUE(initial.nominalsChanged);
        EXPECT_EQ(initial.nextEventTime, 0.5);
        EXPECT_EQ(model.stateCount(), 1U);
        EXPECT_EQ(model.indicatorCount(), 1U);
        EXPECT_TRUE(model.needsCompletedIntegratorStep());
        EXPECT_TRUE(model.completedIntegratorStep().enterEvent);
        bool applied = false;
        const auto event = model.enterEventMode([&]() { applied = true; });
        EXPECT_TRUE(applied);
        EXPECT_TRUE(event.statesChanged);
        EXPECT_TRUE(event.nominalsChanged);
        std::array<double, 1> derivative{};
        model.getDerivatives(derivative);
        EXPECT_DOUBLE_EQ(derivative[0], -1.0);
        model.terminate();
        EXPECT_EQ(fixture.terminated(), 1);
        EXPECT_THROW(model.setTime(0.1), std::logic_error);
    }
    EXPECT_EQ(fixture.live(), 0);
}

TEST(fmi3ModelExchange, propagatesTerminationAndOptionalCompletedSteps)
{
    {
        const ModelExchangeFixture fixture("terminate-init");
        {
            fmi3::ModelExchange model(fixture.path(), "fixture");
            model.enterInitialization(0.0, 1.0);
            EXPECT_TRUE(model.exitInitialization().terminate);
            model.terminate();
        }
        EXPECT_EQ(fixture.live(), 0);
        EXPECT_EQ(fixture.terminated(), 1);
    }
    {
        const ModelExchangeFixture fixture("terminate-step");
        {
            fmi3::ModelExchange model(fixture.path(), "fixture");
            model.enterInitialization(0.0, 1.0);
            ASSERT_FALSE(model.exitInitialization().terminate);
            EXPECT_TRUE(model.completedIntegratorStep().terminate);
        }
        EXPECT_EQ(fixture.live(), 0);
        EXPECT_EQ(fixture.terminated(), 1);
    }
    {
        const ModelExchangeFixture fixture("normal", false);
        fmi3::ModelExchange model(fixture.path(), "fixture");
        model.enterInitialization(0.0, 1.0);
        ASSERT_FALSE(model.exitInitialization().terminate);
        EXPECT_FALSE(model.needsCompletedIntegratorStep());
        EXPECT_FALSE(model.completedIntegratorStep().enterEvent);
    }
}

TEST(fmi3ModelExchange, cleansUpAfterInstantiationFailure)
{
    const ModelExchangeFixture fixture("fail-instantiate");
    EXPECT_THROW(fmi3::ModelExchange(fixture.path(), "fixture"), std::runtime_error);
    EXPECT_EQ(fixture.live(), 0);
}

TEST(fmi3ModelExchange, cleansUpAfterInitializationFailure)
{
    const ModelExchangeFixture fixture("fail-initialization");
    {
        fmi3::ModelExchange model(fixture.path(), "fixture");
        EXPECT_THROW(model.enterInitialization(0.0, 1.0), fmi3::StatusError);
    }
    EXPECT_EQ(fixture.live(), 0);
}

TEST(fmi3ModelExchange, cleansUpAfterDerivativeFailure)
{
    const ModelExchangeFixture fixture("fail-derivative");
    {
        fmi3::ModelExchange model(fixture.path(), "fixture");
        model.enterInitialization(0.0, 1.0);
        ASSERT_FALSE(model.exitInitialization().terminate);
        std::array<double, 1> derivative{};
        EXPECT_THROW(model.getDerivatives(derivative), fmi3::StatusError);
        EXPECT_THROW(model.setTime(0.1), std::logic_error);
    }
    EXPECT_EQ(fixture.live(), 0);
}

TEST(fmi3ModelExchange, cleansUpAfterNonconvergingEvents)
{
    const ModelExchangeFixture fixture("nonconverging");
    {
        fmi3::ModelExchange model(fixture.path(), "fixture");
        model.enterInitialization(0.0, 1.0);
        EXPECT_THROW(model.exitInitialization(), std::runtime_error);
    }
    EXPECT_EQ(fixture.live(), 0);
}
