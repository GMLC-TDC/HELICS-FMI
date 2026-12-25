# ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
# Copyright (c) 2017-2026, Battelle Memorial Institute; Lawrence Livermore
# National Security, LLC; Alliance for Sustainable Energy, LLC.
# See the top-level NOTICE for additional details.
# All rights reserved.
#
# SPDX-License-Identifier: BSD-3-Clause
# ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

if(NOT HELICS_CURRENT_VERSION)
    set(HELICS_CURRENT_VERSION 3.7.1)
endif()

set(HELICS_DOWNLOAD_BASE
    "https://github.com/GMLC-TDC/HELICS/releases/download/v${HELICS_CURRENT_VERSION}/"
)

if(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND MSVC_VERSION GREATER_EQUAL 1930)
    set(HELICS_CPP_FILE
        "${HELICS_DOWNLOAD_BASE}Helics-${HELICS_CURRENT_VERSION}-msvc2022-win64.zip"
    )
    set(HELICS_CPP_SHA 789b8d1a46b64cb2f2a36bfce01984e97da96704479bddab2c98da3d82d48b46)
else()
    message(
        FATAL_ERROR
            "The HELICS C++ SDK download requires 64-bit MSVC 2022 or newer. Use HELICS_FMI_HELICS_SUBPROJECT on other platforms."
    )
endif()

include(FetchContent)

fetchcontent_declare(helicscpp URL ${HELICS_CPP_FILE} URL_HASH SHA256=${HELICS_CPP_SHA})

fetchcontent_makeavailable(helicscpp)
