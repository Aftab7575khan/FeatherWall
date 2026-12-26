#include "AppUI.hpp"
#include "../helpers/SubprocessHelpers.hpp"

#ifdef _WIN32
#include "imgui.h"
#include "imgui_internal.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif
#ifndef WM_WTSSESSION_CHANGE
#define WM_WTSSESSION_CHANGE 0x02B1
#endif
#ifndef WTS_SESSION_LOCK
#define WTS_SESSION_LOCK 0x7
#endif
#ifndef WTS_SESSION_UNLOCK
#define WTS_SESSION_UNLOCK 0x8
#endif
#ifndef NOTIFY_FOR_THIS_SESSION
#define NOTIFY_FOR_THIS_SESSION 0
#endif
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

constexpr UINT kTrayMsg = WM_APP + 42;
constexpr UINT kTrayIconId = 1001;
constexpr int kHotkeyPauseId = 1;
constexpr int kHotkeyNextId = 2;
constexpr int kHotkeyMuteId = 3;

enum TrayMenuCmd {
    ID_TRAY_OPEN = 2001,
    ID_TRAY_PAUSE = 2002,
    ID_TRAY_NEXT = 2003,
    ID_TRAY_MUTE = 2004,
    ID_TRAY_TRIM = 2005,
    ID_TRAY_FPS_15 = 2010,
    ID_TRAY_FPS_24 = 2011,
    ID_TRAY_FPS_30 = 2012,
    ID_TRAY_FPS_60 = 2013,
    ID_TRAY_FPS_NATIVE = 2014,
    ID_TRAY_RES_NATIVE = 2020,
    ID_TRAY_RES_1080 = 2021,
    ID_TRAY_RES_720 = 2022,
    ID_TRAY_QUIT = 2099
};

AppUI* g_uiInstance = nullptr;
const wchar_t* kTrayClassName = L"FeatherWallTrayHostWnd";
const wchar_t* kUiClassName = L"FeatherWallMainUiWnd";

LRESULT CALLBACK TrayHostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_uiInstance) return g_uiInstance->HandleTrayHostProc(hwnd, msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK UiMainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) return true;
    if (g_uiInstance) return g_uiInstance->HandleWndProc(hwnd, msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

std::string FormatDuration(double sec) {
    if (sec <= 0.0) return "0:00";
    int total = static_cast<int>(sec + 0.5);
    int mins = total / 60;
    int secs = total % 60;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d:%02d", mins, secs);
    return buf;
}

bool ContainsCaseInsensitive(const std::string& haystack, const char* needle) {
    if (!needle || needle[0] == '\0') return true;
    std::string n(needle);
    auto toLow = [](unsigned char c) { return static_cast<char>(std::tolower(c)); };
    std::string h = haystack;
    std::transform(h.begin(), h.end(), h.begin(), toLow);
    std::transform(n.begin(), n.end(), n.begin(), toLow);
    return h.find(n) != std::string::npos;
}

void DrawVectorNavIcon(ImDrawList* dl, ImVec2 c, float r, int tabIdx, ImU32 col) {
    float t = std::max(1.5f, r * 0.16f);
    switch (tabIdx) {
        case 0: { // Home / Library 2x2 rounded tiles
            float g = r * 0.16f;
            float s = r * 0.58f;
            dl->AddRectFilled(ImVec2(c.x - g - s, c.y - g - s), ImVec2(c.x - g, c.y - g), col, 2.5f);
            dl->AddRectFilled(ImVec2(c.x + g, c.y - g - s), ImVec2(c.x + g + s, c.y - g), col, 2.5f);
            dl->AddRectFilled(ImVec2(c.x - g - s, c.y + g), ImVec2(c.x - g, c.y + g + s), col, 2.5f);
            dl->AddRectFilled(ImVec2(c.x + g, c.y + g), ImVec2(c.x + g + s, c.y + g + s), col, 2.5f);
            break;
        }
        case 1: { // Studio sliders
            for (int i = -1; i <= 1; ++i) {
                float y = c.y + i * r * 0.54f;
                dl->AddLine(ImVec2(c.x - r * 0.82f, y), ImVec2(c.x + r * 0.82f, y), col, t);
                float kx = c.x + (i == 0 ? r * 0.34f : (i < 0 ? -r * 0.36f : -r * 0.08f));
                dl->AddCircleFilled(ImVec2(kx, y), r * 0.22f, col);
            }
            break;
        }
        case 2: { // Displays monitor
            dl->AddRect(ImVec2(c.x - r * 0.82f, c.y - r * 0.62f), ImVec2(c.x + r * 0.82f, c.y + r * 0.38f), col, 3.0f, 0, t);
            dl->AddLine(ImVec2(c.x, c.y + r * 0.38f), ImVec2(c.x, c.y + r * 0.72f), col, t);
            dl->AddLine(ImVec2(c.x - r * 0.42f, c.y + r * 0.72f), ImVec2(c.x + r * 0.42f, c.y + r * 0.72f), col, t);
            break;
        }
        case 3: { // Performance bolt
            ImVec2 pts[6] = {
                ImVec2(c.x + r * 0.15f, c.y - r * 0.82f),
                ImVec2(c.x - r * 0.50f, c.y + r * 0.08f),
                ImVec2(c.x + r * 0.04f, c.y + r * 0.08f),
                ImVec2(c.x - r * 0.15f, c.y + r * 0.82f),
                ImVec2(c.x + r * 0.52f, c.y - r * 0.08f),
                ImVec2(c.x - r * 0.04f, c.y - r * 0.08f)
            };
            dl->AddPolyline(pts, 6, col, ImDrawFlags_Closed, t);
            break;
        }
        case 4: { // Settings gear
            dl->AddCircle(c, r * 0.48f, col, 18, t);
            dl->AddCircleFilled(c, r * 0.18f, col);
            for (int i = 0; i < 6; ++i) {
                float a = i * (3.1415926f / 3.0f);
                dl->AddLine(
                    ImVec2(c.x + std::cos(a) * r * 0.52f, c.y + std::sin(a) * r * 0.52f),
                    ImVec2(c.x + std::cos(a) * r * 0.82f, c.y + std::sin(a) * r * 0.82f),
                    col, t * 1.15f);
            }
            break;
        }
        default: { // Diagnostics info
            dl->AddCircle(c, r * 0.78f, col, 20, t);
            dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.34f), r * 0.13f, col);
            dl->AddLine(ImVec2(c.x, c.y - r * 0.06f), ImVec2(c.x, c.y + r * 0.42f), col, t * 1.15f);
            break;
        }
    }
}

void DrawStarIcon(ImDrawList* dl, ImVec2 c, float r, bool filled, ImU32 col) {
    ImVec2 pts[10];
    for (int i = 0; i < 10; ++i) {
        float a = -3.1415926f * 0.5f + i * (3.1415926f / 5.0f);
        float rad = (i % 2 == 0) ? r : (r * 0.44f);
        pts[i] = ImVec2(c.x + std::cos(a) * rad, c.y + std::sin(a) * rad);
    }
    if (filled) {
        dl->AddConvexPolyFilled(pts, 10, col);
    } else {
        dl->AddPolyline(pts, 10, col, ImDrawFlags_Closed, 1.5f);
    }
}

bool VectorIconButton(const char* id, ImVec2 size, int kind, const ThemeColors& th, bool primary = false, bool activeState = false) {
    ImGui::PushID(id);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##vbtn", size);
    bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImU32 bg = primary
        ? ImGui::ColorConvertFloat4ToU32(hov ? th.accentHover : th.accent)
        : ImGui::ColorConvertFloat4ToU32(hov ? th.controlHover : th.controlBg);
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), bg, size.y * 0.45f);
    if (!primary) {
        dl->AddRect(p, ImVec2(p.x + size.x, p.y + size.y), ImGui::ColorConvertFloat4ToU32(th.border), size.y * 0.45f);
    }

    ImU32 fg = primary ? IM_COL32(255, 255, 255, 255) : ImGui::ColorConvertFloat4ToU32(th.textPrimary);
    ImVec2 c(p.x + size.x * 0.5f, p.y + size.y * 0.5f);
    float r = std::min(size.x, size.y) * 0.25f;

    switch (kind) {
        case 0: { // Prev
            dl->AddRectFilled(ImVec2(c.x - r * 0.85f, c.y - r * 0.7f), ImVec2(c.x - r * 0.52f, c.y + r * 0.7f), fg, 1.0f);
            dl->AddTriangleFilled(
                ImVec2(c.x - r * 0.40f, c.y),
                ImVec2(c.x + r * 0.75f, c.y - r * 0.72f),
                ImVec2(c.x + r * 0.75f, c.y + r * 0.72f),
                fg);
            break;
        }
        case 1: { // Play / Pause (activeState == paused -> show Play triangle)
            if (activeState) {
                dl->AddTriangleFilled(
                    ImVec2(c.x - r * 0.48f, c.y - r * 0.78f),
                    ImVec2(c.x - r * 0.48f, c.y + r * 0.78f),
                    ImVec2(c.x + r * 0.78f, c.y),
                    fg);
            } else {
                float bw = r * 0.34f;
                dl->AddRectFilled(ImVec2(c.x - r * 0.62f, c.y - r * 0.72f), ImVec2(c.x - r * 0.62f + bw, c.y + r * 0.72f), fg, 1.5f);
                dl->AddRectFilled(ImVec2(c.x + r * 0.62f - bw, c.y - r * 0.72f), ImVec2(c.x + r * 0.62f, c.y + r * 0.72f), fg, 1.5f);
            }
            break;
        }
        case 2: { // Next
            dl->AddTriangleFilled(
                ImVec2(c.x - r * 0.75f, c.y - r * 0.72f),
                ImVec2(c.x - r * 0.75f, c.y + r * 0.72f),
                ImVec2(c.x + r * 0.40f, c.y),
                fg);
            dl->AddRectFilled(ImVec2(c.x + r * 0.52f, c.y - r * 0.7f), ImVec2(c.x + r * 0.85f, c.y + r * 0.7f), fg, 1.0f);
            break;
        }
        case 3: { // Stop / Unload
            dl->AddRectFilled(ImVec2(c.x - r * 0.62f, c.y - r * 0.62f), ImVec2(c.x + r * 0.62f, c.y + r * 0.62f), fg, 2.0f);
            break;
        }
        default: { // Mute / Speaker (activeState == muted)
            ImVec2 cone[4] = {
                ImVec2(c.x - r * 0.75f, c.y - r * 0.32f),
                ImVec2(c.x - r * 0.32f, c.y - r * 0.32f),
                ImVec2(c.x + r * 0.16f, c.y - r * 0.75f),
                ImVec2(c.x + r * 0.16f, c.y + r * 0.75f),
            };
            dl->AddConvexPolyFilled(cone, 4, fg);
            dl->AddRectFilled(ImVec2(c.x - r * 0.75f, c.y - r * 0.32f), ImVec2(c.x - r * 0.15f, c.y + r * 0.32f), fg);
            if (activeState) {
                ImU32 red = ImGui::ColorConvertFloat4ToU32(th.danger);
                dl->AddLine(ImVec2(c.x + r * 0.36f, c.y - r * 0.38f), ImVec2(c.x + r * 0.88f, c.y + r * 0.38f), red, 2.0f);
                dl->AddLine(ImVec2(c.x + r * 0.88f, c.y - r * 0.38f), ImVec2(c.x + r * 0.36f, c.y + r * 0.38f), red, 2.0f);
            } else {
                dl->PathArcTo(ImVec2(c.x + r * 0.18f, c.y), r * 0.52f, -0.75f, 0.75f, 10);
                dl->PathStroke(fg, 0, 1.8f);
                dl->PathArcTo(ImVec2(c.x + r * 0.18f, c.y), r * 0.82f, -0.75f, 0.75f, 10);
                dl->PathStroke(fg, 0, 1.8f);
            }
            break;
        }
    }
    ImGui::PopID();
    return clicked;
}

bool ToggleSwitch(const char* id, bool* v, const ThemeColors& th) {
    ImGui::PushID(id);
    float h = ImGui::GetFrameHeight() * 0.74f;
    float w = h * 1.85f;
    float radius = h * 0.5f;

    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImGui::InvisibleButton("##toggle", ImVec2(w, h));
    bool clicked = ImGui::IsItemClicked();
    if (clicked) *v = !*v;
    bool hovered = ImGui::IsItemHovered();

    ImU32 bgCol = *v
        ? ImGui::ColorConvertFloat4ToU32(hovered ? th.accentHover : th.accent)
        : ImGui::ColorConvertFloat4ToU32(hovered ? th.controlHover : th.controlBg);
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), bgCol, radius);
    if (!*v) {
        dl->AddRect(p, ImVec2(p.x + w, p.y + h), ImGui::ColorConvertFloat4ToU32(th.border), radius);
    }
    float knobX = *v ? (p.x + w - radius) : (p.x + radius);
    dl->AddCircleFilled(ImVec2(knobX, p.y + radius), radius - 2.6f, IM_COL32(252, 253, 255, 255));
    ImGui::PopID();
    return clicked;
}

bool SettingRowToggle(const char* label, const char* desc, bool* v, const ThemeColors& th, const FontSet& fonts) {
    ImGui::PushID(label);
    float avail = ImGui::GetContentRegionAvail().x;
    ImVec2 startPos = ImGui::GetCursorPos();

    ImGui::BeginGroup();
    if (fonts.semibold) ImGui::PushFont(fonts.semibold);
    ImGui::TextColored(th.textPrimary, "%s", label);
    if (fonts.semibold) ImGui::PopFont();
    if (desc && desc[0]) {
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::TextColored(th.textMuted, "%s", desc);
        if (fonts.caption) ImGui::PopFont();
    }
    ImGui::EndGroup();

    float endY = ImGui::GetCursorPosY();
    float switchW = ImGui::GetFrameHeight() * 0.74f * 1.85f;
    ImGui::SetCursorPos(ImVec2(startPos.x + std::max(40.0f, avail - switchW - 6.0f), startPos.y + 6.0f));
    bool changed = ToggleSwitch("##sw", v, th);
    ImGui::SetCursorPosY(std::max(endY, ImGui::GetCursorPosY()) + 5.0f);
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::PopID();
    return changed;
}

} // namespace

AppUI::AppUI(AppConfig& cfg, WallpaperEngine& engine) : cfg_(cfg), engine_(engine) {
    g_uiInstance = this;
}

AppUI::~AppUI() {
    Shutdown();
    if (g_uiInstance == this) g_uiInstance = nullptr;
}

bool AppUI::Initialize(bool startMinimized) {
    hInst_ = GetModuleHandleW(nullptr);
    ImGui_ImplWin32_EnableDpiAwareness();

    msgTaskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
    msgShowSettings_ = RegisterWindowMessageW(L"FeatherWall_ShowSettings");
    msgExitApp_ = RegisterWindowMessageW(L"FeatherWall_Exit");
    trayIcon_ = static_cast<HICON>(LoadImageW(hInst_, MAKEINTRESOURCEW(101), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR));
    appIconBig_ = static_cast<HICON>(LoadImageW(hInst_, MAKEINTRESOURCEW(101), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
    if (!trayIcon_) trayIcon_ = LoadIconW(nullptr, IDI_APPLICATION);

    if (!CreateTrayHostWindow()) return false;
    AddOrRestoreTrayIcon();
    if (cfg_.hotkeysEnabled) RegisterGlobalHotkeys();

    if (!startMinimized) {
        OpenUiWindow();
    }
    return true;
}

bool AppUI::CreateTrayHostWindow() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = TrayHostWndProc;
    wc.hInstance = hInst_;
    wc.lpszClassName = kTrayClassName;
    RegisterClassExW(&wc);

    trayHostHwnd_ = CreateWindowExW(
        0,
        kTrayClassName,
        L"FeatherWallTrayHost",
        WS_OVERLAPPED,
        0, 0, 0, 0,
        nullptr,
        nullptr,
        hInst_,
        nullptr);

    if (!trayHostHwnd_) return false;

    if (HMODULE wts = LoadLibraryW(L"wtsapi32.dll")) {
        using PFN_WTSReg = BOOL(WINAPI*)(HWND, DWORD);
        if (auto fn = reinterpret_cast<PFN_WTSReg>(reinterpret_cast<void*>(GetProcAddress(wts, "WTSRegisterSessionNotification")))) {
            wtsRegistered_ = fn(trayHostHwnd_, NOTIFY_FOR_THIS_SESSION) != FALSE;
        }
    }
    return true;
}

void AppUI::AddOrRestoreTrayIcon() {
    if (!trayHostHwnd_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = trayHostHwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = kTrayMsg;
    nid.hIcon = trayIcon_;
    wcscpy_s(nid.szTip, L"FeatherWall - Live Wallpaper");

    if (trayAdded_) {
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    } else {
        trayAdded_ = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
    }
}

void AppUI::DestroyTrayIcon() {
    if (trayAdded_ && trayHostHwnd_) {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = trayHostHwnd_;
        nid.uID = kTrayIconId;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        trayAdded_ = false;
    }
}

void AppUI::RegisterGlobalHotkeys() {
    if (!trayHostHwnd_ || hotkeysRegistered_) return;
    RegisterHotKey(trayHostHwnd_, kHotkeyPauseId, MOD_CONTROL | MOD_ALT, 'P');
    RegisterHotKey(trayHostHwnd_, kHotkeyNextId, MOD_CONTROL | MOD_ALT, 'N');
    RegisterHotKey(trayHostHwnd_, kHotkeyMuteId, MOD_CONTROL | MOD_ALT, 'M');
    hotkeysRegistered_ = true;
}

void AppUI::UnregisterGlobalHotkeys() {
    if (!trayHostHwnd_ || !hotkeysRegistered_) return;
    UnregisterHotKey(trayHostHwnd_, kHotkeyPauseId);
    UnregisterHotKey(trayHostHwnd_, kHotkeyNextId);
    UnregisterHotKey(trayHostHwnd_, kHotkeyMuteId);
    hotkeysRegistered_ = false;
}

void AppUI::ShowTrayContextMenu() {
    if (!trayHostHwnd_) return;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    auto status = engine_.GetStatusSnapshot();
    const auto* activeWp = cfg_.FindWallpaper(cfg_.activeWallpaperId);

    AppendMenuW(menu, MF_STRING, ID_TRAY_OPEN, L"Open FeatherWall");
    SetMenuDefaultItem(menu, ID_TRAY_OPEN, FALSE);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ID_TRAY_PAUSE,
                status.manuallyPaused ? L"Resume Wallpaper (Ctrl+Alt+P)" : L"Pause Wallpaper (Ctrl+Alt+P)");
    AppendMenuW(menu, MF_STRING, ID_TRAY_NEXT, L"Next Wallpaper (Ctrl+Alt+N)");
    if (activeWp) {
        AppendMenuW(menu, MF_STRING, ID_TRAY_MUTE,
                    activeWp->muted ? L"Unmute Audio (Ctrl+Alt+M)" : L"Mute Audio (Ctrl+Alt+M)");
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    HMENU fpsMenu = CreatePopupMenu();
    AppendMenuW(fpsMenu, MF_STRING | (cfg_.fpsLimit == 15 ? MF_CHECKED : 0), ID_TRAY_FPS_15, L"15 FPS (Ultra Eco)");
    AppendMenuW(fpsMenu, MF_STRING | (cfg_.fpsLimit == 24 ? MF_CHECKED : 0), ID_TRAY_FPS_24, L"24 FPS (Cinema)");
    AppendMenuW(fpsMenu, MF_STRING | (cfg_.fpsLimit == 30 ? MF_CHECKED : 0), ID_TRAY_FPS_30, L"30 FPS (Balanced)");
    AppendMenuW(fpsMenu, MF_STRING | (cfg_.fpsLimit == 60 ? MF_CHECKED : 0), ID_TRAY_FPS_60, L"60 FPS (Smooth)");
    AppendMenuW(fpsMenu, MF_STRING | (cfg_.fpsLimit == 0 ? MF_CHECKED : 0), ID_TRAY_FPS_NATIVE, L"Native FPS");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(fpsMenu), L"Frame Rate Cap");

    HMENU resMenu = CreatePopupMenu();
    AppendMenuW(resMenu, MF_STRING | (cfg_.resolutionPreset == ResolutionPreset::Native ? MF_CHECKED : 0), ID_TRAY_RES_NATIVE, L"Native (100%)");
    AppendMenuW(resMenu, MF_STRING | (cfg_.resolutionPreset == ResolutionPreset::Cap1080p ? MF_CHECKED : 0), ID_TRAY_RES_1080, L"1080p Cap");
    AppendMenuW(resMenu, MF_STRING | (cfg_.resolutionPreset == ResolutionPreset::Cap720p ? MF_CHECKED : 0), ID_TRAY_RES_720, L"720p Eco");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(resMenu), L"Render Resolution");

    AppendMenuW(menu, MF_STRING, ID_TRAY_TRIM, L"Trim RAM Now (Eco)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ID_TRAY_QUIT, L"Quit FeatherWall");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(trayHostHwnd_);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, trayHostHwnd_, nullptr);
    PostMessageW(trayHostHwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

LRESULT AppUI::HandleTrayHostProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == msgTaskbarCreated_ && msgTaskbarCreated_ != 0) {
        trayAdded_ = false;
        AddOrRestoreTrayIcon();
        return 0;
    }
    if (msg == msgShowSettings_ && msgShowSettings_ != 0) {
        ShowMainWindow();
        return 0;
    }
    if (msg == msgExitApp_ && msgExitApp_ != 0) {
        quitting_ = true;
        PostQuitMessage(0);
        return 0;
    }

    switch (msg) {
        case kTrayMsg: {
            UINT ev = LOWORD(lParam);
            if (ev == WM_LBUTTONDBLCLK || ev == WM_LBUTTONUP) {
                ShowMainWindow();
            } else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
                ShowTrayContextMenu();
            }
            return 0;
        }
        case WM_HOTKEY: {
            if (wParam == kHotkeyPauseId) {
                engine_.ToggleManualPaused();
            } else if (wParam == kHotkeyNextId) {
                engine_.StepPlaylistNext(true);
            } else if (wParam == kHotkeyMuteId) {
                if (auto* wp = cfg_.FindWallpaper(cfg_.activeWallpaperId)) {
                    wp->muted = !wp->muted;
                    SaveAndPushConfig(false);
                }
            }
            uiDirty_ = true;
            return 0;
        }
        case WM_WTSSESSION_CHANGE: {
            if (wParam == WTS_SESSION_LOCK) engine_.SetSessionLocked(true);
            else if (wParam == WTS_SESSION_UNLOCK) engine_.SetSessionLocked(false);
            return 0;
        }
        case WM_DISPLAYCHANGE: {
            engine_.RefreshDisplays();
            uiDirty_ = true;
            return 0;
        }
        case WM_COMMAND: {
            switch (LOWORD(wParam)) {
                case ID_TRAY_OPEN: ShowMainWindow(); break;
                case ID_TRAY_PAUSE: engine_.ToggleManualPaused(); uiDirty_ = true; break;
                case ID_TRAY_NEXT: engine_.StepPlaylistNext(true); uiDirty_ = true; break;
                case ID_TRAY_MUTE:
                    if (auto* wp = cfg_.FindWallpaper(cfg_.activeWallpaperId)) {
                        wp->muted = !wp->muted;
                        SaveAndPushConfig(false);
                        uiDirty_ = true;
                    }
                    break;
                case ID_TRAY_FPS_15: cfg_.fpsLimit = 15; SaveAndPushConfig(false); uiDirty_ = true; break;
                case ID_TRAY_FPS_24: cfg_.fpsLimit = 24; SaveAndPushConfig(false); uiDirty_ = true; break;
                case ID_TRAY_FPS_30: cfg_.fpsLimit = 30; SaveAndPushConfig(false); uiDirty_ = true; break;
                case ID_TRAY_FPS_60: cfg_.fpsLimit = 60; SaveAndPushConfig(false); uiDirty_ = true; break;
                case ID_TRAY_FPS_NATIVE: cfg_.fpsLimit = 0; SaveAndPushConfig(false); uiDirty_ = true; break;
                case ID_TRAY_RES_NATIVE: cfg_.resolutionPreset = ResolutionPreset::Native; SaveAndPushConfig(false); uiDirty_ = true; break;
                case ID_TRAY_RES_1080: cfg_.resolutionPreset = ResolutionPreset::Cap1080p; SaveAndPushConfig(false); uiDirty_ = true; break;
                case ID_TRAY_RES_720: cfg_.resolutionPreset = ResolutionPreset::Cap720p; SaveAndPushConfig(false); uiDirty_ = true; break;
                case ID_TRAY_TRIM: engine_.RequestTrimMemory(true); uiDirty_ = true; break;
                case ID_TRAY_QUIT:
                    quitting_ = true;
                    PostQuitMessage(0);
                    break;
            }
            return 0;
        }
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

void AppUI::ApplyCurrentTheme() {
    if (uiHwnd_ && IsWindow(uiHwnd_)) {
        BOOL dark = cfg_.darkMode ? TRUE : FALSE;
        DwmSetWindowAttribute(uiHwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    }
    if (!imguiReady_) return;
    float totalScale = std::clamp(uiDpiScale_ * cfg_.uiScale, 0.85f, 2.25f);
    ApplyModernTheme(cfg_.darkMode, cfg_.accentR, cfg_.accentG, cfg_.accentB, totalScale);
}

bool AppUI::OpenUiWindow() {
    if (uiHwnd_ && IsWindow(uiHwnd_)) {
        ShowWindow(uiHwnd_, SW_RESTORE);
        SetForegroundWindow(uiHwnd_);
        uiDirty_ = true;
        return true;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = UiMainWndProc;
    wc.hInstance = hInst_;
    wc.hIcon = appIconBig_ ? appIconBig_ : trayIcon_;
    wc.hIconSm = trayIcon_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kUiClassName;
    RegisterClassExW(&wc);

    uiWidth_ = 1160;
    uiHeight_ = 740;

    RECT wr{0, 0, uiWidth_, uiHeight_};
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);

    int sx = GetSystemMetrics(SM_CXSCREEN);
    int sy = GetSystemMetrics(SM_CYSCREEN);
    int wx = std::max<int>(40, static_cast<int>(sx - (wr.right - wr.left)) / 2);
    int wy = std::max<int>(40, static_cast<int>(sy - (wr.bottom - wr.top)) / 2);

    uiHwnd_ = CreateWindowExW(
        0,
        kUiClassName,
        L"FeatherWall",
        WS_OVERLAPPEDWINDOW,
        wx, wy,
        wr.right - wr.left,
        wr.bottom - wr.top,
        nullptr,
        nullptr,
        hInst_,
        nullptr);
    if (!uiHwnd_) return false;

    BOOL dark = cfg_.darkMode ? TRUE : FALSE;
    DwmSetWindowAttribute(uiHwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DWORD cornerPref = DWMWCP_ROUND;
    DwmSetWindowAttribute(uiHwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));
    DragAcceptFiles(uiHwnd_, TRUE);

    uiDpiScale_ = ImGui_ImplWin32_GetDpiScaleForHwnd(uiHwnd_);
    if (uiDpiScale_ < 0.75f) uiDpiScale_ = 1.0f;

    DXGI_SWAP_CHAIN_DESC1 scd{};
    scd.Width = static_cast<UINT>(uiWidth_);
    scd.Height = static_cast<UINT>(uiHeight_);
    scd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scd.SampleDesc.Count = 1;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.BufferCount = 2;
    scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

    auto* fac = engine_.Renderer().DxgiFactory();
    auto* dev = engine_.Renderer().Device();
    auto* ctx = engine_.Renderer().Context();
    if (!fac || !dev || !ctx) {
        DestroyWindow(uiHwnd_);
        uiHwnd_ = nullptr;
        return false;
    }

    if (FAILED(fac->CreateSwapChainForHwnd(dev, uiHwnd_, &scd, nullptr, nullptr, uiSwapChain_.Put()))) {
        scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        if (FAILED(fac->CreateSwapChainForHwnd(dev, uiHwnd_, &scd, nullptr, nullptr, uiSwapChain_.Put()))) {
            DestroyWindow(uiHwnd_);
            uiHwnd_ = nullptr;
            return false;
        }
    }

    ComPtr<ID3D11Texture2D> bb;
    if (SUCCEEDED(uiSwapChain_->GetBuffer(0, IID_PPV_ARGS(bb.Put()))) && bb) {
        dev->CreateRenderTargetView(bb.Get(), nullptr, uiRtv_.Put());
    }
    if (!uiRtv_) {
        uiSwapChain_.Reset();
        DestroyWindow(uiHwnd_);
        uiHwnd_ = nullptr;
        return false;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    LoadModernFonts(io, uiDpiScale_ * cfg_.uiScale, fonts_);
    ImGui_ImplWin32_Init(uiHwnd_);
    ImGui_ImplDX11_Init(dev, ctx);
    if (!ImGui_ImplDX11_CreateDeviceObjects()) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        fonts_ = FontSet{};
        uiRtv_.Reset();
        uiSwapChain_.Reset();
        DestroyWindow(uiHwnd_);
        uiHwnd_ = nullptr;
        return false;
    }
    imguiReady_ = true;

    ApplyCurrentTheme();
    ShowWindow(uiHwnd_, SW_SHOW);
    UpdateWindow(uiHwnd_);

    SetTimer(uiHwnd_, 1, 250, nullptr);
    uiDirty_ = true;
    uiFramesWarmup_ = 4;
    return true;
}

void AppUI::CloseUiWindow() {
    if (!uiHwnd_) return;

    KillTimer(uiHwnd_, 1);
    ClearThumbnailCache();

    if (imguiReady_) {
        engine_.Renderer().LockContext();
        ImGui_ImplDX11_Shutdown();
        engine_.Renderer().UnlockContext();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        imguiReady_ = false;
        fonts_ = FontSet{};
    }

    uiRtv_.Reset();
    uiSwapChain_.Reset();
    DestroyWindow(uiHwnd_);
    uiHwnd_ = nullptr;

    engine_.RequestTrimMemory(true);
}

void AppUI::ResizeUiSwapChain(int w, int h) {
    if (!uiSwapChain_ || w <= 0 || h <= 0) return;
    engine_.Renderer().LockContext();
    uiRtv_.Reset();
    uiSwapChain_->ResizeBuffers(0, static_cast<UINT>(w), static_cast<UINT>(h), DXGI_FORMAT_UNKNOWN, 0);
    ComPtr<ID3D11Texture2D> bb;
    if (SUCCEEDED(uiSwapChain_->GetBuffer(0, IID_PPV_ARGS(bb.Put())))) {
        engine_.Renderer().Device()->CreateRenderTargetView(bb.Get(), nullptr, uiRtv_.Put());
    }
    engine_.Renderer().UnlockContext();
    uiWidth_ = w;
    uiHeight_ = h;
    uiDirty_ = true;
}

LRESULT AppUI::HandleWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) {
                ResizeUiSwapChain(LOWORD(lParam), HIWORD(lParam));
            }
            return 0;
        case WM_DPICHANGED: {
            uiDpiScale_ = static_cast<float>(HIWORD(wParam)) / 96.0f;
            RECT* suggested = reinterpret_cast<RECT*>(lParam);
            SetWindowPos(
                hwnd,
                nullptr,
                suggested->left,
                suggested->top,
                suggested->right - suggested->left,
                suggested->bottom - suggested->top,
                SWP_NOZORDER | SWP_NOACTIVATE);
            fontRebuildPending_ = true;
            ApplyCurrentTheme();
            uiDirty_ = true;
            return 0;
        }
        case WM_DROPFILES: {
            HDROP drop = reinterpret_cast<HDROP>(wParam);
            UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            std::vector<std::string> imported;
            for (UINT i = 0; i < count; ++i) {
                UINT len = DragQueryFileW(drop, i, nullptr, 0);
                if (len == 0) continue;
                std::wstring buf(len + 1, L'\0');
                DragQueryFileW(drop, i, buf.data(), len + 1);
                buf.resize(len);
                std::string utf8 = WideToUtf8(buf);
                DWORD attr = GetFileAttributesW(buf.c_str());
                if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
                    auto scanned = ScanFolderForMedia(utf8);
                    imported.insert(imported.end(), scanned.begin(), scanned.end());
                } else {
                    imported.push_back(std::move(utf8));
                }
            }
            DragFinish(drop);
            if (!imported.empty()) {
                ImportPaths(imported, true);
            }
            uiDirty_ = true;
            return 0;
        }
        case WM_TIMER:
            uiDirty_ = true;
            return 0;
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
            uiDirty_ = true;
            uiFramesWarmup_ = std::max(uiFramesWarmup_, 24);
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_CHAR:
            uiDirty_ = true;
            uiFramesWarmup_ = std::max(uiFramesWarmup_, 3);
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        case WM_CLOSE:
            if (cfg_.minimizeToTrayOnClose) {
                HideToTray();
            } else {
                quitting_ = true;
                PostQuitMessage(0);
            }
            return 0;
        case WM_DESTROY:
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

void AppUI::ShowMainWindow() {
    OpenUiWindow();
}

void AppUI::HideToTray() {
    CloseUiWindow();
}

int AppUI::RunMessageLoop() {
    MSG msg{};
    while (!quitting_) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                quitting_ = true;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (quitting_) break;

        std::string newId;
        if (engine_.ConsumePendingActiveId(newId)) {
            cfg_.activeWallpaperId = newId;
            SaveConfigFile(GetConfigFilePathUtf8(), cfg_);
            uiDirty_ = true;
        }

        if (uiHwnd_ && imguiReady_ && !IsIconic(uiHwnd_)) {
            if (uiDirty_ || uiFramesWarmup_ > 0) {
                uiDirty_ = false;
                if (uiFramesWarmup_ > 0) --uiFramesWarmup_;
                RenderUiFrame();
                continue;
            }
        }

        MsgWaitForMultipleObjects(0, nullptr, FALSE, uiHwnd_ ? 250 : 1000, QS_ALLINPUT);
    }
    return 0;
}

void AppUI::RenderUiFrame() {
    if (!imguiReady_ || !uiSwapChain_ || !uiRtv_ || uiWidth_ <= 0 || uiHeight_ <= 0) return;

    if (fontRebuildPending_) {
        fontRebuildPending_ = false;
        ImGuiIO& io = ImGui::GetIO();
        io.Fonts->Clear();
        LoadModernFonts(io, uiDpiScale_ * cfg_.uiScale, fonts_);
        engine_.Renderer().LockContext();
        ImGui_ImplDX11_InvalidateDeviceObjects();
        ImGui_ImplDX11_CreateDeviceObjects();
        engine_.Renderer().UnlockContext();
    }

    thumbGenBudgetPerRun_ = 1;

    engine_.Renderer().LockContext();
    ImGui_ImplDX11_NewFrame();
    engine_.Renderer().UnlockContext();

    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    DrawMainLayout();

    ImGui::Render();

    ThemeColors th = GetThemeColors(cfg_.darkMode, cfg_.accentR, cfg_.accentG, cfg_.accentB);
    engine_.Renderer().LockContext();
    const float clearColor[4] = {th.canvas.x, th.canvas.y, th.canvas.z, 1.0f};
    auto* ctx = engine_.Renderer().Context();
    ID3D11RenderTargetView* rtv = uiRtv_.Get();
    ctx->OMSetRenderTargets(1, &rtv, nullptr);
    ctx->ClearRenderTargetView(rtv, clearColor);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    uiSwapChain_->Present(1, 0);
    engine_.Renderer().UnlockContext();
}

void AppUI::StepSmoothScroll(const char* scrollRegionId, float scale) {
    float curY = ImGui::GetScrollY();
    float maxY = ImGui::GetScrollMaxY();
    ImGuiIO& io = ImGui::GetIO();

    if (activeScrollId_ != scrollRegionId) {
        activeScrollId_ = scrollRegionId;
        smoothScrollTarget_ = curY;
        smoothScrollCurrent_ = curY;
        lastAppliedScroll_ = curY;
    }

    // If user dragged the scrollbar thumb directly, sync smoothly
    if (std::fabs(curY - lastAppliedScroll_) > 1.2f) {
        smoothScrollTarget_ = curY;
        smoothScrollCurrent_ = curY;
    }

    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && std::fabs(io.MouseWheel) > 0.001f) {
        smoothScrollTarget_ -= io.MouseWheel * 135.0f * scale;
        uiFramesWarmup_ = std::max(uiFramesWarmup_, 24);
    }

    smoothScrollTarget_ = std::clamp(smoothScrollTarget_, 0.0f, maxY);

    float diff = smoothScrollTarget_ - smoothScrollCurrent_;
    if (std::fabs(diff) > 0.4f) {
        float alpha = std::clamp(io.DeltaTime * 18.0f, 0.16f, 0.48f);
        smoothScrollCurrent_ += diff * alpha;
        uiDirty_ = true;
    } else {
        smoothScrollCurrent_ = smoothScrollTarget_;
    }

    smoothScrollCurrent_ = std::clamp(smoothScrollCurrent_, 0.0f, maxY);
    ImGui::SetScrollY(smoothScrollCurrent_);
    lastAppliedScroll_ = smoothScrollCurrent_;
}

void AppUI::ClearThumbnailCache() {
    thumbCache_.clear();
}

void* AppUI::GetOrLoadThumbnailTex(const WallpaperEntry& entry) {
    auto it = thumbCache_.find(entry.id);
    if (it != thumbCache_.end()) {
        return reinterpret_cast<void*>(it->second.Get());
    }

    std::string bmpPath = entry.thumbPath;
    if (bmpPath.empty()) {
        bmpPath = GetThumbCacheDirUtf8() + "\\" + entry.id + ".bmp";
    }

    DWORD attr = GetFileAttributesW(Utf8ToWide(bmpPath).c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        if (thumbGenBudgetPerRun_ > 0) {
            --thumbGenBudgetPerRun_;
            MediaProbeInfo probe{};
            if (GenerateThumbnailOutOfProcess(entry.path, bmpPath, probe)) {
                if (auto* mut = cfg_.FindWallpaper(entry.id)) {
                    mut->thumbPath = bmpPath;
                    if (probe.width > 0) mut->width = probe.width;
                    if (probe.height > 0) mut->height = probe.height;
                    if (probe.fps > 0.0) mut->fps = probe.fps;
                    if (probe.durationSec > 0.0) mut->durationSec = probe.durationSec;
                    SaveConfigFile(GetConfigFilePathUtf8(), cfg_);
                }
                attr = GetFileAttributesW(Utf8ToWide(bmpPath).c_str());
            }
            uiDirty_ = true;
        } else {
            uiDirty_ = true;
        }
    }

    if (attr != INVALID_FILE_ATTRIBUTES) {
        ComPtr<ID3D11ShaderResourceView> srv;
        if (LoadBmpThumbnailToSrv(engine_.Renderer().Device(), bmpPath, srv) && srv) {
            void* raw = reinterpret_cast<void*>(srv.Get());
            thumbCache_[entry.id] = std::move(srv);
            return raw;
        }
    }
    return nullptr;
}

void AppUI::ImportPaths(const std::vector<std::string>& paths, bool activateFirst) {
    std::string firstNewId;
    bool changed = false;

    for (const auto& path : paths) {
        MediaKind kind = DetectMediaKindFromExtension(path);
        if (kind == MediaKind::Unknown) continue;

        if (auto* existing = cfg_.FindWallpaperByPath(path)) {
            if (firstNewId.empty()) firstNewId = existing->id;
            continue;
        }

        WallpaperEntry entry;
        entry.id = MakeStableIdFromPath(path);
        entry.name = ExtractFilenameStem(path);
        entry.path = path;
        entry.thumbPath = GetThumbCacheDirUtf8() + "\\" + entry.id + ".bmp";
        entry.kind = kind;

        if (firstNewId.empty()) firstNewId = entry.id;
        cfg_.library.push_back(std::move(entry));
        changed = true;
    }

    if (activateFirst && !firstNewId.empty()) {
        cfg_.activeWallpaperId = firstNewId;
        studioTargetId_ = firstNewId;
        SaveAndPushConfig(true);
    } else if (changed) {
        SaveAndPushConfig(false);
    }
}

void AppUI::ApplyWallpaperById(const std::string& id) {
    cfg_.activeWallpaperId = id;
    if (cfg_.multiMonitorMode == MultiMonitorMode::PerMonitor) {
        auto snap = engine_.GetStatusSnapshot();
        if (!snap.monitors.empty()) {
            const auto& pm = snap.monitors.front();
            bool updated = false;
            for (auto& b : cfg_.monitorBindings) {
                if (b.deviceName == pm.deviceName) {
                    b.wallpaperId = id;
                    updated = true;
                    break;
                }
            }
            if (!updated) cfg_.monitorBindings.push_back({pm.deviceName, id});
        }
    }
    studioTargetId_ = id;
    SaveAndPushConfig(true);
    uiDirty_ = true;
}

void AppUI::RemoveWallpaperById(const std::string& id) {
    thumbCache_.erase(id);
    bool wasActive = (cfg_.activeWallpaperId == id);
    cfg_.library.erase(
        std::remove_if(cfg_.library.begin(), cfg_.library.end(), [&](const WallpaperEntry& w) { return w.id == id; }),
        cfg_.library.end());
    for (auto& b : cfg_.monitorBindings) {
        if (b.wallpaperId == id) b.wallpaperId.clear();
    }
    if (wasActive) {
        cfg_.activeWallpaperId = cfg_.library.empty() ? std::string() : cfg_.library.front().id;
    }
    if (studioTargetId_ == id) {
        studioTargetId_ = cfg_.activeWallpaperId;
    }
    SaveAndPushConfig(wasActive);
    uiDirty_ = true;
}

void AppUI::SaveAndPushConfig(bool reloadMedia) {
    cfg_.ClampAll();
    SaveConfigFile(GetConfigFilePathUtf8(), cfg_);
    engine_.ApplyConfig(cfg_, reloadMedia);
}

void AppUI::DrawMainLayout() {
    auto status = engine_.GetStatusSnapshot();
    ThemeColors th = GetThemeColors(cfg_.darkMode, cfg_.accentR, cfg_.accentG, cfg_.accentB);
    const ImGuiViewport* vp = ImGui::GetMainViewport();

    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGuiWindowFlags rootFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("##FeatherRoot", nullptr, rootFlags);

    float scale = std::clamp(uiDpiScale_ * cfg_.uiScale, 0.85f, 2.25f);
    float sidebarW = std::round(234.0f * scale);
    float transportH = std::round(78.0f * scale);
    float contentH = std::max(140.0f, vp->WorkSize.y - transportH);

    // Sidebar Rail
    ImGui::PushStyleColor(ImGuiCol_ChildBg, th.sidebar);
    ImGui::BeginChild("##Sidebar", ImVec2(sidebarW, contentH), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    DrawSidebar(status, th);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::SameLine(0.0f, 0.0f);

    // Page Body (Non-scroll on Library so header/toolbar stay pinned, smooth single scroll on other tabs)
    bool libraryPinHeader = (activeTab_ == NavTab::Library);
    ImGuiWindowFlags bodyWinFlags = ImGuiWindowFlags_NoScrollWithMouse;
    if (libraryPinHeader) bodyWinFlags |= ImGuiWindowFlags_NoScrollbar;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, th.canvas);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f * scale, 20.0f * scale));
    ImGui::BeginChild("##PageBody", ImVec2(0, contentH), ImGuiChildFlags_AlwaysUseWindowPadding, bodyWinFlags);
    if (!libraryPinHeader) {
        StepSmoothScroll("PageBody", scale);
    }
    switch (activeTab_) {
        case NavTab::Library: DrawLibraryPage(status, th); break;
        case NavTab::Studio: DrawStudioPage(status, th); break;
        case NavTab::Displays: DrawDisplaysPage(status, th); break;
        case NavTab::Performance: DrawPerformancePage(status, th); break;
        case NavTab::Settings: DrawSettingsPage(status, th); break;
        case NavTab::Diagnostics: DrawDiagnosticsPage(status, th); break;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    // Bottom Transport Bar
    ImGui::PushStyleColor(ImGuiCol_ChildBg, th.sidebar);
    ImGui::BeginChild("##TransportBar", ImVec2(0, transportH), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    DrawTransportBar(status, th);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::End();
}

void AppUI::DrawSidebar(const EngineStatusSnapshot& status, const ThemeColors& th) {
    float scale = std::clamp(uiDpiScale_ * cfg_.uiScale, 0.85f, 2.25f);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImGui::SetCursorPos(ImVec2(16 * scale, 16 * scale));
    ImGui::BeginGroup();

    // Brand Header with Feather Logo
    ImVec2 logoPos = ImGui::GetCursorScreenPos();
    float logoSz = 36.0f * scale;
    DrawFeatherLogo(dl, ImVec2(logoPos.x + logoSz * 0.5f, logoPos.y + logoSz * 0.5f), logoSz, th);
    ImGui::Dummy(ImVec2(logoSz + 4 * scale, logoSz));
    ImGui::SameLine();
    ImGui::BeginGroup();
    if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
    ImGui::TextColored(th.textPrimary, "FeatherWall");
    if (fonts_.semibold) ImGui::PopFont();
    bool isPaused = status.manuallyPaused || status.ecoPaused;
    if (fonts_.caption) ImGui::PushFont(fonts_.caption);
    ImGui::TextColored(isPaused ? th.warn : th.success, isPaused ? "PAUSED" : "LIVE ENGINE");
    if (fonts_.caption) ImGui::PopFont();
    ImGui::EndGroup();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    const char* labels[] = {"Home", "Studio", "Displays", "Performance", "Settings", "Diagnostics"};
    float btnW = ImGui::GetContentRegionAvail().x - 16 * scale;
    float btnH = 40.0f * scale;

    for (int i = 0; i < 6; ++i) {
        bool selected = (static_cast<int>(activeTab_) == i);
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##nav", ImVec2(btnW, btnH))) {
            activeTab_ = static_cast<NavTab>(i);
            uiDirty_ = true;
            uiFramesWarmup_ = 4;
        }
        bool hov = ImGui::IsItemHovered();
        if (selected || hov) {
            ImU32 bg = selected
                ? ImGui::ColorConvertFloat4ToU32(ImVec4(th.accent.x, th.accent.y, th.accent.z, cfg_.darkMode ? 0.18f : 0.12f))
                : ImGui::ColorConvertFloat4ToU32(th.controlBg);
            dl->AddRectFilled(p, ImVec2(p.x + btnW, p.y + btnH), bg, 9.0f);
        }
        if (selected) {
            dl->AddRectFilled(
                ImVec2(p.x, p.y + 9 * scale),
                ImVec2(p.x + 3.5f * scale, p.y + btnH - 9 * scale),
                ImGui::ColorConvertFloat4ToU32(th.accent),
                2.0f);
        }
        ImU32 iconCol = selected ? ImGui::ColorConvertFloat4ToU32(th.accent) : ImGui::ColorConvertFloat4ToU32(th.textMuted);
        ImU32 textCol = selected ? ImGui::ColorConvertFloat4ToU32(th.textPrimary) : ImGui::ColorConvertFloat4ToU32(th.textMuted);
        DrawVectorNavIcon(dl, ImVec2(p.x + 20 * scale, p.y + btnH * 0.5f), 8.5f * scale, i, iconCol);
        if (selected && fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        dl->AddText(ImVec2(p.x + 38 * scale, p.y + (btnH - ImGui::GetTextLineHeight()) * 0.5f), textCol, labels[i]);
        if (selected && fonts_.semibold) ImGui::PopFont();
        ImGui::PopID();
    }

    // Bottom RAM Budget Card
    float availY = ImGui::GetContentRegionAvail().y;
    float cardH = 128.0f * scale;
    if (availY > cardH + 14 * scale) {
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + availY - cardH - 14 * scale);
    }

    ImGui::PushStyleColor(ImGuiCol_ChildBg, th.card);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * scale, 10 * scale));
    ImGui::BeginChild("##SideRamCard", ImVec2(btnW, cardH), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    {
        double wsMb = status.metrics.workingSetMb;
        ImVec4 healthCol = (wsMb < 35.0) ? th.success : (wsMb <= 50.0 ? th.warn : th.danger);
        if (fonts_.caption) ImGui::PushFont(fonts_.caption);
        ImGui::TextColored(th.textMuted, "Memory");
        ImGui::SameLine();
        ImGui::TextColored(healthCol, "%.1f / 50 MB", wsMb);
        if (fonts_.caption) ImGui::PopFont();

        float frac = static_cast<float>(std::clamp(wsMb / 50.0, 0.0, 1.0));
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, healthCol);
        ImGui::ProgressBar(frac, ImVec2(-1, 8 * scale), "");
        ImGui::PopStyleColor();

        if (fonts_.caption) ImGui::PushFont(fonts_.caption);
        ImGui::TextColored(th.textMuted, "CPU %.1f%%  |  %.0f FPS", status.metrics.cpuPercent, status.metrics.actualFps);
        if (fonts_.caption) ImGui::PopFont();

        if (ImGui::Button("Optimize RAM", ImVec2(-1, 28 * scale))) {
            engine_.RequestTrimMemory(true);
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    ImGui::EndGroup();
}

void AppUI::DrawLibraryPage(const EngineStatusSnapshot& status, const ThemeColors& th) {
    float scale = std::clamp(uiDpiScale_ * cfg_.uiScale, 0.85f, 2.25f);
    float availW = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Top Home Header + Small Dark/Bright Mode Button right on the Home Page
    ImGui::BeginGroup();
    if (fonts_.title) ImGui::PushFont(fonts_.title);
    ImGui::TextColored(th.textPrimary, "Wallpaper Library");
    if (fonts_.title) ImGui::PopFont();
    if (fonts_.caption) ImGui::PushFont(fonts_.caption);
    ImGui::TextColored(th.textMuted, "%zu items  |  Drag & drop MP4, MKV, WebM, GIF, or Images", cfg_.library.size());
    if (fonts_.caption) ImGui::PopFont();
    ImGui::EndGroup();

    // Right-aligned Theme Toggle + Add Buttons
    float themeBtnW = 92.0f * scale;
    float addBtnW = 118.0f * scale;
    float folderBtnW = 104.0f * scale;
    float totalRightW = themeBtnW + addBtnW + folderBtnW + 18 * scale;
    if (availW > totalRightW + 220 * scale) {
        ImGui::SameLine(ImGui::GetCursorPosX() + availW - totalRightW);
    } else {
        ImGui::Spacing();
    }

    // Small Theme Toggle Pill Button (Dark / Bright Mode) right on Home Page
    {
        ImVec2 tp = ImGui::GetCursorScreenPos();
        ImVec2 tsz(themeBtnW, 34 * scale);
        if (ImGui::InvisibleButton("##HomeThemeBtn", tsz)) {
            cfg_.darkMode = !cfg_.darkMode;
            ApplyCurrentTheme();
            SaveAndPushConfig(false);
            uiDirty_ = true;
            uiFramesWarmup_ = 3;
        }
        bool hov = ImGui::IsItemHovered();
        ImU32 bg = ImGui::ColorConvertFloat4ToU32(hov ? th.controlHover : th.controlBg);
        dl->AddRectFilled(tp, ImVec2(tp.x + tsz.x, tp.y + tsz.y), bg, tsz.y * 0.5f);
        dl->AddRect(tp, ImVec2(tp.x + tsz.x, tp.y + tsz.y), ImGui::ColorConvertFloat4ToU32(th.border), tsz.y * 0.5f);
        DrawSunMoonIcon(
            dl,
            ImVec2(tp.x + 17 * scale, tp.y + tsz.y * 0.5f),
            7.5f * scale,
            cfg_.darkMode,
            ImGui::ColorConvertFloat4ToU32(cfg_.darkMode ? ImVec4(0.98f, 0.78f, 0.30f, 1.0f) : th.accent),
            bg);
        const char* modeLbl = cfg_.darkMode ? "Bright" : "Dark";
        dl->AddText(
            ImVec2(tp.x + 31 * scale, tp.y + (tsz.y - ImGui::GetTextLineHeight()) * 0.5f),
            ImGui::ColorConvertFloat4ToU32(th.textPrimary),
            modeLbl);
        if (hov) {
            ImGui::SetTooltip("Switch between Dark and Bright mode");
        }
    }

    ImGui::SameLine(0, 8 * scale);
    ImGui::PushStyleColor(ImGuiCol_Button, th.accent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, th.accentHover);
    ImGui::PushStyleColor(ImGuiCol_Text, th.accentText);
    if (ImGui::Button("+ Add Media", ImVec2(addBtnW, 34 * scale))) {
        auto files = PickMediaFilesOutOfProcess();
        if (!files.empty()) ImportPaths(files, cfg_.activeWallpaperId.empty());
    }
    ImGui::PopStyleColor(3);

    ImGui::SameLine(0, 8 * scale);
    if (ImGui::Button("+ Folder", ImVec2(folderBtnW, 34 * scale))) {
        std::string folder = PickFolderOutOfProcess();
        if (!folder.empty()) {
            auto files = ScanFolderForMedia(folder);
            if (!files.empty()) ImportPaths(files, cfg_.activeWallpaperId.empty());
        }
    }

    ImGui::Spacing();

    // Active Wallpaper Quick Strip (with instant Resolution & Studio shortcuts)
    if (const WallpaperEntry* act = cfg_.FindWallpaper(status.activeWallpaperId)) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, th.card);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14 * scale, 10 * scale));
        ImGui::BeginChild("##HeroStrip", ImVec2(0, 58 * scale), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
        {
            if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
            ImGui::TextColored(th.accent, "Active:");
            ImGui::SameLine();
            ImGui::TextColored(th.textPrimary, "%s", act->name.c_str());
            if (fonts_.semibold) ImGui::PopFont();

            ImGui::SameLine();
            if (fonts_.caption) ImGui::PushFont(fonts_.caption);
            char resStr[96];
            if (status.activeRenderWidth > 0 && status.activeRenderHeight > 0) {
                std::snprintf(
                    resStr, sizeof(resStr), "Render %dx%d  |  %s",
                    status.activeRenderWidth, status.activeRenderHeight,
                    ResolutionPresetName(cfg_.resolutionPreset));
            } else {
                std::snprintf(resStr, sizeof(resStr), "%s", ResolutionPresetName(cfg_.resolutionPreset));
            }
            ImGui::TextColored(th.textMuted, "(%s)", resStr);
            if (fonts_.caption) ImGui::PopFont();

            float stripAvail = ImGui::GetContentRegionAvail().x;
            if (stripAvail > 240 * scale) {
                ImGui::SameLine(ImGui::GetWindowWidth() - 216 * scale);
                if (ImGui::Button("Resolution", ImVec2(96 * scale, 32 * scale))) {
                    activeTab_ = NavTab::Performance;
                }
                ImGui::SameLine();
                if (ImGui::Button("Customize", ImVec2(96 * scale, 32 * scale))) {
                    studioTargetId_ = act->id;
                    activeTab_ = NavTab::Studio;
                }
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }

    // Search & Filter Bar
    ImGui::SetNextItemWidth(240 * scale);
    ImGui::InputTextWithHint("##Search", "Search wallpapers...", searchBuf_, sizeof(searchBuf_));
    ImGui::SameLine();
    const char* filterNames[] = {"All", "Videos", "Images", "Favorites"};
    for (int f = 0; f < 4; ++f) {
        if (f > 0) ImGui::SameLine(0, 6 * scale);
        bool active = (static_cast<int>(libFilter_) == f);
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, th.accent);
            ImGui::PushStyleColor(ImGuiCol_Text, th.accentText);
        }
        if (ImGui::Button(filterNames[f], ImVec2(0, 32 * scale))) {
            libFilter_ = static_cast<LibFilter>(f);
        }
        if (active) ImGui::PopStyleColor(2);
    }

    ImGui::Spacing();

    std::vector<size_t> visible;
    for (size_t i = 0; i < cfg_.library.size(); ++i) {
        const auto& w = cfg_.library[i];
        if (!ContainsCaseInsensitive(w.name, searchBuf_)) continue;
        if (libFilter_ == LibFilter::Videos && w.kind != MediaKind::Video) continue;
        if (libFilter_ == LibFilter::Images && (w.kind != MediaKind::Image && w.kind != MediaKind::AnimatedGif)) continue;
        if (libFilter_ == LibFilter::Favorites && !w.favorite) continue;
        visible.push_back(i);
    }

    if (cfg_.library.empty()) {
        ImGui::BeginChild("##EmptyDropZone", ImVec2(0, 260 * scale), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::SetCursorPos(ImVec2(28 * scale, 56 * scale));
        ImGui::BeginGroup();
        if (fonts_.title) ImGui::PushFont(fonts_.title);
        ImGui::TextColored(th.accent, "Welcome to FeatherWall");
        if (fonts_.title) ImGui::PopFont();
        ImGui::Spacing();
        ImGui::TextWrapped("Drop any MP4, MKV, WebM, MOV, AVI, GIF, PNG, or JPG wallpaper here, or click '+ Add Media' above.");
        ImGui::Spacing();
        if (fonts_.caption) ImGui::PushFont(fonts_.caption);
        ImGui::TextColored(th.textMuted, "Engineered for < 50 MB RAM with hardware DXVA2/D3D11 zero-copy decoding.");
        if (fonts_.caption) ImGui::PopFont();
        ImGui::EndGroup();
        ImGui::EndChild();
        return;
    }

    if (visible.empty()) {
        ImGui::TextColored(th.textMuted, "No wallpapers match your filter.");
        if (ImGui::Button("Reset Filter")) {
            searchBuf_[0] = '\0';
            libFilter_ = LibFilter::All;
        }
        return;
    }

    // Single Smooth Scrollable Library Grid
    float gridAvailW = ImGui::GetContentRegionAvail().x;
    float minCardW = 248.0f * scale;
    int cols = std::max(1, static_cast<int>((gridAvailW + 14.0f * scale) / (minCardW + 14.0f * scale)));
    float gap = 14.0f * scale;
    float cardW = (gridAvailW - gap * (cols - 1) - 10.0f * scale) / static_cast<float>(cols);
    float thumbH = cardW * (9.0f / 16.0f);
    float cardH = thumbH + 94.0f * scale;

    std::string pendingApply;
    std::string pendingRemove;
    std::string pendingStudio;

    ImGui::BeginChild("##LibGridScroll", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollWithMouse);
    StepSmoothScroll("LibGrid", scale);

    for (size_t idx = 0; idx < visible.size(); ++idx) {
        size_t libIdx = visible[idx];
        WallpaperEntry& w = cfg_.library[libIdx];
        bool isActive = (w.id == status.activeWallpaperId);

        if (idx % static_cast<size_t>(cols) != 0) {
            ImGui::SameLine(0.0f, gap);
        }

        ImGui::PushID(w.id.c_str());
        if (isActive) {
            ImGui::PushStyleColor(ImGuiCol_Border, th.accent);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 2.0f);
        }
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8 * scale, 8 * scale));
        ImGui::BeginChild("##Card", ImVec2(cardW, cardH), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        {
            ImVec2 thumbPos = ImGui::GetCursorScreenPos();
            ImVec2 thumbSize(cardW - 16 * scale, thumbH);
            void* tex = GetOrLoadThumbnailTex(w);
            ImDrawList* cardDl = ImGui::GetWindowDrawList();
            if (tex) {
                cardDl->AddImageRounded(
                    static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(tex)),
                    thumbPos,
                    ImVec2(thumbPos.x + thumbSize.x, thumbPos.y + thumbSize.y),
                    ImVec2(0, 0), ImVec2(1, 1),
                    IM_COL32(255, 255, 255, 255),
                    8.0f);
            } else {
                cardDl->AddRectFilled(
                    thumbPos,
                    ImVec2(thumbPos.x + thumbSize.x, thumbPos.y + thumbSize.y),
                    ImGui::ColorConvertFloat4ToU32(th.controlBg),
                    8.0f);
                const char* kindTxt = (w.kind == MediaKind::Video) ? "VIDEO" : (w.kind == MediaKind::AnimatedGif ? "GIF" : "IMAGE");
                cardDl->AddText(ImVec2(thumbPos.x + 12 * scale, thumbPos.y + thumbSize.y * 0.45f), ImGui::ColorConvertFloat4ToU32(th.textMuted), kindTxt);
            }

            ImGui::InvisibleButton("##ThumbHit", thumbSize);
            if (ImGui::IsItemClicked()) {
                pendingApply = w.id;
            }
            if (ImGui::IsItemHovered()) {
                cardDl->AddRectFilled(thumbPos, ImVec2(thumbPos.x + thumbSize.x, thumbPos.y + thumbSize.y), IM_COL32(0, 0, 0, 55), 8.0f);
                cardDl->AddRect(thumbPos, ImVec2(thumbPos.x + thumbSize.x, thumbPos.y + thumbSize.y), ImGui::ColorConvertFloat4ToU32(th.accent), 8.0f, 0, 2.0f);
            }

            if (isActive) {
                cardDl->AddRectFilled(
                    ImVec2(thumbPos.x + 8 * scale, thumbPos.y + 8 * scale),
                    ImVec2(thumbPos.x + 68 * scale, thumbPos.y + 28 * scale),
                    ImGui::ColorConvertFloat4ToU32(th.accent),
                    6.0f);
                cardDl->AddText(ImVec2(thumbPos.x + 15 * scale, thumbPos.y + 10 * scale), IM_COL32(255, 255, 255, 255), "ACTIVE");
            }

            ImVec2 starCenter(thumbPos.x + thumbSize.x - 16 * scale, thumbPos.y + 16 * scale);
            ImGui::SetCursorScreenPos(ImVec2(starCenter.x - 12 * scale, starCenter.y - 12 * scale));
            if (ImGui::InvisibleButton("##FavBtn", ImVec2(24 * scale, 24 * scale))) {
                w.favorite = !w.favorite;
                SaveConfigFile(GetConfigFilePathUtf8(), cfg_);
            }
            cardDl->AddCircleFilled(starCenter, 11 * scale, IM_COL32(12, 16, 24, 185));
            DrawStarIcon(cardDl, starCenter, 7.0f * scale, w.favorite, w.favorite ? IM_COL32(255, 200, 60, 255) : IM_COL32(215, 224, 240, 220));

            ImGui::SetCursorPosY(thumbH + 14 * scale);
            if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
            ImGui::TextColored(th.textPrimary, "%s", w.name.c_str());
            if (fonts_.semibold) ImGui::PopFont();

            if (fonts_.caption) ImGui::PushFont(fonts_.caption);
            char meta[96];
            if (w.width > 0 && w.height > 0) {
                if (w.kind == MediaKind::Video && w.durationSec > 0.0) {
                    std::snprintf(meta, sizeof(meta), "%dx%d  |  %.0f fps  |  %s", w.width, w.height, w.fps > 0 ? w.fps : 30.0, FormatDuration(w.durationSec).c_str());
                } else {
                    std::snprintf(meta, sizeof(meta), "%dx%d  |  %s", w.width, w.height, w.kind == MediaKind::AnimatedGif ? "GIF" : "Image");
                }
            } else {
                std::snprintf(meta, sizeof(meta), "%s", w.kind == MediaKind::Video ? "Video" : (w.kind == MediaKind::AnimatedGif ? "GIF" : "Image"));
            }
            ImGui::TextColored(th.textMuted, "%s", meta);
            if (fonts_.caption) ImGui::PopFont();

            float innerBtnW = (cardW - 30 * scale) / 3.0f;
            if (isActive) {
                ImGui::PushStyleColor(ImGuiCol_Button, th.accent);
                ImGui::PushStyleColor(ImGuiCol_Text, th.accentText);
                if (ImGui::Button("Active", ImVec2(innerBtnW, 27 * scale))) {
                    pendingApply = w.id;
                }
                ImGui::PopStyleColor(2);
            } else {
                if (ImGui::Button("Apply", ImVec2(innerBtnW, 27 * scale))) {
                    pendingApply = w.id;
                }
            }
            ImGui::SameLine(0, 6 * scale);
            if (ImGui::Button("Studio", ImVec2(innerBtnW, 27 * scale))) {
                pendingStudio = w.id;
            }
            ImGui::SameLine(0, 6 * scale);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, th.danger);
            if (ImGui::Button("Remove", ImVec2(innerBtnW, 27 * scale))) {
                pendingRemove = w.id;
            }
            ImGui::PopStyleColor();
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        if (isActive) {
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        }
        ImGui::PopID();
    }
    ImGui::EndChild();

    if (!pendingApply.empty()) ApplyWallpaperById(pendingApply);
    if (!pendingStudio.empty()) {
        studioTargetId_ = pendingStudio;
        activeTab_ = NavTab::Studio;
    }
    if (!pendingRemove.empty()) RemoveWallpaperById(pendingRemove);
}

void AppUI::DrawStudioPage(const EngineStatusSnapshot&, const ThemeColors& th) {
    float scale = std::clamp(uiDpiScale_ * cfg_.uiScale, 0.85f, 2.25f);

    if (studioTargetId_.empty() || !cfg_.FindWallpaper(studioTargetId_)) {
        studioTargetId_ = cfg_.activeWallpaperId;
    }
    WallpaperEntry* wp = cfg_.FindWallpaper(studioTargetId_);
    if (!wp && !cfg_.library.empty()) {
        wp = &cfg_.library.front();
        studioTargetId_ = wp->id;
    }

    if (fonts_.title) ImGui::PushFont(fonts_.title);
    ImGui::TextColored(th.textPrimary, "Wallpaper Studio");
    if (fonts_.title) ImGui::PopFont();
    if (fonts_.caption) ImGui::PushFont(fonts_.caption);
    ImGui::TextColored(th.textMuted, "Real-time GPU shader adjustments with zero extra CPU or RAM overhead.");
    if (fonts_.caption) ImGui::PopFont();
    ImGui::Spacing();

    if (!wp) {
        ImGui::TextColored(th.textMuted, "Add a wallpaper in Home first to customize it.");
        return;
    }

    ImGui::SetNextItemWidth(300 * scale);
    if (ImGui::BeginCombo("##SelectStudioWp", wp->name.c_str())) {
        for (const auto& item : cfg_.library) {
            bool sel = (item.id == wp->id);
            if (ImGui::Selectable(item.name.c_str(), sel)) {
                studioTargetId_ = item.id;
                wp = cfg_.FindWallpaper(studioTargetId_);
            }
        }
        ImGui::EndCombo();
    }

    ImGui::SameLine();
    if (wp->id != cfg_.activeWallpaperId) {
        ImGui::PushStyleColor(ImGuiCol_Button, th.accent);
        ImGui::PushStyleColor(ImGuiCol_Text, th.accentText);
        if (ImGui::Button("Set Active", ImVec2(0, 32 * scale))) {
            ApplyWallpaperById(wp->id);
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
    }

    if (ImGui::Button("Reset All", ImVec2(100 * scale, 32 * scale))) {
        wp->fitMode = FitMode::Fill;
        wp->playbackSpeed = 1.0f;
        wp->loop = true;
        wp->adjustments = ColorAdjustments{};
        SaveAndPushConfig(false);
    }

    ImGui::Spacing();
    if (fonts_.caption) ImGui::PushFont(fonts_.caption);
    ImGui::TextColored(th.textMuted, "Mood Presets:");
    if (fonts_.caption) ImGui::PopFont();
    ImGui::SameLine();
    auto applyPreset = [&](float br, float co, float sa, float ga, float vig, float blur) {
        wp->adjustments.brightness = br;
        wp->adjustments.contrast = co;
        wp->adjustments.saturation = sa;
        wp->adjustments.gamma = ga;
        wp->adjustments.vignette = vig;
        wp->adjustments.blur = blur;
        wp->adjustments.hueShiftDeg = 0.0f;
        wp->adjustments.tintStrength = 0.0f;
        SaveAndPushConfig(false);
    };
    if (ImGui::Button("Natural")) applyPreset(0.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f);
    ImGui::SameLine();
    if (ImGui::Button("Cinematic")) applyPreset(-0.04f, 1.16f, 1.12f, 0.96f, 0.35f, 0.0f);
    ImGui::SameLine();
    if (ImGui::Button("Vibrant")) applyPreset(0.02f, 1.10f, 1.38f, 1.04f, 0.12f, 0.0f);
    ImGui::SameLine();
    if (ImGui::Button("Night Dim")) applyPreset(-0.14f, 0.96f, 0.85f, 0.86f, 0.45f, 0.0f);
    ImGui::SameLine();
    if (ImGui::Button("Frosted Blur")) applyPreset(-0.06f, 0.95f, 0.90f, 1.0f, 0.25f, 0.45f);

    ImGui::Spacing();
    bool changed = false;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * scale, 16 * scale));
    ImGui::BeginChild("##StudioPlaybackCard", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.accent, "Scaling & Playback");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();

        ImGui::Text("Scale / Fit Mode:");
        ImGui::SameLine();
        for (int m = 0; m < 5; ++m) {
            if (m > 0) ImGui::SameLine();
            bool sel = (static_cast<int>(wp->fitMode) == m);
            if (sel) {
                ImGui::PushStyleColor(ImGuiCol_Button, th.accent);
                ImGui::PushStyleColor(ImGuiCol_Text, th.accentText);
            }
            if (ImGui::Button(FitModeName(static_cast<FitMode>(m)), ImVec2(76 * scale, 28 * scale))) {
                wp->fitMode = static_cast<FitMode>(m);
                changed = true;
            }
            if (sel) ImGui::PopStyleColor(2);
        }

        ImGui::Spacing();
        if (ModernSliderFloat("Playback Speed", &wp->playbackSpeed, 0.25f, 2.0f, "%.2fx", th)) changed = true;

        if (ImGui::Checkbox("Loop Continuously", &wp->loop)) changed = true;
        ImGui::SameLine(0, 24 * scale);
        if (ImGui::Checkbox("Flip Horizontal", &wp->adjustments.flipH)) changed = true;
        ImGui::SameLine(0, 24 * scale);
        if (ImGui::Checkbox("Flip Vertical", &wp->adjustments.flipV)) changed = true;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    ImGui::Spacing();

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * scale, 16 * scale));
    ImGui::BeginChild("##StudioShaderCard", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.accent, "Color Grading & Atmosphere");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();

        float colW = std::max(180.0f, (ImGui::GetContentRegionAvail().x - 34 * scale) * 0.5f);
        ImGui::BeginChild("##ColLeft", ImVec2(colW, 0), ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        if (ModernSliderFloat("Brightness", &wp->adjustments.brightness, -0.5f, 0.5f, "%+.2f", th)) changed = true;
        if (ModernSliderFloat("Contrast", &wp->adjustments.contrast, 0.5f, 1.8f, "%.2f", th)) changed = true;
        if (ModernSliderFloat("Saturation", &wp->adjustments.saturation, 0.0f, 2.0f, "%.2f", th)) changed = true;
        if (ModernSliderFloat("Gamma", &wp->adjustments.gamma, 0.6f, 1.6f, "%.2f", th)) changed = true;
        ImGui::EndChild();

        ImGui::SameLine(0, 34 * scale);

        ImGui::BeginChild("##ColRight", ImVec2(colW, 0), ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        if (ModernSliderFloat("Hue Shift (deg)", &wp->adjustments.hueShiftDeg, -180.0f, 180.0f, "%.0f", th)) changed = true;
        if (ModernSliderFloat("Soft Blur", &wp->adjustments.blur, 0.0f, 1.0f, "%.2f", th)) changed = true;
        if (ModernSliderFloat("Vignette", &wp->adjustments.vignette, 0.0f, 1.0f, "%.2f", th)) changed = true;
        if (ModernSliderFloat("Tint Strength", &wp->adjustments.tintStrength, 0.0f, 0.85f, "%.2f", th)) changed = true;
        float tint[3] = {wp->adjustments.tintR, wp->adjustments.tintG, wp->adjustments.tintB};
        ImGui::SetNextItemWidth(colW);
        if (ImGui::ColorEdit3("Tint Color", tint)) {
            wp->adjustments.tintR = tint[0];
            wp->adjustments.tintG = tint[1];
            wp->adjustments.tintB = tint[2];
            changed = true;
        }
        ImGui::EndChild();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    if (changed) {
        SaveAndPushConfig(false);
    }
}

void AppUI::DrawDisplaysPage(const EngineStatusSnapshot& status, const ThemeColors& th) {
    float scale = std::clamp(uiDpiScale_ * cfg_.uiScale, 0.85f, 2.25f);

    if (fonts_.title) ImGui::PushFont(fonts_.title);
    ImGui::TextColored(th.textPrimary, "Multi-Monitor Layout");
    if (fonts_.title) ImGui::PopFont();
    ImGui::SameLine();
    if (ImGui::Button("Refresh Displays")) engine_.RefreshDisplays();
    ImGui::SameLine();
    if (ImGui::Button("Re-Attach Desktop")) engine_.TriggerReattachDesktop();
    ImGui::Spacing();

    bool modeChanged = false;
    for (int m = 0; m < 4; ++m) {
        if (m > 0) ImGui::SameLine();
        bool sel = (static_cast<int>(cfg_.multiMonitorMode) == m);
        if (sel) {
            ImGui::PushStyleColor(ImGuiCol_Button, th.accent);
            ImGui::PushStyleColor(ImGuiCol_Text, th.accentText);
        }
        if (ImGui::Button(MultiMonitorModeName(static_cast<MultiMonitorMode>(m)), ImVec2(0, 34 * scale))) {
            cfg_.multiMonitorMode = static_cast<MultiMonitorMode>(m);
            modeChanged = true;
        }
        if (sel) ImGui::PopStyleColor(2);
    }
    if (modeChanged) SaveAndPushConfig(true);

    ImGui::Spacing();

    ImGui::BeginChild("##MonitorCanvas", ImVec2(0, 178 * scale), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
        ImVec2 canvasPos = ImGui::GetCursorScreenPos();
        ImVec2 canvasSize = ImGui::GetContentRegionAvail();
        ImDrawList* dl = ImGui::GetWindowDrawList();

        if (!status.monitors.empty()) {
            int minX = status.monitors[0].rect.left, minY = status.monitors[0].rect.top;
            int maxX = status.monitors[0].rect.right, maxY = status.monitors[0].rect.bottom;
            for (const auto& mon : status.monitors) {
                minX = std::min(minX, mon.rect.left);
                minY = std::min(minY, mon.rect.top);
                maxX = std::max(maxX, mon.rect.right);
                maxY = std::max(maxY, mon.rect.bottom);
            }
            float vw = static_cast<float>(std::max(1, maxX - minX));
            float vh = static_cast<float>(std::max(1, maxY - minY));
            float pad = 20.0f * scale;
            float s = std::min((canvasSize.x - pad * 2) / vw, (canvasSize.y - pad * 2) / vh);
            float ox = canvasPos.x + (canvasSize.x - vw * s) * 0.5f;
            float oy = canvasPos.y + (canvasSize.y - vh * s) * 0.5f;

            for (size_t i = 0; i < status.monitors.size(); ++i) {
                const auto& mon = status.monitors[i];
                ImVec2 p0(ox + (mon.rect.left - minX) * s + 2, oy + (mon.rect.top - minY) * s + 2);
                ImVec2 p1(ox + (mon.rect.right - minX) * s - 2, oy + (mon.rect.bottom - minY) * s - 2);
                bool activeMon = (cfg_.multiMonitorMode != MultiMonitorMode::PrimaryOnly) || mon.isPrimary;
                ImU32 fill = activeMon
                    ? ImGui::ColorConvertFloat4ToU32(ImVec4(th.accent.x, th.accent.y, th.accent.z, 0.22f))
                    : ImGui::ColorConvertFloat4ToU32(th.controlBg);
                ImU32 border = activeMon ? ImGui::ColorConvertFloat4ToU32(th.accent) : ImGui::ColorConvertFloat4ToU32(th.border);
                dl->AddRectFilled(p0, p1, fill, 8.0f);
                dl->AddRect(p0, p1, border, 8.0f, 0, activeMon ? 2.0f : 1.0f);

                char txt[64];
                std::snprintf(txt, sizeof(txt), "#%zu  %dx%d%s", i + 1, mon.rect.Width(), mon.rect.Height(), mon.isPrimary ? " *" : "");
                dl->AddText(ImVec2(p0.x + 10, p0.y + 8), ImGui::ColorConvertFloat4ToU32(th.textPrimary), txt);
            }
        }
    }
    ImGui::EndChild();

    ImGui::Spacing();
    if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
    ImGui::TextColored(th.textPrimary, "Connected Displays");
    if (fonts_.semibold) ImGui::PopFont();
    ImGui::Spacing();

    for (size_t i = 0; i < status.monitors.size(); ++i) {
        const auto& mon = status.monitors[i];
        ImGui::PushID(mon.deviceName.c_str());
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14 * scale, 12 * scale));
        ImGui::BeginChild("##MonRow", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        {
            if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
            ImGui::TextColored(th.textPrimary, "%s  [%s]", mon.friendlyLabel.c_str(), mon.deviceName.c_str());
            if (fonts_.semibold) ImGui::PopFont();

            if (fonts_.caption) ImGui::PushFont(fonts_.caption);
            int rw = 0, rh = 0;
            ComputeScaledRenderSize(mon.rect.Width(), mon.rect.Height(), cfg_.resolutionPreset, cfg_.resolutionScalePct, rw, rh);
            ImGui::TextColored(th.textMuted, "DPI: %d (%.0f%%)  |  Position: (%d, %d)  |  Render Output: %dx%d",
                               mon.dpi, (mon.dpi / 96.0f) * 100.0f, mon.rect.left, mon.rect.top, rw, rh);
            if (fonts_.caption) ImGui::PopFont();

            if (cfg_.multiMonitorMode == MultiMonitorMode::PerMonitor) {
                std::string curId = cfg_.activeWallpaperId;
                for (const auto& b : cfg_.monitorBindings) {
                    if (b.deviceName == mon.deviceName && !b.wallpaperId.empty()) {
                        curId = b.wallpaperId;
                        break;
                    }
                }
                const auto* curWp = cfg_.FindWallpaper(curId);
                ImGui::SetNextItemWidth(260 * scale);
                if (ImGui::BeginCombo("Assigned Wallpaper", curWp ? curWp->name.c_str() : "Follow Active")) {
                    for (const auto& item : cfg_.library) {
                        if (ImGui::Selectable(item.name.c_str(), item.id == curId)) {
                            bool found = false;
                            for (auto& b : cfg_.monitorBindings) {
                                if (b.deviceName == mon.deviceName) {
                                    b.wallpaperId = item.id;
                                    found = true;
                                }
                            }
                            if (!found) cfg_.monitorBindings.push_back({mon.deviceName, item.id});
                            SaveAndPushConfig(true);
                        }
                    }
                    ImGui::EndCombo();
                }
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::Spacing();
        ImGui::PopID();
    }
}

void AppUI::DrawPerformancePage(const EngineStatusSnapshot& status, const ThemeColors& th) {
    float scale = std::clamp(uiDpiScale_ * cfg_.uiScale, 0.85f, 2.25f);

    if (fonts_.title) ImGui::PushFont(fonts_.title);
    ImGui::TextColored(th.textPrimary, "Performance, Resolution & RAM Guard");
    if (fonts_.title) ImGui::PopFont();
    ImGui::Spacing();

    // Live Telemetry Card
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * scale, 15 * scale));
    ImGui::BeginChild("##PerfTelemetryCard", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
        double wsMb = status.metrics.workingSetMb;
        double privMb = status.metrics.privateBytesMb;
        double peakMb = status.metrics.peakWorkingSetMb;
        ImVec4 healthCol = (wsMb < 35.0) ? th.success : (wsMb <= 50.0 ? th.warn : th.danger);

        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(healthCol, "Working Set: %.2f MB", wsMb);
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::SameLine(0, 22 * scale);
        ImGui::Text("Private Commit: %.2f MB", privMb);
        ImGui::SameLine(0, 22 * scale);
        ImGui::Text("Peak: %.2f MB", peakMb);
        ImGui::SameLine(0, 22 * scale);
        ImGui::Text("CPU: %.2f%%  |  %.1f FPS", status.metrics.cpuPercent, status.metrics.actualFps);

        ImGui::Spacing();
        if (!status.metrics.ramHistoryMb.empty()) {
            ImGui::PlotLines(
                "##RamSpark",
                status.metrics.ramHistoryMb.data(),
                static_cast<int>(status.metrics.ramHistoryMb.size()),
                0,
                "Working Set History (0 - 55 MB Scale)",
                0.0f,
                55.0f,
                ImVec2(-1, 64 * scale));
        }

        if (ImGui::Button("Trim RAM (Gentle)", ImVec2(160 * scale, 30 * scale))) {
            engine_.RequestTrimMemory(false);
        }
        ImGui::SameLine();
        if (ImGui::Button("Deep Trim RAM + GPU", ImVec2(180 * scale, 30 * scale))) {
            engine_.RequestTrimMemory(true);
        }
        ImGui::SameLine();
        if (fonts_.caption) ImGui::PushFont(fonts_.caption);
        ImGui::TextColored(th.textMuted, "Hiding to tray frees UI swapchain & thumbnail textures (~6-10 MB).");
        if (fonts_.caption) ImGui::PopFont();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    ImGui::Spacing();

    // Resolution & Quality Card
    bool changed = false;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * scale, 15 * scale));
    ImGui::BeginChild("##PerfResolutionCard", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.accent, "Output Render Resolution & FPS");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();

        if (fonts_.caption) ImGui::PushFont(fonts_.caption);
        ImGui::TextColored(th.textMuted, "Lower render resolution slashes GPU fillrate & VRAM using hardware DWM upscaling.");
        if (fonts_.caption) ImGui::PopFont();
        ImGui::Spacing();

        const char* resNames[] = {"Native (100%)", "1080p", "900p", "720p Eco", "540p Ultra", "Custom %"};
        for (int r = 0; r < 6; ++r) {
            if (r > 0) ImGui::SameLine();
            bool sel = (static_cast<int>(cfg_.resolutionPreset) == r);
            if (sel) {
                ImGui::PushStyleColor(ImGuiCol_Button, th.accent);
                ImGui::PushStyleColor(ImGuiCol_Text, th.accentText);
            }
            if (ImGui::Button(resNames[r], ImVec2(0, 30 * scale))) {
                cfg_.resolutionPreset = static_cast<ResolutionPreset>(r);
                changed = true;
            }
            if (sel) ImGui::PopStyleColor(2);
        }

        if (cfg_.resolutionPreset == ResolutionPreset::CustomScale) {
            ImGui::Spacing();
            float pct = static_cast<float>(cfg_.resolutionScalePct);
            if (ModernSliderFloat("Custom Resolution Scale (%)", &pct, 40.0f, 100.0f, "%.0f%%", th)) {
                cfg_.resolutionScalePct = static_cast<int>(std::lround(pct));
                changed = true;
            }
        }

        if (!status.monitors.empty()) {
            const auto& pm = status.monitors.front();
            int rw = 0, rh = 0;
            ComputeScaledRenderSize(pm.rect.Width(), pm.rect.Height(), cfg_.resolutionPreset, cfg_.resolutionScalePct, rw, rh);
            double vramSavedPct = 100.0 * (1.0 - (static_cast<double>(rw) * rh) / std::max(1.0, static_cast<double>(pm.rect.Width()) * pm.rect.Height()));
            if (fonts_.caption) ImGui::PushFont(fonts_.caption);
            ImGui::TextColored(th.textMuted, "Primary display %dx%d -> Rendering at %dx%d (%.0f%% less GPU pixel work)",
                               pm.rect.Width(), pm.rect.Height(), rw, rh, std::max(0.0, vramSavedPct));
            if (fonts_.caption) ImGui::PopFont();
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::Text("FPS Limit:");
        ImGui::SameLine();
        const int fpsVals[] = {15, 24, 30, 60, 0};
        const char* fpsLabels[] = {"15 FPS", "24 FPS", "30 FPS (Optimal)", "60 FPS", "Native"};
        for (int i = 0; i < 5; ++i) {
            if (i > 0) ImGui::SameLine();
            bool sel = (cfg_.fpsLimit == fpsVals[i]);
            if (sel) {
                ImGui::PushStyleColor(ImGuiCol_Button, th.accent);
                ImGui::PushStyleColor(ImGuiCol_Text, th.accentText);
            }
            if (ImGui::Button(fpsLabels[i], ImVec2(0, 28 * scale))) {
                cfg_.fpsLimit = fpsVals[i];
                changed = true;
            }
            if (sel) ImGui::PopStyleColor(2);
        }

        ImGui::Spacing();
        const char* decModes[] = {"Auto (Hardware DXVA/D3D11 First)", "Hardware Decode Only", "Software Fallback"};
        int dm = static_cast<int>(cfg_.decodePreference);
        ImGui::SetNextItemWidth(290 * scale);
        if (ImGui::Combo("Video Decode Mode", &dm, decModes, 3)) {
            cfg_.decodePreference = static_cast<DecodePreference>(dm);
            SaveAndPushConfig(true);
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    ImGui::Spacing();

    // Auto-Pause & Eco Rules Card
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * scale, 15 * scale));
    ImGui::BeginChild("##PerfRulesCard", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.accent, "Auto-Pause & Eco Memory Rules");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();

        if (SettingRowToggle("Eco Auto-Trim Memory", "Releases unused OS & GPU driver pages on load, pause, and tray hide.", &cfg_.ecoTrimMemory, th, fonts_)) changed = true;
        if (SettingRowToggle("Unload Audio Engine When Muted", "Completely deselects audio decoder & shuts down WASAPI when muted.", &cfg_.unloadAudioWhenMuted, th, fonts_)) changed = true;
        if (SettingRowToggle("Pause on Fullscreen App / Game", "Stops decoding immediately when a fullscreen game or video runs.", &cfg_.pauseOnFullscreen, th, fonts_)) changed = true;
        if (SettingRowToggle("Pause on Maximized Window", "Pauses wallpaper whenever any window is maximized.", &cfg_.pauseOnMaximized, th, fonts_)) changed = true;
        if (SettingRowToggle("Pause When Desktop Covered", "Pauses when windows cover >= 94% of your primary desktop.", &cfg_.pauseOnDesktopCovered, th, fonts_)) changed = true;
        if (SettingRowToggle("Pause on Windows Battery Saver", "Automatically pauses playback when Windows Battery Saver is active.", &cfg_.pauseOnBatterySaver, th, fonts_)) changed = true;
        if (SettingRowToggle("Pause Whenever on Battery Power", "Stops animated playback anytime laptop is unplugged.", &cfg_.pauseOnBattery, th, fonts_)) changed = true;
        if (SettingRowToggle("Pause on Lock Screen / Remote Desktop", "Pauses playback while workstation is locked or over RDP.", &cfg_.pauseOnRemoteOrLock, th, fonts_)) changed = true;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    if (changed) SaveAndPushConfig(false);
}

void AppUI::DrawSettingsPage(const EngineStatusSnapshot&, const ThemeColors& th) {
    float scale = std::clamp(uiDpiScale_ * cfg_.uiScale, 0.85f, 2.25f);
    bool changed = false;

    if (fonts_.title) ImGui::PushFont(fonts_.title);
    ImGui::TextColored(th.textPrimary, "Settings");
    if (fonts_.title) ImGui::PopFont();
    ImGui::Spacing();

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * scale, 15 * scale));
    ImGui::BeginChild("##SettingsCard", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.accent, "System & Startup");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();

        if (SettingRowToggle("Run on Windows Startup", "Launches FeatherWall minimized to tray at Windows sign-in.", &cfg_.runAtStartup, th, fonts_)) {
            SetRunAtStartup(cfg_.runAtStartup);
            changed = true;
        }
        if (SettingRowToggle("Start Minimized to Tray", "Starts directly in desktop playback with 0 MB UI memory.", &cfg_.startMinimized, th, fonts_)) changed = true;
        if (SettingRowToggle("Minimize to Tray on Window Close", "Destroys UI swapchain & thumbnails when closing window.", &cfg_.minimizeToTrayOnClose, th, fonts_)) changed = true;
        if (SettingRowToggle("Restore Static Desktop Wallpaper on Exit", "Refreshes original Windows background cleanly on quit.", &cfg_.restoreStaticWallpaperOnExit, th, fonts_)) changed = true;

        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.accent, "Playlist & Automation");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();
        if (SettingRowToggle("Enable Playlist Auto-Advance", "Cycles automatically through your saved wallpaper library.", &cfg_.playlistEnabled, th, fonts_)) changed = true;
        if (SettingRowToggle("Shuffle Playlist Order", "Selects random next wallpapers when advancing.", &cfg_.playlistShuffle, th, fonts_)) changed = true;

        const int ivals[] = {0, 30, 60, 300, 900, 1800, 3600};
        const char* ilabels[] = {"On Video End", "Every 30 Seconds", "Every 1 Minute", "Every 5 Minutes", "Every 15 Minutes", "Every 30 Minutes", "Every 1 Hour"};
        int curIvalIdx = 0;
        for (int i = 0; i < 7; ++i) {
            if (cfg_.playlistIntervalSec == ivals[i]) { curIvalIdx = i; break; }
        }
        ImGui::SetNextItemWidth(230 * scale);
        if (ImGui::Combo("Playlist Advance Timing", &curIvalIdx, ilabels, 7)) {
            cfg_.playlistIntervalSec = ivals[curIvalIdx];
            changed = true;
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.accent, "Appearance & Hotkeys");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();

        if (SettingRowToggle("Dark Mode Theme", "Switch between obsidian dark and crisp bright mode.", &cfg_.darkMode, th, fonts_)) {
            ApplyCurrentTheme();
            changed = true;
        }
        if (SettingRowToggle("Global Hotkeys (Ctrl+Alt+P / N / M)", "Pause/Resume (P), Next Wallpaper (N), Mute/Unmute (M).", &cfg_.hotkeysEnabled, th, fonts_)) {
            if (cfg_.hotkeysEnabled) RegisterGlobalHotkeys();
            else UnregisterGlobalHotkeys();
            changed = true;
        }

        ImGui::Text("Accent Color:");
        struct PresetCol { const char* name; float r, g, b; };
        const PresetCol presets[] = {
            {"Azure", 0.22f, 0.58f, 0.98f},
            {"Emerald", 0.14f, 0.78f, 0.52f},
            {"Violet", 0.56f, 0.38f, 0.98f},
            {"Coral", 0.94f, 0.35f, 0.44f},
            {"Amber", 0.94f, 0.64f, 0.18f}
        };
        for (int i = 0; i < 5; ++i) {
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(presets[i].r, presets[i].g, presets[i].b, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 255, 255, 255));
            if (ImGui::Button(presets[i].name, ImVec2(72 * scale, 28 * scale))) {
                cfg_.accentR = presets[i].r;
                cfg_.accentG = presets[i].g;
                cfg_.accentB = presets[i].b;
                ApplyCurrentTheme();
                changed = true;
            }
            ImGui::PopStyleColor(2);
        }

        float customCol[3] = {cfg_.accentR, cfg_.accentG, cfg_.accentB};
        ImGui::SetNextItemWidth(220 * scale);
        if (ImGui::ColorEdit3("Custom Accent", customCol)) {
            cfg_.accentR = customCol[0];
            cfg_.accentG = customCol[1];
            cfg_.accentB = customCol[2];
            ApplyCurrentTheme();
            changed = true;
        }

        if (ModernSliderFloat("UI Scale", &cfg_.uiScale, 0.85f, 1.50f, "%.2fx", th)) {
            fontRebuildPending_ = true;
            ApplyCurrentTheme();
            changed = true;
        }

        ImGui::Separator();
        ImGui::Spacing();

        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.accent, "Maintenance & Installation");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();

        if (ImGui::Button("Open Config Folder", ImVec2(160 * scale, 32 * scale))) {
            ShellExecuteW(nullptr, L"open", GetAppDataDirW().c_str(), nullptr, nullptr, SW_SHOWDEFAULT);
        }
        ImGui::SameLine();
        if (ImGui::Button("Open Cache Folder", ImVec2(155 * scale, 32 * scale))) {
            ShellExecuteW(nullptr, L"open", (GetLocalCacheDirW() + L"\\thumbs").c_str(), nullptr, nullptr, SW_SHOWDEFAULT);
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset Defaults", ImVec2(130 * scale, 32 * scale))) {
            auto lib = std::move(cfg_.library);
            std::string act = cfg_.activeWallpaperId;
            cfg_ = AppConfig{};
            cfg_.library = std::move(lib);
            cfg_.activeWallpaperId = std::move(act);
            fontRebuildPending_ = true;
            ApplyCurrentTheme();
            changed = true;
        }
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, th.danger);
        ImGui::PushStyleColor(ImGuiCol_Text, th.accentText);
        if (ImGui::Button("Quit FeatherWall", ImVec2(145 * scale, 32 * scale))) {
            quitting_ = true;
            PostQuitMessage(0);
        }
        ImGui::PopStyleColor(2);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    if (changed) SaveAndPushConfig(false);
}

void AppUI::DrawDiagnosticsPage(const EngineStatusSnapshot& status, const ThemeColors& th) {
    float scale = std::clamp(uiDpiScale_ * cfg_.uiScale, 0.85f, 2.25f);

    if (fonts_.title) ImGui::PushFont(fonts_.title);
    ImGui::TextColored(th.textPrimary, "Engine Diagnostics");
    if (fonts_.title) ImGui::PopFont();
    ImGui::Spacing();

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * scale, 15 * scale));
    ImGui::BeginChild("##DiagCard", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.accent, "Windows Desktop Compositor & Pipeline");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();

        ImGui::BulletText("Desktop Host Mode: %s", status.desktopLayoutName.c_str());
        ImGui::BulletText("SwapChain Backend: %s", status.directCompositionActive ? "DirectComposition (WS_EX_NOREDIRECTIONBITMAP)" : "DXGI HWND SwapChain");
        ImGui::BulletText("GPU Adapter: %s (%.0f MB Dedicated VRAM)", status.gpuAdapterName.c_str(), status.gpuDedicatedVramMb);
        ImGui::BulletText("Active Render Output: %dx%d (%s)", status.activeRenderWidth, status.activeRenderHeight, ResolutionPresetName(cfg_.resolutionPreset));
        ImGui::BulletText("Hardware Decode Active: %s", status.primaryMedia.isHardwareDecoded ? "Yes (DXVA2 / D3D11 Zero-Copy)" : "No (Software / Static)");
        ImGui::BulletText("Media Pixel Format: %s", status.primaryMedia.pixelFormatName.empty() ? "None" : status.primaryMedia.pixelFormatName.c_str());
        ImGui::BulletText("Source Resolution: %dx%d @ %.2f FPS", status.primaryMedia.width, status.primaryMedia.height, status.primaryMedia.sourceFps);
        ImGui::BulletText("Working Set RAM: %.2f MB  |  Private Commit: %.2f MB  |  Peak: %.2f MB",
                          status.metrics.workingSetMb, status.metrics.privateBytesMb, status.metrics.peakWorkingSetMb);
        ImGui::BulletText("Auto-Pause Status: %s", status.ecoPaused ? status.ecoPauseReason.c_str() : "Active (Unoccluded)");
        if (!status.primaryMedia.errorMessage.empty()) {
            ImGui::TextColored(th.danger, "Last Decoder Note: %s", status.primaryMedia.errorMessage.c_str());
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (ImGui::Button("Re-Attach Desktop Host", ImVec2(190 * scale, 32 * scale))) {
            engine_.TriggerReattachDesktop();
        }
        ImGui::SameLine();
        if (ImGui::Button("Copy Diagnostics Report", ImVec2(195 * scale, 32 * scale))) {
            char buf[1024];
            std::snprintf(
                buf, sizeof(buf),
                "FeatherWall Diagnostics\nLayout: %s\nDirectComposition: %s\nGPU: %s (%.0f MB VRAM)\n"
                "Render Output: %dx%d (%s)\nHW Decode: %s | Format: %s | Source: %dx%d @ %.2f FPS\n"
                "RAM Working Set: %.2f MB | Private: %.2f MB | Peak: %.2f MB | CPU: %.2f%%\n",
                status.desktopLayoutName.c_str(),
                status.directCompositionActive ? "Yes" : "No",
                status.gpuAdapterName.c_str(),
                status.gpuDedicatedVramMb,
                status.activeRenderWidth, status.activeRenderHeight,
                ResolutionPresetName(cfg_.resolutionPreset),
                status.primaryMedia.isHardwareDecoded ? "Yes" : "No",
                status.primaryMedia.pixelFormatName.c_str(),
                status.primaryMedia.width, status.primaryMedia.height, status.primaryMedia.sourceFps,
                status.metrics.workingSetMb, status.metrics.privateBytesMb, status.metrics.peakWorkingSetMb,
                status.metrics.cpuPercent);
            ImGui::SetClipboardText(buf);
            diagCopyNotice_ = "Copied to clipboard!";
        }
        if (!diagCopyNotice_.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(th.success, "%s", diagCopyNotice_.c_str());
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void AppUI::DrawTransportBar(const EngineStatusSnapshot& status, const ThemeColors& th) {
    float scale = std::clamp(uiDpiScale_ * cfg_.uiScale, 0.85f, 2.25f);
    WallpaperEntry* wp = cfg_.FindWallpaper(cfg_.activeWallpaperId);

    ImGui::SetCursorPos(ImVec2(18 * scale, 14 * scale));
    ImGui::BeginGroup();

    ImGui::BeginGroup();
    if (wp) {
        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.textPrimary, "%s", wp->name.c_str());
        if (fonts_.semibold) ImGui::PopFont();
        const char* stateTxt = status.ecoPaused ? status.ecoPauseReason.c_str()
                             : (status.manuallyPaused ? "Paused" : (status.primaryMedia.isHardwareDecoded ? "HW DX11" : "Active"));
        if (fonts_.caption) ImGui::PushFont(fonts_.caption);
        ImGui::TextColored(th.textMuted, "%s  |  %dx%d", stateTxt, status.primaryMedia.width, status.primaryMedia.height);
        if (fonts_.caption) ImGui::PopFont();
    } else {
        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.textPrimary, "No Active Wallpaper");
        if (fonts_.semibold) ImGui::PopFont();
        if (fonts_.caption) ImGui::PushFont(fonts_.caption);
        ImGui::TextColored(th.textMuted, "Select or drop a video / image");
        if (fonts_.caption) ImGui::PopFont();
    }
    ImGui::EndGroup();

    ImGui::SameLine(270 * scale);

    ImGui::BeginGroup();
    ImVec2 iconSz(34 * scale, 34 * scale);
    if (VectorIconButton("PrevBtn", iconSz, 0, th)) {
        engine_.StepPlaylistPrev();
    }
    ImGui::SameLine(0, 8 * scale);
    if (VectorIconButton("PlayPauseBtn", ImVec2(40 * scale, 34 * scale), 1, th, true, status.manuallyPaused)) {
        engine_.ToggleManualPaused();
    }
    ImGui::SameLine(0, 8 * scale);
    if (VectorIconButton("NextBtn", iconSz, 2, th)) {
        engine_.StepPlaylistNext(true);
    }
    ImGui::SameLine(0, 8 * scale);
    if (VectorIconButton("StopBtn", iconSz, 3, th)) {
        cfg_.activeWallpaperId.clear();
        SaveAndPushConfig(true);
    }

    if (wp && status.primaryMedia.isVideo && status.primaryMedia.durationSec > 0.1) {
        ImGui::SameLine(0, 16 * scale);
        float cur = static_cast<float>(status.primaryMedia.currentTimeSec);
        float dur = static_cast<float>(status.primaryMedia.durationSec);
        float scrubW = std::max(120.0f, ImGui::GetContentRegionAvail().x - 265 * scale);
        ImGui::SetNextItemWidth(scrubW);
        char overlay[48];
        std::snprintf(overlay, sizeof(overlay), "%s / %s", FormatDuration(cur).c_str(), FormatDuration(dur).c_str());
        if (ImGui::SliderFloat("##Seek", &cur, 0.0f, dur, overlay)) {
            engine_.SeekPrimary(cur);
        }
    }
    ImGui::EndGroup();

    if (wp) {
        float rightW = 240.0f * scale;
        float rightX = ImGui::GetWindowWidth() - rightW - 16 * scale;
        if (rightX > 520 * scale) {
            ImGui::SameLine(rightX);
            ImGui::BeginGroup();
            if (VectorIconButton("MuteBtn", iconSz, 4, th, false, wp->muted)) {
                wp->muted = !wp->muted;
                SaveAndPushConfig(false);
            }
            ImGui::SameLine(0, 8 * scale);
            ImGui::SetNextItemWidth(100 * scale);
            int volPct = static_cast<int>(wp->volume * 100.0f + 0.5f);
            if (ImGui::SliderInt("##Vol", &volPct, 0, 100, "%d%%")) {
                wp->volume = static_cast<float>(volPct) / 100.0f;
                if (volPct > 0 && wp->muted) wp->muted = false;
                SaveAndPushConfig(false);
            }
            ImGui::SameLine(0, 8 * scale);
            if (ImGui::Button("Tray", ImVec2(58 * scale, 34 * scale))) {
                HideToTray();
            }
            ImGui::EndGroup();
        }
    }

    ImGui::EndGroup();
}

void AppUI::Shutdown() {
    CloseUiWindow();
    UnregisterGlobalHotkeys();
    DestroyTrayIcon();
    if (wtsRegistered_ && trayHostHwnd_) {
        if (HMODULE wts = GetModuleHandleW(L"wtsapi32.dll")) {
            using PFN_WTSUnreg = BOOL(WINAPI*)(HWND);
            if (auto fn = reinterpret_cast<PFN_WTSUnreg>(reinterpret_cast<void*>(GetProcAddress(wts, "WTSUnRegisterSessionNotification")))) {
                fn(trayHostHwnd_);
            }
        }
        wtsRegistered_ = false;
    }
    if (trayHostHwnd_) {
        DestroyWindow(trayHostHwnd_);
        trayHostHwnd_ = nullptr;
    }
    if (trayIcon_) {
        DestroyIcon(trayIcon_);
        trayIcon_ = nullptr;
    }
    if (appIconBig_) {
        DestroyIcon(appIconBig_);
        appIconBig_ = nullptr;
    }
}

} // namespace luminawall

#else

namespace luminawall {
AppUI::AppUI(AppConfig& cfg, WallpaperEngine& engine) : cfg_(cfg), engine_(engine) {}
AppUI::~AppUI() = default;
bool AppUI::Initialize(bool) { return true; }
int AppUI::RunMessageLoop() { return 0; }
void AppUI::Shutdown() {}
void AppUI::ShowMainWindow() {}
void AppUI::HideToTray() {}
void AppUI::ImportPaths(const std::vector<std::string>&, bool) {}
void AppUI::ApplyWallpaperById(const std::string&) {}
void AppUI::RemoveWallpaperById(const std::string&) {}
void AppUI::SaveAndPushConfig(bool) {}
} // namespace luminawall

#endif
