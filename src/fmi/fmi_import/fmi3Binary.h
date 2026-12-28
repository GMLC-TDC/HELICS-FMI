/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#pragma once

#include "fmi3ModelDescription.h"

#include <boost/dll/config.hpp>
#include <boost/dll/shared_library.hpp>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>

namespace fmi3 {

/** Opens the native binary of an already-extracted FMI 3 FMU.
 * Loading does not instantiate or execute the model. */
class Binary {
  public:
    Binary();
    ~Binary();
    Binary(const Binary&) = delete;
    Binary& operator=(const Binary&) = delete;

    bool open(const std::filesystem::path& fmuDirectory,
              const ModelDescription& description,
              InterfaceType type);
    void close();
    bool isOpen() const;
    bool hasSymbol(const std::string& name) const;
    template<class Function>
    Function& function(const std::string& name) const
    {
        if (!isOpen()) {
            throw std::runtime_error("FMI 3 binary is not open");
        }
        return library->get<Function>(name);
    }
    template<class Function>
    Function* requireFunction(const char* name) const
    {
        try {
            return &function<Function>(name);
        }
        catch (const boost::dll::fs::system_error& error) {
            throw std::runtime_error(std::string("Missing required FMI 3 symbol ") + name + ": " +
                                     error.what());
        }
    }
    template<class Function>
    Function* optionalFunction(const char* name) const
    {
        return hasSymbol(name) ? &function<Function>(name) : nullptr;
    }
    const std::string& version() const { return loadedVersion; }
    const std::string& error() const { return lastError; }
    static std::string nativePlatformTuple();

  private:
    std::unique_ptr<boost::dll::shared_library> library;
    std::string loadedVersion;
    std::string lastError;
};

}  // namespace fmi3
