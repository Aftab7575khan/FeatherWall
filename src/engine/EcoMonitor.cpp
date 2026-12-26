#include "EcoMonitor.hpp"

#ifdef _WIN32
#include "../core/WinUtils.hpp"
#include <dwmapi.h>
#include <psapi.h>
#include <algorithm>
#include <cstring>

#ifndef DWMWA_CLOAKED
#define DWMWA_CLOAKED 14
#endif

namespace luminawall {

namespace {

uint64_t FileTimeToU64(const FILETIME& ft) {
    return (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}

bool IsIgnoredShellOrSystemWindow(HWND hwnd) {
    if (!hwnd || !IsWindowVisible(hwnd) || IsIconic(hwnd)) return true;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId()) return true;

    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) {
        return true;
    }

    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW) return true;

    wchar_t cls[128]{};
    if (GetClassNameW(hwnd, cls, ARRAYSIZE(cls)) > 0) {
        if (wcscmp(cls, L"Progman") == 0 ||
            wcscmp(cls, L"WorkerW") == 0 ||
            wcscmp(cls, L"Shell_TrayWnd") == 0 ||
            wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0 ||
            wcscmp(cls, L"NotifyIconOverflowWindow") == 0 ||
            wcscmp(cls, L"TopLevelWindowForOverflowXamlIsland") == 0 ||
            wcscmp(cls, L"XamlExplorerHostIslandWindow") == 0 ||
            wcscmp(cls, L"EdgeUiInputTopWndClass") == 0 ||
            wcscmp(cls, L"Windows.UI.Core.CoreWindow") == 0) {
            return true;
        }
    }

    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) return true;
    if ((rc.right - rc.left) <= 2 || (rc.bottom - rc.top) <= 2) return true;

    return false;
}

bool IsWindowFullscreenOnMonitor(HWND hwnd) {
    if (IsIgnoredShellOrSystemWindow(hwnd)) return false;

    RECT wr{};
    if (!GetWindowRect(hwnd, &wr)) return false;

    HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return false;

    return wr.left <= mi.rcMonitor.left &&
           wr.top <= mi.rcMonitor.top &&
           wr.right >= mi.rcMonitor.right &&
           wr.bottom >= mi.rcMonitor.bottom;
}

struct OcclusionCtx {
    bool checkMaximized = false;
    bool checkCovered = false;
    bool foundMaximized = false;
    bool foundCovered = false;
    RECT primaryMonitorRc{};
};

BOOL CALLBACK EnumOcclusionProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<OcclusionCtx*>(lParam);
    if (IsIgnoredShellOrSystemWindow(hwnd)) return TRUE;

    if (ctx->checkMaximized && IsZoomed(hwnd)) {
        ctx->foundMaximized = true;
    }

    if (ctx->checkCovered) {
        RECT wr{};
        if (GetWindowRect(hwnd, &wr)) {
            RECT inter{};
            if (IntersectRect(&inter, &wr, &ctx->primaryMonitorRc)) {
                int64_t interArea = static_cast<int64_t>(inter.right - inter.left) *
                                    static_cast<int64_t>(inter.bottom - inter.top);
                int64_t monArea = static_cast<int64_t>(ctx->primaryMonitorRc.right - ctx->primaryMonitorRc.left) *
                                  static_cast<int64_t>(ctx->primaryMonitorRc.bottom - ctx->primaryMonitorRc.top);
                if (monArea > 0 && interArea * 100 >= monArea * 94) {
                    ctx->foundCovered = true;
                }
            }
        }
    }

    if ((!ctx->checkMaximized || ctx->foundMaximized) &&
        (!ctx->checkCovered || ctx->foundCovered)) {
        return FALSE;
    }
    return TRUE;
}

} // namespace

EcoMonitor::EcoMonitor() {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    cpuCount_ = std::max(1, static_cast<int>(si.dwNumberOfProcessors));
    cachedMetrics_.ramHistoryMb.reserve(90);
}

EcoPauseDecision EcoMonitor::EvaluatePauseRules(
    const AppConfig& cfg,
    const MonitorManager& monitors,
    bool sessionLocked)
{
    EcoPauseDecision out;

    if (cfg.pauseOnRemoteOrLock) {
        if (sessionLocked || GetSystemMetrics(SM_REMOTESESSION) != 0) {
            out.shouldPause = true;
            out.reason = sessionLocked ? "Session locked" : "Remote session";
            return out;
        }
    }

    if (cfg.pauseOnBattery || cfg.pauseOnBatterySaver) {
        SYSTEM_POWER_STATUS sps{};
        if (GetSystemPowerStatus(&sps)) {
            if (cfg.pauseOnBatterySaver && sps.SystemStatusFlag == 1) {
                out.shouldPause = true;
                out.reason = "Windows Battery Saver";
                return out;
            }
            if (cfg.pauseOnBattery && sps.ACLineStatus == 0) {
                out.shouldPause = true;
                out.reason = "Running on battery";
                return out;
            }
        }
    }

    if (cfg.pauseOnFullscreen) {
        HWND fg = GetForegroundWindow();
        if (IsWindowFullscreenOnMonitor(fg)) {
            out.shouldPause = true;
            out.reason = "Fullscreen application";
            return out;
        }
    }

    if (cfg.pauseOnMaximized || cfg.pauseOnDesktopCovered) {
        OcclusionCtx ctx{};
        ctx.checkMaximized = cfg.pauseOnMaximized;
        ctx.checkCovered = cfg.pauseOnDesktopCovered;
        if (const MonitorInfo* pm = monitors.PrimaryMonitor()) {
            ctx.primaryMonitorRc = {pm->workArea.left, pm->workArea.top, pm->workArea.right, pm->workArea.bottom};
        } else {
            ctx.primaryMonitorRc = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        }
        EnumWindows(EnumOcclusionProc, reinterpret_cast<LPARAM>(&ctx));
        if (cfg.pauseOnMaximized && ctx.foundMaximized) {
            out.shouldPause = true;
            out.reason = "Maximized window";
            return out;
        }
        if (cfg.pauseOnDesktopCovered && ctx.foundCovered) {
            out.shouldPause = true;
            out.reason = "Desktop covered";
            return out;
        }
    }

    return out;
}

ProcessMetrics EcoMonitor::SampleMetrics(double actualFps) {
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
        constexpr double kMb = 1024.0 * 1024.0;
        cachedMetrics_.privateBytesMb = static_cast<double>(pmc.PrivateUsage) / kMb;
        cachedMetrics_.workingSetMb = static_cast<double>(pmc.WorkingSetSize) / kMb;
        cachedMetrics_.peakWorkingSetMb = static_cast<double>(pmc.PeakWorkingSetSize) / kMb;
        cachedMetrics_.health = ClassifyMemoryUsageMB(cachedMetrics_.workingSetMb);
    }

    FILETIME ftSys{}, ftCreate{}, ftExit{}, ftKernel{}, ftUser{};
    GetSystemTimeAsFileTime(&ftSys);
    if (GetProcessTimes(GetCurrentProcess(), &ftCreate, &ftExit, &ftKernel, &ftUser)) {
        uint64_t wall = FileTimeToU64(ftSys);
        uint64_t proc = FileTimeToU64(ftKernel) + FileTimeToU64(ftUser);
        if (lastWallTime100ns_ > 0 && wall > lastWallTime100ns_) {
            double dWall = static_cast<double>(wall - lastWallTime100ns_);
            double dProc = static_cast<double>(proc - lastProcTime100ns_);
            cachedMetrics_.cpuPercent = std::clamp((dProc / dWall) * 100.0 / static_cast<double>(cpuCount_), 0.0, 100.0);
        }
        lastWallTime100ns_ = wall;
        lastProcTime100ns_ = proc;
    }

    cachedMetrics_.actualFps = actualFps;
    if (cachedMetrics_.ramHistoryMb.size() >= 90) {
        cachedMetrics_.ramHistoryMb.erase(cachedMetrics_.ramHistoryMb.begin());
    }
    cachedMetrics_.ramHistoryMb.push_back(static_cast<float>(cachedMetrics_.workingSetMb));
    return cachedMetrics_;
}

void EcoMonitor::TrimWorkingSet(bool aggressive) {
    HANDLE hProc = GetCurrentProcess();
    if (aggressive) {
        EmptyWorkingSet(hProc);
    } else {
        SetProcessWorkingSetSizeEx(hProc, static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1), 0);
    }
}

} // namespace luminawall

#else

namespace luminawall {
EcoMonitor::EcoMonitor() = default;
EcoPauseDecision EcoMonitor::EvaluatePauseRules(const AppConfig&, const MonitorManager&, bool) { return {}; }
ProcessMetrics EcoMonitor::SampleMetrics(double fps) {
    cachedMetrics_.actualFps = fps;
    return cachedMetrics_;
}
void EcoMonitor::TrimWorkingSet(bool) {}
} // namespace luminawall

#endif
