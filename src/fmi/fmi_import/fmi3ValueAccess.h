/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#pragma once

#include "fmi3Binary.h"
#include "fmi3FunctionTypes.h"
#include "fmi3ModelDescription.h"
#include "fmi3PlatformTypes.h"

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <variant>

namespace fmi3 {

using Value = std::variant<double, std::int64_t, bool, std::string, std::uint64_t>;

class StatusError: public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

bool supportsVariable(const Variable& variable);

/** Scalar entry points cached for the lifetime of the loaded binary. */
class ScalarFunctions {
  public:
    explicit ScalarFunctions(const Binary& binary);
    void validate(const Variable& variable, bool needsSetter) const;
    Value get(fmi3Instance instance, const Variable& variable) const;
    void set(fmi3Instance instance, const Variable& variable, const Value& value) const;

  private:
    template<class T>
    struct Access {
        using Getter =
            fmi3Status(fmi3Instance, const fmi3ValueReference[], std::size_t, T[], std::size_t);
        using Setter = fmi3Status(fmi3Instance,
                                  const fmi3ValueReference[],
                                  std::size_t,
                                  const T[],
                                  std::size_t);

        Access(const Binary& binary, const char* getterName, const char* setterName);
        Getter* getter;
        Setter* setter;
        const char* getterName;
        const char* setterName;
    };

    template<class Operation>
    decltype(auto) dispatch(const Variable& variable, Operation operation) const;

    Access<fmi3Float32> float32;
    Access<fmi3Float64> float64;
    Access<fmi3Int8> int8;
    Access<fmi3UInt8> uint8;
    Access<fmi3Int16> int16;
    Access<fmi3UInt16> uint16;
    Access<fmi3Int32> int32;
    Access<fmi3UInt32> uint32;
    Access<fmi3Int64> int64;
    Access<fmi3UInt64> uint64;
    Access<fmi3Boolean> boolean;
    Access<fmi3String> string;
};

Value parseValue(const Variable& variable, const std::string& value);

}  // namespace fmi3
