/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC.  See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "FmiCoSimFederate.hpp"

#include "FmiHelics.hpp"
#include "FmiHelicsLogging.hpp"
#include "fmi/fmi_import/fmiEnumDefinitions.h"
#include "fmi/fmi_import/fmiImport.h"
#include "fmi/fmi_import/fmiInfo.h"
#include "fmi/fmi_import/fmiObjects.h"
#include "gmlc/utilities/stringConversion.h"
#include "gmlc/utilities/stringOps.h"
#include "helics/application_api/FederateInfo.hpp"
#include "helics/application_api/helicsTypes.hpp"
#include "helics/core/CoreTypes.hpp"
#include "helics/core/helicsTime.hpp"
#include "helics/helics_enums.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace helicsfmi {
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
CoSimFederate::CoSimFederate(std::string_view name,
                             const std::string& configFile,
                             const helics::FederateInfo& fedInfo): fed(name, fedInfo)
{
    loadFromFile(configFile);
}

CoSimFederate::CoSimFederate(std::string_view name,
                             std::shared_ptr<fmi2CoSimObject> obj,
                             const helics::FederateInfo& fedInfo,
                             const std::string& configFile)
try: fed(name, fedInfo), cs(std::move(obj)) {
    loadFromFile(configFile);
}
catch (const std::exception& e) {
    std::cerr << "error in constructor of federate:" << e.what() << '\n';
    throw;
}

CoSimFederate::CoSimFederate(std::string_view name,
                             helics::CoreApp& core,
                             const std::string& configFile,
                             const helics::FederateInfo& fedInfo): fed(name, core, fedInfo)
{
    loadFromFile(configFile);
}

CoSimFederate::CoSimFederate(std::string_view name,
                             std::shared_ptr<fmi2CoSimObject> obj,
                             helics::CoreApp& core,
                             const helics::FederateInfo& fedInfo,
                             const std::string& configFile)
try: fed(name, core, fedInfo), cs(std::move(obj)) {
    loadFromFile(configFile);
}
catch (const std::exception& e) {
    std::cerr << "error in constructor of federate2:" << e.what() << '\n';
    throw;
}

void CoSimFederate::loadFromFile(const std::string& configFile)
{
    auto ftype = getFileType(configFile);

    if (!cs && ftype == FileType::fmu) {
        auto fmi = std::make_shared<FmiLibrary>();
        if (!fmi->loadFMU(configFile)) {
            throw(Error("CoSimFederate", "unable to load FMU", -101));
        }

        cs = fmi->createCoSimulationObject(fed.getName());
    }

    switch (ftype) {
        case FileType::json:
        case FileType::rawJson:
        case FileType::toml:
            fed.registerInterfaces(configFile);
            break;
        case FileType::fmu:
        case FileType::none:
        case FileType::xml:
        case FileType::rawXML:
            break;
        case FileType::unrecognized:
            throw(Error("CoSimFederate", "unrecognized file type", -102));
    }
    loadFMUInformation();
}

void CoSimFederate::loadFMUInformation()
{
    if (cs) {
        cs->getLogger()->setLoggerCallback(
            [this](std::string_view category, std::string_view message) {
                fed.logMessage(fmiCategory2HelicsLogLevel(category), message);
            });
        input_list = cs->getInputNames();
        output_list = cs->getOutputNames();
    }
}

namespace {
    std::size_t getUnused(const std::vector<int>& usedList)
    {
        auto ind = std::ranges::find(usedList, 0);
        return static_cast<std::size_t>(ind - usedList.begin());
    }

    std::size_t findMatch(const std::vector<std::string>& list, const std::string& match)
    {
        auto ind = std::ranges::find(list, match);
        return static_cast<std::size_t>(ind - list.begin());
    }
}  // namespace

void CoSimFederate::configure(helics::Time step, helics::Time startTime)
{
    timeBias = startTime;
    logLevel = fed.getIntegerProperty(HELICS_PROPERTY_INT_LOG_LEVEL);
    const auto& model = cs->fmuInformation();
    inputs.clear();
    pubs.clear();
    cs->setInputVariables(std::vector<std::string>{});
    cs->setOutputVariables(std::vector<std::string>{});

    const int icount = fed.getInputCount();
    std::vector<int> input_list_used(input_list.size(), 0);
    // get the already configured inputs
    for (int ii = 0; ii < icount; ++ii) {
        auto& inp = fed.getInput(ii);
        const auto& iname = inp.getInfo();
        if (!iname.empty()) {
            const auto& inputInfo = cs->addInputVariable(iname);
            if (inputInfo.index >= 0) {
                auto index = findMatch(input_list, iname);
                if (index < input_list.size()) {
                    input_list_used[index] = 1;
                }
            } else {
                fed.logWarningMessage(iname + " is not a recognized input");
                continue;
            }
        } else {
            auto index = getUnused(input_list_used);
            if (index < input_list.size()) {
                cs->addInputVariable(input_list[index]);
                input_list_used[index] = 1;
            } else {
                continue;
            }
        }
        inputs.push_back(inp);
    }
    std::size_t inputIndex = 0;
    for (const auto& input : input_list) {
        if (input_list_used[inputIndex] == 0) {
            const auto& inputInfo = cs->addInputVariable(input);
            if (inputInfo.index >= 0) {
                auto iType = helicsfmi::getHelicsType(inputInfo.type);
                inputs.emplace_back(&fed, input, iType, model.unitMapping(inputInfo).unit);
                LOG_FED_INTERFACES(std::format("created input {}", inputs.back().getName()));
            } else {
                fed.logWarningMessage(input + " is not a recognized input");
            }
        }
        ++inputIndex;
    }

    const int ocount = fed.getPublicationCount();
    std::vector<int> output_list_used(output_list.size(), 0);
    // get the already configured inputs
    for (int ii = 0; ii < ocount; ++ii) {
        auto& pub = fed.getPublication(ii);
        const auto& iname = pub.getInfo();
        if (!iname.empty()) {
            const auto& outputInfo = cs->addOutputVariable(iname);
            if (outputInfo.index >= 0) {
                auto index = findMatch(output_list, iname);
                if (index < output_list.size()) {
                    output_list_used[index] = 1;
                }
            } else {
                fed.logWarningMessage(iname + " is not a recognized output");
                continue;
            }
        } else {
            auto index = getUnused(output_list_used);
            if (index < output_list.size()) {
                cs->addOutputVariable(output_list[index]);
                output_list_used[index] = 1;
            } else {
                continue;
            }
        }
        pubs.push_back(pub);
    }
    std::size_t outIndex = 0;

    for (const auto& output : output_list) {
        if (output_list_used[outIndex] == 0) {
            const auto& outputInfo = cs->addOutputVariable(output);
            if (outputInfo.index >= 0) {
                auto iType = helicsfmi::getHelicsType(outputInfo.type);
                pubs.emplace_back(&fed, output, iType, model.unitMapping(outputInfo).unit);
                LOG_FED_INTERFACES(std::format("created publication {}", pubs.back().getName()));
            } else {
                fed.logWarningMessage(output + " is not a recognized output");
            }
        }
        ++outIndex;
    }

    inputUnits.clear();
    outputUnits.clear();
    for (std::size_t index = 0; index < inputs.size(); ++index) {
        const auto& unit = inputs[index].getUnits();
        inputUnits.push_back(
            unit.empty() ? FmiUnitMapping{} :
                           model.unitMapping(cs->getInput(static_cast<int>(index))).inUnits(unit));
    }
    for (std::size_t index = 0; index < pubs.size(); ++index) {
        const auto& unit = pubs[index].getUnits();
        outputUnits.push_back(
            unit.empty() ? FmiUnitMapping{} :
                           model.unitMapping(cs->getOutput(static_cast<int>(index))).inUnits(unit));
    }
    const auto& def = model.getExperiment();

    if (step <= helics::timeZero) {
        step = def.stepSize;
    }
    if (step <= helics::timeZero) {
        auto tstep = fed.getTimeProperty(HELICS_PROPERTY_TIME_PERIOD);
        step = (tstep > helics::timeEpsilon) ? tstep : helics::Time(0.2);
    }
    // Request each communication point explicitly so incoming events can grant
    // an earlier time. Preserve any period configured by the caller.
    stepTime = step;
    LOG_FED_SUMMARY(
        std::format("\n  co sim federate:\n\t{} inputs\n\t{} publications\n\tstep size={}",
                    inputs.size(),
                    pubs.size(),
                    static_cast<double>(stepTime)));
}

void CoSimFederate::setInputs(std::vector<std::string> input_names)
{
    input_list = std::move(input_names);
}
void CoSimFederate::setOutputs(std::vector<std::string> output_names)
{
    output_list = std::move(output_names);
}
void CoSimFederate::setConnections(std::vector<std::string> conn)
{
    connections = std::move(conn);
}

void CoSimFederate::addInput(const std::string& input_name)
{
    input_list.push_back(input_name);
}

void CoSimFederate::addOutput(const std::string& output_name)
{
    output_list.push_back(output_name);
}

void CoSimFederate::addConnection(const std::string& conn)
{
    connections.push_back(conn);
}

void CoSimFederate::setOutputCapture(bool capture, const std::string& outputFile)
{
    if (!outputFile.empty()) {
        outputCaptureFile = outputFile;
    }
    captureOutput = capture;
}

void CoSimFederate::runCommand(const std::string& command)
{
    auto cvec = gmlc::utilities::stringOps::splitlineQuotes(
        command, " ,;:", "\"'`", gmlc::utilities::stringOps::delimiter_compression::on);
    if (cvec[0] == "set") {
        LOG_FED_DATA_MESSAGES(std::format("set command {}={}", cvec[1], cvec[2]));
        auto val =
            gmlc::utilities::numeric_conversionComplete<double>(cvec[2], helics::invalidDouble);
        if (val != helics::invalidDouble) {
            if (std::round(val) == val) {
                set(cvec[1], static_cast<int64_t>(val));
                return;
            }
            set(cvec[1], val);
            return;
        }
        cs->set(cvec[1], cvec[2]);
        return;
    }
}

double CoSimFederate::initialize(double stop, std::ofstream& ofile)
{
    const auto& def = cs->fmuInformation().getExperiment();

    if (stop <= helics::timeZero) {
        stop = def.stopTime;
    }
    if (stop <= helics::timeZero) {
        stop = 30.0;
    }

    cs->setupExperiment(
        false, 0, static_cast<double>(timeBias), true, static_cast<double>(timeBias + stop));
    auto cmd = fed.getCommand();
    while (!cmd.first.empty()) {
        runCommand(cmd.first);
        cmd = fed.getCommand();
    }
    fed.enterInitializingMode();
    cs->setMode(FmuMode::INITIALIZATION);
    if (captureOutput) {
        ofile << "time,";
        for (auto& pub : pubs) {
            ofile << pub.getName() << ",";
        }
        ofile << std::endl;
    }
    if (!pubs.empty()) {
        for (std::size_t ii = 0; ii < pubs.size(); ++ii) {
            helicsfmi::publishOutput(pubs[ii], cs.get(), ii, false, outputUnits[ii]);
        }
    }
    if (!inputs.empty()) {
        for (std::size_t ii = 0; ii < inputs.size(); ++ii) {
            helicsfmi::setDefault(inputs[ii], cs.get(), ii, inputUnits[ii]);
        }
    }
    LOG_FED_TIMING("initializing");
    return stop;
}

bool CoSimFederate::setFlag(const std::string& flag, bool val)
{
    if (cs->setFlag(flag, val)) {
        return true;
    }
    const int param = helics::getFlagIndex(flag);
    if (param != HELICS_INVALID_OPTION_INDEX) {
        fed.setFlagOption(param, val);
        return true;
    }
    return false;
}

void CoSimFederate::logMessage(int helicsLogLevel, std::string_view message)
{
    fed.logMessage(helicsLogLevel, message);
}

bool CoSimFederate::run(helics::Time stop)
{
    try {
        runSimulation(stop);
        return true;
    }
    catch (const std::exception& error) {
        try {
            fed.localError(56, error.what());
            fed.finalize();
        }
        catch (...) {
            static_cast<void>(
                std::fputs("Failed to finalize FMI 2 federate after error\n", stderr));
        }
        return false;
    }
}

void CoSimFederate::runSimulation(helics::Time stop)
{
    std::ofstream ofile;

    if (captureOutput) {
        ofile.open(outputCaptureFile);
    }

    stop = initialize(stop, ofile);

    auto result = fed.enterExecutingMode(helics::IterationRequest::ITERATE_IF_NEEDED);
    if (result == helics::IterationResult::ITERATING) {
        if (!inputs.empty()) {
            for (std::size_t ii = 0; ii < inputs.size(); ++ii) {
                helicsfmi::grabInput(
                    inputs[ii], cs.get(), ii, logLevel >= HELICS_LOG_LEVEL_DATA, inputUnits[ii]);
            }
        }
        fed.enterExecutingMode();
    }
    cs->setMode(FmuMode::STEP);

    helics::Time currentTime = helics::timeZero;
    const bool variableStep = cs->fmuInformation().checkFlag(canHandleVariableCommunicationStepSize,
                                                             fmu_type::cosimulation);
    while (currentTime < stop) {
        const auto target = std::min(currentTime + stepTime, stop);
        const auto granted = fed.requestTime(target);
        if (granted <= currentTime || granted > stop) {
            throw std::runtime_error("HELICS did not grant a valid FMI 2 communication time");
        }
        const auto step = static_cast<double>(granted - currentTime);
        const auto requested = static_cast<double>(stepTime);
        if (!variableStep && std::abs(step - requested) > 1e-12 * std::max(1.0, requested)) {
            throw std::runtime_error("FMI 2 FMU does not support variable communication steps");
        }
        const bool canRestore =
            cs->fmuInformation().checkFlag(canGetAndSetFMUstate, fmu_type::cosimulation);
        cs->doStep(static_cast<double>(currentTime + timeBias), step, !canRestore);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (cs->isPending()) {
            if (std::chrono::steady_clock::now() >= deadline) {
                cs->cancelStep();
                throw std::runtime_error("FMI 2 asynchronous step timed out");
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        currentTime = granted;
        if (!pubs.empty()) {
            // get the values to publish
            for (std::size_t ii = 0; ii < pubs.size(); ++ii) {
                helicsfmi::publishOutput(
                    pubs[ii], cs.get(), ii, logLevel >= HELICS_LOG_LEVEL_DATA, outputUnits[ii]);
            }
        }
        if (currentTime < stop && !inputs.empty()) {
            // Load the inputs for the next communication step.
            for (std::size_t ii = 0; ii < inputs.size(); ++ii) {
                helicsfmi::grabInput(
                    inputs[ii], cs.get(), ii, logLevel >= HELICS_LOG_LEVEL_DATA, inputUnits[ii]);
            }
        }
        /* if (captureOutput) {
             ofile << static_cast<double>(currentTime) << ",";
             for (auto& out : outputs) {
                 ofile << out << ",";
             }
             ofile << std::endl;
         }
         */
    }
    cs->setMode(FmuMode::TERMINATED);
    fed.finalize();
}
}  // namespace helicsfmi
