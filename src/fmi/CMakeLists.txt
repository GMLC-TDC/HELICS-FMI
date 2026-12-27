# LLNS Copyright Start
# Copyright (c) 2017, Lawrence Livermore National Security
# This work was performed under the auspices of the U.S. Department
# of Energy by Lawrence Livermore National Laboratory in part under
# Contract W-7405-Eng-48 and in part under Contract DE-AC52-07NA27344.
# Produced at the Lawrence Livermore National Laboratory.
# All rights reserved.
# For details, see the LICENSE file.
# LLNS Copyright End

set(fmiImport_sources
    fmi_import/fmiImport.cpp
    fmi_import/fmiInfo.cpp
    fmi_import/fmiUnits.cpp
    fmi_import/fmi3Binary.cpp
    fmi_import/fmi3CoSimulation.cpp
    fmi_import/fmi3ModelExchange.cpp
    fmi_import/fmi3ValueAccess.cpp
    fmi_import/fmi3ModelDescription.cpp
    fmi_import/fmi2Object.cpp
    fmi_import/fmi2ModelExchangeObject.cpp
    fmi_import/fmi2CoSimObject.cpp
    fmi_import/fmiVariableSet.cpp
    fmi_import/fmiEnumDefinitions.cpp
    fmi_import/fmiLibraryManager.cpp
)

set(fmiImport_headers
    fmi_import/fmiInfo.h
    fmi_import/fmiUnits.h
    fmi_import/fmiImport.h
    fmi_import/fmiObjects.h
    fmi_import/fmi3Binary.h
    fmi_import/fmi3CoSimulation.h
    fmi_import/fmi3ModelExchange.h
    fmi_import/fmi3ValueAccess.h
    fmi_import/fmi3ModelDescription.h
    fmi_import/fmiEnumDefinitions.h
    fmi_import/fmiLibraryManager.h
)

if(UNIX)
    add_compile_options(-fvisibility=hidden)
else(UNIX)
    if(MINGW)
        add_compile_options(-fvisibility=hidden)
    endif(MINGW)
endif(UNIX)

add_library(fmiLibrary ${fmiImport_sources} ${fmiImport_headers})

target_link_libraries(fmiLibrary formatInterpreter utilities units::units ${CMAKE_DL_LIBS})

target_include_directories(
    fmiLibrary SYSTEM PUBLIC $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/ThirdParty/reference/include>
)
