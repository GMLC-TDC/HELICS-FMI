/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC;
 * Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights
 * reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#include "solvers/ModelExchangeIntegrator.h"

#include "gtest/gtest.h"
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
TEST(ModelExchangeIntegratorTests, TimeEventsRunExactlyAtTheGrant)
{
    const double start = 1e9;
    const double eventTime = start + 0.0001;
    double time = start;
    std::vector<double> points;
    int events = 0;
    griddyn::ExchangeCallbacks callbacks;
    callbacks.setPoint = [&](double value, std::span<const double>) {
        time = value;
        points.push_back(value);
    };
    callbacks.handleEvent = [&](const auto&) {
        EXPECT_DOUBLE_EQ(time, eventTime);
        ++events;
        griddyn::ExchangeEvent result;
        if (events == 1) {
            result.nextTime = eventTime;
        }
        return result;
    };
    griddyn::ModelExchangeIntegrator solver(std::move(callbacks));
    solver.initialize(start, eventTime);
    ASSERT_TRUE(solver.advance(eventTime));
    EXPECT_EQ(points, (std::vector<double>{eventTime}));
    EXPECT_EQ(events, 2);
}

TEST(ModelExchangeIntegratorTests, NotifiesFmUsThatRequireCompletedSteps)
{
    double time = 0.0;
    double state = 0.0;
    int steps = 0;
    int events = 0;
    griddyn::ExchangeCallbacks callbacks;
    callbacks.states = 1;
    callbacks.setPoint = [&](double value, std::span<const double> states) {
        time = value;
        state = states.front();
    };
    callbacks.getStates = [&](std::span<double> states) { states.front() = state; };
    callbacks.derivatives = [](std::span<double> derivative) { derivative.front() = 1.0; };
    callbacks.completedStep = [&]() {
        ++steps;
        return griddyn::ExchangeEvent{.enterEvent = steps == 1,
                                      .terminate = false,
                                      .nextTime = std::nullopt};
    };
    callbacks.handleEvent = [&](const auto&) {
        ++events;
        EXPECT_GT(time, 0.0);
        EXPECT_LT(time, 1.0);
        state += 2.0;
        return griddyn::ExchangeEvent{};
    };
    griddyn::ModelExchangeIntegrator solver(std::move(callbacks));
    solver.initialize(0.0, std::nullopt);
    ASSERT_TRUE(solver.advance(1.0));
    EXPECT_GT(steps, 1);
    EXPECT_EQ(events, 1);
    EXPECT_DOUBLE_EQ(time, 1.0);
    EXPECT_NEAR(state, 3.0, 1e-8);
}

TEST(ModelExchangeIntegratorTests, LocatesMultipleRootsAndScheduledEvents)
{
    double time = 0.0;
    double state = 0.0;
    std::vector<double> events;
    griddyn::ExchangeCallbacks callbacks;
    callbacks.states = 1;
    callbacks.indicators = 2;
    callbacks.setPoint = [&](double value, std::span<const double> states) {
        time = value;
        state = states[0];
    };
    callbacks.getStates = [&](std::span<double> states) { states[0] = state; };
    callbacks.derivatives = [](std::span<double> derivatives) { derivatives[0] = 1.0; };
    callbacks.eventIndicators = [&](std::span<double> indicators) {
        indicators[0] = time - 0.375;
        indicators[1] = time - 0.75;
    };
    callbacks.handleEvent = [&](const auto&) {
        events.push_back(time);
        state += 1.0;
        griddyn::ExchangeEvent event;
        if (time < 0.5) {
            event.nextTime = 0.5;
        }
        return event;
    };
    griddyn::ModelExchangeIntegrator solver(std::move(callbacks));
    solver.initialize(0.0, 0.5);
    ASSERT_TRUE(solver.advance(1.0));
    ASSERT_EQ(events.size(), 3U);
    EXPECT_NEAR(events[0], 0.375, 1e-10);
    EXPECT_NEAR(events[1], 0.5, 1e-10);
    EXPECT_NEAR(events[2], 0.75, 1e-10);
    EXPECT_NEAR(state, 4.0, 1e-8);
}

TEST(ModelExchangeIntegratorTests, RejectsInvalidAndNonconvergingTimeEvents)
{
    griddyn::ExchangeCallbacks callbacks;
    callbacks.setPoint = [](double, std::span<const double>) {};
    callbacks.handleEvent = [](const auto&) {
        griddyn::ExchangeEvent event;
        event.nextTime = 0.0;
        return event;
    };
    griddyn::ModelExchangeIntegrator solver(std::move(callbacks));
    solver.initialize(0.0, 0.0);
    EXPECT_THROW(solver.advance(1.0), std::runtime_error);

    griddyn::ExchangeCallbacks invalid;
    invalid.setPoint = [](double, std::span<const double>) {};
    invalid.handleEvent = [](const auto&) { return griddyn::ExchangeEvent{}; };
    griddyn::ModelExchangeIntegrator past(std::move(invalid));
    past.initialize(1.0, 0.5);
    EXPECT_THROW(past.advance(2.0), std::runtime_error);
    EXPECT_THROW(past.advance(0.0), std::invalid_argument);
}

TEST(ModelExchangeIntegratorTests, PropagatesCallbackFailureAndTermination)
{
    double state = 1.0;
    griddyn::ExchangeCallbacks callbacks;
    callbacks.states = 1;
    callbacks.setPoint = [&](double, std::span<const double> values) { state = values[0]; };
    callbacks.getStates = [&](std::span<double> values) { values[0] = state; };
    callbacks.derivatives = [](std::span<double>) {
        throw std::runtime_error("derivative failed");
    };
    callbacks.handleEvent = [](const auto&) { return griddyn::ExchangeEvent{}; };
    griddyn::ModelExchangeIntegrator failing(std::move(callbacks));
    failing.initialize(0.0, std::nullopt);
    EXPECT_THROW(failing.advance(1.0), std::runtime_error);

    griddyn::ExchangeCallbacks stopping;
    stopping.setPoint = [](double, std::span<const double>) {};
    stopping.handleEvent = [](const auto&) {
        griddyn::ExchangeEvent event;
        event.terminate = true;
        return event;
    };
    griddyn::ModelExchangeIntegrator terminated(std::move(stopping));
    terminated.initialize(0.0, 0.5);
    EXPECT_FALSE(terminated.advance(1.0));
}

}  // namespace
