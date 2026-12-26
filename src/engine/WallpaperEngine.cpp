#include "WallpaperEngine.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <unordered_map>

#ifdef _WIN32
#include <objbase.h>
#endif

namespace luminawall {

namespace {

#ifdef _WIN32
int64_t QueryQpcNow() {
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

int64_t QueryQpcFreq() {
    LARGE_INTEGER li{};
    QueryPerformanceFrequency(&li);
    return li.QuadPart;
}
#else
int64_t QueryQpcNow() {
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
int64_t QueryQpcFreq() { return 1000000; }
#endif

} // namespace

WallpaperEngine::~WallpaperEngine() {
    Stop();
}

bool WallpaperEngine::Start(const AppConfig& initialConfig) {
    if (running_.load()) return true;

    {
        std::lock_guard<std::mutex> lock(mu_);
        config_ = initialConfig;
        config_.ClampAll();
    }

    if (!renderer_.Initialize()) {
        return false;
    }

    monitorMgr_.Refresh();
    running_.store(true);
    reloadPending_.store(true);
    displaysDirty_.store(true);

    renderThread_ = std::thread(&WallpaperEngine::RenderThreadMain, this);
    return true;
}

void WallpaperEngine::Stop() {
    if (!running_.load()) return;
    running_.store(false);
    if (renderThread_.joinable()) {
        renderThread_.join();
    }
    for (auto& s : slots_) {
        if (s) s->Close(renderer_);
    }
    slots_.clear();
    slotWallpaperIds_.clear();
    renderTargets_.clear();

    bool restoreStatic = true;
    {
        std::lock_guard<std::mutex> lock(mu_);
        restoreStatic = config_.restoreStaticWallpaperOnExit;
    }
    desktopHost_.Shutdown(restoreStatic);
    renderer_.Shutdown();
    ShutdownMediaSubsystem();
}

void WallpaperEngine::ApplyConfig(const AppConfig& cfg, bool reloadMedia) {
    {
        std::lock_guard<std::mutex> lock(mu_);
        bool modeChanged = (cfg.multiMonitorMode != config_.multiMonitorMode) ||
                           (cfg.activeWallpaperId != config_.activeWallpaperId) ||
                           (cfg.decodePreference != config_.decodePreference) ||
                           (cfg.monitorBindings.size() != config_.monitorBindings.size());
        if (!modeChanged) {
            for (size_t i = 0; i < cfg.monitorBindings.size(); ++i) {
                if (cfg.monitorBindings[i].deviceName != config_.monitorBindings[i].deviceName ||
                    cfg.monitorBindings[i].wallpaperId != config_.monitorBindings[i].wallpaperId) {
                    modeChanged = true;
                    break;
                }
            }
        }
        bool resChanged = (cfg.resolutionPreset != config_.resolutionPreset) ||
                          (cfg.resolutionScalePct != config_.resolutionScalePct);
        config_ = cfg;
        config_.ClampAll();
        if (reloadMedia || modeChanged) {
            reloadPending_.store(true);
            displaysDirty_.store(true);
        } else {
            for (auto& rt : renderTargets_) {
                if (static_cast<size_t>(rt.sourceSlot) < slotWallpaperIds_.size()) {
                    if (const auto* wp = config_.FindWallpaper(slotWallpaperIds_[static_cast<size_t>(rt.sourceSlot)])) {
                        rt.fitMode = (config_.multiMonitorMode == MultiMonitorMode::SpanAll) ? FitMode::Span : wp->fitMode;
                        rt.adjustments = wp->adjustments;
                    }
                }
            }
            if (resChanged) {
                resolutionDirty_.store(true);
            }
            for (auto& s : slots_) {
                if (s) s->ForceRedrawNextStep();
            }
        }
    }
}

void WallpaperEngine::SetManualPaused(bool paused) {
    manualPaused_.store(paused);
    if (!paused) {
        int64_t now = QueryQpcNow();
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& s : slots_) {
            if (s) s->ResetClock(now);
        }
    }
}

void WallpaperEngine::ToggleManualPaused() {
    SetManualPaused(!manualPaused_.load());
}

void WallpaperEngine::SeekPrimary(double seconds) {
    seekTargetSec_.store(seconds);
    seekRequested_.store(true);
}

void WallpaperEngine::StepPlaylistNext(bool manualTrigger) {
    (void)manualTrigger;
    std::lock_guard<std::mutex> lock(mu_);
    AdvancePlaylistLocked(1);
}

void WallpaperEngine::StepPlaylistPrev() {
    std::lock_guard<std::mutex> lock(mu_);
    AdvancePlaylistLocked(-1);
}

void WallpaperEngine::RefreshDisplays() {
    displaysDirty_.store(true);
}

void WallpaperEngine::RequestTrimMemory(bool aggressive) {
    trimAggressive_.store(aggressive);
    trimRequested_.store(true);
}

void WallpaperEngine::TriggerReattachDesktop() {
    reattachRequested_.store(true);
}

bool WallpaperEngine::ConsumePendingActiveId(std::string& outNewActiveId) {
    std::lock_guard<std::mutex> lock(mu_);
    if (!hasPendingUiActiveId_) return false;
    outNewActiveId = pendingUiActiveId_;
    hasPendingUiActiveId_ = false;
    return true;
}

EngineStatusSnapshot WallpaperEngine::GetStatusSnapshot() {
    std::lock_guard<std::mutex> lock(mu_);
    EngineStatusSnapshot snap;
    snap.running = running_.load();
    snap.manuallyPaused = manualPaused_.load();
    snap.ecoPaused = ecoPaused_;
    snap.ecoPauseReason = ecoPauseReason_;
    snap.activeWallpaperId = config_.activeWallpaperId;
    snap.desktopLayoutName = desktopHost_.LayoutModeName();
    snap.gpuAdapterName = renderer_.AdapterName();
    snap.gpuDedicatedVramMb = renderer_.DedicatedVramMB();
    snap.directCompositionActive = renderer_.IsDirectCompositionActive();
    if (!renderTargets_.empty()) {
        snap.activeRenderWidth = renderTargets_.front().renderWidth;
        snap.activeRenderHeight = renderTargets_.front().renderHeight;
    }
    snap.primaryMedia = lastPrimaryTelemetry_;
    snap.metrics = lastMetrics_;
    snap.monitors = monitorMgr_.Monitors();
    return snap;
}

void WallpaperEngine::AdvancePlaylistLocked(int dir) {
    if (config_.library.empty()) return;
    if (config_.library.size() == 1) {
        config_.activeWallpaperId = config_.library.front().id;
        reloadPending_.store(true);
        return;
    }

    size_t curIdx = 0;
    for (size_t i = 0; i < config_.library.size(); ++i) {
        if (config_.library[i].id == config_.activeWallpaperId) {
            curIdx = i;
            break;
        }
    }

    size_t nextIdx = curIdx;
    if (config_.playlistShuffle && dir > 0) {
        nextIdx = static_cast<size_t>(std::rand()) % config_.library.size();
        if (nextIdx == curIdx) nextIdx = (curIdx + 1) % config_.library.size();
    } else if (dir >= 0) {
        nextIdx = (curIdx + 1) % config_.library.size();
    } else {
        nextIdx = (curIdx + config_.library.size() - 1) % config_.library.size();
    }

    config_.activeWallpaperId = config_.library[nextIdx].id;
    pendingUiActiveId_ = config_.activeWallpaperId;
    hasPendingUiActiveId_ = true;
    playlistSwitchQpc_ = QueryQpcNow();
    reloadPending_.store(true);
}

void WallpaperEngine::ResyncResolutionLocked() {
    for (auto& rt : renderTargets_) {
        ComputeScaledRenderSize(
            rt.screenRect.Width(),
            rt.screenRect.Height(),
            config_.resolutionPreset,
            config_.resolutionScalePct,
            rt.renderWidth,
            rt.renderHeight);
    }
    renderer_.SyncSwapChains(renderTargets_);
    for (auto& s : slots_) {
        if (s) s->ForceRedrawNextStep();
    }
    if (config_.ecoTrimMemory) {
        renderer_.TrimGpuCaches();
        eco_.TrimWorkingSet(false);
    }
}

void WallpaperEngine::RebuildSlotsAndTargetsLocked() {
    monitorMgr_.Refresh();
    const auto& monitors = monitorMgr_.Monitors();
    const RectI virtualRect = monitorMgr_.VirtualDesktop();

    std::vector<RectI> hostRects;
    std::vector<std::string> hostDevs;
    std::vector<std::string> targetWallpaperIds;

    if (config_.multiMonitorMode == MultiMonitorMode::PrimaryOnly) {
        if (const MonitorInfo* pm = monitorMgr_.PrimaryMonitor()) {
            hostRects.push_back(pm->rect);
            hostDevs.push_back(pm->deviceName);
            targetWallpaperIds.push_back(config_.activeWallpaperId);
        }
    } else {
        for (const auto& mon : monitors) {
            hostRects.push_back(mon.rect);
            hostDevs.push_back(mon.deviceName);
            std::string wpId = config_.activeWallpaperId;
            if (config_.multiMonitorMode == MultiMonitorMode::PerMonitor) {
                for (const auto& b : config_.monitorBindings) {
                    if (b.deviceName == mon.deviceName && !b.wallpaperId.empty()) {
                        wpId = b.wallpaperId;
                        break;
                    }
                }
            }
            targetWallpaperIds.push_back(wpId);
        }
    }

    bool useNoRedir = renderer_.IsDirectCompositionActive();
    desktopHost_.SyncWindows(hostRects, hostDevs, useNoRedir);
    const auto& hostWindows = desktopHost_.Windows();

    std::unordered_map<std::string, int> wpToSlot;
    std::vector<std::string> uniqueWpIds;
    std::vector<int> targetSlots;

    for (const auto& wpId : targetWallpaperIds) {
        if (wpId.empty() || !config_.FindWallpaper(wpId)) {
            targetSlots.push_back(-1);
            continue;
        }
        auto it = wpToSlot.find(wpId);
        if (it == wpToSlot.end()) {
            int newSlot = static_cast<int>(uniqueWpIds.size());
            wpToSlot[wpId] = newSlot;
            uniqueWpIds.push_back(wpId);
            targetSlots.push_back(newSlot);
        } else {
            targetSlots.push_back(it->second);
        }
    }

    for (auto& s : slots_) {
        if (s) s->Close(renderer_);
    }
    slots_.clear();
    slotWallpaperIds_.clear();

    slots_.reserve(uniqueWpIds.size());
    for (size_t i = 0; i < uniqueWpIds.size(); ++i) {
        slots_.push_back(std::make_unique<MediaSourceSlot>());
    }
    slotWallpaperIds_ = uniqueWpIds;

    for (size_t i = 0; i < uniqueWpIds.size(); ++i) {
        if (const auto* wp = config_.FindWallpaper(uniqueWpIds[i])) {
            slots_[i]->Open(
                static_cast<int>(i),
                renderer_,
                *wp,
                config_.decodePreference,
                config_.unloadAudioWhenMuted);
        }
    }

    renderTargets_.clear();
    for (size_t i = 0; i < hostWindows.size() && i < targetSlots.size(); ++i) {
        RenderTargetConfig rt;
        rt.deviceName = hostWindows[i].deviceName;
        rt.screenRect = hostWindows[i].screenRect;
        rt.virtualDesktop = virtualRect;
        ComputeScaledRenderSize(
            rt.screenRect.Width(),
            rt.screenRect.Height(),
            config_.resolutionPreset,
            config_.resolutionScalePct,
            rt.renderWidth,
            rt.renderHeight);
        rt.hwnd = hostWindows[i].hwnd;
        rt.sourceSlot = targetSlots[i];
        if (rt.sourceSlot >= 0 && static_cast<size_t>(rt.sourceSlot) < slotWallpaperIds_.size()) {
            if (const auto* wp = config_.FindWallpaper(slotWallpaperIds_[static_cast<size_t>(rt.sourceSlot)])) {
                rt.fitMode = (config_.multiMonitorMode == MultiMonitorMode::SpanAll) ? FitMode::Span : wp->fitMode;
                rt.adjustments = wp->adjustments;
            }
        }
        renderTargets_.push_back(std::move(rt));
    }

    renderer_.SyncSwapChains(renderTargets_);

    if (!slots_.empty() && slots_.front()) {
        lastPrimaryTelemetry_ = slots_.front()->Telemetry();
    } else {
        lastPrimaryTelemetry_ = MediaTelemetry{};
    }
    playlistSwitchQpc_ = QueryQpcNow();

    if (config_.ecoTrimMemory) {
        renderer_.TrimGpuCaches();
        eco_.TrimWorkingSet(false);
    }
}

void WallpaperEngine::RenderThreadMain() {
#ifdef _WIN32
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HANDLE hiResTimer = CreateWaitableTimerExW(
        nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!hiResTimer) {
        hiResTimer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    }

    desktopHost_.Initialize(renderer_.IsDirectCompositionActive());
#endif

    const int64_t qpcFreq = QueryQpcFreq();
    int64_t lastEcoEvalQpc = 0;
    int64_t lastMetricsQpc = 0;
    int64_t lastZOrderQpc = 0;
    int64_t fpsWindowStartQpc = QueryQpcNow();
    int framesInWindow = 0;
    bool prevEffectivePause = false;

    while (running_.load()) {
#ifdef _WIN32
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
#endif

        int64_t now = QueryQpcNow();

        if (reattachRequested_.exchange(false)) {
            desktopHost_.Initialize(renderer_.IsDirectCompositionActive());
            displaysDirty_.store(true);
            reloadPending_.store(true);
        }

        if (trimRequested_.exchange(false)) {
            renderer_.TrimGpuCaches();
            eco_.TrimWorkingSet(trimAggressive_.load());
        }

        if (reloadPending_.exchange(false) || displaysDirty_.exchange(false)) {
            resolutionDirty_.store(false);
            std::lock_guard<std::mutex> lock(mu_);
            RebuildSlotsAndTargetsLocked();
        } else if (resolutionDirty_.exchange(false)) {
            std::lock_guard<std::mutex> lock(mu_);
            ResyncResolutionLocked();
        }

        if (seekRequested_.exchange(false)) {
            std::lock_guard<std::mutex> lock(mu_);
            if (!slots_.empty() && slots_.front()) {
                slots_.front()->Seek(seekTargetSec_.load());
            }
        }

        // Check Z-order & Explorer health every ~2.0s
        if (now - lastZOrderQpc > qpcFreq * 2) {
            lastZOrderQpc = now;
            if (desktopHost_.CheckExplorerAliveAndRecover(renderer_.IsDirectCompositionActive())) {
                std::lock_guard<std::mutex> lock(mu_);
                RebuildSlotsAndTargetsLocked();
            }
        }

        // Evaluate eco pause rules every ~600ms
        if (now - lastEcoEvalQpc > (qpcFreq * 60) / 100) {
            lastEcoEvalQpc = now;
            AppConfig cfgCopy;
            {
                std::lock_guard<std::mutex> lock(mu_);
                cfgCopy = config_;
            }
            EcoPauseDecision dec = eco_.EvaluatePauseRules(cfgCopy, monitorMgr_, sessionLocked_.load());
            std::lock_guard<std::mutex> lock(mu_);
            ecoPaused_ = dec.shouldPause;
            ecoPauseReason_ = dec.reason;
        }

        bool anyPresented = false;
        int targetFpsCap = 30;
        bool playlistShouldAdvance = false;

        {
            std::lock_guard<std::mutex> lock(mu_);
            bool effectivePause = manualPaused_.load() || ecoPaused_;
            if (prevEffectivePause && !effectivePause) {
                for (auto& s : slots_) {
                    if (s) s->ResetClock(now);
                }
            }
            if (!prevEffectivePause && effectivePause && config_.ecoTrimMemory) {
                renderer_.TrimGpuCaches();
                eco_.TrimWorkingSet(false);
            }
            prevEffectivePause = effectivePause;

            targetFpsCap = config_.fpsLimit;

            for (size_t i = 0; i < slots_.size(); ++i) {
                if (!slots_[i]) continue;
                const WallpaperEntry* wp = config_.FindWallpaper(slotWallpaperIds_[i]);
                if (!wp) continue;

                WallpaperEntry effectiveEntry = *wp;
                if (config_.playlistEnabled && config_.library.size() > 1 && config_.playlistIntervalSec == 0) {
                    effectiveEntry.loop = false;
                }

                bool slotNeedsPresent = false;
                slots_[i]->Step(
                    renderer_,
                    effectivePause,
                    config_.fpsLimit,
                    effectiveEntry,
                    config_.unloadAudioWhenMuted,
                    now,
                    qpcFreq,
                    slotNeedsPresent);

                if (slotNeedsPresent) {
                    anyPresented = true;
                }
                if (i == 0) {
                    lastPrimaryTelemetry_ = slots_[0]->Telemetry();
                    if (config_.playlistEnabled && config_.library.size() > 1) {
                        if (config_.playlistIntervalSec == 0 && lastPrimaryTelemetry_.ended) {
                            playlistShouldAdvance = true;
                        } else if (config_.playlistIntervalSec > 0) {
                            double sinceSwitch = static_cast<double>(now - playlistSwitchQpc_) /
                                                 static_cast<double>(std::max<int64_t>(1, qpcFreq));
                            if (sinceSwitch >= static_cast<double>(config_.playlistIntervalSec)) {
                                playlistShouldAdvance = true;
                            }
                        }
                    }
                }
            }

            if (anyPresented && !renderTargets_.empty()) {
                renderer_.RenderTargets(renderTargets_);
                ++framesInWindow;
            }

            if (playlistShouldAdvance) {
                AdvancePlaylistLocked(1);
            }
        }

        // Update FPS and RAM/CPU metrics every 500ms
        if (now - lastMetricsQpc >= qpcFreq / 2) {
            double winSec = static_cast<double>(now - fpsWindowStartQpc) / static_cast<double>(std::max<int64_t>(1, qpcFreq));
            double fps = (winSec > 0.05) ? (static_cast<double>(framesInWindow) / winSec) : 0.0;
            framesInWindow = 0;
            fpsWindowStartQpc = now;
            lastMetricsQpc = now;

            ProcessMetrics pm = eco_.SampleMetrics(fps);
            std::lock_guard<std::mutex> lock(mu_);
            measuredFps_ = fps;
            lastMetrics_ = std::move(pm);
        }

        // Sleep precisely according to state (paused/static -> long quiet sleep, playing -> frame-paced)
        int sleepMs = 16;
        {
            std::lock_guard<std::mutex> lock(mu_);
            bool effectivePause = manualPaused_.load() || ecoPaused_;
            if (effectivePause || slots_.empty() || !lastPrimaryTelemetry_.isVideo) {
                sleepMs = 160;
            } else {
                double cap = (targetFpsCap > 0) ? static_cast<double>(targetFpsCap)
                                                : std::max(30.0, lastPrimaryTelemetry_.sourceFps);
                sleepMs = std::clamp(static_cast<int>(900.0 / cap), 4, 50);
            }
        }

#ifdef _WIN32
        if (hiResTimer) {
            LARGE_INTEGER due{};
            due.QuadPart = -static_cast<LONGLONG>(sleepMs) * 10000LL;
            SetWaitableTimer(hiResTimer, &due, 0, nullptr, nullptr, FALSE);
            MsgWaitForMultipleObjects(1, &hiResTimer, FALSE, static_cast<DWORD>(sleepMs + 5), QS_ALLINPUT);
        } else {
            Sleep(static_cast<DWORD>(sleepMs));
        }
#else
        std::this_thread::sleep_for(std::chrono::milliseconds(sleepMs));
#endif
    }

#ifdef _WIN32
    if (hiResTimer) CloseHandle(hiResTimer);
    CoUninitialize();
#endif
}

} // namespace luminawall
