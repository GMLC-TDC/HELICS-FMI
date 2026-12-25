/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC.  See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/

#include "helics/application_api/Federate.hpp"

#include "gtest/gtest.h"

namespace {
class HelicsTestEnvironment: public ::testing::Environment {
  public:
    void TearDown() override { helics::cleanupHelicsLibrary(); }
};
}  // namespace

int main(int argc, char* argv[])
{
    ::testing::InitGoogleTest(&argc, argv);
    ::testing::AddGlobalTestEnvironment(new HelicsTestEnvironment);
    return RUN_ALL_TESTS();
}
