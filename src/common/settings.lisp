;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later
;; SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later

(defsettings :namespace "")

(defcategory "Android" :section "Android")
(defcategory "Audio" :section "Audio")
(defcategory "Core" :section "Core")
(defcategory "Cpu" :section "Cpu")
(defcategory "CpuDebug" :section "Cpu")
(defcategory "CpuUnsafe" :section "Cpu")
(defcategory "Overlay" :section "Overlay")
(defcategory "Renderer" :section "Renderer")
(defcategory "RendererAdvanced" :section "Renderer")
(defcategory "RendererHacks" :section "Renderer")
(defcategory "RendererExtensions" :section "Renderer")
(defcategory "RendererDebug" :section "Renderer")
(defcategory "System" :section "System")
(defcategory "SystemAudio" :section "System")
(defcategory "DataStorage" :section "Data Storage")
(defcategory "Debugging" :section "Debugging")
(defcategory "DebuggingGraphics" :section "Debugging")
(defcategory "GpuDriver" :section "GpuDriver")
(defcategory "Miscellaneous" :section "Miscellaneous")
(defcategory "Network" :section "Network")
(defcategory "WebService" :section "WebService")
(defcategory "AddOns" :section "DisabledAddOns")
(defcategory "Controls" :section "Controls")
(defcategory "Ui" :section "UI")
(defcategory "UiAudio" :section "UiAudio")
(defcategory "UiGeneral" :section "UI")
(defcategory "UiLayout" :section "UILayout")
(defcategory "UiGameList" :section "UIGameList")
(defcategory "Screenshots" :section "Screenshots")
(defcategory "Shortcuts" :section "Shortcuts")
(defcategory "Multiplayer" :section "Multiplayer")
(defcategory "Services" :section "Services")
(defcategory "Paths" :section "Paths")
(defcategory "LibraryApplet" :section "LibraryApplet")
(defcategory "RendererMemory" :section "Renderer")

(defplainenum "RestartRequirement" (:underlying "u8" :scoped t)
  "None" "Game" "Emulator")

(defplainenum "Specialization" (:underlying "u8" :scoped nil)
  ("Default" :value 0) "Time" "Hex" "List" "RuntimeList" "Scalar" "Countable" "Paired" "Radio"
  ("Percentage" :value (cxx "(1 << SpecializationAttributeOffset)")))

(defenum "AudioEngine" ("Auto" :name "auto") ("Cubeb" :name "cubeb") ("Sdl3" :name "sdl3")
  ("Null" :name "null"))

(defenum "AudioMode" "Mono" "Stereo" "Surround")

(defenum "Language" "Japanese" "EnglishAmerican" "French" "German" "Italian" "Spanish" "Chinese"
  "Korean" "Dutch" "Portuguese" "Russian" "Taiwanese" "EnglishBritish" "FrenchCanadian"
  "SpanishLatin" "ChineseSimplified" "ChineseTraditional" "PortugueseBrazilian" "Polish" "Thai")

(defenum "Region" "Japan" "Usa" "Europe" "Australia" "China" "Korea" "Taiwan")

(defenum "TimeZone" "Auto" "Default" "Cet" "Cst6Cdt" "Cuba" "Eet" "Egypt" "Eire" "Est" "Est5Edt"
  "Gb" "GbEire" "Gmt" "GmtPlusZero" "GmtMinusZero" "GmtZero" "Greenwich" "Hongkong" "Hst" "Iceland"
  "Iran" "Israel" "Jamaica" "Japan" "Kwajalein" "Libya" "Met" "Mst" "Mst7Mdt" "Navajo" "Nz"
  "NzChat" "Poland" "Portugal" "Prc" "Pst8Pdt" "Roc" "Rok" "Singapore" "Turkey" "Uct" "Universal"
  "Utc" "WSu" "Wet" "Zulu")

(defenum "AnisotropyMode" "Automatic" "Default" "X2" "X4" "X8" "X16")

(defenum "AstcDecodeMode" "Cpu" "Gpu" "CpuAsynchronous")

(defenum "AstcRecompression" "Uncompressed" "Bc1" "Bc3")

(defenum "FramePacingMode" "Target_Auto" "Target_30" "Target_60" "Target_90" "Target_120")

(defenum "VSyncMode" "Immediate" "Mailbox" "Fifo" "FifoRelaxed")

(defenum "VramUsageMode" "Conservative" "Aggressive")

(defenum "RendererBackend" ("Vulkan" :value 1) ("Null" :value 2))

(defenum "GpuAccuracy" "Low" "High")

(defenum "DmaAccuracy" "Default" "Unsafe" "Safe")

(defenum "GpuFenceBehavior" "Default" "Immediate" "Balanced" "Accurate")

(defenum "CpuBackend" "Dynarmic" ("Nce" :value 1) ("ScarletNx" :value 2))

(defenum "CpuAccuracy" "Auto" "Accurate" "Unsafe" "Paranoid" "Debugging")

(defenum "CpuClock" "Normal" "Boost" "Overclock")

(defenum "MemoryLayout" "Memory_4Gb" "Memory_6Gb" "Memory_8Gb" "Memory_10Gb" "Memory_12Gb")

(defenum "ConfirmStop" "Ask_Always" "Ask_Based_On_Game" "Ask_Never")

(defenum "FullscreenMode" "Borderless" "Exclusive")

(defenum "NvdecEmulation" "Off" "Cpu" "Gpu")

(defenum "ResolutionSetup" "Res1_4X" "Res1_2X" "Res3_4X" "Res1X" "Res5_4X" "Res3_2X" "Res2X"
  "Res3X" "Res4X" "Res5X" "Res6X" "Res7X" "Res8X")

(defenum "Nx2RenderTarget" "Legacy" "Target720p" "Target1080p" "Target1440p" "Target2160p")

(defenum "ScalingFilter" "NearestNeighbor" "Bilinear" "Bicubic" "Gaussian" "Lanczos" "ScaleForce"
  "Fsr" "Area" "ZeroTangent" "BSpline" "Mitchell" "Spline1" "Mmpx" "Sgsr" "SgsrEdge" "Fsr3")

(defenum "AntiAliasing" "None" "Fxaa" "Smaa")

(defenum "DlssQuality" "Performance" "Balanced" "Quality" "DLAA")

(defenum "AspectRatio" "R16_9" "R4_3" "R21_9" "R16_10" "Stretch")

(defenum "ConsoleMode" "Handheld" "Docked")

(defenum "AppletMode" "HLE" "LLE" "Disabled")

(defenum "SpirvOptimizeMode" "Never" "OnLoad" "Always")

(defenum "GpuClock" "Normal" "Boost" "Overclock")

(defenum "GpuUnswizzleSize" "VerySmall" "Small" "Normal" "Large" "VeryLarge")

(defenum "GpuUnswizzle" "VeryLow" "Low" "Normal" "Medium" "High")

(defenum "GpuUnswizzleChunk" "VeryLow" "Low" "Normal" "Medium" "High")

(defenum "TemperatureUnits" "Celsius" "Fahrenheit")

(defenum "ExtendedDynamicState" "Disabled" "EDS1" "EDS2" "EDS3")

(defenum "GpuLogLevel" "Off" "Errors" "Standard" "Verbose" "All")

(defenum "GameListMode" "TreeView" "GridView" "CarouselView")

(defenum "SpeedMode" "Standard" "Turbo" "Slow")

(defenum "FrameGenType" "Lsfg" "Fsr3")

(defenum "GraphicsPath" "Hle" "Emulated")

(defenum "Upscaler" "Auto" "Game" "Fsr" "Bilinear" "Dlss" "Dlaa")

(defenum "ColdHintMode" "Off" "WhenRamIsLow" "Always")

(defenum "MeshShaderMode" "Auto" "Native" "ComputeFallback")

(defenum "UpdateChannel" "Unset" "Stable" "ReleaseCandidate" "Daily")

(defenum "UpdateVariant" "Auto" "Standard" "Pgo")

(defmember "Linkage linkage{}")

(defswitchable "cabinet_applet_mode" :type "AppletMode"
  :text "Amiibo editor"
  :default (enum "LLE")
  :category "LibraryApplet")

(defswitchable "controller_applet_mode" :type "AppletMode"
  :text "Controller configuration"
  :default (enum "HLE")
  :category "LibraryApplet")

(defsetting "data_erase_applet_mode" :type "AppletMode"
  :text "Data erase"
  :default (enum "HLE")
  :category "LibraryApplet")

(defswitchable "error_applet_mode" :type "AppletMode"
  :text "Error"
  :default (enum "LLE")
  :category "LibraryApplet")

(defsetting "net_connect_applet_mode" :type "AppletMode"
  :text "Net connect"
  :default (enum "LLE")
  :category "LibraryApplet")

(defswitchable "player_select_applet_mode" :type "AppletMode"
  :text "Player select"
  :default (enum "LLE")
  :category "LibraryApplet")

(defswitchable "swkbd_applet_mode" :type "AppletMode"
  :text "Software keyboard"
  :default (enum "HLE")
  :category "LibraryApplet")

(defswitchable "mii_edit_applet_mode" :type "AppletMode"
  :text "Mii Edit"
  :default (enum "LLE")
  :category "LibraryApplet")

(defswitchable "web_applet_mode" :type "AppletMode"
  :text "Online web"
  :default (enum "HLE")
  :category "LibraryApplet")

(defsetting "shop_applet_mode" :type "AppletMode"
  :text "Shop"
  :default (enum "HLE")
  :category "LibraryApplet")

(defswitchable "photo_viewer_applet_mode" :type "AppletMode"
  :text "Photo viewer"
  :default (enum "LLE")
  :category "LibraryApplet")

(defswitchable "offline_web_applet_mode" :type "AppletMode"
  :text "Offline web"
  :default (enum "LLE")
  :category "LibraryApplet")

(defsetting "login_share_applet_mode" :type "AppletMode"
  :text "Login share"
  :default (enum "HLE")
  :category "LibraryApplet")

(defsetting "wifi_web_auth_applet_mode" :type "AppletMode"
  :text "Wifi web auth"
  :default (enum "HLE")
  :category "LibraryApplet")

(defsetting "my_page_applet_mode" :type "AppletMode"
  :text "My page"
  :default (enum "LLE")
  :category "LibraryApplet")

(defswitchable "enable_overlay" :type "bool"
  :text "Enable Overlay Applet"
  :tooltip "Enables Horizon's built-in overlay applet. Press and hold the home button for 1 second to show it."
  :default nil
  :category "LibraryApplet")

(defswitchable "sink_id" :type "AudioEngine"
  :text "Output Engine:"
  :default (cpp-cond ("defined(__ANDROID__)" (enum "Sdl3")) (t (enum "Auto")))
  :label "output_engine"
  :category "Audio"
  :specialization ("RuntimeList"))

(defswitchable "audio_output_device_id" :type "std::string"
  :text "Output Device:"
  :default "auto"
  :label "output_device"
  :category "Audio"
  :specialization ("RuntimeList"))

(defswitchable "audio_input_device_id" :type "std::string"
  :text "Input Device:"
  :default "auto"
  :label "input_device"
  :category "Audio"
  :specialization ("RuntimeList"))

(defswitchable "sound_index" :type "AudioMode"
  :text "Sound Output Mode:"
  :ranged t
  :default (enum "Stereo")
  :category "SystemAudio"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "volume" :type "u8"
  :text "Volume:"
  :ranged t
  :default 100
  :min 0 :max 200
  :category "Audio"
  :specialization ("Scalar" "Percentage")
  :save t
  :runtime-modifiable t)

(defswitchable "low_audio_latency" :type "bool"
  :text "Low audio latency (SDL3)"
  :tooltip "Asks the audio driver for 256-frame buffers, about 5 ms, instead of its default.
Only the SDL3 output engine uses this, and drivers may keep a longer period.
Turn it off if audio crackles."
  :default nil
  :category "Audio"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defsetting "audio_muted" :type "bool"
  :text "Mute audio"
  :ranged nil
  :default nil
  :category "Audio"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defsetting "dump_audio_commands" :type "bool"
  :ranged nil
  :default nil
  :category "Audio"
  :specialization ("Default")
  :save nil)

(defswitchable "memory_layout_mode" :type "MemoryLayout"
  :text "Memory Layout"
  :tooltip "Increases the amount of emulated RAM.
Doesn't affect performance/stability but may allow HD texture mods to load."
  :ranged t
  :default (enum "Memory_4Gb")
  :category "Core"
  :specialization ("Default")
  :save t)

(defswitchable "use_speed_limit" :type "bool"
  :default t
  :category "Core"
  :specialization ("Paired")
  :save t
  :runtime-modifiable t)

(defswitchable "speed_limit" :type "u16"
  :text "Limit Speed Percent"
  :tooltip "Controls the game's maximum rendering speed, but it's up to each game if it runs faster or not.
200% for a 30 FPS game is 60 FPS, and for a 60 FPS game it will be 120 FPS.
Disabling it means unlocking the framerate to the maximum your PC can reach."
  :ranged t
  :default 100
  :min 0 :max 9999
  :category "Core"
  :specialization ("Countable" "Percentage")
  :save t
  :runtime-modifiable t
  :paired "use_speed_limit")

(defswitchable "slow_speed_limit" :type "u16"
  :text "Slow Speed"
  :tooltip "When the Slow Speed hotkey is pressed, the speed will be limited to this percentage."
  :ranged t
  :default 50
  :min 0 :max 9999
  :category "Core"
  :specialization ("Countable" "Percentage")
  :save t
  :runtime-modifiable t)

(defswitchable "turbo_speed_limit" :type "u16"
  :text "Turbo Speed"
  :tooltip "When the Turbo Speed hotkey is pressed, the speed will be limited to this percentage."
  :ranged t
  :default 200
  :min 0 :max 9999
  :category "Core"
  :specialization ("Countable" "Percentage")
  :save t
  :runtime-modifiable t)

(defsetting "current_speed_mode" :type "SpeedMode"
  :default (enum "Standard")
  :category "Core"
  :specialization ("Default")
  :save nil
  :runtime-modifiable t)

(defswitchable "sync_core_speed" :type "bool"
  :text "Synchronize Core Speed"
  :tooltip "Synchronizes CPU core speed with the game's maximum rendering speed to boost FPS without affecting game speed (animations, physics, etc.).
Can help reduce stuttering at lower framerates."
  :default nil
  :category "Core"
  :specialization ("Default"))

(defswitchable "save_states" :type "bool"
  :text "Enable save states (experimental)"
  :tooltip "Lets you save and load the whole emulated console at any moment.
Takes effect when a game starts: restart the game after changing it.
Uses some extra memory and CPU time while a game runs, even when you never save."
  :default nil
  :category "Core"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil)

(defswitchable "cpu_backend" :type "CpuBackend"
  :text "Backend:"
  :ranged t
  :default (cpp-cond ("defined(HAS_NCE)" (enum "Nce")) (t (enum "Dynarmic")))
  :min (enum "Dynarmic") :max (enum "ScarletNx")
  :category "Cpu")

(defswitchable "cpu_accuracy" :type "CpuAccuracy"
  :ranged t
  :default (enum "Auto")
  :category "Cpu")

(defsetting "jit_code_cache_size" :type "u32"
  :ranged t
  :default 512
  :min (cxx "JitCodeCacheMinMiB") :max (cxx "JitCodeCacheMaxMiB")
  :category "Cpu")

(defswitchable "scarletnx_aot" :type "bool"
  :text "ScarletNX multithreaded ahead-of-time compilation"
  :tooltip "Compile executable code when modules load using multiple host threads. May increase loading time and memory use. Restart the game after changing this setting."
  :default nil
  :category "Cpu"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil)

(defswitchable "cpu_clock" :type "CpuClock"
  :text "CPU Clocks"
  :tooltip "Raises the clock the emulated CPU reports, which removes some FPS limiters.
Weaker CPUs may see reduced performance, and certain games may behave improperly."
  :default (enum "Normal")
  :label "fast_cpu_time"
  :category "System"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "prefer_3d_vcache" :type "bool"
  :text "Pin Emulation Threads to 3D V-Cache CCD"
  :tooltip "On dual-CCD processors with asymmetric L3 cache (such as AMD Ryzen 9 X3D), pins emulated CPU and GPU threads to the 3D V-Cache CCD and offloads background shader/worker threads to the secondary CCD to prevent cross-CCD latency and cache thrashing."
  :default t
  :category "Cpu"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defsetting "cpuopt_page_tables" :type "bool"
  :default t
  :category "CpuDebug")

(defsetting "cpuopt_block_linking" :type "bool"
  :default t
  :category "CpuDebug")

(defsetting "cpuopt_return_stack_buffer" :type "bool"
  :default t
  :category "CpuDebug")

(defsetting "cpuopt_fast_dispatcher" :type "bool"
  :default t
  :category "CpuDebug")

(defsetting "cpuopt_context_elimination" :type "bool"
  :default t
  :category "CpuDebug")

(defsetting "cpuopt_const_prop" :type "bool"
  :default t
  :category "CpuDebug")

(defsetting "cpuopt_misc_ir" :type "bool"
  :default t
  :category "CpuDebug")

(defsetting "cpuopt_reduce_misalign_checks" :type "bool"
  :default t
  :category "CpuDebug")

(defswitchable "cpuopt_fastmem" :type "bool"
  :default t
  :category "CpuDebug")

(defswitchable "cpuopt_fastmem_exclusives" :type "bool"
  :default t
  :category "CpuDebug")

(defsetting "cpuopt_recompile_exclusives" :type "bool"
  :default t
  :category "CpuDebug")

(defsetting "cpuopt_ignore_memory_aborts" :type "bool"
  :default t
  :category "CpuDebug")

(defswitchable "cpuopt_unsafe_host_mmu" :type "bool"
  :default (cpp-cond ("!defined(__APPLE__) && !defined(__linux__) && !defined(__ANDROID__) && !defined(_WIN32)" nil) (t t))
  :category "CpuUnsafe")

(defswitchable "cpuopt_unsafe_unfuse_fma" :type "bool"
  :default t
  :category "CpuUnsafe")

(defswitchable "cpuopt_unsafe_reduce_fp_error" :type "bool"
  :default t
  :category "CpuUnsafe")

(defswitchable "cpuopt_unsafe_ignore_standard_fpcr" :type "bool"
  :default t
  :category "CpuUnsafe")

(defswitchable "cpuopt_unsafe_inaccurate_nan" :type "bool"
  :default t
  :category "CpuUnsafe")

(defswitchable "cpuopt_unsafe_fastmem_check" :type "bool"
  :default t
  :category "CpuUnsafe")

(defswitchable "cpuopt_unsafe_ignore_global_monitor" :type "bool"
  :default t
  :category "CpuUnsafe")

(defswitchable "renderer_backend" :type "RendererBackend"
  :text "API:"
  :tooltip "Changes the output graphics API.
Vulkan is recommended."
  :ranged t
  :default (enum "Vulkan")
  :label "backend"
  :category "Renderer")

(defswitchable "vulkan_device" :type "u32"
  :text "Device:"
  :tooltip "This setting selects the GPU to use (Vulkan only)."
  :default 0
  :category "Renderer"
  :specialization ("RuntimeList"))

(defswitchable "graphics_path" :type "GraphicsPath"
  :text "Graphics path:"
  :tooltip "Selects how Switch 2 games' graphics run.
Emulated GPU (the default) emulates the console's GPU instruction by instruction.
VTX-HLE (NVN) replays the game's own NVN graphics calls directly on Vulkan: much faster in the games it supports, but it does not apply every graphics setting (those are greyed out while it is selected).
Switch 1 games, games without NVN and Vulkan devices that cannot run VTX-HLE always use the emulated GPU. Takes effect at the next game start."
  :default (enum "Emulated")
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil)

(defswitchable "nvn_in_pass_queries" :type "bool"
  :text "Occlusion queries inside render passes"
  :tooltip "Keeps the game's occlusion queries inside the GPU's render passes instead of ending the pass at each result: faster GPU work in games that use many occlusion queries, same picture. VTX-HLE only. Takes effect at the next game start."
  :default t
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil)

(defswitchable "nvn_pipeline_library" :type "bool"
  :text "Fast-linked pipelines (no skipped draws while compiling)"
  :tooltip "Draws whose shaders are still compiling use a quickly linked pipeline instead of being skipped: less pop-in and stutter in new areas, still under test. VTX-HLE only. Takes effect at the next game start."
  :default t
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil)

(defswitchable "nvn_sync_diet" :type "bool"
  :text "Fewer GPU syncs between render passes"
  :tooltip "Drops the two full GPU syncs each render pass carried at its start and end; the one barrier between passes stays, so the picture is the same. Slightly less GPU time per frame. VTX-HLE only. Takes effect at the next game start."
  :default t
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil)

(defswitchable "nvn_shader_refresh" :type "bool"
  :text "Refresh shaders every minute"
  :tooltip "Starts with fresh shaders and rebuilds them every 60 seconds while playing. Use to test black areas that appear after continued play. May cause brief stutters; draws wait for compilation. Existing disk caches are left untouched. VTX-HLE only. Takes effect at the next game start."
  :default nil
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil)

(defmember "ResolutionScalingInfo resolution_info{}")

(defswitchable "resolution_setup" :type "ResolutionSetup"
  :text "Resolution multiplier:"
  :tooltip "Forces to render at a different resolution.
Higher resolutions require more VRAM and bandwidth.
Options lower than 1X can cause artifacts."
  :default (enum "Res1X")
  :category "Renderer")

(defswitchable "nx2_render_target" :type "Nx2RenderTarget"
  :text "Switch 2 render target:"
  :tooltip "Nominal target for Switch 2 games. Eligible render targets scale relative to the console's nominal 1440p docked or 1080p handheld image. Dynamic resolution and lower-resolution effects remain proportional. Vulkan VTX-HLE only; the emulated GPU uses the resolution multiplier. Takes effect at the next game start."
  :default (enum "Legacy")
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable t
  :paired nil
  :restart "Game")

(defswitchable "vsync_mode" :type "VSyncMode"
  :text "VSync Mode:"
  :tooltip "FIFO (VSync) does not drop frames or exhibit tearing but is limited by the screen refresh rate.
FIFO Relaxed allows tearing as it recovers from a slow down.
Mailbox can have lower latency than FIFO and does not tear but may drop frames.
Immediate (no synchronization) presents whatever is available and can exhibit tearing."
  :ranged t
  :default (enum "Fifo")
  :label "use_vsync"
  :category "Renderer"
  :specialization ("RuntimeList")
  :save t
  :runtime-modifiable t)

(defswitchable "scaling_filter" :type "ScalingFilter"
  :text "Window Adapting Filter:"
  :default (enum "ScaleForce")
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "upscaler" :type "Upscaler"
  :text "DLSS Replacement:"
  :tooltip "Selects what replaces a game's own DLSS network when it cannot run natively.
Auto lets the game's network run when available and uses AMD FSR 3.1 otherwise.
AMD FSR forces FSR 3.1 (or FSR 1) in place of the game's DLSS on every game.
Bilinear uses a bilinear copy, and NVIDIA DLSS/DLAA use NVIDIA's upscaler where available.
Takes effect at the next game start."
  :default (enum "Auto")
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "fsr_sharpening_slider" :type "int"
  :text "RCAS Sharpness:"
  :tooltip "Strength of RCAS (AMD's contrast-adaptive sharpening) on the upscaler used in place of a game's DLSS (AMD FSR 3.1); 0% turns it off.
Also sets the sharpening of the AMD FSR 1 and SGSR window adapting filters."
  :ranged t
  :default (cpp-cond ("defined(__ANDROID__)" 0) (t 25))
  :min 0 :max 200
  :category "Renderer"
  :specialization ("Scalar" "Percentage")
  :save t
  :runtime-modifiable t)

(defswitchable "nvidia_dlss" :type "bool"
  :text "Use NVIDIA DLSS in place of a game's DLSS or anti-aliasing"
  :tooltip "Uses NVIDIA DLSS on GeForce RTX cards in place of a Switch 2 game's own DLSS, instead of AMD FSR 3.1, or in place of its own anti-aliasing / upscaling.
Needs NVIDIA's Streamline loader, and NVIDIA DLSS unless the NVIDIA app has downloaded it; Eglantine does not ship NVIDIA's files. Use the download button below.
Works in The Legend of Zelda: Ocarina of Time.
Takes effect when a game starts."
  :default nil
  :category "Renderer")

(defswitchable "nvidia_dlss_quality" :type "DlssQuality"
  :text "NVIDIA DLSS Quality:"
  :tooltip "Selects the NVIDIA DLSS upscaling quality mode:
Performance, Balanced, Quality, or DLAA (native resolution anti-aliasing).
In Ocarina of Time, DLAA renders 3D at full 1440p (Docked), while Quality, Balanced, and Performance upscale from 1080p to 1440p."
  :default (enum "Quality")
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "aspect_ratio" :type "AspectRatio"
  :text "Aspect Ratio:"
  :tooltip "Stretches the renderer to fit the specified aspect ratio.
Most games only support 16:9, so modifications are required to get other ratios.
Also controls the aspect ratio of captured screenshots."
  :ranged t
  :default (enum "R16_9")
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "anti_aliasing" :type "AntiAliasing"
  :text "Anti-Aliasing Method:"
  :tooltip "The anti-aliasing method to use.
SMAA offers the best quality.
FXAA can produce a more stable picture in lower resolutions."
  :default (enum "None")
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "post_shader_chain" :type "std::string"
  :default (cxx "std::string()")
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "post_shader_preset" :type "std::string"
  :default (cxx "std::string()")
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "post_shader_enabled" :type "bool"
  :text "Enable post-processing effects"
  :tooltip "Applies post-processing effects to the final image."
  :default t
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "frame_gen" :type "bool"
  :text "Enable Frame Generation"
  :default nil
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil)

(defswitchable "frame_gen_type" :type "FrameGenType"
  :text "Frame Generation Type"
  :default (enum "Fsr3")
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil
  :paired "frame_gen")

(defswitchable "frame_gen_multiplier" :type "u32"
  :text "Frame Generation Multiplier"
  :ranged t
  :default 2
  :min 2 :max 4
  :category "Renderer"
  :specialization ("Countable")
  :save t
  :runtime-modifiable nil
  :paired "frame_gen")

(defswitchable "frame_gen_target_rate" :type "u32"
  :text "Target Frame Rate"
  :ranged t
  :default 0
  :min 0 :max 240
  :category "Renderer"
  :specialization ("Countable")
  :save t
  :runtime-modifiable t
  :paired "frame_gen")

(defswitchable "frame_gen_flow_scale_auto" :type "bool"
  :text "Auto Flow Scale"
  :default t
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil
  :paired "frame_gen")

(defswitchable "frame_gen_flow_scale" :type "u32"
  :text "Flow Scale"
  :ranged t
  :default 75
  :min 25 :max 100
  :category "Renderer"
  :specialization ("Countable" "Percentage")
  :save t
  :runtime-modifiable t
  :paired "frame_gen")

(defswitchable "frame_gen_queue_target" :type "u32"
  :text "Queue Target"
  :ranged t
  :default 0
  :min 0 :max 2
  :category "Renderer"
  :specialization ("Countable")
  :save t
  :runtime-modifiable nil
  :paired "frame_gen")

(defswitchable "frame_gen_dump_flow" :type "bool"
  :text "Dump Optical Flow"
  :default nil
  :category "Renderer")

(defswitchable "use_asynchronous_gpu_emulation" :type "bool"
  :text "Use asynchronous GPU emulation"
  :tooltip "Uses an extra CPU thread for rendering.
This option should always remain enabled."
  :default t
  :category "Renderer")

(defswitchable "fullscreen_mode" :type "FullscreenMode"
  :text "Fullscreen Mode:"
  :tooltip "The method used to render the window in fullscreen.
Borderless offers the best compatibility with the on-screen keyboard that some games request for input.
Exclusive fullscreen may offer better performance and better Freesync/Gsync support."
  :ranged t
  :default (cpp-cond ("defined(_WIN32)" (enum "Borderless")) (t (enum "Exclusive")))
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "fullscreen_on_launch" :type "bool"
  :text "Automatically launches in fullscreen"
  :tooltip "Switches to fullscreen automatically when a game starts."
  :default nil
  :category "Renderer")

(defswitchable "bg_red" :type "u8"
  :ranged nil
  :default 0
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "bg_green" :type "u8"
  :ranged nil
  :default 0
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "bg_blue" :type "u8"
  :ranged nil
  :default 0
  :category "Renderer"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "gpu_accuracy" :type "GpuAccuracy"
  :text "GPU Mode:"
  :tooltip "Controls the GPU emulation mode.
Most games render fine with Fast, but Accurate is still required for some.
Particles tend to only render correctly with Accurate mode."
  :ranged t
  :default (cpp-cond ("defined(__ANDROID__)" (enum "Low")) (t (enum "High")))
  :category "RendererAdvanced"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defmember "GpuAccuracy current_gpu_accuracy{GpuAccuracy::High}")

(defswitchable "dma_accuracy" :type "DmaAccuracy"
  :text "DMA Accuracy:"
  :tooltip "Controls the DMA read mode.
Unsafe is faster, while Safe is more stable and can fix issues in some games.
Default follows the GPU Accuracy setting."
  :ranged t
  :default (enum "Default")
  :category "RendererAdvanced"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "gpu_fence_behavior" :type "GpuFenceBehavior"
  :text "GPU Fence Behavior:"
  :tooltip "Controls the GPU fence synchronization behavior.
Immediate is the fastest option, but can introduce some issues.
Balanced offers better compatibility and may fix issues in some games.
Accurate further improves compatibility at the cost of some performance.
Default follows the GPU Mode setting."
  :ranged t
  :default (enum "Default")
  :min (enum "Default") :max (enum "Accurate")
  :category "RendererAdvanced"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "vram_usage_mode" :type "VramUsageMode"
  :text "VRAM Usage Mode:"
  :tooltip "Selects whether the emulator should prefer to conserve memory or make maximum usage of available video memory for performance.
Aggressive mode may impact performance of other applications such as recording software."
  :ranged t
  :default (enum "Conservative")
  :category "RendererAdvanced")

(defswitchable "vram_reserve_mib" :type "int"
  :text "VRAM Reserve (MiB):"
  :tooltip "Video memory kept free of what the driver allows the emulator, in MiB.
-1 is automatic: an eighth of it, at most 1024 MiB. Less reserve leaves more room for textures, but other programs and the driver may then need to page memory."
  :ranged t
  :default -1
  :min -1 :max 4096
  :category "RendererAdvanced"
  :specialization ("Countable"))

(defswitchable "nvdec_emulation" :type "NvdecEmulation"
  :text "NVDEC emulation:"
  :tooltip "Specifies how videos should be decoded.
It can either use the CPU or the GPU for decoding, or perform no decoding at all (black screen on videos).
In most cases, GPU decoding provides the best performance."
  :default (cpp-cond ("defined(__ANDROID__)" (enum "Cpu")) (t (enum "Gpu")))
  :category "RendererAdvanced")

(defswitchable "max_anisotropy" :type "AnisotropyMode"
  :text "Anisotropic Filtering:"
  :tooltip "Controls the quality of texture rendering at oblique angles.
Safe to set at 16x on most GPUs."
  :ranged t
  :default (cpp-cond ("defined(__ANDROID__)" (enum "Default")) (t (enum "Automatic")))
  :category "RendererAdvanced")

(defswitchable "accelerate_astc" :type "AstcDecodeMode"
  :text "ASTC Decoding Method:"
  :tooltip "This option controls how ASTC textures should be decoded.
CPU: Use the CPU for decoding.
GPU: Use the GPU's compute shaders to decode ASTC textures (recommended).
CPU Asynchronously: Use the CPU to decode ASTC textures on demand. EliminatesASTC decoding
stuttering but may present artifacts."
  :ranged t
  :default (enum "Gpu")
  :category "RendererAdvanced")

(defswitchable "frame_pacing_mode" :type "FramePacingMode"
  :text "Frame Pacing Mode (Vulkan only)"
  :tooltip "Controls how the emulator manages frame pacing to reduce stuttering and make the frame rate smoother and more consistent."
  :ranged t
  :default (enum "Target_Auto")
  :min (enum "Target_Auto") :max (enum "Target_120")
  :category "RendererAdvanced"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "astc_recompression" :type "AstcRecompression"
  :text "ASTC Recompression Method:"
  :tooltip "Most GPUs lack support for ASTC textures and must decompress to anintermediate format: RGBA8.
BC1/BC3: The intermediate format will be recompressed to BC1 or BC3 format,
 saving VRAM but degrading image quality."
  :ranged t
  :default (enum "Bc3")
  :category "RendererAdvanced")

(defswitchable "nvn_smart_bc" :type "bool"
  :text "Smart BC stand-ins (VTX-HLE only)"
  :tooltip "Holds each ASTC texture in the BC format its channels need: BC4 for luminance,
BC5 for luminance and alpha, BC1 for opaque colour (half the VRAM of BC3) and
BC3 for the rest. Off: BC3 everywhere. Applied when the graphics path is VTX-HLE
and ASTC recompression is BC3; needs a restart."
  :default t
  :category "RendererAdvanced")

(defswitchable "sync_memory_operations" :type "bool"
  :text "Sync Memory Operations"
  :tooltip "Ensures data consistency between compute and memory operations.
This option fixes issues in games, but may degrade performance.
Unreal Engine 4 games often see the most significant changes thereof."
  :default nil
  :category "RendererAdvanced"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "renderer_force_max_clock" :type "bool"
  :text "Force maximum clocks (Vulkan only)"
  :tooltip "Runs work in the background while waiting for graphics commands to keep the GPU from lowering its clock speed."
  :default nil
  :label "force_max_clock"
  :category "RendererAdvanced")

(defswitchable "use_disk_shader_cache" :type "bool"
  :text "Use persistent pipeline cache"
  :tooltip "Allows saving shaders to storage for faster loading on following game boots.
Disabling it is only intended for debugging."
  :default t
  :category "RendererAdvanced")

(defswitchable "use_vulkan_driver_pipeline_cache" :type "bool"
  :text "Use Vulkan pipeline cache"
  :tooltip "Enables GPU vendor-specific pipeline cache.
This option can improve shader loading time significantly in cases where the Vulkan driver does not store pipeline cache files internally."
  :default t
  :category "RendererAdvanced"
  :specialization ("Default"))

(defswitchable "mesh_shader_mode" :type "MeshShaderMode"
  :text "Task/mesh shaders"
  :tooltip "How the task and mesh shader geometry of Switch 2 games is drawn.
Task/mesh shaders: the GPU's own task and mesh stages (VK_EXT_mesh_shader).
Compute fallback: compute dispatches instead, for a driver that draws that geometry wrong or crashes.
Auto: the compute fallback on AMD drivers, which lose the device with these task shaders, and the GPU's own stages elsewhere. Mario Kart World on NVN (VTX-HLE) keeps the GPU's own stages on AMD's Windows driver.
GPUs without VK_EXT_mesh_shader always use the compute fallback.
Takes effect when a game starts."
  :default (enum "Auto")
  :category "RendererAdvanced")

(defswitchable "graphics_pipeline_library" :type "bool"
  :text "Link pipelines from shared parts (experimental)"
  :tooltip "Uses VK_EXT_graphics_pipeline_library: a new pipeline whose shaders another pipeline already compiled as parts is linked from them in a few milliseconds. Others compile whole, as with this off, and their parts compile in the background for the next one.
Experimental: the gain is limited to pipelines new to the driver's cache, and shader modules are kept in memory for reuse.
Needs fast linking support from the driver. Takes effect when a game starts."
  :default nil
  :category "RendererAdvanced")

(defswitchable "force_maxwell_vertex" :type "bool"
  :text "Force Maxwell lowering for vertex shaders"
  :tooltip "Lowers native vertex programs from Ampere SASS to Maxwell before translating them, instead of using the direct Ampere frontend.
The same lowering is used automatically for a vertex program whose direct translation is rejected or whose pipeline fails to build.
Takes effect for shaders translated afterwards."
  :default nil
  :category "RendererAdvanced")

(defsetting "private_driver_shader_cache" :type "bool"
  :default t
  :category "RendererAdvanced"
  :specialization ("Paired")
  :save t
  :runtime-modifiable nil
  :paired nil
  :restart "Emulator")

(defsetting "driver_shader_cache_size" :type "u32"
  :ranged t
  :default 10
  :min 1 :max 1024
  :category "RendererAdvanced"
  :specialization ("Countable")
  :save t
  :runtime-modifiable nil
  :paired "private_driver_shader_cache"
  :restart "Emulator")

(defsetting "cold_hint_mode" :type "ColdHintMode"
  :text "Release uploaded guest memory"
  :tooltip "Hands the guest memory of textures and buffers already on the GPU back to the operating system (Mario Kart World: about 1.2 GB).
When RAM is low: only marks it to be reclaimed first, and pages it out only while the system is short of memory.
Always: pages it out every few seconds, which stalls rendering for tens to hundreds of milliseconds each time."
  :default (enum "WhenRamIsLow")
  :category "RendererMemory"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "enable_compute_pipelines" :type "bool"
  :text "Enable Compute Pipelines (Intel Vulkan Only)"
  :tooltip "Required by some games.
This setting only exists for Intel proprietary drivers and may crash if enabled.
Compute pipelines are always enabled on all other drivers."
  :default nil
  :category "RendererAdvanced")

(defswitchable "use_video_framerate" :type "bool"
  :text "Sync to framerate of video playback"
  :tooltip "Run the game at normal speed during video playback, even when the framerate is unlocked."
  :default nil
  :category "RendererAdvanced")

(defswitchable "mkw_30fps" :type "bool"
  :text "Mario Kart World: 30 FPS mode"
  :tooltip "Forces the game to use its native 30 FPS mode at normal game speed. Takes effect after restarting the game."
  :default nil
  :category "RendererAdvanced")

(defswitchable "mkw_dynamic_fps" :type "bool"
  :text "Mario Kart World: dynamic FPS (experimental)"
  :tooltip "Lets the game adjust between 30 and 60 FPS using whole-frame timing to maintain normal game speed. Takes effect after restarting the game and takes precedence over the 30 FPS mode."
  :default nil
  :category "RendererAdvanced")

(defswitchable "hyrule_dynamic_fps" :type "bool"
  :text "Hyrule Warriors: Age of Imprisonment: dynamic FPS (experimental)"
  :tooltip "Drops to 30 FPS with the game's split-screen time step while the game runs below about 50 FPS, so heavy slowdowns don't slow down the game, and tries 60 FPS again every few seconds."
  :default nil
  :category "RendererAdvanced")

(defswitchable "hyrule_30fps" :type "bool"
  :text "Hyrule Warriors: Age of Imprisonment: 30 FPS mode"
  :tooltip "Always runs at 30 FPS with the game's split-screen time step, at normal game speed. Takes precedence over dynamic FPS."
  :default nil
  :category "RendererAdvanced")

(defswitchable "yoshi_sync_movie_submits" :type "bool"
  :text "Yoshi: Synchronize GPU submissions during movies"
  :tooltip "Prevents a green title movie when asynchronous GPU emulation is enabled."
  :default t
  :category "RendererAdvanced")

(defswitchable "use_reactive_flushing" :type "bool"
  :text "Enable Reactive Flushing"
  :tooltip "Uses reactive flushing instead of predictive flushing, allowing more accurate memory syncing."
  :default (cpp-cond ("defined(__ANDROID__)" nil) (t t))
  :category "RendererAdvanced")

(defswitchable "barrier_feedback_loops" :type "bool"
  :text "Barrier feedback loops"
  :tooltip "Improves rendering of transparency effects in specific games."
  :default t
  :category "RendererAdvanced")

(defswitchable "enable_buffer_history" :type "bool"
  :text "Enable buffer history"
  :tooltip "Enables access to previous buffer states.
This option may improve rendering quality and performance consistency in some games."
  :default nil
  :category "RendererAdvanced"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(cpp-when "defined(__ANDROID__)"
  (defswitchable "use_optimized_vertex_buffers" :type "bool"
    :default nil
    :category "RendererAdvanced"
    :specialization ("Default")
    :save t
    :runtime-modifiable t))

(defswitchable "gpu_clock" :type "GpuClock"
  :text "GPU Clocks"
  :tooltip "Makes the game believe GPU work finishes faster than it does, so it stops lowering resolution and render distance to fit the Switch's clocks."
  :default (enum "Boost")
  :label "fast_gpu_time"
  :category "System"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "skip_cpu_inner_invalidation" :type "bool"
  :text "Skip CPU Inner Invalidation"
  :tooltip "Skips certain cache invalidations during memory updates, reducing CPU usage and improving latency. This may cause soft-crashes."
  :default nil
  :category "RendererHacks"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "pin_gpu_threads" :type "bool"
  :text "Pin GPU threads"
  :tooltip "Pins the GPU front, GPU back and GPU-adjacent worker threads to separate physical performance cores when the host topology allows it."
  :default nil
  :category "RendererHacks"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitch "EDEN_NX2_PIN_GPU_THREADS" :type string :category Diagnostics)

(defswitchable "async_presentation" :type "bool"
  :text "Enable asynchronous presentation (Vulkan only)"
  :tooltip "Slightly improves performance by moving presentation to a separate CPU thread."
  :default (cpp-cond ("defined(__ANDROID__)" t) (t nil))
  :category "RendererHacks")

(defswitchable "fix_bloom_effects" :type "bool"
  :text "Fix bloom effects"
  :tooltip "Removes bloom in Burnout."
  :default nil
  :category "RendererHacks")

(defswitchable "emulate_bgr565" :type "bool"
  :default nil
  :category "RendererHacks")

(defswitchable "use_asynchronous_shaders" :type "bool"
  :text "Enable asynchronous shader compilation"
  :tooltip "May reduce shader stutter."
  :default t
  :category "RendererHacks")

(defswitchable "gpu_unswizzle_texture_size" :type "GpuUnswizzleSize"
  :text "GPU Unswizzle Max Texture Size"
  :tooltip "Sets the maximum size (MiB) for GPU-based texture unswizzling.
While the GPU is faster for medium and large textures, the CPU may be more efficient for very small ones.
Adjust this to find the balance between GPU acceleration and CPU overhead."
  :default (enum "Large")
  :category "RendererHacks"
  :specialization ("Default"))

(defswitchable "gpu_unswizzle_stream_size" :type "GpuUnswizzle"
  :text "GPU Unswizzle Stream Size"
  :tooltip "Sets the maximum amount of texture data (in MiB) processed per frame.
Higher values can reduce stutter during texture loading but may impact frame consistency."
  :default (enum "Medium")
  :category "RendererHacks"
  :specialization ("Default"))

(defswitchable "gpu_unswizzle_chunk_size" :type "GpuUnswizzleChunk"
  :text "GPU Unswizzle Chunk Size"
  :tooltip "Determines the number of depth slices processed in a single dispatch.
Increasing this can improve throughput on high-end GPUs but may cause TDR or driver timeouts on weaker hardware."
  :default (enum "Medium")
  :category "RendererHacks"
  :specialization ("Default"))

(defswitchable "gpu_unswizzle_enabled" :type "bool"
  :text "GPU Unswizzle"
  :tooltip "Accelerates BCn 3D texture decoding using GPU compute.
Disable if experiencing crashes or graphical glitches."
  :default nil
  :category "RendererHacks")

(defswitchable "dyna_state" :type "ExtendedDynamicState"
  :text "Extended Dynamic State"
  :tooltip "Controls the number of features that can be used in Extended Dynamic State.
Higher states allow for more features and can increase performance, but may cause additional graphical issues."
  :default (cpp-cond ("defined(__ANDROID__)" (enum "Disabled")) ("defined(__APPLE__)" (enum "Disabled")) (t (enum "EDS2")))
  :category "RendererExtensions")

(defswitchable "sample_shading" :type "u32"
  :text "Sample Shading"
  :tooltip "Allows the fragment shader to execute per sample in a multi-sampled fragment instead of once per fragment. Improves graphics quality at the cost of performance.
Higher values improve quality but degrade performance."
  :ranged t
  :default 0
  :min 0 :max 100
  :label "sample_shading_fraction"
  :category "RendererExtensions"
  :specialization ("Scalar"))

(defswitchable "vertex_input_dynamic_state" :type "bool"
  :text "Vertex Input Dynamic State"
  :tooltip "Enables vertex input dynamic state feature for better quality and performance."
  :default (cpp-cond ("defined(__ANDROID__)" nil) (t t))
  :category "RendererExtensions")

(defsetting "renderer_debug" :type "bool"
  :default nil
  :label "debug"
  :category "RendererDebug")

(defsetting "renderer_shader_feedback" :type "bool"
  :default nil
  :label "shader_feedback"
  :category "RendererDebug")

(defsetting "enable_nsight_aftermath" :type "bool"
  :default nil
  :label "nsight_aftermath"
  :category "RendererDebug")

(defsetting "disable_shader_loop_safety_checks" :type "bool"
  :default nil
  :category "RendererDebug")

(defsetting "enable_renderdoc_hotkey" :type "bool"
  :default nil
  :label "renderdoc_hotkey"
  :category "RendererDebug")

(cpp-when "defined(__ANDROID__) && defined(ARCHITECTURE_arm64)"
  (defsetting "patch_old_qcom_drivers" :type "bool"
    :default nil
    :category "RendererDebug"))

(defswitchable "disable_buffer_reorder" :type "bool"
  :default nil
  :category "RendererDebug"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defswitchable "language_index" :type "Language"
  :text "Language:"
  :tooltip "This option can be overridden when region setting is auto-select"
  :ranged t
  :default (enum "EnglishAmerican")
  :category "System")

(defswitchable "region_index" :type "Region"
  :text "Region:"
  :tooltip "The region of the console."
  :ranged t
  :default (enum "Usa")
  :category "System")

(defswitchable "time_zone_index" :type "TimeZone"
  :text "Time Zone:"
  :tooltip "The time zone of the console."
  :ranged t
  :default (enum "Auto")
  :category "System")

(defsetting "serial_battery" :type "u32"
  :default 0
  :category "Debugging")

(defsetting "serial_unit" :type "u32"
  :default 0
  :category "Debugging")

(defswitchable "custom_rtc_enabled" :type "bool"
  :default nil
  :category "System"
  :specialization ("Paired")
  :save t
  :runtime-modifiable t)

(defswitchable "custom_rtc" :type "s64"
  :text "Custom RTC Date:"
  :tooltip "This option allows to change the clock of the console.
Can be used to manipulate time in games."
  :default 0
  :category "System"
  :specialization ("Time")
  :save nil
  :runtime-modifiable t
  :paired "custom_rtc_enabled")

(defswitchable "custom_rtc_offset" :type "s64"
  :ranged t
  :default 0
  :min (cxx "(std::numeric_limits<int>::min)()") :max (cxx "(std::numeric_limits<int>::max)()")
  :category "System"
  :specialization ("Countable")
  :save t
  :runtime-modifiable t)

(defswitchable "rng_seed_enabled" :type "bool"
  :default nil
  :category "System"
  :specialization ("Paired")
  :save t
  :runtime-modifiable t
  :paired nil
  :restart "Game")

(defswitchable "rng_seed" :type "u32"
  :text "RNG Seed"
  :tooltip "Controls the seed of the random number generator.
Mainly used for speedrunning."
  :default 0
  :category "System"
  :specialization ("Hex")
  :save t
  :runtime-modifiable t
  :paired "rng_seed_enabled"
  :restart "Game")

(defsetting "device_name" :type "std::string"
  :text "Device Name"
  :tooltip "The name of the console."
  :default "Eglantine"
  :category "System"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defsetting "current_user" :type "s32"
  :default 0
  :category "System")

(defswitchable "use_docked_mode" :type "ConsoleMode"
  :text "Console Mode:"
  :tooltip "Selects if the console is in Docked or Handheld mode.
Games will change their resolution, details and supported controllers and depending on this setting.
Setting to Handheld can help improve performance for low end systems."
  :default (enum "Handheld")
  :category "System"
  :specialization ("Radio")
  :save t
  :runtime-modifiable t)

(defmember "InputSetting<std::array<PlayerInput, 10>> players")

(defsetting "disable_wgi_xinput" :type "bool"
  :default nil
  :category "Controls"
  :specialization ("Default")
  :save (cpp-cond ("defined(_WIN32)" t) (t nil)))

(defsetting "enable_raw_input" :type "bool"
  :default nil
  :category "Controls"
  :specialization ("Default")
  :save (cpp-cond ("defined(_WIN32)" t) (t nil)))

(defsetting "controller_navigation" :type "bool"
  :default t
  :category "Controls")

(defsetting "enable_joycon_driver" :type "bool"
  :default t
  :category "Controls")

(defsetting "enable_procon_driver" :type "bool"
  :default nil
  :category "Controls")

(defswitchable "vibration_enabled" :type "bool"
  :default t
  :category "Controls")

(defswitchable "enable_accurate_vibrations" :type "bool"
  :default nil
  :category "Controls")

(defsetting "hd_rumble_enabled" :type "bool"
  :default t
  :category "Controls")

(defsetting "hd_rumble_warn_count" :type "int"
  :default 0
  :category "Controls")

(defmember "std::atomic<int> nx2_active_mode{0}")

(defsetting "renhdrum_available" :type "bool"
  :default nil
  :category "Controls"
  :specialization ("Default")
  :save nil)

(defswitchable "hd_rumble_gain" :type "int"
  :default 100
  :category "Controls")

(defswitchable "hd_rumble_low_boost" :type "int"
  :default 0
  :category "Controls")

(defsetting "sw2_rumble_gain" :type "int"
  :default 100
  :category "Controls")

(defsetting "sw2_jc2_rumble_gain" :type "int"
  :default 100
  :category "Controls")

(defsetting "sw2_pro2_rumble_gain" :type "int"
  :default 100
  :category "Controls")

(defsetting "switch2_rumble_weak_boost" :type "int"
  :default 0
  :category "Controls")

(defsetting "switch2_jc2_rumble_strength" :type "int"
  :default 100
  :category "Controls")

(defsetting "switch2_pro2_rumble_strength" :type "int"
  :default 100
  :category "Controls")

(defsetting "sw2_auto_connect" :type "bool"
  :default t
  :category "Controls")

(defsetting "sw2_ble_scan_mode" :type "int"
  :default 0
  :category "Controls")

(defsetting "sw2_ble_backend" :type "int"
  :default 0
  :category "Controls")

(defsetting "sw2_sleep_on_exit" :type "bool"
  :default t
  :category "Controls")

(defsetting "sw2_bond_to_host" :type "bool"
  :default nil
  :category "Controls")

(defsetting "sw2_inactivity_sleep_min" :type "int"
  :default 15
  :category "Controls")

(defsetting "sw2_stick_deadzone" :type "int"
  :default 5
  :category "Controls")

(defswitchable "sw2_mouse_enabled" :type "bool"
  :default t
  :category "Controls")

(defswitchable "sw2_mouse_slots_config" :type "std::string"
  :default (cxx "std::string()")
  :category "Controls")

(defswitchable "galaxy_mouse_config" :type "std::string"
  :default (cxx "std::string()")
  :category "Controls")

(defsetting "switch2_mouse_source" :type "int"
  :default 0
  :category "Controls")

(defsetting "switch2_pc_mouse_cursor_mode" :type "int"
  :default 0
  :category "Controls")

(defsetting "switch2_pc_mouse_click_map" :type "bool"
  :default t
  :category "Controls")

(defsetting "switch2_pc_wasd_stick" :type "bool"
  :default nil
  :category "Controls")

(defsetting "switch2_pc_wasd_up" :type "int"
  :default 87
  :category "Controls")

(defsetting "switch2_pc_wasd_down" :type "int"
  :default 83
  :category "Controls")

(defsetting "switch2_pc_wasd_left" :type "int"
  :default 65
  :category "Controls")

(defsetting "switch2_pc_wasd_right" :type "int"
  :default 68
  :category "Controls")

(defsetting "sw2_mouse_mode" :type "int"
  :default 1
  :category "Controls")

(defswitchable "sw2_mouse_hand_override" :type "int"
  :default 0
  :category "Controls")

(defswitchable "sw2_mouse_sensitivity" :type "int"
  :default 100
  :category "Controls")

(defsetting "sw2_mouse_stabilizer" :type "int"
  :default 1
  :category "Controls")

(defsetting "sw2_mouse_smoothing_1000hz" :type "bool"
  :default t
  :category "Controls")

(defsetting "sw2_mouse_liftoff_threshold" :type "int"
  :default 1000
  :category "Controls")

(defsetting "sw2_gyro_mode" :type "int"
  :default 0
  :category "Controls")

(defsetting "sw2_gyro_horizon_lock" :type "bool"
  :default nil
  :category "Controls")

(defsetting "sw2_gyro_soft_deadzone" :type "int"
  :default 0
  :category "Controls")

(defsetting "sw2_djg_enabled" :type "bool"
  :default nil
  :category "Controls")

(defsetting "sw2_djg_dominant_side" :type "int"
  :default 1
  :category "Controls")

(defsetting "sw2_djg_trigger_action" :type "int"
  :default 0
  :category "Controls")

(defsetting "sw2_gyro_bias_l" :type "std::string"
  :default ""
  :category "Controls")

(defsetting "sw2_gyro_bias_r" :type "std::string"
  :default ""
  :category "Controls")

(defsetting "sw2_gyro_bias_pro" :type "std::string"
  :default ""
  :category "Controls")

(defsetting "sw2_mag_cal_l" :type "std::string"
  :default ""
  :category "Controls")

(defsetting "sw2_mag_cal_r" :type "std::string"
  :default ""
  :category "Controls")

(defsetting "sw2_mag_cal_pro" :type "std::string"
  :default ""
  :category "Controls")

(defsetting "sw2_btn_preset" :type "int"
  :default 0
  :category "Controls")

(defswitchable "sw2_btn_gl_action" :type "int"
  :default 0
  :category "Controls")

(defswitchable "sw2_btn_gr_action" :type "int"
  :default 0
  :category "Controls")

(defswitchable "sw2_btn_c_action" :type "int"
  :default 0
  :category "Controls")

(defswitchable "sw2_btn_gl_chord" :type "u32"
  :default 0
  :category "Controls")

(defswitchable "sw2_btn_gr_chord" :type "u32"
  :default 0
  :category "Controls")

(defswitchable "sw2_btn_c_chord" :type "u32"
  :default 0
  :category "Controls")

(defsetting "hd_rumble_usb_interval_ms" :type "int"
  :default 15
  :category "Controls")

(defsetting "hd_rumble_envelope_5ms" :type "bool"
  :default t
  :category "Controls")

(defsetting "hd_rumble_frequency_in_packet" :type "bool"
  :default t
  :category "Controls")

(defsetting "hd_rumble_crisp_notes" :type "bool"
  :default t
  :category "Controls")

(defsetting "hd_rumble_bluetooth_level" :type "int"
  :default 3
  :category "Controls")

(defsetting "hd_rumble_bt_after_input" :type "bool"
  :default t
  :category "Controls")

(defsetting "hd_rumble_bt_fast" :type "bool"
  :default t
  :category "Controls")

(defsetting "hd_rumble_bt_crisp_notes" :type "bool"
  :default t
  :category "Controls")

(defsetting "hd_rumble_bt_mode" :type "int"
  :default 0
  :category "Controls")

(defsetting "hd_rumble_usb_no_queue" :type "bool"
  :default t
  :category "Controls")

(defsetting "hd_rumble_frequency_both_bands" :type "bool"
  :default t
  :category "Controls")

(defsetting "hd_rumble_usb_auto_slow" :type "bool"
  :default t
  :category "Controls")

(defsetting "dualsense_hd_haptics" :type "bool"
  :default t
  :category "Controls")

(defsetting "dualsense_speaker_volume" :type "int"
  :default 60
  :category "Controls")

(defsetting "dualsense_haptics_enabled" :type "bool"
  :default t
  :category "Controls")

(defsetting "dualsense_haptics_volume" :type "int"
  :default 100
  :category "Controls")

(defsetting "dualsense_crisp_notes" :type "bool"
  :default t
  :category "Controls")

(defsetting "xbox_rumble_enabled" :type "bool"
  :default t
  :category "Controls")

(defsetting "xbox_motor_strength" :type "int"
  :default 100
  :category "Controls")

(defsetting "xbox_rumble_mode" :type "int"
  :default 0
  :category "Controls")

(defsetting "xbox_detail_mix" :type "int"
  :default 50
  :category "Controls")

(defsetting "xbox_hit_accents" :type "int"
  :default 50
  :category "Controls")

(defsetting "xbox_trigger_mix" :type "int"
  :default 20
  :category "Controls")

(defswitchable "motion_enabled" :type "bool"
  :default t
  :category "Controls")

(defsetting "udp_input_servers" :type "std::string"
  :default "127.0.0.1:26760"
  :category "Controls")

(defsetting "enable_udp_controller" :type "bool"
  :default nil
  :category "Controls")

(defsetting "pause_tas_on_load" :type "bool"
  :default t
  :category "Controls")

(defsetting "tas_enable" :type "bool"
  :default nil
  :category "Controls")

(defsetting "tas_loop" :type "bool"
  :default nil
  :category "Controls")

(defsetting "tas_show_recording_dialog" :type "bool"
  :default t
  :category "Controls")

(defsetting "mouse_panning" :type "bool"
  :default nil
  :category "Controls"
  :specialization ("Default")
  :save nil)

(defsetting "mouse_panning_sensitivity" :type "u8"
  :ranged t
  :default 50
  :min 1 :max 100
  :category "Controls")

(defsetting "mouse_enabled" :type "bool"
  :default nil
  :category "Controls")

(defsetting "mouse_panning_x_sensitivity" :type "u8"
  :ranged t
  :default 50
  :min 1 :max 100
  :category "Controls")

(defsetting "mouse_panning_y_sensitivity" :type "u8"
  :ranged t
  :default 50
  :min 1 :max 100
  :category "Controls")

(defsetting "mouse_panning_deadzone_counterweight" :type "u8"
  :ranged t
  :default 20
  :min 0 :max 100
  :category "Controls")

(defsetting "mouse_panning_decay_strength" :type "u8"
  :ranged t
  :default 18
  :min 0 :max 100
  :category "Controls")

(defsetting "mouse_panning_min_decay" :type "u8"
  :ranged t
  :default 6
  :min 0 :max 100
  :category "Controls")

(defsetting "emulate_analog_keyboard" :type "bool"
  :default nil
  :category "Controls")

(defsetting "keyboard_enabled" :type "bool"
  :default nil
  :category "Controls")

(defsetting "debug_pad_enabled" :type "bool"
  :default nil
  :category "Controls")

(defmember "ButtonsRaw debug_pad_buttons")

(defmember "AnalogsRaw debug_pad_analogs")

(defmember "TouchscreenInput touchscreen")

(defsetting "touch_device" :type "std::string"
  :default "min_x:100,min_y:50,max_x:1800,max_y:850"
  :category "Controls")

(defsetting "touch_from_button_map_index" :type "u32"
  :default 0
  :label "touch_from_button_map"
  :category "Controls")

(defmember "std::vector<TouchFromButtonMap> touch_from_button_maps")

(defsetting "enable_ring_controller" :type "bool"
  :default t
  :category "Controls")

(defmember "RingconRaw ringcon_analogs")

(defsetting "enable_ir_sensor" :type "bool"
  :default nil
  :category "Controls")

(defsetting "ir_sensor_device" :type "std::string"
  :default "auto"
  :category "Controls")

(defsetting "random_amiibo_id" :type "bool"
  :default nil
  :category "Controls")

(defsetting "use_virtual_sd" :type "bool"
  :default t
  :category "DataStorage")

(defsetting "gamecard_inserted" :type "bool"
  :default nil
  :category "DataStorage")

(defsetting "gamecard_current_game" :type "bool"
  :default nil
  :category "DataStorage")

(defsetting "gamecard_path" :type "std::string"
  :default (cxx "std::string()")
  :category "DataStorage")

(defsetting "ext_content_from_game_dirs" :type "bool"
  :default t
  :category "DataStorage")

(defmember "std::vector<std::string> external_content_dirs")

(defmember "bool record_frame_times")

(defsetting "use_gdbstub" :type "bool"
  :default nil
  :category "Debugging")

(defsetting "gdbstub_port" :type "u16"
  :default 6543
  :category "Debugging")

(defsetting "enable_mcp_server" :type "bool"
  :default nil
  :category "Debugging"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil
  :paired nil
  :restart "None")

(defsetting "mcp_port" :type "u16"
  :default 6544
  :category "Debugging"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil
  :paired nil
  :restart "None")

(defsetting "mcp_address" :type "std::string"
  :default (cxx "\"127.0.0.1\"")
  :category "Debugging"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil
  :paired nil
  :restart "None")

(defsetting "mcp_allow_writes" :type "bool"
  :default nil
  :category "Debugging"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil
  :paired nil
  :restart "None")

(defsetting "mcp_token" :type "std::string"
  :default (cxx "std::string{}")
  :category "Debugging"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil
  :paired nil
  :restart "None")

(defsetting "mcp_debug_server_bind_address" :type "std::string"
  :default (cxx "\"127.0.0.1\"")
  :category "Debugging")

(defsetting "mcp_debug_server" :type "bool"
  :default nil
  :category "Debugging")

(defsetting "mcp_debug_server_port" :type "u16"
  :default 6545
  :category "Debugging")

(defswitchable "program_args" :type "std::string"
  :text "Homebrew Args"
  :tooltip "Command-line arguments passed to homebrew at launch (e.g. -noglsl)."
  :default (cxx "std::string()")
  :category "Debugging"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil)

(defsetting "dump_exefs" :type "bool"
  :default nil
  :category "Debugging")

(defsetting "dump_nso" :type "bool"
  :default nil
  :category "Debugging")

(defsetting "dump_guest_shaders" :type "bool"
  :default nil
  :category "DebuggingGraphics"
  :specialization ("Default")
  :save nil)

(defsetting "dump_macros" :type "bool"
  :default nil
  :category "DebuggingGraphics"
  :specialization ("Default")
  :save nil)

(defsetting "enable_fs_access_log" :type "bool"
  :default nil
  :category "Debugging")

(defsetting "reporting_services" :type "bool"
  :default nil
  :category "Debugging"
  :specialization ("Default")
  :save nil)

(defsetting "crash_report_offer" :type "bool"
  :default t
  :category "Debugging"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defsetting "jit_compile_diagnostics" :type "bool"
  :default nil
  :category "Debugging"
  :specialization ("Default")
  :save nil)

(defsetting "quest_flag" :type "bool"
  :default nil
  :category "Debugging")

(defsetting "use_dev_keys" :type "bool"
  :default nil
  :category "Debugging")

(defsetting "disable_macro_jit" :type "bool"
  :default nil
  :category "DebuggingGraphics")

(defsetting "disable_macro_hle" :type "bool"
  :default nil
  :category "DebuggingGraphics")

(defsetting "extended_logging" :type "bool"
  :default nil
  :category "Debugging"
  :specialization ("Default")
  :save nil)

(defsetting "use_debug_asserts" :type "bool"
  :default nil
  :category "Debugging")

(defsetting "use_auto_stub" :type "bool"
  :default nil
  :category "Debugging")

(defsetting "enable_all_controllers" :type "bool"
  :default nil
  :category "Debugging")

(defsetting "perform_vulkan_check" :type "bool"
  :default t
  :category "Debugging"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil
  :paired nil
  :restart "Emulator")

(defsetting "disable_web_applet" :type "bool"
  :default t
  :category "Debugging")

(defsetting "gpu_log_level" :type "GpuLogLevel"
  :default (enum "Off")
  :category "Debugging")

(defsetting "gpu_log_vulkan_calls" :type "bool"
  :default t
  :category "Debugging")

(defsetting "gpu_log_shader_dumps" :type "bool"
  :default nil
  :category "Debugging")

(defsetting "gpu_log_memory_tracking" :type "bool"
  :default t
  :category "Debugging")

(defsetting "gpu_log_driver_debug" :type "bool"
  :default t
  :category "Debugging")

(defsetting "gpu_log_ring_buffer_size" :type "s32"
  :default 512
  :category "Debugging")

(defswitchable "debug_knobs" :type "u16"
  :ranged t
  :default 0
  :min 0 :max 65535
  :category "Debugging"
  :specialization ("Countable")
  :save t
  :runtime-modifiable t)

(defsetting "log_filter" :type "std::string"
  :default "*:Info"
  :category "Miscellaneous"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil
  :paired nil
  :restart "None")

(defsetting "log_flush_line" :type "bool"
  :default nil
  :label "flush_line"
  :category "Miscellaneous"
  :specialization ("Default")
  :save t
  :runtime-modifiable t)

(defsetting "censor_username" :type "bool"
  :default t
  :category "Miscellaneous"
  :specialization ("Default")
  :save t
  :runtime-modifiable nil
  :paired nil
  :restart "None")

(defsetting "first_launch" :type "bool"
  :default t
  :category "Miscellaneous")

(defsetting "network_interface" :type "std::string"
  :default (cxx "std::string()")
  :category "Network")

(defswitchable "airplane_mode" :type "bool"
  :default t
  :category "Network")

(defsetting "web_api_url" :type "std::string"
  :default "api.ynet-fun.xyz"
  :category "WebService")

(defsetting "eden_username" :type "std::string"
  :default "Eglantine"
  :category "WebService")

(defsetting "eden_token" :type "std::string"
  :default ""
  :category "WebService")

(defmember "std::map<u64, std::vector<std::string>> disabled_addons")

(defmember "bool use_squashed_iterated_blend")

(defswitch "EDEN_FS_TRACE_READ_SIZE" :type integer :category Diagnostics)
(defswitch "EDEN_HYBRID_CORES" :type integer :category Cpu)
(defswitch "EDEN_NAN_OUTPUTS" :type string :category Shaders)
(defswitch "EDEN_NATIVE_DRAW_CAPTURE" :type presence :category Diagnostics)
(defswitch "EDEN_NATIVE_DRAW_DIAGNOSTICS" :type presence :category Diagnostics)
(defswitch "EDEN_NATIVE_FRAME_CAPTURE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_3D_HISTORY" :type string :category Diagnostics)
(defswitch "EDEN_NX2_3D_METHODS" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_ABLATE_FILE" :type path :category Diagnostics)
(defswitch "EDEN_NX2_ALIAS_TICK_SKIP" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_ASTC_ARRAY_MIB" :type integer :category Graphics)
(defswitch "EDEN_NX2_ASTC_BC1" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_ASTC_FLUSH" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_ASTC_FUSED" :type toggle :category Graphics)
(defswitch "EDEN_NX2_ASYNC_TRANSLATION" :type toggle :category Shaders :default "1")
(defswitch "EDEN_NX2_ASYNC_TRANSLATION_FRAME_MS" :type float :category Shaders :default "4.0")
(defswitch "EDEN_NX2_ASYNC_TRANSLATION_WAIT_MS" :type float :category Shaders :default "2.0")
(defswitch "EDEN_NX2_AUDIO_IN_LEVEL" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_AUDIO_LEVEL" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_AUTO_STUB" :type presence :category System)
(defswitch "EDEN_NX2_BACKGROUND_PIPELINES" :type toggle :category Shaders :default "1")
(defswitch "EDEN_NX2_BACKGROUND_PIPELINE_THREADS" :type integer :category Shaders)
(defswitch "EDEN_NX2_BACK_WAIT" :type toggle :category System :default "0")
(defswitch "EDEN_NX2_BANK_REUPLOAD" :type toggle :category Graphics)
(defswitch "EDEN_NX2_BENCHMARK_DIR" :type path :category Automation)
(defswitch "EDEN_NX2_BENCHMARK_OVERLAY_LAYOUT" :type string :category Automation)
(defswitch "EDEN_NX2_BENCHMARK_OVERLAY_POSITION" :type toggle :category Automation)
(defswitch "EDEN_NX2_BINDLESS_TABLE" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_BIND_STATS" :type string :category Diagnostics)
(defswitch "EDEN_NX2_BUFFER_DEPS" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_BUFFER_DOWNLOADS" :type toggle :category Graphics)
(defswitch "EDEN_NX2_CB24_TRACE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_CHECK_TEXTURE_READS" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_CMDPAGE_DRAIN" :type presence :category System)
(defswitch "EDEN_NX2_CNTFRQ" :type integer :category Cpu)
(defswitch "EDEN_NX2_COLD_HINT" :type string :category Cpu)
(defswitch "EDEN_NX2_COMPUTE_PRECACHE" :type toggle :category System)
(defswitch "EDEN_NX2_COND_STATS" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_COOPERATIVE_HMMA" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_CRASH_DUMP" :type path :category Diagnostics)
(defswitch "EDEN_NX2_CROP_HEIGHT" :type integer :category System)
(defswitch "EDEN_NX2_CROP_WIDTH" :type integer :category System)
(defswitch "EDEN_NX2_DEBUG_DIR" :type path :category Diagnostics)
(defswitch "EDEN_NX2_DEBUG_SERVER" :type string :category Diagnostics)
(defswitch "EDEN_NX2_DEBUG_WRITE" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_DEFER_ACQUIRE" :type toggle :category System)
(defswitch "EDEN_NX2_DET_LOG" :type path :category Diagnostics)
(defswitch "EDEN_NX2_DET_LOG_MEM" :type string :category Diagnostics)
(defswitch "EDEN_NX2_DET_MEM_DUMP" :type string :category Diagnostics)
(defswitch "EDEN_NX2_DET_TRACE" :type path :category Diagnostics)
(defswitch "EDEN_NX2_DET_TRACE_MAX" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_DET_TRACE_RANGE" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_DET_TRACE_SLICES" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_DIAG" :type string :category Diagnostics)
(defswitch "EDEN_NX2_DIAG_DIR" :type path :category Diagnostics)
(defswitch "EDEN_NX2_DIAG_DRAW_INTAKE" :type string :category Diagnostics)
(defswitch "EDEN_NX2_DIAG_INVALIDATE" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_DIAG_INVALIDATE_WORDS" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_DIAG_SAMPLES" :type string :category Diagnostics)
(defswitch "EDEN_NX2_DLSS_AUTO_EXPOSURE" :type integer :category Graphics :default "1")
(defswitch "EDEN_NX2_DLSS_HDR" :type integer :category Graphics :default "1")
(defswitch "EDEN_NX2_DLSS_LOG" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_DLSS_PRESET" :type string :category Graphics)
(defswitch "EDEN_NX2_DLSS_REPLACEMENT" :type string :category Graphics)
(defswitch "EDEN_NX2_DLSS_TRACE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_DMA_FALLBACK_TRACE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_DOWNLOAD_SMALL" :type integer :category System)
(defswitch "EDEN_NX2_DRAW_STATS" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_DUMP" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_EMPTY_SYSTEM_DATA" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_EXPERIMENTAL_GEOMETRY" :type toggle :category System)
(defswitch "EDEN_NX2_FAST_DRAW" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_FAST_DRAW_STATS" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_FAST_DRAW_VERIFY" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_FEEDBACK_ALWAYS" :type presence :category System)
(defswitch "EDEN_NX2_FENCE_BATCH" :type toggle :category Graphics)
(defswitch "EDEN_NX2_FENCE_FLUSH_US" :type string :category Graphics)
(defswitch "EDEN_NX2_FENCE_WAIT" :type string :category Graphics)
(defswitch "EDEN_NX2_FETCH_DRAIN" :type presence :category System)
(defswitch "EDEN_NX2_FLASH_WATCH" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_FLUSH_AREA_STATS" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_FLUSH_DRAWS" :type integer :category Graphics)
(defswitch "EDEN_NX2_FORCE_ANISO" :type integer :category System)
(defswitch "EDEN_NX2_FORCE_FILTER" :type string :category System)
(defswitch "EDEN_NX2_FORCE_LOD0" :type presence :category System)
(defswitch "EDEN_NX2_FP32_DENORM_PRESERVE" :type toggle :category Shaders)
(defswitch "EDEN_NX2_FRAMES_AHEAD" :type toggle :category Graphics)
(defswitch "EDEN_NX2_FRAME_CAPTURE" :type path :category Diagnostics)
(defswitch "EDEN_NX2_FRAME_CAPTURE_AT" :type string :category Diagnostics)
(defswitch "EDEN_NX2_FRAME_CAPTURE_EVERY" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_FRAME_CAPTURE_RANGE" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_FRAME_CAPTURE_SKIPS" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_FRAME_DUMP" :type path :category Diagnostics)
(defswitch "EDEN_NX2_FRAME_DUMP_AT" :type toggle :category Diagnostics)
(defswitch "EDEN_NX2_FRAME_DUMP_SAMPLED" :type string :category Diagnostics)
(defswitch "EDEN_NX2_FRAME_STATS" :type toggle :category Diagnostics)
(defswitch "EDEN_NX2_FS_PROBE" :type string :category Diagnostics)
(defswitch "EDEN_NX2_FS_READ_MBPS" :type integer :category System)
(defswitch "EDEN_NX2_GLOBAL_LOAD_OUT_PARAM" :type toggle :category System)
(defswitch "EDEN_NX2_GPL" :type toggle :category System)
(defswitch "EDEN_NX2_GPU_JOB_STATS" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_GPU_LATENCY_US" :type integer :category Graphics)
(defswitch "EDEN_NX2_GPU_ONLY_LAZY" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_GPU_PASS_TIMING" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_GPU_PROFILE" :type string :category Diagnostics)
(defswitch "EDEN_NX2_GUI_SS_TEST" :type string :category Automation)
(defswitch "EDEN_NX2_HAZARD" :type toggle :category System :default "0")
(defswitch "EDEN_NX2_HIDE_WINDOW" :type toggle :category Automation :default "0")
(defswitch "EDEN_NX2_HOSTTIMING_STATS" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_HOST_IMPORT" :type toggle :category System)
(defswitch "EDEN_NX2_IDLE_SPIN_US" :type integer :category Cpu)
(defswitch "EDEN_NX2_INDIRECT_BARRIER" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_INDIRECT_RECORDS" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_INDIRECT_REPLACE" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_INLINE_DEFER" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_INLINE_PAGE_WRITES" :type toggle :category System)
(defswitch "EDEN_NX2_IPC_MIN_US" :type integer :category System)
(defswitch "EDEN_NX2_IPC_SUMMARY" :type presence :category System)
(defswitch "EDEN_NX2_IPC_TRACE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_JIT_AHEAD" :type toggle :category Cpu :default "1")
(defswitch "EDEN_NX2_JIT_JOURNAL_DIR" :type path :category Diagnostics)
(defswitch "EDEN_NX2_KEEP_ASTC" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_KEY_RECORD" :type string :category Automation)
(defswitch "EDEN_NX2_KEY_SCRIPT" :type path :category Automation)
(defswitch "EDEN_NX2_KEY_SYNC" :type toggle :category Cpu)
(defswitch "EDEN_NX2_LAB" :type string :category Automation)
(defswitch "EDEN_NX2_LAB_PYTHON" :type string :category Automation)
(defswitch "EDEN_NX2_LAB_SCRIPT" :type path :category Automation)
(defswitch "EDEN_NX2_LEAN_SSBO" :type toggle :category Shaders)
(defswitch "EDEN_NX2_LIST_COPY_LOG" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_LIST_COPY_STATS" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_LOWER_EXTENDED" :type toggle :category Shaders :default "1")
(defswitch "EDEN_NX2_MACRO_COPY" :type presence :category System)
(defswitch "EDEN_NX2_MACRO_TRACE" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_MAX_FRAMES_IN_FLIGHT" :type string :category Graphics)
(defswitch "EDEN_NX2_MEM_TRACE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_MESH_EMULATION_DUMP" :type string :category Diagnostics)
(defswitch "EDEN_NX2_MESH_EMULATION_PROBE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_MESH_HOIST" :type toggle :category Shaders :default "1")
(defswitch "EDEN_NX2_METHOD_FAST" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_METHOD_TRACE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_MIC_LOOPBACK_OUTPUT" :type presence :category System)
(defswitch "EDEN_NX2_MME_DUMP" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_MME_JIT" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_MME_LOG" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_MME_MEMO" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_MME_MEMO_STATS" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_MME_RECORD" :type string :category Graphics)
(defswitch "EDEN_NX2_MME_RECORD_SKIP" :type integer :category Graphics)
(defswitch "EDEN_NX2_NAN_SAFE_MIN_MAX" :type toggle :category Shaders :default "1")
(defswitch "EDEN_NX2_NATIVE_ASYNC" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_NO_DESCRIPTOR_BUFFER" :type presence :category Graphics)
(defswitch "EDEN_NX2_NO_MESH" :type presence :category Shaders)
(defswitch "EDEN_NX2_NO_MESH_FILE" :type path :category Shaders)
(defswitch "EDEN_NX2_NO_REACTIVE" :type toggle :category System :default "0")
(defswitch "EDEN_NX2_NO_SEPARATE_ARRAYS" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_NO_TRANSLATION_CACHE" :type presence :category Shaders)
(defswitch "EDEN_NX2_NVN_AREA_MINIFICATION" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_NVN_ASTC_STANDIN" :type string :category Graphics)
(defswitch "EDEN_NX2_NVN_ASTC_VERIFY" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_ASYNC_RELEASE" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_NVN_ASYNC_SUBMIT" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_NVN_BC7_QUALITY" :type string :category Graphics)
(defswitch "EDEN_NX2_NVN_BC_REFINE" :type string :category Graphics)
(defswitch "EDEN_NX2_NVN_BINDLESS_PRIME_MB" :type integer :category Graphics)
(defswitch "EDEN_NX2_NVN_CACHE_DIR" :type path :category Graphics)
(defswitch "EDEN_NX2_NVN_CACHE_LOG" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_CAPTURE_PRESENT" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_CENSUS" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_CONDITION_PREFETCH" :type toggle :category Graphics)
(defswitch "EDEN_NX2_NVN_COSTSPLIT" :type string :category Graphics)
(defswitch "EDEN_NX2_NVN_CPU_CONDITIONS" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_DEPTH_MODE" :type integer :category Graphics)
(defswitch "EDEN_NX2_NVN_DEPTH_PROBE" :type integer :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_DIAG_RO_RAW_KEEP" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_DKFRAME" :type integer :category Graphics)
(defswitch "EDEN_NX2_NVN_DRAWLOG" :type integer :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_DUMP_ASTC" :type path :category Diagnostics)
(defswitch "EDEN_NX2_NVN_DUMP_COUNT" :type integer :category Diagnostics :default "1")
(defswitch "EDEN_NX2_NVN_DUMP_DIVISOR" :type integer :category Diagnostics :default "1")
(defswitch "EDEN_NX2_NVN_DUMP_DRAW" :type integer :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_DUMP_FRAME" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_NVN_DUMP_MAX" :type integer :category Diagnostics :default "400")
(defswitch "EDEN_NX2_NVN_DUMP_PASS" :type integer :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_DUMP_SPIRV" :type path :category Diagnostics)
(defswitch "EDEN_NX2_NVN_DUMP_TARGETS" :type path :category Diagnostics)
(defswitch "EDEN_NX2_NVN_DUMP_THUMB" :type integer :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_DUMP_WIDTH" :type integer :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_EARLY_FIRST_US" :type integer :category Graphics :default "300")
(defswitch "EDEN_NX2_NVN_EARLY_IDLE_US" :type integer :category Graphics)
(defswitch "EDEN_NX2_NVN_EARLY_PASS_US" :type integer :category Graphics :default "4000")
(defswitch "EDEN_NX2_NVN_EARLY_SUBMIT_US" :type integer :category Graphics :default "1500")
(defswitch "EDEN_NX2_NVN_EXPAND_HELPERS" :type integer :category System)
(defswitch "EDEN_NX2_NVN_FACE" :type integer :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_FEEDBACK_LOG" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_FLIP_VIEWPORT" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_GPL_OPTIMIZE" :type toggle :category Graphics)
(defswitch "EDEN_NX2_NVN_GPU_PROFILE" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_HLE" :type string :category Graphics)
(defswitch "EDEN_NX2_NVN_INDEX_STAGE" :type toggle :category Graphics)
(defswitch "EDEN_NX2_NVN_LEGACY_FIRST_UPLOAD" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_LOG_BACKING" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_NVN_MEMORY_LOG" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_MIRROR_HASH_ALWAYS" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_MIRROR_PREFETCH_COHORTS" :type toggle :category Graphics)
(defswitch "EDEN_NX2_NVN_NO_ASTC_GPU" :type toggle :category Graphics)
(defswitch "EDEN_NX2_NVN_NO_DEPTH" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_NO_HOST_IMPORT" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_NO_RAW_GLOBAL" :type presence :category Graphics)
(defswitch "EDEN_NX2_NVN_NO_STATE_ELIDE" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_NO_UNTILE_GPU" :type toggle :category Graphics)
(defswitch "EDEN_NX2_NVN_NO_ZERO_SIZE" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_ONLY_DRAWS" :type integer :category Graphics)
(defswitch "EDEN_NX2_NVN_ONLY_VS" :type integer :category Graphics)
(defswitch "EDEN_NX2_NVN_OPLOG" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_OUTPUT_DIR" :type path :category Graphics)
(defswitch "EDEN_NX2_NVN_PEEK" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_NVN_PEEK_CHASE" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_NVN_POKE" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_NVN_POOL_MIRROR" :type integer :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_POOL_MIRROR_MAX_MIB" :type integer :category Graphics :default "4096")
(defswitch "EDEN_NX2_NVN_PORTABLE_DISCOVERY" :type string :category Graphics)
(defswitch "EDEN_NX2_NVN_QUEUE_FINISH_PROGRESS" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_NVN_RAW_SPLIT_IMPORT" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_NVN_RECYCLE_RECORDED_WORDS" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_NVN_REFUSED_SHADOW_MAX_KIB" :type integer :category Graphics :default "4096")
(defswitch "EDEN_NX2_NVN_RELAX_DEPTH_EQUAL" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_SHADOW_LOG" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_SHADOW_MAX_KIB" :type integer :category Graphics :default "1024")
(defswitch "EDEN_NX2_NVN_SHADOW_STORAGE" :type toggle :category Graphics)
(defswitch "EDEN_NX2_NVN_SMART_BC" :type string :category Graphics)
(defswitch "EDEN_NX2_NVN_SMART_BC1" :type string :category Graphics)
(defswitch "EDEN_NX2_NVN_SMART_BC45" :type string :category Graphics)
(defswitch "EDEN_NX2_NVN_SMART_BC7" :type string :category Graphics)
(defswitch "EDEN_NX2_NVN_SPARSE_SHARE" :type toggle :category Graphics)
(defswitch "EDEN_NX2_NVN_STORAGE_BUDGET_MIB" :type integer :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_STORAGE_CENSUS" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_SYNTH_LIST_MIB" :type integer :category Graphics)
(defswitch "EDEN_NX2_NVN_TEX_FLUSH_TRUSTED" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_NVN_TEX_HASH_ALWAYS" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_TEX_PAGE_HASH" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_NVN_THREADS" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_TIMELINE" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_TIMESTAMPS" :type string :category Graphics)
(defswitch "EDEN_NX2_NVN_TS_IDLE" :type string :category Graphics)
(defswitch "EDEN_NX2_NVN_TRIM_AGE_PRESENTS" :type integer :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_TRIM_LEGACY" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_TSTRACE" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_TS_OFFSET" :type string :category Graphics)
(defswitch "EDEN_NX2_NVN_UBO_SNAPSHOT" :type toggle :category Graphics)
(defswitch "EDEN_NX2_NVN_UPLOADLOG" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_NVN_VERTEX_STAGE" :type toggle :category Graphics)
(defswitch "EDEN_NX2_NVN_VTXCOV_DIAG" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_NVN_WATCH" :type string :category Diagnostics)
(defswitch "EDEN_NX2_NVN_WB_MONITOR" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_OLD_ONE_TIME" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_OOT_AA" :type toggle :category System)
(defswitch "EDEN_NX2_PARALLEL_STAGES" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_PARK_SPLIT_METHODS" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_PATHDIFF" :type string :category Diagnostics)
(defswitch "EDEN_NX2_PATHDIFF_CHASE" :type string :category Diagnostics)
(defswitch "EDEN_NX2_PATHDIFF_DIR" :type path :category Diagnostics)
(defswitch "EDEN_NX2_PB_CHECK" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_PB_DUMP" :type path :category Diagnostics)
(defswitch "EDEN_NX2_PB_SNAPSHOT" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_PERF_OFF" :type string :category Diagnostics)
(defswitch "EDEN_NX2_PERF_ON" :type string :category Diagnostics)
(defswitch "EDEN_NX2_PERF_OPT" :type toggle :category Diagnostics :default "1")
(defswitch "EDEN_NX2_PERF_SAFE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_PERF_VERIFY" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_PHOTO_UPSCALE" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_PIPELINE_BUDGET" :type toggle :category Shaders :default "1")
(defswitch "EDEN_NX2_PIPELINE_DIFF" :type presence :category Shaders)
(defswitch "EDEN_NX2_PIPELINE_WORKERS" :type integer :category Shaders)
(defswitch "EDEN_NX2_PREFLUSH" :type toggle :category System)
(defswitch "EDEN_NX2_PRELOAD_ALL_PIPELINES" :type toggle :category Shaders :default "0")
(defswitch "EDEN_NX2_PRESENT_QUEUE" :type toggle :category System)
(defswitch "EDEN_NX2_PRIVATE_DEVICE_RANGES" :type presence :category System)
(defswitch "EDEN_NX2_PRIVATE_DRIVER_CACHE" :type string :category System)
(defswitch "EDEN_NX2_PROTECT_STATS" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_PULLER_TRACE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_QMD_TRACE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_QUERY_TRACE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_RAW_COVERAGE" :type toggle :category System :default "0")
(defswitch "EDEN_NX2_READBACK_SPLIT_TRACE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_READBACK_STATS" :type toggle :category Diagnostics)
(defswitch "EDEN_NX2_READ_TRAPS" :type toggle :category System)
(defswitch "EDEN_NX2_REG_TAP" :type string :category System)
(defswitch "EDEN_NX2_REJECT" :type string :category Diagnostics)
(defswitch "EDEN_NX2_REJECT_HASH" :type string :category Diagnostics)
(defswitch "EDEN_NX2_REPLAY_CORE" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_REPLAY_STATS" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_REQUESTS" :type toggle :category Automation :default "1")
(defswitch "EDEN_NX2_RESETFIX" :type toggle :category Shaders)
(defswitch "EDEN_NX2_RESNAPSHOT" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_RT_TRACE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_SAMPLE" :type string :category Diagnostics)
(defswitch "EDEN_NX2_SAMPLED_BINDINGS" :type toggle :category Diagnostics)
(defswitch "EDEN_NX2_SAMPLER" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_SAMPLER_DIAGNOSTICS" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_SAMPLE_AT" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_SAMPLE_OUT" :type path :category Diagnostics)
(defswitch "EDEN_NX2_SAMPLE_SECONDS" :type float :category Diagnostics :default "30.0")
(defswitch "EDEN_NX2_SAMPLE_START" :type float :category Diagnostics :default "60.0")
(defswitch "EDEN_NX2_SAVESTATE_LOAD" :type path :category Automation)
(defswitch "EDEN_NX2_SAVESTATE_RETRY" :type string :category Automation)
(defswitch "EDEN_NX2_SAVESTATE_REWIND" :type string :category Automation)
(defswitch "EDEN_NX2_SAVESTATE_SAME_BUILD" :type toggle :category Automation)
(defswitch "EDEN_NX2_SAVESTATE_TEST" :type string :category Automation)
(defswitch "EDEN_NX2_SEM_WATCH" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_SEM_WATCH_EMITS" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_SET_BIT_ARRAYS" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_SHADER_BUDGET_MS" :type integer :category Shaders)
(defswitch "EDEN_NX2_SHADER_DUMP" :type path :category Diagnostics)
(defswitch "EDEN_NX2_SHADER_LOG" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_SHADER_LOG_DIR" :type path :category Diagnostics)
(defswitch "EDEN_NX2_SHADER_LOG_MAX_MB" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_SKIP_EMPTY_DRAW" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_SKIP_SAME" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_SKIP_VS" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_SPARSE_ALIASED" :type string :category Graphics)
(defswitch "EDEN_NX2_SPARSE_LAZY" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_SPARSE_REMAP" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_SPARSE_UNBACKED" :type toggle :category Graphics)
(defswitch "EDEN_NX2_SPIKES" :type float :category Diagnostics)
(defswitch "EDEN_NX2_SPIKES_RATIO" :type float :category Diagnostics)
(defswitch "EDEN_NX2_SPLIT" :type integer :category Graphics)
(defswitch "EDEN_NX2_SPLIT_CHECK" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_SPLIT_SKIP" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_SPLIT_VERIFY" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_SS_AUDIOOUT_KEEP" :type presence :category Automation)
(defswitch "EDEN_NX2_SS_THREAD_DUMP" :type float :category Automation)
(defswitch "EDEN_NX2_STAGE_CACHE" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_STRICT_FP_CONTRACT" :type toggle :category System :default "0")
(defswitch "EDEN_NX2_STRONG_GLOBAL_FENCE" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_SUBMIT_IDLE_DRAWS" :type integer :category Graphics :default "128")
(defswitch "EDEN_NX2_SUBMIT_WAITED_DRAWS" :type integer :category Graphics :default "64")
(defswitch "EDEN_NX2_SVC_TRACE" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_SWAP_INTERVAL" :type integer :category System)
(defswitch "EDEN_NX2_TC_BURST_RESERVE_MIB" :type integer :category Graphics)
(defswitch "EDEN_NX2_TC_CRITICAL_MIB" :type string :category Graphics)
(defswitch "EDEN_NX2_TC_DETAILS" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_TC_EXPECTED_MIB" :type string :category Graphics)
(defswitch "EDEN_NX2_TC_LOG" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_TC_MIN_AGE" :type integer :category Graphics)
(defswitch "EDEN_NX2_TC_OLD_AGE" :type integer :category Graphics)
(defswitch "EDEN_NX2_TC_TRACE" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_TEMPORAL_CLIP" :type float :category Graphics :default "1.5")
(defswitch "EDEN_NX2_TEMPORAL_CLIP_MOTION" :type float :category Graphics :default "1.0")
(defswitch "EDEN_NX2_TEMPORAL_KERNEL" :type float :category Graphics :default "3.0")
(defswitch "EDEN_NX2_TEMPORAL_KERNEL_MOTION" :type float :category Graphics :default "1.0")
(defswitch "EDEN_NX2_TEMPORAL_SHARPEN" :type float :category Graphics)
(defswitch "EDEN_NX2_TEMPORAL_UPSCALE" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_TEMPORAL_WEIGHT" :type float :category Graphics :default "0.1")
(defswitch "EDEN_NX2_TENSOR" :type toggle :category Shaders)
(defswitch "EDEN_NX2_TERRAIN_TRACE" :type string :category Diagnostics)
(defswitch "EDEN_NX2_TEXTURE_DUMP" :type path :category Diagnostics)
(defswitch "EDEN_NX2_TIMELINE" :type toggle :category Diagnostics :default "0")
(defswitch "EDEN_NX2_TRACE_AFTER_UPSCALE" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_TRACE_DST" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_TRACE_PS" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_TRACE_VS" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_TRANSCODE_LOG" :type toggle :category Diagnostics :default "1")
(defswitch "EDEN_NX2_TRANSCODE_THREADS" :type integer :category System)
(defswitch "EDEN_NX2_TRANSLATION_THREADS" :type integer :category Shaders)
(defswitch "EDEN_NX2_TRIM_DRAW_COMMANDS" :type toggle :category Graphics)
(defswitch "EDEN_NX2_TRY_ATOMIC_RESERVE" :type toggle :category Graphics)
(defswitch "EDEN_NX2_TRY_BACK_COMPRESSIBLE" :type presence :category Graphics)
(defswitch "EDEN_NX2_TRY_BARRIER_MERGE" :type integer :category Graphics :default "0")
(defswitch "EDEN_NX2_TRY_COMPUTE_STORAGE64" :type toggle :category Graphics)
(defswitch "EDEN_NX2_TRY_DIRECT_UNUSED_ATOMICS" :type toggle :category Graphics)
(defswitch "EDEN_NX2_TRY_DISPATCH_ORDER" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_TRY_FLUSH_TRACKED" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_TRY_INVALIDATE_WRITEBACK" :type integer :category Graphics :default "0")
(defswitch "EDEN_NX2_TRY_MAX_FRAMES_IN_FLIGHT" :type string :category Graphics)
(defswitch "EDEN_NX2_TRY_NATIVE_F32_ATOMICS" :type toggle :category Graphics)
(defswitch "EDEN_NX2_TRY_RAW_KEEP_ENTRIES" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_TRY_REFUSED_SHADOW" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_TRY_RO_MIRROR_EXACT" :type toggle :category Graphics)
(defswitch "EDEN_NX2_TRY_STAGE_SPAN" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_TRY_STORAGE_RAW_WRITE_THROUGH" :type toggle :category Graphics)
(defswitch "EDEN_NX2_TRY_STORAGE_VRAM" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_TRY_STORAGE_VRAM_MAX_MIB" :type integer :category Graphics :default "64")
(defswitch "EDEN_NX2_TRY_UBO_MIRROR" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_TRY_VMA_DEVICE_STRICT" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_TRY_VTXCOV" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_TRY_VTXCOV_BIGPOOL" :type string :category Graphics)
(defswitch "EDEN_NX2_TRY_VTXCOV_BOUND" :type string :category Graphics)
(defswitch "EDEN_NX2_TRY_VTXCOV_INPASS" :type string :category Graphics)
(defswitch "EDEN_NX2_TRY_VTXCOV_SHADERWRITES" :type string :category Shaders)
(defswitch "EDEN_NX2_TRY_VTX_MIRROR" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_TRY_WB_LINES" :type integer :category Graphics :default "8")
(defswitch "EDEN_NX2_UBOREUSE" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_UNDEF_ZERO" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_UPLOAD_HOIST" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_UPSCALE_REPLACE" :type toggle :category Graphics :default "1")
(defswitch "EDEN_NX2_UPSCALE_SOURCE" :type integer :category Graphics)
(defswitch "EDEN_NX2_UPSCALE_SOURCE_FORMAT" :type integer :category Graphics)
(defswitch "EDEN_NX2_VCACHE" :type toggle :category Cpu)
(defswitch "EDEN_NX2_VDEC_DUMP" :type path :category Diagnostics)
(defswitch "EDEN_NX2_VDEC_EOS_RELEASE_NOW" :type toggle :category System :default "0")
(defswitch "EDEN_NX2_VDEC_PACE" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_VDEC_TRACE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_VIDEO_GPU" :type toggle :category Graphics :default "0")
(defswitch "EDEN_NX2_VRAM_LIMIT_MIB" :type integer :category Graphics)
(defswitch "EDEN_NX2_WFI_DEFER" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_WIDE_COMPUTE_SSBOS" :type toggle :category Shaders)
(defswitch "EDEN_NX2_WINDOW_TRACE" :type presence :category Diagnostics)
(defswitch "EDEN_NX2_WINDOW_TRACE_SKIP" :type integer :category Diagnostics)
(defswitch "EDEN_NX2_WRITER_DEPS" :type toggle :category System :default "0")
(defswitch "EDEN_NX_FS_TRACE_MATCH" :type string :category Diagnostics)
(defswitch "EDEN_PUNCH_HOLE" :type toggle :category Cpu :default "1")
(defswitch "EDEN_SCARLETNX_DISK_CACHE" :type toggle :category Cpu :default "1")
(defswitch "EDEN_SCARLETNX_DISPATCH_CACHE" :type toggle :category Cpu)
(defswitch "EDEN_SCARLETNX_FILE_RX" :type toggle :category Cpu)
(defswitch "EDEN_SCARLETNX_INPROCESS_LOADER" :type toggle :category Cpu)
(defswitch "EDEN_SCARLETNX_JIT_BUDGET" :type string :category Cpu)
(defswitch "EDEN_SCARLETNX_PROFILE" :type toggle :category Diagnostics)
(defswitch "EDEN_SCARLETNX_PROFILE_BATCH" :type toggle :category Cpu :default "1")
(defswitch "EDEN_SCARLETNX_PRUNE_HELPERS" :type toggle :category Cpu)
(defswitch "EDEN_SCARLETNX_UNIT_CACHE" :type toggle :category Cpu)
(defswitch "EDEN_STREAMLINE_DIR" :type path :category System)
(defswitch "EDEN_TEST_FORCE_LEGACY_VERTEX" :type string :category System)
(defswitch "EDEN_VI2_MAX_RESOLUTION_MODE" :type integer :category System)
(defswitch "EDEN_VK_COMPUTE_BIND_CACHE" :type toggle :category System :default "1")
(defswitch "EDEN_NX2_RESCALE_TRACE" :type string :category Diagnostics)
(defswitch "EDEN_NX2_TRY_IMAGE_CACHE" :type presence :category Graphics)
(defswitch "EDEN_NX2_VMA_BLOCK_MIB" :type integer :category Graphics)
(defswitch "EDEN_VR_ANISOTROPY" :type integer :category Graphics)
(defswitch "EDEN_VR_DUMP_DIR" :type path :category Diagnostics)
(defswitch "EDEN_VR_FAKE_HEADSET" :type presence :category Diagnostics)
(defswitch "EDEN_VR_FORCE_MAX_CLOCK" :type toggle :category Graphics)
(defswitch "EDEN_VR_GPU_FAST" :type toggle :category Graphics)
(defswitch "EDEN_VR_HANDHELD" :type toggle :category Graphics)
(defswitch "EDEN_VR_HEADSET_FILTER" :type toggle :category Graphics)
(defswitch "EDEN_VR_IPD_SCALE" :type float :category Graphics)
(defswitch "EDEN_VR_LOOK_AROUND" :type toggle :category Graphics :default "1")
(defswitch "EDEN_VR_NULL_RUNTIME" :type presence :category Diagnostics)
(defswitch "EDEN_VR_REFRESH_HZ" :type float :category Graphics)
(defswitch "EDEN_VR_RESOLUTION" :type string :category Graphics)
(defswitch "EDEN_VR_RESOLUTION_1X" :type toggle :category Graphics)
(defswitch "EDEN_VR_SCALED_STEREO" :type toggle :category Graphics)
(defswitch "EDEN_VR_STEREO" :type presence :category Graphics)
(defswitch "EDEN_VR_TEST_MKW_PRESET" :type string :category Automation)
(defswitch "EDEN_VR_UNITS_PER_METER" :type float :category Graphics)
(defswitch "EDEN_VR_VMA_DUMP" :type path :category Diagnostics)
(defswitch "EDEN_VR_WAIT_SECONDS" :type float :category Graphics)
(defswitch "EDEN_VR_XR_QUEUE" :type toggle :category Graphics)
(defswitch "EGLANTINE_AMD_FRAGMENT_SHUFFLE" :type toggle :category System :default "1")
(defswitch "EGLANTINE_AMD_UNOPT_COMPUTE" :type toggle :category System :default "1")
(defswitch "EGLANTINE_CAS_RETRY_FIX" :type toggle :category Shaders :default "1")
(defswitch "EGLANTINE_DEPTH_FLOAT_FIX" :type toggle :category Shaders :default "1")
(defswitch "EGLANTINE_EXPERIMENTAL_STATIC_VERTEX_REPACK" :type string :category System)
(defswitch "EGLANTINE_RIGHT_JOYCON_KEEPALIVE_PORT" :type string :category System)
(defswitch "EGLANTINE_SSBO_ALIGN_FIX" :type toggle :category Shaders)
(defswitch "EGLANTINE_SYNC_FIX" :type toggle :category Shaders)
(defswitch "EGLANTINE_TESTER_ROOT" :type path :category Automation)
(defswitch "EGLANTINE_TEST_VERTEX_REPACK" :type toggle :category System)
(defswitch "RENHDRUM_LIBRARY" :type path :category System)
