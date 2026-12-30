;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later

(defcategory "General" :icon "settings" :pages (general ui updates web))
(defcategory "System" :icon "microchip" :pages (system profiles filesystem network applets))
(defcategory "Graphics" :icon "monitor" :pages (graphics shaders frame-generation graphics-advanced graphics-extensions))
(defcategory "Performance" :icon "sparkles" :pages (cpu gpu))
(defcategory "Audio" :icon "sliders-vertical" :pages (audio))
(defcategory "Controls" :icon "gamepad-2" :pages (controls hotkeys))
(defcategory "Debug" :icon "bug" :separator t :pages (debug mcp))

(defgamecategory "Game" :icon "package" :pages (addons tweaks game-info))
(defgamecategory "System" :icon "microchip" :pages (system cpu network applets))
(defgamecategory "Graphics" :icon "monitor" :pages (graphics shaders frame-generation graphics-advanced graphics-extensions))
(defgamecategory "Audio" :icon "sliders-vertical" :pages (audio))
(defgamecategory "Controls" :icon "gamepad-2" :pages (input-profiles galaxy-mouse))
