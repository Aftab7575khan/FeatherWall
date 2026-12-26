#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$ROOT_DIR/build"
mkdir -p "$BUILD_DIR"

CXX="${CXX:-x86_64-w64-mingw32-g++-posix}"
WINDRES="${WINDRES:-x86_64-w64-mingw32-windres}"

echo "[1/3] Compiling Windows icon & manifest resource..."
"$WINDRES" -I"$ROOT_DIR/assets" "$ROOT_DIR/assets/FeatherWall.rc" -O coff -o "$BUILD_DIR/FeatherWall.res"

CXXFLAGS=(
    -std=c++20 -O2 -DNDEBUG
    -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX
    -DIMGUI_DISABLE_OBSOLETE_FUNCTIONS
    -ffunction-sections -fdata-sections
    -I"$ROOT_DIR/src"
    -I"$ROOT_DIR/third_party/imgui"
    -I"$ROOT_DIR/third_party/imgui/backends"
)

SRCS=(
    "$ROOT_DIR/src/core/Config.cpp"
    "$ROOT_DIR/src/core/MonitorManager.cpp"
    "$ROOT_DIR/src/core/DesktopHost.cpp"
    "$ROOT_DIR/src/engine/AudioSink.cpp"
    "$ROOT_DIR/src/engine/D3D11Renderer.cpp"
    "$ROOT_DIR/src/engine/MediaPipeline.cpp"
    "$ROOT_DIR/src/engine/EcoMonitor.cpp"
    "$ROOT_DIR/src/engine/WallpaperEngine.cpp"
    "$ROOT_DIR/src/helpers/SubprocessHelpers.cpp"
    "$ROOT_DIR/src/installer/InstallerWizard.cpp"
    "$ROOT_DIR/src/ui/AppUI.cpp"
    "$ROOT_DIR/src/main.cpp"
    "$ROOT_DIR/third_party/imgui/imgui.cpp"
    "$ROOT_DIR/third_party/imgui/imgui_draw.cpp"
    "$ROOT_DIR/third_party/imgui/imgui_tables.cpp"
    "$ROOT_DIR/third_party/imgui/imgui_widgets.cpp"
    "$ROOT_DIR/third_party/imgui/backends/imgui_impl_win32.cpp"
    "$ROOT_DIR/third_party/imgui/backends/imgui_impl_dx11.cpp"
)

echo "[2/3] Compiling FeatherWall.exe (x86_64 Windows static standalone)..."
OBJS=()
for src in "${SRCS[@]}"; do
    base="$(basename "$src" .cpp)"
    obj="$BUILD_DIR/${base}.o"
    "$CXX" "${CXXFLAGS[@]}" -Wall -Wextra -Wno-missing-field-initializers -c "$src" -o "$obj"
    OBJS+=("$obj")
done

"$CXX" -o "$BUILD_DIR/FeatherWall.exe" \
    "${OBJS[@]}" \
    "$BUILD_DIR/FeatherWall.res" \
    -municode -mwindows -s \
    -static -static-libgcc -static-libstdc++ \
    -Wl,--gc-sections \
    -ld3d11 -ldxgi -ldcomp \
    -lmfplat -lmfreadwrite -lmfuuid -lmf \
    -ldwmapi -lpsapi -lole32 -luuid -lshell32 -lwindowscodecs -ladvapi32 -luser32 -lgdi32 -limm32

echo "[3/3] Done! Binary built at: $BUILD_DIR/FeatherWall.exe"
ls -lh "$BUILD_DIR/FeatherWall.exe"
