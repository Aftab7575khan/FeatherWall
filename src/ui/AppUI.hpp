#pragma once

#include "../core/Library.hpp"
#include "../engine/WallpaperEngine.hpp"

#ifdef _WIN32
#include "ThemeAndBrand.hpp"
#include "../core/WinUtils.hpp"
#include <d3d11.h>
#include <dxgi1_3.h>
#include <shellapi.h>
#include <future>
#include "../helpers/SubprocessHelpers.hpp"
#endif

#include <string>
#include <unordered_map>
#include <vector>

namespace luminawall {

class AppUI {
public:
    AppUI(AppConfig& cfg, WallpaperEngine& engine);
    ~AppUI();

    AppUI(const AppUI&) = delete;
    AppUI& operator=(const AppUI&) = delete;

    bool Initialize(bool startMinimized);
    int RunMessageLoop();
    void Shutdown();

    void ShowMainWindow();
    void HideToTray();

#ifdef _WIN32
    LRESULT HandleWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleTrayHostProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
#endif

private:
    enum class NavTab {
        Library = 0,
        Studio = 1,
        Displays = 2,
        Performance = 3,
        Settings = 4,
        Diagnostics = 5
    };

    void ImportPaths(const std::vector<std::string>& paths, bool activateFirst);
    void ApplyWallpaperById(const std::string& id);
    void RemoveWallpaperById(const std::string& id);
    void SaveAndPushConfig(bool reloadMedia = false);

#ifdef _WIN32
    bool CreateTrayHostWindow();
    void DestroyTrayIcon();
    void AddOrRestoreTrayIcon();
    void ShowTrayContextMenu();
    void RegisterGlobalHotkeys();
    void UnregisterGlobalHotkeys();

    bool OpenUiWindow();
    void CloseUiWindow();
    void RenderUiFrame();
    void ResizeUiSwapChain(int w, int h);
    float UiScale() const;
    void ApplyCurrentTheme();
    void StepSmoothScroll(const char* scrollRegionId, float scale);

    void DrawMainLayout();
    void DrawSidebar(const EngineStatusSnapshot& status, const ThemeColors& th);
    void DrawTransportBar(const EngineStatusSnapshot& status, const ThemeColors& th);
    void DrawLibraryPage(const EngineStatusSnapshot& status, const ThemeColors& th);
    bool DrawLibraryCard(WallpaperEntry& w, bool active, float width, float height, const ThemeColors& th);
    void DrawStudioPage(const EngineStatusSnapshot& status, const ThemeColors& th);
    void DrawDisplaysPage(const EngineStatusSnapshot& status, const ThemeColors& th);
    void DrawPerformancePage(const EngineStatusSnapshot& status, const ThemeColors& th);
    void DrawSettingsPage(const EngineStatusSnapshot& status, const ThemeColors& th);
    void DrawDiagnosticsPage(const EngineStatusSnapshot& status, const ThemeColors& th);

    void* GetOrLoadThumbnailTex(const WallpaperEntry& entry);
    void ClearThumbnailCache();

    HINSTANCE hInst_ = nullptr;
    HWND trayHostHwnd_ = nullptr;
    HWND uiHwnd_ = nullptr;
    HICON trayIcon_ = nullptr;
    HICON appIconBig_ = nullptr;
    UINT msgTaskbarCreated_ = 0;
    UINT msgShowSettings_ = 0;
    UINT msgExitApp_ = 0;
    bool trayAdded_ = false;
    bool wtsRegistered_ = false;
    bool hotkeysRegistered_ = false;
    bool quitting_ = false;

    ComPtr<IDXGISwapChain1> uiSwapChain_;
    ComPtr<ID3D11RenderTargetView> uiRtv_;
    int uiWidth_ = 1140;
    int uiHeight_ = 740;
    float uiDpiScale_ = 1.0f;
    bool imguiReady_ = false;
    bool uiDirty_ = true;
    bool fontRebuildPending_ = false;
    int uiFramesWarmup_ = 0;
    FontSet fonts_{};

    // Smooth inertial scrolling state per active scroll container
    float smoothScrollTarget_ = 0.0f;
    float smoothScrollCurrent_ = 0.0f;
    float lastAppliedScroll_ = 0.0f;
    std::string activeScrollId_;

    struct Thumbnail {
        ComPtr<ID3D11ShaderResourceView> texture;
        int lastFrame = 0;
    };
    struct PreviewResult {
        std::string id, path, bmp;
        MediaProbeInfo probe;
        bool success = false;
    };
    void CollectPreview();
    std::future<PreviewResult> preview_;
    std::string generatingId_;
    std::unordered_map<std::string, Thumbnail> thumbCache_;
    int loadsRemaining_ = 0;
    bool hidePending_ = false;
    bool themePending_ = false;
    bool savePending_ = false;
    bool filterDirty_ = true;
    std::vector<size_t> filtered_;
    std::string removeId_;
    std::string diagCopyNotice_;
#endif

    AppConfig& cfg_;
    WallpaperEngine& engine_;
    NavTab activeTab_ = NavTab::Library;
    LibFilter libFilter_ = LibFilter::All;
    char searchBuf_[128]{};
    std::string studioTargetId_;
};

} // namespace luminawall
