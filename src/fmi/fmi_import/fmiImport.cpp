/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC.  See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "fmiImport.h"

#include "fmi/fmi_import/fmiEnumDefinitions.h"
#include "fmi/fmi_import/fmiInfo.h"
#include "fmi2FunctionTypes.h"
#include "fmi2TypesPlatform.h"
#include "fmiObjects.h"
#include "utilities/zipUtilities.h"

#include <algorithm>
#include <array>
#include <boost/dll/config.hpp>
#include <boost/dll/shared_library.hpp>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

using path = std::filesystem::path;

namespace {
bool validModelIdentifier(std::string_view identifier)
{
    const auto letter = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    };
    return !identifier.empty() && letter(identifier.front()) &&
        std::all_of(identifier.begin() + 1, identifier.end(), [&](char c) {
            return letter(c) || (c >= '0' && c <= '9');
        });
}

template<class Function>
Function& requireFunction(const std::shared_ptr<boost::dll::shared_library>& lib, const char* name)
{
    try {
        return lib->get<Function>(name);
    }
    catch (const boost::dll::fs::system_error& error) {
        throw std::runtime_error(std::string("Missing required FMI 2 symbol ") + name + ": " +
                                 error.what());
    }
}

template<class Function>
std::function<Function> optionalFunction(const std::shared_ptr<boost::dll::shared_library>& lib,
                                         const char* name)
{
    if (lib->has(name)) {
        return lib->get<Function>(name);
    }
    return {};
}

std::string resourceUrl(const path& directory)
{
    if (directory.empty()) {
        return {};
    }
    const auto genericPath = directory.generic_u8string();
#ifdef _WIN32
    std::string url{"file:///"};
#else
    std::string url{"file://"};
#endif
    constexpr char hex[] = "0123456789ABCDEF";
    for (const auto unit : genericPath) {
        const auto byteValue = static_cast<unsigned int>(static_cast<unsigned char>(unit));
        if ((byteValue >= 'a' && byteValue <= 'z') || (byteValue >= 'A' && byteValue <= 'Z') ||
            (byteValue >= '0' && byteValue <= '9') || byteValue == '/' || byteValue == ':' ||
            byteValue == '-' || byteValue == '_' || byteValue == '.' || byteValue == '~') {
            url.push_back(static_cast<char>(byteValue));
        } else {
            url.push_back('%');
            url.push_back(hex[byteValue >> 4U]);
            url.push_back(hex[byteValue & 15U]);
        }
    }
    return url;
}
}  // namespace

fmiBaseFunctions::fmiBaseFunctions(const std::shared_ptr<boost::dll::shared_library>& slib)
{
    fmi2GetVersion = requireFunction<fmi2GetVersionTYPE>(slib, "fmi2GetVersion");
    fmi2GetTypesPlatform = requireFunction<fmi2GetTypesPlatformTYPE>(slib, "fmi2GetTypesPlatform");
    fmi2Instantiate = requireFunction<fmi2InstantiateTYPE>(slib, "fmi2Instantiate");
}

fmiCommonFunctions::fmiCommonFunctions(std::shared_ptr<boost::dll::shared_library> slib,
                                       bool getAndSetState,
                                       bool serializeState,
                                       bool directionalDerivative):
    canGetAndSetState(getAndSetState), canSerializeState(serializeState),
    providesDirectionalDerivative(directionalDerivative), lib(std::move(slib))
{
    // commonFunctions = std::make_shared<fmiCommonFunctions> ();

    fmi2SetDebugLogging = requireFunction<fmi2SetDebugLoggingTYPE>(lib, "fmi2SetDebugLogging");

    /* Creation and destruction of FMU instances and setting debug status */
    fmi2FreeInstance = requireFunction<fmi2FreeInstanceTYPE>(lib, "fmi2FreeInstance");

    /* Enter and exit initialization mode, terminate and reset */
    fmi2SetupExperiment = requireFunction<fmi2SetupExperimentTYPE>(lib, "fmi2SetupExperiment");
    fmi2EnterInitializationMode =
        requireFunction<fmi2EnterInitializationModeTYPE>(lib, "fmi2EnterInitializationMode");
    fmi2ExitInitializationMode =
        requireFunction<fmi2ExitInitializationModeTYPE>(lib, "fmi2ExitInitializationMode");
    fmi2Terminate = requireFunction<fmi2TerminateTYPE>(lib, "fmi2Terminate");
    fmi2Reset = requireFunction<fmi2ResetTYPE>(lib, "fmi2Reset");

    /* Getting and setting variable values */
    fmi2GetReal = requireFunction<fmi2GetRealTYPE>(lib, "fmi2GetReal");
    fmi2GetInteger = requireFunction<fmi2GetIntegerTYPE>(lib, "fmi2GetInteger");
    fmi2GetBoolean = requireFunction<fmi2GetBooleanTYPE>(lib, "fmi2GetBoolean");
    fmi2GetString = requireFunction<fmi2GetStringTYPE>(lib, "fmi2GetString");

    fmi2SetReal = requireFunction<fmi2SetRealTYPE>(lib, "fmi2SetReal");
    fmi2SetInteger = requireFunction<fmi2SetIntegerTYPE>(lib, "fmi2SetInteger");
    fmi2SetBoolean = requireFunction<fmi2SetBooleanTYPE>(lib, "fmi2SetBoolean");
    fmi2SetString = requireFunction<fmi2SetStringTYPE>(lib, "fmi2SetString");

    /* Getting and setting the internal FMU state */
    if (canGetAndSetState) {
        fmi2GetFMUstate = requireFunction<fmi2GetFMUstateTYPE>(lib, "fmi2GetFMUstate");
        fmi2SetFMUstate = requireFunction<fmi2SetFMUstateTYPE>(lib, "fmi2SetFMUstate");
        fmi2FreeFMUstate = requireFunction<fmi2FreeFMUstateTYPE>(lib, "fmi2FreeFMUstate");
    }
    if (canSerializeState) {
        if (!canGetAndSetState) {
            throw std::runtime_error("FMI 2 state serialization requires state support");
        }
        fmi2SerializedFMUstateSize =
            requireFunction<fmi2SerializedFMUstateSizeTYPE>(lib, "fmi2SerializedFMUstateSize");
        fmi2SerializeFMUstate =
            requireFunction<fmi2SerializeFMUstateTYPE>(lib, "fmi2SerializeFMUstate");
        fmi2DeSerializeFMUstate =
            requireFunction<fmi2DeSerializeFMUstateTYPE>(lib, "fmi2DeSerializeFMUstate");
    }

    /* Getting partial derivatives */
    if (providesDirectionalDerivative) {
        fmi2GetDirectionalDerivative =
            requireFunction<fmi2GetDirectionalDerivativeTYPE>(lib, "fmi2GetDirectionalDerivative");
    }
}

fmiModelExchangeFunctions::fmiModelExchangeFunctions(
    std::shared_ptr<boost::dll::shared_library> slib): lib(std::move(slib))
{
    fmi2EnterEventMode = requireFunction<fmi2EnterEventModeTYPE>(lib, "fmi2EnterEventMode");
    fmi2NewDiscreteStates =
        requireFunction<fmi2NewDiscreteStatesTYPE>(lib, "fmi2NewDiscreteStates");
    fmi2EnterContinuousTimeMode =
        requireFunction<fmi2EnterContinuousTimeModeTYPE>(lib, "fmi2EnterContinuousTimeMode");
    fmi2CompletedIntegratorStep =
        requireFunction<fmi2CompletedIntegratorStepTYPE>(lib, "fmi2CompletedIntegratorStep");

    /* Providing independent variables and re-initialization of caching */
    fmi2SetTime = requireFunction<fmi2SetTimeTYPE>(lib, "fmi2SetTime");
    fmi2SetContinuousStates =
        requireFunction<fmi2SetContinuousStatesTYPE>(lib, "fmi2SetContinuousStates");

    /* Evaluation of the model equations */
    fmi2GetDerivatives = requireFunction<fmi2GetDerivativesTYPE>(lib, "fmi2GetDerivatives");
    fmi2GetEventIndicators =
        requireFunction<fmi2GetEventIndicatorsTYPE>(lib, "fmi2GetEventIndicators");
    fmi2GetContinuousStates =
        requireFunction<fmi2GetContinuousStatesTYPE>(lib, "fmi2GetContinuousStates");
    fmi2GetNominalsOfContinuousStates =
        requireFunction<fmi2GetNominalsOfContinuousStatesTYPE>(lib,
                                                               "fmi2GetNominalsOfContinuousStates");
}

fmiCoSimFunctions::fmiCoSimFunctions(std::shared_ptr<boost::dll::shared_library> slib,
                                     bool interpolateInputs,
                                     int maxOutputDerivativeOrder,
                                     bool asynchronous): lib(std::move(slib))
{
    if (interpolateInputs) {
        fmi2SetRealInputDerivatives =
            requireFunction<fmi2SetRealInputDerivativesTYPE>(lib, "fmi2SetRealInputDerivatives");
    }
    if (maxOutputDerivativeOrder > 0) {
        fmi2GetRealOutputDerivatives =
            requireFunction<fmi2GetRealOutputDerivativesTYPE>(lib, "fmi2GetRealOutputDerivatives");
    }

    fmi2DoStep = requireFunction<fmi2DoStepTYPE>(lib, "fmi2DoStep");
    fmi2CancelStep = asynchronous ? requireFunction<fmi2CancelStepTYPE>(lib, "fmi2CancelStep") :
                                    optionalFunction<fmi2CancelStepTYPE>(lib, "fmi2CancelStep");

    /* Inquire slave status */
    fmi2GetStatus = asynchronous ? requireFunction<fmi2GetStatusTYPE>(lib, "fmi2GetStatus") :
                                   optionalFunction<fmi2GetStatusTYPE>(lib, "fmi2GetStatus");
    fmi2GetRealStatus = optionalFunction<fmi2GetRealStatusTYPE>(lib, "fmi2GetRealStatus");
    fmi2GetIntegerStatus = optionalFunction<fmi2GetIntegerStatusTYPE>(lib, "fmi2GetIntegerStatus");
    fmi2GetBooleanStatus = optionalFunction<fmi2GetBooleanStatusTYPE>(lib, "fmi2GetBooleanStatus");
    fmi2GetStringStatus = optionalFunction<fmi2GetStringStatusTYPE>(lib, "fmi2GetStringStatus");
}

FmiLibrary::FmiLibrary(): logger(std::make_shared<FmiLogger>())
{
    information = std::make_shared<FmiInfo>();
}

FmiLibrary::FmiLibrary(const std::string& fmuPath): FmiLibrary()
{
    loadFMU(fmuPath);
}

FmiLibrary::FmiLibrary(const std::string& fmuPath, const std::string& extractPath): FmiLibrary()
{
    loadFMU(fmuPath, extractPath);
}

struct FmiLibrary::Extraction {
    std::filesystem::path directory;
    bool removeOnRelease{false};

    ~Extraction()
    {
        if (removeOnRelease) {
            std::error_code error;
            std::filesystem::remove_all(directory, error);
            if (error) {
                static_cast<void>(
                    std::fputs("Unable to clean up FMU extraction directory\n", stderr));
            }
        }
    }
};

FmiLibrary::~FmiLibrary() = default;

void FmiLibrary::deleteFMUdirectory(bool deleteDir)
{
    deleteDirectory = deleteDir;
    if (extraction) {
        extraction->removeOnRelease = deleteDir;
    }
}

std::shared_ptr<const std::filesystem::path> FmiLibrary::shareExtractionDirectory() const
{
    if (extraction) {
        return {extraction, &extraction->directory};
    }
    return std::make_shared<const std::filesystem::path>(extractDirectory);
}

void FmiLibrary::close()
{
    soMeLoaded = false;
    soCoSimLoaded = false;
    ModelExchangeFunctions.reset();
    CoSimFunctions.reset();
    commonFunctions.reset();
    baseFunctions = fmiBaseFunctions{};
    lib = nullptr;
}

bool FmiLibrary::checkFlag(fmuCapabilityFlags flag) const
{
    return information->checkFlag(flag);
}

bool FmiLibrary::checkFlag(fmuCapabilityFlags flag, fmu_type interfaceType) const
{
    return information->checkFlag(flag, interfaceType);
}

bool FmiLibrary::isSoLoaded(fmu_type type) const
{
    switch (type) {
        case fmu_type::modelExchange:
            return soMeLoaded;
        case fmu_type::cosimulation:
            return soCoSimLoaded;
        default:
            return (soMeLoaded || soCoSimLoaded);
    }
}

bool FmiLibrary::loadFMU(const std::string& fmuPath)
{
    return loadFMU(fmuPath, {});
}

bool FmiLibrary::loadFMU(const std::string& fmuPath, const std::string& extractLoc)
{
    close();
    extraction.reset();
    extractDirectory.clear();
    resourceDir.clear();
    xmlLoaded = false;
    information = std::make_shared<FmiInfo>();
    errorCode = 0;
    std::error_code error;
    const auto source = std::filesystem::absolute(path(fmuPath), error);
    if (!error && std::filesystem::is_directory(source, error)) {
        extractDirectory = source;
        return loadInformation();
    }
    if (error || !std::filesystem::is_regular_file(source, error)) {
        errorCode = FmiInfo::invalidDescription;
        logMessage("FMU archive does not exist: " + fmuPath);
        return false;
    }

    const auto reserve = [&](const path& root) -> path {
        for (int suffix = 0; suffix < 1000; ++suffix) {
            auto leaf = source.stem();
            if (suffix != 0) {
                leaf += "." + std::to_string(suffix);
            }
            const auto candidate = root / leaf;
            error.clear();
            if (std::filesystem::create_directory(candidate, error)) {
                return candidate;
            }
            if (error && error != std::errc::file_exists) {
                break;
            }
        }
        return {};
    };
    // Never adopt an existing directory for an archive. It may belong to a
    // different model, an older revision of this archive, or a live instance.
    auto owned = std::make_shared<Extraction>();
    if (extractLoc.empty()) {
        owned->directory = reserve(source.parent_path());
        if (owned->directory.empty()) {
            const auto temporary = std::filesystem::temp_directory_path(error);
            if (!error) {
                owned->directory = reserve(temporary);
            }
        }
    } else {
        const auto root = std::filesystem::absolute(path(extractLoc), error);
        if (!error) {
            std::filesystem::create_directories(root, error);
        }
        if (!error) {
            owned->directory = reserve(root);
        }
    }
    if (owned->directory.empty()) {
        errorCode = FmiInfo::invalidDescription;
        logMessage("Unable to create extraction directory for " + fmuPath);
        return false;
    }

    owned->removeOnRelease = true;
    errorCode = utilities::unzip(source.string(), owned->directory.string());
    if (errorCode != 0) {
        return false;
    }
    owned->removeOnRelease = deleteDirectory;
    extractDirectory = owned->directory;
    extraction = std::move(owned);
    return loadInformation();
}

int FmiLibrary::getCounts(fmiVariableType countType) const
{
    int cnt = invalidCount;
    switch (countType) {
        case fmiVariableType::meObject:
            cnt = mecount;
            break;
        case fmiVariableType::csObject:
            cnt = cosimcount;
            break;
        default:
            return information->getCounts(countType);
    }

    return cnt;
}

bool FmiLibrary::loadInformation()
{
    const auto xmlfile = extractDirectory / "modelDescription.xml";
    const int res = information->loadFile(xmlfile.string());
    if (res != 0) {
        errorCode = res;
        if (res == FmiInfo::unsupportedVersion) {
            const auto& version = information->getString("fmiVersion");
            logMessage(std::format(
                "Unsupported FMI version '{}': only FMI 2.0 execution is currently supported",
                version));
        } else if (res == FmiInfo::invalidVersion) {
            logMessage("Invalid model description: missing FMI version");
        }
        return false;
    }
    xmlLoaded = true;

    // load the resources directory location if it exists
    if (exists(extractDirectory / "resources")) {
        resourceDir = extractDirectory / "resources";
        if (resourceDir.is_relative()) {
            resourceDir = std::filesystem::absolute(resourceDir);
        }
    } else {
        resourceDir = "";
    }
    return true;
}

std::string FmiLibrary::getTypes() const
{
    if (isSoLoaded()) {
        return {baseFunctions.fmi2GetTypesPlatform()};
    }
    return "";
}

std::string FmiLibrary::getVersion() const
{
    if (isSoLoaded()) {
        return {baseFunctions.fmi2GetVersion()};
    }
    return "";
}

std::unique_ptr<fmi2ModelExchangeObject>
    FmiLibrary::createModelExchangeObject(const std::string& name)
{
    if (!isSoLoaded(fmu_type::modelExchange)) {
        loadSharedLibrary(fmu_type::modelExchange);
    }
    if (soMeLoaded) {
        if (!callbacks) {
            makeCallbackFunctions();
        }
        const auto location = resourceUrl(resourceDir);
        auto* comp = baseFunctions.fmi2Instantiate(name.c_str(),
                                                   fmi2ModelExchange,
                                                   information->getString("guid").c_str(),
                                                   location.empty() ? nullptr : location.c_str(),
                                                   callbacks.get(),
                                                   fmi2False,
                                                   fmi2False);
        if (comp == nullptr) {
            return nullptr;
        }
        auto meobj = std::make_unique<fmi2ModelExchangeObject>(
            name, comp, information, commonFunctions, ModelExchangeFunctions);
        meobj->setLogger(logger);
        ++mecount;
        return meobj;
    }

    return nullptr;
}

std::unique_ptr<fmi2CoSimObject> FmiLibrary::createCoSimulationObject(const std::string& name)
{
    if (!isSoLoaded(fmu_type::cosimulation)) {
        loadSharedLibrary(fmu_type::cosimulation);
    }
    if (soCoSimLoaded) {
        if (!callbacks) {
            makeCallbackFunctions();
        }
        const auto location = resourceUrl(resourceDir);
        auto* comp = baseFunctions.fmi2Instantiate(name.c_str(),
                                                   fmi2CoSimulation,
                                                   information->getString("guid").c_str(),
                                                   location.empty() ? nullptr : location.c_str(),
                                                   callbacks.get(),
                                                   fmi2False,
                                                   fmi2False);
        if (comp == nullptr) {
            return nullptr;
        }
        auto csobj = std::make_unique<fmi2CoSimObject>(
            name, comp, information, commonFunctions, CoSimFunctions);
        csobj->setLogger(logger);
        ++cosimcount;
        return csobj;
    }
    return nullptr;
}

void FmiLibrary::loadSharedLibrary(fmu_type type)
{
    if (!xmlLoaded) {
        return;
    }
    if (isSoLoaded(type)) {
        return;
    }
    close();
    if (type == +fmu_type::unknown) {
        type = checkFlag(modelExchangeCapable) ? fmu_type::modelExchange : fmu_type::cosimulation;
    }
    auto sopath = findSoPath(type);
    bool loaded = false;
    if (!sopath.empty()) {
        lib = std::make_shared<boost::dll::shared_library>(sopath);
        if (lib->is_loaded()) {
            loaded = true;
        }
    }
    if (loaded) {
        baseFunctions = fmiBaseFunctions(lib);
        const auto* version = baseFunctions.fmi2GetVersion();
        if (version == nullptr || std::string_view(version) != "2.0") {
            close();
            throw std::runtime_error("FMI 2 binary reports an incompatible version");
        }
        commonFunctions =
            std::make_shared<fmiCommonFunctions>(lib,
                                                 checkFlag(canGetAndSetFMUstate, type),
                                                 checkFlag(canSerializeFMUstate, type),
                                                 checkFlag(providesDirectionalDerivative, type));
        commonFunctions->extraction = shareExtractionDirectory();
        if (callbacks) {
            commonFunctions->callbacks = callbacks;
            commonFunctions->logger = logger;
        }
        // Only load one or the other
        if (checkFlag(modelExchangeCapable) && type == +fmu_type::modelExchange) {
            ModelExchangeFunctions = std::make_shared<fmiModelExchangeFunctions>(lib);
            soMeLoaded = true;
            soCoSimLoaded = false;
        } else if (checkFlag(coSimulationCapable) && type == +fmu_type::cosimulation) {
            CoSimFunctions =
                std::make_shared<fmiCoSimFunctions>(lib,
                                                    checkFlag(canInterpolateInputs, type),
                                                    information->getMaxOutputDerivativeOrder(),
                                                    checkFlag(canRunAsynchronously, type));
            soCoSimLoaded = true;
            soMeLoaded = false;
        }
    }
}

path FmiLibrary::findSoPath(fmu_type type)
{
    path sopath = extractDirectory / "binaries";
    path sopathDebug = sopath;
    std::string identifier;
    switch (type) {
        case fmu_type::unknown:
        default:
            if (checkFlag(modelExchangeCapable))  // give priority to model Exchange
            {
                identifier = information->getString("meidentifier");
            } else if (checkFlag(coSimulationCapable)) {
                identifier = information->getString("cosimidentifier");
            } else {
                return path{};
            }
            break;
        case fmu_type::cosimulation:
            if (checkFlag(coSimulationCapable)) {
                identifier = information->getString("cosimidentifier");
            } else {
                return path{};
            }
            break;
        case fmu_type::modelExchange:
            if (checkFlag(modelExchangeCapable)) {
                identifier = information->getString("meidentifier");
            } else {
                return path{};
            }
            break;
    }
    if (!validModelIdentifier(identifier)) {
        return {};
    }
    if constexpr (sizeof(void*) == 8) {
#ifdef _WIN32
        sopath /= "win64";
        sopathDebug = sopath / (identifier + "d.dll");
        sopath /= identifier + ".dll";
#else
#    ifdef __APPLE__
        sopath /= "darwin64";
        sopathDebug = sopath / (identifier + "d.dylib");
        sopath /= identifier + ".dylib";
#    else
        sopath /= "linux64";
        sopathDebug = sopath / (identifier + "d.so");
        sopath /= identifier + ".so";
#    endif
#endif

    } else {
#ifdef _WIN32
        sopath /= "win32";
        sopathDebug = sopath / (identifier + "d.dll");
        sopath /= identifier + ".dll";
#else
#    ifdef __APPLE__
        sopath /= "darwin32";
        sopathDebug = sopath / (identifier + "d.dylib");
        sopath /= identifier + ".dylib";
#    else
        sopath /= "linux32";
        sopathDebug = sopath / (identifier + "d.so");
        sopath /= identifier + ".so";
#    endif
#endif
    }

    if (exists(sopath)) {
        return sopath;
    }
    if (exists(sopathDebug)) {
        return sopathDebug;
    }

    return path{};
}

void FmiLibrary::makeCallbackFunctions()
{
    callbacks = std::make_shared<fmi2CallbackFunctions>();
    callbacks->allocateMemory = &calloc;
    callbacks->freeMemory = &free;
    callbacks->logger = &loggerFunc;
    callbacks->componentEnvironment = static_cast<void*>(logger.get());
    commonFunctions->callbacks = callbacks;
    commonFunctions->logger = logger;
}

void FmiLogger::logMessage(std::string_view category, std::string_view message) const
{
    if (loggerCallback) {
        loggerCallback(category, message);
    } else {
        std::cout << message << '\n';
        std::cout.flush();
    }
}

void FmiLibrary::logMessage(std::string_view message) const
{
    if (logger && logger->check()) {
        logger->logMessage("", message);
    }
}

static constexpr std::size_t cStringBufferSize{1024};

// FMI 2 requires a printf-style variadic callback.
// NOLINTNEXTLINE(modernize-avoid-variadic-functions)
void loggerFunc(fmi2ComponentEnvironment compEnv,
                [[maybe_unused]] fmi2String instanceName,
                [[maybe_unused]] fmi2Status status,
                [[maybe_unused]] fmi2String category,
                fmi2String message,
                ...) noexcept
{
    std::array<char, cStringBufferSize> buffer{};
    va_list arglist;
    va_start(arglist, message);
    const int written =
        message == nullptr ? 0 : std::vsnprintf(buffer.data(), buffer.size(), message, arglist);
    va_end(arglist);
    try {
        const std::string text = written < 0 ? "" : buffer.data();
        auto* logger = static_cast<FmiLogger*>(compEnv);
        const auto logMessage = std::format("{}({}):{}",
                                            instanceName == nullptr ? "" : instanceName,
                                            std::to_underlying(status),
                                            text);
        if (logger != nullptr && logger->check()) {
            logger->logMessage(category == nullptr ? "" : category, logMessage);
        } else {
            std::cout << logMessage << '\n';
            std::cout.flush();
        }
    }
    catch (...) {
        static_cast<void>(std::fputs("Failed to forward FMI 2 log message\n", stderr));
    }
}
