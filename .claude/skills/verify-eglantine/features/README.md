# Eglantine Qt UI feature map

These feature files map user-facing desktop Qt and QML journeys to the real code paths
and selectors used by `verify-eglantine`. Run the target from the repository
root with an isolated evidence directory. Each entry names the current test
seam and the gaps that need a new in-process test.

| Feature | User surface | Current test seam | File |
| --- | --- | --- | --- |
| Settings restart prompts | **Emulation > Configure...** and **Configure Current Game...** | Covered by `qt-ui-tests` (`SettingsRestartUiTest`) | [settings-restart-prompt.md](./settings-restart-prompt.md) |
| First-launch Quick Start | Fresh launch and **Help → Quick Start...** | Covered by `quickstart-ui-tests` (`QuickStartUiTest`) | [quick-start.md](./quick-start.md) |
| Per-game settings | **Emulation > Configure Current Game...** | `AskRestart` seam and per-game `QtConfig` paths; full dialog needs a game file | [per-game-settings.md](./per-game-settings.md) |
| Performance GPU and shader pages | **Emulation > Configure... > Performance > GPU Tuning** and **Graphics > Shaders** | Snapshot comparison seam, `nx2_switches` fingerprint; GPU page needs Vulkan records | [performance-gpu-settings.md](./performance-gpu-settings.md) |
| Game list | Main window game list | Main window actions and `UIGameList` config keys; full window needs a game directory | [game-list.md](./game-list.md) |
| Custom title bar | Main window decoration | Covered by `titlebar-ui-tests` (`TitleBarUiTest`) | [title-bar.md](./title-bar.md) |
| Settings profile switcher | Settings sidebar profile footer and **Switch user** popup | Covered by `qml-menu-ui-tests` (`QmlMenuUiTest::settingsSidebarProfileSwitcher`) | [profile-switcher.md](./profile-switcher.md) |
| Controller configuration | **Emulation > Configure... > Controls** | `ConfigureInput` / `Controls` config section; full dialog needs HID and input subsystems | [controller-configuration.md](./controller-configuration.md) |

For a broader category-to-file index, including controls without a journey map,
start with `docs/developer/ui-map.mdx`. Every new journey must keep the
production path, use isolated temp config paths, and capture action plus
resulting state as evidence.
