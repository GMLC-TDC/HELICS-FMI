/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC.  See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "helics/application_api/Federate.hpp"
#include "helics/application_api/ValueFederate.hpp"
#include "helics/application_api/queryFunctions.hpp"
#include "helicsFmiRunner.hpp"
#include "temporaryFmuDirectory.h"

#include "gtest/gtest.h"
#include <filesystem>
#include <format>
#include <fstream>
#include <string>

// using ::testing::HasSubstr;

static constexpr char bballFile[] = FMI_REFERENCE_DIR "BouncingBall.fmu";
static constexpr char ftFile[] = FMI_REFERENCE_DIR "Feedthrough.fmu";
static constexpr char fmi3File[] = FMI3_REFERENCE_DIR "BouncingBall.fmu";
static constexpr char fmi3Resource[] = FMI3_REFERENCE_DIR "Resource.fmu";

using helicsfmi::FmiRunner;

TEST(runnerTests, modelExchangeFmi2AndFmi3)
{
    for (const auto* file : {bballFile, fmi3File}) {
        SCOPED_TRACE(file);
        FmiRunner runner;
        ASSERT_EQ(runner.parse(std::string("--autobroker --coretype=inproc --modelexchange ") +
                               "--step=0.1s --stoptime=0.6s --output_variables=h,v " + file),
                  0);
        ASSERT_EQ(runner.load(), 0);
        ASSERT_EQ(runner.initialize(), 0);
        EXPECT_EQ(runner.run(), 0);
        EXPECT_EQ(runner.close(), 0);
    }
}

TEST(runnerTests, modelExchangeSystemFile)
{
    const TemporaryFmuDirectory directory;
    const auto config = directory.path() / "exchange.json";
    const auto fmi2 =
        (std::filesystem::path(FMI_REFERENCE_DIR) / "BouncingBall.fmu").generic_string();
    const auto fmi3 =
        (std::filesystem::path(FMI3_REFERENCE_DIR) / "BouncingBall.fmu").generic_string();
    {
        std::ofstream out(config);
        out << R"({"autobroker":true,"coretype":"inproc","step":"0.1s","stop":"1.2s",)"
            << R"("brokerinitstring":"-f2","fmus":[{"name":"fmi2","fmu":")" << fmi2
            << R"(","parameters":{"g":-9.5}},{"name":"fmi3","fmu":")" << fmi3
            << R"(","parameters":{"field":"g","value":-9.5}}]})";
    }
    FmiRunner runner;
    ASSERT_EQ(runner.parse("--modelexchange \"" + config.generic_string() + "\""), 0);
    ASSERT_EQ(runner.load(), 0);
    ASSERT_EQ(runner.initialize(), 0);
    EXPECT_EQ(runner.run(), 0);
    EXPECT_EQ(runner.close(), 0);
}

TEST(runnerTests, fmi3CoSimulation)
{
    FmiRunner runner;
    ASSERT_EQ(runner.parse(
                  std::string("--autobroker --coretype=inproc --step=0.1s --stoptime=0.35s ") +
                  "--output_variables=h " + fmi3File),
              0);
    ASSERT_EQ(runner.load(), 0);
    ASSERT_EQ(runner.initialize(), 0);
    EXPECT_EQ(runner.run(), 0);
    EXPECT_EQ(runner.close(), 0);
}

TEST(runnerTests, fmi3StepFailureReturnsError)
{
    FmiRunner runner;
    ASSERT_EQ(runner.parse(
                  std::string("--autobroker --coretype=inproc --step=0.1s --stoptime=0.3s ") +
                  "--output_variables=y " + fmi3Resource),
              0);
    ASSERT_EQ(runner.load(), 0);
    ASSERT_EQ(runner.initialize(), 0);
    EXPECT_EQ(runner.run(), FmiRunner::FMU_ERROR);
    EXPECT_EQ(runner.close(), 0);
}

TEST(runnerTests, mixedFmi2AndFmi3SystemFile)
{
    const TemporaryFmuDirectory directory;
    const auto config = directory.path() / "mixed.json";
    const auto fmi2 =
        (std::filesystem::path(FMI_REFERENCE_DIR) / "Feedthrough.fmu").generic_string();
    const auto fmi3 =
        (std::filesystem::path(FMI3_REFERENCE_DIR) / "BouncingBall.fmu").generic_string();
    {
        std::ofstream out(config);
        out << R"({"autobroker":true,"coretype":"inproc","step":"0.1s","stop":"0.3s",)"
            << R"("brokerinitstring":"-f2","fmus":[{"name":"fmi2","fmu":")" << fmi2
            << R"("},{"name":"fmi3","fmu":")" << fmi3 << R"(","parameters":{"g":-9.5}}]})";
    }
    FmiRunner runner;
    ASSERT_EQ(runner.parse('"' + config.generic_string() + '"'), 0);
    ASSERT_EQ(runner.load(), 0);
    ASSERT_EQ(runner.initialize(), 0);
    EXPECT_EQ(runner.run(), 0);
    EXPECT_EQ(runner.close(), 0);
}

TEST(runnerTests, singleFed)
{
    FmiRunner runner;
    runner.parse(std::string("--autobroker ") + bballFile);
    /**test that things run to completion with auto broker*/
    int ret = runner.load();
    ASSERT_EQ(ret, 0);
    ret = runner.initialize();
    ASSERT_EQ(ret, 0);
    ret = runner.run();
    ASSERT_EQ(ret, 0);
    ret = runner.close();
    EXPECT_EQ(ret, 0);
}

TEST(runnerTests, singleFedAsyncZMQ)
{
    FmiRunner runner;
    runner.parse(std::string("--autobroker --core=zmq ") + ftFile);
    /**test that things run to completion with auto broker*/
    int ret = runner.load();
    ASSERT_EQ(ret, 0);
    ret = runner.initialize();
    ASSERT_EQ(ret, 0);
    ret = runner.run();
    ASSERT_EQ(ret, 0);
    ret = runner.close();
    EXPECT_EQ(ret, 0);
}

TEST(runnerTests, singleFedExtractLoc)
{
    FmiRunner runner;
    auto folderpath = std::filesystem::path(FMI_REFERENCE_DIR) / "test1";
    std::filesystem::create_directory(folderpath);
    ASSERT_TRUE(std::filesystem::exists(folderpath));
    runner.parse(std::string("--autobroker --core=zmq --extractpath=") + folderpath.string() + " " +
                 ftFile);
    /**test that things run to completion with auto broker*/
    int ret = runner.load();
    ASSERT_EQ(ret, 0);
    ret = runner.initialize();
    ASSERT_EQ(ret, 0);
    ret = runner.run();
    ASSERT_EQ(ret, 0);
    EXPECT_TRUE(std::filesystem::exists(folderpath / "Feedthrough"));

    ret = runner.close();
    EXPECT_EQ(ret, 0);

    std::filesystem::remove_all(folderpath);
}
//
TEST(runnerTests, dualFedZMQ)
{
    FmiRunner runner;
    runner.parse(
        std::string(
            "--autobroker --coretype=zmq --step=0.1s --stoptime=2.0s --name=ftfed --brokerargs=\"-f2 \" ") +
        ftFile);
    int ret = runner.load();
    ASSERT_EQ(ret, 0);
    ret = runner.initialize();
    ASSERT_EQ(ret, 0);

    auto fut = runner.runAsync();

    helics::ValueFederate vFed("fed1", "--coretype=zmq --forcenewcore");

    vFed.enterInitializingModeIterative();

    auto qres = helics::vectorizeQueryResult(vFed.query("ftfed", "publications"));

    ASSERT_EQ(qres.size(), 6U);

    auto& sub1 = vFed.registerSubscription(qres[0]);
    sub1.setDefault(-20.0);
    auto& sub2 = vFed.registerSubscription(qres[1]);
    sub2.setDefault(-20.0);

    qres = helics::vectorizeQueryResult(vFed.query("ftfed", "inputs"));

    EXPECT_EQ(qres.size(), 6U);

    vFed.enterExecutingMode();
    auto time1 = vFed.requestTime(2.0);
    EXPECT_LT(time1, 2.0);

    auto val = sub1.getValue<double>();
    auto val2 = sub2.getValue<double>();
    EXPECT_NE(val, -20.0);
    EXPECT_NE(val2, -20.0);
    vFed.finalize();
    auto str = fut.get();
    EXPECT_EQ(str, 0);
}

TEST(runnerTests, setfield)
{
    helics::cleanupHelicsLibrary();
    FmiRunner runner;
    runner.parse(
        std::string(
            R"(--autobroker  --coretype=zmq --step=0.1s --stoptime=2.0s --name=bbfed --set h=4 --brokerargs="-f2 --name=sf1broker " )") +
        bballFile);
    int ret = runner.load();
    ASSERT_EQ(ret, 0);
    ret = runner.initialize();
    ASSERT_EQ(ret, 0);

    auto fut = runner.runAsync();

    helics::ValueFederate vFed("fed1", "--coretype=zmq --forcenewcore");

    vFed.enterInitializingModeIterative();

    auto qres = helics::vectorizeQueryResult(vFed.query("bbfed", "publications"));

    ASSERT_EQ(qres.size(), 2U);

    auto& sub1 = vFed.registerSubscription(qres[0]);
    sub1.setDefault(-20.0);
    auto& sub2 = vFed.registerSubscription(qres[1]);
    sub2.setDefault(-20.0);

    vFed.enterExecutingMode();
    auto time1 = vFed.requestTime(2.0);
    EXPECT_LT(time1, 2.0);

    auto val = sub1.getValue<double>();
    EXPECT_LT(val, 4.0);
    EXPECT_GT(val, 3.5);
    vFed.finalize();
    auto str = fut.get();
    EXPECT_EQ(str, 0);
}

TEST(runnerTests, setfield2)
{
    helics::cleanupHelicsLibrary();
    FmiRunner runner;
    runner.parse(
        std::string(
            "--autobroker --coretype=zmq  --step=0.1s --stoptime=2.0s --name=bbfed --set h=5;v=2 --brokerargs=\"-f2 --name=sf2broker \" ") +
        bballFile);
    int ret = runner.load();
    ASSERT_EQ(ret, 0);
    ret = runner.initialize();
    ASSERT_EQ(ret, 0);

    auto fut = runner.runAsync();

    helics::ValueFederate vFed("fed1", "--coretype=zmq --forcenewcore");

    vFed.enterInitializingModeIterative();

    auto qres = helics::vectorizeQueryResult(vFed.query("bbfed", "publications"));

    ASSERT_EQ(qres.size(), 2U);

    auto& sub1 = vFed.registerSubscription(qres[0]);
    sub1.setDefault(-20.0);
    auto& sub2 = vFed.registerSubscription(qres[1]);
    sub2.setDefault(-20.0);

    vFed.enterExecutingMode();
    auto time1 = vFed.requestTime(2.0);
    EXPECT_LT(time1, 2.0);

    auto val = sub1.getValue<double>();
    auto val2 = sub2.getValue<double>();
    EXPECT_GT(val, 5.0);
    EXPECT_LT(val2, 2.0);
    vFed.finalize();
    auto str = fut.get();
    EXPECT_EQ(str, 0);
}

TEST(runnerTests, setfieldFileJson)
{
    static const std::string testFile = std::string(TEST_DIR) + "test1.json";
    helics::cleanupHelicsLibrary();
    FmiRunner runner;
    runner.parse(std::format("--fmupath={} {}", FMI_REFERENCE_DIR, testFile));
    int ret = runner.load();
    ASSERT_EQ(ret, 0);
    ret = runner.initialize();
    ASSERT_EQ(ret, 0);

    auto fut = runner.runAsync();

    helics::ValueFederate vFed("fed1", "--coretype=zmq --forcenewcore");

    vFed.enterInitializingModeIterative();

    auto qres = helics::vectorizeQueryResult(vFed.query("bbfed", "publications"));

    ASSERT_EQ(qres.size(), 2U);

    auto& sub1 = vFed.registerSubscription(qres[0]);
    sub1.setDefault(-20.0);
    auto& sub2 = vFed.registerSubscription(qres[1]);
    sub2.setDefault(-20.0);

    vFed.enterExecutingMode();
    auto time1 = vFed.requestTime(2.0);
    EXPECT_LT(time1, 2.0);

    auto val = sub1.getValue<double>();
    auto val2 = sub2.getValue<double>();
    EXPECT_GT(val, 5.0);
    EXPECT_LT(val2, 2.0);
    vFed.finalize();
    auto str = fut.get();
    EXPECT_EQ(str, 0);
}

TEST(runnerTests, setfieldFileToml)
{
    static const std::string testFile = std::string(TEST_DIR) + "test1.toml";
    helics::cleanupHelicsLibrary();
    FmiRunner runner;
    runner.parse(std::format("--fmupath={} {}", FMI_REFERENCE_DIR, testFile));
    int ret = runner.load();
    ASSERT_EQ(ret, 0);
    ret = runner.initialize();
    ASSERT_EQ(ret, 0);

    auto fut = runner.runAsync();

    helics::ValueFederate vFed("fed1", "--coretype=zmq --forcenewcore");

    vFed.enterInitializingModeIterative();

    auto qres = helics::vectorizeQueryResult(vFed.query("bbfed", "publications"));

    ASSERT_EQ(qres.size(), 2U);

    auto& sub1 = vFed.registerSubscription(qres[0]);
    sub1.setDefault(-20.0);
    auto& sub2 = vFed.registerSubscription(qres[1]);
    sub2.setDefault(-20.0);

    vFed.enterExecutingMode();
    auto time1 = vFed.requestTime(2.0);
    EXPECT_LT(time1, 2.0);

    auto val = sub1.getValue<double>();
    auto val2 = sub2.getValue<double>();
    EXPECT_GT(val, 5.0);
    EXPECT_LT(val2, 2.0);
    vFed.finalize();
    auto str = fut.get();
    EXPECT_EQ(str, 0);
}
