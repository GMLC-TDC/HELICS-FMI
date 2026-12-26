/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#include "fmi/fmi_import/fmi3ModelExchange.h"
#include "fmi/fmi_import/fmiEnumDefinitions.h"
#include "fmi/fmi_import/fmiImport.h"
#include "fmi/fmi_import/fmiInfo.h"
#include "fmi/fmi_import/fmiObjects.h"
#include "temporaryFmuDirectory.h"
#include "utilities/zipUtilities.h"

#include "gtest/gtest.h"
#include <array>
#include <filesystem>
#include <stdexcept>
#include <string>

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
