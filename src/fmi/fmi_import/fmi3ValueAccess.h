/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#pragma once

#include "fmi3Binary.h"
#include "fmi3ModelDescription.h"
#include "fmi3PlatformTypes.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <variant>

namespace fmi3 {

using Value = std::variant<double, std::int64_t, bool, std::string>;

class StatusError: public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

bool supportsVariable(const Variable& variable);
Value getValue(const Binary& binary, fmi3Instance instance, const Variable& variable);
void setValue(const Binary& binary,
              fmi3Instance instance,
              const Variable& variable,
              const Value& value);
Value parseValue(const Variable& variable, const std::string& value);

}  // namespace fmi3
