#include "InstallerWizard.hpp"

#ifdef _WIN32
#include "../core/WinUtils.hpp"
#include "../helpers/SubprocessHelpers.hpp"
#include "WizardView.hpp"

#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"

#include <d3d11.h>
#include <dxgi1_3.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace luminawall {

namespace {

struct WizardState : WizardForm {
    bool done = false;
    bool removeOnExit = false;
    WizardOutcome outcome = WizardOutcome::ExitProcess;
    std::wstring installedExe;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain1> swapChain;
    ComPtr<ID3D11RenderTargetView> rtv;
    HWND hwnd = nullptr;
    float dpiScale = 1.0f;
    FontSet fonts{};
    bool dirty = true;
    bool rebuildFonts = false;
};

WizardState* g_wiz = nullptr;

LRESULT CALLBACK WizardWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) return true;
    switch (msg) {
        case WM_DPICHANGED:
            if (g_wiz) {
                g_wiz->dpiScale = HIWORD(wParam) / 96.f;
                const RECT& suggested = *reinterpret_cast<const RECT*>(lParam);
                MONITORINFO monitor{sizeof(MONITORINFO)};
                if (!GetMonitorInfoW(MonitorFromRect(&suggested, MONITOR_DEFAULTTONEAREST), &monitor))
                    monitor.rcWork = suggested;
                const RECT& work = monitor.rcWork;
                LONG w = std::min(suggested.right - suggested.left, work.right - work.left);
                LONG h = std::min(suggested.bottom - suggested.top, work.bottom - work.top);
                SetWindowPos(hwnd, nullptr, std::clamp(suggested.left, work.left, work.right - w),
                             std::clamp(suggested.top, work.top, work.bottom - h), w, h,
                             SWP_NOZORDER | SWP_NOACTIVATE);
                g_wiz->rebuildFonts = g_wiz->dirty = true;
            }
            return 0;
        case WM_SIZE:
            if (g_wiz && g_wiz->swapChain && wParam != SIZE_MINIMIZED) {
                UINT w = LOWORD(lParam), h = HIWORD(lParam);
                if (w > 0 && h > 0) {
                    g_wiz->context->OMSetRenderTargets(0, nullptr, nullptr);
                    g_wiz->rtv.Reset();
                    g_wiz->swapChain->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0);
                    ComPtr<ID3D11Texture2D> bb;
                    if (SUCCEEDED(g_wiz->swapChain->GetBuffer(0, IID_PPV_ARGS(bb.Put())))) {
                        g_wiz->device->CreateRenderTargetView(bb.Get(), nullptr, g_wiz->rtv.Put());
                    }
                    g_wiz->dirty = true;
                }
            }
            return 0;
        case WM_MOUSEWHEEL:
        case WM_KEYUP:
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_KEYDOWN:
        case WM_CHAR:
            if (g_wiz) g_wiz->dirty = true;
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        case WM_CLOSE:
            if (g_wiz) {
                g_wiz->outcome = WizardOutcome::ExitProcess;
                g_wiz->done = true;
            }
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

void StopRunningFeatherWallInstance() {
    HWND existing = FindWindowW(L"FeatherWallTrayHostWnd", L"FeatherWallTrayHost");
    if (existing) {
        UINT exitMsg = RegisterWindowMessageW(L"FeatherWall_Exit");
        PostMessageW(existing, exitMsg, 0, 0);
        for (int i = 0; i < 20; ++i) {
            Sleep(100);
            if (!FindWindowW(L"FeatherWallTrayHostWnd", L"FeatherWallTrayHost")) break;
        }
    }
}

// Explorer can retain a previous build's icon when an EXE or shortcut is
// replaced in place. Notify only the affected paths, preserving other caches.
void RefreshShellIcon(const std::wstring& path) {
    if (!path.empty() && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
        SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, path.c_str(), nullptr);
    }
}

bool PerformInstall(WizardState& st) {
    st.errorMessage.clear();
    std::wstring targetDir = NormalizePathW(Utf8ToWide(st.installDirUtf8));
    if (targetDir.empty() || targetDir.find_first_not_of(L" \t") == std::wstring::npos) {
        st.errorMessage = "Please select a valid installation folder.";
        return false;
    }

    if (targetDir.size() + std::wcslen(L"\\.featherwall_installed") >= MAX_PATH) {
        st.errorMessage = "The installation path is too long. Choose a shorter folder name.";
        return false;
    }
    EnsureDirectoryTreeW(targetDir);
    const DWORD attributes = GetFileAttributesW(targetDir.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        st.errorMessage = "Could not create installation folder. Try another location.";
        return false;
    }

    StopRunningFeatherWallInstance();
    std::wstring srcExe = GetExePathW();
    std::wstring dstExe = targetDir + L"\\FeatherWall.exe";
    if (!EqualsIgnoreCaseW(srcExe, dstExe)) {
        if (!CopyFileW(srcExe.c_str(), dstExe.c_str(), FALSE)) {
            st.errorMessage = "Failed to copy FeatherWall.exe into the target folder (is it currently running?).";
            return false;
        }
    }

    // Create marker file so installed copy starts app directly instead of setup wizard
    std::wstring marker = targetDir + L"\\.featherwall_installed";
    HANDLE hMark = CreateFileW(marker.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_HIDDEN, nullptr);
    if (hMark == INVALID_HANDLE_VALUE) {
        st.errorMessage = "Could not mark the installation folder. Check its permissions and try again.";
        return false;
    } else {
        const char* tag = "FeatherWall Installed\n";
        DWORD written = 0;
        WriteFile(hMark, tag, static_cast<DWORD>(std::strlen(tag)), &written, nullptr);
        CloseHandle(hMark);
    }

    if (st.createDesktopShortcut) {
        CreateShellShortcutW(
            dstExe, L"--installed", GetDesktopShortcutPathW(), L"FeatherWall Live Wallpaper");
    }
    if (st.createStartMenuShortcut) {
        CreateShellShortcutW(
            dstExe, L"--installed", GetStartMenuShortcutPathW(), L"FeatherWall Live Wallpaper");
    }
    SetRunAtStartup(st.runAtStartup, dstExe);
    if (!RegisterUninstallEntryW(targetDir, dstExe)) {
        st.errorMessage = "Windows could not register FeatherWall in Installed Apps. Please retry setup.";
        return false;
    }

    RefreshShellIcon(dstExe);
    RefreshShellIcon(GetDesktopShortcutPathW());
    RefreshShellIcon(GetStartMenuShortcutPathW());
    st.installedOk = true;
    st.installedExe = dstExe;
    st.statusMessage = "FeatherWall has been installed successfully!";
    return true;
}

bool LaunchInstalledExe(const std::wstring& exePath, const wchar_t* args) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + exePath + L"\" " + (args ? args : L"");
    if (CreateProcessW(exePath.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }
    return false;
}

// Do not recursively delete an install or data directory. A user can select
// a shared folder, and the portable fallback for settings is simply "data".
void RemoveSavedData() {
    const auto data = GetAppDataDirW();
    const auto cache = GetLocalCacheDirW();
    const auto thumbs = cache + L"\\thumbs";
    DeleteFileW((data + L"\\config.json").c_str());
    DeleteFileW((data + L"\\config.json.tmp").c_str());
    WIN32_FIND_DATAW file{};
    HANDLE files = FindFirstFileW((thumbs + L"\\wp_????????????????.bmp").c_str(), &file);
    if (files != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring name = file.cFileName;
            if (name.size() == 23 && name.find_first_not_of(L"0123456789abcdef", 3) == 19 &&
                !(file.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
                DeleteFileW((thumbs + L"\\" + name).c_str());
            }
        } while (FindNextFileW(files, &file));
        FindClose(files);
    }
    RemoveDirectoryW(thumbs.c_str());
    RemoveDirectoryW(cache.c_str());
    RemoveDirectoryW(data.c_str());
}

bool PerformUninstall(WizardState& st) {
    const auto registered = GetRegisteredInstallLocationW();
    const auto dir = !registered.empty() ? registered :
        (IsRunningFromInstallDir() ? GetExeDirW() : GetDefaultInstallDirW());
    const auto exe = dir + L"\\FeatherWall.exe";
    const auto marker = dir + L"\\.featherwall_installed";
    if (registered.empty() && GetFileAttributesW(marker.c_str()) == INVALID_FILE_ATTRIBUTES) {
        st.errorMessage = "No FeatherWall installation was found.";
        return false;
    }

    StopRunningFeatherWallInstance();
    const bool self = EqualsIgnoreCaseW(GetExePathW(), exe);
    if (!self && !DeleteFileW(exe.c_str())) {
        const DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) {
            st.errorMessage = "Could not remove FeatherWall.exe. Close the app and try again.";
            return false;
        }
    }
    SetRunAtStartup(false);
    UnregisterUninstallEntryW();
    DeleteFileW(GetDesktopShortcutPathW().c_str());
    DeleteFileW(GetStartMenuShortcutPathW().c_str());
    if (st.removeUserData) RemoveSavedData();
    DeleteFileW(marker.c_str());
    if (!self) RemoveDirectoryW(dir.c_str());
    else st.removeOnExit = true;

    st.installedOk = true;
    st.statusMessage = self ? "Close setup to finish uninstalling FeatherWall." : "FeatherWall has been uninstalled.";
    return true;
}

// The running executable remains locked while the completion page is open.
// Pass its exact path as data, never as part of the command string.
bool ScheduleSelfRemoval() {
    wchar_t system[MAX_PATH]{};
    const UINT n = GetSystemDirectoryW(system, MAX_PATH);
    if (!n || n >= MAX_PATH) return false;
    const std::wstring shell = std::wstring(system) + L"\\cmd.exe";
    const auto exe = GetExePathW();
    if (exe.empty()) return false;
    if (!SetEnvironmentVariableW(L"FeatherWallSetupExe", exe.c_str()) ||
        !SetEnvironmentVariableW(L"FeatherWallSetupDir", GetExeDirW().c_str())) return false;
    // Wait briefly for the process to release its executable before deletion.
    std::wstring cmd = LR"(cmd.exe /D /V:OFF /C ping.exe -n 2 127.0.0.1 >nul )"
                       LR"(& del /Q "%FeatherWallSetupExe%" & rd "%FeatherWallSetupDir%")";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(shell.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, system, &si, &pi)) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

void HandleWizardAction(WizardState& st, WizardAction action, float scale) {
    switch (action) {
        case WizardAction::Theme: {
            st.darkMode = !st.darkMode;
            ApplyModernTheme(st.darkMode, 0.22f, 0.58f, 0.98f, scale);
            BOOL dark = st.darkMode ? TRUE : FALSE;
            DwmSetWindowAttribute(st.hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
            return;
        }
        case WizardAction::Browse: {
            std::string folder = PickFolderOutOfProcess();
            if (folder.empty()) return;
            folder += "\\FeatherWall";
            if (folder.size() >= sizeof(st.installDirUtf8)) {
                st.errorMessage = "Choose a shorter folder path.";
                break;
            }
            st.errorMessage.clear();
            std::snprintf(st.installDirUtf8, sizeof(st.installDirUtf8), "%s", folder.c_str());
            return;
        }
        case WizardAction::Install:
            PerformInstall(st);
            break;
        case WizardAction::Launch:
            // Editing the proposed update location must not redirect Launch app.
            if (LaunchInstalledExe(st.installedExe, L"--installed")) st.done = true;
            else st.errorMessage = st.installedOk ? "Could not open FeatherWall. Try again or close setup."
                                                  : "Could not open the installed app. Try reinstalling FeatherWall.";
            break;
        case WizardAction::Portable:
            st.outcome = WizardOutcome::RunPortable;
            st.done = true;
            break;
        case WizardAction::ShowUninstall:
            st.isUninstall = true;
            st.errorMessage.clear();
            SetWindowTextW(st.hwnd, L"FeatherWall Uninstall");
            break;
        case WizardAction::Uninstall:
            st.errorMessage.clear();
            PerformUninstall(st);
            break;
        case WizardAction::Close:
            st.done = true;
            break;
        case WizardAction::None:
            return;
    }
    st.resetScroll = true;
}

int RunWizardWindow(WizardState& st) {
    g_wiz = &st;
    ImGui_ImplWin32_EnableDpiAwareness();

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    HICON appIcon = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(101), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    HICON bigIcon = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(101), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = WizardWndProc;
    wc.hInstance = hInst;
    wc.hIcon = bigIcon ? bigIcon : LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = appIcon ? appIcon : LoadIconW(nullptr, IDI_APPLICATION);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"FeatherWallSetupWnd";
    RegisterClassExW(&wc);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    MONITORINFO monitor{sizeof(MONITORINFO)};
    HMONITOR primary = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    if (!GetMonitorInfoW(primary, &monitor))
        monitor.rcWork = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    const RECT& work = monitor.rcWork;
    const float dpi = ImGui_ImplWin32_GetDpiScaleForMonitor(primary);
    RECT wr{0, 0, LONG(660 * dpi), LONG((st.isUninstall ? 310 : 480) * dpi)};
    AdjustWindowRect(&wr, style, FALSE);
    const LONG w = std::min(wr.right - wr.left, work.right - work.left);
    const LONG h = std::min(wr.bottom - wr.top, work.bottom - work.top);
    st.hwnd = CreateWindowExW(0, wc.lpszClassName,
        st.isUninstall ? L"FeatherWall Uninstall" : L"FeatherWall Setup", style,
        work.left + (work.right - work.left - w) / 2,
        work.top + (work.bottom - work.top - h) / 2,
        w, h, nullptr, nullptr, hInst, nullptr);
    if (!st.hwnd) {
        g_wiz = nullptr;
        UnregisterClassW(wc.lpszClassName, hInst);
        return 0;
    }

    BOOL dark = st.darkMode ? TRUE : FALSE;
    DwmSetWindowAttribute(st.hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DWORD corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(st.hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));

    st.dpiScale = ImGui_ImplWin32_GetDpiScaleForHwnd(st.hwnd);
    if (st.dpiScale < 0.75f) st.dpiScale = 1.0f;

    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL lvl{};
    HRESULT d3dHr = D3D11CreateDevice(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
        st.device.Put(), &lvl, st.context.Put());
    if (FAILED(d3dHr) || !st.device || !st.context) {
        d3dHr = D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
            st.device.Put(), &lvl, st.context.Put());
    }
    if (FAILED(d3dHr) || !st.device || !st.context) {
        DestroyWindow(st.hwnd);
        UnregisterClassW(wc.lpszClassName, hInst);
        g_wiz = nullptr;
        return static_cast<int>(WizardOutcome::RunPortable);
    }

    ComPtr<IDXGIDevice> dxgiDev;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> fac;
    if (FAILED(st.device->QueryInterface(IID_PPV_ARGS(dxgiDev.Put()))) || !dxgiDev ||
        FAILED(dxgiDev->GetAdapter(adapter.Put())) || !adapter ||
        FAILED(adapter->GetParent(IID_PPV_ARGS(fac.Put()))) || !fac) {
        DestroyWindow(st.hwnd);
        UnregisterClassW(wc.lpszClassName, hInst);
        g_wiz = nullptr;
        return static_cast<int>(WizardOutcome::RunPortable);
    }

    DXGI_SWAP_CHAIN_DESC1 scd{};
    // Zero dimensions use the actual client area, excluding the Windows title bar.
    scd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scd.SampleDesc.Count = 1;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.BufferCount = 2;
    scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    if (FAILED(fac->CreateSwapChainForHwnd(st.device.Get(), st.hwnd, &scd, nullptr, nullptr, st.swapChain.Put()))) {
        scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        fac->CreateSwapChainForHwnd(st.device.Get(), st.hwnd, &scd, nullptr, nullptr, st.swapChain.Put());
    }
    if (!st.swapChain) {
        DestroyWindow(st.hwnd);
        UnregisterClassW(wc.lpszClassName, hInst);
        g_wiz = nullptr;
        return static_cast<int>(WizardOutcome::RunPortable);
    }
    ComPtr<ID3D11Texture2D> bb;
    if (SUCCEEDED(st.swapChain->GetBuffer(0, IID_PPV_ARGS(bb.Put()))) && bb) {
        st.device->CreateRenderTargetView(bb.Get(), nullptr, st.rtv.Put());
    }
    bb.Reset(); // ResizeBuffers requires all direct references to be released.
    if (!st.rtv) {
        st.swapChain.Reset();
        DestroyWindow(st.hwnd);
        UnregisterClassW(wc.lpszClassName, hInst);
        g_wiz = nullptr;
        return static_cast<int>(WizardOutcome::RunPortable);
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    auto clientScale = [&]() {
        RECT client{};
        GetClientRect(st.hwnd, &client);
        return WizardScale(st.dpiScale, float(client.right), float(client.bottom));
    };
    float scale = clientScale();
    LoadModernFonts(io, scale, st.fonts);
    ImGui_ImplWin32_Init(st.hwnd);
    ImGui_ImplDX11_Init(st.device.Get(), st.context.Get());
    if (!ImGui_ImplDX11_CreateDeviceObjects()) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        st.rtv.Reset();
        st.swapChain.Reset();
        st.context.Reset();
        st.device.Reset();
        DestroyWindow(st.hwnd);
        UnregisterClassW(wc.lpszClassName, hInst);
        g_wiz = nullptr;
        return static_cast<int>(WizardOutcome::RunPortable);
    }
    ApplyModernTheme(st.darkMode, 0.22f, 0.58f, 0.98f, scale);

    ShowWindow(st.hwnd, SW_SHOW);
    UpdateWindow(st.hwnd);

    MSG msg{};
    int warmup = 4;
    while (!st.done) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                st.done = true;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (st.done) break;

        if (!IsIconic(st.hwnd) && (st.dirty || warmup > 0)) {
            // ImGui may deliver a quick press and release on successive frames.
            if (st.dirty) warmup = 3;
            st.dirty = false;
            if (st.rebuildFonts || scale != clientScale()) {
                st.rebuildFonts = false;
                scale = clientScale();
                ImGui_ImplDX11_InvalidateDeviceObjects();
                io.Fonts->Clear();
                LoadModernFonts(io, scale, st.fonts);
                ApplyModernTheme(st.darkMode, 0.22f, 0.58f, 0.98f, scale);
            }
            if (warmup > 0) --warmup;

            ThemeColors th = GetThemeColors(st.darkMode, 0.22f, 0.58f, 0.98f);

            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();

            const WizardAction action = DrawWizard(st, st.fonts, th, scale);
            ImGui::Render();

            if (st.rtv) {
                const float clear[4] = {th.canvas.x, th.canvas.y, th.canvas.z, 1.0f};
                ID3D11RenderTargetView* rtv = st.rtv.Get();
                st.context->OMSetRenderTargets(1, &rtv, nullptr);
                st.context->ClearRenderTargetView(rtv, clear);
                ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
                st.swapChain->Present(1, 0);
            }
            if (action != WizardAction::None) {
                HandleWizardAction(st, action, scale);
                st.dirty = true;
            }
            continue;
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 250, QS_ALLINPUT);
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    st.rtv.Reset();
    st.swapChain.Reset();
    st.context.Reset();
    st.device.Reset();
    DestroyWindow(st.hwnd);
    UnregisterClassW(wc.lpszClassName, hInst);
    g_wiz = nullptr;
    if (st.removeOnExit && !ScheduleSelfRemoval()) {
        MessageBoxW(nullptr, L"Windows could not remove FeatherWall.exe. Delete it manually after closing setup.",
                    L"FeatherWall Uninstall", MB_OK | MB_ICONWARNING);
    }
    return static_cast<int>(st.outcome);
}

} // namespace

WizardOutcome RunInstallSetupWizard(bool defaultDarkMode) {
    RefreshShellIcon(GetExePathW());
    WizardState st;
    st.isUninstall = false;
    st.darkMode = defaultDarkMode;
    std::wstring existingLoc = GetRegisteredInstallLocationW();
    std::wstring defDir = !existingLoc.empty() ? existingLoc :
        (IsRunningFromInstallDir() ? GetExeDirW() : GetDefaultInstallDirW());
    std::string utf8 = WideToUtf8(defDir);
    std::snprintf(st.installDirUtf8, sizeof(st.installDirUtf8), "%s", utf8.c_str());

    std::wstring checkExe = defDir + L"\\FeatherWall.exe";
    st.installedExe = checkExe;
    st.runAtStartup = IsRunAtStartupEnabled();
    st.alreadyInstalled = !existingLoc.empty() ||
        GetFileAttributesW((defDir + L"\\.featherwall_installed").c_str()) != INVALID_FILE_ATTRIBUTES;

    RunWizardWindow(st);
    return st.outcome;
}

int RunUninstallWizard(bool defaultDarkMode) {
    WizardState st;
    st.isUninstall = true;
    st.darkMode = defaultDarkMode;
    RunWizardWindow(st);
    return st.installedOk ? 0 : 1;
}

} // namespace luminawall

#else

namespace luminawall {
WizardOutcome RunInstallSetupWizard(bool) { return WizardOutcome::RunPortable; }
int RunUninstallWizard(bool) { return 0; }
} // namespace luminawall

#endif
