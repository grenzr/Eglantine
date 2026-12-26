# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

function(enable_git_hooks source_dir)
    if (DEFINED ENV{CI} OR NOT EXISTS "${source_dir}/.git" OR NOT EXISTS "${source_dir}/hooks/pre-push")
        return()
    endif()

    find_program(EGLANTINE_GIT git)
    mark_as_advanced(EGLANTINE_GIT)
    if (NOT EGLANTINE_GIT)
        return()
    endif()

    set(manual "Turn the local checks on with 'git config core.hooksPath hooks'. See docs/developer/local-checks.mdx.")

    execute_process(COMMAND "${EGLANTINE_GIT}" config --get core.hooksPath
        WORKING_DIRECTORY "${source_dir}"
        OUTPUT_VARIABLE current OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
        RESULT_VARIABLE result)
    if (result EQUAL 0)
        if (NOT current STREQUAL "hooks" AND NOT current STREQUAL "${source_dir}/hooks")
            message(STATUS "Git hooks: keeping your core.hooksPath (${current}). ${manual}")
        endif()
        return()
    endif()

    execute_process(COMMAND "${EGLANTINE_GIT}" rev-parse --path-format=absolute --git-common-dir
        WORKING_DIRECTORY "${source_dir}"
        OUTPUT_VARIABLE git_dir OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
        RESULT_VARIABLE result)
    if (NOT result EQUAL 0)
        message(STATUS "Git hooks: git could not read this checkout. ${manual}")
        return()
    endif()

    file(GLOB existing "${git_dir}/hooks/*")
    foreach (hook IN LISTS existing)
        if (IS_DIRECTORY "${hook}" OR hook MATCHES "\\.sample$")
            continue()
        endif()
        file(READ "${hook}" content)
        if (NOT content MATCHES "Enforce yuzu's whitespace policy|eglantine-checkout-guard")
            message(STATUS "Git hooks: keeping your own hook ${hook}. ${manual}")
            return()
        endif()
    endforeach()

    foreach (setting "eglantine.allowWorktrees;true" "core.hooksPath;hooks")
        execute_process(COMMAND "${EGLANTINE_GIT}" config --local ${setting}
            WORKING_DIRECTORY "${source_dir}" ERROR_QUIET RESULT_VARIABLE result)
        if (NOT result EQUAL 0)
            message(STATUS "Git hooks: could not change the git settings. ${manual}")
            return()
        endif()
    endforeach()
    message(STATUS "Git hooks: turned on the local checks before commits and pushes. "
        "Optional extra setup: docs/developer/local-checks.mdx")
endfunction()
