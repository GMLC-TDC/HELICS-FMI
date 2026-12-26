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

}  // namespace
