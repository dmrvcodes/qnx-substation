# SPDX-License-Identifier: GPL-3.0-or-later
#
# CMake toolchain file: QNX OS 8.0, 64-bit ARM little endian, with qcc from the QNX SDP.
# Source the SDP environment first (". ~/qnx800/qnxsdp-env.sh"), which sets QNX_HOST and QNX_TARGET.
#
#   cmake -S <source> -B <build> -DCMAKE_TOOLCHAIN_FILE=port/toolchain-qnx800-aarch64le.cmake

if(NOT DEFINED ENV{QNX_HOST} OR NOT DEFINED ENV{QNX_TARGET})
  message(FATAL_ERROR "QNX_HOST and QNX_TARGET are not set: source qnxsdp-env.sh from the QNX SDP first")
endif()

set(CMAKE_SYSTEM_NAME QNX)
set(CMAKE_SYSTEM_VERSION 8.0)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

set(QNX_ARCH gcc_ntoaarch64le)

set(CMAKE_C_COMPILER   $ENV{QNX_HOST}/usr/bin/qcc)
set(CMAKE_C_COMPILER_TARGET   ${QNX_ARCH})
set(CMAKE_CXX_COMPILER $ENV{QNX_HOST}/usr/bin/q++)
set(CMAKE_CXX_COMPILER_TARGET ${QNX_ARCH})
set(CMAKE_AR     $ENV{QNX_HOST}/usr/bin/ntoaarch64-ar     CACHE FILEPATH "archiver")
set(CMAKE_RANLIB $ENV{QNX_HOST}/usr/bin/ntoaarch64-ranlib CACHE FILEPATH "ranlib")

set(CMAKE_FIND_ROOT_PATH $ENV{QNX_TARGET})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
