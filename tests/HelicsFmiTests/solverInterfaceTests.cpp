/*
 * Copyright (c) 2026, Lawrence Livermore National Security
 * See the top-level NOTICE for additional details. All rights reserved.
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include "solvers/ModelExchangeIntegrator.h"
#include "solvers/SolvableObject.hpp"
#include "solvers/arkodeInterface.h"
#include "solvers/cvodeInterface.h"

#include "gtest/gtest.h"
#include <cmath>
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

class DecayModel: public griddyn::SolvableObject {
  public:
    int algebraicCalls = 0;

    solver_index_type jacobianSize(const griddyn::SolverMode&) const override { return 1; }

    void guessCurrentValue(double,
                           double state[],
                           double deriv[],
                           const griddyn::SolverMode&) override
    {
        state[0] = 1.0;
        deriv[0] = -10.0;
    }

    int residualFunction(double,
                         const double state[],
                         const double deriv[],
                         double resid[],
                         const griddyn::SolverMode&) noexcept override
    {
        resid[0] = -10.0 * state[0] - deriv[0];
        return 0;
    }

    int derivativeFunction(double,
                           const double state[],
                           double deriv[],
                           const griddyn::SolverMode&) noexcept override
    {
        deriv[0] = -10.0 * state[0];
        return 0;
    }

    int algUpdateFunction(double,
                          const double[],
                          double[],
                          const griddyn::SolverMode&,
                          double) noexcept override
    {
        return 0;
    }

    int jacobianFunction(double,
                         const double[],
                         const double[],
                         MatrixData<double>& matrix,
                         double,
                         const griddyn::SolverMode&) noexcept override
    {
        matrix.assign(0, 0, -10.0);
        return 0;
    }

    int rootFindingFunction(double,
                            const double state[],
                            const double[],
                            double roots[],
                            const griddyn::SolverMode&) noexcept override
    {
        roots[0] = state[0] - 0.5;
        return 0;
    }

    int dynAlgebraicSolve(double,
                          const double[],
                          const double[],
                          const griddyn::SolverMode&) noexcept override
    {
        ++algebraicCalls;
        return 0;
    }
};

template<class Solver>
class SundialsSolverTests: public ::testing::Test {};

using SolverTypes =
    ::testing::Types<griddyn::solvers::cvodeInterface, griddyn::solvers::arkodeInterface>;
TYPED_TEST_SUITE(SundialsSolverTests, SolverTypes);

TYPED_TEST(SundialsSolverTests, AdaptiveStepsAndReinitialization)
{
    DecayModel model;
    TypeParam solver(&model, griddyn::cDynDiffSolverMode);
    solver.set("step", 0.5);
    solver.set("maxiterations", 2000.0);
    EXPECT_EQ(solver.get("maxiterations"), 2000.0);
    solver.setMaxNonZeros(1);
    solver.allocate(1);
    solver.initialize(0.0);

    double time = 0.0;
    ASSERT_EQ(solver.solve(0.5, time, griddyn::SolverInterface::step_mode::single_step), 0);
    EXPECT_GT(time, 0.0);
    EXPECT_LT(time, 0.5);
    EXPECT_DOUBLE_EQ(solver.getSolverTime(), time);
    EXPECT_NEAR(solver.deriv_data()[0], -10.0 * solver.state_data()[0], 1e-5);

    ASSERT_EQ(solver.solve(0.5, time), 0);
    EXPECT_DOUBLE_EQ(time, 0.5);
    EXPECT_NEAR(solver.state_data()[0], std::exp(-5.0), 1e-6);
    EXPECT_NEAR(solver.deriv_data()[0], -10.0 * std::exp(-5.0), 1e-5);
    EXPECT_EQ(model.algebraicCalls, 0);

    solver.initialize(2.0);
    EXPECT_DOUBLE_EQ(solver.getSolverTime(), 2.0);
    ASSERT_EQ(solver.solve(2.1, time), 0);
    EXPECT_NEAR(solver.state_data()[0], std::exp(-1.0), 1e-6);
}

TYPED_TEST(SundialsSolverTests, RootReturnUsesActualSolverTime)
{
    DecayModel model;
    TypeParam solver(&model, griddyn::cDynDiffSolverMode);
    solver.setMaxNonZeros(1);
    solver.allocate(1, 1);
    solver.initialize(0.0);

    double time = 0.0;
    ASSERT_EQ(solver.solve(0.5, time), SOLVER_ROOT_FOUND);
    EXPECT_NEAR(time, std::log(2.0) / 10.0, 1e-6);
    EXPECT_DOUBLE_EQ(solver.getSolverTime(), time);
    solver.getRoots();
    ASSERT_EQ(solver.rootsfound.size(), 1U);
    EXPECT_EQ(solver.rootsfound[0], -1);
}

TEST(SundialsSolverOptions, CvodeBdfMethod)
{
    DecayModel model;
    griddyn::solvers::cvodeInterface solver(&model, griddyn::cDynDiffSolverMode);
    solver.setFlag("bdf", true);
    solver.set("initialstep", 0.01);
    solver.setMaxNonZeros(1);
    solver.allocate(1);
    solver.initialize(0.0);
    double time = 0.0;
    ASSERT_EQ(solver.solve(0.1, time), 0);
    EXPECT_NEAR(solver.state_data()[0], std::exp(-1.0), 1e-6);
    EXPECT_GT(solver.get("resevals"), 0.0);
    EXPECT_GT(solver.get("jac calls"), 0.0);
}

TEST(SundialsSolverOptions, ArkodeExplicitTable)
{
    DecayModel model;
    griddyn::solvers::arkodeInterface solver(&model, griddyn::cDynDiffSolverMode);
    solver.set("arkodetable", "ssp4");
    solver.set("compensatedsums", "off");
    EXPECT_THROW(solver.set("arkodetable", "invalid"), std::invalid_argument);
    solver.allocate(1);
    solver.initialize(0.0);
    double time = 0.0;
    ASSERT_EQ(solver.solve(0.1, time), 0);
    EXPECT_NEAR(solver.state_data()[0], std::exp(-1.0), 1e-6);
    EXPECT_GT(solver.get("resevals"), 0.0);
    EXPECT_NO_THROW(solver.logSolverStats(griddyn::solver_print_level::s_debug_print));
}
}  // namespace

TEST(SolverModeTests, PredefinedModesAndApproximationBits)
{
    using griddyn::ApproxKeyMask;
    static_assert(isLocal(griddyn::cLocalSolverMode));
    static_assert(isPowerFlow(griddyn::cPflowSolverMode));
    static_assert(isDAE(griddyn::cDaeSolverMode));
    static_assert(isAlgebraicOnly(griddyn::cDynAlgSolverMode));
    static_assert(isDifferentialOnly(griddyn::cDynDiffSolverMode));
    static_assert(griddyn::cEmptySolverMode.pairedOffsetIndex == kNullLocation);
    auto mode = griddyn::cDaeSolverMode;
    setDC(mode);
    setLinkApprox(mode, ApproxKeyMask::FAST_DECOUPLED);
    EXPECT_TRUE(isDC(mode));
    EXPECT_EQ(getLinkApprox(mode), indexVal(ApproxKeyMask::FAST_DECOUPLED));
}
