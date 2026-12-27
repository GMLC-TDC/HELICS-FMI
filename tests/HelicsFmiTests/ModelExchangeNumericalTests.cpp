/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#include "FmiModelExchangeFederate.hpp"
#include "fmi/fmi_import/fmi3ModelExchange.h"
#include "fmi/fmi_import/fmiImport.h"
#include "helics/application_api/FederateInfo.hpp"
#include "helics/application_api/ValueFederate.hpp"
#include "helics/core/CoreTypes.hpp"
#include "helics/core/helicsTime.hpp"
#include "temporaryFmuDirectory.h"
#include "utilities/zipUtilities.h"

#include "gtest/gtest.h"
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <future>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {
using State = std::array<double, 2>;

State vanDerPolDerivative(const State& state)
{
    constexpr double muValue = 1.5;
    return {state[1], (muValue * (1.0 - (state[0] * state[0])) * state[1]) - state[0]};
}

State shifted(const State& state, const State& slope, double step)
{
    return {state[0] + (step * slope[0]), state[1] + (step * slope[1])};
}

void advanceVanDerPol(State& state, double duration)
{
    // Independent fixed-step RK4 reference for the CVODE trajectory.
    const int steps = static_cast<int>(std::round(duration / 0.0001));
    const double step = duration / steps;
    for (int index = 0; index < steps; ++index) {
        const auto first = vanDerPolDerivative(state);
        const auto second = vanDerPolDerivative(shifted(state, first, step / 2.0));
        const auto third = vanDerPolDerivative(shifted(state, second, step / 2.0));
        const auto fourth = vanDerPolDerivative(shifted(state, third, step));
        for (std::size_t component = 0; component < state.size(); ++component) {
            state[component] += (step / 6.0) *
                (first[component] + (2.0 * second[component]) + (2.0 * third[component]) +
                 fourth[component]);
        }
    }
}

void checkTrajectory(bool fmi3, bool vanDerPol, double startTime = 0.0)
{
    const TemporaryFmuDirectory directory;
    const auto archive = std::filesystem::path(fmi3 ? FMI3_REFERENCE_DIR : FMI_REFERENCE_DIR) /
        (vanDerPol ? "VanDerPol.fmu" : "Dahlquist.fmu");
    FmiLibrary library;
    helics::FederateInfo info(helics::CoreType::INPROC);
    info.coreInitString = "--autobroker";
    info.brokerInitString = "-f2";
    std::shared_ptr<helicsfmi::FmiModelExchangeFederate> federate;
    if (fmi3) {
        ASSERT_EQ(utilities::unzip(archive.string(), directory.path().string()), 0);
        auto instance = std::make_unique<fmi3::ModelExchange>(directory.path(), "model");
        federate = std::make_shared<helicsfmi::FmiModelExchangeFederate>("model",
                                                                         std::move(instance),
                                                                         info);
    } else {
        ASSERT_TRUE(library.loadFMU(archive.string(), directory.path().string()));
        auto instance = library.createModelExchangeObject("model");
        ASSERT_TRUE(instance);
        federate = std::make_shared<helicsfmi::FmiModelExchangeFederate>("model",
                                                                         std::move(instance),
                                                                         info);
    }
    federate->set(std::string(vanDerPol ? "mu" : "k"), std::string(vanDerPol ? "1.5" : "2"));
    federate->setOutputs(vanDerPol ? std::vector<std::string>{"x0", "x1"} :
                                     std::vector<std::string>{"x"});
    federate->configure(0.25, startTime);
    info.coreInitString.clear();
    helics::ValueFederate peer("peer", info);
    auto& position = peer.registerSubscription(vanDerPol ? "model/x0" : "model/x");
    position.setDefault(-100.0);
    helics::Input* velocity = nullptr;
    if (vanDerPol) {
        velocity = &peer.registerSubscription("model/x1");
        velocity->setDefault(-100.0);
    }
    auto run = std::async(std::launch::async, [federate]() { return federate->run(2.25); });
    peer.enterExecutingMode();
    State expected{2.0, 0.0};
    double previous = 0.0;
    for (const double sample : {0.25, 0.5, 1.0, 2.0}) {
        SCOPED_TRACE(sample);
        const helics::Time target = sample + 0.000001;
        helics::Time granted = helics::timeZero;
        for (int count = 0; count < 100 && granted < target; ++count) {
            granted = peer.requestTime(target);
        }
        EXPECT_EQ(granted, target);
        if (vanDerPol) {
            advanceVanDerPol(expected, sample - previous);
            EXPECT_NEAR(position.getValue<double>(), expected[0], 0.00002);
            EXPECT_NEAR(velocity->getValue<double>(), expected[1], 0.00002);
        } else {
            EXPECT_NEAR(position.getValue<double>(), std::exp(-2.0 * sample), 0.000002);
        }
        previous = sample;
    }
    peer.finalize();
    EXPECT_TRUE(run.get());
}
}  // namespace

TEST(modelExchangeNumerics, fmi2Dahlquist)
{
    checkTrajectory(false, false);
}

TEST(modelExchangeNumerics, fmi3Dahlquist)
{
    checkTrajectory(true, false);
}

TEST(modelExchangeNumerics, fmi2VanDerPol)
{
    checkTrajectory(false, true);
}

TEST(modelExchangeNumerics, fmi3VanDerPol)
{
    checkTrajectory(true, true);
}

TEST(modelExchangeNumerics, fmi2NonzeroStartTime)
{
    checkTrajectory(false, false, 10.0);
}

TEST(modelExchangeNumerics, fmi3NonzeroStartTime)
{
    checkTrajectory(true, false, 10.0);
}
