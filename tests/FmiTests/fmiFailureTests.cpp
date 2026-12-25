/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC.  See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "fmi/fmi_import/fmiEnumDefinitions.h"
#include "fmi/fmi_import/fmiImport.h"
#include "fmi/fmi_import/fmiInfo.h"
#include "temporaryFmuDirectory.h"
#include "utilities/zipUtilities.h"

#include "gtest/gtest.h"
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

static constexpr std::string_view inputDir = FMI_REFERENCE_DIR;

TEST(invalidFMU, nonExistingFile)
{
    FmiLibrary fmi;
    bool res{true};
    EXPECT_NO_THROW(res = fmi.loadFMU(std::string(inputDir) + "/nonExistingFmu.fmu"));
    EXPECT_FALSE(res);
    EXPECT_FALSE(fmi.isXmlLoaded());
    EXPECT_FALSE(fmi.isSoLoaded());

    fmi.close();
}

TEST(invalidFMU, invalidZip)
{
    FmiLibrary fmi;
    bool res{true};
    EXPECT_NO_THROW(res = fmi.loadFMU(std::string(inputDir) + "/dummy.fmu"));
    EXPECT_FALSE(res);
    EXPECT_FALSE(fmi.isXmlLoaded());
    EXPECT_FALSE(fmi.isSoLoaded());

    fmi.close();
}

TEST(invalidFMU, invalidFMU)
{
    FmiLibrary fmi;
    bool res{true};
    EXPECT_NO_THROW(res = fmi.loadFMU(std::string(inputDir) + "/validZip.fmu"));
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

TEST(invalidFMU, versionDispatchRejectsNonFmi2Descriptions)
{
    const auto reference =
        std::filesystem::path(TEST_DIR) / "../../ThirdParty/reference/Feedthrough";
    FmiInfo info;
    ASSERT_EQ(info.loadFile((reference / "FMI2.xml").string()), 0);
    EXPECT_EQ(info.getString("fmiVersion"), "2.0");
    EXPECT_GT(info.getCounts(fmiVariableType::any), 0);

    // Use an actual FMI 3 reference description, including its typed variables.
    EXPECT_EQ(info.loadFile((reference / "FMI3.xml").string()), FmiInfo::unsupportedVersion);
    EXPECT_EQ(info.getString("fmiVersion"), "3.0");
    EXPECT_EQ(info.getCounts(fmiVariableType::any), 0);
    EXPECT_FALSE(info.checkFlag(coSimulationCapable));

    const TemporaryFmuDirectory directory;
    const auto description = directory.path() / "modelDescription.xml";
    const auto writeDescription = [&](const std::string& text) {
        std::ofstream file(description);
        file << text;
    };
    writeDescription(R"(<fmiModelDescription fmiVersion="1.0"/>)");
    EXPECT_EQ(info.loadFile(description.string()), FmiInfo::unsupportedVersion);
    EXPECT_EQ(info.getString("fmiVersion"), "1.0");
    writeDescription(R"(<fmiModelDescription fmiVersion="nonsense"/>)");
    EXPECT_EQ(info.loadFile(description.string()), FmiInfo::unsupportedVersion);
    writeDescription(R"(<fmiModelDescription/>)");
    EXPECT_EQ(info.loadFile(description.string()), FmiInfo::invalidVersion);
    EXPECT_TRUE(info.getString("fmiVersion").empty());
    writeDescription(R"(<wrongRoot fmiVersion="2.0"/>)");
    EXPECT_EQ(info.loadFile(description.string()), FmiInfo::invalidDescription);
    writeDescription("<fmiModelDescription");
    EXPECT_EQ(info.loadFile(description.string()), FmiInfo::invalidDescription);
}

TEST(invalidFMU, failedVersionReloadCannotUsePreviousFmi2Description)
{
    const TemporaryFmuDirectory directory;
    const auto reference =
        std::filesystem::path(TEST_DIR) / "../../ThirdParty/reference/Feedthrough";
    const auto description = directory.path() / "modelDescription.xml";
    std::filesystem::copy_file(reference / "FMI2.xml", description);

    FmiLibrary fmi;
    ASSERT_TRUE(fmi.loadFMU(directory.path().string()));
    ASSERT_TRUE(fmi.isXmlLoaded());
    EXPECT_TRUE(fmi.checkFlag(coSimulationCapable));

    std::filesystem::copy_file(reference / "FMI3.xml",
                               description,
                               std::filesystem::copy_options::overwrite_existing);
    EXPECT_FALSE(fmi.loadFMU(directory.path().string()));
    EXPECT_FALSE(fmi.isXmlLoaded());
    EXPECT_EQ(fmi.getErrorCode(), FmiInfo::unsupportedVersion);
    EXPECT_EQ(fmi.getInfo()->getString("fmiVersion"), "3.0");
    EXPECT_FALSE(fmi.checkFlag(coSimulationCapable));
    EXPECT_NO_THROW(fmi.loadSharedLibrary());
    EXPECT_FALSE(fmi.isSoLoaded());

    std::filesystem::copy_file(reference / "FMI2.xml",
                               description,
                               std::filesystem::copy_options::overwrite_existing);
    EXPECT_TRUE(fmi.loadFMU(directory.path().string()));
    EXPECT_TRUE(fmi.isXmlLoaded());
    EXPECT_EQ(fmi.getErrorCode(), 0);
    EXPECT_TRUE(fmi.checkFlag(coSimulationCapable));
}

TEST(invalidFMU, fmi3DescriptionInArchiveIsRejectedBeforeLoadingBinary)
{
    const TemporaryFmuDirectory directory;
    const TemporaryFmuDirectory extraction;
    const auto description = directory.path() / "modelDescription.xml";
    const auto archive = directory.path() / "fmi3.fmu";
    const auto reference =
        std::filesystem::path(TEST_DIR) / "../../ThirdParty/reference/Feedthrough/FMI3.xml";
    std::filesystem::copy_file(reference, description);
    ASSERT_EQ(utilities::zip(archive.string(), {description.string()}), 0);

    FmiLibrary fmi;
    std::string message;
    fmi.getLogger()->setLoggerCallback(
        [&](std::string_view, std::string_view text) { message = text; });
    EXPECT_FALSE(fmi.loadFMU(archive.string(), extraction.path().string()));
    EXPECT_EQ(fmi.getErrorCode(), FmiInfo::unsupportedVersion);
    EXPECT_FALSE(fmi.isXmlLoaded());
    EXPECT_FALSE(fmi.isSoLoaded());
    EXPECT_NE(message.find("3.0"), std::string::npos);
}

TEST(invalidFMU, realFmi3ReferenceArchiveIsRejectedBeforeLoadingBinary)
{
    const auto referenceFmu = std::filesystem::path(FMI3_REFERENCE_DIR) / "Feedthrough.fmu";
    ASSERT_TRUE(std::filesystem::is_regular_file(referenceFmu));
    const TemporaryFmuDirectory extraction;
    FmiLibrary fmi;
    EXPECT_FALSE(fmi.loadFMU(referenceFmu.string(), extraction.path().string()));
    EXPECT_EQ(fmi.getErrorCode(), FmiInfo::unsupportedVersion);
    EXPECT_EQ(fmi.getInfo()->getString("fmiVersion"), "3.0");
    EXPECT_FALSE(fmi.isXmlLoaded());
    EXPECT_FALSE(fmi.isSoLoaded());
}
