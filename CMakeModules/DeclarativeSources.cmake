# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)

set(DECLARATIVE_GENERATED_DIR "${PROJECT_BINARY_DIR}/generated")
set(DECLARATIVE_CODEGEN_DIR "${PROJECT_SOURCE_DIR}/tools/codegen")

function(generate_declarative)
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" -I ${ARGN}
        COMMAND_ERROR_IS_FATAL ANY)
endfunction()

function(generate_settings source output)
    generate_declarative("${DECLARATIVE_CODEGEN_DIR}/settings.py"
        "${PROJECT_SOURCE_DIR}/${source}" "${DECLARATIVE_GENERATED_DIR}/${output}" ${ARGN})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${PROJECT_SOURCE_DIR}/${source}")
endfunction()

file(GLOB declarative_codegen CONFIGURE_DEPENDS "${DECLARATIVE_CODEGEN_DIR}/*.py")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${declarative_codegen})

generate_settings(src/common/settings.lisp common/settings_values.inc
    --declarations "${DECLARATIVE_GENERATED_DIR}/common"
    --translations "${DECLARATIVE_GENERATED_DIR}/qt_common/config/settings_translations.inc")
generate_settings(src/qt_common/config/uisettings.lisp qt_common/config/uisettings_values.inc
    --translations "${DECLARATIVE_GENERATED_DIR}/qt_common/config/uisettings_translations.inc"
    --scope UISettings)
generate_declarative("${DECLARATIVE_CODEGEN_DIR}/qt_tables.py"
    "${PROJECT_SOURCE_DIR}/src/qt_common/config/ui_tables.lisp"
    "${DECLARATIVE_GENERATED_DIR}/qt_common/config/ui_tables.inc")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/qt_common/config/ui_tables.lisp")
generate_declarative("${DECLARATIVE_CODEGEN_DIR}/input_buttons.py"
    "${PROJECT_SOURCE_DIR}/src/yuzu/configuration/input_buttons.lisp"
    "${DECLARATIVE_GENERATED_DIR}/yuzu/configuration/input_buttons.inc")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/yuzu/configuration/input_buttons.lisp")
generate_declarative("${DECLARATIVE_CODEGEN_DIR}/hd_rumble_options.py"
    "${PROJECT_SOURCE_DIR}/src/yuzu/configuration/hd_rumble_options.lisp"
    "${DECLARATIVE_GENERATED_DIR}/yuzu/configuration/hd_rumble_options.inc")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/yuzu/configuration/hd_rumble_options.lisp")
generate_declarative("${DECLARATIVE_CODEGEN_DIR}/main_window_ui.py"
    "${PROJECT_SOURCE_DIR}/src/yuzu/main_window.lisp"
    "${DECLARATIVE_GENERATED_DIR}/yuzu/main_window_ui.inc")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/yuzu/main_window.lisp")
generate_declarative("${DECLARATIVE_CODEGEN_DIR}/settings_pages.py"
    "${PROJECT_SOURCE_DIR}/src/yuzu/configuration/settings_pages.lisp"
    "${DECLARATIVE_GENERATED_DIR}/yuzu/configuration/settings_pages.inc")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/yuzu/configuration/settings_pages.lisp")
generate_declarative("${DECLARATIVE_CODEGEN_DIR}/software_keyboard.py"
    "${PROJECT_SOURCE_DIR}/src/yuzu/applets/software_keyboard.lisp"
    "${DECLARATIVE_GENERATED_DIR}/yuzu/applets/software_keyboard.inc")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/yuzu/applets/software_keyboard.lisp")
generate_declarative("${DECLARATIVE_CODEGEN_DIR}/network_messages.py"
    "${PROJECT_SOURCE_DIR}/src/yuzu/multiplayer/network_messages.lisp"
    "${DECLARATIVE_GENERATED_DIR}/yuzu/multiplayer/network_messages.h.inc"
    "${DECLARATIVE_GENERATED_DIR}/yuzu/multiplayer/network_messages.inc")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/yuzu/multiplayer/network_messages.lisp")
generate_declarative("${DECLARATIVE_CODEGEN_DIR}/game_list_tables.py"
    "${PROJECT_SOURCE_DIR}/src/yuzu/game/game_list.lisp"
    "${DECLARATIVE_GENERATED_DIR}/yuzu/game/game_list_tables.inc")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/yuzu/game/game_list.lisp")
set(DECLARATIVE_QT_TRANSLATION_SOURCES
    "${DECLARATIVE_GENERATED_DIR}/qt_common/config/settings_translations.inc"
    "${DECLARATIVE_GENERATED_DIR}/qt_common/config/uisettings_translations.inc"
    "${DECLARATIVE_GENERATED_DIR}/qt_common/config/ui_tables.inc"
    "${DECLARATIVE_GENERATED_DIR}/yuzu/configuration/input_buttons.inc"
    "${DECLARATIVE_GENERATED_DIR}/yuzu/main_window_ui.inc"
    "${DECLARATIVE_GENERATED_DIR}/yuzu/configuration/settings_pages.inc"
    "${DECLARATIVE_GENERATED_DIR}/yuzu/applets/software_keyboard.inc"
    "${DECLARATIVE_GENERATED_DIR}/yuzu/multiplayer/network_messages.inc"
    "${DECLARATIVE_GENERATED_DIR}/yuzu/game/game_list_tables.inc")
generate_settings(src/android/app/src/main/jni/android_settings.lisp android_settings_values.inc)

AddJsonPackage(NAME xspe DOWNLOAD_ONLY)
generate_declarative("${DECLARATIVE_CODEGEN_DIR}/ipc.py"
    --xspe "${xspe_SOURCE_DIR}"
    --output "${DECLARATIVE_GENERATED_DIR}/core/hle/service/xspe")

file(GLOB_RECURSE declarative_services CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/core/hle/service/*.lisp")
generate_declarative("${DECLARATIVE_CODEGEN_DIR}/ctors.py"
    --root "${PROJECT_SOURCE_DIR}/src"
    --output "${DECLARATIVE_GENERATED_DIR}"
    ${declarative_services})
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${declarative_services})

generate_declarative("${DECLARATIVE_CODEGEN_DIR}/svc.py"
    --table "${xspe_SOURCE_DIR}/src/os/horizon/gen/svc.lisp"
    --output "${DECLARATIVE_GENERATED_DIR}/core/hle/kernel")

foreach(declarations IN ITEMS types version)
    generate_declarative("${DECLARATIVE_CODEGEN_DIR}/hos.py"
        --input "${xspe_SOURCE_DIR}/src/os/horizon/kernel/${declarations}.lisp"
        --output "${DECLARATIVE_GENERATED_DIR}/core/hle/kernel/svc_${declarations}.inc")
endforeach()

generate_declarative("${DECLARATIVE_CODEGEN_DIR}/hos.py"
    --input "${xspe_SOURCE_DIR}/src/os/horizon/kernel/results.lisp"
    --output "${DECLARATIVE_GENERATED_DIR}/core/hle/results")

generate_declarative("${DECLARATIVE_CODEGEN_DIR}/vulkan.py"
    --xspe "${xspe_SOURCE_DIR}"
    --output "${DECLARATIVE_GENERATED_DIR}")

generate_declarative("${DECLARATIVE_CODEGEN_DIR}/nvn.py"
    --xspe "${xspe_SOURCE_DIR}"
    --functions "${PROJECT_SOURCE_DIR}/src/video_core/nvn/nvn_functions.inc"
    --output "${DECLARATIVE_GENERATED_DIR}/video_core/nvn")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/video_core/nvn/nvn_functions.inc")

generate_declarative("${DECLARATIVE_CODEGEN_DIR}/nvsass.py"
    --xspe "${xspe_SOURCE_DIR}"
    --output "${DECLARATIVE_GENERATED_DIR}/shader_recompiler/frontend")
file(GLOB declarative_nvsass CONFIGURE_DEPENDS
    "${xspe_SOURCE_DIR}/src/isa/nvsass/gen/sm53-enc.lisp"
    "${xspe_SOURCE_DIR}/src/isa/nvsass/gen/sm86-enc.lisp"
    "${xspe_SOURCE_DIR}/src/isa/nvsass/sass128*.lisp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${declarative_nvsass}
    "${PROJECT_SOURCE_DIR}/src/shader_recompiler/frontend/ir/ir_emitter.h")

file(GLOB declarative_sm53_ir CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/shader_recompiler/frontend/maxwell/translate/ir/*.lisp")
if (declarative_sm53_ir)
    list(SORT declarative_sm53_ir)
    generate_declarative("${DECLARATIVE_CODEGEN_DIR}/shader_ir.py"
        --arch sm53
        --check-complete
        --xspe "${xspe_SOURCE_DIR}"
        --ir-emitter "${PROJECT_SOURCE_DIR}/src/shader_recompiler/frontend/ir/ir_emitter.h"
        --root "${PROJECT_SOURCE_DIR}/src"
        --output "${DECLARATIVE_GENERATED_DIR}/shader_recompiler/frontend/maxwell/ir"
        ${declarative_sm53_ir})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        ${declarative_sm53_ir})
endif()

file(GLOB declarative_sm86_ir CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/shader_recompiler/frontend/ampere/translate/ir/*.lisp")
if (declarative_sm86_ir)
    list(SORT declarative_sm86_ir)
    generate_declarative("${DECLARATIVE_CODEGEN_DIR}/shader_ir.py"
        --arch sm86
        --check-complete
        --visitor-header "${PROJECT_SOURCE_DIR}/src/shader_recompiler/frontend/ampere/translate/impl/impl.h"
        --xspe "${xspe_SOURCE_DIR}"
        --ir-emitter "${PROJECT_SOURCE_DIR}/src/shader_recompiler/frontend/ir/ir_emitter.h"
        --root "${PROJECT_SOURCE_DIR}/src"
        --output "${DECLARATIVE_GENERATED_DIR}/shader_recompiler/frontend/ampere/ir"
        ${declarative_sm86_ir})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        ${declarative_sm86_ir}
        "${PROJECT_SOURCE_DIR}/src/shader_recompiler/frontend/ampere/translate/impl/impl.h")
endif()

set(ctil_build "${PROJECT_BINARY_DIR}/ctil")
set(ctil_host_args)
if (WIN32 AND NOT CMAKE_CROSSCOMPILING)
    set(ctil_build "${PROJECT_BINARY_DIR}/ctil-ninja")
    get_filename_component(ctil_compiler_dir "${CMAKE_C_COMPILER}" DIRECTORY)
    find_program(CTIL_HOST_CLANG NAMES clang HINTS "${ctil_compiler_dir}" REQUIRED)
    list(APPEND ctil_host_args -G Ninja "-DCMAKE_C_COMPILER=${CTIL_HOST_CLANG}")
endif()
if (EXISTS "${ctil_build}/CMakeCache.txt")
    load_cache("${ctil_build}" READ_WITH_PREFIX ctil_cached_ CMAKE_HOME_DIRECTORY)
    if (NOT ctil_cached_CMAKE_HOME_DIRECTORY STREQUAL "${xspe_SOURCE_DIR}/tools/ctil/host")
        file(REMOVE_RECURSE "${ctil_build}")
    endif()
endif()
execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${xspe_SOURCE_DIR}/tools/ctil/host" -B "${ctil_build}"
        ${ctil_host_args}
    OUTPUT_QUIET
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(
    COMMAND "${CMAKE_COMMAND}" --build "${ctil_build}" --config RelWithDebInfo --target ctil1
    OUTPUT_VARIABLE ctil_build_output
    ERROR_VARIABLE ctil_build_output
    RESULT_VARIABLE ctil_build_result)
if (NOT ctil_build_result STREQUAL "0")
    message(FATAL_ERROR "Building the ctil host tool failed (${ctil_build_result}):\n${ctil_build_output}")
endif()
file(GLOB_RECURSE ctil_programs "${ctil_build}/ctil/ctil1" "${ctil_build}/ctil/ctil1.exe")
list(GET ctil_programs 0 ctil_program)

function(generate_xspe_engine engine prefix entries output)
    generate_declarative("${DECLARATIVE_CODEGEN_DIR}/ctil.py"
        --ctil "${ctil_program}"
        --xspe "${xspe_SOURCE_DIR}"
        --engine ${engine}
        --prefix ${prefix}
        --entries "${PROJECT_SOURCE_DIR}/${entries}"
        --output "${DECLARATIVE_GENERATED_DIR}/${output}"
        ${ARGN})
    set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${PROJECT_SOURCE_DIR}/${entries}")
endfunction()

generate_xspe_engine(texfmt xspe src/video_core/textures/texfmt.lisp video_core/textures/xspe_texfmt.c
    --source lib/texfmt/bc.lisp
    --source lib/texfmt/astc.lisp)
generate_xspe_engine(nvdec xspe_nvdec src/video_core/host1x/nvdec.lisp video_core/host1x/xspe_nvdec.c
    --extract os/horizon/service/nvdrv.lisp
        *nvdec-hdr-buf* *nvdec-rbsp* *nvdec-zig4* *nvdec-zig8*
        nvdec-bw-bit nvdec-bw-bits nvdec-bw-ue nvdec-bw-se nvdec-bw-end nvdec-bw-scaling-list
        nvdec-h264-nal-unit nvdec-h264-compose-ps nvdec-vp8-header)

generate_xspe_engine(audio xspe_audio src/audio_core/renderer/dsp/dsp.lisp audio_core/renderer/dsp/xspe_dsp.c
    --source "${PROJECT_SOURCE_DIR}/src/audio_core/renderer/dsp/dsp_state.lisp"
    --extract os/horizon/service/audrdsp.lisp
        ard-bessel-i0 ard-define-luts ard-tap ard-resample ard-adpcm)
set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/audio_core/renderer/dsp/dsp_state.lisp")

set(EGLANTINE_PL_FONT_DIR "" CACHE PATH
    "Folder holding the shared font files pinned in xspe's cpmfile.json; empty downloads them")

function(generate_xspe_fonts output)
    include("${xspe_SOURCE_DIR}/cmake/cpmfile.cmake")
    file(READ "${xspe_SOURCE_DIR}/cpmfile.json" pins)
    set(fonts "")
    foreach(spec IN ITEMS
            "noto-sans-jp-subset/NotoSansJP-Subset.ttf"
            "noto-sans-sc-subset/NotoSansSC-Subset.ttf"
            "noto-sans-tc-subset/NotoSansTC-Subset.ttf"
            "noto-sans-kr-subset/NotoSansKR-Subset.ttf"
            "yuzu-oss-extension/font_nintendo_extended.cpp"
            "noto-sans/NotoSans-Regular.ttf")
        get_filename_component(key "${spec}" DIRECTORY)
        get_filename_component(name "${spec}" NAME)
        if(EGLANTINE_PL_FONT_DIR)
            set(font "${EGLANTINE_PL_FONT_DIR}/${name}")
        else()
            xspe_cpm_file("${pins}" ${key} font "the shared fonts cannot be generated")
        endif()
        if(NOT EXISTS "${font}")
            message(FATAL_ERROR "Shared font file ${name} is missing. Connect to the network, "
                "or set EGLANTINE_PL_FONT_DIR to a folder that holds it.")
        endif()
        list(APPEND fonts "${font}")
    endforeach()

    set(host "${PROJECT_BINARY_DIR}/plfont")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${DECLARATIVE_CODEGEN_DIR}/plfont_host" -B "${host}"
            "-DPLFONT_SOURCE=${xspe_SOURCE_DIR}/tools/plfont/plfont.c"
        OUTPUT_QUIET
        COMMAND_ERROR_IS_FATAL ANY)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --build "${host}" --config RelWithDebInfo --target plfont
        OUTPUT_QUIET
        COMMAND_ERROR_IS_FATAL ANY)
    file(GLOB programs "${host}/bin/plfont" "${host}/bin/plfont.exe")
    list(GET programs 0 program)

    set(plfont_fonts ${fonts})
    list(POP_BACK plfont_fonts fallback)

    set(numeric "")
    if(MSVC)
        set(numeric --numeric)
    endif()
    generate_declarative("${DECLARATIVE_CODEGEN_DIR}/plfont.py"
        --plfont "${program}"
        --output "${DECLARATIVE_GENERATED_DIR}/${output}"
        --fallback "${fallback}"
        ${numeric}
        ${plfont_fonts})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        ${fonts}
        "${xspe_SOURCE_DIR}/tools/plfont/plfont.c"
        "${DECLARATIVE_CODEGEN_DIR}/plfont_host/CMakeLists.txt")
endfunction()

generate_xspe_fonts(core/file_sys/system_archive/xspe_plfont.c)

generate_declarative("${DECLARATIVE_CODEGEN_DIR}/constants.py"
    --declarations "${PROJECT_SOURCE_DIR}/src/core/constants.lisp"
    --output "${DECLARATIVE_GENERATED_DIR}/core/constants_data.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/core/constants.lisp")

include_directories("${DECLARATIVE_GENERATED_DIR}")
