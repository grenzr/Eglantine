;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later

;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later
;; SPDX-FileCopyrightText: 2023 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later

(defsettings :namespace "Settings::")

(defmember "Settings::Linkage linkage")

(defmember "std::vector<GameDir> game_dirs")

(defsetting "picture_in_picture" :type "bool"
  :default nil
  :category "Android")

(defsetting "screen_layout" :type "s32"
  :default 5
  :category "Android"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defsetting "vertical_alignment" :type "s32"
  :default 0
  :category "Android"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "driver_path" :type "std::string"
  :ranged nil
  :default ""
  :category "GpuDriver")

(defsetting "theme" :type "s32"
  :default 0
  :category "Android")

(defsetting "theme_mode" :type "s32"
  :default -1
  :category "Android")

(defsetting "static_theme_color" :type "s32"
  :default 0
  :category "Android")

(defsetting "black_backgrounds" :type "bool"
  :default nil
  :category "Android")

(defsetting "app_language" :type "s32"
  :default 0
  :category "Android")

(defsetting "enable_update_checks" :type "bool"
  :default t
  :category "Android")

(defsetting "enable_folder_button" :type "bool"
  :default t
  :category "Android")

(defsetting "enable_qlaunch_button" :type "bool"
  :default nil
  :category "Android")

(defsetting "invert_confirm_back_controller_buttons" :type "bool"
  :default nil
  :category "Android")

(defmember "std::vector<OverlayControlData> overlay_control_data")

(defsetting "overlay_scale" :type "s32"
  :default 50
  :label "control_scale"
  :category "Overlay")

(defsetting "overlay_opacity" :type "s32"
  :default 100
  :label "control_opacity"
  :category "Overlay")

(defsetting "joystick_rel_center" :type "bool"
  :default t
  :category "Overlay")

(defsetting "dpad_slide" :type "bool"
  :default t
  :category "Overlay")

(defsetting "haptic_feedback" :type "bool"
  :default t
  :category "Overlay")

(defsetting "show_performance_overlay" :type "bool"
  :default t
  :category "Overlay"
  :specialization ("Paired")
  :save t
  :runtime-modifiable t)

(defsetting "enable_input_overlay_auto_hide" :type "bool"
  :default nil
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defsetting "input_overlay_auto_hide" :type "u32"
  :default 5
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "enable_input_overlay_auto_hide")

(defsetting "hide_overlay_on_controller_input" :type "bool"
  :default t
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defsetting "perf_overlay_background" :type "bool"
  :default nil
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_performance_overlay")

(defsetting "perf_overlay_position" :type "s32"
  :default 0
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_performance_overlay")

(defsetting "show_fps" :type "bool"
  :default t
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_performance_overlay")

(defsetting "show_frame_time" :type "bool"
  :default nil
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_performance_overlay")

(defsetting "show_app_ram_usage" :type "bool"
  :default nil
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_performance_overlay")

(defsetting "show_system_ram_usage" :type "bool"
  :default nil
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_performance_overlay")

(defsetting "show_bat_temperature" :type "bool"
  :default nil
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_performance_overlay")

(defsetting "bat_temperature_unit" :type "Settings::TemperatureUnits"
  :default (enum "Celsius")
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_bat_temperature")

(defsetting "show_power_info" :type "bool"
  :default nil
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_performance_overlay")

(defsetting "show_shaders_building" :type "bool"
  :default t
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_performance_overlay")

(defswitchable "pipeline_worker_count" :type "s32"
  :default 2
  :category "Android"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defsetting "show_input_overlay" :type "bool"
  :default t
  :category "Overlay")

(defsetting "overlay_snap_to_grid" :type "bool"
  :default nil
  :category "Overlay")

(defsetting "overlay_grid_size" :type "s32"
  :default 32
  :category "Overlay")

(defsetting "touchscreen" :type "bool"
  :default t
  :category "Overlay")

(defsetting "lock_drawer" :type "s32"
  :default nil
  :category "Overlay")

(defsetting "show_soc_overlay" :type "bool"
  :default t
  :category "Overlay"
  :specialization ("Paired")
  :save t
  :runtime-modifiable t)

(defsetting "show_build_id" :type "bool"
  :default t
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_performance_overlay")

(defsetting "show_driver_version" :type "bool"
  :default t
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_performance_overlay")

(defsetting "show_device_model" :type "bool"
  :default t
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_performance_overlay")

(defsetting "show_gpu_model" :type "bool"
  :default t
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_performance_overlay")

(defsetting "show_soc_model" :type "bool"
  :default t
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_soc_overlay")

(defsetting "show_fw_version" :type "bool"
  :default t
  :label "show_firmware_version"
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_performance_overlay")

(defsetting "soc_overlay_background" :type "bool"
  :default nil
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_soc_overlay")

(defsetting "soc_overlay_position" :type "s32"
  :default 2
  :category "Overlay"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired "show_soc_overlay")

(defsetting "dont_show_driver_shader_warning" :type "bool"
  :default nil
  :category "Android"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defsetting "enable_quick_settings" :type "bool"
  :default t
  :category "Android"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil)
