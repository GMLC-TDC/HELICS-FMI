/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

// Symbol-only fixture. These functions are never invoked.
#ifdef _WIN32
#    define EXPORT __declspec(dllexport)
#else
#    define EXPORT __attribute__((visibility("default")))
#endif
#define STUB(name)                                                                                 \
    extern "C" EXPORT void name() {}
STUB(fmi2SetDebugLogging)
STUB(fmi2FreeInstance)
STUB(fmi2SetupExperiment)
STUB(fmi2EnterInitializationMode)
STUB(fmi2ExitInitializationMode)
STUB(fmi2Terminate)
STUB(fmi2Reset)
STUB(fmi2GetReal)
STUB(fmi2GetInteger)
STUB(fmi2GetBoolean)
STUB(fmi2GetString)
STUB(fmi2SetReal)
STUB(fmi2SetInteger)
STUB(fmi2SetBoolean)
STUB(fmi2SetString)
