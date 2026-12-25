/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "FmiCoSimFederate.hpp"
#include "fmi/fmi_import/fmiImport.h"
#include "fmi/fmi_import/fmiObjects.h"
#include "helics/application_api/FederateInfo.hpp"
#include "helics/application_api/ValueFederate.hpp"
#include "helics/application_api/queryFunctions.hpp"
#include "helics/core/CoreTypes.hpp"
#include "temporaryFmuDirectory.h"

#include "gtest/gtest.h"
#include <filesystem>
#include <future>
#include <memory>
#include <string>
#include <utility>

TEST(fmi2Helics, handlesAnInputBetweenRequestedCommunicationPoints)
{
    const TemporaryFmuDirectory directory;
    FmiLibrary library;
    ASSERT_TRUE(
        library.loadFMU((std::filesystem::path(FMI_REFERENCE_DIR) / "Feedthrough.fmu").string(),
                        directory.path().string()));
    auto instance = library.createCoSimulationObject("timed");
    ASSERT_TRUE(instance);
    helics::FederateInfo info(helics::CoreType::INPROC);
    info.coreInitString = "--autobroker";
    info.brokerInitString = "-f2";
    auto federate = std::make_shared<helicsfmi::CoSimFederate>("timed", std::move(instance), info);
    federate->setInputs({"Float64_continuous_input"});
    federate->setOutputs({"Float64_continuous_output"});
    federate->configure(0.1);
    info.coreInitString.clear();
    helics::ValueFederate peer("peer", info);
    auto run = std::async(std::launch::async, [federate]() { federate->run(0.3); });
    peer.enterInitializingModeIterative();
    const auto inputs = helics::vectorizeQueryResult(peer.query("timed", "inputs"));
    const auto outputs = helics::vectorizeQueryResult(peer.query("timed", "publications"));
    EXPECT_EQ(inputs.size(), 1U);
    EXPECT_EQ(outputs.size(), 1U);
    if (inputs.size() == 1 && outputs.size() == 1) {
        auto& publication = peer.registerPublication<double>("");
        publication.addInputTarget(inputs.front());
        auto& subscription = peer.registerSubscription(outputs.front());
        subscription.setDefault(-1.0);
        peer.enterExecutingMode();
        EXPECT_EQ(peer.requestTime(0.05), 0.05);
        publication.publish(7.0);
        double value = -1.0;
        for (int i = 0; i < 5; ++i) {
            const auto granted = peer.requestTime(0.3);
            value = subscription.getValue<double>();
            if (value == 7.0 || granted >= 0.3) {
                break;
            }
        }
        EXPECT_DOUBLE_EQ(value, 7.0);
    }
    peer.finalize();
    run.get();
}
