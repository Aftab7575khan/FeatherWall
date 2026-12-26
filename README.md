<p align="center">
  <img src="assets/featherwall-banner.svg" alt="FeatherWall Banner" width="880" />
</p>

<p align="center">
  <strong>Ultra-lightweight, native C++20 live wallpaper engine for Windows 10 &amp; Windows 11.</strong><br/>
  Hardware zero-copy 1080p playback engineered to stay <strong>under 50 MB RAM</strong> — zero Electron, zero WebView2, zero .NET bloat.
</p>

<p align="center">
  <a href="https://github.com/Aftab7575khan/FeatherWall/releases/latest"><img src="https://img.shields.io/github/v/release/Aftab7575khan/FeatherWall?style=flat-square&logo=github&label=Release&color=38B6FF" alt="Latest Release" /></a>
  <a href="https://github.com/Aftab7575khan/FeatherWall/actions/workflows/ci-release.yml"><img src="https://github.com/Aftab7575khan/FeatherWall/actions/workflows/ci-release.yml/badge.svg" alt="CI Build & Test" /></a>
  <img src="https://img.shields.io/badge/Platform-Windows%2010%20%2F%2011%20(x64)-0078D4?style=flat-square&logo=windows" alt="Windows 10/11" />
  <img src="https://img.shields.io/badge/Language-C%2B%2B20-00599C?style=flat-square&logo=cplusplus" alt="C++20" />
  <img src="https://img.shields.io/badge/Memory%20Budget-%3C%2050%20MB%20RAM-22C55E?style=flat-square" alt="Under 50 MB RAM" />
  <a href="https://github.com/Aftab7575khan/FeatherWall/releases"><img src="https://img.shields.io/github/downloads/Aftab7575khan/FeatherWall/total?style=flat-square&color=14B8A6" alt="Downloads" /></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT-A855F7?style=flat-square" alt="MIT License" /></a>
</p>

---

## Highlights

- **Built for Extreme Efficiency (`< 50 MB RAM` Design Target)** — Native Win32 + Direct3D 11 + DirectComposition (`WS_EX_NOREDIRECTIONBITMAP`) + Media Foundation DXVA2/D3D11 zero-copy video decoding.
- **Zero External Runtime Dependencies** — Compiles into a single standalone ~2.1 MB `FeatherWall.exe` importing only standard built-in Windows DLLs.
- **Native Setup Wizard & Uninstaller** — Launching outside an installed directory opens an interactive setup wizard with Desktop/Start Menu shortcuts, Windows Startup toggle, and **Windows Settings > Apps** uninstallation (or one-click **Run Portable**).
- **Windows 10 & Windows 11 24H2+ Ready** — Automatically handles both **Classic `WorkerW`** (`Win10`/`Win11 <= 23H2`) and **Raised `Progman` Layered** (`Win11 24H2+`) desktop hierarchies, plus Explorer crash recovery.
- **Adaptive desktop UI** — Light and dark themes, a compact sidebar for smaller windows, a searchable library, live GPU controls in **Studio**, and playback from the system tray.

---

## Why It Stays Under 50 MB RAM

| Component | Architecture Choice | Memory & CPU Benefit |
| :--- | :--- | :--- |
| **Desktop Surface** | `IDCompositionDevice` + `WS_EX_NOREDIRECTIONBITMAP` | Eliminates DWM system-RAM window redirection bitmaps per display |
| **Video Decoder** | `IMFSourceReader` + `IMFDXGIDeviceManager` (`NV12`) | Hardware-decoded frames stay on GPU VRAM with zero CPU frame queues |
| **Color & Scaling** | Single-pass HLSL shader ([`ShaderSources.hpp`](src/engine/ShaderSources.hpp)) | GPU YUV→RGB conversion, scaling, blur, vignette & color grading in 1 pass |
| **HLSL Compiler** | Dynamic `d3dcompiler_47.dll` wrapper ([`OwnedD3DBlob`](src/engine/D3D11Renderer.cpp)) | Copies shader bytecode and calls `FreeLibrary()` immediately (~4.5 MB saved) |
| **Muted Audio** | Stream deselection + WASAPI teardown ([`AudioSink.cpp`](src/engine/AudioSink.cpp)) | Unloads audio decoder and WASAPI session overhead while muted |
| **Explorer & Thumbs** | Short-lived subprocesses (`--pick-file`, `--make-thumb`) | Keeps Windows Explorer shell/cloud-sync extensions out of resident RAM |
| **System Tray Idle** | Full UI swapchain + ImGui teardown on minimize/close | Reclaims UI GPU/RAM footprint while desktop playback continues |

---

## Features Overview

### Library
- Select the sun or moon to switch between light and dark mode. Use **Add files**, **Add folder**, or drop media into the window.
- Cached 16:9 thumbnails (`320x180` BMP), instant search, filters (`All`, `Videos`, `Images`, `Favorites`), drag-and-drop import for videos (`.mp4`, `.mkv`, `.webm`, `.mov`, `.avi`, `.wmv`), animated `.gif`, and images (`.png`, `.jpg`, `.webp`, `.bmp`).
- Press **Ctrl+F** to find a wallpaper by name. Select a preview to apply it, or use the star to save it to **Favorites**. Right-click a preview or select **…** for **Studio** and removal options. Removing a wallpaper leaves the original file on disk.
- Select the active name in the playback bar to open **Studio**, or select its resolution to open **Performance**.
- The grid draws visible rows and generates missing previews in the background. Closing to the tray releases the preview textures.

### Live GPU Studio
- **Fit Modes**: `Fill`, `Fit`, `Stretch`, `Center`, and `Span`.
- **Mood Presets**: `Natural`, `Cinematic`, `Vibrant`, `Night Dim`, `Frosted Blur`.
- **Real-Time Adjustments**: Brightness, Contrast, Saturation, Gamma, Hue Shift (`-180°` to `+180°`), Soft Blur, Vignette, Custom Color Tint, Playback Speed (`0.25x`–`2.00x`), Loop, and Flip H/V.

### Displays & Output Resolution Scaling
- Visual multi-monitor map with DPI and coordinate detection.
- Modes: `Primary Display`, `Duplicate (1 Decoder → All Screens)`, `Span All Displays`, and `Per-Monitor`.
- Live **Render Resolution Presets** (`Native 100%`, `1080p`, `900p`, `720p Eco`, `540p Ultra`, or `Custom 40%–100%`) resized immediately without restarting video decode.

### Performance & Auto-Pause Rules
- Live telemetry: Working Set MB, Private Commit MB, Peak RAM, CPU %, FPS, and 90-sample RAM history chart.
- FPS limiter (`15`, `24`, `30`, `60`, `Native`), Hardware Decode preference, manual `Trim RAM` & `IDXGIDevice3::Trim()` GPU trim buttons.
- Automatic pause on Fullscreen app/game, Maximized window, Desktop covered (`>= 94%`), Battery power, Windows Battery Saver, Lock Screen, or Remote Desktop.

### System Integration & Hotkeys
- `HKCU\...\Run` Windows startup, Start Minimized, Minimize to Tray on Close, Restore Original Static Wallpaper on Exit.
- Playlist auto-advance (`On Video End` or timed intervals) + Shuffle.
- Global Hotkeys: `Ctrl+Alt+P` (Pause/Resume), `Ctrl+Alt+N` (Next), `Ctrl+Alt+M` (Mute/Unmute).

---

## Installation & Quick Start

1. Download **`FeatherWall-v1.2.0-win64.zip`** (or standalone **`FeatherWall.exe`**) from the [**Latest Release**](https://github.com/Aftab7575khan/FeatherWall/releases/latest).
2. Double-click **`FeatherWall.exe`**:
   - Choose your install folder (default `%LocalAppData%\Programs\FeatherWall`), optional Desktop/Start Menu shortcuts, and Windows Startup, or click **Run Portable** to launch without installing.
3. Add or drag-and-drop any video/GIF/image into **Library**, tune **Resolution** or **Studio** effects, and click **Tray** to run quietly in the background.

### CLI Options

| Flag | Description |
| :--- | :--- |
| `--install` / `--setup` | Launch the interactive installation Setup Wizard |
| `--uninstall` | Launch the uninstaller (also invoked by Windows Settings > Apps) |
| `--portable` | Skip Setup Wizard and run directly in portable mode |
| `--installed` | Launch directly as an installed instance |
| `--minimized` / `-m` | Start directly minimized in the system tray |
| `--settings` / `-s` | Force-open the Settings window even if `startMinimized` is enabled |
| `--apply "<path>"` | Import and immediately activate the specified wallpaper file |
| `--diag` | Print Desktop Host layout, D3D11 GPU adapter, and monitor topology |
| `--exit` | Gracefully close an active background instance |

---

## Building from Source

### Option A: Windows (CMake + Visual Studio / MSVC)

```bat
build.bat
```

Or manually:

```bat
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
ctest --test-dir build -C Release --output-on-failure
```

### Option B: Linux Cross-Compile (MinGW-w64)

Requires `g++-mingw-w64-x86-64` and `mingw-w64-x86-64-dev`:

```bash
# Run native C++20 unit tests
mkdir -p build
g++ -std=c++20 -O2 -Wall -Wextra -Werror -Isrc \
  tests/test_core.cpp src/core/Config.cpp src/core/MonitorManager.cpp src/helpers/SubprocessHelpers.cpp \
  -o build/test_core && ./build/test_core

# Cross-compile standalone 64-bit FeatherWall.exe
./build_mingw.sh
```

---

## Project Structure

```text
FeatherWall/
├── .github/                 # GitHub Actions CI & Release workflow + issue/PR templates
├── assets/                  # Multi-resolution FeatherWall.ico, manifest, RC, and README SVGs
├── src/
│   ├── core/                # Config JSON, LayoutMath, DesktopHost (WorkerW/24H2+), WinUtils
│   ├── engine/              # WallpaperEngine, D3D11Renderer, MediaPipeline, AudioSink, EcoMonitor, HLSL
│   ├── helpers/             # Out-of-process file picker & BMP thumbnail extraction
│   ├── installer/           # Native Win32/D3D11 Setup Wizard & Uninstaller
│   ├── ui/                  # Modern Fluent ImGui UI, typography, vector controls & Tray host
│   └── main.cpp             # Application entry point & IPC dispatch
├── tests/                   # Core unit test suite (test_core.cpp)
├── third_party/imgui/       # Vendored Dear ImGui v1.91.8 (Win32 + DX11 backends)
├── CMakeLists.txt
├── build.bat
├── build_mingw.sh
├── CHANGELOG.md
├── CONTRIBUTING.md
├── LICENSE
└── SECURITY.md
```

---

## License & Acknowledgments

- Licensed under the [MIT License](LICENSE).
- Uses [Dear ImGui](https://github.com/ocornut/imgui) (`v1.91.8`, MIT License) for hardware-accelerated UI rendering.
- Unit tests (`tests/test_core.cpp`) and MinGW PE binary build/import checks are automated in CI; live D3D11/Media Foundation desktop execution requires Windows 10 or Windows 11.
