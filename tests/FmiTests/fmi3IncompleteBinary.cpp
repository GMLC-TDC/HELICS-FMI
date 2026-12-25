/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#ifdef _WIN32
#    define TEST_EXPORT __declspec(dllexport)
#else
#    define TEST_EXPORT __attribute__((visibility("default")))
#endif

// Deliberately omit the FMI 3 instantiation and cleanup entry points.
extern "C" TEST_EXPORT const char* fmi3GetVersion()
{
    return "3.0";
}
