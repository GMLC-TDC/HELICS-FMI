# ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
# Copyright (c) 2017-2026, Battelle Memorial Institute; Lawrence Livermore
# National Security, LLC; Alliance for Sustainable Energy, LLC.
# See the top-level NOTICE for additional details.
# All rights reserved.
#
# SPDX-License-Identifier: BSD-3-Clause
# ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

set(CMAKE_SUPPRESS_DEVELOPER_WARNINGS 1 CACHE INTERNAL "")
# The importer and its reference tests currently exercise FMI 2.
set(FMI_VERSION 2 CACHE STRING "FMI version for reference FMU tests" FORCE)
# Reference-FMUs otherwise selects the host architecture on Windows, which produces win64 binaries
# even when the importer is built for Win32.
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4 AND NOT FMI_ARCHITECTURE)
    set(FMI_ARCHITECTURE x86 CACHE STRING "Reference FMU architecture" FORCE)
endif()
set(OLD_CMAKE_DEBUG_POSTFIX ${CMAKE_DEBUG_POSTFIX})
unset(CMAKE_DEBUG_POSTFIX)

add_subdirectory(
    ${PROJECT_SOURCE_DIR}/ThirdParty/reference ${CMAKE_CURRENT_BINARY_DIR}/fmus EXCLUDE_FROM_ALL
)

set(CMAKE_DEBUG_POSTFIX ${OLD_CMAKE_DEBUG_POSTFIX})

set_target_properties(
    BouncingBall
    Dahlquist
    Feedthrough
    Stair
    VanDerPol
    Resource
    PROPERTIES FOLDER "FMUs"
)

add_custom_target(helics_fmi_reference_fmus ALL)
add_dependencies(
    helics_fmi_reference_fmus
    BouncingBall
    Dahlquist
    Feedthrough
    Stair
    VanDerPol
    Resource
)
set_target_properties(helics_fmi_reference_fmus PROPERTIES FOLDER "FMUs")

# Reference-FMUs selects a single FMI version globally and reuses target names. Configure FMI 3 in a
# separate build tree so both versions can be tested together.
include(ExternalProject)
set(FMI3_REFERENCE_BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}/fmi3-reference")
set(fmi3_reference_c_flags "${CMAKE_C_FLAGS}")
if(MSVC)
    string(APPEND fmi3_reference_c_flags " /wd5287")
elseif(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    string(APPEND fmi3_reference_c_flags " -Wno-error=strict-prototypes")
    if(MINGW AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
        # The upstream Resource model contains MSVC pragmas and a legacy strncat bound.
        string(APPEND fmi3_reference_c_flags
               " -Wno-error=unknown-pragmas -Wno-error=unused-function -Wno-error=stringop-overflow"
        )
    endif()
endif()
set(fmi3_reference_args
    "-DFMI_VERSION:STRING=3"
    "-DFMI_TARGET:STRING=native"
    "-DCMAKE_C_COMPILER:FILEPATH=${CMAKE_C_COMPILER}"
    "-DCMAKE_CXX_COMPILER:FILEPATH=${CMAKE_CXX_COMPILER}"
    "-DCMAKE_C_FLAGS:STRING=${fmi3_reference_c_flags}"
    "-DCMAKE_SHARED_LINKER_FLAGS:STRING=${CMAKE_SHARED_LINKER_FLAGS}"
    "-DCMAKE_BUILD_TYPE:STRING=${CMAKE_BUILD_TYPE}"
    "-DCMAKE_MAKE_PROGRAM:FILEPATH=${CMAKE_MAKE_PROGRAM}"
    "-DFMI_ARCHITECTURE:STRING=${FMI_ARCHITECTURE}"
)
if(CMAKE_TOOLCHAIN_FILE)
    list(APPEND fmi3_reference_args "-DCMAKE_TOOLCHAIN_FILE:FILEPATH=${CMAKE_TOOLCHAIN_FILE}")
endif()
if(CMAKE_OSX_ARCHITECTURES)
    string(REPLACE ";" "|" fmi3_osx_architectures "${CMAKE_OSX_ARCHITECTURES}")
    list(APPEND fmi3_reference_args "-DCMAKE_OSX_ARCHITECTURES:STRING=${fmi3_osx_architectures}")
endif()
externalproject_add(
    helics_fmi_reference_fmus3
    SOURCE_DIR "${PROJECT_SOURCE_DIR}/ThirdParty/reference"
    BINARY_DIR "${FMI3_REFERENCE_BUILD_DIR}"
    DOWNLOAD_COMMAND ""
    UPDATE_COMMAND ""
    CMAKE_ARGS ${fmi3_reference_args}
    LIST_SEPARATOR "|"
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --config $<CONFIG> --target Feedthrough
                  BouncingBall Dahlquist Resource Stair VanDerPol
    BUILD_ALWAYS TRUE
    INSTALL_COMMAND ""
    TEST_COMMAND ""
)
set_target_properties(helics_fmi_reference_fmus3 PROPERTIES FOLDER "FMUs")

# The upstream FMI 2 state masks trigger C5287 with recent MSVC versions.
foreach(
    reference_fmu
    BouncingBall
    Dahlquist
    Feedthrough
    Stair
    VanDerPol
    Resource
)
    if(MSVC)
        target_compile_options(${reference_fmu} PRIVATE /wd5287)
    elseif(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
        # Reference-FMUs also contains legacy C declarations without prototypes.
        target_compile_options(${reference_fmu} PRIVATE -Wno-error=strict-prototypes)
        if(MINGW AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
            # Upstream uses MSVC pragmas and leaves a path helper unused on MinGW.
            target_compile_options(
                ${reference_fmu} PRIVATE -Wno-error=unknown-pragmas -Wno-error=unused-function
            )
        endif()
    endif()
endforeach()

if(WIN32)
    # The FMI 2 runtime uses PathCreateFromUrlA for resource URLs.
    foreach(
        reference_model
        BouncingBall
        Dahlquist
        Feedthrough
        Stair
        VanDerPol
        Resource
    )
        target_link_libraries(${reference_model} PRIVATE shlwapi)
    endforeach()
endif()
