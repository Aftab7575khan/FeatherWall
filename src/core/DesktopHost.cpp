#include "DesktopHost.hpp"

#ifdef _WIN32

namespace luminawall {

namespace {

const wchar_t* kHostClassName = L"FeatherWallDesktopHostWnd";

LRESULT CALLBACK HostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

struct FindClassicCtx {
    HWND shellView = nullptr;
    HWND workerW = nullptr;
};

BOOL CALLBACK EnumTopWindowsForShellProc(HWND topWnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<FindClassicCtx*>(lParam);
    HWND defView = FindWindowExW(topWnd, nullptr, L"SHELLDLL_DefView", nullptr);
    if (defView != nullptr) {
        ctx->shellView = defView;
        ctx->workerW = FindWindowExW(nullptr, topWnd, L"WorkerW", nullptr);
        return FALSE;
    }
    return TRUE;
}

} // namespace

DesktopHost::~DesktopHost() {
    Shutdown(false);
}

const char* DesktopHost::LayoutModeName() const {
    switch (layoutMode_) {
        case DesktopLayoutMode::ClassicWorkerW: return "Classic WorkerW (Win10/Win11 <=23H2)";
        case DesktopLayoutMode::RaisedProgman24H2: return "Raised Progman Layered (Win11 24H2+)";
        default: return "Undetected";
    }
}

bool DesktopHost::Initialize(bool useNoRedirectionBitmap) {
    hInstance_ = GetModuleHandleW(nullptr);

    if (originalWallpaperPath_.empty()) {
        wchar_t wp[MAX_PATH]{};
        if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, wp, 0)) {
            originalWallpaperPath_ = wp;
        }
    }

    if (!classRegistered_) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = HostWndProc;
        wc.hInstance = hInstance_;
        wc.lpszClassName = kHostClassName;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        if (RegisterClassExW(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            classRegistered_ = true;
        }
    }

    if (!classRegistered_) return false;
    (void)useNoRedirectionBitmap;
    return DiscoverDesktopHierarchy();
}

bool DesktopHost::DiscoverDesktopHierarchy() {
    progman_ = FindWindowW(L"Progman", nullptr);
    if (!progman_) return false;

    GetWindowThreadProcessId(progman_, &explorerPid_);

    // Trigger Explorer's raised desktop / WorkerW setup cleanly.
    DWORD_PTR result = 0;
    SendMessageTimeoutW(progman_, 0x052C, 0x0000000D, 0x00000001, SMTO_NORMAL, 1000, &result);
    SendMessageTimeoutW(progman_, 0x052C, 0, 0, SMTO_NORMAL, 500, &result);

    LONG_PTR progmanEx = GetWindowLongPtrW(progman_, GWL_EXSTYLE);
    HWND childShell = FindWindowExW(progman_, nullptr, L"SHELLDLL_DefView", nullptr);
    HWND childWorker = FindWindowExW(progman_, nullptr, L"WorkerW", nullptr);

    if (((progmanEx & WS_EX_NOREDIRECTIONBITMAP) != 0) || (childWorker != nullptr)) {
        layoutMode_ = DesktopLayoutMode::RaisedProgman24H2;
        shellDefView_ = childShell;
        workerW_ = childWorker;
        parentHost_ = progman_;
        return true;
    }

    // Classic Windows 10 / 11 <= 23H2 layout: WorkerW is a top-level sibling behind SHELLDLL_DefView's owner.
    FindClassicCtx ctx{};
    EnumWindows(EnumTopWindowsForShellProc, reinterpret_cast<LPARAM>(&ctx));
    shellDefView_ = ctx.shellView ? ctx.shellView : childShell;
    workerW_ = ctx.workerW;

    if (workerW_ && IsWindow(workerW_)) {
        layoutMode_ = DesktopLayoutMode::ClassicWorkerW;
        parentHost_ = workerW_;
        return true;
    }

    // Defensive fallback if desktop icons are off or WorkerW was not spawned
    layoutMode_ = DesktopLayoutMode::ClassicWorkerW;
    parentHost_ = progman_;
    return true;
}

void DesktopHost::PositionChildWindow(HWND child, const RectI& screenRect) {
    if (!child || !IsWindow(child) || !parentHost_ || !IsWindow(parentHost_)) return;

    POINT pt{screenRect.left, screenRect.top};
    MapWindowPoints(HWND_DESKTOP, parentHost_, &pt, 1);

    SetWindowPos(
        child,
        nullptr,
        pt.x,
        pt.y,
        screenRect.Width(),
        screenRect.Height(),
        SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

HWND DesktopHost::CreateHostChildWindow(const RectI& screenRect, bool useNoRedirectionBitmap) {
    if (!parentHost_ || !IsWindow(parentHost_)) return nullptr;

    DWORD exStyle = WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW;
    if (useNoRedirectionBitmap) {
        exStyle |= WS_EX_NOREDIRECTIONBITMAP;
    } else if (layoutMode_ == DesktopLayoutMode::RaisedProgman24H2) {
        exStyle |= WS_EX_LAYERED;
    }

    POINT pt{screenRect.left, screenRect.top};
    MapWindowPoints(HWND_DESKTOP, parentHost_, &pt, 1);

    HWND hwnd = CreateWindowExW(
        exStyle,
        kHostClassName,
        L"FeatherWallSurface",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
        pt.x,
        pt.y,
        screenRect.Width(),
        screenRect.Height(),
        parentHost_,
        nullptr,
        hInstance_,
        nullptr);

    if (!hwnd) return nullptr;

    if (!useNoRedirectionBitmap && layoutMode_ == DesktopLayoutMode::RaisedProgman24H2) {
        SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
    }

    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    return hwnd;
}

bool DesktopHost::SyncWindows(
    const std::vector<RectI>& targetRects,
    const std::vector<std::string>& deviceNames,
    bool useNoRedirectionBitmap)
{
    if (!parentHost_ || !IsWindow(parentHost_)) {
        if (!DiscoverDesktopHierarchy()) return false;
    }

    // Destroy excess windows if monitor count shrunk
    while (windows_.size() > targetRects.size()) {
        if (windows_.back().hwnd && IsWindow(windows_.back().hwnd)) {
            ShowWindow(windows_.back().hwnd, SW_HIDE);
            DestroyWindow(windows_.back().hwnd);
        }
        windows_.pop_back();
    }

    for (size_t i = 0; i < targetRects.size(); ++i) {
        const RectI& rc = targetRects[i];
        std::string dev = (i < deviceNames.size()) ? deviceNames[i] : ("DISPLAY_" + std::to_string(i));

        if (i < windows_.size() && windows_[i].hwnd && IsWindow(windows_[i].hwnd)) {
            windows_[i].deviceName = dev;
            windows_[i].screenRect = rc;
            if (GetParent(windows_[i].hwnd) != parentHost_) {
                SetParent(windows_[i].hwnd, parentHost_);
            }
            PositionChildWindow(windows_[i].hwnd, rc);
        } else {
            HostSurfaceWindow item;
            item.deviceName = dev;
            item.screenRect = rc;
            item.hwnd = CreateHostChildWindow(rc, useNoRedirectionBitmap);
            if (!item.hwnd) return false;
            windows_.push_back(item);
        }
    }

    EnsureZOrder();
    return true;
}

void DesktopHost::EnsureZOrder() {
    if (!parentHost_ || !IsWindow(parentHost_)) return;

    if (layoutMode_ == DesktopLayoutMode::RaisedProgman24H2) {
        // Refresh child references in case Explorer recreated WorkerW during theme/wallpaper change
        shellDefView_ = FindWindowExW(progman_, nullptr, L"SHELLDLL_DefView", nullptr);
        workerW_ = FindWindowExW(progman_, nullptr, L"WorkerW", nullptr);

        for (auto& w : windows_) {
            if (!w.hwnd || !IsWindow(w.hwnd)) continue;
            if (shellDefView_ && IsWindow(shellDefView_)) {
                SetWindowPos(
                    w.hwnd,
                    shellDefView_,
                    0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            } else {
                SetWindowPos(
                    w.hwnd,
                    HWND_TOP,
                    0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
            if (workerW_ && IsWindow(workerW_)) {
                SetWindowPos(
                    workerW_,
                    w.hwnd,
                    0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
        }
    } else {
        for (auto& w : windows_) {
            if (!w.hwnd || !IsWindow(w.hwnd)) continue;
            if (parentHost_ == progman_ && shellDefView_ && IsWindow(shellDefView_)) {
                SetWindowPos(w.hwnd, shellDefView_, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            } else {
                SetWindowPos(w.hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
        }
    }
}

bool DesktopHost::CheckExplorerAliveAndRecover(bool useNoRedirectionBitmap) {
    HWND curProgman = FindWindowW(L"Progman", nullptr);
    DWORD curPid = 0;
    if (curProgman) GetWindowThreadProcessId(curProgman, &curPid);

    bool needsRecover = !parentHost_ || !IsWindow(parentHost_) || !curProgman || curPid != explorerPid_;
    if (!needsRecover) {
        for (const auto& w : windows_) {
            if (!w.hwnd || !IsWindow(w.hwnd)) {
                needsRecover = true;
                break;
            }
        }
    }

    if (!needsRecover) {
        EnsureZOrder();
        return false;
    }

    std::vector<RectI> rects;
    std::vector<std::string> devs;
    for (auto& w : windows_) {
        rects.push_back(w.screenRect);
        devs.push_back(w.deviceName);
        if (w.hwnd && IsWindow(w.hwnd)) {
            DestroyWindow(w.hwnd);
        }
    }
    windows_.clear();

    if (DiscoverDesktopHierarchy() && !rects.empty()) {
        SyncWindows(rects, devs, useNoRedirectionBitmap);
    }
    return true;
}

void DesktopHost::Shutdown(bool restoreStaticWallpaper) {
    for (auto& w : windows_) {
        if (w.hwnd && IsWindow(w.hwnd)) {
            ShowWindow(w.hwnd, SW_HIDE);
            DestroyWindow(w.hwnd);
        }
    }
    windows_.clear();

    if (parentHost_ && IsWindow(parentHost_)) {
        RedrawWindow(parentHost_, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
    if (progman_ && IsWindow(progman_)) {
        RedrawWindow(progman_, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }

    if (restoreStaticWallpaper && !originalWallpaperPath_.empty()) {
        // Non-blocking refresh of original static wallpaper
        SystemParametersInfoW(
            SPI_SETDESKWALLPAPER,
            0,
            const_cast<wchar_t*>(originalWallpaperPath_.c_str()),
            0);
    }
}

} // namespace luminawall

#else

namespace luminawall {
DesktopHost::~DesktopHost() = default;
const char* DesktopHost::LayoutModeName() const { return "Non-Windows Stub"; }
bool DesktopHost::Initialize(bool) { return true; }
void DesktopHost::Shutdown(bool) {}
bool DesktopHost::SyncWindows(const std::vector<RectI>&, const std::vector<std::string>&, bool) { return true; }
void DesktopHost::EnsureZOrder() {}
bool DesktopHost::CheckExplorerAliveAndRecover(bool) { return false; }
} // namespace luminawall

#endif
