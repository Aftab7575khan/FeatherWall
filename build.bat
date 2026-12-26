@echo off
setlocal
cmake -B build -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 exit /b 1
cmake --build build --config Release -j
if errorlevel 1 exit /b 1
echo Build complete! Output in build\Release\FeatherWall.exe or build\FeatherWall.exe
