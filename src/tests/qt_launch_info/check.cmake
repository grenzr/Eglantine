# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

if(NOT EGLANTINE)
    message(FATAL_ERROR "Pass -DEGLANTINE=<path to eglantine>")
endif()

function(expect_output expected)
    cmake_parse_arguments(PARSE_ARGV 1 check "" "NOT" "ARGS")
    execute_process(COMMAND "${EGLANTINE}" ${check_ARGS}
                    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error
                    TIMEOUT 60)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "eglantine ${check_ARGS} exited with ${result}\nstdout:\n${output}\nstderr:\n${error}")
    endif()
    string(FIND "${output}" "${expected}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "eglantine ${check_ARGS} printed no '${expected}'\nstdout:\n${output}\nstderr:\n${error}")
    endif()
    if(check_NOT)
        string(FIND "${output}" "${check_NOT}" position)
        if(NOT position EQUAL -1)
            message(FATAL_ERROR "eglantine ${check_ARGS} printed '${check_NOT}'\nstdout:\n${output}")
        endif()
    endif()
    message(STATUS "eglantine ${check_ARGS}: ok")
endfunction()

set(help "Display this help and exit")
set(ENV{QT_QPA_PLATFORM} offscreen)
expect_output("${help}" ARGS --help)
expect_output("${help}" ARGS -h)
expect_output("Eglantine " NOT "${help}" ARGS --version)
expect_output("Eglantine " NOT "${help}" ARGS -v)
expect_output("Eglantine " NOT "${help}" ARGS -platform offscreen -stylesheet none.qss --version)
expect_output("Eglantine " NOT "${help}" ARGS -style fusion --version)

if(CMAKE_HOST_UNIX AND NOT CMAKE_HOST_APPLE)
    set(ENV{QT_QPA_PLATFORM} xcb)
    set(ENV{DISPLAY} :255)
    unset(ENV{WAYLAND_DISPLAY})
    expect_output("${help}" ARGS --help)
    expect_output("Eglantine " NOT "${help}" ARGS --version)
endif()
