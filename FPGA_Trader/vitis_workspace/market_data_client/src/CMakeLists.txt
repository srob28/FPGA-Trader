# Copyright (C) 2023 - 2025 Advanced Micro Devices, Inc.  All rights reserved.
# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.16)
include(${CMAKE_SOURCE_DIR}/Empty_applicationExample.cmake)

# Include any additional CMake files here

include(${CMAKE_CURRENT_SOURCE_DIR}/UserConfig.cmake)
set(APP_NAME market_data_client)
project(${APP_NAME})
find_package(common)

enable_language(C ASM)
collect(PROJECT_LIB_DEPS xilstandalone;xiltimer;lwip220;gloss)
collect(PROJECT_LIB_DEPS xil)
collect(PROJECT_LIB_DEPS xiltimer)
collect(PROJECT_LIB_DEPS lwip220)
collect(PROJECT_LIB_DEPS gcc)
collect(PROJECT_LIB_DEPS c)
collector_list (_deps PROJECT_LIB_DEPS)
list (APPEND _deps ${USER_LINK_LIBRARIES})
if (CMAKE_EXPORT_COMPILE_COMMANDS AND
    (NOT ${YOCTO}))
    set(CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES ${CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES})
    set(CMAKE_C_STANDARD_INCLUDE_DIRECTORIES ${CMAKE_C_IMPLICIT_INCLUDE_DIRECTORIES})
endif()

collect (PROJECT_LIB_SOURCES main.c)

collect (PROJECT_LIB_SOURCES platform.c)

collector_list (_sources PROJECT_LIB_SOURCES)
set(_sources main.c platform.c)
linker_gen("${CMAKE_CURRENT_SOURCE_DIR}/linker_files/")
string(APPEND CMAKE_C_FLAGS ${USER_COMPILE_OPTIONS})
string(APPEND CMAKE_CXX_FLAGS ${USER_COMPILE_OPTIONS})
string(APPEND CMAKE_C_LINK_FLAGS ${USER_LINK_OPTIONS})
string(APPEND CMAKE_CXX_LINK_FLAGS ${USER_LINK_OPTIONS})
add_dependency_on_bsp(_sources)
add_executable(${APP_NAME}.elf ${_sources})
set(tcp_core "${CMAKE_INCLUDE_PATH}/src/core")
set(tcp_sources "${tcp_core}/init.c" "${tcp_core}/tcp.c"
                "${tcp_core}/tcp_in.c" "${tcp_core}/tcp_out.c")
target_sources(${APP_NAME}.elf PRIVATE ${tcp_sources})
set_source_files_properties(${tcp_sources} PROPERTIES COMPILE_OPTIONS
    "-ffunction-sections;-fdata-sections;-fno-tree-loop-distribute-patterns")
target_compile_options(${APP_NAME}.elf PRIVATE
    "SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/stream_lwip.h\"")
set_target_properties(${APP_NAME}.elf PROPERTIES LINK_DEPENDS ${USER_LINKER_SCRIPT})
string (REPLACE ";" ",-l" _deps "${_deps}")
set(_linker_command "-Wl,-T -Wl,\"${USER_LINKER_SCRIPT}\" -L\"${CMAKE_SOURCE_DIR}/\" -L\"${CMAKE_LIBRARY_PATH}/\" -L\"${USER_LINK_DIRECTORIES}/\" -Wl,--start-group,-l${_deps} -Wl,--end-group")
target_link_libraries(${APP_NAME}.elf ${_linker_command})
target_compile_definitions(${APP_NAME}.elf PUBLIC ${USER_COMPILE_DEFINITIONS})
print_build_info_target(${APP_NAME}.elf "${CMAKE_C_FLAGS}" "${USER_COMPILE_DEFINITIONS}" "${CMAKE_C_LINK_FLAGS}" "${_linker_command}")
print_elf_size(CMAKE_SIZE ${APP_NAME})
target_include_directories(${APP_NAME}.elf PUBLIC "${CMAKE_BINARY_DIR}/include")
if (NOT ${YOCTO})
   set (INCLUDE_DIRS
       "${CMAKE_INCLUDE_PATH}/include/"
       "${CMAKE_BINARY_DIR}/include")
   target_include_directories(${APP_NAME}.elf PUBLIC ${INCLUDE_DIRS} ${USER_INCLUDE_DIRECTORIES})
endif()

set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)

set(MBEDTLS_USER_CONFIG_FILE "" CACHE FILEPATH "" FORCE)

include_directories("${CMAKE_CURRENT_SOURCE_DIR}")

add_compile_options(
    -include
    "${CMAKE_CURRENT_SOURCE_DIR}/fpga_tls_bootstrap.h"
)

target_compile_options(${APP_NAME}.elf PRIVATE
    -include
    "${CMAKE_CURRENT_SOURCE_DIR}/fpga_tls_bootstrap.h"
)

add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/mbedtls-3.6.8"
    "${CMAKE_BINARY_DIR}/mbedtls"
)

target_link_libraries(${APP_NAME}.elf
    mbedtls
    mbedx509
    mbedcrypto
)

target_compile_options(mbedtls PRIVATE -O2)
target_compile_options(mbedx509 PRIVATE -O2)
target_compile_options(mbedcrypto PRIVATE -O2)

