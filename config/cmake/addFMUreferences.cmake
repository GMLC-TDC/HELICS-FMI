# ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
# Copyright (c) 2017-2023, Battelle Memorial Institute; Lawrence Livermore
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
