/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#include "Fmi3CoSimFederate.hpp"
#include "fmi/fmi_import/fmi3CoSimulation.h"
#include "helics/application_api/FederateInfo.hpp"
#include "helics/application_api/ValueFederate.hpp"
#include "helics/application_api/queryFunctions.hpp"
#include "helics/core/CoreTypes.hpp"
#include "temporaryFmuDirectory.h"
#include "utilities/zipUtilities.h"

#include "gtest/gtest.h"
#include <filesystem>
#include <future>
#include <memory>
#include <string>
#include <utility>

TEST(fmi3Helics, feedthroughExchangesValuesAtGrantedTimes)
{
    const TemporaryFmuDirectory directory;
    const auto fmu = std::filesystem::path(FMI3_REFERENCE_DIR) / "Feedthrough.fmu";
    ASSERT_EQ(utilities::unzip(fmu.string(), directory.path().string()), 0);
    auto instance = std::make_unique<fmi3::CoSimulation>(directory.path(), "feedthrough");
    helics::FederateInfo info(helics::CoreType::INPROC);
    info.coreInitString = "--autobroker";
    info.brokerInitString = "-f2";
    auto federate =
        std::make_shared<helicsfmi::Fmi3CoSimFederate>("fmi3fed", std::move(instance), info);
    federate->configure(0.1, {"Float64_continuous_input"}, {"Float64_continuous_output"});
    info.coreInitString.clear();
    helics::ValueFederate peer("peer", info);
    auto run = std::async(std::launch::async, [federate]() { return federate->run(0.3); });

    peer.enterInitializingModeIterative();
    const auto inputs = helics::vectorizeQueryResult(peer.query("fmi3fed", "inputs"));
    const auto outputs = helics::vectorizeQueryResult(peer.query("fmi3fed", "publications"));
    EXPECT_EQ(inputs.size(), 1U);
    EXPECT_EQ(outputs.size(), 1U);
    if (inputs.size() == 1 && outputs.size() == 1) {
        auto& publication = peer.registerPublication<double>("");
        publication.addInputTarget(inputs.front());
        auto& subscription = peer.registerSubscription(outputs.front());
        subscription.setDefault(-1.0);
        peer.enterInitializingMode();
        publication.publish(13.5);
        peer.enterExecutingMode();
        double value = -1.0;
        for (int i = 0; i < 3; ++i) {
            const auto granted = peer.requestTime(0.3);
            value = subscription.getValue<double>();
            if (value == 13.5 || granted >= 0.3) {
                break;
            }
        }
        EXPECT_DOUBLE_EQ(value, 13.5);
    }
    peer.finalize();
    EXPECT_TRUE(run.get());
}
