/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#include "ModelExchangeIntegrator.h"

#include "sundials/sundials_linearsolver.h"
#include "sundials/sundials_matrix.h"
#include "sundials/sundials_nvector.h"
#include "sundials/sundials_types.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cvode/cvode.h>
#include <cvode/cvode_ls.h>
#include <exception>
#include <functional>
#include <limits>
#include <memory>
#include <nvector/nvector_serial.h>
#include <optional>
#include <stdexcept>
#include <string>
#include <sundials/sundials_context.h>
#include <sunlinsol/sunlinsol_dense.h>
#include <sunmatrix/sunmatrix_dense.h>
#include <utility>

namespace griddyn {
namespace {
    void checkResult(int result, const char* operation)
    {
        if (result < 0) {
            throw std::runtime_error(std::string(operation) + " failed with code " +
                                     std::to_string(result));
        }
    }

    constexpr long maxSteps = 1000000;
    constexpr int maxEventsAtSameTime = 1000;
}  // namespace

struct ModelExchangeIntegrator::Impl {
    explicit Impl(ExchangeCallbacks functions): callbacks(std::move(functions)) {}
    ~Impl()
    {
        if (memory != nullptr) {
            CVodeFree(&memory);
        }
        if (linear != nullptr) {
            SUNLinSolFree(linear);
        }
        if (matrix != nullptr) {
            SUNMatDestroy(matrix);
        }
        if (vector != nullptr) {
            N_VDestroy(vector);
        }
        if (context != nullptr) {
            SUNContext_Free(&context);
        }
    }

    static int rhs(sunrealtype time, N_Vector state, N_Vector derivative, void* data) noexcept
    {
        auto& self = *static_cast<Impl*>(data);
        try {
            self.callbacks.setPoint(time, {N_VGetArrayPointer(state), self.callbacks.states});
            if (self.callbacks.states == 0) {
                N_VConst(0.0, derivative);
            } else {
                self.callbacks.derivatives({N_VGetArrayPointer(derivative), self.callbacks.states});
            }
            return 0;
        }
        catch (...) {
            self.failure = std::current_exception();
            return -1;
        }
    }

    static int roots(sunrealtype time, N_Vector state, sunrealtype* values, void* data) noexcept
    {
        auto& self = *static_cast<Impl*>(data);
        try {
            self.callbacks.setPoint(time, {N_VGetArrayPointer(state), self.callbacks.states});
            self.callbacks.eventIndicators({values, self.callbacks.indicators});
            return 0;
        }
        catch (...) {
            self.failure = std::current_exception();
            return -1;
        }
    }

    void reinitialize() const
    {
        if (memory == nullptr) {
            return;
        }
        if (callbacks.states == 0) {
            N_VConst(0.0, vector);
        } else {
            callbacks.getStates({N_VGetArrayPointer(vector), callbacks.states});
        }
        checkResult(CVodeReInit(memory, current, vector), "CVodeReInit");
    }

    bool event(const std::function<void()>& inputs = {})
    {
        const auto result = callbacks.handleEvent(inputs);
        nextEvent = result.nextTime;
        if (result.terminate) {
            return false;
        }
        reinitialize();
        return true;
    }

    ExchangeCallbacks callbacks;
    SUNContext context{nullptr};
    N_Vector vector{nullptr};
    SUNMatrix matrix{nullptr};
    SUNLinearSolver linear{nullptr};
    void* memory{nullptr};
    std::exception_ptr failure;
    std::optional<double> nextEvent;
    double current{};
    bool initialized{false};
};

ModelExchangeIntegrator::ModelExchangeIntegrator(ExchangeCallbacks callbacks):
    impl(std::make_unique<Impl>(std::move(callbacks)))
{
    const auto& cb = impl->callbacks;
    if (!cb.setPoint || !cb.handleEvent || (cb.states > 0 && (!cb.getStates || !cb.derivatives)) ||
        (cb.indicators > 0 && !cb.eventIndicators) ||
        cb.states > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
        cb.indicators > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        throw std::invalid_argument("Invalid model exchange callbacks or dimensions");
    }
}

ModelExchangeIntegrator::~ModelExchangeIntegrator() = default;

void ModelExchangeIntegrator::initialize(double time, std::optional<double> nextEvent)
{
    auto& self = *impl;
    if (self.initialized || !std::isfinite(time)) {
        throw std::invalid_argument("Invalid model exchange initialization");
    }
    self.current = time;
    self.nextEvent = nextEvent;
    if (self.callbacks.states == 0 && self.callbacks.indicators == 0 &&
        !self.callbacks.completedStep) {
        self.initialized = true;
        return;
    }
    checkResult(SUNContext_Create(SUN_COMM_NULL, &self.context), "SUNContext_Create");
    const auto size = static_cast<sunindextype>(std::max<std::size_t>(1, self.callbacks.states));
    self.vector = N_VNew_Serial(size, self.context);
    if (self.vector == nullptr) {
        throw std::runtime_error("Cannot allocate model exchange state vector");
    }
    if (self.callbacks.states == 0) {
        N_VConst(0.0, self.vector);
    } else {
        self.callbacks.getStates({N_VGetArrayPointer(self.vector), self.callbacks.states});
    }
    self.memory = CVodeCreate(CV_BDF, self.context);
    if (self.memory == nullptr) {
        throw std::runtime_error("Cannot create CVODE");
    }
    checkResult(CVodeInit(self.memory, Impl::rhs, time, self.vector), "CVodeInit");
    checkResult(CVodeSetUserData(self.memory, &self), "CVodeSetUserData");
    checkResult(CVodeSetMaxNumSteps(self.memory, maxSteps), "CVodeSetMaxNumSteps");
    checkResult(CVodeSStolerances(self.memory, 1e-8, 1e-10), "CVodeSStolerances");
    self.matrix = SUNDenseMatrix(size, size, self.context);
    if (self.matrix == nullptr) {
        throw std::runtime_error("Cannot allocate model exchange matrix");
    }
    self.linear = SUNLinSol_Dense(self.vector, self.matrix, self.context);
    if (self.linear == nullptr) {
        throw std::runtime_error("Cannot allocate model exchange linear solver");
    }
    checkResult(CVodeSetLinearSolver(self.memory, self.linear, self.matrix),
                "CVodeSetLinearSolver");
    if (self.callbacks.indicators > 0) {
        checkResult(CVodeRootInit(self.memory,
                                  static_cast<int>(self.callbacks.indicators),
                                  Impl::roots),
                    "CVodeRootInit");
    }
    self.initialized = true;
}

bool ModelExchangeIntegrator::advance(double target)
{
    auto& self = *impl;
    if (!self.initialized || !std::isfinite(target) || target < self.current) {
        throw std::invalid_argument("Invalid model exchange target time");
    }
    int eventsAtSameTime = 0;
    for (long step = 0; step < maxSteps; ++step) {
        if (self.nextEvent && (!std::isfinite(*self.nextEvent) || *self.nextEvent < self.current)) {
            throw std::runtime_error("Invalid FMI next event time");
        }
        if (self.nextEvent == self.current) {
            if (++eventsAtSameTime > maxEventsAtSameTime) {
                throw std::runtime_error("FMI time events did not converge");
            }
            if (!self.event()) {
                return false;
            }
            continue;
        }
        if (self.current == target) {
            return true;
        }
        eventsAtSameTime = 0;
        const double stop = self.nextEvent ? std::min(target, *self.nextEvent) : target;

        bool stateEvent = false;
        if (self.memory != nullptr) {
            checkResult(CVodeSetStopTime(self.memory, stop), "CVodeSetStopTime");
            sunrealtype reached{};
            const int task = self.callbacks.completedStep ? CV_ONE_STEP : CV_NORMAL;
            const int result = CVode(self.memory, stop, self.vector, &reached, task);
            if (self.failure) {
                std::rethrow_exception(self.failure);
            }
            checkResult(result, "CVode");
            self.current = reached;
            stateEvent = result == CV_ROOT_RETURN;
            self.callbacks.setPoint(reached,
                                    {N_VGetArrayPointer(self.vector), self.callbacks.states});
        } else {
            self.current = stop;
            self.callbacks.setPoint(stop, {});
        }
        const auto completed =
            self.callbacks.completedStep ? self.callbacks.completedStep() : ExchangeEvent{};
        if (completed.terminate) {
            return false;
        }
        // An event at the scheduled time is handled at its exact stop, even at the target.
        if (stateEvent || completed.enterEvent) {
            if (!self.event()) {
                return false;
            }
        }
    }
    throw std::runtime_error("Model exchange integration exceeded the step limit");
}

bool ModelExchangeIntegrator::inputEvent(const std::function<void()>& applyInputs)
{
    if (!impl->initialized) {
        throw std::logic_error("Model exchange integrator is not initialized");
    }
    return impl->event(applyInputs) && advance(impl->current);
}

}  // namespace griddyn
