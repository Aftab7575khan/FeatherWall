#pragma once

#include "../core/Config.hpp"
#include "../core/DesktopHost.hpp"
#include "../core/MonitorManager.hpp"
#include "D3D11Renderer.hpp"
#include "EcoMonitor.hpp"
#include "MediaPipeline.hpp"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace luminawall {

struct EngineStatusSnapshot {
    bool running = false;
    bool manuallyPaused = false;
    bool ecoPaused = false;
    std::string ecoPauseReason;
    std::string activeWallpaperId;
    std::string desktopLayoutName;
    std::string gpuAdapterName;
    double gpuDedicatedVramMb = 0.0;
    bool directCompositionActive = false;
    int activeRenderWidth = 0;
    int activeRenderHeight = 0;
    MediaTelemetry primaryMedia{};
    ProcessMetrics metrics{};
    std::vector<MonitorInfo> monitors;
};

class WallpaperEngine {
public:
    WallpaperEngine() = default;
    ~WallpaperEngine();

    WallpaperEngine(const WallpaperEngine&) = delete;
    WallpaperEngine& operator=(const WallpaperEngine&) = delete;

    bool Start(const AppConfig& initialConfig);
    void Stop();

    void ApplyConfig(const AppConfig& cfg, bool reloadMedia = false);
    void SetManualPaused(bool paused);
    void ToggleManualPaused();
    bool IsManuallyPaused() const { return manualPaused_.load(); }

    void SeekPrimary(double seconds);
    void StepPlaylistNext(bool manualTrigger = true);
    void StepPlaylistPrev();
    void RefreshDisplays();
    void SetSessionLocked(bool locked) { sessionLocked_.store(locked); }
    void RequestTrimMemory(bool aggressive = false);
    void TriggerReattachDesktop();

    D3D11Renderer& Renderer() { return renderer_; }
    EngineStatusSnapshot GetStatusSnapshot();

    // Consumes pending UI config sync when engine auto-advances playlist
    bool ConsumePendingActiveId(std::string& outNewActiveId);

private:
    void RenderThreadMain();
    void RebuildSlotsAndTargetsLocked();
    void ResyncResolutionLocked();
    void AdvancePlaylistLocked(int dir);

    DesktopHost desktopHost_;
    MonitorManager monitorMgr_;
    D3D11Renderer renderer_;
    EcoMonitor eco_;

    mutable std::mutex mu_;
    AppConfig config_;
    std::vector<std::unique_ptr<MediaSourceSlot>> slots_;
    std::vector<std::string> slotWallpaperIds_;
    std::vector<RenderTargetConfig> renderTargets_;

    std::atomic<bool> running_{false};
    std::atomic<bool> manualPaused_{false};
    std::atomic<bool> sessionLocked_{false};
    std::atomic<bool> reloadPending_{false};
    std::atomic<bool> displaysDirty_{false};
    std::atomic<bool> resolutionDirty_{false};
    std::atomic<bool> reattachRequested_{false};
    std::atomic<bool> trimRequested_{false};
    std::atomic<bool> trimAggressive_{false};
    std::atomic<bool> seekRequested_{false};
    std::atomic<double> seekTargetSec_{0.0};

    bool ecoPaused_ = false;
    std::string ecoPauseReason_;
    double measuredFps_ = 0.0;
    ProcessMetrics lastMetrics_{};
    MediaTelemetry lastPrimaryTelemetry_{};

    std::string pendingUiActiveId_;
    bool hasPendingUiActiveId_ = false;
    int64_t playlistSwitchQpc_ = 0;

    std::thread renderThread_;
};

} // namespace luminawall
