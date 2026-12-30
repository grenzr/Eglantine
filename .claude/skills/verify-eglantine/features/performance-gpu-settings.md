# Performance GPU and shader settings

## Sub-features

- **Performance > GPU Tuning** lists vendor-recommended launch switches with status
  text, tooltips, and **Select Recommended** / **Select None** buttons.
- GPU switches are saved to `nx2_switches.txt` under the user config directory
  and take effect on the next emulator start.
- Applying a GPU switch change adds an extra `nx2_switches` fingerprint with
  `RestartRequirement::Emulator` and prompts for an emulator restart.
- **Graphics > Shaders** contains compilation and cache settings, including
  driver shader cache options that also require an emulator restart.
- **Performance > CPU & Memory** contains CPU and memory settings.

## How to get to it (user POV)

Open **Emulation > Configure...**, choose **Performance** in the sidebar, then
select **GPU Tuning**. On that page, hover a flag for
details and tick or untick switches, or use **Select Recommended** or **Select
None**. **Open nx2_switches.txt** creates the user file if needed and opens it
in the default editor. Press **OK** or **Apply**. When a restart-required switch changed,
Eglantine shows the **Restart Required** prompt.

## Driving it with qt-ui-tests

The GPU page is `ConfigureGpu` in
`src/yuzu/configuration/configure_performance.cpp`, exposed as `page` to
`src/yuzu/qml/ConfigureGpu.qml`. Its vendor delegate is
`src/yuzu/qml/PerformanceVendorPage.qml`, and switch rows use
`src/yuzu/qml/PerformanceFeatureRow.qml`. The page's accessible name is
`GPU Tuning`. The QML button named `openNx2SwitchesButton` emits
`openSwitchesRequested`; `ConfigureGpu.qml` forwards that to
`ConfigureGpu::openSwitchesFile()`. `Performance::State::SwitchFilePath()`
chooses the path. Status labels show `Recommended`, `Optional`, `Unsupported`,
or `Set by --set`.

Shader rows use `ConfigureShaders` in the same C++ file and
`src/yuzu/qml/ConfigureShaders.qml`. CPU and memory use
`src/yuzu/configuration/configure_cpu.cpp` and `src/yuzu/qml/ConfigureCpu.qml`.

The snapshot seam is already covered by
`SettingsRestartUiTest::snapshotClassifiesRestartRequirements()` and the
existing Catch2 `[settings][restart]` tests. In the Qt dialog,
`ConfigureDialog::CaptureState()` adds:

```cpp
Settings::CaptureSettingValue(snapshot, "nx2_switches",
                              performance_state->Fingerprint(),
                              Settings::RestartRequirement::Emulator);
```

`QmlMenuUiTest::settingsPagesCompileAndIconsResolve` compiles the GPU QML; it
does not exercise the open button or the page's saving flow. A full
`ConfigureGpu` test needs Vulkan device records because the constructor checks
driver extensions and vendor id. Add a small device-record fixture or pass an
empty record list when assertions do not depend on hardware detection. Drive
the QML checkbox and `openNx2SwitchesButton`, observe the open request without
launching the user's editor, and verify the managed block under an isolated
config directory. Keep the evidence copy of `nx2_switches.txt` if the test saves
switches.

## Gotchas

- The GPU page marks switches unsupported or recommended based on the detected
  Vulkan device. On a machine with no detected graphics device the page shows a
  warning and may mark features unsupported; do not weaken assertions to hide
  hardware-dependent status.
- `--set NAME=value` overrides the file for that launch. Start tests of `State`
  without `--set`.
- The `nx2_switches.txt` path is
  `$XDG_CONFIG_HOME/eglantine/nx2_switches.txt`; never write the user's real
  file during verification.
- The Performance GPU changes are captured as an emulator-restart source even
  though they live outside `Settings::values.linkage`; test both the switch
  file and the `Emulator` prompt result.
- The Shaders page uses `ConfigurationShared::SettingRow`; locate controls by
  setting label or accessible name rather than relying on generated object
  names that can change as rows are added.
