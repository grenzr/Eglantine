;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later

(defsort "COLUMN_NAME" :label "Name")
(defsort "COLUMN_PLAY_TIME" :label "Play Time")
(defsort "COLUMN_FILE_TYPE" :label "File Type")
(defsort "COLUMN_SIZE" :label "Size")
(defsort "COLUMN_PATH" :label "Path")

(defcolumn "name" :model "COLUMN_NAME" :stretch t)
(defcolumn "addOns" :model "COLUMN_ADD_ONS" :width 200 :shown-if ("show_add_ons"))
(defcolumn "details" :model "COLUMN_PLAY_TIME" :chars 18
  :shown-if ("show_play_time" "show_types" "show_size"))

(defmenu "game"
  (action "favorite" :text "Favorite" :glyph "StarOutline" :when "program-id"
    :alt-glyph "StarFilled" :alt-when "favorite")
  separator
  (action "boot" :text "Start Game" :glyph "Play")
  (menu :text "Start Game Options" :glyph "Configure"
    (action "boot" :text "Start Game with Custom Configuration")
    (action "boot-global" :text "Start Game without Custom Configuration"))
  separator
  (menu :text "Open Data Folders" :glyph "Folder" :when "program-id"
    (action "open-save" :text "Open Save Data Location" :glyph "SaveData")
    (action "open-mod" :text "Open Mod Data Location" :glyph "ModData")
    (action "open-pipeline-cache" :text "Open Transferable Pipeline Cache"
      :glyph "PipelineCache"))
  (action "prepare-shaders" :text "Pre-compile Shaders" :glyph "Sparkles" :when "program-id"
    :alt-text "Pre-compile Shaders Again" :alt-when "shader-warm")
  separator
  (menu :text "Remove" :glyph "Trash"
    (action "remove-update" :text "Remove Installed Update" :when "program-id")
    (action "remove-dlc" :text "Remove All Installed DLC" :when "program-id")
    (action "remove-custom-config" :text "Remove Custom Configuration")
    (action "remove-cache-storage" :text "Remove Cache Storage")
    separator
    (action "remove-vk-cache" :text "Remove Vulkan Pipeline Cache" :when "program-id")
    (action "remove-all-caches" :text "Remove All Pipeline Caches" :when "program-id")
    (action "remove-shader-warm" :text "Remove Pre-compiled Shaders" :when "shader-warm")
    separator
    (action "remove-all-content" :text "Remove All Installed Contents" :when "program-id"))
  (menu :text "Manage Play Time" :glyph "Clock"
    (action "set-play-time" :text "Edit Play Time Data")
    (action "remove-play-time" :text "Remove Play Time Data"))
  (menu :text "Dump Assets" :glyph "Dump"
    (action "extract-music" :text "Dump Audio" :when "nup" :enabled-if "nup-idle")
    (action "extract-nup" :text "Dump NUP..." :when "nup-archive" :enabled-if "nup-idle")
    (action "dump-romfs" :text "Dump RomFS")
    (action "dump-romfs-sdmc" :text "Dump RomFS to SDMC")
    (action "dump-exefs" :text "Dump ExeFS" :when "exefs-dump")
    (action "extract-nx" :text "Dump NX..." :when "nx-archive" :enabled-if "nx-idle"))
  (action "verify" :text "Verify Integrity" :glyph "Verify")
  (action "copy-tid" :text "Copy Title ID to Clipboard" :glyph "Copy")
  (menu :text "Convert ROM" :glyph "Convert" :inline-unless "nup-dump-nx-convert"
    (action "convert-nup" :text "Convert to NUP..." :when "nup-dump" :enabled-if "nup-idle")
    (action "convert-nx" :text "Convert to NX..." :when "nx-convert" :enabled-if "nx-idle"))
  (menu :text "Manage NX Archive" :glyph "Archive" :when "nx-archive" :enabled-if "nx-idle"
    (action "add-to-nx" :text "Add Update or DLC...")
    (action "remove-from-nx" :text "Remove Update or DLC...")
    separator
    (action "edit-nx-metadata" :text "Edit Title and Icon..."))
  (menu :text "Create Shortcut" :glyph "Shortcut" :when "shortcuts"
    (action "shortcut-desktop" :text "Add to Desktop")
    (action "shortcut-applications" :text "Add to Applications Menu"))
  separator
  (action "edit-nup" :text "Edit NUP Metadata..." :glyph "Pencil" :when "nup-archive"
    :enabled-if "nup-idle")
  (action "configure" :text "Configure Game" :glyph "Configure")
  (action "reset-recommended" :text "Show Recommended Settings Prompt Again" :glyph "Info"
    :when "game-preset"
    :tooltip "Ask about recommended settings the next time you start this game from the game list."))

(defmenu "blank"
  (action "add-directory" :text "&Add New Game Directory" :when "not-tree")
  separator
  (action "customize" :text "&Customize Home Screen..."))

(defmenu "directory"
  (action "move-up" :text "▲ Move Up" :enabled-if "can-move-up")
  (action "move-down" :text "▼ Move Down" :enabled-if "can-move-down")
  (action "open-directory" :text "Open Directory Location")
  (action "deep-scan" :text "Scan Subfolders" :when "custom-dir" :checked-if "deep-scan")
  (action "remove-directory" :text "Remove Game Directory" :when "custom-dir"))

(defmenu "favorites"
  (action "clear-favorites" :text "Clear"))
