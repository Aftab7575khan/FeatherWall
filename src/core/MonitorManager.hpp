#pragma once

#include "LayoutMath.hpp"

#include <string>
#include <vector>

namespace luminawall {

struct MonitorInfo {
    std::string deviceName;     // e.g. \\.\DISPLAY1
    std::string friendlyLabel;  // e.g. Display 1 (Primary)
    RectI rect{};               // Virtual screen pixels
    RectI workArea{};
    int refreshHz = 60;
    int dpi = 96;
    bool isPrimary = false;
    void* hMonitor = nullptr;   // HMONITOR
};

class MonitorManager {
public:
    void Refresh();

    const std::vector<MonitorInfo>& Monitors() const { return monitors_; }
    const RectI& VirtualDesktop() const { return virtualDesktop_; }
    const MonitorInfo* PrimaryMonitor() const;
    const MonitorInfo* FindByDeviceName(const std::string& deviceName) const;

private:
    std::vector<MonitorInfo> monitors_;
    RectI virtualDesktop_{};
};

} // namespace luminawall
