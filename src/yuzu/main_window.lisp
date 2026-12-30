;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later

(defwindow "MainWindow" :title "Eglantine" :icon ":/img/eglantine.ico" :width 1280 :height 720)

(defmenu "menu_recent_files" :title "&Recent Files")
(defmenu "menuOpen_Eden_Folders" :title "Open &Eglantine Folders"
  :items ("action_Root_Data_Folder"
          "action_NAND_Folder"
          "action_SDMC_Folder"
          "action_Mod_Folder"
          "action_Log_Folder"))
(defmenu "menu_File" :title "&File"
  :items ("action_Install_File_NAND"
          separator
          "action_Load_File"
          "action_Load_Folder"
          separator
          "menu_recent_files"
          separator
          "action_Load_Amiibo"
          separator
          "menuOpen_Eden_Folders"
          separator
          "action_Exit"))
(defmenu "menu_Save_State_Slot" :title "Save State Slo&t"
  :items ("action_Prev_Save_Slot"
          "action_Next_Save_Slot"
          "action_Delete_Save_Slot"
          separator))
(defmenu "menu_Emulation" :title "&Emulation"
  :items ("action_Pause"
          "action_Stop"
          "action_Restart"
          separator
          "action_Save_State"
          "action_Load_State"
          "menu_Save_State_Slot"
          "action_Save_State_As"
          "action_Load_State_From_File"
          separator
          "action_Configure"
          "action_Configure_Current_Game"))
(defmenu "menu_Reset_Window_Size" :title "&Reset Window Size")
(defmenu "menu_View_Debugging" :title "&Debugging")
(defmenu "menu_Game_List_Mode" :title "&Game List Mode"
  :items ("action_Tree_View"
          "action_Grid_View"
          "action_Carousel_View"))
(defmenu "menuGame_Icon_Size" :title "Game &Icon Size")
(defmenu "menu_View" :title "&View"
  :items ("action_Fullscreen"
          "action_Fill_Display_In_Fullscreen"
          "action_Single_Window_Mode"
          "action_Enable_Overlay_Applet"
          "action_Show_Filter_Bar"
          "action_Show_Status_Bar"
          "action_Customize_Home_Screen"
          "action_Show_Performance_Overlay"
          "action_Show_Shader_Status_Overlay"
          "action_Post_Processing_Shaders"
          separator
          "menu_Reset_Window_Size"
          "menu_View_Debugging"
          "menu_Game_List_Mode"
          "menuGame_Icon_Size"
          "action_Show_Game_Name"))
(defmenu "menu_Multiplayer" :title "&Multiplayer"
  :items ("action_View_Lobby"
          "action_Start_Room"
          "action_Connect_To_Room"
          separator
          "action_Show_Room"
          "action_Leave_Room"))
(defmenu "menu_cabinet_applet" :title "Am&iibo"
  :items ("action_Launch_Cabinet_Nickname_Owner"
          "action_Launch_Cabinet_Eraser"
          "action_Launch_Cabinet_Restorer"
          "action_Launch_Cabinet_Formatter"))
(defmenu "menu_Applets" :title "Launch &Applet"
  :items ("action_Launch_QLaunch"
          "action_Launch_MiiEdit"
          "action_Launch_Controller"
          "action_Launch_PhotoViewer"))
(defmenu "menuTAS" :title "&TAS"
  :items ("action_TAS_Start"
          "action_TAS_Record"
          "action_TAS_Reset"
          separator
          "action_Configure_Tas"))
(defmenu "menu_Create_Shortcuts" :title "&Create Home Menu Shortcut"
  :items ("action_Desktop"
          "action_Application_Menu"))
(defmenu "menuInstall_Firmware" :title "Install &Firmware"
  :items ("action_Firmware_From_Folder"
          "action_Firmware_From_ZIP"))
(defmenu "menu_Tools" :title "&Tools"
  :items ("action_Install_Keys"
          "menuInstall_Firmware"
          "action_Verify_installed_contents"
          "action_Data_Manager"
          separator
          "menu_cabinet_applet"
          "menu_Applets"
          "menu_Create_Shortcuts"
          separator
          "action_Capture_Screenshot"
          "menuTAS"))
(defmenu "menu_Help" :title "&Help"
  :items ("action_Open_Mods_Page"
          "action_Open_UserHandbook"
          separator
          "action_Check_For_Updates"
          "action_Version_Manager"
          separator
          "action_Quick_Start"
          "action_Report_a_Bug"
          "action_Sent_Crash_Reports"
          "action_About"
          "action_Eden_Dependencies"
          "action_Restore_Previous_Version"))
(defmenubar
  :items ("menu_File"
          "menu_Emulation"
          "menu_View"
          "menu_Tools"
          "menu_Multiplayer"
          "menu_Help"))

(defaction "action_Reset_Window_Size_720" :text "Reset Window Size to &720p" :icon-text "Reset Window Size to 720p")
(defaction "action_Reset_Window_Size_900" :text "Reset Window Size to &900p" :icon-text "Reset Window Size to 900p")
(defaction "action_Reset_Window_Size_1440" :text "Reset Window Size to &1440p" :icon-text "Reset Window Size to 1440p")
(defaction "action_Reset_Window_Size_2160" :text "Reset Window Size to &4K" :icon-text "Reset Window Size to 4K")
(defaction "action_Reset_Window_Size_1080" :text "Reset Window Size to &1080p" :icon-text "Reset Window Size to 1080p")
(defaction "action_Install_File_NAND" :text "&Install Files to NAND...")
(defaction "action_Load_File" :text "L&oad File...")
(defaction "action_Load_Folder" :text "Load &Folder...")
(defaction "action_Exit" :text "E&xit")
(defaction "action_Pause" :enabled nil :text "&Pause")
(defaction "action_Stop" :enabled nil :text "&Stop")
(defaction "action_Verify_installed_contents" :text "&Verify Installed Contents")
(defaction "action_Quick_Start" :text "&Quick Start...")
(defaction "action_Report_a_Bug" :text "&Report a Bug...")
(defaction "action_Sent_Crash_Reports" :text "Sent Crash &Reports...")
(defaction "action_About" :text "&About Eglantine")
(defaction "action_Single_Window_Mode" :checkable t :text "Single &Window Mode")
(defaction "action_Configure" :text "&Configure..." :shortcut "Ctrl+," :menu-role "PreferencesRole")
(defaction "action_Enable_Overlay_Applet" :checkable t :text "Enable Overlay Display Applet")
(defaction "action_Show_Filter_Bar" :checkable t :text "Show &Filter Bar")
(defaction "action_Customize_Home_Screen" :text "&Customize Home Screen...")
(defaction "action_Show_Status_Bar" :checkable t :text "Show &Status Bar" :icon-text "Show Status Bar")
(defaction "action_View_Lobby" :text "&Browse Public Game Lobby")
(defaction "action_Start_Room" :text "&Create Room")
(defaction "action_Leave_Room" :enabled nil :text "&Leave Room")
(defaction "action_Connect_To_Room" :text "&Direct Connect to Room")
(defaction "action_Show_Room" :enabled nil :text "&Show Current Room")
(defaction "action_Fullscreen" :checkable t :text "F&ullscreen")
(defaction "action_Fill_Display_In_Fullscreen" :checkable t :text "Fill Display in Fullscreen")
(defaction "action_Restart" :enabled nil :text "&Restart")
(defaction "action_Load_Amiibo" :enabled nil :text "Load/Remove &Amiibo...")
(defaction "action_Open_Mods_Page" :text "Open &Mods Page")
(defaction "action_Check_For_Updates" :text "Check for U&pdates")
(defaction "action_Version_Manager" :text "&Version Manager...")
(defaction "action_Restore_Previous_Version" :text "Restore Previous Version..." :visible nil)
(defaction "action_Open_UserHandbook" :text "&User Handbook")
(defaction "action_Capture_Screenshot" :enabled nil :text "Capture &Screenshot")
(defaction "action_Launch_PhotoViewer" :text "&Album")
(defaction "action_Launch_Cabinet_Nickname_Owner" :text "&Set Nickname and Owner")
(defaction "action_Launch_Cabinet_Eraser" :text "&Delete Game Data")
(defaction "action_Launch_Cabinet_Restorer" :text "&Restore Amiibo")
(defaction "action_Launch_Cabinet_Formatter" :text "&Format Amiibo")
(defaction "action_Launch_MiiEdit" :text "&Mii Editor")
(defaction "action_Configure_Tas" :text "&Configure TAS..." :menu-role "NoRole")
(defaction "action_Configure_Current_Game" :enabled nil :text "Configure C&urrent Game..." :menu-role "NoRole")
(defaction "action_TAS_Start" :enabled nil :text "&Start")
(defaction "action_TAS_Reset" :enabled nil :text "&Reset")
(defaction "action_TAS_Record" :enabled nil :text "R&ecord")
(defaction "action_Launch_Controller" :text "Open &Controller Menu")
(defaction "action_Install_Keys" :text "Install Decryption &Keys")
(defaction "action_Launch_QLaunch" :text "&Home Menu")
(defaction "action_Desktop" :text "&Desktop")
(defaction "action_Application_Menu" :text "&Application Menu")
(defaction "action_Root_Data_Folder" :text "&Root Data Folder")
(defaction "action_NAND_Folder" :text "&NAND Folder")
(defaction "action_SDMC_Folder" :text "&SDMC Folder")
(defaction "action_Mod_Folder" :text "&Mod Folder")
(defaction "action_Log_Folder" :text "&Log Folder")
(defaction "action_Firmware_From_Folder" :text "From Folder")
(defaction "action_Firmware_From_ZIP" :text "From ZIP")
(defaction "action_Eden_Dependencies" :text "&Eglantine Dependencies")
(defaction "action_Data_Manager" :text "&Data Manager")
(defaction "action_Tree_View" :checkable t :text "&Tree View")
(defaction "action_Grid_View" :checkable t :text "&Grid View")
(defaction "actionGame_Icon_Size" :text "Game Icon Size")
(defaction "actionNone" :text "None")
(defaction "action_Show_Game_Name" :checkable t :text "Show Game &Name")
(defaction "action_Show_Performance_Overlay" :checkable t :text "Show &Performance Overlay")
(defaction "action_Show_Shader_Status_Overlay" :checkable t :text "Show Shader Status Overlay")
(defaction "action_Post_Processing_Shaders" :text "Post-Processing S&haders...")
(defaction "action_Carousel_View" :checkable t :text "&Carousel View")
(defaction "action_Save_State" :enabled nil :text "Sa&ve State")
(defaction "action_Load_State" :enabled nil :text "&Load State")
(defaction "action_Save_State_As" :enabled nil :text "Save State &As...")
(defaction "action_Load_State_From_File" :text "Load State &From File...")
(defaction "action_Prev_Save_Slot" :text "&Previous Slot")
(defaction "action_Next_Save_Slot" :text "&Next Slot")
(defaction "action_Delete_Save_Slot" :enabled nil :text "&Delete State in Current Slot")

(defstatus "refresh_button" :kind button :object-name "RefreshButton")
(defstatus "crash_message_badge" :kind button :object-name "CrashMessageBadge" :visible nil)
(defstatus "gpu_accuracy_button" :kind button :object-name "GPUStatusBarButton" :checkable t
  :role "gpu")
(defstatus "graphics_path_button" :kind button :object-name "TogglableStatusBarButton"
  :checkable t
  :tooltip "Graphics path for Switch 2 games. Takes effect at the next game start.")
(defstatus "dock_status_button" :kind button :object-name "DockingStatusBarButton" :checkable t)
(defstatus "filter_status_button" :kind button :object-name "TogglableStatusBarButton"
  :checkable t)
(defstatus "aa_status_button" :kind button :object-name "TogglableStatusBarButton" :checkable t)
(defstatus "post_shader_status_button" :kind button :object-name "TogglableStatusBarButton"
  :checkable t :when "HAS_RESHADE")
(defstatus "volume_button" :kind button :object-name "TogglableStatusBarButton" :checkable t)
(defstatus "savestate_slot_label" :object-name "SaveStateSlotLabel"
  :tooltip "Current save state slot")
(defstatus "tas_label" :object-name "TASlabel")
(defstatus "mcp_status_label" :object-name "McpStatusLabel" :when "YUZU_ENABLE_MCP")
(defstatus "message_label" :stretch t)
(defstatus "shader_building_label" :visible nil
  :tooltip "The amount of shaders currently being built")
(defstatus "res_scale_label" :visible nil
  :tooltip "The current selected resolution scaling multiplier.")
(defstatus "game_fps_label" :visible nil
  :tooltip "How many frames per second the game is currently displaying. This will vary from game to game and scene to scene.")
(defstatus "session_timer_label" :visible nil
  :tooltip "Elapsed time since the game started, including pauses.")
(defstatus "emu_frametime_label" :visible nil
  :tooltip "Time taken to emulate a Switch frame, not counting framelimiting or v-sync. For full-speed emulation this should be at most 16.67 ms.")
(defstatus "firmware_label" :object-name "FirmwareLabel" :visible nil)
(defstatus "multiplayer_status_text" :role "clickable"
  :tooltip "Current connection status")
(defstatus "multiplayer_status_icon" :kind icon :role "clickable")
