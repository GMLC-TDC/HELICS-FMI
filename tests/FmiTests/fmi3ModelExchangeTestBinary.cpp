/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
// A controllable FMI 3 ME binary for lifecycle and error-path tests.
#include "fmi3FunctionTypes.h"
#include "fmi3PlatformTypes.h"

#include <cstddef>
#include <cstring>

#ifdef _WIN32
#    define TEST_EXPORT __declspec(dllexport)
#else
#    define TEST_EXPORT __attribute__((visibility("default")))
#endif

namespace {
struct Instance {
    const char* mode{};
    fmi3InstanceEnvironment environment{};
    fmi3LogMessageCallback logger{};
    int updates{};
    double state{1.0};
};

int liveInstances{};
int terminations{};
int coSimulationInstantiations{};

bool isMode(const Instance* instance, const char* mode)
{
    return std::strcmp(instance->mode, mode) == 0;
}
}  // namespace

extern "C" {
TEST_EXPORT const char* fmi3GetVersion()
{
    return "3.0";
}

TEST_EXPORT int testFmi3LiveInstances()
{
    return liveInstances;
}

TEST_EXPORT int testFmi3Terminations()
{
    return terminations;
}

TEST_EXPORT int testFmi3CoSimulationInstantiations()
{
    return coSimulationInstantiations;
}

// The fixture intentionally omits fmi3DoStep.
TEST_EXPORT fmi3Instance fmi3InstantiateCoSimulation(fmi3String,
                                                     fmi3String,
                                                     fmi3String,
                                                     fmi3Boolean,
                                                     fmi3Boolean,
                                                     fmi3Boolean,
                                                     fmi3Boolean,
                                                     const fmi3ValueReference[],
                                                     std::size_t,
                                                     fmi3InstanceEnvironment,
                                                     fmi3LogMessageCallback,
                                                     fmi3IntermediateUpdateCallback)
{
    ++coSimulationInstantiations;
    return nullptr;
}

// The fixture provides this getter without the corresponding setter.
TEST_EXPORT fmi3Status fmi3GetFloat64(fmi3Instance,
                                      const fmi3ValueReference[],
                                      std::size_t,
                                      fmi3Float64[],
                                      std::size_t)
{
    return fmi3Error;
}

TEST_EXPORT fmi3Instance fmi3InstantiateModelExchange([[maybe_unused]] fmi3String instanceName,
                                                      fmi3String token,
                                                      [[maybe_unused]] fmi3String resourcePath,
                                                      [[maybe_unused]] fmi3Boolean visible,
                                                      [[maybe_unused]] fmi3Boolean loggingOn,
                                                      fmi3InstanceEnvironment environment,
                                                      fmi3LogMessageCallback logger)
{
    if (std::strcmp(token, "fail-instantiate") == 0) {
        return nullptr;
    }
    // The token is owned by the importer for the lifetime of the instance.
    ++liveInstances;
    return new Instance{.mode = token, .environment = environment, .logger = logger};
}

TEST_EXPORT void fmi3FreeInstance(fmi3Instance instance)
{
    delete static_cast<Instance*>(instance);
    --liveInstances;
}

TEST_EXPORT fmi3Status fmi3EnterInitializationMode(fmi3Instance instance,
                                                   [[maybe_unused]] fmi3Boolean toleranceDefined,
                                                   [[maybe_unused]] fmi3Float64 tolerance,
                                                   [[maybe_unused]] fmi3Float64 startTime,
                                                   [[maybe_unused]] fmi3Boolean stopDefined,
                                                   [[maybe_unused]] fmi3Float64 stopTime)
{
    auto* model = static_cast<Instance*>(instance);
    if (model->logger != nullptr) {
        model->logger(model->environment, fmi3Warning, "fixture", "initializing");
    }
    if (isMode(model, "fail-initialization")) {
        return fmi3Error;
    }
    return isMode(model, "warning") ? fmi3Warning : fmi3OK;
}

TEST_EXPORT fmi3Status fmi3ExitInitializationMode([[maybe_unused]] fmi3Instance instance)
{
    return fmi3OK;
}

TEST_EXPORT fmi3Status fmi3EnterEventMode(fmi3Instance instance)
{
    static_cast<Instance*>(instance)->updates = 0;
    return fmi3OK;
}

TEST_EXPORT fmi3Status fmi3UpdateDiscreteStates(fmi3Instance instance,
                                                fmi3Boolean* needUpdate,
                                                fmi3Boolean* terminate,
                                                fmi3Boolean* nominalsChanged,
                                                fmi3Boolean* statesChanged,
                                                fmi3Boolean* nextDefined,
                                                fmi3Float64* nextTime)
{
    auto* model = static_cast<Instance*>(instance);
    ++model->updates;
    const bool first = model->updates == 1;
    *needUpdate = isMode(model, "nonconverging") || first;
    *terminate = isMode(model, "terminate-init");
    *nominalsChanged = first;
    *statesChanged = first;
    *nextDefined = !first;
    *nextTime = 0.5;
    return fmi3OK;
}

TEST_EXPORT fmi3Status fmi3EnterContinuousTimeMode([[maybe_unused]] fmi3Instance instance)
{
    return fmi3OK;
}

TEST_EXPORT fmi3Status fmi3GetNumberOfContinuousStates([[maybe_unused]] fmi3Instance instance,
                                                       std::size_t* count)
{
    *count = 1;
    return fmi3OK;
}

TEST_EXPORT fmi3Status fmi3GetNumberOfEventIndicators([[maybe_unused]] fmi3Instance instance,
                                                      std::size_t* count)
{
    *count = 1;
    return fmi3OK;
}

TEST_EXPORT fmi3Status fmi3SetTime([[maybe_unused]] fmi3Instance instance,
                                   [[maybe_unused]] fmi3Float64 time)
{
    return fmi3OK;
}

TEST_EXPORT fmi3Status fmi3SetContinuousStates(fmi3Instance instance,
                                               const fmi3Float64* states,
                                               std::size_t count)
{
    if (count != 1) {
        return fmi3Error;
    }
    static_cast<Instance*>(instance)->state = states[0];
    return fmi3OK;
}

TEST_EXPORT fmi3Status fmi3GetContinuousStates(fmi3Instance instance,
                                               fmi3Float64* states,
                                               std::size_t count)
{
    if (count != 1) {
        return fmi3Error;
    }
    states[0] = static_cast<Instance*>(instance)->state;
    return fmi3OK;
}

TEST_EXPORT fmi3Status fmi3GetContinuousStateDerivatives(fmi3Instance instance,
                                                         fmi3Float64* derivatives,
                                                         std::size_t count)
{
    if (count != 1 || isMode(static_cast<Instance*>(instance), "fail-derivative")) {
        return fmi3Error;
    }
    derivatives[0] = -static_cast<Instance*>(instance)->state;
    return fmi3OK;
}

TEST_EXPORT fmi3Status fmi3GetEventIndicators(fmi3Instance instance,
                                              fmi3Float64* indicators,
                                              std::size_t count)
{
    if (count != 1) {
        return fmi3Error;
    }
    indicators[0] = static_cast<Instance*>(instance)->state;
    return fmi3OK;
}

TEST_EXPORT fmi3Status fmi3CompletedIntegratorStep(fmi3Instance instance,
                                                   [[maybe_unused]] fmi3Boolean noSetPrior,
                                                   fmi3Boolean* enterEvent,
                                                   fmi3Boolean* terminate)
{
    *enterEvent = fmi3True;
    *terminate = isMode(static_cast<Instance*>(instance), "terminate-step");
    return fmi3OK;
}

TEST_EXPORT fmi3Status fmi3Terminate([[maybe_unused]] fmi3Instance instance)
{
    ++terminations;
    return fmi3OK;
}
}  // extern "C"
