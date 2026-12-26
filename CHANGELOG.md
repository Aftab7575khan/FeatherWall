# Changelog

All notable changes to **FeatherWall** are documented in this file.

## [1.2.0] - 2026-12-26

### Changed
- Refreshed the library, sidebar, playback controls and light and dark themes. Press Ctrl+F to search and use the star beside a wallpaper to save it to Favorites.
- Large libraries now draw visible rows, generate missing previews in the background and limit cached textures. Folder imports skip duplicate paths.
- Updated the Windows icon across the app, installer and shortcuts. Setup asks Explorer to refresh the changed icons.

### Fixed
- Setup keeps action buttons separate from the form and lets you scroll on shorter screens. Updates preserve the Windows startup preference.
- Removing a wallpaper now asks for confirmation. Uninstalling no longer recursively deletes a custom install folder.
- Fixed overlapping controls, clipped filenames and a crash risk when hiding the app to the tray.

## [1.1.0] - 2026-12-26

### Added
- **Native Installation Setup Wizard & Uninstaller**: Double-clicking `FeatherWall.exe` outside an installed folder now opens an interactive setup wizard (custom install folder, Desktop & Start Menu `.lnk` shortcuts, startup option, Windows Installed Apps uninstall entry, or `Run Portable` mode).
- **Output Resolution Scaling**: Added live render resolution presets (`Native 100%`, `1080p`, `900p`, `720p Eco`, `540p Ultra`, and `Custom %` `40–100%`) across Displays, Performance, and the Tray quick menu without restarting the video decoder.
- **Dark / Bright Mode Toggle on Home**: Added a dedicated header theme toggle button on the Home view alongside Fluent Dark and Light palettes.
- **Custom FeatherWall Branding**: Rebranded to **FeatherWall** with a multi-resolution `.ico` badge (`16`–`256` px), custom Bezier emblem, and crisp multi-weight Segoe UI typography.

### Fixed & Improved
- **Shader Compiler Unload Safety**: Wrapped dynamically compiled shader bytecode in `OwnedD3DBlob` and released compiler COM objects before `FreeLibrary(d3dcompiler_47.dll)`, preventing use-after-unload crashes while keeping `d3dcompiler_47.dll` out of resident RAM.
- **Smooth Inertial Scrolling**: Replaced double-nested scroll containers with single-container smooth scroll interpolation (`StepSmoothScroll`) and `WM_MOUSEWHEEL` frame wakeup.
- **Media Loop & Shell Stability**: Added `MF_SOURCE_READER_ALL_STREAMS` flush before loop seeks, sleep/wake timestamp drift clamping, bottom-up thumbnail stride handling, and Windows 11 shell overlay exclusions in EcoMonitor.
- **WARP Fallback & Uninstall Fix**: Added `D3D_DRIVER_TYPE_WARP` fallback and captured registered install location prior to clearing the Uninstall registry key.

## [1.0.0] - 2026-12-25

### Added
- Initial C++20 Direct3D 11 + DirectComposition + Media Foundation (`DXVA2/D3D11` zero-copy `NV12`) live wallpaper engine targeting `< 50 MB RAM` on Windows 10 and Windows 11 (`Classic WorkerW` and `Raised Progman 24H2+`).
- Live GPU Shader Studio, multi-monitor layout engine, WASAPI audio control, Eco Auto-Pause rules, out-of-process Explorer pickers/thumbnails, and System Tray mode.
