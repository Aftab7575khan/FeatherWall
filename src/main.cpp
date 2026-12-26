#include "core/Config.hpp"
#include "core/DesktopHost.hpp"
#include "core/MonitorManager.hpp"
#include "engine/D3D11Renderer.hpp"
#include "engine/WallpaperEngine.hpp"
#include "helpers/SubprocessHelpers.hpp"
#include "installer/InstallerWizard.hpp"
#include "ui/AppUI.hpp"

#ifdef _WIN32
#include "core/WinUtils.hpp"
#include <objbase.h>
#include <shellapi.h>

#include <cstdio>
#include <string>
#include <vector>

namespace {

std::vector<std::string> GetUtf8Args() {
    std::vector<std::string> args;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        for (int i = 0; i < argc; ++i) {
            args.push_back(luminawall::WideToUtf8(argv[i]));
        }
        LocalFree(argv);
    }
    return args;
}

int RunDiagnosticsCli() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    luminawall::MonitorManager mm;
    mm.Refresh();

    luminawall::D3D11Renderer renderer;
    bool dxOk = renderer.Initialize();

    luminawall::DesktopHost host;
    bool hostOk = host.Initialize(renderer.IsDirectCompositionActive());

    std::printf("FeatherWall Diagnostics\n");
    std::printf("  Desktop Layout : %s (Init=%s)\n", host.LayoutModeName(), hostOk ? "OK" : "FAIL");
    std::printf("  Direct3D 11    : %s\n", dxOk ? "OK" : "FAIL");
    std::printf("  GPU Adapter    : %s (%.0f MB VRAM)\n", renderer.AdapterName().c_str(), renderer.DedicatedVramMB());
    std::printf("  DirectComp     : %s\n", renderer.IsDirectCompositionActive() ? "Active" : "Fallback");
    std::printf("  Monitors (%zu):\n", mm.Monitors().size());
    for (const auto& m : mm.Monitors()) {
        std::printf("    - %s [%s] @ (%d,%d)\n", m.friendlyLabel.c_str(), m.deviceName.c_str(), m.rect.left, m.rect.top);
    }

    host.Shutdown(false);
    renderer.Shutdown();
    CoUninitialize();
    return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    using namespace luminawall;

    CliOptions opts = ParseCommandLineArgs(GetUtf8Args());

    // Short-lived out-of-process helper modes (keeps shell extensions/codecs out of resident RAM)
    if (opts.pickFiles) return ExecutePickerSubprocess(false);
    if (opts.pickFolder) return ExecutePickerSubprocess(true);
    if (opts.makeThumb) return ExecuteThumbSubprocess(opts.thumbInput, opts.thumbOutput);
    if (opts.runDiagnostics) return RunDiagnosticsCli();

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    AppConfig cfg;
    LoadConfigFile(GetConfigFilePathUtf8(), cfg);

    if (opts.uninstallApp) {
        int rc = RunUninstallWizard(cfg.darkMode);
        CoUninitialize();
        return rc;
    }

    const bool shouldShowSetup =
        opts.installWizard ||
        (!opts.portableMode &&
         !opts.installedLaunch &&
         !opts.startMinimized &&
         !opts.exitExisting &&
         opts.applyPath.empty() &&
         !IsRunningFromInstallDir());

    if (shouldShowSetup) {
        WizardOutcome outcome = RunInstallSetupWizard(cfg.darkMode);
        if (outcome != WizardOutcome::RunPortable) {
            CoUninitialize();
            return 0;
        }
        LoadConfigFile(GetConfigFilePathUtf8(), cfg);
    }

    HANDLE singleInstanceMutex = CreateMutexW(nullptr, FALSE, L"Local\\FeatherWallSingleInstanceMutex");
    if (singleInstanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"FeatherWallTrayHostWnd", L"FeatherWallTrayHost");
        if (existing) {
            UINT msg = opts.exitExisting
                ? RegisterWindowMessageW(L"FeatherWall_Exit")
                : RegisterWindowMessageW(L"FeatherWall_ShowSettings");
            PostMessageW(existing, msg, 0, 0);
        }
        CloseHandle(singleInstanceMutex);
        CoUninitialize();
        return 0;
    }
    if (opts.exitExisting) {
        if (singleInstanceMutex) CloseHandle(singleInstanceMutex);
        CoUninitialize();
        return 0;
    }

    cfg.runAtStartup = IsRunAtStartupEnabled();

    if (!opts.applyPath.empty() && DetectMediaKindFromExtension(opts.applyPath) != MediaKind::Unknown) {
        if (auto* existing = cfg.FindWallpaperByPath(opts.applyPath)) {
            cfg.activeWallpaperId = existing->id;
        } else {
            WallpaperEntry entry;
            entry.id = MakeStableIdFromPath(opts.applyPath);
            entry.name = ExtractFilenameStem(opts.applyPath);
            entry.path = opts.applyPath;
            entry.thumbPath = GetThumbCacheDirUtf8() + "\\" + entry.id + ".bmp";
            entry.kind = DetectMediaKindFromExtension(opts.applyPath);
            cfg.activeWallpaperId = entry.id;
            cfg.library.push_back(std::move(entry));
        }
        SaveConfigFile(GetConfigFilePathUtf8(), cfg);
    }

    WallpaperEngine engine;
    if (!engine.Start(cfg)) {
        MessageBoxW(
            nullptr,
            L"FeatherWall could not initialize Direct3D 11 on this system.",
            L"FeatherWall",
            MB_OK | MB_ICONERROR);
        CoUninitialize();
        if (singleInstanceMutex) CloseHandle(singleInstanceMutex);
        return 1;
    }

    bool startMinimized = opts.startMinimized || (cfg.startMinimized && !opts.openSettings);
    AppUI ui(cfg, engine);
    if (!ui.Initialize(startMinimized)) {
        MessageBoxW(
            nullptr,
            L"FeatherWall could not initialize the user interface window or DirectX shader backend.",
            L"FeatherWall",
            MB_OK | MB_ICONERROR);
        engine.Stop();
        CoUninitialize();
        if (singleInstanceMutex) CloseHandle(singleInstanceMutex);
        return 1;
    }

    int rc = ui.RunMessageLoop();

    ui.Shutdown();
    engine.Stop();
    SaveConfigFile(GetConfigFilePathUtf8(), cfg);

    CoUninitialize();
    if (singleInstanceMutex) CloseHandle(singleInstanceMutex);
    return rc;
}

#else

int main() {
    return 0;
}

#endif
