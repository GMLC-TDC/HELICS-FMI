/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC.  See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "helicsFmiRunner.hpp"

#include "fmi/fmi_import/fmi3CoSimulation.h"
#include "fmi/fmi_import/fmi3ModelDescription.h"
#include "fmi/fmi_import/fmi3ModelExchange.h"
#include "fmi/fmi_import/fmiEnumDefinitions.h"
#include "fmi/fmi_import/fmiImport.h"
#include "fmi/fmi_import/fmiInfo.h"
#include "fmi/fmi_import/fmiObjects.h"
#include "formatInterpreters/XmlReaderElement.h"
#include "formatInterpreters/jsonReaderElement.h"
#include "formatInterpreters/readerElement.h"
#include "formatInterpreters/tomlReaderElement.h"
#include "helics-fmi/helics-fmi-config.h"
#include "helics/application_api/BrokerApp.hpp"
#include "helics/application_api/CoreApp.hpp"
#include "helics/application_api/FederateInfo.hpp"
#include "helics/core/Core.hpp"  // IWYU pragma: keep
#include "helics/core/LocalFederateId.hpp"
#include "helics/core/core-exceptions.hpp"
#include "helics/core/helicsCLI11.hpp"
#include "helics/core/helicsTime.hpp"
#include "helics/core/helicsVersion.hpp"
#include "helics/external/CLI11/CLI11.hpp"
#include "helics/helics_enums.h"
#include "helics/utilities/timeRepresentation.hpp"
#include "helicsFMI/Fmi3CoSimFederate.hpp"
#include "helicsFMI/FmiCoSimFederate.hpp"
#include "helicsFMI/FmiHelics.hpp"
#include "helicsFMI/FmiModelExchangeFederate.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <future>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace helicsfmi {

namespace {
    enum class FmuInterface : std::uint8_t { CO_SIMULATION, MODEL_EXCHANGE };

    FmuInterface
        selectInterface(bool preferCoSimulation, bool hasCoSimulation, bool hasModelExchange)
    {
        if (preferCoSimulation && hasCoSimulation) {
            return FmuInterface::CO_SIMULATION;
        }
        if (hasModelExchange) {
            return FmuInterface::MODEL_EXCHANGE;
        }
        throw std::invalid_argument(preferCoSimulation ? "FMU provides no supported interface" :
                                                         "FMU does not provide model exchange");
    }

    FmuInterface selectInterface(const FmiLibrary& library, bool preferCoSimulation)
    {
        return selectInterface(preferCoSimulation,
                               library.checkFlag(fmuCapabilityFlags::coSimulationCapable),
                               library.checkFlag(fmuCapabilityFlags::modelExchangeCapable));
    }

    FmuInterface selectInterface(const fmi3::ModelDescription& model, bool preferCoSimulation)
    {
        return selectInterface(preferCoSimulation,
                               model.interfaceInfo(fmi3::InterfaceType::coSimulation) != nullptr,
                               model.interfaceInfo(fmi3::InterfaceType::modelExchange) != nullptr);
    }

    template<class Federate>
    void applyFmuParameters(ReaderElement& elem, Federate& fed)
    {
        for (auto parameters = elem.firstChild("parameters"); parameters && parameters->isValid();
             parameters->moveToNextSibling("parameters")) {
            if (parameters->hasAttribute("field") && parameters->hasAttribute("value")) {
                fed.set(parameters->getAttributeText("field"),
                        parameters->getAttributeText("value"));
                continue;
            }
            for (auto attr = parameters->getFirstAttribute(); attr.isValid();
                 attr = parameters->getNextAttribute()) {
                fed.set(attr.getName(), attr.getText());
            }
            for (auto child = parameters->firstChild(); child && child->isValid();
                 child->moveToNextSibling()) {
                fed.set(child->getName(), child->getText());
            }
        }
    }
}  // namespace

#define LOG_ERROR(message) runnerLog(HELICS_LOG_LEVEL_ERROR, message)
#define LOG_WARNING(message) runnerLog(HELICS_LOG_LEVEL_WARNING, message)

#define LOG_SUMMARY(message)                                                                       \
    if (logLevel >= HELICS_LOG_LEVEL_SUMMARY) {                                                    \
        runnerLog(HELICS_LOG_LEVEL_SUMMARY, message);                                              \
    }

#define LOG_CONNECTIONS(message)                                                                   \
    if (logLevel >= HELICS_LOG_LEVEL_CONNECTIONS) {                                                \
        runnerLog(HELICS_LOG_LEVEL_CONNECTIONS, message);                                          \
    }

#define LOG_INTERFACES(message)                                                                    \
    if (logLevel >= HELICS_LOG_LEVEL_INTERFACES) {                                                 \
        runnerLog(HELICS_LOG_LEVEL_INTERFACES, message);                                           \
    }

#define LOG_TIMING(message)                                                                        \
    if (logLevel >= HELICS_LOG_LEVEL_TIMING) {                                                     \
        runnerLog(HELICS_LOG_LEVEL_TIMING, message);                                               \
    }
#define LOG_DATA_MESSAGES(message)                                                                 \
    if (logLevel >= HELICS_LOG_LEVEL_DATA) {                                                       \
        runnerLog(HELICS_LOG_LEVEL_DATA, message);                                                 \
    }
#define LOG_DEBUG_MESSAGES(message)                                                                \
    if (logLevel >= HELICS_LOG_LEVEL_DEBUG) {                                                      \
        runnerLog(HELICS_LOG_LEVEL_DEBUG, message);                                                \
    }

#define LOG_TRACE(message)                                                                         \
    if (logLevel >= HELICS_LOG_LEVEL_TRACE) {                                                      \
        runnerLog(HELICS_LOG_LEVEL_TRACE, message);                                                \
    }

FmiRunner::FmiRunner()
{
    fedInfo.defName = "fmu${#}";
    fedInfo.separator = '.';
}

FmiRunner::~FmiRunner() = default;

std::unique_ptr<CLI::App> FmiRunner::generateCLI()
{
    auto app = std::make_unique<CLI::App>("HELICS-FMI for loading and executing FMU's with HELICS",
                                          "helics-fmi");
    app->set_version_flag(
        "-v,--version",
        []() {
            return std::format("HELICS VERSION {}\nHELICS_FMI_VERSION {}",
                               helics::versionString,
                               HELICS_FMI_VERSION_STRING);
        },
        "specify the versions of helics and helics-fmi");
    app->validate_positionals()->validate_optional_arguments();

    app->add_option("--integrator",
                    integrator,
                    "the type of integrator to use(cvode, arkode, boost)")
        ->capture_default_str()
        ->transform(CLI::IsMember({"cvode", "arkode", "boost"}));

    app->add_option("inputfile,-i,--input", inputs, "specify the input files")->required();

    app->add_option("--integrator-args", integratorArgs, "arguments to pass to the integrator");

    app->add_option("--step",
                    stepTime,
                    "the step size to use, specified in milliseconds or as a time string (10s)");
    auto* stopOpt = app->add_option(
        "--stop",
        stopTime,
        "the time to stop the simulation, specified in milliseconds or as a time string (10s)");

    CLI::deprecate_option(stopOpt, "please use '--stoptime' instead");

    app->add_option("--brokerargs",
                    brokerArgs,
                    "arguments to pass to an automatically generated broker");
    app->set_help_flag("-h,-?,--help", "print this help module");
    app->allow_extras();
    app->set_config("--config-file,--config");

    app->add_option("--output_variables", output_variables, "Specify outputs of the FMU by name")
        ->ignore_underscore()
        ->delimiter(',');
    app->add_option("--input_variables",
                    input_variables,
                    "Specify the input variables of the FMU by name")
        ->ignore_underscore()
        ->delimiter(',');
    app->add_option(
           "--set",
           setParameters,
           "Specify initial values for Fmu parameters or variables as a semocolon separated list p1=34;p2=19.5")
        ->delimiter(';');
    app->add_option("--connections", connections, "Specify connections this FMU should make")
        ->delimiter(',');
    app->add_option("-L,--fmupath",
                    paths,
                    "Specify additional search paths for the fmu's or configuration files")
        ->check(CLI::ExistingPath);
    app->add_option("--extractpath", extractPath, "the file location in which to extract the FMU")
        ->check(CLI::ExistingDirectory);
    app->add_flag("--cosim",
                  cosimFmu,
                  "specify that the fmu should run as a co-sim FMU if possible");
    app->add_flag("!--modelexchange",
                  cosimFmu,
                  "specify that the fmu should run as a model exchange FMU if possible");
    app->add_option(
           "--flags",
           flags,
           "comma separated list of flags that will be passed to the cosimulation object, or the fmi object")
        ->delimiter(',');
    fedInfo.injectParser(app.get());

    return app;
}

int FmiRunner::parse(const std::string& cliString)
{
    currentState = State::CREATED;
    auto app = generateCLI();
    try {
        app->parse(cliString);
        return EXIT_SUCCESS;
    }
    catch (const CLI::Error& e) {
        returnCode = app->exit(e);
        if (returnCode != std::to_underlying(CLI::ExitCodes::Success)) {
            currentState = State::ERROR;
        }
        return returnCode;
    }
}

int FmiRunner::load()
{
    if (currentState >= State::LOADED) {
        return (currentState == State::ERROR) ? returnCode : EXIT_SUCCESS;
    }
    if (inputs.empty()) {
        return errorTerminate(MISSING_FILE);
    }
    const std::string inputFile = getFilePath(inputs.front());
    if (inputFile.empty()) {
        return errorTerminate(INVALID_FILE);
    }
    auto ext = inputFile.substr(inputFile.find_last_of('.'));
    try {
        if ((ext == ".json") || (ext == ".JSON")) {
            fedInfo.loadInfoFromJson(inputFile);
        } else if ((ext == ".toml") || (ext == ".TOML")) {
            fedInfo.loadInfoFromToml(inputFile);
        }
    }
    catch (const helics::HelicsException& e) {
        LOG_ERROR(std::format("error loading federateInfo from file :{}", e.what()));
        return errorTerminate(FILE_PROCESSING_ERROR);
    }
    if (const int result = startBroker(); result != 0) {
        return result;
    }
    LOG_SUMMARY(
        std::format("starting core with args {}", helics::generateFullCoreInitString(fedInfo)));

    core = std::make_unique<helics::CoreApp>(fedInfo.coreType,
                                             helics::generateFullCoreInitString(fedInfo));
    if (!core->isConnected()) {
        if (!core->connect()) {
            core.reset();
            LOG_ERROR("core failed to connect");
            return errorTerminate(CORE_CONNECT_FAILURE);
        }
    }
    crptr = core->getCopyofCorePointer();

    fedInfo.coreName = core->getIdentifier();
    FmiLibrary fmi;
    if ((ext == ".fmu") || (ext == ".FMU")) {
        if (stepTime <= helics::timeZero) {
            stepTime = fedInfo.checkTimeProperty(HELICS_PROPERTY_TIME_PERIOD, 0.001);
        }

        if (stopTime > helics::timeZero) {
            fedInfo.setProperty(HELICS_PROPERTY_TIME_STOPTIME, stopTime);
        } else {
            stopTime = fedInfo.checkTimeProperty(HELICS_PROPERTY_TIME_STOPTIME, 30.0);
            if (stopTime == 30.0) {
                fedInfo.setProperty(HELICS_PROPERTY_TIME_STOPTIME, stopTime);
            }
        }
        try {
            auto diagnostic = std::make_shared<std::string>();
            fmi.getLogger()->setLoggerCallback(
                [diagnostic](std::string_view, std::string_view message) {
                    *diagnostic = message;
                });
            fmi.deleteFMUdirectory(extractPath.empty());
            const bool loaded = fmi.loadFMU(inputFile, extractPath);
            const bool isFmi3 = !loaded && fmi.getErrorCode() == FmiInfo::unsupportedVersion &&
                fmi.getInfo()->getString("fmiVersion") == "3.0";
            if (loaded) {
                fmi.getLogger()->setLoggerCallback({});
            }
            if (isFmi3) {
                fmi3::ModelDescription description;
                if (!description.load(fmi.getExtractionDirectory() / "modelDescription.xml")) {
                    throw std::runtime_error(description.error());
                }
                if (selectInterface(description, cosimFmu) == FmuInterface::CO_SIMULATION) {
                    auto obj = std::make_unique<fmi3::CoSimulation>(fmi.shareExtractionDirectory(),
                                                                    "obj1");
                    fmi3CosimFeds.push_back(
                        std::make_unique<Fmi3CoSimFederate>("", std::move(obj), fedInfo));
                } else {
                    auto obj = std::make_unique<fmi3::ModelExchange>(fmi.shareExtractionDirectory(),
                                                                     "obj1");
                    meFeds.push_back(
                        std::make_unique<FmiModelExchangeFederate>("", std::move(obj), fedInfo));
                }
            } else if (!loaded) {
                if (!diagnostic->empty()) {
                    LOG_ERROR(*diagnostic);
                }
                LOG_ERROR(std::format("error loading fmu: error code={}", fmi.getErrorCode()));
                return errorTerminate(INVALID_FMU);
            } else if (selectInterface(fmi, cosimFmu) == FmuInterface::CO_SIMULATION) {
                std::shared_ptr<fmi2CoSimObject> obj = fmi.createCoSimulationObject("obj1");
                if (!obj) {
                    LOG_ERROR("unable to create cosim object ");
                    return errorTerminate(FMU_ERROR);
                }
                if (fedInfo.defName.empty()) {
                    fedInfo.defName = obj->getName();
                }

                auto fed = std::make_unique<CoSimFederate>("", std::move(obj), fedInfo);

                cosimFeds.push_back(std::move(fed));
            } else {
                std::shared_ptr<fmi2ModelExchangeObject> obj =
                    fmi.createModelExchangeObject("obj1");
                if (!obj) {
                    LOG_ERROR("unable to create model exchange object");
                    return errorTerminate(FMU_ERROR);
                }
                if (fedInfo.defName.empty()) {
                    fedInfo.defName = obj->getName();
                }
                auto fed = std::make_unique<FmiModelExchangeFederate>("", std::move(obj), fedInfo);
                meFeds.push_back(std::move(fed));
            }
        }
        catch (const std::exception& e) {
            LOG_ERROR(std::format("error creating federate fmu: {}", e.what()));
            return errorTerminate(FMU_ERROR);
        }
    } else if ((ext == ".json") || (ext == ".JSON")) {
        JsonReaderElement system(inputFile);
        const int result = loadSystemFile(system, inputFile);
        if (result != EXIT_SUCCESS) {
            return result;
        }
    } else if ((ext == ".toml") || (ext == ".TOML")) {
        TomlReaderElement system(inputFile);
        const int result = loadSystemFile(system, inputFile);
        if (result != EXIT_SUCCESS) {
            return result;
        }
    } else if ((ext == ".xml") || (ext == ".XML")) {
        XmlReaderElement system(inputFile);
        const int result = loadSystemFile(system, inputFile);
        if (result != EXIT_SUCCESS) {
            return result;
        }
    }
    currentState = State::LOADED;
    for (const auto& flag : flags) {
        bool used{false};
        for (auto& fmu : cosimFeds) {
            if (flag.front() == '-') {
                used |= fmu->setFlag(flag.substr(1), false);
            } else {
                used |= fmu->setFlag(flag, true);
            }
        }
        for (auto& fmu : fmi3CosimFeds) {
            if (flag.front() == '-') {
                used |= fmu->setFlag(flag.substr(1), false);
            } else {
                used |= fmu->setFlag(flag, true);
            }
        }
        for (auto& fmu : meFeds) {
            if (flag.front() == '-') {
                used |= fmu->setFlag(flag.substr(1), false);
            } else {
                used |= fmu->setFlag(flag, true);
            }
        }
        if (!used) {
            LOG_WARNING(std::format("flag {} was not recognized ", flag));
        }
    }

    return EXIT_SUCCESS;
}

int FmiRunner::loadSystemFile(ReaderElement& system, const std::string& inputFile)
{
    if (system.isValid()) {
        try {
            const int lfile = loadFile(system);
            if (lfile != EXIT_SUCCESS) {
                errorTerminate(FILE_PROCESSING_ERROR);
                return lfile;
            }
            if (cosimFeds.size() + meFeds.size() + fmi3CosimFeds.size() == 1) {
                if (!cosimFeds.empty()) {
                    cosimFeds.front()->loadFromFile(inputFile);
                } else {
                    // meFeds.front()->loadFromFile(inputFile)
                }
            }
        }
        catch (const std::exception& e) {
            LOG_ERROR(std::format("error loading system {}", e.what()));
            return errorTerminate(FILE_PROCESSING_ERROR);
        }
    } else {
        return errorTerminate(FILE_PROCESSING_ERROR);
    }
    return EXIT_SUCCESS;
}

int FmiRunner::run(helics::Time stop)
{
    if (currentState == State::ERROR) {
        return returnCode;
    }
    if (currentState < State::INITIALIZED) {
        const int ret = initialize();
        if (ret != 0) {
            return ret;
        }
    }
    if (stop < helics::timeZero) {
        stop = stopTime;
    }
    if (stop < stepTime) {
        LOG_WARNING(std::format("stoptime ({}) < steptime ({}), please check values ",
                                static_cast<double>(stop),
                                static_cast<double>(stepTime)));
    }
    // load each of the fmu's into its own thread
    std::vector<std::thread> threads(cosimFeds.size() + meFeds.size() + fmi3CosimFeds.size());
    std::atomic<bool> fmuFailed{false};
    for (size_t ii = 0; ii < cosimFeds.size(); ++ii) {
        auto* tfed = cosimFeds[ii].get();
        threads[ii] = std::thread([tfed, stop, &fmuFailed]() {
            if (!tfed->run(stop)) {
                fmuFailed = true;
            }
        });
    }
    for (size_t jj = 0; jj < meFeds.size(); ++jj) {
        auto* tfed = meFeds[jj].get();
        threads[jj + cosimFeds.size()] = std::thread([tfed, stop, &fmuFailed]() {
            if (!tfed->run(stop)) {
                fmuFailed = true;
            }
        });
    }
    for (size_t kk = 0; kk < fmi3CosimFeds.size(); ++kk) {
        auto* tfed = fmi3CosimFeds[kk].get();
        threads[kk + cosimFeds.size() + meFeds.size()] = std::thread([tfed, stop, &fmuFailed]() {
            if (!tfed->run(stop)) {
                fmuFailed = true;
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    if (core) {
        core->forceTerminate();
    }
    if (fmuFailed) {
        return errorTerminate(FMU_ERROR);
    }
    currentState = State::RUNNING;
    return EXIT_SUCCESS;
}

std::future<int> FmiRunner::runAsync(helics::Time stop)
{
    return std::async(std::launch::async, [this, stop]() { return run(stop); });
}

int FmiRunner::initialize()
{
    if (currentState < State::LOADED) {
        const int ret = load();
        if (ret != 0) {
            return ret;
        }
    }
    if (currentState >= State::INITIALIZED) {
        return EXIT_SUCCESS;
    }
    std::vector<int> paramUsed(setParameters.size(), 0);
    try {
        for (auto& fmu : fmi3CosimFeds) {
            fmu->configure(stepTime, input_variables, output_variables);
            for (std::size_t index = 0; index < setParameters.size(); ++index) {
                const auto separator = setParameters[index].find('=');
                if (separator == std::string::npos) {
                    throw std::invalid_argument("FMI 3 parameter must have the form name=value");
                }
                fmu->set(setParameters[index].substr(0, separator),
                         setParameters[index].substr(separator + 1));
                paramUsed[index] = 1;
            }
        }
    }
    catch (const std::exception& error) {
        LOG_ERROR(std::format("FMI 3 configuration failed: {}", error.what()));
        return errorTerminate(FMU_ERROR);
    }
    for (auto& csFed : cosimFeds) {
        try {
            csFed->configure(stepTime);
            for (std::size_t index = 0; index < setParameters.size(); ++index) {
                const auto& param = setParameters[index];
                const auto eloc = param.find_first_of('=');
                csFed->set(param.substr(0, eloc), param.substr(eloc + 1));
                paramUsed[index] = 1;
            }
        }
        catch (const fmiDiscardException&) {
            return DISCARDED_PARAMETER_ERROR;
        }
        catch (const std::exception& error) {
            LOG_ERROR(std::format("FMI 2 co-simulation configuration failed: {}", error.what()));
            return errorTerminate(FMU_ERROR);
        }
    }
    for (auto& meFed : meFeds) {
        try {
            if (!input_variables.empty()) {
                meFed->setInputs(input_variables);
            }
            if (!output_variables.empty()) {
                meFed->setOutputs(output_variables);
            }
            meFed->configure(stepTime);
            for (std::size_t index = 0; index < setParameters.size(); ++index) {
                const auto& param = setParameters[index];
                const auto eloc = param.find_first_of('=');
                if (eloc == std::string::npos) {
                    throw std::invalid_argument(
                        "Model exchange parameter must have the form name=value");
                }
                meFed->set(param.substr(0, eloc), param.substr(eloc + 1));
                paramUsed[index] = 1;
            }
        }
        catch (const fmiDiscardException&) {
            return DISCARDED_PARAMETER_ERROR;
        }
        catch (const std::exception& error) {
            LOG_ERROR(std::format("Model exchange configuration failed: {}", error.what()));
            return errorTerminate(FMU_ERROR);
        }
    }

    for (std::size_t ii = 0; ii < paramUsed.size(); ++ii) {
        if (paramUsed[ii] == 0) {
            LOG_WARNING(std::format("parameter ({}) is unused ", setParameters[ii]));
        }
    }
    const int result = makeConnections();
    if (result != EXIT_SUCCESS) {
        return result;
    }
    currentState = State::INITIALIZED;
    return EXIT_SUCCESS;
}

int FmiRunner::close()
{
    cosimFeds.clear();
    fmi3CosimFeds.clear();
    meFeds.clear();
    if (broker) {
        broker->waitForDisconnect();
    }
    if (core) {
        core->waitForDisconnect();
        crptr.reset();
        core.reset();
    }
    currentState = State::CLOSED;
    return EXIT_SUCCESS;
}

int FmiRunner::errorTerminate(int errorCode)
{
    LOG_ERROR(std::format("error terminate with code {}", errorCode));
    if (broker) {
        broker->forceTerminate();
        broker.reset();
        if (core) {
            if (!core->waitForDisconnect(std::chrono::milliseconds(150))) {
                core->forceTerminate();
            }
            crptr.reset();
            core.reset();
        }
    } else if (core) {
        core->forceTerminate();
        crptr.reset();
        core.reset();
    }
    currentState = State::ERROR;
    returnCode = errorCode;
    return returnCode;
}

std::string FmiRunner::getFilePath(const std::string& file) const
{
    if (std::filesystem::exists(file)) {
        return file;
    }
    if (!paths.empty()) {
        for (const auto& pth : paths) {
            std::filesystem::path libraryPath(pth);
            libraryPath /= file;
            if (std::filesystem::exists(libraryPath)) {
                return libraryPath.string();
            }
        }
    }
    return {};
}

int FmiRunner::startBroker()
{
    if (fedInfo.autobroker) {
        try {
            std::string args = brokerArgs;
            if (!fedInfo.brokerInitString.empty()) {
                if (!args.empty()) {
                    args.push_back(' ');
                }
                args.append(fedInfo.brokerInitString);
                fedInfo.brokerInitString.clear();
            }
            broker = std::make_unique<helics::BrokerApp>(fedInfo.coreType, args);
            if (!broker->isConnected()) {
                if (!broker->connect()) {
                    LOG_ERROR("broker failed to connect");
                    return errorTerminate(BROKER_CONNECT_FAILURE);
                }
            }
            LOG_SUMMARY(std::format("started autobroker with args \"{}\"", args));
        }
        catch (const std::exception& e) {
            LOG_ERROR(std::format("error generating broker :{}", e.what()));
            return errorTerminate(BROKER_CONNECT_FAILURE);
        }
    }
    fedInfo.autobroker = false;

    if (broker) {
        fedInfo.brokerPort = -1;
        fedInfo.broker = broker->getAddress();
    }
    return EXIT_SUCCESS;
}

int FmiRunner::makeConnections()
{
    if (!connections.empty()) {
        if (connections.size() >= 2) {
            for (int ii = 0; ii < static_cast<int>(connections.size()) - 1; ii += 2) {
                crptr->dataLink(connections[ii], connections[ii + 1]);
            }
        } else {
            if (std::filesystem::exists(connections[0])) {
                crptr->makeConnections(connections[0]);
            }
        }
    }
    for (auto& ifile : inputs) {
        switch (getFileType(ifile)) {
            case FileType::fmu:
                break;
            case FileType::json:
            case FileType::toml:
                crptr->makeConnections(ifile);
                break;
            default:
                break;
        }
    }
    return EXIT_SUCCESS;
}

void FmiRunner::runnerLog(int loggingLevel, std::string_view message)
{
    if (loggingLevel > logLevel) {
        return;
    }
    if (core) {
        crptr->logMessage(helics::gLocalCoreId, logLevel, message);
    } else if (broker) {
        broker->sendCommand("broker", std::format("log {}", message));
    } else if (logLevel <= HELICS_LOG_LEVEL_WARNING) {
        std::cerr << message << '\n';
    } else {
        std::cout << message << '\n';
    }
}

int FmiRunner::loadFmi3File(ReaderElement& elem, FmiLibrary& fmilib)
{
    if (elem.hasAttribute("config")) {
        LOG_ERROR("FMI 3 per-FMU interface configuration is not supported");
        return errorTerminate(INCORRECT_FMU);
    }
    auto name = elem.getAttributeText("name");
    if (name.empty()) {
        name = "fmu3_" + std::to_string(fmi3CosimFeds.size() + meFeds.size() + 1);
    }
    fmi3::ModelDescription description;
    if (!description.load(fmilib.getExtractionDirectory() / "modelDescription.xml")) {
        throw std::runtime_error(description.error());
    }
    const auto localStep = elem.hasAttribute("steptime") ?
        loadTimeFromString(elem.getAttributeText("steptime"), time_units::s) :
        stepTime;
    const auto start = elem.hasAttribute("starttime") ?
        loadTimeFromString(elem.getAttributeText("starttime"), time_units::s) :
        helics::timeZero;
    if (selectInterface(description, cosimFmu) == FmuInterface::CO_SIMULATION) {
        if (start != helics::timeZero) {
            LOG_ERROR("FMI 3 co-simulation with nonzero start time is not supported");
            return errorTerminate(INCORRECT_FMU);
        }
        auto instance =
            std::make_unique<fmi3::CoSimulation>(fmilib.shareExtractionDirectory(), name);
        auto fed = std::make_unique<Fmi3CoSimFederate>(name, std::move(instance), fedInfo);
        applyFmuParameters(elem, *fed);
        fed->configure(localStep, input_variables, output_variables);
        fmi3CosimFeds.push_back(std::move(fed));
    } else {
        auto instance =
            std::make_unique<fmi3::ModelExchange>(fmilib.shareExtractionDirectory(), name);
        auto fed = std::make_unique<FmiModelExchangeFederate>(name, std::move(instance), fedInfo);
        applyFmuParameters(elem, *fed);
        if (!input_variables.empty()) {
            fed->setInputs(input_variables);
        }
        if (!output_variables.empty()) {
            fed->setOutputs(output_variables);
        }
        fed->configure(localStep, start);
        meFeds.push_back(std::move(fed));
    }
    return EXIT_SUCCESS;
}

int FmiRunner::loadFile(ReaderElement& elem)
{
    if (stopTime == helics::Time::minVal() && elem.hasAttribute("stop")) {
        stopTime = loadTimeFromString(elem.getAttributeText("stop"), time_units::s);
    }
    if (stepTime == 1.0 && elem.hasAttribute("step")) {
        stepTime = loadTimeFromString(elem.getAttributeText("step"), time_units::s);
    }
    if (stepTime <= helics::timeZero) {
        stepTime = fedInfo.checkTimeProperty(HELICS_PROPERTY_TIME_PERIOD, 0.001);
    }

    if (stopTime > helics::timeZero) {
        fedInfo.setProperty(HELICS_PROPERTY_TIME_STOPTIME, stopTime);
    } else {
        stopTime = fedInfo.checkTimeProperty(HELICS_PROPERTY_TIME_STOPTIME, 30.0);
        if (stopTime == 30.0) {
            fedInfo.setProperty(HELICS_PROPERTY_TIME_STOPTIME, stopTime);
        }
    }
    if (elem.hasAttribute("extractpath")) {
        extractPath = elem.getAttributeText("extractpath");
    }
    elem.moveToFirstChild("fmus");

    std::vector<std::unique_ptr<FmiLibrary>> fmis;
    while (elem.isValid()) {
        auto fmilib = std::make_unique<FmiLibrary>();
        auto str = getFilePath(elem.getAttributeText("fmu"));
        if (str.empty()) {
            LOG_ERROR(std::format("unable to locate file {}", elem.getAttributeText("fmu")));
            return errorTerminate(MISSING_FILE);
        }
        auto diagnostic = std::make_shared<std::string>();
        fmilib->getLogger()->setLoggerCallback(
            [diagnostic](std::string_view, std::string_view message) { *diagnostic = message; });
        fmilib->deleteFMUdirectory(extractPath.empty());
        const bool loaded = fmilib->loadFMU(str, extractPath);
        const bool isFmi3 = !loaded && fmilib->getErrorCode() == FmiInfo::unsupportedVersion &&
            fmilib->getInfo()->getString("fmiVersion") == "3.0";
        if (loaded) {
            fmilib->getLogger()->setLoggerCallback({});
        }
        if (isFmi3) {
            const int result = loadFmi3File(elem, *fmilib);
            if (result != EXIT_SUCCESS) {
                return result;
            }
        } else if (!loaded) {
            LOG_ERROR(std::format("Unable to load FMU {}: {}", str, *diagnostic));
            return errorTerminate(INVALID_FMU);
        } else if (selectInterface(*fmilib, cosimFmu) == FmuInterface::CO_SIMULATION) {
            std::shared_ptr<fmi2CoSimObject> obj =
                fmilib->createCoSimulationObject(elem.getAttributeText("name"));
            if (!obj) {
                LOG_ERROR("unable to create cosim object");
                return errorTerminate(FMU_ERROR);
            }
            auto name = obj->getName();

            std::unique_ptr<CoSimFederate> fed;
            if (elem.hasAttribute("config")) {
                auto cfile = elem.getAttributeText("config");
                auto localFedInfo = fedInfo;
                fed = std::make_unique<CoSimFederate>(name, std::move(obj), localFedInfo, cfile);
            } else {
                fed = std::make_unique<CoSimFederate>(name, std::move(obj), fedInfo);
            }
            elem.moveToFirstChild("parameters");
            while (elem.isValid()) {
                auto attr = elem.getFirstAttribute();
                if (attr.getName() == "field") {
                    const std::string& str1 = attr.getText();
                    if (!str1.empty()) {
                        const double val = elem.getAttributeValue("value");
                        if (val != readerNullVal) {
                            fed->set(str1, val);
                        } else {
                            fed->set(str1, elem.getAttributeText("value"));
                        }
                    }
                } else {
                    while (attr.isValid()) {
                        const std::string& str1 = attr.getName();
                        if (!str1.empty()) {
                            const double val = attr.getValue();
                            if (val != readerNullVal) {
                                fed->set(str1, val);
                            } else {
                                fed->set(str1, attr.getText());
                            }
                        }
                        attr = elem.getNextAttribute();
                    }
                }

                elem.moveToNextSibling("parameters");
            }
            elem.moveToParent();
            helics::Time localStepTime{stepTime};
            if (elem.hasAttribute("steptime")) {
                localStepTime =
                    loadTimeFromString(elem.getAttributeText("steptime"), time_units::s);
            }
            if (elem.hasAttribute("starttime")) {
                fed->configure(localStepTime,
                               loadTimeFromString(elem.getAttributeText("starttime"),
                                                  time_units::s));
            } else {
                fed->configure(localStepTime);
            }
            cosimFeds.push_back(std::move(fed));
        } else {
            std::shared_ptr<fmi2ModelExchangeObject> obj =
                fmilib->createModelExchangeObject(elem.getAttributeText("name"));
            if (!obj) {
                LOG_ERROR("unable to create model exchange object ");
                return errorTerminate(FMU_ERROR);
            }
            auto name = obj->getName();
            auto fed = std::make_unique<FmiModelExchangeFederate>(name, std::move(obj), fedInfo);
            applyFmuParameters(elem, *fed);
            const auto localStep = elem.hasAttribute("steptime") ?
                loadTimeFromString(elem.getAttributeText("steptime"), time_units::s) :
                stepTime;
            const auto start = elem.hasAttribute("starttime") ?
                loadTimeFromString(elem.getAttributeText("starttime"), time_units::s) :
                helics::timeZero;
            if (!input_variables.empty()) {
                fed->setInputs(input_variables);
            }
            if (!output_variables.empty()) {
                fed->setOutputs(output_variables);
            }
            fed->configure(localStep, start);
            meFeds.push_back(std::move(fed));
        }
        fmis.push_back(std::move(fmilib));
        elem.moveToNextSibling("fmus");
    }
    elem.moveToParent();
    return 0;
}

}  // namespace helicsfmi
