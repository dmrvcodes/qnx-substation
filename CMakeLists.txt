cmake_minimum_required(VERSION 3.16)

project(qnx_substation
    VERSION 1.0.0
    DESCRIPTION "IEC 61850 protection relay on QNX 8.0"
    LANGUAGES C)

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
option(RELAY_WERROR   "Treat compiler warnings as errors (CI turns this on)" OFF)
option(RELAY_SANITIZE "Build with AddressSanitizer and UBSan (host builds only)" OFF)
option(RELAY_BUILD_PROTD "Build protd and the simulators (need a libiec61850 build, see cmake/iec61850.cmake)" OFF)
option(RELAY_BUILD_TOOLS "Build helper tools such as the per-sample cost benchmark" ON)

# ---------------------------------------------------------------------------
# Language and defaults
# ---------------------------------------------------------------------------
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# One place for warning flags; every target links relay_warnings.
add_library(relay_warnings INTERFACE)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|QCC") # QCC: the QNX compiler driver, gcc inside
    target_compile_options(relay_warnings INTERFACE
        -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -Wmissing-prototypes
        -Wcast-qual -Wformat=2 -Wundef -Wvla)
    if(RELAY_WERROR)
        target_compile_options(relay_warnings INTERFACE -Werror)
    endif()
endif()

if(RELAY_SANITIZE)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    else()
        message(FATAL_ERROR "RELAY_SANITIZE needs GCC or Clang")
    endif()
endif()

# ---------------------------------------------------------------------------
# Targets
# ---------------------------------------------------------------------------
include(CTest)   # defines BUILD_TESTING (ON by default) and enables ctest

add_subdirectory(relay/core)

if(RELAY_BUILD_TOOLS)
    add_subdirectory(bench/field_day)
    add_executable(replay_core eval/replay_core.c)
    target_link_libraries(replay_core PRIVATE relay_core relay_warnings)
endif()

if(RELAY_BUILD_PROTD)
    find_package(Threads REQUIRED)
    include(cmake/iec61850.cmake)
    add_subdirectory(relay/platform)
    add_subdirectory(relay/protd)
    if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
        add_subdirectory(relay/mmsd)
    endif()
    add_subdirectory(sim)
    add_subdirectory(bench/stress)
endif()
