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
#include "helics/helics_enums.h"
#include "temporaryFmuDirectory.h"
#include "utilities/zipUtilities.h"

#include "gtest/gtest.h"
#include <filesystem>
#include <future>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {
void checkModelExchange(bool fmi3, const std::string& model)
{
    const TemporaryFmuDirectory directory;
    const auto archive =
        std::filesystem::path(fmi3 ? FMI3_REFERENCE_DIR : FMI_REFERENCE_DIR) / (model + ".fmu");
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
    const bool ball = model == "BouncingBall";
    federate->setOutputs(ball ? std::vector<std::string>{"h", "v"} :
                                std::vector<std::string>{"counter"});
    federate->configure(0.1);
    info.coreInitString.clear();
    helics::ValueFederate peer("peer", info);
    auto& first = peer.registerSubscription(ball ? "model/h" : "model/counter", ball ? "cm" : "");
    first.setDefault(-100.0);
    helics::Input* second = nullptr;
    if (ball) {
        second = &peer.registerSubscription("model/v");
        second->setDefault(-100.0);
    }
    auto run = std::async(std::launch::async,
                          [federate, ball]() { return federate->run(ball ? 0.6 : 1.2); });
    peer.enterExecutingMode();
    const helics::Time sample = ball ? 0.55 : 1.1;
    for (int count = 0; count < 30; ++count) {
        if (peer.requestTime(sample) >= sample) {
            break;
        }
    }
    if (ball) {
        EXPECT_NEAR(first.getValue<double>(), 13.9, 1.0);
        EXPECT_NEAR(second->getValue<double>(), 2.624, 0.02);
    } else {
        EXPECT_DOUBLE_EQ(first.getValue<double>(), 2.0);
    }
    peer.finalize();
    EXPECT_TRUE(run.get());
}

void checkInputEvent(bool fmi3, bool atStop = false)
{
    const TemporaryFmuDirectory directory;
    const auto archive =
        std::filesystem::path(fmi3 ? FMI3_REFERENCE_DIR : FMI_REFERENCE_DIR) / "Feedthrough.fmu";
    FmiLibrary library;
    helics::FederateInfo info(helics::CoreType::INPROC);
    info.coreInitString = "--autobroker";
    info.brokerInitString = "-f2";
    info.setFlagOption(HELICS_FLAG_UNINTERRUPTIBLE, atStop);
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
    federate->setInputs({"Float64_discrete_input"});
    federate->setOutputs({"Float64_discrete_output"});
    federate->configure(0.1);
    info.coreInitString.clear();
    info.setFlagOption(HELICS_FLAG_UNINTERRUPTIBLE, false);
    helics::ValueFederate peer("peer", info);
    auto& publication = peer.registerPublication<double>("");
    publication.addInputTarget("model/Float64_discrete_input");
    auto& subscription = peer.registerSubscription("model/Float64_discrete_output");
    subscription.setDefault(-100.0);
    auto run = std::async(std::launch::async,
                          [federate, atStop]() { return federate->run(atStop ? 0.1 : 0.3); });
    peer.enterExecutingMode();
    helics::Time time = helics::timeZero;
    for (int count = 0; count < 20 && time < 0.05; ++count) {
        time = peer.requestTime(0.05);
    }
    EXPECT_EQ(time, 0.05);
    publication.publish(7.0);
    for (int count = 0; count < 20; ++count) {
        const auto granted = peer.requestTime(0.25);
        if (subscription.getValue<double>() == 7.0) {
            EXPECT_LT(granted, 0.2);
            break;
        }
        if (granted >= 0.25) {
            break;
        }
    }
    EXPECT_DOUBLE_EQ(subscription.getValue<double>(), 7.0);
    peer.finalize();
    EXPECT_TRUE(run.get());
}
}  // namespace

TEST(modelExchangeHelics, fmi2StateEvent)
{
    checkModelExchange(false, "BouncingBall");
}

TEST(modelExchangeHelics, fmi3StateEvent)
{
    checkModelExchange(true, "BouncingBall");
}

TEST(modelExchangeHelics, fmi2TimeEventWithoutContinuousStates)
{
    checkModelExchange(false, "Stair");
}

TEST(modelExchangeHelics, fmi3TimeEventWithoutContinuousStates)
{
    checkModelExchange(true, "Stair");
}

TEST(modelExchangeHelics, fmi2DiscreteInputBetweenGrants)
{
    checkInputEvent(false);
}

TEST(modelExchangeHelics, fmi3DiscreteInputBetweenGrants)
{
    checkInputEvent(true);
}

TEST(modelExchangeHelics, fmi3DiscreteInputAtStop)
{
    checkInputEvent(true, true);
}

TEST(modelExchangeHelics, fmi2DiscreteInputAtStop)
{
    checkInputEvent(false, true);
}
