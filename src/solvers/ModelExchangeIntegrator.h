/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <span>

namespace griddyn {

struct ExchangeEvent {
    bool enterEvent{false};
    bool terminate{false};
    std::optional<double> nextTime;
};

/** Callbacks operate on a single initialized model-exchange instance. */
struct ExchangeCallbacks {
    std::size_t states{};
    std::size_t indicators{};
    std::function<void(double, std::span<const double>)> setPoint;
    std::function<void(std::span<double>)> getStates;
    std::function<void(std::span<double>)> derivatives;
    std::function<void(std::span<double>)> eventIndicators;
    // Supply this only when the FMU needs notification for every accepted step.
    std::function<ExchangeEvent()> completedStep;
    std::function<ExchangeEvent(const std::function<void()>&)> handleEvent;
};

/** CVODE integration with state, time, and completed-step event handling. */
class ModelExchangeIntegrator {
  public:
    explicit ModelExchangeIntegrator(ExchangeCallbacks callbacks);
    ~ModelExchangeIntegrator();
    ModelExchangeIntegrator(const ModelExchangeIntegrator&) = delete;
    ModelExchangeIntegrator& operator=(const ModelExchangeIntegrator&) = delete;

    void initialize(double time, std::optional<double> nextEvent);
    /** Returns false if the FMU requests termination. */
    bool advance(double target);
    /** Reinitialize after inputs change at the current communication point. */
    bool inputEvent(const std::function<void()>& applyInputs);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}  // namespace griddyn
