# SPDX-FileCopyrightText: Copyright 2025 crueter
# SPDX-License-Identifier: LGPL-3.0-or-later

## UseCcache ##

# Adds an option to enable CCache and uses it if provided.
# Also does some debug info downgrading to make it easier.
# Credit to DraVee for his work on this

option(USE_CCACHE "Use ccache for compilation" OFF)
set(CCACHE_PATH "ccache" CACHE STRING "Path to ccache binary")
if(USE_CCACHE)
    find_program(CCACHE_BINARY ${CCACHE_PATH})
    if(CCACHE_BINARY)
        message(STATUS "[UseCcache] Found ccache at: ${CCACHE_BINARY}")
        # Same settings .github/actions/setup-build exports. ccache makes paths under
        # base_dir relative to the build directory before hashing, and keeps the working
        # directory and the compiler timestamp out of the key, so checkouts of the same
        # revision in different worktrees share entries instead of compiling twice.
        set(CCACHE_ENV
            "CCACHE_BASEDIR=${CMAKE_SOURCE_DIR}"
            "CCACHE_NOHASHDIR=true"
            "CCACHE_COMPILERCHECK=content")
        # Fedora and Debian install ccache as the compiler itself. Wrapping that in
        # ccache again would cache the same compile twice, so only set the environment.
        get_filename_component(CCACHE_COMPILER_REAL "${CMAKE_CXX_COMPILER}" REALPATH)
        get_filename_component(CCACHE_BINARY_REAL "${CCACHE_BINARY}" REALPATH)
        if(CCACHE_COMPILER_REAL STREQUAL CCACHE_BINARY_REAL)
            set(CMAKE_C_COMPILER_LAUNCHER "${CMAKE_COMMAND}" -E env ${CCACHE_ENV})
            set(CMAKE_CXX_COMPILER_LAUNCHER "${CMAKE_COMMAND}" -E env ${CCACHE_ENV})
        else()
            set(CMAKE_C_COMPILER_LAUNCHER
                "${CMAKE_COMMAND}" -E env ${CCACHE_ENV} "${CCACHE_BINARY}")
            set(CMAKE_CXX_COMPILER_LAUNCHER
                "${CMAKE_COMMAND}" -E env ${CCACHE_ENV} "${CCACHE_BINARY}")
        endif()
    else()
        message(WARNING "[UseCcache] USE_CCACHE enabled, but no "
            "executable found at: ${CCACHE_PATH}; building without a cache")
    endif()
    # Follow SCCache recommendations:
    # <https://github.com/mozilla/sccache/blob/main/README.md?plain=1#L144>
    if(WIN32)
        string(REPLACE "/Zi" "/Z7" CMAKE_CXX_FLAGS_DEBUG
            "${CMAKE_CXX_FLAGS_DEBUG}")
        string(REPLACE "/Zi" "/Z7" CMAKE_C_FLAGS_DEBUG
            "${CMAKE_C_FLAGS_DEBUG}")
        string(REPLACE "/Zi" "/Z7" CMAKE_CXX_FLAGS_RELWITHDEBINFO
            "${CMAKE_CXX_FLAGS_RELWITHDEBINFO}")
        string(REPLACE "/Zi" "/Z7" CMAKE_C_FLAGS_RELWITHDEBINFO
            "${CMAKE_C_FLAGS_RELWITHDEBINFO}")
    endif()
endif()
