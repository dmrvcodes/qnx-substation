# SPDX-License-Identifier: GPL-3.0-or-later
#
# The relay programs that use the network (protd, the simulators) link libiec61850 from a build that
# already exists, made by port/build.sh for QNX or by a plain cmake build for Linux:
#
#   cmake -S . -B build-qnx -DCMAKE_TOOLCHAIN_FILE=port/toolchain-qnx800-aarch64le.cmake \
#         -DRELAY_BUILD_PROTD=ON -DLIBIEC61850_SRC=~/src/libiec61850 -DLIBIEC61850_BUILD=~/build/libiec61850-qnx
#
# The build must have R-GOOSE and R-SV on (CONFIG_IEC61850_R_GOOSE, CONFIG_IEC61850_R_SMV).
set(LIBIEC61850_SRC "" CACHE PATH "libiec61850 source tree")
set(LIBIEC61850_BUILD "" CACHE PATH "libiec61850 build directory (with src/libiec61850.a and hal/libhal.a)")

if(NOT LIBIEC61850_SRC OR NOT LIBIEC61850_BUILD)
    message(FATAL_ERROR "RELAY_BUILD_PROTD needs -DLIBIEC61850_SRC=... and -DLIBIEC61850_BUILD=...")
endif()
foreach(lib src/libiec61850.a hal/libhal.a)
    if(NOT EXISTS "${LIBIEC61850_BUILD}/${lib}")
        message(FATAL_ERROR "${LIBIEC61850_BUILD}/${lib} not found: build libiec61850 first (port/build.sh)")
    endif()
endforeach()

add_library(iec61850_stack INTERFACE)
set(_s "${LIBIEC61850_SRC}")
# SYSTEM: the library's headers are not ours to warn about.
target_include_directories(iec61850_stack SYSTEM INTERFACE
    "${LIBIEC61850_BUILD}/config"
    ${_s}/src/common/inc ${_s}/src/goose ${_s}/src/sampled_values ${_s}/src/r_session
    ${_s}/hal/inc ${_s}/src/hal/inc ${_s}/src/iec61850/inc ${_s}/src/iec61850/inc_private
    ${_s}/src/mms/inc ${_s}/src/mms/inc_private ${_s}/src/mms/iso_mms/common ${_s}/src/mms/iso_mms/asn1c
    ${_s}/src/logging)
# libiec61850 and its HAL call each other, hence the first archive twice.
target_link_libraries(iec61850_stack INTERFACE
    "${LIBIEC61850_BUILD}/src/libiec61850.a" "${LIBIEC61850_BUILD}/hal/libhal.a"
    "${LIBIEC61850_BUILD}/src/libiec61850.a" m)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_link_libraries(iec61850_stack INTERFACE socket)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(iec61850_stack INTERFACE pthread rt)
endif()
