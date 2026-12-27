/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#pragma once

#include "units/units_decl.hpp"

#include <string>
#include <string_view>
#include <vector>

class FmiUnitDef {
  public:
    std::string name;
    double factor{1.0};
    double offset{0.0};
    FmiUnitDef() = default;
    FmiUnitDef(std::string_view unitName, double multiplier): name(unitName), factor(multiplier) {}
};

class FmiUnit: public FmiUnitDef {
  public:
    std::vector<FmiUnitDef> baseUnits;
    std::vector<FmiUnitDef> displayUnits;
    units::precise_unit unitValue;
    bool hasBaseUnit{false};
    void buildBaseUnit();
};

/** Linear or affine conversion from model values to interface values. */
struct FmiUnitMapping {
    std::string unit;
    double factor{1.0};
    double offset{0.0};
    bool relative{false};

    [[nodiscard]] double toInterface(double value) const { return (value * factor) + offset; }
    [[nodiscard]] double toModel(double value) const { return (value - offset) / factor; }
    [[nodiscard]] FmiUnitMapping inUnits(const std::string& target) const;
};

[[nodiscard]] FmiUnitMapping
    resolveFmiUnit(std::string_view name, bool relative, const std::vector<FmiUnit>& definitions);
