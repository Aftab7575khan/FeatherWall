#pragma once

#include "LayoutMath.hpp"
#include "MonitorManager.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <string>
#include <vector>

namespace luminawall {

enum class DesktopLayoutMode {
    Unknown = 0,
    ClassicWorkerW = 1,       // Windows 10 & Windows 11 <= 23H2
    RaisedProgman24H2 = 2     // Windows 11 24H2+ (Build 26100+)
};

struct HostSurfaceWindow {
    std::string deviceName;
    RectI screenRect{};
#ifdef _WIN32
    HWND hwnd = nullptr;
#else
    void* hwnd = nullptr;
#endif
};

class DesktopHost {
public:
    DesktopHost() = default;
    ~DesktopHost();

    DesktopHost(const DesktopHost&) = delete;
    DesktopHost& operator=(const DesktopHost&) = delete;

    bool Initialize(bool useNoRedirectionBitmap);
    void Shutdown(bool restoreStaticWallpaper);

    bool SyncWindows(const std::vector<RectI>& targetRects, const std::vector<std::string>& deviceNames, bool useNoRedirectionBitmap);
    void EnsureZOrder();
    bool CheckExplorerAliveAndRecover(bool useNoRedirectionBitmap);

    DesktopLayoutMode LayoutMode() const { return layoutMode_; }
    const char* LayoutModeName() const;
    const std::vector<HostSurfaceWindow>& Windows() const { return windows_; }

#ifdef _WIN32
    HWND ParentHostHwnd() const { return parentHost_; }
    HWND ProgmanHwnd() const { return progman_; }
    HWND ShellViewHwnd() const { return shellDefView_; }
    HWND WorkerWHwnd() const { return workerW_; }
#endif

private:
#ifdef _WIN32
    bool DiscoverDesktopHierarchy();
    HWND CreateHostChildWindow(const RectI& screenRect, bool useNoRedirectionBitmap);
    void PositionChildWindow(HWND child, const RectI& screenRect);

    HINSTANCE hInstance_ = nullptr;
    bool classRegistered_ = false;
    HWND progman_ = nullptr;
    HWND shellDefView_ = nullptr;
    HWND workerW_ = nullptr;
    HWND parentHost_ = nullptr;
    std::wstring originalWallpaperPath_;
    DWORD explorerPid_ = 0;
#endif
    DesktopLayoutMode layoutMode_ = DesktopLayoutMode::Unknown;
    std::vector<HostSurfaceWindow> windows_;
};

} // namespace luminawall
