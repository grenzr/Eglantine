# Settings profile switcher

## Sub-features

- Show the current user profile at the bottom of the configuration window's
  sidebar.
- Open a **Switch user** popup from the profile footer.
- Switch to another profile and update the selected user immediately.
- Add a profile from the popup.
- Open the full **Profile Manager** under **System → Profiles** from
  **Manage profiles**.

## How to get to it (user POV)

Open **Emulation > Configure...** (`Ctrl+,`) and select the profile row at the
bottom of the left sidebar. Choose a profile in **Switch user**, use
**Add a profile**, or use **Manage profiles** to open the full profile page.

## Driving it with qml-menu-ui-tests

Build and run the target with an isolated evidence directory:

```sh
cmake -S . -B build -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DYUZU_QT_UI_TESTS=ON
ninja -C build -j"$(nproc)" qml-menu-ui-tests
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software ./build/bin/qml-menu-ui-tests \
  settingsSidebarProfileSwitcher
```

With `EGLANTINE_UI_EVIDENCE_DIR` set, the test saves
`settings-sidebar-profile.png` and `settings-sidebar-profile-switcher.png`.

## Selectors and state

- Sidebar footer: `settingsProfileFooter`, `settingsProfileButton`,
  `settingsProfileAvatar`, `settingsProfileName`, `settingsProfileSubtitle`.
- Popup: `settingsProfileSwitcher`, `profileSwitcherTitle`,
  `profileSwitcherCloseButton`, `profileSwitcherList`,
  `profileSwitcherRow`, `profileSwitcherAddButton`,
  `profileSwitcherManageButton`.
- Profile data and actions come through `ProfileSidebarSource`
  (`src/yuzu/configuration/profile_sidebar.h`); the real implementation is
  `ConfigureProfileManager`'s sidebar adapter.

## Gaps

- The isolated target uses a test profile source, so it does not exercise the
  real `Service::Account::ProfileManager` save files or the `NewUserDialog`
  save path; `qml-dialogs-ui-tests` covers the New User form sizing with a
  model stub.
- Dragging the real settings window still needs a compositor or window
  manager.
