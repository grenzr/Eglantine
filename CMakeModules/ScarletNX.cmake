# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

if (ANDROID)
    set(snx_supported ${ARCHITECTURE_arm64})
elseif (CMAKE_CROSSCOMPILING)
    set(snx_supported OFF)
elseif ((LINUX AND (ARCHITECTURE_x86_64 OR ARCHITECTURE_arm64))
        OR (WIN32 AND CXX_CLANG_CL AND ARCHITECTURE_x86_64)
        OR (CMAKE_SYSTEM_NAME STREQUAL "FreeBSD" AND ARCHITECTURE_x86_64)
        OR (CMAKE_SYSTEM_NAME STREQUAL "Darwin" AND ARCHITECTURE_arm64))
    set(snx_supported ON)
else()
    set(snx_supported OFF)
endif()
if (NOT snx_supported)
    message(FATAL_ERROR "ScarletNX requires Android ARM64, native Linux (x86-64/ARM64), Windows clang-cl x86-64, FreeBSD x86-64, or macOS ARM64")
endif()

include(ExternalProject)
include(GNUInstallDirs)
find_package(Threads REQUIRED)
if (ANDROID)
    find_program(SNX_HOST_CC NAMES clang cc PATHS ENV PATH NO_DEFAULT_PATH REQUIRED)
    set(snx_platform_args
        -DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}
        -DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
        -DANDROID_ABI=${ANDROID_ABI}
        -DANDROID_PLATFORM=${ANDROID_PLATFORM}
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON
        -DSNX_HOST_CC=${SNX_HOST_CC})
elseif (DEFINED ENV{SCARLETNX_CLANG_VERSION})
    find_program(SCARLETNX_CLANG NAMES "clang-$ENV{SCARLETNX_CLANG_VERSION}" REQUIRED)
    find_program(SCARLETNX_CLANGXX NAMES "clang++-$ENV{SCARLETNX_CLANG_VERSION}" REQUIRED)
elseif (NOT MSVC AND CMAKE_C_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    set(SCARLETNX_CLANG "${CMAKE_C_COMPILER}" CACHE FILEPATH "ScarletNX C compiler")
    set(SCARLETNX_CLANGXX "${CMAKE_CXX_COMPILER}" CACHE FILEPATH "ScarletNX C++ compiler")
else()
    find_program(SCARLETNX_CLANG NAMES clang REQUIRED)
    find_program(SCARLETNX_CLANGXX NAMES clang++ REQUIRED)
endif()
if (NOT ANDROID)
    set(snx_platform_args
        -DCMAKE_C_COMPILER=${SCARLETNX_CLANG}
        -DCMAKE_CXX_COMPILER=${SCARLETNX_CLANGXX})
endif()
find_program(SCARLETNX_PATCH NAMES gpatch patch PATHS "$ENV{ProgramFiles}/Git/usr/bin" REQUIRED)
set(snx_prefix "${PROJECT_BINARY_DIR}/scarletnx")
set(snx_build "${snx_prefix}/build")
set(snx_source "${snx_prefix}/source")
set(snx_archive "${snx_build}/recompiler/${CMAKE_STATIC_LIBRARY_PREFIX}scarletnx-recompiler${CMAKE_STATIC_LIBRARY_SUFFIX}")
set(snx_patches
    recompiler-only.patch
    sail-build.patch
    sail-fastmem.patch
    sail-loader.patch
    sail-prune-helpers.patch
    sail-unit-cache.patch
    sail-local-links.patch
    sail-prune-dlopen.patch
    sail-loader-auto.patch
    sail-fastmem-regs.patch)
if (ARCHITECTURE_arm64)
    list(APPEND snx_patches sail-arm64.patch)
endif()
if (APPLE)
    list(APPEND snx_patches sail-darwin-elf-compiler.patch)
endif()
if (WIN32)
    list(APPEND snx_patches sail-win64.patch)
endif()
if (CXX_CLANG_CL)
    list(APPEND snx_patches sail-msvc.patch)
    list(APPEND snx_platform_args
        -DCMAKE_C_COMPILER_TARGET=x86_64-pc-windows-msvc
        -DCMAKE_CXX_COMPILER_TARGET=x86_64-pc-windows-msvc
        "-DCMAKE_C_FLAGS=-D_CRT_SECURE_NO_WARNINGS -D_CRT_NONSTDC_NO_WARNINGS")
endif()
list(TRANSFORM snx_patches PREPEND "${PROJECT_SOURCE_DIR}/externals/scarletnx/")
set(snx_patch_commands)
foreach (patch IN LISTS snx_patches)
    list(APPEND snx_patch_commands COMMAND "${SCARLETNX_PATCH}" --batch --forward --fuzz=0 -p1 -i "${patch}")
endforeach()

if (APPLE)
    list(APPEND snx_platform_args
        -DCMAKE_OSX_ARCHITECTURES=arm64
        -DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}
        -DCMAKE_OSX_SYSROOT=${CMAKE_OSX_SYSROOT})
    set(SCARLETNX_RTLIB_ELF_CC "" CACHE FILEPATH "Unwrapped compiler for ScarletNX embedded runtime objects on Darwin")
    if (SCARLETNX_RTLIB_ELF_CC)
        list(APPEND snx_platform_args "-DSNX_RTLIB_ELF_CC=${SCARLETNX_RTLIB_ELF_CC}")
    endif()
endif()

cmake_policy(PUSH)
if (POLICY CMP0225)
    cmake_policy(SET CMP0225 NEW)
endif()
set(SCARLETNX_ARCHIVE "" CACHE FILEPATH "Pinned local ScarletNX archive")
set(snx_url https://codeload.github.com/scarletnx/ScarletNX/tar.gz/e1ceb819bd2b48d11322bafc7852584c6c0a5c84)
if (SCARLETNX_ARCHIVE)
    set(snx_url "${SCARLETNX_ARCHIVE}")
endif()
ExternalProject_Add(scarletnx-project
    PREFIX "${snx_prefix}"
    SOURCE_DIR "${snx_source}"
    BINARY_DIR "${snx_build}"
    DOWNLOAD_NAME scarletnx-e1ceb81.tar.gz
    URL "${snx_url}"
    URL_HASH SHA512=ad85cd27e1fc109ac753df0dbc5c3c78ca3aa85f0a440ecfefc0e3abedfaad4f01fdd3b587c9bc7d5d4208da8cf95b77ad52262ec8bddfdcb72839266dab8190
    PATCH_COMMAND ${snx_patch_commands}
    CMAKE_GENERATOR "${CMAKE_GENERATOR}"
    CMAKE_ARGS
        -DCMAKE_BUILD_TYPE=Release
        ${snx_platform_args}
        -DSNX_BUILD_NX=OFF
        -DSNX_BUILD_GNUABI=OFF
        -DSNX_BUILD_3DS=OFF
        -DSNX_BUILD_VITA=OFF
        -DSNX_BUILD_AGB=OFF
        -DSNX_BUILD_NDS=OFF
        -DSNX_BUILD_ANDROID=OFF
        -DSNX_BUILD_GUI=OFF
        -DSNX_BUILD_TESTING=OFF
        -DSNX_DEPLOY=OFF
    BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --config Release --parallel 2
                  --target scarletnx-recompiler
    BUILD_BYPRODUCTS "${snx_archive}"
    INSTALL_COMMAND "")
cmake_policy(POP)
ExternalProject_Add_StepDependencies(scarletnx-project download ${snx_patches})

if (WIN32)
    set(snx_system_libs advapi32)
else()
    set(snx_system_libs ${CMAKE_DL_LIBS} m)
endif()

add_library(ScarletNX::recompiler STATIC IMPORTED GLOBAL)
set_target_properties(ScarletNX::recompiler PROPERTIES
    IMPORTED_LOCATION "${snx_archive}"
    INTERFACE_LINK_LIBRARIES "Threads::Threads;${snx_system_libs}")
add_dependencies(ScarletNX::recompiler scarletnx-project)

set(SCARLETNX_INCLUDE_DIRS "${snx_build}/recompiler/include;${snx_source}/src")
install(FILES "${snx_source}/LICENSE" DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/eglantine/scarletnx")
