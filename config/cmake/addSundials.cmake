foreach(
    deprecated_option IN
    ITEMS BUILD_CVODES
          BUILD_IDAS
          BUILD_IDA
          BUILD_KINSOL
          EXAMPLES_ENABLE_C
          EXAMPLES_ENABLE_CXX
)
    unset(${deprecated_option} CACHE)
endforeach()
set(SUNDIALS_ENABLE_CVODES OFF CACHE INTERNAL "")
set(SUNDIALS_ENABLE_IDAS OFF CACHE INTERNAL "")
set(SUNDIALS_ENABLE_IDA OFF CACHE INTERNAL "")
set(SUNDIALS_ENABLE_KINSOL OFF CACHE INTERNAL "")
set(SUNDIALS_ENABLE_CVODE ON CACHE INTERNAL "")
set(SUNDIALS_ENABLE_ARKODE ON CACHE INTERNAL "")
set(BUILD_SHARED_LIBS OFF CACHE INTERNAL "")
set(BUILD_STATIC_LIBS ON CACHE INTERNAL "")
set(SUNDIALS_ENABLE_C_EXAMPLES OFF CACHE INTERNAL "")
set(SUNDIALS_ENABLE_CXX_EXAMPLES OFF CACHE INTERNAL "")
set(EXAMPLES_INSTALL OFF CACHE INTERNAL "")
set(SUNDIALS_INDEX_SIZE 32 CACHE INTERNAL "")
set(SUNDIALS_TEST_ENABLE_DEV_TESTS OFF CACHE INTERNAL "")
set(SUNDIALS_TEST_ENABLE_UNIT_TESTS OFF CACHE INTERNAL "")

if(ENABLE_KLU)
    set(SUNDIALS_ENABLE_KLU ON CACHE INTERNAL "")
else()
    set(SUNDIALS_ENABLE_KLU OFF CACHE INTERNAL "")
endif(ENABLE_KLU)

add_subdirectory(ThirdParty/sundials)

add_library(sundials_headers INTERFACE)
target_include_directories(sundials_headers INTERFACE ThirdParty/sundials/include)
target_include_directories(
    sundials_headers INTERFACE ${CMAKE_BINARY_DIR}/ThirdParty/sundials/include
)
add_library(HELICS_FMI::sundials_headers ALIAS sundials_headers)

set(SUNDIALS_LIBRARIES
    sundials_arkode_static
    sundials_cvode_static
    sundials_arkode_obj_static
    sundials_cvode_obj_static
    sundials_nvecserial_static
    sundials_sunlinsolband_static
    sundials_sunlinsoldense_static
    sundials_sunlinsolpcg_static
    sundials_sunlinsolspbcgs_static
    sundials_sunlinsolspfgmr_static
    sundials_sunlinsolspgmr_static
    sundials_sunlinsolsptfqmr_static
    sundials_sunmatrixband_static
    sundials_sunmatrixdense_static
    sundials_sunmatrixsparse_static
    sundials_sunnonlinsolfixedpoint_static
    sundials_sunnonlinsolnewton_static
    sundials_core_static
    sundials_core_obj_static
    sundials_nvecmanyvector_obj_static
    sundials_nvecmanyvector_static
    sundials_nvecserial_obj_static
    sundials_sunlinsolband_obj_static
    sundials_sunlinsoldense_obj_static
    sundials_sunlinsolpcg_obj_static
    sundials_sunlinsolspbcgs_obj_static
    sundials_sunlinsolspfgmr_obj_static
    sundials_sunlinsolspgmr_obj_static
    sundials_sunlinsolsptfqmr_obj_static
    sundials_sunmatrixband_obj_static
    sundials_sunmatrixdense_obj_static
    sundials_sunmatrixsparse_obj_static
    sundials_sunmemsys_obj_static
    sundials_sunnonlinsolfixedpoint_obj_static
    sundials_sunnonlinsolnewton_obj_static
)
set_target_properties(${SUNDIALS_LIBRARIES} PROPERTIES FOLDER sundials)

if(MSVC)
    target_compile_options(sundials_cvode_static PRIVATE "/sdl-")
    target_compile_options(sundials_cvode_static PRIVATE "/W3")
endif()
