##############################################################################
#Copyright (C) 2017-2026, Battelle Memorial Institute
#All rights reserved.

# This software was co-developed by Pacific Northwest National Laboratory, operated by the Battelle
# Memorial Institute; the National Renewable Energy Laboratory, operated by the Alliance for
# Sustainable Energy, LLC; and the Lawrence Livermore National Laboratory, operated by Lawrence
# Livermore National Security, LLC.
# ##################################################################################################

# -----------------------------------------------------------------------------
# fmi tests
# -----------------------------------------------------------------------------

set(fmi_test_sources
    fmiTests.cpp
    wrapperTests.cpp
    fmi3Tests.cpp
    fmiStateTests.cpp
    modelExchangeTests.cpp
    BouncingBallFMITests.cpp
    ResourceFMITests.cpp
    fmiFailureTests.cpp
    FeedThroughFMITests.cpp
    VanDerPolFMITests.cpp
)

if(WIN32)
    set(platform_fmi_tests WindowsTest1.cpp)
else()

endif()

add_executable(fmi-tests ${fmi_test_sources})
add_library(fmi3_incomplete_binary SHARED fmi3IncompleteBinary.cpp)
add_library(fmi2_minimal_binary SHARED fmi2MinimalBinary.cpp)
add_library(fmi3_me_test_binary SHARED fmi3ModelExchangeTestBinary.cpp)
target_include_directories(
    fmi3_me_test_binary PRIVATE "${PROJECT_SOURCE_DIR}/ThirdParty/reference/include"
)
add_dependencies(fmi-tests fmi3_incomplete_binary)
add_dependencies(fmi-tests fmi2_minimal_binary)
add_dependencies(fmi-tests fmi3_me_test_binary)
target_compile_definitions(
    fmi-tests PRIVATE FMI3_ME_TEST_BINARY="$<TARGET_FILE:fmi3_me_test_binary>"
)
target_compile_definitions(
    fmi-tests PRIVATE -DFMI3_INCOMPLETE_BINARY=\"$<TARGET_FILE:fmi3_incomplete_binary>\"
                      -DFMI2_MINIMAL_BINARY=\"$<TARGET_FILE:fmi2_minimal_binary>\"
)

set_target_properties(fmi-tests PROPERTIES FOLDER tests)

target_link_libraries(fmi-tests PRIVATE helics_fmi_test_base)

target_link_libraries(fmi-tests PUBLIC fmiLibrary)

add_test(NAME fmi-tests COMMAND fmi-tests --log_level=test_suite --report_level=short)
set_tests_properties(fmi-tests PROPERTIES LABELS "Continuous;Daily")

target_compile_definitions(
    fmi-tests PRIVATE -DHELICS_BIN_LOC=\"${CMAKE_BINARY_DIR}/src/helics-fmi/\"
)
