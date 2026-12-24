/*
Copyright (c) 2017-2023,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC.  See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "exeTestHelper.h"
#include "helics-fmi/helics-fmi-config.h"
#include "helicsFmiRunner.hpp"
#include "temporaryFmuDirectory.h"

#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include <filesystem>
#include <string>

static const std::string inputDir = std::string(TEST_DIR) + "/";

TEST(exeTests, nonExistingFile)
{
    const exeTestRunner hfmi(HELICS_EXE_LOC, "helics-fmi");

    /**test that things run to completion with auto broker*/
    auto out = hfmi.runAsync(std::string("--autobroker ") + inputDir + "nonExistent.fmu");
    EXPECT_NE(out.get(), 0);
}

TEST(exeTests, invalidZip)
{
    const exeTestRunner hfmi(HELICS_EXE_LOC, "helics-fmi");

    /**test that things run to completion with auto broker*/
    auto out = hfmi.runAsync(std::string("--autobroker ") + inputDir + "dummy.fmu");
    EXPECT_NE(out.get(), 0);
}

TEST(exeTests, invalidFMU)
{
    const exeTestRunner hfmi(HELICS_EXE_LOC, "helics-fmi");

    /**test that things run to completion with auto broker*/
    auto out = hfmi.runAsync(std::string("--autobroker ") + inputDir + "validZip.fmu");
    EXPECT_NE(out.get(), 0);
}

TEST(exeTests, missingSO)
{
    TemporaryFmuDirectory extraction;
    const exeTestRunner hfmi(HELICS_EXE_LOC, "helics-fmi");

    /**test that things run to completion with auto broker*/
    auto out = hfmi.runAsync(std::string("--autobroker --extractpath=\"") +
                             extraction.path().generic_string() + "\" \"" + inputDir +
                             "missingSO.fmu\"");
    EXPECT_NE(out.get(), 0);
    EXPECT_TRUE(std::filesystem::exists(extraction.path() / "missingSO" / "modelDescription.xml"));
}

static const std::string inputFile = std::string(FMI_REFERENCE_DIR) + "Resource.fmu";

TEST(exeTests, flagCheck)
{
    const exeTestRunner hfmi(HELICS_EXE_LOC, "helics-fmi");

    /**test that things run to completion with auto broker*/
    auto out = hfmi.run(std::string("--autobroker --set unknown=45.6 ") + inputFile);
    EXPECT_NE(out, 0);
}
