# Custom title bar

## Sub-features

- Draw the window title bar in the active Eglantine theme instead of the
  system decoration on Windows and Linux.
- Show the window icon, the window title, and minimize, maximize or restore,
  and close buttons.
- Follow title, icon, and maximize state changes of the owning window.
- Drag the window from the title bar and toggle maximize on double click.
- Resize the frameless window from its edges and corners.
- Keep the system decoration on macOS and when **Use the custom window title
  bar** is cleared.

## How to get to it (user POV)

Launch Eglantine. The title bar above the menu bar uses the selected theme.
Change it under **Emulation > Configure... > General > UI > Theme**. Clear
**Use the custom window title bar** on the same page and restart to return to
the system decoration.

## Driving it with qt-ui-tests

Build and run the target with an isolated evidence directory:

```sh
cmake -S . -B build -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DYUZU_QT_UI_TESTS=ON
ninja -C build -j"$(nproc)" titlebar-ui-tests
QT_QPA_PLATFORM=offscreen ./build/bin/titlebar-ui-tests
```

Focused test functions:

```sh
QT_QPA_PLATFORM=offscreen ./build/bin/titlebar-ui-tests titleFollowsWindowTitle
QT_QPA_PLATFORM=offscreen ./build/bin/titlebar-ui-tests maximizeButtonReflectsWindowState
QT_QPA_PLATFORM=offscreen ./build/bin/titlebar-ui-tests titleBarRendersInEveryTheme
QT_QPA_PLATFORM=offscreen ./build/bin/titlebar-ui-tests titleBarButtonsAreNotCaption
QT_QPA_PLATFORM=offscreen ./build/bin/titlebar-ui-tests modalDialogResizesFromEdge
```

Set `EGLANTINE_UI_EVIDENCE_DIR` to keep the grabbed screenshots and the
`title-bar.txt` log.

## Selectors and state

- Widgets: `TitleBar` object name `titleBar`, title label `titleBarTitle`, icon
  label `titleBarIcon`.
- Buttons: `titleBarMinimizeButton`, `titleBarMaximizeButton`,
  `titleBarCloseButton`, each with an accessible name and tooltip.
- Config key: `custom_window_decoration` in `qt-config.ini`, default on
  outside macOS, restart required.
- Windows decorated windows keep their native resizable frame styles
  (`WS_THICKFRAME`, `WS_CAPTION`) and use native caption hit testing;
  `WM_NCCALCSIZE` keeps the client area full-window for normal windows and
  insets it by the resize border while maximized. DWM rounded corners and
  border colors are disabled while maximized or fullscreen. Non-Windows uses
  `Qt::FramelessWindowHint`.

## Gaps

- Dragging across compositors and native window-manager snap need a
  compositor or window manager, so the offscreen test only covers the widget
  behavior, maximize state, and caption hit testing.
- Windows uses native resize and snap frame styles, `WM_NCCALCSIZE`,
  `WM_NCHITTEST`, and DWM corners. Those paths are compiled on Linux but only
  exercised on Windows.
