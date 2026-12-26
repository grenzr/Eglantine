# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.31)

set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "macOS deployment target")
project(yuzu)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/CMakeModules")
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/CMakeModules/find")

if(NOT DEFINED CPM_SOURCE_CACHE)
    if(DEFINED ENV{CPM_SOURCE_CACHE})
        set(CPM_SOURCE_CACHE "$ENV{CPM_SOURCE_CACHE}")
    else()
        set(CPM_SOURCE_CACHE "${CMAKE_SOURCE_DIR}/.cache/cpm")
        if(EXISTS "${CMAKE_SOURCE_DIR}/.git" AND NOT IS_DIRECTORY "${CMAKE_SOURCE_DIR}/.git")
            file(READ "${CMAKE_SOURCE_DIR}/.git" git_file LIMIT 1024)
            string(REGEX MATCH "gitdir: *([^\n\r]+)" git_match "${git_file}")
            if(CMAKE_MATCH_1)
                get_filename_component(git_dir "${CMAKE_MATCH_1}" ABSOLUTE
                    BASE_DIR "${CMAKE_SOURCE_DIR}")
                string(REGEX REPLACE "/worktrees/[^/]+/?$" "" git_common_dir "${git_dir}")
                if(git_common_dir MATCHES "/\\.git/?$")
                    get_filename_component(main_checkout "${git_common_dir}" DIRECTORY)
                    if(EXISTS "${main_checkout}/CMakeLists.txt" AND
                       NOT EXISTS "${CMAKE_SOURCE_DIR}/.cache/cpm" AND
                       NOT IS_SYMLINK "${CMAKE_SOURCE_DIR}/.cache/cpm")
                        file(MAKE_DIRECTORY "${main_checkout}/.cache/cpm")
                        file(MAKE_DIRECTORY "${CMAKE_SOURCE_DIR}/.cache")
                        file(CREATE_LINK "${main_checkout}/.cache/cpm"
                            "${CMAKE_SOURCE_DIR}/.cache/cpm" SYMBOLIC RESULT link_result)
                        if(link_result STREQUAL "0")
                            message(STATUS "[CPM] Sharing downloads with ${main_checkout}")
                        else()
                            message(STATUS "[CPM] Could not share downloads with "
                                "${main_checkout}: ${link_result}")
                        endif()
                    endif()
                endif()
            endif()
        endif()
    endif()
    set(CPM_SOURCE_CACHE "${CPM_SOURCE_CACHE}" CACHE PATH
        "Cache for downloaded CPM packages")
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_SCAN_FOR_MODULES 0)

include(DetectPlatform)
include(DetectArchitecture)
include(DefaultConfig)
include(UseLTO)
include(FasterLinker)
include(UseCcache)
include(CMakeDependentOption)
include(CTest)
include(CPMUtil)
include(Options)
include(ClangCompiler)

if (NOT DEFINED ARCHITECTURE)
    message(FATAL_ERROR "Architecture didn't make it out of scope, did you delete DetectArchitecture.cmake?")
endif()


if (OPENBSD)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -I${CMAKE_SYSROOT}/usr/X11R6/include -D_LIBCPP_PSTL_BACKEND_SERIAL=1")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -I${CMAKE_SYSROOT}/usr/X11R6/include -D_LIBCPP_PSTL_BACKEND_SERIAL=1")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -L${CMAKE_SYSROOT}/usr/X11R6/lib")
elseif (NETBSD)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -I${CMAKE_SYSROOT}/usr/X11R7/include -I${CMAKE_SYSROOT}/usr/pkg/include/c++/v1")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -I${CMAKE_SYSROOT}/usr/X11R7/include -I${CMAKE_SYSROOT}/usr/pkg/include/c++/v1")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -L${CMAKE_SYSROOT}/usr/X11R7/lib")
endif()

if (NETBSD)
    set(ENV{PKG_CONFIG_PATH} "${PKG_CONFIG_PATH}:${CMAKE_SYSROOT}/usr/pkg/lib/ffmpeg7/pkgconfig")
endif()

include(GitHooks)
enable_git_hooks(${PROJECT_SOURCE_DIR})

if (ARCHITECTURE_arm64 AND (ANDROID OR LINUX))
    set(HAS_NCE 1)
    add_compile_definitions(HAS_NCE=1)
endif()

if (YUZU_ROOM)
    add_compile_definitions(YUZU_ROOM)
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)

include(Dependencies)

set(SCARLETNX_DEFAULT OFF)
if (NIGHTLY_BUILD AND NOT CMAKE_CROSSCOMPILING AND
    ((LINUX AND EGLANTINE_RELEASE_PLATFORM MATCHES "^linux-(x86_64|aarch64)(-pgo)?$") OR
     (WIN32 AND ARCHITECTURE_x86_64 AND EGLANTINE_RELEASE_PLATFORM MATCHES "^windows-x86_64(-pgo)?$")) AND
    EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/GIT-TAG")
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/GIT-TAG" scarletnx_daily_tag
         LIMIT_COUNT 1 REGEX "^daily-[0-9]+$")
    if (scarletnx_daily_tag)
        set(SCARLETNX_DEFAULT ON)
    endif()
endif()
option(ENABLE_SCARLETNX "Build the experimental ScarletNX AArch64 CPU backend" ${SCARLETNX_DEFAULT})
message(STATUS "ScarletNX CPU backend: ${ENABLE_SCARLETNX}")
if (ENABLE_SCARLETNX)
    include(ScarletNX)
endif()

add_subdirectory(src)

if (ENABLE_SCARLETNX)
    set_property(SOURCE src/common/settings.cpp TARGET_DIRECTORY common
                 APPEND PROPERTY COMPILE_DEFINITIONS HAS_SCARLETNX=1)
    if (ENABLE_QT)
        set_property(SOURCE src/qt_common/config/shared_translation.cpp TARGET_DIRECTORY qt_common
                     APPEND PROPERTY COMPILE_DEFINITIONS HAS_SCARLETNX=1)
        set_property(SOURCE src/yuzu/configuration/configure_cpu.cpp TARGET_DIRECTORY yuzu
                     APPEND PROPERTY COMPILE_DEFINITIONS HAS_SCARLETNX=1)
    endif()
endif()

if (ENABLE_DEBUG_TOOLS)
    add_subdirectory(tools/maxwell-disas)
    add_subdirectory(tools/maxwell-spirv)
    add_subdirectory(tools/maxwell-ir)
endif()

if(ENABLE_QT)
    set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT yuzu)
else()
    set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT yuzu-cmd)
endif()

if(ENABLE_QT AND UNIX AND NOT APPLE)
    install(FILES "dist/dev.eglantine.eglantine.desktop"
        DESTINATION "share/applications")
    install(FILES "dist/dev.eden_emu.eden.svg"
        DESTINATION "share/icons/hicolor/scalable/apps"
        RENAME "dev.eglantine.eglantine.svg")

    install(FILES "dist/dev.eglantine.eglantine.xml"
        DESTINATION "share/mime/packages")
    install(FILES "dist/dev.eglantine.eglantine.metainfo.xml"
        DESTINATION "share/metainfo")
endif()

if (YUZU_INSTALL_UDEV_RULES)
    include(GNUInstallDirs)

    install(FILES "dist/72-eglantine-input.rules"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/udev/rules.d")
endif()
