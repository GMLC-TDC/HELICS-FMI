/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#pragma once

#include "fmi3FunctionTypes.h"
#include "fmi3ValueAccess.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace fmi3 {

struct EventResult {
    bool terminate{false};
    bool enterEvent{false};
    bool statesChanged{false};
    bool nominalsChanged{false};
    std::optional<double> nextEventTime;
};

/** An FMI 3 model-exchange instance. The caller owns integration and event detection. */
class ModelExchange {
  public:
    using Logger = std::function<void(fmi3Status, std::string_view, std::string_view)>;
    ModelExchange(const std::filesystem::path& directory, const std::string& instanceName);
    ModelExchange(std::shared_ptr<const std::filesystem::path> directory,
                  const std::string& instanceName);
    ~ModelExchange();
    ModelExchange(const ModelExchange&) = delete;
    ModelExchange& operator=(const ModelExchange&) = delete;

    const ModelDescription& description() const { return model; }
    void setLogger(Logger callback);
    void enterInitialization(double start, double stop);
    EventResult exitInitialization();
    EventResult enterEventMode(const std::function<void()>& applyInputs = {});
    std::size_t stateCount() const { return states; }
    std::size_t indicatorCount() const { return indicators; }
    bool needsCompletedIntegratorStep() const;
    void setTime(double time);
    void setStates(std::span<const double> values);
    void getStates(std::span<double> values);
    void getDerivatives(std::span<double> values);
    void getEventIndicators(std::span<double> values);
    EventResult completedIntegratorStep();
    /** Validate the getter and, for an input binding, the setter before execution. */
    void validateVariable(const Variable& variable, bool needsSetter) const;
    Value get(const Variable& variable);
    void set(const Variable& variable, const Value& value);
    void setFromString(const std::string& name, const std::string& value);
    void terminate();

  private:
    enum class State { instantiated, initialization, event, continuous, terminated, error };
    void check(fmi3Status status, std::string_view operation);
    void requireContinuous() const;
    EventResult updateDiscreteStates();
    EventResult finishEventMode();
    static void logMessage(fmi3InstanceEnvironment environment,
                           fmi3Status status,
                           fmi3String category,
                           fmi3String message) noexcept;

    std::shared_ptr<const std::filesystem::path> extraction;
    ModelDescription model;
    Binary binary;
    struct Functions;
    std::unique_ptr<Functions> functions;
    fmi3Instance instance{nullptr};
    Logger logger;
    State state{State::instantiated};
    std::size_t states{};
    std::size_t indicators{};
};

}  // namespace fmi3
