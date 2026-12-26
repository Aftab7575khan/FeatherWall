cmake_minimum_required(VERSION 3.20)
project(FeatherWall VERSION 1.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

enable_testing()

set(CORE_SOURCES
    src/core/Config.cpp
    src/core/MonitorManager.cpp
)

set(IMGUI_SOURCES
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_win32.cpp
    third_party/imgui/backends/imgui_impl_dx11.cpp
)

if(WIN32)
    add_executable(FeatherWall WIN32
        ${CORE_SOURCES}
        src/core/DesktopHost.cpp
        src/engine/AudioSink.cpp
        src/engine/D3D11Renderer.cpp
        src/engine/MediaPipeline.cpp
        src/engine/EcoMonitor.cpp
        src/engine/WallpaperEngine.cpp
        src/helpers/SubprocessHelpers.cpp
        src/installer/InstallerWizard.cpp
        src/ui/AppUI.cpp
        src/main.cpp
        ${IMGUI_SOURCES}
        assets/FeatherWall.rc
    )

    target_include_directories(FeatherWall PRIVATE
        src
        third_party/imgui
        third_party/imgui/backends
    )

    target_compile_definitions(FeatherWall PRIVATE
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _CRT_SECURE_NO_WARNINGS
        IMGUI_DISABLE_OBSOLETE_FUNCTIONS
    )

    target_link_libraries(FeatherWall PRIVATE
        d3d11
        dxgi
        dcomp
        mfplat
        mfreadwrite
        mfuuid
        mf
        dwmapi
        psapi
        ole32
        uuid
        shell32
        windowscodecs
        advapi32
        user32
        gdi32
        imm32
    )

    if(MSVC)
        target_link_libraries(FeatherWall PRIVATE d3dcompiler delayimp)
        target_link_options(FeatherWall PRIVATE /DELAYLOAD:d3dcompiler_47.dll /MANIFEST:NO)
        target_compile_options(FeatherWall PRIVATE /O2 /W4 /EHsc /utf-8)
        set_target_properties(FeatherWall PROPERTIES
            MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
        )
    else()
        target_compile_options(FeatherWall PRIVATE -O2 -Wall -Wextra -ffunction-sections -fdata-sections)
        target_link_options(FeatherWall PRIVATE -municode -mwindows -static -static-libgcc -static-libstdc++ -Wl,--gc-sections)
    endif()
endif()

add_executable(test_core
    tests/test_core.cpp
    ${CORE_SOURCES}
    src/helpers/SubprocessHelpers.cpp
)
target_include_directories(test_core PRIVATE src)
target_compile_definitions(test_core PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
if(WIN32)
    target_link_libraries(test_core PRIVATE ole32 uuid shell32 mfplat mfreadwrite mfuuid windowscodecs)
endif()
add_test(NAME test_core COMMAND test_core)

add_executable(test_wizard
    tests/test_wizard.cpp
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
)
target_include_directories(test_wizard PRIVATE src third_party/imgui)
target_compile_definitions(test_wizard PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
add_test(NAME test_wizard COMMAND test_wizard)
