# SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

set(CROSS_TARGET "" CACHE STRING "Cross-compilation target (aarch64, etc)")
set(CROSS_PLATFORM "unknown-linux-gnu" CACHE STRING "Cross-compilation platform (e.g. unknown-linux-gnu)")
if (NOT CROSS_TARGET)
    message(FATAL_ERROR "GentooCross used without a valid CROSS_TARGET")
endif()

set(prefix ${CROSS_TARGET}-${CROSS_PLATFORM})

set(CMAKE_SYSROOT /usr/${prefix})
set(CMAKE_C_COMPILER ${prefix}-clang)
set(CMAKE_CXX_COMPILER ${prefix}-clang++)

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)

set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)

set(CMAKE_FIND_ROOT_PATH ${CMAKE_SYSROOT})

if (NOT IS_DIRECTORY ${CMAKE_SYSROOT})
    message(FATAL_ERROR "Invalid sysroot ${CMAKE_SYSROOT}."
        "Double-check your CROSS_TARGET and CROSS_PLATFORM.")
endif()
