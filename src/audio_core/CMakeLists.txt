# SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# SPDX-FileCopyrightText: 2018 yuzu Emulator Project
# SPDX-License-Identifier: GPL-2.0-or-later

add_library(audio_core STATIC
    adsp/adsp.cpp
    adsp/adsp.h
    adsp/mailbox.h
    adsp/apps/audio_renderer.cpp
    adsp/apps/audio_renderer.h
    adsp/apps/opus.cpp
    adsp/apps/opus.h
    audio_core.cpp
    audio_core.h
    audio_event.h
    audio_event.cpp
    audio_render_manager.cpp
    audio_render_manager.h
    audio_in_manager.cpp
    audio_in_manager.h
    audio_out_manager.cpp
    audio_out_manager.h
    audio_manager.cpp
    audio_manager.h
    audio_renderer_parameter.h
    common.h
    device/audio_buffer.h
    device/audio_buffers.h
    device/device_session.cpp
    device/device_session.h
    in.cpp
    in.h
    opus.cpp
    opus.h
    out/audio_out.cpp
    out/audio_out.h
    out/audio_out_system.cpp
    out/audio_out_system.h
    renderer/audio_device.cpp
    renderer/audio_device.h
    renderer/audio_renderer.h
    renderer/audio_renderer.cpp
    renderer/behavior/behavior_info.cpp
    renderer/behavior/behavior_info.h
    renderer/behavior/info_updater.cpp
    renderer/behavior/info_updater.h
    renderer/command/data_source/adpcm.cpp
    renderer/command/data_source/adpcm.h
    renderer/command/data_source/decode.cpp
    renderer/command/data_source/decode.h
    renderer/command/data_source/pcm_float.cpp
    renderer/command/data_source/pcm_float.h
    renderer/command/data_source/pcm_int16.cpp
    renderer/command/data_source/pcm_int16.h
    renderer/command/effect/aux_.cpp
    renderer/command/effect/aux_.h
    renderer/command/effect/biquad_filter.cpp
    renderer/command/effect/biquad_filter.h
    renderer/command/effect/capture.cpp
    renderer/command/effect/capture.h
    renderer/command/effect/compressor.cpp
    renderer/command/effect/compressor.h
    renderer/command/effect/delay.cpp
    renderer/command/effect/delay.h
    renderer/command/effect/i3dl2_reverb.cpp
    renderer/command/effect/i3dl2_reverb.h
    renderer/command/effect/light_limiter.cpp
    renderer/command/effect/light_limiter.h
    renderer/command/effect/multi_tap_biquad_filter.cpp
    renderer/command/effect/multi_tap_biquad_filter.h
    renderer/command/effect/reverb.cpp
    renderer/command/effect/reverb.h
    renderer/command/mix.cpp
    renderer/command/mix.h
    renderer/command/performance.cpp
    renderer/command/performance.h
    renderer/command/resample.cpp
    renderer/command/resample.h
    renderer/dsp/xspe_dsp.h
    renderer/command/sink.cpp
    renderer/command/sink.h
    renderer/command/command_buffer.cpp
    renderer/command/command_buffer.h
    renderer/command/command_generator.cpp
    renderer/command/command_generator.h
    renderer/command/command_list_header.h
    renderer/command/command_processing_time_estimator.cpp
    renderer/command/command_processing_time_estimator.h
    renderer/command/commands.h
    renderer/command/icommand.h
    renderer/effect.cpp
    renderer/effect.h
    renderer/mix.cpp
    renderer/mix.h
    renderer/memory.cpp
    renderer/memory.h
    renderer/nodes.cpp
    renderer/nodes.h
    renderer/performance/detail_aspect.cpp
    renderer/performance/detail_aspect.h
    renderer/performance/entry_aspect.cpp
    renderer/performance/entry_aspect.h
    renderer/performance/performance_detail.h
    renderer/performance/performance_entry.h
    renderer/performance/performance_entry_addresses.h
    renderer/performance/performance_frame_header.h
    renderer/performance/performance_manager.cpp
    renderer/performance/performance_manager.h
    renderer/sink.cpp
    renderer/sink.h
    renderer/splitter/splitter_context.cpp
    renderer/splitter/splitter_context.h
    renderer/splitter/splitter_destinations_data.cpp
    renderer/splitter/splitter_destinations_data.h
    renderer/splitter/splitter_info.cpp
    renderer/splitter/splitter_info.h
    renderer/system.cpp
    renderer/system.h
    renderer/system_manager.cpp
    renderer/system_manager.h
    renderer/upsampler.cpp
    renderer/upsampler.h
    renderer/voice/voice_channel_resource.h
    renderer/voice/voice_context.cpp
    renderer/voice/voice_context.h
    renderer/voice/voice_info.cpp
    renderer/voice/voice_info.h
    renderer/voice/voice_state.h
    sink/null_sink.h
    sink/output_underrun.h
    sink/sink.h
    sink/sink_details.cpp
    sink/sink_details.h
    sink/sink_stream.cpp
    sink/sink_stream.h
    sink/sound_onset.h
)

if (MSVC)
    target_compile_options(audio_core PRIVATE
        /we4242
        /we4244
        /we4245
        /we4254
        /we4800
    )
else()
    target_compile_options(audio_core PRIVATE
        $<$<COMPILE_LANGUAGE:C,CXX>:-Wconversion>
        $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-sign-conversion>)
endif()

if (NOT MSVC)
    target_compile_options(audio_core PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>)
endif()

target_include_directories(audio_core PRIVATE ${OPUS_INCLUDE_DIRS})
target_link_libraries(audio_core PUBLIC common core Opus::opus)
target_link_libraries(audio_core PRIVATE xspe_engines)

if (ENABLE_CUBEB)
    target_sources(audio_core PRIVATE
        sink/cubeb_sink.cpp
        sink/cubeb_sink.h)

    target_link_libraries(audio_core PRIVATE cubeb::cubeb)
    target_compile_definitions(audio_core PRIVATE HAVE_CUBEB=1)
endif()

target_sources(audio_core PRIVATE
    sink/sdl3_sink.cpp
    sink/sdl3_sink.h)

target_link_libraries(audio_core PRIVATE SDL3::SDL3)
target_compile_definitions(audio_core PRIVATE HAVE_SDL3)

create_target_directory_groups(audio_core)
