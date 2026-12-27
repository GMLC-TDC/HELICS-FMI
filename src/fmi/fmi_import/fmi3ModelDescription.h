/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#pragma once

#include "fmiUnits.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fmi3 {

enum class InterfaceType { modelExchange, coSimulation, scheduledExecution };

struct InterfaceInfo {
    std::string modelIdentifier;
    // Preserve capability attributes for version-specific interpretation.
    std::map<std::string, std::string> attributes;
};

struct Dimension {
    std::optional<std::uint64_t> start;
    std::optional<std::uint32_t> valueReference;
};

struct Variable {
    std::string name;
    std::string type;
    std::uint32_t valueReference{};
    std::string causality;
    std::string variability;
    std::string declaredType;
    std::string unit;
    std::optional<std::string> start;
    std::optional<std::uint32_t> derivative;
    std::vector<Dimension> dimensions;
    FmiUnitMapping units;
};

struct StructureEntry {
    std::string type;
    std::uint32_t valueReference{};
    // An omitted dependencies attribute differs from an explicitly empty one.
    std::optional<std::vector<std::uint32_t>> dependencies;
    std::string dependenciesKind;
};

/** FMI 3 metadata used by future import and execution paths.
 * This is not an XML schema validator and does not imply execution support. */
class ModelDescription {
  public:
    bool load(const std::filesystem::path& file);
    const std::string& error() const { return lastError; }
    const InterfaceInfo* interfaceInfo(InterfaceType type) const;
    const Variable* findVariable(const std::string& name) const;
    [[nodiscard]] FmiUnitMapping timeMapping() const;

    std::string modelName;
    std::string instantiationToken;
    std::map<InterfaceType, InterfaceInfo> interfaces;
    std::vector<Variable> variables;
    std::vector<StructureEntry> structure;

  private:
    std::string lastError;
};

}  // namespace fmi3
