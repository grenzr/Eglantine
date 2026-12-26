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

## Driving it

The QML Quick Start dialog has no dedicated widget test target. Open it with
`--quickstart` (or a fresh configuration) and verify the pages, import state,
theme preview restore, game list refresh and settings save path.

## Production wiring

`MainWindow::ShowQuickStart()` builds `QuickStartSetup` callbacks from the real game list model, profile manager, input subsystem, `legacy_emus`, and `MigrationWorker`. `MigrationWorker` runs `Common::FS::ProfileMigration::RunImport` on a worker thread and remaps imported `.ini` paths through `FrontendCommon::RemapImportedConfig`. `MainWindow::ReloadAfterImport()` reloads `QtConfig`, filesystem factories, profiles, input and UI state before the dialog refreshes.

## Gotchas

- The wizard is disabled while emulation is running and during game boot.
- The theme preview changes real `UISettings::values.theme` and calls `UpdateUITheme()`; `QuickStartDialog::reject()` restores the preview base theme.
- Import completion is reported on the main thread after `ReloadAfterImport()`; do not navigate or close while `quickImportProgress` is visible.
- `QtConfig::ReloadAllValues()` clears list-like UI settings before reading, otherwise imported game folders, favorites, shortcuts and skipped prompts accumulate.
- The Firmware & keys page is optional and never required to finish; Switch 2 games do not need keys or firmware. Installing keys refreshes the games list.
- Documentation screenshots live in `docs/user/images/first-run/` and are embedded in `docs/user/FirstRun.mdx`; update them when the Quick Start pages change.
