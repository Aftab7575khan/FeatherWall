#include "InstallerWizard.hpp"

#ifdef _WIN32
#include "../core/WinUtils.hpp"
#include "../helpers/SubprocessHelpers.hpp"
#include "../ui/ThemeAndBrand.hpp"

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

struct WizardState {
    bool isUninstall = false;
    bool darkMode = true;
    bool done = false;
    bool installedOk = false;
    bool runningAction = false;
    bool alreadyInstalled = false;
    WizardOutcome outcome = WizardOutcome::ExitProcess;

    char installDirUtf8[512]{};
    bool createDesktopShortcut = true;
    bool createStartMenuShortcut = true;
    bool runAtStartup = false;
    bool launchAfterInstall = true;
    bool removeUserData = false;
    std::string statusMessage;
    std::string errorMessage;
    float progress = 0.0f;

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain1> swapChain;
    ComPtr<ID3D11RenderTargetView> rtv;
    HWND hwnd = nullptr;
    float dpiScale = 1.0f;
    FontSet fonts{};
    bool dirty = true;
};

WizardState* g_wiz = nullptr;

LRESULT CALLBACK WizardWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) return true;
    switch (msg) {
        case WM_SIZE:
            if (g_wiz && g_wiz->swapChain && wParam != SIZE_MINIMIZED) {
                UINT w = LOWORD(lParam), h = HIWORD(lParam);
                if (w > 0 && h > 0) {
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

bool PerformInstall(WizardState& st) {
    st.errorMessage.clear();
    std::wstring targetDir = NormalizePathW(Utf8ToWide(st.installDirUtf8));
    if (targetDir.empty()) {
        st.errorMessage = "Please select a valid installation folder.";
        return false;
    }

    StopRunningFeatherWallInstance();

    if (!EnsureDirectoryTreeW(targetDir)) {
        st.errorMessage = "Could not create installation folder. Try another location.";
        return false;
    }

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
    if (hMark != INVALID_HANDLE_VALUE) {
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
    RegisterUninstallEntryW(targetDir, dstExe);

    st.installedOk = true;
    st.progress = 1.0f;
    st.statusMessage = "FeatherWall has been installed successfully!";
    return true;
}

void LaunchInstalledExe(const std::wstring& exePath, const wchar_t* args) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + exePath + L"\" " + (args ? args : L"");
    if (CreateProcessW(exePath.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

bool PerformUninstall(WizardState& st) {
    std::wstring regLoc = GetRegisteredInstallLocationW();
    std::wstring installDir = !regLoc.empty() ? regLoc : GetExeDirW();
    std::wstring curExe = GetExePathW();

    StopRunningFeatherWallInstance();

    SetRunAtStartup(false);
    UnregisterUninstallEntryW();

    std::wstring deskLnk = GetDesktopShortcutPathW();
    if (!deskLnk.empty()) DeleteFileW(deskLnk.c_str());
    std::wstring menuLnk = GetStartMenuShortcutPathW();
    if (!menuLnk.empty()) DeleteFileW(menuLnk.c_str());

    if (st.removeUserData) {
        auto delDir = [](const std::wstring& dir) {
            SHFILEOPSTRUCTW op{};
            std::wstring from = dir + L'\0';
            op.wFunc = FO_DELETE;
            op.pFrom = from.c_str();
            op.fFlags = FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
            SHFileOperationW(&op);
        };
        delDir(GetAppDataDirW());
        delDir(GetLocalCacheDirW());
    }

    std::wstring marker = installDir + L"\\.featherwall_installed";
    DeleteFileW(marker.c_str());

    // Schedule clean self-removal of install directory after wizard exits
    if (EqualsIgnoreCaseW(NormalizePathW(GetExeDirW()), NormalizePathW(installDir))) {
        std::wstring cmd = L"cmd.exe /C timeout /T 2 /NOBREAK >nul & del /F /Q \"" + curExe +
                             L"\" & rmdir /S /Q \"" + installDir + L"\"";
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }

    st.installedOk = true;
    st.statusMessage = "FeatherWall has been uninstalled cleanly.";
    return true;
}

int RunWizardWindow(WizardState& st) {
    g_wiz = &st;
    ImGui_ImplWin32_EnableDpiAwareness();

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    HICON appIcon = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(101), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR));
    HICON bigIcon = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(101), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));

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

    int w = 660, h = 480;
    RECT wr{0, 0, w, h};
    AdjustWindowRect(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE);
    int sx = GetSystemMetrics(SM_CXSCREEN);
    int sy = GetSystemMetrics(SM_CYSCREEN);
    int wx = std::max<int>(40, static_cast<int>(sx - (wr.right - wr.left)) / 2);
    int wy = std::max<int>(40, static_cast<int>(sy - (wr.bottom - wr.top)) / 2);

    st.hwnd = CreateWindowExW(
        0,
        wc.lpszClassName,
        st.isUninstall ? L"FeatherWall Uninstall" : L"FeatherWall Setup",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        wx, wy,
        wr.right - wr.left,
        wr.bottom - wr.top,
        nullptr, nullptr, hInst, nullptr);
    if (!st.hwnd) return 0;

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
    scd.Width = static_cast<UINT>(w);
    scd.Height = static_cast<UINT>(h);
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
    LoadModernFonts(io, st.dpiScale, st.fonts);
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
    ApplyModernTheme(st.darkMode, 0.22f, 0.58f, 0.98f, st.dpiScale);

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

        if (st.dirty || warmup > 0) {
            st.dirty = false;
            if (warmup > 0) --warmup;

            ThemeColors th = GetThemeColors(st.darkMode, 0.22f, 0.58f, 0.98f);

            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();

            const ImGuiViewport* vp = ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(vp->WorkPos);
            ImGui::SetNextWindowSize(vp->WorkSize);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(28 * st.dpiScale, 24 * st.dpiScale));
            ImGui::Begin("##SetupRoot", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize);

            // Header with Feather Logo & Theme Toggle
            ImVec2 logoPos = ImGui::GetCursorScreenPos();
            float logoSize = 46.0f * st.dpiScale;
            DrawFeatherLogo(ImGui::GetWindowDrawList(), ImVec2(logoPos.x + logoSize * 0.5f, logoPos.y + logoSize * 0.5f), logoSize, th);
            ImGui::Dummy(ImVec2(logoSize + 10 * st.dpiScale, logoSize));
            ImGui::SameLine();
            ImGui::BeginGroup();
            if (st.fonts.title) ImGui::PushFont(st.fonts.title);
            ImGui::TextColored(th.textPrimary, "%s", st.isUninstall ? "Uninstall FeatherWall" : "FeatherWall Setup");
            if (st.fonts.title) ImGui::PopFont();
            if (st.fonts.caption) ImGui::PushFont(st.fonts.caption);
            ImGui::TextColored(th.textMuted, "Ultra-light live wallpaper engine (< 50 MB RAM)");
            if (st.fonts.caption) ImGui::PopFont();
            ImGui::EndGroup();

            // Theme toggle button top-right
            ImGui::SameLine(vp->WorkSize.x - 86 * st.dpiScale);
            if (ImGui::Button(st.darkMode ? "Light" : "Dark", ImVec2(58 * st.dpiScale, 30 * st.dpiScale))) {
                st.darkMode = !st.darkMode;
                ApplyModernTheme(st.darkMode, 0.22f, 0.58f, 0.98f, st.dpiScale);
                BOOL dm = st.darkMode ? TRUE : FALSE;
                DwmSetWindowAttribute(st.hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dm, sizeof(dm));
                st.dirty = true;
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (st.isUninstall) {
                if (!st.installedOk) {
                    ImGui::TextWrapped("This will remove FeatherWall shortcuts, startup configuration, and Windows Installed Apps registration.");
                    ImGui::Spacing();
                    ImGui::Checkbox("Also remove saved wallpaper library and settings", &st.removeUserData);
                    if (!st.errorMessage.empty()) {
                        ImGui::Spacing();
                        ImGui::TextColored(th.danger, "%s", st.errorMessage.c_str());
                    }
                    ImGui::SetCursorPosY(vp->WorkSize.y - 60 * st.dpiScale);
                    ImGui::PushStyleColor(ImGuiCol_Button, th.danger);
                    ImGui::PushStyleColor(ImGuiCol_Text, th.accentText);
                    if (ImGui::Button("Uninstall FeatherWall", ImVec2(190 * st.dpiScale, 36 * st.dpiScale))) {
                        PerformUninstall(st);
                        st.dirty = true;
                    }
                    ImGui::PopStyleColor(2);
                    ImGui::SameLine();
                    if (ImGui::Button("Cancel", ImVec2(100 * st.dpiScale, 36 * st.dpiScale))) {
                        st.done = true;
                    }
                } else {
                    ImGui::TextColored(th.success, "%s", st.statusMessage.c_str());
                    ImGui::SetCursorPosY(vp->WorkSize.y - 60 * st.dpiScale);
                    ImGui::PushStyleColor(ImGuiCol_Button, th.accent);
                    ImGui::PushStyleColor(ImGuiCol_Text, th.accentText);
                    if (ImGui::Button("Close", ImVec2(120 * st.dpiScale, 36 * st.dpiScale))) {
                        st.done = true;
                    }
                    ImGui::PopStyleColor(2);
                }
            } else if (!st.installedOk) {
                if (st.alreadyInstalled) {
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, th.sidebar);
                    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14 * st.dpiScale, 10 * st.dpiScale));
                    ImGui::BeginChild("##AlreadyNote", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar);
                    ImGui::TextColored(th.accent, "FeatherWall is already installed on this PC.");
                    if (st.fonts.caption) ImGui::PushFont(st.fonts.caption);
                    ImGui::TextColored(th.textMuted, "You can update/reinstall, launch the installed app, or run portable.");
                    if (st.fonts.caption) ImGui::PopFont();
                    ImGui::EndChild();
                    ImGui::PopStyleVar();
                    ImGui::PopStyleColor();
                    ImGui::Spacing();
                }

                if (st.fonts.semibold) ImGui::PushFont(st.fonts.semibold);
                ImGui::Text("Install Location");
                if (st.fonts.semibold) ImGui::PopFont();
                ImGui::SetNextItemWidth(vp->WorkSize.x - 165 * st.dpiScale);
                ImGui::InputText("##InstDir", st.installDirUtf8, sizeof(st.installDirUtf8));
                ImGui::SameLine();
                if (ImGui::Button("Browse...", ImVec2(96 * st.dpiScale, 0))) {
                    std::string chosen = PickFolderOutOfProcess();
                    if (!chosen.empty()) {
                        std::string full = chosen + "\\FeatherWall";
                        std::snprintf(st.installDirUtf8, sizeof(st.installDirUtf8), "%s", full.c_str());
                    }
                }

                ImGui::Spacing();
                if (st.fonts.semibold) ImGui::PushFont(st.fonts.semibold);
                ImGui::Text("Installation Options");
                if (st.fonts.semibold) ImGui::PopFont();
                ImGui::Checkbox("Create Desktop shortcut", &st.createDesktopShortcut);
                ImGui::Checkbox("Add Start Menu shortcut", &st.createStartMenuShortcut);
                ImGui::Checkbox("Start FeatherWall automatically with Windows", &st.runAtStartup);
                ImGui::Checkbox("Launch FeatherWall after setup completes", &st.launchAfterInstall);

                if (!st.errorMessage.empty()) {
                    ImGui::Spacing();
                    ImGui::TextColored(th.danger, "%s", st.errorMessage.c_str());
                }

                ImGui::SetCursorPosY(vp->WorkSize.y - 60 * st.dpiScale);
                ImGui::PushStyleColor(ImGuiCol_Button, th.accent);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, th.accentHover);
                ImGui::PushStyleColor(ImGuiCol_Text, th.accentText);
                const char* installLabel = st.alreadyInstalled ? "Update / Reinstall" : "Install FeatherWall";
                if (ImGui::Button(installLabel, ImVec2(175 * st.dpiScale, 36 * st.dpiScale))) {
                    PerformInstall(st);
                    st.dirty = true;
                }
                ImGui::PopStyleColor(3);

                if (st.alreadyInstalled) {
                    ImGui::SameLine();
                    if (ImGui::Button("Launch Installed", ImVec2(145 * st.dpiScale, 36 * st.dpiScale))) {
                        std::wstring instExe = NormalizePathW(Utf8ToWide(st.installDirUtf8)) + L"\\FeatherWall.exe";
                        if (GetFileAttributesW(instExe.c_str()) == INVALID_FILE_ATTRIBUTES) {
                            instExe = GetDefaultInstallDirW() + L"\\FeatherWall.exe";
                        }
                        LaunchInstalledExe(instExe, L"--installed");
                        st.outcome = WizardOutcome::ExitProcess;
                        st.done = true;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Uninstall", ImVec2(95 * st.dpiScale, 36 * st.dpiScale))) {
                        st.isUninstall = true;
                        st.dirty = true;
                    }
                } else {
                    ImGui::SameLine();
                    if (ImGui::Button("Run Portable", ImVec2(125 * st.dpiScale, 36 * st.dpiScale))) {
                        st.outcome = WizardOutcome::RunPortable;
                        st.done = true;
                    }
                }

                ImGui::SameLine();
                if (ImGui::Button("Cancel", ImVec2(90 * st.dpiScale, 36 * st.dpiScale))) {
                    st.outcome = WizardOutcome::ExitProcess;
                    st.done = true;
                }
            } else {
                ImGui::Spacing();
                if (st.fonts.semibold) ImGui::PushFont(st.fonts.semibold);
                ImGui::TextColored(th.success, "%s", st.statusMessage.c_str());
                if (st.fonts.semibold) ImGui::PopFont();
                ImGui::Spacing();
                ImGui::Text("Installed to: %s", st.installDirUtf8);
                ImGui::Spacing();
                ImGui::TextColored(th.textMuted, "You can manage or uninstall FeatherWall anytime from Windows Settings > Apps.");

                ImGui::SetCursorPosY(vp->WorkSize.y - 60 * st.dpiScale);
                ImGui::PushStyleColor(ImGuiCol_Button, th.accent);
                ImGui::PushStyleColor(ImGuiCol_Text, th.accentText);
                if (ImGui::Button(st.launchAfterInstall ? "Finish & Launch" : "Finish", ImVec2(165 * st.dpiScale, 36 * st.dpiScale))) {
                    if (st.launchAfterInstall) {
                        std::wstring exe = NormalizePathW(Utf8ToWide(st.installDirUtf8)) + L"\\FeatherWall.exe";
                        LaunchInstalledExe(exe, L"--installed");
                    }
                    st.outcome = WizardOutcome::ExitProcess;
                    st.done = true;
                }
                ImGui::PopStyleColor(2);
            }

            ImGui::End();
            ImGui::PopStyleVar();
            ImGui::Render();

            if (st.rtv) {
                const float clear[4] = {th.canvas.x, th.canvas.y, th.canvas.z, 1.0f};
                ID3D11RenderTargetView* rtv = st.rtv.Get();
                st.context->OMSetRenderTargets(1, &rtv, nullptr);
                st.context->ClearRenderTargetView(rtv, clear);
                ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
                st.swapChain->Present(1, 0);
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
    return static_cast<int>(st.outcome);
}

} // namespace

WizardOutcome RunInstallSetupWizard(bool defaultDarkMode) {
    WizardState st;
    st.isUninstall = false;
    st.darkMode = defaultDarkMode;
    std::wstring existingLoc = GetRegisteredInstallLocationW();
    std::wstring defDir = !existingLoc.empty() ? existingLoc : GetDefaultInstallDirW();
    std::string utf8 = WideToUtf8(defDir);
    std::snprintf(st.installDirUtf8, sizeof(st.installDirUtf8), "%s", utf8.c_str());

    std::wstring checkExe = defDir + L"\\FeatherWall.exe";
    st.alreadyInstalled = (!existingLoc.empty()) || (GetFileAttributesW(checkExe.c_str()) != INVALID_FILE_ATTRIBUTES);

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
