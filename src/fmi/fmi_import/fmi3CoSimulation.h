/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#pragma once

#include "fmi3Binary.h"
#include "fmi3FunctionTypes.h"
#include "fmi3PlatformTypes.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace fmi3 {

using Value = std::variant<double, std::int64_t, bool, std::string>;

struct StepResult {
    double time{};
    bool terminateRequested{false};
};

/** An FMI 3 co-simulation instance. The extracted FMU must outlive this object. */
class CoSimulation {
  public:
    using Logger = std::function<void(fmi3Status, std::string_view, std::string_view)>;
    CoSimulation(const std::filesystem::path& directory, const std::string& instanceName);
    ~CoSimulation();
    CoSimulation(const CoSimulation&) = delete;
    CoSimulation& operator=(const CoSimulation&) = delete;

    const ModelDescription& description() const { return model; }
    void setLogger(Logger logger) { logCallback = std::move(logger); }
    void enterInitialization(double start, double stop);
    void exitInitialization();
    StepResult step(double current, double stepSize);
    Value get(const Variable& variable);
    void set(const Variable& variable, const Value& value);
    void setFromString(const std::string& name, const std::string& value);
    void terminate();
    static bool supportsVariable(const Variable& variable);

  private:
    enum class State { instantiated, initialization, step, terminated, error };
    void check(fmi3Status status, std::string_view operation);
    static void logMessage(fmi3InstanceEnvironment environment,
                           fmi3Status status,
                           fmi3String category,
                           fmi3String message) noexcept;
    static void intermediateUpdate(fmi3InstanceEnvironment environment,
                                   fmi3Float64 time,
                                   fmi3Boolean setRequested,
                                   fmi3Boolean getAllowed,
                                   fmi3Boolean stepFinished,
                                   fmi3Boolean canReturnEarly,
                                   fmi3Boolean* earlyReturnRequested,
                                   fmi3Float64* earlyReturnTime) noexcept;
    ModelDescription model;
    Binary binary;
    fmi3Instance instance{nullptr};
    Logger logCallback;
    State state{State::instantiated};
    bool variableStep{false};
    bool valuesSetInStep{false};
    std::optional<double> fixedStep;
    double currentTime{0.0};
};

}  // namespace fmi3
