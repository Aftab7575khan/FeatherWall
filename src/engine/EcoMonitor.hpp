#pragma once

#include "../core/Config.hpp"
#include "../core/MonitorManager.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace luminawall {

struct ProcessMetrics {
    double privateBytesMb = 0.0;
    double workingSetMb = 0.0;
    double peakWorkingSetMb = 0.0;
    double cpuPercent = 0.0;
    double actualFps = 0.0;
    MemoryHealth health = MemoryHealth::Optimal;
    std::vector<float> ramHistoryMb;
};

struct EcoPauseDecision {
    bool shouldPause = false;
    std::string reason; // Empty if active, else e.g. "Fullscreen app", "Battery saver", "Desktop covered"
};

class EcoMonitor {
public:
    EcoMonitor();

    EcoPauseDecision EvaluatePauseRules(
        const AppConfig& cfg,
        const MonitorManager& monitors,
        bool sessionLocked);

    ProcessMetrics SampleMetrics(double actualFps);
    void TrimWorkingSet(bool aggressive = false);

private:
#ifdef _WIN32
    uint64_t lastWallTime100ns_ = 0;
    uint64_t lastProcTime100ns_ = 0;
    int cpuCount_ = 1;
#endif
    ProcessMetrics cachedMetrics_{};
};

} // namespace luminawall
