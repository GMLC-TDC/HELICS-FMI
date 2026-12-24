/*
Copyright (c) 2017-2023,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC.  See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "fmi/fmi_import/fmiImport.h"
#include "fmi/fmi_import/fmiObjects.h"
#include "temporaryFmuDirectory.h"

#include "gtest/gtest.h"
#include <filesystem>
#include <string>

static const std::string inputDir = std::string(FMI_REFERENCE_DIR) + "/";

TEST(invalidFMU, nonExistingFile)
{
    FmiLibrary fmi;
    bool res{true};
    EXPECT_NO_THROW(res = fmi.loadFMU(inputDir + "nonExistingFmu.fmu"));
    EXPECT_FALSE(res);
    EXPECT_FALSE(fmi.isXmlLoaded());
    EXPECT_FALSE(fmi.isSoLoaded());

    fmi.close();
}

TEST(invalidFMU, invalidZip)
{
    FmiLibrary fmi;
    bool res{true};
    EXPECT_NO_THROW(res = fmi.loadFMU(inputDir + "dummy.fmu"));
    EXPECT_FALSE(res);
    EXPECT_FALSE(fmi.isXmlLoaded());
    EXPECT_FALSE(fmi.isSoLoaded());

    fmi.close();
}

TEST(invalidFMU, invalidFMU)
{
    FmiLibrary fmi;
    bool res{true};
    EXPECT_NO_THROW(res = fmi.loadFMU(inputDir + "validZip.fmu"));
    EXPECT_FALSE(res);
    EXPECT_FALSE(fmi.isXmlLoaded());
    EXPECT_FALSE(fmi.isSoLoaded());

    fmi.close();
}

TEST(invalidFMU, missingSO)
{
    TemporaryFmuDirectory extraction;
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
