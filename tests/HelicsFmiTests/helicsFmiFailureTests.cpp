/*
Copyright (c) 2017-2023,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC.  See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "FmiCoSimFederate.hpp"
#include "FmiHelics.hpp"
#include "fmi/fmi_import/fmiImport.h"
#include "helics/application_api/BrokerApp.hpp"
#include "helics/application_api/FederateInfo.hpp"
#include "helics/core/CoreTypes.hpp"
#include "temporaryFmuDirectory.h"

#include "gtest/gtest.h"
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>

static constexpr char inputDir[] = FMI_REFERENCE_DIR "/";

TEST(invalidFMU, nonExistingFile)
{
    helics::BrokerApp broker(helics::CoreType::INPROC, "-f1");
    ASSERT_TRUE(broker.isConnected());

    helics::FederateInfo fedInfo(helics::CoreType::INPROC);
    fedInfo.broker = broker.getIdentifier();
    fedInfo.forceNewCore = true;
    std::shared_ptr<helicsfmi::CoSimFederate> csFed;
    EXPECT_THROW(csFed = std::make_shared<helicsfmi::CoSimFederate>(
                     "bball", std::string(inputDir) + "nonExistent.fmu", fedInfo),
                 helicsfmi::Error);

    EXPECT_FALSE(csFed);

    // Finalization can return while the broker still accepts new cores.
    // Wait for shutdown before another test uses --autobroker.
    csFed.reset();
    const bool disconnected = broker.waitForDisconnect(std::chrono::seconds{5});
    if (!disconnected) {
        broker.forceTerminate();
    }
    EXPECT_TRUE(disconnected);

    std::filesystem::remove("testOut.csv");
}

TEST(invalidFMU, invalidZip)
{
    FmiLibrary fmi;
    bool res{true};
    EXPECT_NO_THROW(res = fmi.loadFMU(std::string(inputDir) + "dummy.fmu"));
    EXPECT_FALSE(res);
    EXPECT_FALSE(fmi.isXmlLoaded());
    EXPECT_FALSE(fmi.isSoLoaded());

    fmi.close();
}

TEST(invalidFMU, invalidFMU)
{
    FmiLibrary fmi;
    bool res{true};
    EXPECT_NO_THROW(res = fmi.loadFMU(std::string(inputDir) + "validZip.fmu"));
    EXPECT_FALSE(res);
    EXPECT_FALSE(fmi.isXmlLoaded());
    EXPECT_FALSE(fmi.isSoLoaded());

    fmi.close();
}

TEST(invalidFMU, missingSO)
{
    const TemporaryFmuDirectory extraction;
    FmiLibrary fmi;
    bool res{true};
    EXPECT_NO_THROW(res = fmi.loadFMU((std::filesystem::path(TEST_DIR) / "missingSO.fmu").string(),
                                      extraction.path().string()));
    ASSERT_TRUE(res);
    EXPECT_TRUE(fmi.isXmlLoaded());
    EXPECT_TRUE(std::filesystem::exists(extraction.path() / "missingSO" / "modelDescription.xml"));
    EXPECT_NO_THROW(fmi.loadSharedLibrary());
    EXPECT_FALSE(fmi.isSoLoaded());

    fmi.close();
}
