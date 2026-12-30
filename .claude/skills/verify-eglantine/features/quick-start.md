# Quick start wizard

## Sub-features

- Shows automatically on a fresh configuration (no `qt-config.ini`) and stores completion in `quickstart_completed` under `[UI]` / `[UIGeneral]` in `qt-config.ini`.
- Reopens from **Help → Quick Start...** while no game is running.
- Pages: Welcome, Import data, Quick settings, Games, Controllers, Firmware & keys, All set.
- Imports from Eden, Lichii, Yuzu, Sudachi, Suyu and Citron using Copy, Move or Share folder, with optional shader-cache clearing.
- Applies theme, language, graphics path, console mode, profile name, game folders and Player 1 controller choice.
- Offers optional decryption keys and firmware installs; installing keys rescans game folders.
- Previews theme changes and restores the original theme on Skip, Escape or window close.
- Lists discovered games from the live game list model and refreshes while the scan runs.
- Blocks navigation and closing while an import worker is running, then updates all pages from the imported settings.

## How to get to it (user POV)

Launch Eglantine with a fresh configuration. The Quick Start window opens before the main window. Use **Next** and **Back**, or click a step in the sidebar. **Add Folder...** opens the game-folder chooser. **Import data** runs the selected emulator import. **Finish** saves the choices. Reopen with **Help → Quick Start...**.

## Driving it with quickstart-ui-tests

The wizard is `qrc:/qml/QuickStart.qml` hosted in a `QQuickWidget`
(`quickStartView`) inside `QuickStartDialog`; all state and actions live in
`QuickStartModel`, exposed to QML as the `quickStart` context property. The
tests drive the model (the same calls the QML buttons make) and check that the
QML loads without errors. Build and run:

```sh
cmake -S . -B build -DYUZU_QT_UI_TESTS=ON
cmake --build build --target quickstart-ui-tests
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
  EGLANTINE_UI_EVIDENCE_DIR=/tmp/eglantine-quickstart-ui \
  ./build/bin/quickstart-ui-tests
```

The executable creates its own temporary `HOME`, `XDG_CONFIG_HOME`, `XDG_DATA_HOME`, `XDG_CACHE_HOME` and working directory before calling `Common::FS::CreateEdenPaths()`, so it never reads or writes the user's real Eglantine or legacy emulator data. Test functions: `dialogLoadsQmlWizard`, `controllerIconsAndAccessibility`, `wizardAppliesSettingsAndNavigates`, `unchangedControllerIsNotApplied`, `importShowsBusyAndErrorStates`, `cancelRestoresThemePreview`, `gamesRefreshShowsScanningAndResults`, `configReloadReplacesListValues`, `themePreviewsApplyAcrossThemes`.

Selectors: dialog `quickStartDialog` (title `Quick Start`), view `quickStartView`, model context property `quickStart`. Model API used by the QML and the tests: `steps`, `themes`, `emulators`, `gameFolders`, `games`, `controllers`, `startImport`, `setImportStrategy`, `installKeys`, `installFirmwareFolder`, `installFirmwareZip`, `previewTheme`, `finish`, `skip`.

Evidence in `EGLANTINE_UI_EVIDENCE_DIR`: `quickstart-welcome.png`, `quickstart-import-failed.png`, the five `quickstart-theme-<id>.png` captures and `quickstart.txt`.

## Production wiring

`MainWindow::ShowQuickStart()` builds `QuickStartSetup` callbacks from the real game list model, profile manager, input subsystem, `legacy_emus`, and `MigrationWorker`. `MigrationWorker` runs `Common::FS::ProfileMigration::RunImport` on a worker thread and remaps imported `.ini` paths through `FrontendCommon::RemapImportedConfig`. `MainWindow::ReloadAfterImport()` reloads `QtConfig`, filesystem factories, profiles, input and UI state before the dialog refreshes.

## Gotchas

- The wizard is disabled while emulation is running and during game boot.
- The theme preview changes real `UISettings::values.theme` and calls `UpdateUITheme()`; `QuickStartDialog::reject()` restores the preview base theme through `QuickStartModel::skip()`.
- Import completion is reported on the main thread after `ReloadAfterImport()`; the dialog ignores close and Escape while `QuickStartModel::importing()` is true.
- `QtConfig::ReloadAllValues()` clears list-like UI settings before reading, otherwise imported game folders, favorites, shortcuts and skipped prompts accumulate.
- The Firmware & keys page is optional and never required to finish; Switch 2 games do not need keys or firmware. Installing keys refreshes the games list.
- Documentation screenshots live in `docs/user/images/first-run/` and are embedded in `docs/user/FirstRun.mdx`; update them when the Quick Start pages change.
