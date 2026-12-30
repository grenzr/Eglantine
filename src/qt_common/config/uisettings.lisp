;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later
;; SPDX-FileCopyrightText: 2016 Citra Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later

(defsettings :namespace "Settings::")

(defmember "Settings::Linkage linkage{1000, Settings::RestartRequirement::None}")

(defmember "QByteArray geometry")

(defmember "QByteArray state")

(defmember "QByteArray renderwindow_geometry")

(defmember "QSize game_properties_size")

(defsetting "single_window_mode" :type "bool"
  :default t
  :label "singleWindowMode"
  :category "Ui")

(defsetting "fullscreen" :type "bool"
  :default nil
  :category "Ui")

(defsetting "fill_display_in_fullscreen" :type "bool"
  :default nil
  :label "fillDisplayInFullscreen"
  :category "Ui")

(defsetting "show_filter_bar" :type "bool"
  :default t
  :label "showFilterBar"
  :category "Ui")

(defsetting "show_status_bar" :type "bool"
  :default t
  :label "showStatusBar"
  :category "Ui")

(defsetting "show_session_timer" :type "bool"
  :default t
  :label "showSessionTimer"
  :category "Ui")

(defswitchable "confirm_before_stopping" :type "ConfirmStop"
  :text "Confirm before stopping emulation"
  :tooltip "Overrides prompts asking to confirm stopping the emulation.
Enabling it bypasses such prompts and directly exits the emulation."
  :default (enum "Ask_Always")
  :label "confirmStop"
  :category "UiGeneral"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defsetting "first_start" :type "bool"
  :default t
  :label "firstStart"
  :category "Ui")

(defsetting "quickstart_completed" :type "bool"
  :text "Quick Start completed"
  :tooltip "Shows the Quick Start guide on the next launch when unchecked."
  :default t
  :category "UiGeneral")

(defmember "std::set<u64> skipped_recommended_settings")

(defmember "bool skip_hardware_warning{false}")

(defsetting "pause_when_in_background" :type "bool"
  :text "Pause when not in focus"
  :tooltip "Pauses emulation when focusing on other windows."
  :default nil
  :label "pauseWhenInBackground"
  :category "UiGeneral"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defsetting "mute_when_in_background" :type "bool"
  :text "Mute audio when in background"
  :default nil
  :label "muteWhenInBackground"
  :category "UiAudio"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defsetting "hide_mouse" :type "bool"
  :text "Hide mouse on inactivity"
  :tooltip "Hides the mouse after 2.5s of inactivity."
  :default t
  :label "hideInactiveMouse"
  :category "UiGeneral"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)


(defsetting "select_user_on_boot" :type "bool"
  :text "Prompt for user profile on boot"
  :tooltip "Useful if multiple people use the same PC."
  :default nil
  :category "UiGeneral"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defsetting "start_in_home_menu" :type "bool"
  :text "Start in Home Menu"
  :tooltip "Opens the firmware Home Menu in fullscreen when the emulator starts.
Needs installed firmware and keys; without them the game list opens instead."
  :default nil
  :category "UiGeneral")

(defsetting "check_for_updates" :type "bool"
  :text "Automatically check for updates on launch"
  :tooltip "Whether or not to check for updates upon startup."
  :default t
  :category "UiGeneral")

(defsetting "update_channel" :type "Settings::UpdateChannel"
  :text "Release channel"
  :tooltip "Stable offers the releases of nx2.
Nightly offers the daily builds of nx2-experimental, with the newest changes and more risk."
  :default (enum "Unset")
  :category "UiGeneral")

(defsetting "update_variant" :type "Settings::UpdateVariant"
  :text "Build type"
  :tooltip "PGO builds are optimized using a profile of real games and are usually faster.
When a release has no PGO build, the non-PGO one is used.
Experimental builds compiled on this computer are always non-PGO."
  :default (enum "Auto")
  :category "UiGeneral")

(defsetting "skipped_update" :type "std::string"
  :default (cxx "{}")
  :category "Ui")

(defswitchable "enable_gamemode" :type "bool"
  :text "Enable Gamemode"
  :default (cpp-cond ("!defined(_MSC_VER)" t) (t nil))
  :category "UiGeneral")

(cpp-when "defined(__unix__)"
  (defswitchable "gui_force_x11" :type "bool"
    :default nil
    :category "UiGeneral"
    :specialization ("Default")
    :save t
    :runtime-modifiable nil
    :paired nil
    :restart "Emulator"))

(defsetting "custom_window_decoration" :type "bool"
  :text "Use the custom window title bar"
  :tooltip "Draws the title bar in the app theme instead of the system one.
Requires a restart."
  :default (cpp-cond ("defined(Q_OS_MACOS)" nil) (t t))
  :category "UiGeneral"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired nil
  :restart "Emulator")

(defsetting "enable_discord_presence" :type "bool"
  :default t
  :category "Ui")

(defsetting "show_console" :type "bool"
  :default nil
  :label "showConsole"
  :category "Ui")

(defsetting "enable_screenshot_save_as" :type "bool"
  :default nil
  :category "Screenshots")

(defsetting "screenshot_height" :type "u32"
  :default 0
  :category "Screenshots")

(defmember "std::string roms_path")

(defmember "std::string game_dir_deprecated")

(defmember "bool game_dir_deprecated_deepscan")

(defmember "QVector<GameDir> game_dirs")

(defmember "QStringList recent_files")

(defsetting "language" :type "std::string"
  :default (cxx "{}")
  :category "Paths")

(defsetting "steamgriddb_api_key" :type "std::string"
  :default (cxx "{}")
  :category "Ui")

(defmember "std::string theme")

(defmember "std::vector<Shortcut> shortcuts")

(defsetting "callout_flags" :type "u32"
  :default 0
  :label "calloutFlags"
  :category "Ui")

(defsetting "multiplayer_nickname" :type "std::string"
  :default (cxx "{}")
  :label "nickname"
  :category "Multiplayer")

(defsetting "multiplayer_filter_text" :type "std::string"
  :default (cxx "{}")
  :label "filter_text"
  :category "Multiplayer")

(defsetting "multiplayer_filter_games_owned" :type "bool"
  :default nil
  :label "filter_games_owned"
  :category "Multiplayer")

(defsetting "multiplayer_filter_hide_empty" :type "bool"
  :default nil
  :label "filter_games_hide_empty"
  :category "Multiplayer")

(defsetting "multiplayer_filter_hide_full" :type "bool"
  :default nil
  :label "filter_games_hide_full"
  :category "Multiplayer")

(defsetting "multiplayer_ip" :type "std::string"
  :default (cxx "{}")
  :label "ip"
  :category "Multiplayer")

(defsetting "multiplayer_port" :type "u16"
  :ranged t
  :default 24872
  :min 0 :max (cxx "UINT16_MAX")
  :label "port"
  :category "Multiplayer")

(defsetting "multiplayer_room_nickname" :type "std::string"
  :default (cxx "{}")
  :label "room_nickname"
  :category "Multiplayer")

(defsetting "multiplayer_room_name" :type "std::string"
  :default (cxx "{}")
  :label "room_name"
  :category "Multiplayer")

(defsetting "multiplayer_max_player" :type "u8"
  :ranged t
  :default 8
  :min 0 :max 8
  :label "max_player"
  :category "Multiplayer")

(defsetting "multiplayer_room_port" :type "u16"
  :ranged t
  :default 24872
  :min 0 :max (cxx "UINT16_MAX")
  :label "room_port"
  :category "Multiplayer")

(defsetting "multiplayer_host_type" :type "u8"
  :ranged t
  :default 0
  :min 0 :max 1
  :label "host_type"
  :category "Multiplayer")

(defsetting "multiplayer_game_id" :type "unsigned long long"
  :default (cxx "{}")
  :label "game_id"
  :category "Multiplayer")

(defsetting "multiplayer_room_description" :type "std::string"
  :default (cxx "{}")
  :label "room_description"
  :category "Multiplayer")

(defmember "std::pair<std::vector<std::string>, std::vector<std::string>> multiplayer_ban_list")

(defsetting "show_add_ons" :type "bool"
  :default t
  :category "UiGameList")

(defsetting "fixed_game_icon_size" :type "bool"
  :default t
  :category "UiGameList")

(defsetting "game_icon_size" :type "u32"
  :ranged t
  :default (cxx "TreeIconPixels.normal")
  :min (cxx "TreeIconPixels.minimum") :max (cxx "TreeIconPixels.maximum")
  :category "UiGameList")

(defsetting "grid_icon_size" :type "u32"
  :ranged t
  :default (cxx "GridIconPixels.normal")
  :min (cxx "GridIconPixels.minimum") :max (cxx "GridIconPixels.maximum")
  :category "UiGameList")

(defsetting "carousel_icon_size" :type "u32"
  :ranged t
  :default (cxx "CarouselIconPixels.normal")
  :min (cxx "CarouselIconPixels.minimum") :max (cxx "CarouselIconPixels.maximum")
  :category "UiGameList")

(defsetting "tree_icon_percent" :type "u32"
  :ranged t
  :default (cxx "TreeIconPercent.normal")
  :min (cxx "TreeIconPercent.minimum") :max (cxx "TreeIconPercent.maximum")
  :category "UiGameList")

(defsetting "grid_icon_percent" :type "u32"
  :ranged t
  :default (cxx "GridIconPercent.normal")
  :min (cxx "GridIconPercent.minimum") :max (cxx "GridIconPercent.maximum")
  :category "UiGameList")

(defsetting "carousel_icon_percent" :type "u32"
  :ranged t
  :default (cxx "CarouselIconPercent.normal")
  :min (cxx "CarouselIconPercent.minimum") :max (cxx "CarouselIconPercent.maximum")
  :category "UiGameList")

(defsetting "folder_icon_size" :type "u32"
  :ranged t
  :default 48
  :min 8 :max 512
  :category "UiGameList")

(defsetting "row_1_text_id" :type "u8"
  :default 3
  :category "UiGameList")

(defsetting "row_2_text_id" :type "u8"
  :default 2
  :category "UiGameList")

(defsetting "game_list_mode" :type "Settings::GameListMode"
  :default (enum "TreeView")
  :category "UiGameList")

(defsetting "show_game_name" :type "bool"
  :default t
  :category "UiGameList")

(defsetting "game_icon_borders" :type "bool"
  :default t
  :category "UiGameList")

(defsetting "game_cartridge_kind" :type "u8"
  :default 0
  :category "UiGameList")

(defsetting "carousel_banner_background" :type "bool"
  :default nil
  :category "UiGameList")

(defsetting "carousel_side_count" :type "u8"
  :default 6
  :category "UiGameList")

(defsetting "home_details_panel_width" :type "u32"
  :ranged t
  :default 340
  :min 280 :max 800
  :category "UiGameList")

(defsetting "home_customize_panel_width" :type "u32"
  :ranged t
  :default 340
  :min 280 :max 800
  :category "UiGameList")

(defsetting "home_background" :type "std::string"
  :default (cxx "{}")
  :category "UiGameList")

(defmember "QStringList recent_home_backgrounds")

(defsetting "home_background_kind" :type "u8"
  :default 0
  :category "UiGameList")

(defsetting "home_background_color" :type "std::string"
  :default "#313946"
  :category "UiGameList")

(defsetting "home_background_color2" :type "std::string"
  :default "#15171e"
  :category "UiGameList")

(defmember "std::atomic_bool is_game_list_reload_pending{false}")

(defsetting "cache_game_list" :type "bool"
  :default t
  :category "UiGameList")

(defsetting "favorites_expanded" :type "bool"
  :default t
  :category "UiGameList")

(defsetting "game_list_sort_column" :type "u8"
  :default 0
  :category "UiGameList")

(defsetting "game_list_sort_descending" :type "bool"
  :default nil
  :category "UiGameList")

(defmember "QVector<u64> favorited_ids")
(defmember "QVector<GameEntry> favorite_games")
(defmember "GameEntry last_selected_game")

(defmember "QMap<u64, QDir> ryujinx_link_paths")

(defsetting "show_shader_status_overlay" :type "bool"
  :default nil
  :category "UiGameList")

(defsetting "show_perf_overlay" :type "bool"
  :default nil
  :category "UiGameList")

(defsetting "perf_overlay_layout" :type "std::string"
  :default "stats,graph,-specs,resources,-temps,threads,limiter"
  :category "UiGameList")

(defsetting "perf_overlay_position" :type "u8"
  :default 0
  :category "UiGameList")

(defsetting "show_size" :type "bool"
  :default t
  :category "UiGameList")

(defsetting "show_types" :type "bool"
  :default t
  :category "UiGameList")

(defsetting "show_play_time" :type "bool"
  :default t
  :category "UiGameList")

(defsetting "show_path" :type "bool"
  :default t
  :category "UiGameList")

(defsetting "show_fw_warning" :type "bool"
  :default t
  :category "Miscellaneous")

(defsetting "check_legacy_paths" :type "bool"
  :text "Check legacy paths for user data"
  :tooltip "Looks for saves and settings from older Eglantine installations when migrating user data."
  :default t
  :category "UiGeneral")

(defmember "bool configuration_applied")

(defmember "bool reset_to_defaults")

(defmember "bool shortcut_already_warned{false}")
