/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "fmi3Binary.h"

#include "fmi3FunctionTypes.h"
#include "fmi3ModelDescription.h"

#include <algorithm>
#include <boost/dll/shared_library.hpp>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace fmi3 {
namespace {
    bool validIdentifier(std::string_view identifier)
    {
        const auto isLetter = [](char character) {
            return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
        };
        if (identifier.empty() || (!isLetter(identifier.front()) && identifier.front() != '_')) {
            return false;
        }
        return std::all_of(identifier.begin() + 1, identifier.end(), [&](char character) {
            return isLetter(character) || (character >= '0' && character <= '9') ||
                character == '_';
        });
    }
}  // namespace

Binary::Binary() = default;
Binary::~Binary() = default;

std::string Binary::nativePlatformTuple()
{
#if defined(_M_X64) || defined(__x86_64__)
    constexpr auto architecture = "x86_64";
#elif defined(_M_IX86) || defined(__i386__)
    constexpr auto architecture = "x86";
#elif defined(_M_ARM64) || defined(__aarch64__)
    constexpr auto architecture = "aarch64";
#elif defined(_M_ARM) || defined(__arm__)
    constexpr auto architecture = "aarch32";
#else
    constexpr auto architecture = "";
#endif
    if (std::string_view(architecture).empty()) {
        return {};
    }
#ifdef _WIN32
    return std::string(architecture) + "-windows";
#elifdef __APPLE__
    return std::string(architecture) + "-darwin";
#elifdef __linux__
    return std::string(architecture) + "-linux";
#else
    return {};
#endif
}

bool Binary::open(const std::filesystem::path& fmuDirectory,
                  const ModelDescription& description,
                  InterfaceType type)
{
    close();
    const auto fail = [this](std::string message) {
        close();
        lastError = std::move(message);
        return false;
    };
    const auto* info = description.interfaceInfo(type);
    if (info == nullptr) {
        return fail("Requested FMI 3 interface is not declared");
    }
    if (type == InterfaceType::scheduledExecution) {
        return fail("FMI 3 scheduled execution binary loading is not implemented");
    }
    if (!validIdentifier(info->modelIdentifier)) {
        return fail("Invalid FMI 3 modelIdentifier");
    }
    const auto tuple = nativePlatformTuple();
    if (tuple.empty()) {
        return fail("Unsupported native platform for FMI 3 binary loading");
    }
#ifdef _WIN32
    constexpr auto extension = ".dll";
#elifdef __APPLE__
    constexpr auto extension = ".dylib";
#else
    constexpr auto extension = ".so";
#endif
    const auto path = fmuDirectory / "binaries" / tuple / (info->modelIdentifier + extension);
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) {
        return fail("FMI 3 binary not found: " + path.string());
    }
    try {
        auto loaded = std::make_unique<boost::dll::shared_library>(path);
        const auto* const instantiate = type == InterfaceType::coSimulation ?
            "fmi3InstantiateCoSimulation" :
            "fmi3InstantiateModelExchange";
        for (const auto* symbol : {"fmi3GetVersion", "fmi3FreeInstance", instantiate}) {
            if (!loaded->has(symbol)) {
                return fail(std::string("Missing required FMI 3 entry point ") + symbol);
            }
        }
        const auto* version = loaded->get<fmi3GetVersionTYPE>("fmi3GetVersion")();
        if (version == nullptr || std::string_view(version) != "3.0") {
            return fail("FMI 3 binary reports an incompatible version");
        }
        loadedVersion = version;
        library = std::move(loaded);
        return true;
    }
    catch (const std::exception& exception) {
        return fail(std::string("Unable to load FMI 3 binary: ") + exception.what());
    }
}

void Binary::close()
{
    library.reset();
    loadedVersion.clear();
    lastError.clear();
}

bool Binary::isOpen() const
{
    return library && library->is_loaded();
}

bool Binary::hasSymbol(const std::string& name) const
{
    return isOpen() && library->has(name);
}
}  // namespace fmi3
