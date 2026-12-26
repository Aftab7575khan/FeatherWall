# Contributing to FeatherWall

Thank you for your interest in contributing to **FeatherWall**! Our core engineering rule is keeping Windows live wallpaper playback **strictly under 50 MB RAM** with zero heavy runtimes.

## Guidelines

1. **Pure Native C++20 & Win32/D3D11**: Keep dependencies minimal. Do not introduce Electron, WebView2, `.NET`, or heavy decoding queues in CPU RAM.
2. **Keep Binary Dependencies Zero**: MinGW builds statically link `libstdc++` and `libgcc` and dynamically unload `d3dcompiler_47.dll` after compiling shaders. Avoid adding non-system DLL imports.
3. **Out-of-Process Heavy Shell Calls**: File pickers and thumbnail generation run in short-lived subprocesses (`--pick-file`, `--pick-folder`, `--make-thumb`) so shell extensions never inflate resident memory.
4. **Tests Required**: Add unit tests in `tests/test_core.cpp` for layout math, config persistence, resolution scaling, or CLI parsing.

## Building & Testing Locally

### Linux (Unit Tests + MinGW-w64 Cross-Compile)

```bash
# Run core tests
mkdir -p build
g++ -std=c++20 -O2 -Wall -Wextra -Werror -Isrc \
  tests/test_core.cpp src/core/Config.cpp src/core/MonitorManager.cpp src/helpers/SubprocessHelpers.cpp \
  -o build/test_core && ./build/test_core

# Cross-compile FeatherWall.exe
./build_mingw.sh
```

### Windows (Visual Studio / MSVC + CMake)

```bat
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
.\build\Release\test_core.exe
```

## Submitting a Pull Request

1. Fork the repository and create a descriptive feature or bugfix branch.
2. Keep changes focused and preserve existing docstrings/comments unless directly relevant.
3. Verify zero warnings on `test_core` and clean `FeatherWall.exe` linking before opening your PR.
