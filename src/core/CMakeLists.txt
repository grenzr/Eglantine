# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# SPDX-FileCopyrightText: 2018 yuzu Emulator Project
# SPDX-License-Identifier: GPL-2.0-or-later

add_library(core STATIC
    arm/arm_interface.cpp
    arm/arm_interface.h
    arm/stall_gate.h
    arm/debug.cpp
    arm/debug.h
    arm/exclusive_monitor.cpp
    arm/exclusive_monitor.h
    arm/symbols.cpp
    arm/symbols.h
    constants.h
    constants.lisp
    core.cpp
    core.h
    game_settings.cpp
    game_settings.h
    core_timing.cpp
    core_timing.h
    vr/camera_hook.cpp
    vr/camera_hook.h
    vr/control_server.cpp
    vr/control_server.h
    vr/memory_scanner.cpp
    vr/memory_scanner.h
    vr/pose_source.cpp
    vr/pose_source.h
    vr/vr_net.cpp
    vr/vr_net.h
    vr/vr_types.h
    host_wait_margin.h
    cpu_manager.cpp
    cpu_manager.h
    late_frame_watch.cpp
    late_frame_watch.h
    launch_params.cpp
    launch_params.h
    savestate/core_timing_state.cpp
    savestate/core_timing_state.h
    savestate/cpu_state.cpp
    savestate/cpu_state.h
    savestate/driver_globals.cpp
    savestate/gpu_state.cpp
    savestate/gpu_state.h
    savestate/driver_globals.h
    savestate/enabled.cpp
    savestate/enabled.h
    savestate/kernel_state.cpp
    savestate/kernel_state.h
    savestate/nvn_state.cpp
    savestate/nvn_state.h
    savestate/page_table_state.cpp
    savestate/page_table_state.h
    savestate/exception_boundary.cpp
    savestate/exception_boundary.h
    savestate/process_memory.cpp
    savestate/process_memory.h
    savestate/savestate.cpp
    savestate/savestate.h
    savestate/service_inventory.cpp
    savestate/service_inventory.h
    savestate/service_state.cpp
    savestate/service_state.h
    savestate/service_state_blobs.h
    crypto/aes_util.cpp
    crypto/aes_util.h
    crypto/ctr_encryption_layer.cpp
    crypto/ctr_encryption_layer.h
    crypto/encryption_layer.cpp
    crypto/encryption_layer.h
    crypto/key_manager.cpp
    crypto/key_manager.h
    crypto/ncz_decompressor.cpp
    crypto/ncz_decompressor.h
    crypto/partition_data_manager.cpp
    crypto/partition_data_manager.h
    crypto/sha_util.cpp
    crypto/sha_util.h
    crypto/xspe_crypto.cpp
    crypto/xspe_crypto.h
    crypto/xts_encryption_layer.cpp
    crypto/xts_encryption_layer.h
    debugger/debugger.cpp
    debugger/debugger.h
    debugger/debugger_interface.h
    debugger/det_log.cpp
    debugger/det_log.h
    debugger/gdbstub.cpp
    debugger/gdbstub.h
    debugger/gdbstub_arch.cpp
    debugger/gdbstub_arch.h
    debugger/mapped_range_hook.h
    debugger/nx2_debug_server.cpp
    debugger/nx2_debug_server.h
    debugger/nx2_debug_tools.cpp
    debugger/nx2_debug_tools.h
    debugger/trace_hooks.h
    device_memory.cpp
    device_memory.h
    device_memory_manager.h
    device_memory_manager.inc
    file_sys/bis_factory.cpp
    file_sys/bis_factory.h
    file_sys/card_image.cpp
    file_sys/card_image.h
    file_sys/common_funcs.h
    file_sys/content_archive.cpp
    file_sys/content_archive.h
    file_sys/control_metadata.cpp
    file_sys/control_metadata.h
    file_sys/decrypted_nca.cpp
    file_sys/decrypted_nca.h
    file_sys/errors.h
    file_sys/fs_directory.h
    file_sys/fs_file.h
    file_sys/fs_filesystem.h
    file_sys/fs_memory_management.h
    file_sys/fs_operate_range.h
    file_sys/fs_path.h
    file_sys/fs_path_utility.h
    file_sys/fs_save_data_types.h
    file_sys/fs_string_util.h
    file_sys/fsa.h
    file_sys/fsmitm_romfsbuild.cpp
    file_sys/fsmitm_romfsbuild.h
    file_sys/fssrv.h
    file_sys/fssystem/fs_i_storage.h
    file_sys/fssystem/fs_types.h
    file_sys/fssystem/fssystem_aes_ctr_counter_extended_storage.cpp
    file_sys/fssystem/fssystem_aes_ctr_counter_extended_storage.h
    file_sys/fssystem/fssystem_aes_ctr_storage.cpp
    file_sys/fssystem/fssystem_aes_ctr_storage.h
    file_sys/fssystem/fssystem_aes_xts_storage.cpp
    file_sys/fssystem/fssystem_aes_xts_storage.h
    file_sys/fssystem/fssystem_alignment_matching_storage.h
    file_sys/fssystem/fssystem_alignment_matching_storage_impl.cpp
    file_sys/fssystem/fssystem_alignment_matching_storage_impl.h
    file_sys/fssystem/fssystem_bucket_tree.cpp
    file_sys/fssystem/fssystem_bucket_tree.h
    file_sys/fssystem/fssystem_bucket_tree_utils.h
    file_sys/fssystem/fssystem_compressed_storage.h
    file_sys/fssystem/fssystem_compression_common.h
    file_sys/fssystem/fssystem_compression_configuration.cpp
    file_sys/fssystem/fssystem_compression_configuration.h
    file_sys/fssystem/fssystem_crypto_configuration.cpp
    file_sys/fssystem/fssystem_crypto_configuration.h
    file_sys/fssystem/fssystem_hierarchical_integrity_verification_storage.cpp
    file_sys/fssystem/fssystem_hierarchical_integrity_verification_storage.h
    file_sys/fssystem/fssystem_hierarchical_sha3_storage.cpp
    file_sys/fssystem/fssystem_hierarchical_sha3_storage.h
    file_sys/fssystem/fssystem_hierarchical_sha256_storage.cpp
    file_sys/fssystem/fssystem_hierarchical_sha256_storage.h
    file_sys/fssystem/fssystem_indirect_storage.cpp
    file_sys/fssystem/fssystem_indirect_storage.h
    file_sys/fssystem/fssystem_integrity_romfs_storage.cpp
    file_sys/fssystem/fssystem_integrity_romfs_storage.h
    file_sys/fssystem/fssystem_integrity_verification_storage.cpp
    file_sys/fssystem/fssystem_integrity_verification_storage.h
    file_sys/fssystem/fssystem_memory_resource_buffer_hold_storage.h
    file_sys/fssystem/fssystem_nca_file_system_driver.cpp
    file_sys/fssystem/fssystem_nca_file_system_driver.h
    file_sys/fssystem/fssystem_nca_header.cpp
    file_sys/fssystem/fssystem_nca_header.h
    file_sys/fssystem/fssystem_nca_reader.cpp
    file_sys/fssystem/fssystem_sparse_storage.cpp
    file_sys/fssystem/fssystem_sparse_storage.h
    file_sys/fssystem/fssystem_switch_storage.h
    file_sys/fssystem/fssystem_utility.cpp
    file_sys/fssystem/fssystem_utility.h
    file_sys/ips_layer.cpp
    file_sys/ips_layer.h
    file_sys/kernel_executable.cpp
    file_sys/kernel_executable.h
    file_sys/nca_metadata.cpp
    file_sys/nca_metadata.h
    file_sys/partition_filesystem.cpp
    file_sys/partition_filesystem.h
    file_sys/xspe_pfs.h
    file_sys/patch_manager.cpp
    file_sys/patch_manager.h
    file_sys/program_metadata.cpp
    file_sys/program_metadata.h
    file_sys/registered_cache.cpp
    file_sys/registered_cache.h
    file_sys/nup_container.cpp
    file_sys/nup_container.h
    file_sys/music_extract.cpp
    file_sys/music_extract.h
    file_sys/nup_writer.cpp
    file_sys/nup_writer.h
    file_sys/nup_extract.cpp
    file_sys/extraction_boundary.cpp
    file_sys/extraction_boundary.h
    file_sys/romfs.cpp
    file_sys/romfs.h
    file_sys/romfs_factory.cpp
    file_sys/romfs_factory.h
    file_sys/savedata_factory.cpp
    file_sys/savedata_factory.h
    file_sys/sdmc_factory.cpp
    file_sys/sdmc_factory.h
    file_sys/submission_package.cpp
    file_sys/submission_package.h
    file_sys/system_archive.cpp
    file_sys/system_archive.h
    file_sys/vfs/vfs.cpp
    file_sys/vfs/vfs.h
    file_sys/vfs/vfs_cached.cpp
    file_sys/vfs/vfs_cached.h
    file_sys/vfs/vfs_concat.cpp
    file_sys/vfs/vfs_concat.h
    file_sys/vfs/vfs_layered.cpp
    file_sys/vfs/vfs_layered.h
    file_sys/vfs/vfs_offset.cpp
    file_sys/vfs/vfs_offset.h
    file_sys/vfs/vfs_read_part.h
    file_sys/vfs/vfs_real.cpp
    file_sys/vfs/vfs_real.h
    file_sys/vfs/vfs_static.h
    file_sys/vfs/vfs_types.h
    file_sys/vfs/vfs_vector.cpp
    file_sys/vfs/vfs_vector.h
    file_sys/xts_archive.cpp
    file_sys/xts_archive.h
    file_sys/zstd_seek.cpp
    file_sys/zstd_seek.h
    frontend/applets/cabinet.cpp
    frontend/applets/cabinet.h
    frontend/applets/controller.cpp
    frontend/applets/controller.h
    frontend/applets/error.cpp
    frontend/applets/error.h
    frontend/applets/general.cpp
    frontend/applets/general.h
    frontend/applets/mii_edit.cpp
    frontend/applets/mii_edit.h
    frontend/applets/net_connect.cpp
    frontend/applets/net_connect.h
    frontend/applets/profile_select.cpp
    frontend/applets/profile_select.h
    frontend/applets/software_keyboard.cpp
    frontend/applets/software_keyboard.h
    frontend/applets/web_browser.cpp
    frontend/applets/web_browser.h
    frontend/emu_window.cpp
    frontend/emu_window.h
    frontend/framebuffer_layout.cpp
    frontend/framebuffer_layout.h
    frontend/graphics_context.h
    hle/api_version.h
    hle/ipc.h
    hle/kernel/board.cpp
    hle/kernel/board.h
    hle/kernel/code_set.cpp
    hle/kernel/code_set.h
    hle/kernel/global_scheduler_context.cpp
    hle/kernel/global_scheduler_context.h
    hle/kernel/init/init_slab_setup.cpp
    hle/kernel/init/init_slab_setup.h
    hle/kernel/initial_process.h
    hle/kernel/k_address_arbiter.cpp
    hle/kernel/k_address_arbiter.h
    hle/kernel/k_address_space_info.cpp
    hle/kernel/k_address_space_info.h
    hle/kernel/k_affinity_mask.h
    hle/kernel/k_auto_object.cpp
    hle/kernel/k_auto_object.h
    hle/kernel/k_auto_object_container.cpp
    hle/kernel/k_auto_object_container.h
    hle/kernel/k_capabilities.cpp
    hle/kernel/k_capabilities.h
    hle/kernel/k_class_token.cpp
    hle/kernel/k_class_token.h
    hle/kernel/k_client_port.cpp
    hle/kernel/k_client_port.h
    hle/kernel/k_client_session.cpp
    hle/kernel/k_client_session.h
    hle/kernel/k_code_memory.cpp
    hle/kernel/k_code_memory.h
    hle/kernel/k_condition_variable.cpp
    hle/kernel/k_condition_variable.h
    hle/kernel/k_debug.h
    hle/kernel/k_device_address_space.cpp
    hle/kernel/k_device_address_space.h
    hle/kernel/k_dynamic_page_manager.h
    hle/kernel/k_dynamic_resource_manager.h
    hle/kernel/k_dynamic_slab_heap.h
    hle/kernel/k_event.cpp
    hle/kernel/k_event.h
    hle/kernel/k_event_info.h
    hle/kernel/k_handle_table.cpp
    hle/kernel/k_handle_table.h
    hle/kernel/k_hardware_timer.cpp
    hle/kernel/k_hardware_timer.h
    hle/kernel/k_hardware_timer_base.h
    hle/kernel/k_interrupt_manager.cpp
    hle/kernel/k_interrupt_manager.h
    hle/kernel/k_light_client_session.cpp
    hle/kernel/k_light_client_session.h
    hle/kernel/k_light_condition_variable.cpp
    hle/kernel/k_light_condition_variable.h
    hle/kernel/k_light_lock.cpp
    hle/kernel/k_light_lock.h
    hle/kernel/k_light_server_session.cpp
    hle/kernel/k_light_server_session.h
    hle/kernel/k_light_session.cpp
    hle/kernel/k_light_session.h
    hle/kernel/k_memory_block.h
    hle/kernel/k_memory_block_manager.cpp
    hle/kernel/k_memory_block_manager.h
    hle/kernel/k_memory_layout.cpp
    hle/kernel/k_memory_layout.h
    hle/kernel/k_memory_manager.cpp
    hle/kernel/k_memory_manager.h
    hle/kernel/k_memory_region.h
    hle/kernel/k_memory_region_type.h
    hle/kernel/k_object_name.cpp
    hle/kernel/k_object_name.h
    hle/kernel/k_page_bitmap.h
    hle/kernel/k_page_buffer.cpp
    hle/kernel/k_page_buffer.h
    hle/kernel/k_page_group.cpp
    hle/kernel/k_page_group.h
    hle/kernel/k_page_heap.cpp
    hle/kernel/k_page_heap.h
    hle/kernel/k_page_table.h
    hle/kernel/k_page_table_base.cpp
    hle/kernel/k_page_table_base.h
    hle/kernel/k_page_table_manager.h
    hle/kernel/k_page_table_slab_heap.h
    hle/kernel/k_port.cpp
    hle/kernel/k_port.h
    hle/kernel/k_priority_queue.h
    hle/kernel/k_process.cpp
    hle/kernel/k_process.h
    hle/kernel/k_process_page_table.h
    hle/kernel/k_readable_event.cpp
    hle/kernel/k_readable_event.h
    hle/kernel/k_resource_limit.cpp
    hle/kernel/k_resource_limit.h
    hle/kernel/k_scheduler.cpp
    hle/kernel/k_scheduler.h
    hle/kernel/k_scheduler_lock.h
    hle/kernel/k_scoped_lock.h
    hle/kernel/k_scoped_resource_reservation.h
    hle/kernel/k_scoped_scheduler_lock_and_sleep.h
    hle/kernel/k_server_port.cpp
    hle/kernel/k_server_port.h
    hle/kernel/k_server_session.cpp
    hle/kernel/k_server_session.h
    hle/kernel/k_session.cpp
    hle/kernel/k_session.h
    hle/kernel/k_session_request.cpp
    hle/kernel/k_session_request.h
    hle/kernel/k_shared_memory.cpp
    hle/kernel/k_shared_memory.h
    hle/kernel/k_shared_memory_info.h
    hle/kernel/k_slab_heap.h
    hle/kernel/k_spin_lock.cpp
    hle/kernel/k_spin_lock.h
    hle/kernel/k_synchronization_object.cpp
    hle/kernel/k_synchronization_object.h
    hle/kernel/k_system_control.h
    hle/kernel/k_system_resource.cpp
    hle/kernel/k_system_resource.h
    hle/kernel/k_thread.cpp
    hle/kernel/k_thread.h
    hle/kernel/k_thread_local_page.cpp
    hle/kernel/k_thread_local_page.h
    hle/kernel/k_thread_queue.cpp
    hle/kernel/k_thread_queue.h
    hle/kernel/k_timer_task.h
    hle/kernel/k_trace.h
    hle/kernel/k_transfer_memory.cpp
    hle/kernel/k_transfer_memory.h
    hle/kernel/k_typed_address.h
    hle/kernel/k_worker_task.h
    hle/kernel/k_worker_task_manager.cpp
    hle/kernel/k_worker_task_manager.h
    hle/kernel/kernel.cpp
    hle/kernel/kernel.h
    hle/kernel/memory_types.h
    hle/kernel/message_buffer.h
    hle/kernel/physical_core.cpp
    hle/kernel/physical_core.h
    hle/kernel/slab_helpers.h
    hle/kernel/svc.cpp
    hle/kernel/svc.h
    hle/kernel/svc/svc_activity.cpp
    hle/kernel/svc/svc_address_arbiter.cpp
    hle/kernel/svc/svc_address_translation.cpp
    hle/kernel/svc/svc_cache.cpp
    hle/kernel/svc/svc_code_memory.cpp
    hle/kernel/svc/svc_condition_variable.cpp
    hle/kernel/svc/svc_debug.cpp
    hle/kernel/svc/svc_debug_string.cpp
    hle/kernel/svc/svc_device_address_space.cpp
    hle/kernel/svc/svc_event.cpp
    hle/kernel/svc/svc_exception.cpp
    hle/kernel/svc/svc_info.cpp
    hle/kernel/svc/svc_insecure_memory.cpp
    hle/kernel/svc/svc_interrupt_event.cpp
    hle/kernel/svc/svc_io_pool.cpp
    hle/kernel/svc/svc_ipc.cpp
    hle/kernel/svc/svc_kernel_debug.cpp
    hle/kernel/svc/svc_light_ipc.cpp
    hle/kernel/svc/svc_lock.cpp
    hle/kernel/svc/svc_memory.cpp
    hle/kernel/svc/svc_physical_memory.cpp
    hle/kernel/svc/svc_port.cpp
    hle/kernel/svc/svc_power_management.cpp
    hle/kernel/svc/svc_process.cpp
    hle/kernel/svc/svc_process_memory.cpp
    hle/kernel/svc/svc_processor.cpp
    hle/kernel/svc/svc_query_memory.cpp
    hle/kernel/svc/svc_register.cpp
    hle/kernel/svc/svc_resource_limit.cpp
    hle/kernel/svc/svc_secure_monitor_call.cpp
    hle/kernel/svc/svc_session.cpp
    hle/kernel/svc/svc_shared_memory.cpp
    hle/kernel/svc/svc_synchronization.cpp
    hle/kernel/svc/svc_thread.cpp
    hle/kernel/svc/svc_thread_profiler.cpp
    hle/kernel/svc/svc_tick.cpp
    hle/kernel/svc/svc_transfer_memory.cpp
    hle/kernel/svc_common.h
    hle/kernel/svc_results.h
    hle/kernel/svc_types.h
    hle/result.h
    hle/nvn/aapcs64.h
    hle/nvn/bridge.cpp
    hle/nvn/bridge.h
    hle/nvn/config.h
    hle/nvn/direct_calls.h
    hle/nvn/dynsym.cpp
    hle/nvn/dynsym.h
    hle/nvn/function_table.cpp
    hle/nvn/function_table.h
    hle/nvn/functions_buffer.cpp
    hle/nvn/functions_cmdbuf.cpp
    hle/nvn/functions_cmdbuf_bind.cpp
    hle/nvn/functions_device.cpp
    hle/nvn/functions_dlss.cpp
    hle/nvn/functions_event.cpp
    hle/nvn/functions_native_image.cpp
    hle/nvn/functions_nv.cpp
    hle/nvn/functions_pool.cpp
    hle/nvn/functions_program.cpp
    hle/nvn/functions_queue.cpp
    hle/nvn/functions_sampler.cpp
    hle/nvn/functions_state.cpp
    hle/nvn/functions_sync.cpp
    hle/nvn/functions_texture.cpp
    hle/nvn/functions_window.cpp
    hle/nvn/hle_call.h
    hle/nvn/hle_running.h
    hle/nvn/hle_runtime.cpp
    hle/nvn/hle_runtime.h
    hle/nvn/present_pacing.h
    hle/nvn/sdk_device_info.cpp
    hle/nvn/sdk_device_info.h
    hle/nvn/sdk_dlss_layout.cpp
    hle/nvn/sdk_dlss_layout.h
    hle/nvn/sdk_impl_table.cpp
    hle/nvn/sdk_impl_table.h
    hle/nvn/thunk_encoding.cpp
    hle/nvn/thunk_encoding.h
    hle/service/acc.cpp
    hle/service/acc.h
    hle/service/am.cpp
    hle/service/am.h
    hle/service/aoc.cpp
    hle/service/aoc.h
    hle/service/apm.cpp
    hle/service/apm.h
    hle/service/audio.cpp
    hle/service/audio.h
    hle/service/audio_types.h
    hle/service/bcat.cpp
    hle/service/bcat.h
    hle/service/bpc.cpp
    hle/service/bpc.h
    hle/service/btdrv.cpp
    hle/service/btdrv.h
    hle/service/btm.cpp
    hle/service/btm.h
    hle/service/caps.cpp
    hle/service/caps.h
    hle/service/cmif_serialization.h
    hle/service/cmif_types.h
    hle/service/erpt.cpp
    hle/service/erpt.h
    hle/service/es.cpp
    hle/service/es.h
    hle/service/eupld.cpp
    hle/service/eupld.h
    hle/service/fatal.cpp
    hle/service/fatal.h
    hle/service/fgm.cpp
    hle/service/fgm.h
    hle/service/filesystem.cpp
    hle/service/filesystem_types.h
    hle/service/filesystem.h
    hle/service/friend.cpp
    hle/service/friend.h
    hle/service/glue.cpp
    hle/service/glue.h
    hle/service/grc.cpp
    hle/service/grc.h
    hle/service/hid.cpp
    hle/service/hid.h
    hle/service/hle_ipc.cpp
    hle/service/hle_ipc.h
    hle/service/ipc_helpers.h
    hle/service/kernel_helpers.cpp
    hle/service/kernel_helpers.h
    hle/service/lbl.cpp
    hle/service/lbl.h
    hle/service/ldn.cpp
    hle/service/ldn.h
    hle/service/ldr.cpp
    hle/service/ldr.h
    hle/service/lm.cpp
    hle/service/lm.h
    hle/service/mig.cpp
    hle/service/mig.h
    hle/service/mii.cpp
    hle/service/mii.h
    hle/service/mm.cpp
    hle/service/mm.h
    hle/service/mnpp.cpp
    hle/service/mnpp.h
    hle/service/ncm.cpp
    hle/service/ncm.h
    hle/service/nfc.cpp
    hle/service/nfc.h
    hle/service/nfc_types.h
    hle/service/nfp.cpp
    hle/service/nfp.h
    hle/service/nfp_types.h
    hle/service/ngc.cpp
    hle/service/ngc.h
    hle/service/nifm.cpp
    hle/service/nifm.h
    hle/service/nim.cpp
    hle/service/nim.h
    hle/service/npns.cpp
    hle/service/npns.h
    hle/service/ns.cpp
    hle/service/ns.h
    hle/service/nvdrv.cpp
    hle/service/nvdrv_types.h
    hle/service/nvdrv.h
    hle/service/nvnflinger.h
    hle/service/nvnflinger.cpp
    hle/service/nvnflinger_types.h
    hle/service/olsc.cpp
    hle/service/olsc.h
    hle/service/omm.cpp
    hle/service/omm.h
    hle/service/os.cpp
    hle/service/os.h
    hle/service/pcie.cpp
    hle/service/pcie.h
    hle/service/pctl.cpp
    hle/service/pctl.h
    hle/service/pcv.cpp
    hle/service/pcv.h
    hle/service/pm.cpp
    hle/service/pm.h
    hle/service/prepo.cpp
    hle/service/prepo.h
    hle/service/psc.h
    hle/service/psc.cpp
    hle/service/ptm.cpp
    hle/service/ptm.h
    hle/service/ro.cpp
    hle/service/ro.h
    hle/service/server_manager.cpp
    hle/service/server_manager.h
    hle/service/service.cpp
    hle/service/service.h
    hle/service/unimplemented_registry.h
    hle/service/nx2_streamplay.h
    hle/service/nx2_stub_interface.h
    hle/service/nx2_gsv.h
    hle/service/nx2_display_rate.h
    hle/service/nx2_present.h
    hle/service/nx2_movie_pacing.h
    hle/service/nx2_video_input_queue.h
    hle/service/nx2_video_ready.h
    hle/service/nx2_native_image_directory.h
    hle/service/nx2_native_pool.h
    hle/service/nx2_frame_interval.h
    hle/service/nx2_frame_interval_driver.h
    hle/service/nx2_oot_time.h
    hle/service/services.cpp
    hle/service/services.h
    hle/service/set.cpp
    hle/service/set.h
    hle/service/sm.cpp
    hle/service/sm.h
    hle/service/sockets.cpp
    hle/service/sockets.h
    hle/service/spl.cpp
    hle/service/spl.h
    hle/service/ssl.cpp
    hle/service/ssl.h
    hle/service/tma.cpp
    hle/service/tma.h
    hle/service/usb.cpp
    hle/service/usb.h
    hle/service/vi.cpp
    hle/service/vi.h
    hle/service/gpio.cpp
    hle/service/gpio.h
    hle/service/i2c.cpp
    hle/service/i2c.h
    hle/service/wlan.cpp
    hle/service/wlan.h
    internal_network/bounded_query.h
    internal_network/emu_net_state.cpp
    internal_network/emu_net_state.h
    internal_network/network.cpp
    internal_network/network.h
    internal_network/network_interface.cpp
    internal_network/network_interface.h
    internal_network/socket_proxy.cpp
    internal_network/socket_proxy.h
    internal_network/sockets.h
    internal_network/wifi_scanner.h
    launch_timestamp_cache.cpp
    launch_timestamp_cache.h
    launch_timestamp_cache_json.cpp
    launch_timestamp_cache_json.h
    loader/deconstructed_rom_directory.cpp
    loader/deconstructed_rom_directory.h
    loader/kip.cpp
    loader/kip.h
    loader/loader.cpp
    loader/loader.h
    loader/nax.cpp
    loader/nax.h
    loader/nca.cpp
    loader/nca.h
    loader/nro.cpp
    loader/nro.h
    loader/nso.cpp
    loader/nso.h
    loader/nsp.cpp
    loader/nsp.h
    loader/nup.cpp
    loader/nup.h
    loader/nx.cpp
    loader/nx.h
    loader/xci.cpp
    loader/xci.h
    memory.cpp
    memory.h
    memory/cheat_engine.cpp
    memory/cheat_engine.h
    memory/dmnt_cheat_types.h
    memory/dmnt_cheat_vm.cpp
    memory/dmnt_cheat_vm.h
    memory/page_tracker.h
    memory/page_tracker_state.cpp
    memory/page_tracker_state.h
    memory/rasterizer_read_traps.h
    memory/read_traps.h
    perf_stats.cpp
    perf_stats.h
    reporter.cpp
    reporter.h
    reporter_json.cpp
    tools/freezer.cpp
    tools/freezer.h
    tools/renderdoc.cpp
    tools/renderdoc.h)

if (ENABLE_WIFI_SCAN)
    target_sources(core PRIVATE internal_network/wifi_scanner.cpp)
    if (LINUX)
        target_link_libraries(core PRIVATE iw)
    endif()
else()
    target_sources(core PRIVATE internal_network/wifi_scanner_dummy.cpp)
endif()

if (WIN32)
    target_compile_definitions(core PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)

    if(TARGET iw)
        target_link_libraries(core PRIVATE iw)
        message(STATUS "Linking 'core' with iw on Linux.")
    endif()
endif()

if (MSVC)
    target_compile_options(core PRIVATE
        /we4242
        /we4244
        /we4245
        /we4254
        /we4800
    )
else()
    target_compile_options(core PRIVATE
        $<$<COMPILE_LANGUAGE:C,CXX>:-Wconversion>
        $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-sign-conversion>
        $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-cast-function-type>
        $<$<CXX_COMPILER_ID:Clang>:-fsized-deallocation>)
    if (CXX_CLANG AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 20)
        target_compile_options(core PRIVATE $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-cast-function-type-mismatch>)
    endif()

    target_compile_options(core PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>)
    set_property(SOURCE
        debugger/debugger.cpp
        debugger/nx2_debug_server.cpp
        debugger/nx2_debug_tools.cpp
        file_sys/extraction_boundary.cpp
        file_sys/nup_writer.cpp
        launch_timestamp_cache_json.cpp
        loader/nx.cpp
        reporter_json.cpp
        savestate/exception_boundary.cpp
        APPEND PROPERTY COMPILE_OPTIONS -fexceptions
    )
endif()

add_library(xspe_fonts STATIC
    "${DECLARATIVE_GENERATED_DIR}/core/file_sys/system_archive/xspe_plfont.c")
target_compile_options(xspe_fonts PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/w,-w>)
target_link_libraries(core PRIVATE xspe_fonts)

target_include_directories(core PRIVATE ${OPUS_INCLUDE_DIRS})
target_link_libraries(core PUBLIC common tz PRIVATE audio_core hid_core network video_core nx_tzdb)

generate_xspe_engine(pfs xspe_pfs src/core/file_sys/partition_filesystem.lisp core/file_sys/xspe_pfs.c
    --include core/file_sys/pfs_memory.h
    --package lib
    --source lib/package.lisp
    --source "${PROJECT_SOURCE_DIR}/src/common/xspe_no_plan.lisp"
    --source lib/util.lisp
    --extract os/horizon/loader/pfs.lisp
        at16 at32 at64 pfs-files-max pfs-strings-max pfs-entry-bytes pfs-count pfs-table-bytes pfs-entry
        pfs-file-offset pfs-file-size pfs-file-name pfs-name-length)

add_library(core_constants STATIC "${DECLARATIVE_GENERATED_DIR}/core/constants_data.c")
target_link_libraries(core PRIVATE core_constants)

generate_xspe_engine(aes xspe_aes src/core/crypto/aes_engine.lisp core/crypto/xspe_aes.c
    --include core/crypto/aes_memory.h
    --source lib/package.lisp
    --source "${PROJECT_SOURCE_DIR}/src/common/xspe_no_plan.lisp"
    --source lib/util.lisp
    --source lib/hosts.lisp
    --source core/crypto/aes-modes.lisp
    --source core/crypto/mac.lisp)

if (ANDROID)
    set(crypto_processor "${ANDROID_ABI}")
elseif (APPLE AND CMAKE_OSX_ARCHITECTURES)
    set(crypto_processor "${CMAKE_OSX_ARCHITECTURES}")
else()
    set(crypto_processor "${CMAKE_SYSTEM_PROCESSOR}")
endif()
set(crypto_isa "")
if (crypto_processor MATCHES "^(x86_64|amd64|AMD64)$")
    set(crypto_isa x86)
    set(crypto_definition XSPE_CRYPTO_KERNELS_X86)
elseif (crypto_processor MATCHES "^(aarch64|arm64|ARM64|arm64-v8a)$")
    set(crypto_isa a64)
    set(crypto_definition XSPE_CRYPTO_KERNELS_A64)
endif()
if (crypto_isa)
    generate_declarative("${DECLARATIVE_CODEGEN_DIR}/cryptohw.py"
        --ctil "${ctil_program}"
        --xspe "${xspe_SOURCE_DIR}"
        --isa ${crypto_isa}
        --output "${DECLARATIVE_GENERATED_DIR}/core/crypto/xspe_kernels.h")
    set_property(SOURCE crypto/xspe_crypto.cpp APPEND PROPERTY COMPILE_DEFINITIONS ${crypto_definition})
endif()

add_library(xspe_formats STATIC "${DECLARATIVE_GENERATED_DIR}/core/file_sys/xspe_pfs.c"
    "${DECLARATIVE_GENERATED_DIR}/core/crypto/xspe_aes.c")
set_target_properties(xspe_formats PROPERTIES C_STANDARD 11)
target_include_directories(xspe_formats PRIVATE
    "${PROJECT_SOURCE_DIR}/src"
    "${xspe_SOURCE_DIR}/tools/ctil/resolute/common"
    "${xspe_SOURCE_DIR}/tools/btil/src")
target_compile_options(xspe_formats PRIVATE $<$<COMPILE_LANGUAGE:C>:$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>>)
target_link_libraries(xspe_formats PRIVATE common)
target_link_libraries(core PRIVATE xspe_formats)
if (MSVC)
    target_link_libraries(core PRIVATE getopt)
endif()

if (BOOST_NO_HEADERS)
    target_link_libraries(core PUBLIC Boost::container Boost::heap Boost::asio Boost::process Boost::crc)
else()
    target_link_libraries(core PUBLIC Boost::headers)
endif()

target_link_libraries(core PRIVATE
    OpenSSL::SSL
    OpenSSL::Crypto
    fmt::fmt
    nlohmann_json::nlohmann_json
    RenderDoc::API
    ZLIB::ZLIB)

target_link_libraries(core PUBLIC httplib::httplib zstd::zstd nxformat_reader)

if (ENABLE_WEB_SERVICE)
    target_compile_definitions(core PUBLIC ENABLE_WEB_SERVICE)
    target_link_libraries(core PUBLIC web_service)
endif()

if (HAS_NCE)
    enable_language(C ASM)
    set(CMAKE_ASM_FLAGS "${CFLAGS} -x assembler-with-cpp")

    target_sources(core PRIVATE
        arm/nce/a64_decode.h
        arm/nce/arm_nce_asm_definitions.h
        arm/nce/arm_nce.cpp
        arm/nce/arm_nce.h
        arm/nce/arm_nce.s
        arm/nce/guest_context.h
        arm/nce/instructions.h
        arm/nce/interpreter_visitor.cpp
        arm/nce/interpreter_visitor.h
        arm/nce/patcher.cpp
        arm/nce/patcher.h)
    target_link_libraries(core PRIVATE merry::oaknut)

    set_property(SOURCE
        arm/nce/arm_nce.cpp
        arm/nce/patcher.cpp
        loader/deconstructed_rom_directory.cpp
        loader/nro.cpp
        loader/nso.cpp
        APPEND PROPERTY COMPILE_OPTIONS -fexceptions)
endif()

if (ENABLE_SCARLETNX)
    target_sources(core PRIVATE
        arm/scarletnx/arm_scarletnx_32.cpp
        arm/scarletnx/arm_scarletnx_32.h
        arm/scarletnx/arm_scarletnx_64.cpp
        arm/scarletnx/arm_scarletnx_64.h
        arm/scarletnx/scarletnx_api.h
        arm/scarletnx/scarletnx_dispatch_cache.h
        arm/scarletnx/scarletnx_fault.h
        arm/scarletnx/scarletnx_jit_budget.h
        arm/scarletnx/scarletnx_process.cpp
        arm/scarletnx/scarletnx_process.h
        arm/scarletnx/scarletnx_stack.h)
    set_property(SOURCE hle/kernel/k_process.cpp APPEND PROPERTY COMPILE_DEFINITIONS HAS_SCARLETNX=1)
    set_property(SOURCE hle/kernel/k_process.cpp arm/scarletnx/arm_scarletnx_32.cpp
                 arm/scarletnx/arm_scarletnx_64.cpp
                 arm/scarletnx/scarletnx_process.cpp APPEND PROPERTY INCLUDE_DIRECTORIES
                 ${SCARLETNX_INCLUDE_DIRS})
    target_link_libraries(core PRIVATE ScarletNX::recompiler)
endif()

if (ARCHITECTURE_x86_64 OR ARCHITECTURE_arm64 OR ARCHITECTURE_riscv64 OR ARCHITECTURE_loongarch64)
    target_sources(core PRIVATE
        arm/dynarmic/arm_dynarmic.h
        arm/dynarmic/arm_dynarmic_64.cpp
        arm/dynarmic/arm_dynarmic_64.h
        arm/dynarmic/arm_dynarmic_32.cpp
        arm/dynarmic/arm_dynarmic_32.h
        arm/dynarmic/dynarmic_cp15.cpp
        arm/dynarmic/dynarmic_cp15.h
        arm/dynarmic/dynarmic_exclusive_monitor.cpp
        arm/dynarmic/dynarmic_exclusive_monitor.h
        arm/dynarmic/jit_block_journal.cpp
        arm/dynarmic/jit_block_journal.h
        arm/dynarmic/nvn_scalar_svc.h
        hle/service/jit.cpp
        hle/service/jit.h
        hle/service/jit.h)
    target_link_libraries(core PRIVATE dynarmic::dynarmic)
endif()


if (ENABLE_LTO AND NOT MSVC)
    set_source_files_properties(hle/kernel/kernel.cpp PROPERTIES COMPILE_OPTIONS -fno-lto)
endif()

create_target_directory_groups(core)
