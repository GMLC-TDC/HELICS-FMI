/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#include "Fmi3CoSimFederate.hpp"
#include "FmiCoSimFederate.hpp"
#include "FmiModelExchangeFederate.hpp"
#include "fmi/fmi_import/fmi3CoSimulation.h"
#include "fmi/fmi_import/fmi3ModelExchange.h"
#include "fmi/fmi_import/fmiImport.h"
#include "helics/application_api/FederateInfo.hpp"
#include "helics/application_api/ValueFederate.hpp"
#include "helics/core/CoreTypes.hpp"
#include "helics/core/helicsTime.hpp"
#include "temporaryFmuDirectory.h"
#include "utilities/zipUtilities.h"

#include "gtest/gtest.h"
#include <cmath>
#include <filesystem>
#include <future>
#include <memory>
#include <pugixml.hpp>
#include <string>
#include <utility>

namespace {
helics::FederateInfo modelInfo()
{
    helics::FederateInfo info(helics::CoreType::INPROC);
    info.coreInitString = "--autobroker";
    info.brokerInitString = "-f2";
    return info;
}

template<class Federate>
void checkLengthExchange(Federate& model, helics::FederateInfo info)
{
    info.coreInitString.clear();
    helics::ValueFederate peer("peer", info);
    auto& position = peer.registerSubscription("model/h", "cm");
    auto run = std::async(std::launch::async, [&model]() { return model.run(0.06); });
    peer.enterExecutingMode();
    helics::Time time = helics::timeZero;
    for (int count = 0; count < 15 && time < 0.015; ++count) {
        time = peer.requestTime(0.015);
    }
    EXPECT_EQ(time, 0.015);
    EXPECT_EQ(position.getInjectionUnits(), "m");
    EXPECT_NEAR(position.getValue<double>(), 100.0, 0.2);
    peer.finalize();
    EXPECT_TRUE(run.get());
}

void setMinuteTime(const std::filesystem::path& directory)
{
    const auto path = directory / "modelDescription.xml";
    pugi::xml_document xml;
    ASSERT_TRUE(xml.load_file(path.c_str()));
    auto root = xml.document_element();
    auto variables = root.child("ModelVariables");
    auto units = root.insert_child_before("UnitDefinitions", variables);
    auto minute = units.append_child("Unit");
    minute.append_attribute("name") = "modelMinute";
    auto base = minute.append_child("BaseUnit");
    base.append_attribute("s") = 1;
    base.append_attribute("factor") = 60.0;
    ASSERT_TRUE(variables.find_child_by_attribute("causality", "independent")
                    .append_attribute("unit")
                    .set_value("modelMinute"));
    ASSERT_TRUE(xml.save_file(path.c_str()));
}

template<class Federate>
void checkMinuteTime(Federate& model, helics::FederateInfo info, bool stair, double expected)
{
    info.coreInitString.clear();
    helics::ValueFederate peer("peer", info);
    auto& output = peer.registerSubscription(stair ? "model/counter" : "model/x");
    const helics::Time target = stair ? 60.1 : 12.1;
    auto run = std::async(std::launch::async, [&model]() { return model.run(72.0); });
    peer.enterExecutingMode();
    helics::Time time = helics::timeZero;
    for (int count = 0; count < 30 && time < target; ++count) {
        time = peer.requestTime(target);
    }
    EXPECT_EQ(time, target);
    EXPECT_NEAR(output.getValue<double>(), expected, 1e-6);
    peer.finalize();
    EXPECT_TRUE(run.get());
}
}  // namespace

TEST(fmiUnits, fmi2CoSimulationPublishesInheritedLengthUnit)
{
    const TemporaryFmuDirectory directory;
    FmiLibrary library;
    ASSERT_TRUE(library.loadFMU(FMI_REFERENCE_DIR "BouncingBall.fmu", directory.path().string()));
    auto instance = library.createCoSimulationObject("model");
    ASSERT_TRUE(instance);
    const auto info = modelInfo();
    helicsfmi::CoSimFederate model("model", std::move(instance), info);
    model.configure(0.01);
    checkLengthExchange(model, info);
}

TEST(fmiUnits, fmi3CoSimulationPublishesInheritedLengthUnit)
{
    const TemporaryFmuDirectory directory;
    ASSERT_EQ(utilities::unzip(FMI3_REFERENCE_DIR "BouncingBall.fmu", directory.path().string()),
              0);
    auto instance = std::make_unique<fmi3::CoSimulation>(directory.path(), "model");
    const auto info = modelInfo();
    helicsfmi::Fmi3CoSimFederate model("model", std::move(instance), info);
    model.configure(0.01);
    checkLengthExchange(model, info);
}

TEST(fmiUnits, fmi3ModelExchangeConvertsInputAndOutputIndependently)
{
    const TemporaryFmuDirectory directory;
    ASSERT_EQ(utilities::unzip(FMI3_REFERENCE_DIR "Feedthrough.fmu", directory.path().string()), 0);
    const auto xmlPath = directory.path() / "modelDescription.xml";
    pugi::xml_document xml;
    ASSERT_TRUE(xml.load_file(xmlPath.c_str()));
    auto root = xml.document_element();
    auto variables = root.child("ModelVariables");
    auto units = root.insert_child_before("UnitDefinitions", root.child("TypeDefinitions"));
    ASSERT_TRUE(units);
    for (const auto* name : {"centimeters", "meters"}) {
        auto unit = units.append_child("Unit");
        unit.append_attribute("name") = name;
        auto base = unit.append_child("BaseUnit");
        base.append_attribute("m") = 1;
        base.append_attribute("factor") = std::string(name) == "meters" ? 1.0 : 0.01;
    }
    constexpr char input[] = "Float64_discrete_input";
    constexpr char output[] = "Float64_discrete_output";
    ASSERT_TRUE(variables.find_child_by_attribute("name", input)
                    .append_attribute("unit")
                    .set_value("centimeters"));
    ASSERT_TRUE(variables.find_child_by_attribute("name", output)
                    .append_attribute("unit")
                    .set_value("meters"));
    ASSERT_TRUE(xml.save_file(xmlPath.c_str()));

    auto instance = std::make_unique<fmi3::ModelExchange>(directory.path(), "model");
    auto info = modelInfo();
    helicsfmi::FmiModelExchangeFederate model("model", std::move(instance), info);
    model.setInputs({input});
    model.setOutputs({output});
    model.configure(0.1);
    info.coreInitString.clear();
    helics::ValueFederate peer("peer", info);
    auto& publication = peer.registerPublication<double>("length", "cm");
    publication.addInputTarget("model/" + std::string(input));
    auto& subscription = peer.registerSubscription("model/" + std::string(output), "cm");
    auto run = std::async(std::launch::async, [&model]() { return model.run(0.4); });
    peer.enterExecutingMode();
    // The fixture copies the raw model value across variables with different units.
    publication.publish(100.0);
    helics::Time time = helics::timeZero;
    for (int count = 0; count < 12 && time < 0.35; ++count) {
        time = peer.requestTime(0.35);
    }
    EXPECT_EQ(time, 0.35);
    EXPECT_NEAR(subscription.getValue<double>(), 10000.0, 1e-8);
    peer.finalize();
    EXPECT_TRUE(run.get());
}

TEST(fmiUnits, fmi3CoSimulationStepsInModelMinutes)
{
    const TemporaryFmuDirectory directory;
    ASSERT_EQ(utilities::unzip(FMI3_REFERENCE_DIR "Dahlquist.fmu", directory.path().string()), 0);
    ASSERT_NO_FATAL_FAILURE(setMinuteTime(directory.path()));
    auto instance = std::make_unique<fmi3::CoSimulation>(directory.path(), "model");
    const auto info = modelInfo();
    helicsfmi::Fmi3CoSimFederate model("model", std::move(instance), info);
    model.configure(6.0);
    // Two explicit Euler updates with a 0.1-minute internal step.
    checkMinuteTime(model, info, false, 0.81);
}

TEST(fmiUnits, fmi3ModelExchangeIntegratesInModelMinutes)
{
    const TemporaryFmuDirectory directory;
    ASSERT_EQ(utilities::unzip(FMI3_REFERENCE_DIR "Dahlquist.fmu", directory.path().string()), 0);
    ASSERT_NO_FATAL_FAILURE(setMinuteTime(directory.path()));
    auto instance = std::make_unique<fmi3::ModelExchange>(directory.path(), "model");
    const auto info = modelInfo();
    helicsfmi::FmiModelExchangeFederate model("model", std::move(instance), info);
    model.configure(6.0);
    checkMinuteTime(model, info, false, std::exp(-0.2));
}

TEST(fmiUnits, fmi3ModelExchangeSchedulesEventsInModelMinutes)
{
    const TemporaryFmuDirectory directory;
    ASSERT_EQ(utilities::unzip(FMI3_REFERENCE_DIR "Stair.fmu", directory.path().string()), 0);
    ASSERT_NO_FATAL_FAILURE(setMinuteTime(directory.path()));
    auto instance = std::make_unique<fmi3::ModelExchange>(directory.path(), "model");
    const auto info = modelInfo();
    helicsfmi::FmiModelExchangeFederate model("model", std::move(instance), info);
    model.configure(6.0);
    checkMinuteTime(model, info, true, 2.0);
}
