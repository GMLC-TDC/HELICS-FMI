/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC.  See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#pragma once

#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

/** Owns a separate extraction directory for each test invocation. */
class TemporaryFmuDirectory {
  public:
    TemporaryFmuDirectory()
    {
        const auto base = std::filesystem::temp_directory_path();
        std::random_device random;
        for (int attempt = 0; attempt < 32; ++attempt) {
            auto candidate = base / ("helics-fmi-test-" + std::to_string(random()));
            if (std::filesystem::create_directory(candidate)) {
                directory = std::move(candidate);
                return;
            }
        }
        throw std::runtime_error("Unable to create a temporary FMU directory");
    }

    ~TemporaryFmuDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
        if (error) {
            std::cerr << "Unable to remove temporary FMU directory " << directory << ": "
                      << error.message() << '\n';
        }
    }

    TemporaryFmuDirectory(const TemporaryFmuDirectory&) = delete;
    TemporaryFmuDirectory& operator=(const TemporaryFmuDirectory&) = delete;

    const std::filesystem::path& path() const { return directory; }

  private:
    std::filesystem::path directory;
};
