cmake_minimum_required(VERSION 3.10)
project(grblHAL-sim C)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS Debug Release RelWithDebInfo MinSizeRel)
endif()

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    # ISR handlers run on a separate host thread; keep type-punning-heavy
    # embedded code out of strict-aliasing territory.
    add_compile_options(-fno-strict-aliasing)
endif()

add_compile_definitions(F_CPU=16000000)
# Console UI testing defaults (simulator target only; does not affect real MCU firmware builds).
add_compile_definitions(N_AXIS=6 DEFAULT_SPINDLE_RPM_MAX=24000.0f)
#add_compile_definitions(SQUARING_ENABLED=1)

# Capture the effective build-time flags for the -v/--version output.
string(TOUPPER "${CMAKE_BUILD_TYPE}" _sim_build_type)
if(_sim_build_type STREQUAL "")
    set(SIM_BUILD_TYPE "None")
else()
    set(SIM_BUILD_TYPE "${CMAKE_BUILD_TYPE}")
endif()
string(STRIP "${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${_sim_build_type}}" SIM_C_FLAGS)
configure_file(
    ${CMAKE_CURRENT_LIST_DIR}/src/build_info.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/build_info.h
    @ONLY
)

set(GRBL_CORE_DIR "${CMAKE_CURRENT_LIST_DIR}/../src/grbl" CACHE PATH "Path to grblHAL core directory")
get_filename_component(GRBL_CORE_DIR "${GRBL_CORE_DIR}" ABSOLUTE)
# Escape literal '[' and ']' in directory path (e.g. [CNC_Project]) for CMake GLOB
string(REPLACE "[" "__LBR__" _grbl_glob_dir "${GRBL_CORE_DIR}")
string(REPLACE "]" "__RBR__" _grbl_glob_dir "${_grbl_glob_dir}")
string(REPLACE "__LBR__" "[[]" _grbl_glob_dir "${_grbl_glob_dir}")
string(REPLACE "__RBR__" "[]]" _grbl_glob_dir "${_grbl_glob_dir}")

file(GLOB_RECURSE GRBL_CORE_SOURCES
    "${_grbl_glob_dir}/*.c"
)
list(FILTER GRBL_CORE_SOURCES EXCLUDE REGEX ".*/plugins/.*")
add_library(grbl STATIC ${GRBL_CORE_SOURCES})
target_include_directories(grbl PUBLIC
    "${GRBL_CORE_DIR}"
    "${GRBL_CORE_DIR}/core"
    "${GRBL_CORE_DIR}/hal"
    "${GRBL_CORE_DIR}/gcode"
    "${GRBL_CORE_DIR}/motion"
    "${GRBL_CORE_DIR}/comms"
    "${GRBL_CORE_DIR}/stream"
    "${GRBL_CORE_DIR}/peripherals"
    "${GRBL_CORE_DIR}/plugins"
    "${GRBL_CORE_DIR}/utils"
    "${GRBL_CORE_DIR}/report"
    "${GRBL_CORE_DIR}/settings"
    "${GRBL_CORE_DIR}/kinematics"
    "${CMAKE_CURRENT_LIST_DIR}/../src"
    "${CMAKE_CURRENT_LIST_DIR}/src"
)
# 리팩터링된 src/grbl/<subdir>/*.h 를 #include "grbl/<header>.h" 로 찾을 수 있도록 호환 헤더 생성
file(GLOB_RECURSE GRBL_CORE_HEADERS "${_grbl_glob_dir}/*.h")
foreach(_hdr ${GRBL_CORE_HEADERS})
    get_filename_component(_hdr_name "${_hdr}" NAME)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/compat_include/grbl/${_hdr_name}" "#pragma once\n#include \"${_hdr}\"\n")
endforeach()
target_include_directories(grbl PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/compat_include")
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/src/sdcard/CMakeLists.txt")
    include(src/sdcard/CMakeLists.txt)
endif()

if (WIN32)
    add_compile_definitions(PLATFORM_WINDOWS)

    set(platform_SRC
        src/platform_windows.h
        src/platform_windows.c
    )

    set(platform_LIB
        ws2_32
        winmm  # timeBeginPeriod/timeEndPeriod (1 ms Sleep granularity)
    )
endif(WIN32)

if(UNIX)
    add_compile_definitions(PLATFORM_LINUX)

    set(platform_SRC
        src/platform_linux.h
        src/platform_linux.c
    )

    if(APPLE)
        set(platform_LIB
            pthread
        )
    else(APPLE)
        set(platform_LIB
            rt
            pthread
        )
    endif(APPLE)
endif(UNIX)

set(OTA_CORE_DIR "${CMAKE_CURRENT_LIST_DIR}/../src/plugins/ota")

target_sources(grbl PRIVATE
    src/ota_sim_flash.c
    src/ota_sim_platform.c
    "${OTA_CORE_DIR}/ota_crypto.c"
    "${OTA_CORE_DIR}/ota_meta.c"
    "${OTA_CORE_DIR}/ota_protocol.c"
    "${OTA_CORE_DIR}/ota_plugin.c"
)
target_include_directories(grbl PUBLIC "${OTA_CORE_DIR}")
target_compile_definitions(grbl PUBLIC OTA_ENABLE=1)

add_executable(grblHAL_sim 
    src/main.c 
    src/simulator.c
    src/driver.c
    src/eeprom.c
    src/grbl_eeprom_extensions.c
    src/mcu.c
    src/serial.c
    src/grbl_interface.c
	src/fs_posix_stub.c
    ${platform_SRC}
)

target_link_libraries(grblHAL_sim PRIVATE
    m
    grbl
    $<$<TARGET_EXISTS:sdcard>:sdcard>
    ${platform_LIB}
)

# Generated build_info.h lands in the build dir.
target_include_directories(grblHAL_sim PRIVATE src ${CMAKE_CURRENT_BINARY_DIR})

enable_testing()
add_executable(unit_tests
    tests/unit/test_core_utils.c
)
target_link_libraries(unit_tests PRIVATE grbl m)
add_test(NAME unit_tests COMMAND unit_tests)

add_executable(test_blackbox
    tests/unit/test_blackbox.c
    "${GRBL_CORE_DIR}/utils/blackbox.c"
)
target_include_directories(test_blackbox PRIVATE "${GRBL_CORE_DIR}/utils")
add_test(NAME test_blackbox COMMAND test_blackbox)

add_executable(test_ota
    tests/unit/test_ota.c
    src/ota_sim_flash.c
    "${OTA_CORE_DIR}/ota_crypto.c"
    "${OTA_CORE_DIR}/ota_meta.c"
    "${OTA_CORE_DIR}/ota_protocol.c"
)
target_include_directories(test_ota PRIVATE "${OTA_CORE_DIR}" src)
add_test(NAME test_ota COMMAND test_ota)

add_executable(test_ota_lb769
    tests/unit/test_ota.c
    src/ota_sim_flash.c
    "${OTA_CORE_DIR}/ota_crypto.c"
    "${OTA_CORE_DIR}/ota_meta.c"
    "${OTA_CORE_DIR}/ota_protocol.c"
)
target_include_directories(test_ota_lb769 PRIVATE "${OTA_CORE_DIR}" src)
target_compile_definitions(test_ota_lb769 PRIVATE LINE_BUFFER_SIZE=769)
add_test(NAME test_ota_lb769 COMMAND test_ota_lb769)

add_executable(test_ota_reliability
    tests/unit/test_ota_reliability.c
    src/ota_sim_flash.c
    "${OTA_CORE_DIR}/ota_crypto.c"
    "${OTA_CORE_DIR}/ota_meta.c"
    "${OTA_CORE_DIR}/ota_protocol.c"
)
target_include_directories(test_ota_reliability PRIVATE "${OTA_CORE_DIR}" src)
add_test(NAME test_ota_reliability COMMAND test_ota_reliability)

add_executable(grblHAL_validator
    src/eeprom.c
    src/grbl_eeprom_extensions.c
    src/validator.c 
    src/validator_driver.c 
    ${platform_SRC}
)

target_link_libraries(grblHAL_validator PRIVATE 
    m
    grbl
    ${platform_LIB}
)
