# SPDX-FileCopyrightText: Copyright 2025 crueter
# SPDX-License-Identifier: LGPL-3.0-or-later

if (CMAKE_OSX_ARCHITECTURES)
    list(LENGTH CMAKE_OSX_ARCHITECTURES architecture_count)
    if (architecture_count GREATER 1)
        set(MULTIARCH_BUILD 1)
    else()
        set(MULTIARCH_BUILD 0)
    endif()
    set(ARCHITECTURE "${CMAKE_OSX_ARCHITECTURES}")

    foreach(ARCH IN LISTS CMAKE_OSX_ARCHITECTURES)
        set(ARCHITECTURE_${ARCH} 1)
        add_definitions(-DARCHITECTURE_${ARCH}=1)
    endforeach()

    return()
endif()

include(CheckSymbolExists)
function(detect_architecture symbol arch)
    unset(SYMBOL_EXISTS CACHE)

    if (NOT DEFINED ARCHITECTURE)
        set(CMAKE_REQUIRED_QUIET 1)
        check_symbol_exists("${symbol}" "" SYMBOL_EXISTS)
        unset(CMAKE_REQUIRED_QUIET)

        if (SYMBOL_EXISTS)
            set(ARCHITECTURE "${arch}" PARENT_SCOPE)
            set(ARCHITECTURE_${arch} 1 PARENT_SCOPE)
            add_definitions(-DARCHITECTURE_${arch}=1)
        endif()
    endif()
endfunction()

function(detect_architecture_symbols)
    if (DEFINED ARCHITECTURE)
        return()
    endif()

    set(oneValueArgs ARCH)
    set(multiValueArgs SYMBOLS)

    cmake_parse_arguments(ARGS "" "${oneValueArgs}" "${multiValueArgs}"
        "${ARGN}")

    set(arch "${ARGS_ARCH}")
    foreach(symbol ${ARGS_SYMBOLS})
        detect_architecture("${symbol}" "${arch}")

        if (ARCHITECTURE_${arch})
            message(DEBUG "[DetectArchitecture] Found architecture symbol ${symbol} for ${arch}")
            set(ARCHITECTURE "${arch}" PARENT_SCOPE)
            set(ARCHITECTURE_${arch} 1 PARENT_SCOPE)
            add_definitions(-DARCHITECTURE_${arch}=1)

            return()
        endif()
    endforeach()
endfunction()

detect_architecture_symbols(
    ARCH arm64
    SYMBOLS
        "__ARM64__"
        "__aarch64__"
        "_M_ARM64")

detect_architecture_symbols(
    ARCH x86_64
    SYMBOLS
        "__x86_64"
        "__x86_64__"
        "__amd64"
        "_M_X64"
        "_M_AMD64")

detect_architecture_symbols(
    ARCH riscv
    SYMBOLS
        "__riscv_zcf")

detect_architecture_symbols(
    ARCH riscv64
    SYMBOLS
        "__riscv")

detect_architecture_symbols(
    ARCH x86
    SYMBOLS
        "__i386"
        "__i386__"
        "_M_IX86")

detect_architecture_symbols(
    ARCH arm
    SYMBOLS
        "__arm__"
        "__TARGET_ARCH_ARM"
        "_M_ARM")

detect_architecture_symbols(
    ARCH ia64
    SYMBOLS
        "__ia64"
        "__ia64__"
        "_M_IA64")

detect_architecture_symbols(
    ARCH mips64
    SYMBOLS
        "__mips64")

detect_architecture_symbols(
    ARCH mips
    SYMBOLS
        "__mips"
        "__mips__"
        "_M_MRX000")

detect_architecture_symbols(
    ARCH ppc64
    SYMBOLS
        "__ppc64__"
        "__powerpc64__"
        "_ARCH_PPC64"
        "_M_PPC64")

detect_architecture_symbols(
    ARCH ppc
    SYMBOLS
        "__ppc__"
        "__ppc"
        "__powerpc__"
        "_ARCH_COM"
        "_ARCH_PWR"
        "_ARCH_PPC"
        "_M_MPPC"
        "_M_PPC")

detect_architecture_symbols(
    ARCH sparc64
    SYMBOLS
        "__sparc_v9__")

detect_architecture_symbols(
    ARCH sparc
    SYMBOLS
        "__sparc__"
        "__sparc")

detect_architecture_symbols(
    ARCH loongarch64
    SYMBOLS
        "__loongarch__"
        "__loongarch64")

detect_architecture_symbols(
    ARCH wasm
    SYMBOLS
        "__EMSCRIPTEN__")

if (NOT DEFINED ARCHITECTURE)
    set(ARCHITECTURE "GENERIC")
    set(ARCHITECTURE_GENERIC 1)
    add_definitions(-DARCHITECTURE_GENERIC=1)
endif()

message(STATUS "[DetectArchitecture] Target architecture: ${ARCHITECTURE}")
