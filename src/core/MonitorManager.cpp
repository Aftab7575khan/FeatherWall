#include "MonitorManager.hpp"

#ifdef _WIN32
#include "WinUtils.hpp"
#include <shellscalingapi.h>

namespace luminawall {

namespace {

using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, MONITOR_DPI_TYPE, UINT*, UINT*);

GetDpiForMonitorFn ResolveGetDpiForMonitor() {
    static HMODULE shcore = LoadLibraryW(L"shcore.dll");
    static auto fn = shcore ? reinterpret_cast<GetDpiForMonitorFn>(
                                  reinterpret_cast<void*>(GetProcAddress(shcore, "GetDpiForMonitor")))
                            : nullptr;
    return fn;
}

struct EnumCtx {
    std::vector<MonitorInfo>* list = nullptr;
    int index = 1;
};

BOOL CALLBACK EnumMonitorsProc(HMONITOR hMon, HDC, LPRECT, LPARAM lParam) {
    auto* ctx = reinterpret_cast<EnumCtx*>(lParam);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) return TRUE;

    MonitorInfo info;
    info.deviceName = WideToUtf8(mi.szDevice);
    info.rect = {mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.bottom};
    info.workArea = {mi.rcWork.left, mi.rcWork.top, mi.rcWork.right, mi.rcWork.bottom};
    info.isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    info.hMonitor = hMon;

    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1) {
        info.refreshHz = static_cast<int>(dm.dmDisplayFrequency);
    }

    if (auto fn = ResolveGetDpiForMonitor()) {
        UINT dx = 96, dy = 96;
        if (SUCCEEDED(fn(hMon, MDT_EFFECTIVE_DPI, &dx, &dy)) && dx > 0) {
            info.dpi = static_cast<int>(dx);
        }
    }

    char label[128];
    std::snprintf(
        label,
        sizeof(label),
        "Display %d (%dx%d @ %dHz%s)",
        ctx->index++,
        info.rect.Width(),
        info.rect.Height(),
        info.refreshHz,
        info.isPrimary ? ", Primary" : "");
    info.friendlyLabel = label;

    ctx->list->push_back(std::move(info));
    return TRUE;
}

} // namespace

void MonitorManager::Refresh() {
    monitors_.clear();
    EnumCtx ctx{&monitors_, 1};
    EnumDisplayMonitors(nullptr, nullptr, EnumMonitorsProc, reinterpret_cast<LPARAM>(&ctx));

    virtualDesktop_.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    virtualDesktop_.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    virtualDesktop_.right = virtualDesktop_.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    virtualDesktop_.bottom = virtualDesktop_.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);

    if (monitors_.empty()) {
        MonitorInfo fallback;
        fallback.deviceName = "\\\\.\\DISPLAY1";
        fallback.friendlyLabel = "Display 1 (Primary)";
        fallback.rect = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        fallback.workArea = fallback.rect;
        fallback.isPrimary = true;
        monitors_.push_back(fallback);
        virtualDesktop_ = fallback.rect;
    }
}

const MonitorInfo* MonitorManager::PrimaryMonitor() const {
    for (const auto& m : monitors_) {
        if (m.isPrimary) return &m;
    }
    return monitors_.empty() ? nullptr : &monitors_.front();
}

const MonitorInfo* MonitorManager::FindByDeviceName(const std::string& deviceName) const {
    for (const auto& m : monitors_) {
        if (m.deviceName == deviceName) return &m;
    }
    return nullptr;
}

} // namespace luminawall

#else

namespace luminawall {
void MonitorManager::Refresh() {
    monitors_.clear();
    MonitorInfo m;
    m.deviceName = "\\\\.\\DISPLAY1";
    m.friendlyLabel = "Display 1 (1920x1080 @ 60Hz, Primary)";
    m.rect = {0, 0, 1920, 1080};
    m.workArea = m.rect;
    m.isPrimary = true;
    monitors_.push_back(m);
    virtualDesktop_ = m.rect;
}
const MonitorInfo* MonitorManager::PrimaryMonitor() const {
    return monitors_.empty() ? nullptr : &monitors_.front();
}
const MonitorInfo* MonitorManager::FindByDeviceName(const std::string& deviceName) const {
    for (const auto& m : monitors_) {
        if (m.deviceName == deviceName) return &m;
    }
    return nullptr;
}
} // namespace luminawall

#endif
