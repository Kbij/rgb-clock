# Cross-compile naar een volledig statische musl-binary voor Raspberry Pi (ARMv6 hard-float).
# ../bootstrap downloadt de compiler naar toolchain/arm-musl.
set(RGBCLOCK_PLATFORM "arm")

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)

get_filename_component(RGBCLOCK_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(CROSS_PREFIX ${RGBCLOCK_ROOT}/toolchain/arm-musl/bin/arm-linux-)
set(CMAKE_C_COMPILER ${CROSS_PREFIX}gcc)
set(CMAKE_CXX_COMPILER ${CROSS_PREFIX}g++)
set(CMAKE_ASM_COMPILER ${CROSS_PREFIX}gcc)

# musl geeft threads standaard maar 128 kB stack; vraag 8 MB, zoals glibc.
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static -Wl,-z,stack-size=8388608")

# Zoek libraries en headers alleen voor het doelsysteem, nooit op de pc zelf.
set(CMAKE_FIND_ROOT_PATH ${RGBCLOCK_ROOT}/libraries/sysroot-arm)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
