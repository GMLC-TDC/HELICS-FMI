/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "fmi3ModelDescription.h"

#include "fmiUnits.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <pugixml.hpp>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fmi3 {
namespace {
    template<class T>
    bool parseUnsigned(const char* text, T& value)
    {
        const std::string_view input{text};
        if (input.empty()) {
            return false;
        }
        const auto result = std::from_chars(input.data(), input.data() + input.size(), value);
        return result.ec == std::errc{} && result.ptr == input.data() + input.size();
    }

    bool knownType(std::string_view type)
    {
        static constexpr std::string_view types[]{"Float32",
                                                  "Float64",
                                                  "Int8",
                                                  "UInt8",
                                                  "Int16",
                                                  "UInt16",
                                                  "Int32",
                                                  "UInt32",
                                                  "Int64",
                                                  "UInt64",
                                                  "Boolean",
                                                  "String",
                                                  "Binary",
                                                  "Enumeration",
                                                  "Clock"};
        return std::ranges::find(types, type) != std::end(types);
    }

    std::vector<FmiUnit> loadUnits(const pugi::xml_node& root)
    {
        std::vector<FmiUnit> definitions;
        constexpr double invalid = std::numeric_limits<double>::quiet_NaN();
        for (const auto& node : root.child("UnitDefinitions").children("Unit")) {
            FmiUnit unit;
            unit.name = node.attribute("name").value();
            if (const auto base = node.child("BaseUnit")) {
                unit.hasBaseUnit = true;
                for (const auto& attr : base.attributes()) {
                    const std::string_view name = attr.name();
                    if (name == "factor") {
                        unit.factor = attr.as_double(invalid);
                    } else if (name == "offset") {
                        unit.offset = attr.as_double(invalid);
                    } else {
                        unit.baseUnits.emplace_back(name, attr.as_double(invalid));
                    }
                }
                unit.buildBaseUnit();
            }
            definitions.push_back(std::move(unit));
        }
        return definitions;
    }
}  // namespace

bool ModelDescription::load(const std::filesystem::path& file)
{
    *this = ModelDescription{};
    const auto fail = [this](std::string message) {
        // Leave no partial metadata available after a failed load.
        *this = ModelDescription{};
        lastError = std::move(message);
        return false;
    };
    pugi::xml_document document;
    const auto result = document.load_file(file.c_str());
    if (!result) {
        return fail(std::string("Cannot read model description: ") + result.description());
    }
    const auto root = document.document_element();
    if (std::string_view(root.name()) != "fmiModelDescription" ||
        std::string_view(root.attribute("fmiVersion").value()) != "3.0") {
        return fail("Expected an FMI 3.0 model description");
    }
    modelName = root.attribute("modelName").value();
    instantiationToken = root.attribute("instantiationToken").value();
    if (modelName.empty() || instantiationToken.empty()) {
        return fail("Missing modelName or instantiationToken");
    }
    for (const auto& [name, type] :
         {std::pair{"ModelExchange", InterfaceType::modelExchange},
          std::pair{"CoSimulation", InterfaceType::coSimulation},
          std::pair{"ScheduledExecution", InterfaceType::scheduledExecution}}) {
        const auto node = root.child(name);
        if (!node) {
            continue;
        }
        InterfaceInfo info;
        info.modelIdentifier = node.attribute("modelIdentifier").value();
        if (info.modelIdentifier.empty()) {
            return fail(std::string("Missing modelIdentifier for ") + name);
        }
        for (const auto& attribute : node.attributes()) {
            info.attributes.emplace(attribute.name(), attribute.value());
        }
        interfaces.emplace(type, std::move(info));
    }
    if (interfaces.empty()) {
        return fail("No FMI interface declared");
    }
    const auto modelVariables = root.child("ModelVariables");
    if (!modelVariables) {
        return fail("Missing ModelVariables");
    }
    std::vector<FmiUnit> definitions;
    try {
        definitions = loadUnits(root);
    }
    catch (const std::invalid_argument& error) {
        return fail(error.what());
    }
    std::map<std::string_view, pugi::xml_node> types;
    for (const auto& type : root.child("TypeDefinitions").children()) {
        types.emplace(type.attribute("name").value(), type);
    }
    std::unordered_set<std::string> names;
    for (const auto& node : modelVariables.children()) {
        Variable var;
        var.type = node.name();
        var.name = node.attribute("name").value();
        if (!knownType(var.type) || var.name.empty() || !names.insert(var.name).second ||
            !parseUnsigned(node.attribute("valueReference").value(), var.valueReference)) {
            return fail("Invalid FMI 3 variable type, name, or valueReference");
        }
        var.causality = node.attribute("causality").value();
        var.variability = node.attribute("variability").value();
        var.declaredType = node.attribute("declaredType").value();
        var.unit = node.attribute("unit").value();
        if (var.type == "Float32" || var.type == "Float64") {
            const auto type = types.find(var.declaredType);
            const auto declared = type == types.end() ? pugi::xml_node{} : type->second;
            const auto relative = node.attribute("relativeQuantity");
            const auto effectiveUnit =
                var.unit.empty() ? declared.attribute("unit").value() : var.unit;
            var.units = resolveFmiUnit(effectiveUnit,
                                       relative ? relative.as_bool() :
                                                  declared.attribute("relativeQuantity").as_bool(),
                                       definitions);
        }
        if (const auto start = node.attribute("start"); !start.empty()) {
            var.start = start.value();
        }
        if (const auto derivative = node.attribute("derivative"); !derivative.empty()) {
            std::uint32_t value{};
            if (!parseUnsigned(derivative.value(), value)) {
                return fail("Invalid derivative valueReference for " + var.name);
            }
            var.derivative = value;
        }
        for (const auto& dim : node.children("Dimension")) {
            Dimension dimension;
            const auto start = dim.attribute("start");
            const auto reference = dim.attribute("valueReference");
            if (static_cast<bool>(start) == static_cast<bool>(reference)) {
                return fail("Dimension must specify exactly one start or valueReference");
            }
            if (!start.empty()) {
                std::uint64_t value{};
                if (!parseUnsigned(start.value(), value)) {
                    return fail("Invalid dimension start");
                }
                dimension.start = value;
            } else {
                std::uint32_t value{};
                if (!parseUnsigned(reference.value(), value)) {
                    return fail("Invalid dimension valueReference");
                }
                dimension.valueReference = value;
            }
            var.dimensions.push_back(dimension);
        }
        variables.push_back(std::move(var));
    }
    for (const auto& node : root.child("ModelStructure").children()) {
        StructureEntry entry;
        entry.type = node.name();
        if (!parseUnsigned(node.attribute("valueReference").value(), entry.valueReference)) {
            return fail("Invalid ModelStructure valueReference");
        }
        if (const auto dependencies = node.attribute("dependencies"); !dependencies.empty()) {
            entry.dependencies.emplace();
            std::istringstream values(dependencies.value());
            for (std::string token; values >> token;) {
                std::uint32_t value{};
                if (!parseUnsigned(token.c_str(), value)) {
                    return fail("Invalid ModelStructure dependency");
                }
                entry.dependencies->push_back(value);
            }
        }
        entry.dependenciesKind = node.attribute("dependenciesKind").value();
        structure.push_back(std::move(entry));
    }
    return true;
}

const InterfaceInfo* ModelDescription::interfaceInfo(InterfaceType type) const
{
    const auto found = interfaces.find(type);
    return found == interfaces.end() ? nullptr : &found->second;
}

const Variable* ModelDescription::findVariable(const std::string& name) const
{
    const auto found =
        std::ranges::find_if(variables, [&](const auto& var) { return var.name == name; });
    return found == variables.end() ? nullptr : &*found;
}

FmiUnitMapping ModelDescription::timeMapping() const
{
    const auto independent = std::ranges::find(variables, "independent", &Variable::causality);
    if (independent == variables.end() || independent->units.unit.empty()) {
        return {.unit = "s"};
    }
    const auto mapping = independent->units.inUnits("s");
    if (!std::isfinite(mapping.factor) || mapping.factor <= 0.0 || !std::isfinite(mapping.offset)) {
        throw std::invalid_argument("Invalid FMI 3 independent variable time conversion");
    }
    return mapping;
}
}  // namespace fmi3
