# Cross-compilation toolchain for AllWinner H3 (Cortex-A7, armhf)
# Usage: cmake -B build -DCMAKE_TOOLCHAIN_FILE=arm-linux-gnueabihf.cmake ..
#
# This toolchain assumes the sysroot was populated from the Ubuntu armhf
# packages (e.g. gcc-arm-linux-gnueabihf, libc6-dev-armhf-cross, plus the
# display dev packages: libsdl2-dev:armhf, libegl1-mesa-dev:armhf,
# libgles2-mesa-dev:armhf, libgbm-dev:armhf, libdrm-dev:armhf).
#
# The simplest path on the OrangePi PC itself is a NATIVE build:
#   apt install cmake g++ libsdl2-dev libegl1-mesa-dev libgles2-mesa-dev
#   cmake -B build .. && cmake --build build

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)

set(CROSS_PREFIX arm-linux-gnueabihf-)
set(CMAKE_C_COMPILER   ${CROSS_PREFIX}gcc)
set(CMAKE_CXX_COMPILER ${CROSS_PREFIX}g++)

# Point at the extracted sysroot. Override with -DSYSROOT=... on the command line.
if(NOT DEFINED SYSROOT)
    set(SYSROOT /tmp/toolchain)
endif()

set(CMAKE_SYSROOT ${SYSROOT})
set(CMAKE_FIND_ROOT_PATH ${SYSROOT})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

set(ARM_FLAGS "-march=armv7-a -mtune=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard")
set(CMAKE_C_FLAGS_INIT   "${ARM_FLAGS}")
set(CMAKE_CXX_FLAGS_INIT "${ARM_FLAGS}")
