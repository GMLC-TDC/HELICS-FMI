# ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
# Copyright (c) 2017-2026, Battelle Memorial Institute; Lawrence Livermore
# National Security, LLC; Alliance for Sustainable Energy, LLC.
# See the top-level NOTICE for additional details.
# All rights reserved.
#
# SPDX-License-Identifier: BSD-3-Clause
# ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

#
# This file is used to add HELICS to a project
#

if(NOT HELICS_CURRENT_VERSION)
    set(HELICS_CURRENT_VERSION 3.7.1)
endif()

include(FetchContent)

fetchcontent_declare(
    helics GIT_REPOSITORY https://github.com/GMLC-TDC/HELICS.git GIT_TAG v${HELICS_CURRENT_VERSION}
)

# Set custom variables, policies, etc. ...

set(HELICS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(HELICS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(HELICS_BUILD_APP_EXECUTABLES OFF CACHE BOOL "" FORCE)
set(HELICS_DISABLE_C_SHARED_LIB ON CACHE BOOL "" FORCE)
set(HELICS_BUILD_CXX_SHARED_LIB ON CACHE BOOL "" FORCE)
set(HELICS_BUILD_APP_LIBRARY ON CACHE BOOL "" FORCE)
set(HELICS_HIDE_CMAKE_VARIABLES ON CACHE BOOL "" FORCE)

if(WIN32 AND MINGW AND NOT POLLER)
    # ZeroMQ's Windows IPC transport requires epoll with MinGW.
    set(POLLER epoll CACHE STRING "ZeroMQ I/O thread poller" FORCE)
endif()

fetchcontent_makeavailable(helics)

set(${PROJECT_NAME}_HELICS_TARGET_APPS HELICS::helicscpp-apps)
set(${PROJECT_NAME}_HELICS_TARGET HELICS::helicscpp)
# set_target_properties(clang-format clang-format-check clang-format-diff PROPERTIES FOLDER
# "Extern/zmq_clang_format")
