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
#include <chrono>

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

void EllipsizedText(const std::string& text, float width) {
    ImVec2 start = ImGui::GetCursorScreenPos();
    ImVec2 end(start.x + width, start.y + ImGui::GetTextLineHeight());
    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), start, end, end.x, end.x,
                              text.data(), text.data() + text.size(), nullptr);
    ImGui::Dummy({width, ImGui::GetTextLineHeight()});
    if (ImGui::IsItemHovered() && ImGui::CalcTextSize(text.c_str()).x > width) ImGui::SetTooltip("%s", text.c_str());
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
        dl->AddConcavePolyFilled(pts, 10, col);
    } else {
        dl->AddPolyline(pts, 10, col, ImDrawFlags_Closed, 1.5f);
    }
}

bool VectorIconButton(const char* id, ImVec2 size, int kind, const ThemeColors& th, bool primary = false, bool activeState = false) {
    ImGui::PushID(id);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##vbtn", size, ImGuiButtonFlags_EnableNav);
    const char* tips[] = {"Previous wallpaper", activeState ? "Resume" : "Pause", "Next wallpaper",
                          "Stop wallpaper", activeState ? "Unmute" : "Mute"};
    ImGui::SetItemTooltip("%s", tips[kind]);
    bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImU32 bg = primary
        ? ImGui::ColorConvertFloat4ToU32(hov ? th.textMuted : th.textPrimary)
        : ImGui::ColorConvertFloat4ToU32(hov ? th.controlHover : th.sidebar);
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), bg, size.y * 0.45f);
    ImU32 fg = ImGui::GetColorU32(primary ? th.canvas : th.textPrimary);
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

    bool clicked = ImGui::InvisibleButton("##toggle", ImVec2(w, h), ImGuiButtonFlags_EnableNav);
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
    float switchW = ImGui::GetFrameHeight() * 0.74f * 1.85f;
    ImGui::PushTextWrapPos(startPos.x + avail - switchW - ImGui::GetFontSize());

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

    ImGui::PopTextWrapPos();
    float endY = ImGui::GetCursorPosY();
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
    trayIcon_ = static_cast<HICON>(LoadImageW(hInst_, MAKEINTRESOURCEW(101), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    appIconBig_ = static_cast<HICON>(LoadImageW(hInst_, MAKEINTRESOURCEW(101), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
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
    AppendMenuW(resMenu, MF_STRING | (cfg_.resolutionPreset == ResolutionPreset::Native ? MF_CHECKED : 0), ID_TRAY_RES_NATIVE, L"Native");
    AppendMenuW(resMenu, MF_STRING | (cfg_.resolutionPreset == ResolutionPreset::Cap1080p ? MF_CHECKED : 0), ID_TRAY_RES_1080, L"1080p Cap");
    AppendMenuW(resMenu, MF_STRING | (cfg_.resolutionPreset == ResolutionPreset::Cap720p ? MF_CHECKED : 0), ID_TRAY_RES_720, L"720p");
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

float AppUI::UiScale() const {
    // Keep a usable logical viewport on small screens and at high DPI.
    float fit = std::floor(std::min(uiWidth_ / 690.0f, uiHeight_ / 465.0f) * 20) / 20;
    return std::clamp(std::min(uiDpiScale_ * cfg_.uiScale, fit), 0.85f, 2.25f);
}

void AppUI::ApplyCurrentTheme() {
    if (uiHwnd_ && IsWindow(uiHwnd_)) {
        BOOL dark = cfg_.darkMode ? TRUE : FALSE;
        DwmSetWindowAttribute(uiHwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    }
    if (!imguiReady_) return;
    float totalScale = UiScale();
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

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int sx = work.right - work.left;
    const int sy = work.bottom - work.top;
    uiWidth_ = std::clamp(sx - 80, 700, 1160);
    uiHeight_ = std::clamp(sy - 100, 470, 740);

    RECT wr{0, 0, uiWidth_, uiHeight_};
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);


    int wx = work.left + std::max<int>(0, static_cast<int>(sx - (wr.right - wr.left)) / 2);
    int wy = work.top + std::max<int>(0, static_cast<int>(sy - (wr.bottom - wr.top)) / 2);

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

    LoadModernFonts(io, UiScale(), fonts_);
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
    if (savePending_) SaveConfigFile(GetConfigFilePathUtf8(), cfg_);
    savePending_ = false;
    ClearThumbnailCache();
    std::vector<size_t>().swap(filtered_);
    filterDirty_ = true;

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
    const float previousScale = UiScale();
    uiWidth_ = w;
    uiHeight_ = h;
    if (previousScale != UiScale()) {
        fontRebuildPending_ = true;
        themePending_ = true;
    }
    uiDirty_ = true;
}

LRESULT AppUI::HandleWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_GETMINMAXINFO: {
            auto* limits = reinterpret_cast<MINMAXINFO*>(lParam);
            limits->ptMinTrackSize = {720, 520};
            return 0;
        }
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
            themePending_ = true;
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
                if (hidePending_) {
                    hidePending_ = false;
                    HideToTray();
                }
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
        LoadModernFonts(io, UiScale(), fonts_);
        engine_.Renderer().LockContext();
        ImGui_ImplDX11_InvalidateDeviceObjects();
        ImGui_ImplDX11_CreateDeviceObjects();
        engine_.Renderer().UnlockContext();
    }

    if (themePending_) {
        themePending_ = false;
        ApplyCurrentTheme();
    }
    CollectPreview();
    loadsRemaining_ = 4;

    engine_.Renderer().LockContext();
    ImGui_ImplDX11_NewFrame();
    engine_.Renderer().UnlockContext();

    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    DrawMainLayout();

    if (savePending_ && !ImGui::IsAnyItemActive()) {
        SaveConfigFile(GetConfigFilePathUtf8(), cfg_);
        savePending_ = false;
    }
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

    // Keep the visible set and a small buffer for scrolling back. ImGui holds
    // raw texture pointers until RenderDrawData has consumed this frame.
    if (thumbCache_.size() > 40) {
        const int frame = ImGui::GetFrameCount();
        std::erase_if(thumbCache_, [frame](const auto& pair) {
            return pair.second.lastFrame < frame;
        });
    }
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

void AppUI::CollectPreview() {
    if (!preview_.valid() || preview_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    auto result = preview_.get();
    generatingId_.clear();
    auto* entry = cfg_.FindWallpaper(result.id);
    if (!entry || entry->path != result.path) return;
    if (!result.success) {
        // A missing codec or file should not launch a process on every redraw.
        thumbCache_[result.id].lastFrame = ImGui::GetFrameCount();
        return;
    }
    entry->thumbPath = result.bmp;
    const auto& info = result.probe;
    if (info.width > 0) entry->width = info.width;
    if (info.height > 0) entry->height = info.height;
    if (info.fps > 0) entry->fps = info.fps;
    if (info.durationSec > 0) entry->durationSec = info.durationSec;
    savePending_ = true;
}

void* AppUI::GetOrLoadThumbnailTex(const WallpaperEntry& entry) {
    const int frame = ImGui::GetFrameCount();
    if (auto it = thumbCache_.find(entry.id); it != thumbCache_.end()) {
        it->second.lastFrame = frame;
        return it->second.texture.Get();
    }
    if (generatingId_ == entry.id) return nullptr;
    if (loadsRemaining_ == 0) {
        uiDirty_ = true;
        return nullptr;
    }
    std::string bmp = entry.thumbPath.empty()
        ? GetThumbCacheDirUtf8() + "\\" + entry.id + ".bmp" : entry.thumbPath;
    if (GetFileAttributesW(Utf8ToWide(bmp).c_str()) != INVALID_FILE_ATTRIBUTES) {
        --loadsRemaining_;
        auto& item = thumbCache_[entry.id];
        item.lastFrame = frame;
        LoadBmpThumbnailToSrv(engine_.Renderer().Device(), bmp, item.texture);
        return item.texture.Get();
    }

    // Only start work for a currently visible card. Never queue a whole folder.
    // The worker owns its inputs and never touches ImGui, D3D or the library.
    if (!preview_.valid()) {
        generatingId_ = entry.id;
        try {
            preview_ = std::async(std::launch::async, [job = PreviewResult{entry.id, entry.path, bmp}]() mutable {
                job.success = GenerateThumbnailOutOfProcess(job.path, job.bmp, job.probe);
                return job;
            });
        } catch (const std::system_error&) {
            generatingId_.clear();
            thumbCache_[entry.id].lastFrame = frame;
        }
    }
    return nullptr;
}

void AppUI::ImportPaths(const std::vector<std::string>& paths, bool activateFirst) {
    if (paths.empty()) return;
    const size_t previousSize = cfg_.library.size();
    const auto firstNewId = ImportMedia(cfg_, paths, GetThumbCacheDirUtf8());
    const bool changed = previousSize != cfg_.library.size();
    if (changed) {
        filterDirty_ = true;
        searchBuf_[0] = 0;
        libFilter_ = LibFilter::All;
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
    filterDirty_ = true;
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
    // Keep playback live during slider drags. Persist once on release.
    savePending_ = imguiReady_ && ImGui::IsAnyItemActive() && !reloadMedia;
    if (!savePending_) SaveConfigFile(GetConfigFilePathUtf8(), cfg_);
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

    float scale = UiScale();
    float sidebarW = std::round((vp->WorkSize.x < 890 * scale ? 66 : 215) * scale);
    float transportH = std::round(78.0f * scale);
    float contentH = std::max(140.0f, vp->WorkSize.y - transportH);

    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, th.sidebar);
    ImGui::BeginChild("##Sidebar", ImVec2(sidebarW, contentH), ImGuiChildFlags_None);
    DrawSidebar(status, th);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::SameLine(0.0f, 0.0f);

    // Page Body (Non-scroll on Library so header/toolbar stay pinned, smooth single scroll on other tabs)
    bool libraryPinHeader = (activeTab_ == NavTab::Library);
    ImGuiWindowFlags bodyWinFlags = ImGuiWindowFlags_NoScrollWithMouse;
    // Reserve the gutter before auto-sized sections measure their contents.
    bodyWinFlags |= libraryPinHeader ? ImGuiWindowFlags_NoScrollbar : ImGuiWindowFlags_AlwaysVerticalScrollbar;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, th.canvas);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f * scale, 20.0f * scale));
    ImGui::PushID(static_cast<int>(activeTab_));
    ImGui::BeginChild("##PageBody", ImVec2(0, contentH), ImGuiChildFlags_AlwaysUseWindowPadding, bodyWinFlags);
    ImGui::PopStyleVar(2);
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
    ImGui::PopID();
    ImGui::PopStyleColor();

    ImGui::SetCursorPosY(contentH);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, th.sidebar);
    ImGui::BeginChild("##TransportBar", ImVec2(0, transportH), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    DrawTransportBar(status, th);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::End();
}

void AppUI::DrawSidebar(const EngineStatusSnapshot& status, const ThemeColors& th) {
    float scale = UiScale();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const bool compact = ImGui::GetWindowWidth() < 100 * scale;
    const float inset = (compact ? 10 : 12) * scale;
    const float width = ImGui::GetWindowWidth() - 2 * inset;
    const float height = 40 * scale;
    ImGui::SetCursorPos(ImVec2(inset, 20 * scale));
    ImGui::BeginGroup();
    ImVec2 p = ImGui::GetCursorScreenPos();
    DrawFeatherLogo(dl, {p.x + 22 * scale, p.y + 17 * scale}, 32 * scale, th);
    if (!compact) {
        ImGui::PushFont(fonts_.semibold);
        dl->AddText({p.x + 48 * scale, p.y + 8 * scale}, ImGui::GetColorU32(th.textPrimary), "FeatherWall");
        ImGui::PopFont();
    }
    ImGui::Dummy({width, 48 * scale});

    const char* labels[] = {"Library", "Studio", "Displays", "Performance", "Settings", "Diagnostics"};
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 3 * scale});
    for (int i = 0; i < 6; ++i) {
        if (i == 4) {
            ImGui::Dummy({0, 9 * scale});
            ImGui::Separator();
            ImGui::Dummy({0, 9 * scale});
        }
        const bool selected = static_cast<int>(activeTab_) == i;
        p = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton(labels[i], {width, height}, ImGuiButtonFlags_EnableNav)) {
            activeTab_ = static_cast<NavTab>(i);
            uiFramesWarmup_ = 4;
        }
        if (selected || ImGui::IsItemHovered()) {
            dl->AddRectFilled(p, {p.x + width, p.y + height},
                ImGui::GetColorU32(selected ? th.controlHover : th.controlBg), 11 * scale);
        }
        DrawVectorNavIcon(dl, {p.x + 22 * scale, p.y + height / 2}, 11 * scale, i,
                          ImGui::GetColorU32(th.textPrimary));
        if (compact) {
            ImGui::SetItemTooltip("%s", labels[i]);
        } else {
            ImGui::PushFont(selected ? fonts_.semibold : fonts_.body);
            dl->AddText({p.x + 44 * scale, p.y + (height - ImGui::GetTextLineHeight()) / 2},
                        ImGui::GetColorU32(th.textPrimary), labels[i]);
            ImGui::PopFont();
        }
    }
    ImGui::PopStyleVar();
    if (!compact && ImGui::GetContentRegionAvail().y >= 105 * scale) {
        ImGui::SetCursorPosY(ImGui::GetWindowHeight() - 100 * scale);
        ImGui::PushFont(fonts_.caption);
        ImGui::TextColored(th.textMuted, "Memory   %.1f MB", status.metrics.workingSetMb);
        ImGui::TextColored(th.textMuted, "CPU %.1f%%     %.0f fps", status.metrics.cpuPercent, status.metrics.actualFps);
        ImGui::PopFont();
        if (ImGui::Button("Free memory", {width, 34 * scale})) engine_.RequestTrimMemory(true);
    }
    ImGui::EndGroup();
}

void AppUI::DrawLibraryPage(const EngineStatusSnapshot& status, const ThemeColors& th) {
    const float scale = UiScale();
    const float width = ImGui::GetContentRegionAvail().x;
    const float left = ImGui::GetCursorPosX();
    auto* dl = ImGui::GetWindowDrawList();
    const bool empty = cfg_.library.empty();

    ImGui::PushFont(fonts_.title);
    ImGui::TextUnformatted("Library");
    ImGui::PopFont();
    if (!empty) {
        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 7 * scale);
        ImGui::TextColored(th.textMuted, "%zu", cfg_.library.size());
    }

    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 20 * scale);
    ImGui::SameLine(left + width - (empty ? 38 : 302) * scale);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##theme", {38 * scale, 38 * scale}, ImGuiButtonFlags_EnableNav)) {
        cfg_.darkMode = !cfg_.darkMode;
        themePending_ = true;
        savePending_ = true;
        uiDirty_ = true;
    }
    ImGui::SetItemTooltip("Switch to %s mode", cfg_.darkMode ? "light" : "dark");
    const ImVec2 center(pos.x + 19 * scale, pos.y + 19 * scale);
    ImU32 bg = ImGui::GetColorU32(ImGui::IsItemHovered() ? th.controlBg : th.canvas);
    dl->AddCircleFilled(center, 19 * scale, bg);
    DrawSunMoonIcon(dl, center, 12 * scale, cfg_.darkMode, ImGui::GetColorU32(th.textPrimary), bg);

    if (empty) {
        const float top = ImGui::GetCursorPosY() + std::max(0.f, (ImGui::GetContentRegionAvail().y - 208 * scale) / 2);
        ImGui::SetCursorPosY(top);
        pos = ImGui::GetCursorScreenPos();
        DrawFeatherLogo(dl, {pos.x + width / 2, pos.y + 26 * scale}, 52 * scale, th);
        ImGui::Dummy({0, 58 * scale});
        auto centered = [&](const char* label, ImFont* font, ImVec4 color) {
            ImGui::PushFont(font);
            ImGui::SetCursorPosX(left + (width - ImGui::CalcTextSize(label).x) / 2);
            ImGui::TextColored(color, "%s", label);
            ImGui::PopFont();
        };
        centered("Choose your first wallpaper", fonts_.title, th.textPrimary);
        centered("Drop a video, GIF, image or folder here to get started.", fonts_.body, th.textMuted);
        ImGui::Spacing();
        ImGui::SetCursorPosX(left + (width - 256 * scale) / 2);
    } else {
        ImGui::SameLine(0, 8 * scale);
    }
    if (ImGui::Button("Add folder", {108 * scale, 38 * scale})) {
        auto folder = PickFolderOutOfProcess();
        if (!folder.empty()) ImportPaths(ScanFolderForMedia(folder), cfg_.activeWallpaperId.empty());
    }
    ImGui::SameLine(0, 8 * scale);
    ImGui::PushFont(fonts_.semibold);
    ImGui::PushStyleColor(ImGuiCol_Button, th.textPrimary);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImLerp(th.textPrimary, th.canvas, .15f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImLerp(th.textPrimary, th.canvas, .25f));
    ImGui::PushStyleColor(ImGuiCol_Text, th.canvas);
    if (ImGui::Button("+  Add files", {140 * scale, 38 * scale})) {
        ImportPaths(PickMediaFilesOutOfProcess(), cfg_.activeWallpaperId.empty());
    }
    ImGui::PopStyleColor(4);
    ImGui::PopFont();
    if (empty) {
        ImGui::PopStyleVar();
        return;
    }

    ImGui::Spacing();
    const char* filters[] = {"All", "Videos", "Images", "Favorites"};
    float filterWidth = 0;
    for (auto label : filters) filterWidth += ImGui::CalcTextSize(label).x + 26 * scale;
    const bool clearing = searchBuf_[0] != 0;
    ImGui::SetNextItemWidth(width - filterWidth - (clearing ? 56 : 16) * scale);
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_F, ImGuiInputFlags_RouteGlobal)) ImGui::SetKeyboardFocusHere();
    bool resetScroll = ImGui::InputTextWithHint("##Search", "Search wallpapers", searchBuf_, sizeof(searchBuf_),
                                               ImGuiInputTextFlags_EscapeClearsAll);
    ImGui::SetItemTooltip("Search by name (Ctrl+F)");
    if (clearing) {
        ImGui::SameLine(0, 4 * scale);
        if (ImGui::Button("\xC3\x97##Clear", {36 * scale, 0})) {
            searchBuf_[0] = 0;
            resetScroll = true;
        }
        ImGui::SetItemTooltip("Clear search");
    }
    for (int i = 0; i < 4; ++i) {
        ImGui::SameLine(0, (i ? 0 : 16) * scale);
        const bool selected = static_cast<int>(libFilter_) == i;
        ImGui::PushStyleColor(ImGuiCol_Button, selected ? th.controlHover : th.canvas);
        ImGui::PushStyleColor(ImGuiCol_Text, selected ? th.textPrimary : th.textMuted);
        if (ImGui::Button(filters[i], {ImGui::CalcTextSize(filters[i]).x + 26 * scale, 0})) {
            libFilter_ = static_cast<LibFilter>(i);
            resetScroll = true;
        }
        ImGui::PopStyleColor(2);
    }
    ImGui::PopStyleVar();
    ImGui::Spacing();

    if (filterDirty_ || resetScroll) {
        filtered_.clear();
        for (size_t i = 0; i < cfg_.library.size(); ++i) {
            if (MatchesWallpaper(cfg_.library[i], libFilter_, searchBuf_)) filtered_.push_back(i);
        }
        filterDirty_ = false;
    }
    if (filtered_.empty()) {
        ImGui::TextUnformatted(libFilter_ == LibFilter::Favorites && !searchBuf_[0]
            ? "Select the star beside a wallpaper to save it here." : "No matching wallpapers");
        if (ImGui::Button("Show all wallpapers")) {
            searchBuf_[0] = 0;
            libFilter_ = LibFilter::All;
            filterDirty_ = true;
        }
        activeScrollId_.clear();
        return;
    }

    std::string apply, edit;
    bool confirm = false;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, th.canvas);
    if (resetScroll) {
        activeScrollId_.clear();
        ImGui::SetNextWindowScroll({0, 0});
    }
    ImGui::BeginChild("##LibGridScroll", {0, 0}, 0, ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor();
    StepSmoothScroll("LibGrid", scale);
    const float gap = std::round(18 * scale);
    const float available = width - ImGui::GetStyle().ScrollbarSize - 4 * scale;
    const int columns = std::max(1, int((available + gap) / (235 * scale + gap)));
    const float cardW = std::floor((available + gap) / columns) - gap;
    const float thumbH = std::round(cardW * 9 / 16);
    const float stride = thumbH + std::round(74 * scale);
    ImGuiListClipper rows;
    rows.Begin((int(filtered_.size()) + columns - 1) / columns, stride);
    while (rows.Step()) {
        for (int row = rows.DisplayStart; row < rows.DisplayEnd; ++row) {
            const ImVec2 start = ImGui::GetCursorScreenPos();
            for (int col = 0; col < columns; ++col) {
                const size_t index = row * columns + col;
                if (index >= filtered_.size()) break;
                auto& w = cfg_.library[filtered_[index]];
                ImGui::PushID(w.id.c_str());
                const ImVec2 p(start.x + col * (cardW + gap), start.y);
                ImGui::SetCursorScreenPos(p);
                const bool active = w.id == status.activeWallpaperId;
                if (DrawLibraryCard(w, active, cardW, thumbH, th)) apply = w.id;
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12 * scale, 10 * scale});
                if (ImGui::BeginPopup("actions")) {
                    if (ImGui::MenuItem("Apply")) apply = w.id;
                    if (ImGui::MenuItem("Open in Studio")) edit = w.id;
                    if (active && ImGui::MenuItem("Change resolution")) activeTab_ = NavTab::Performance;
                    ImGui::Separator();
                    if (ImGui::MenuItem("Remove from library")) {
                        removeId_ = w.id;
                        confirm = true;
                    }
                    ImGui::EndPopup();
                }
                ImGui::PopStyleVar();
                ImGui::PopID();
            }
            ImGui::SetCursorScreenPos(start);
            ImGui::Dummy({available, stride - ImGui::GetStyle().ItemSpacing.y});
        }
    }
    ImGui::EndChild();
    if (!apply.empty()) ApplyWallpaperById(apply);
    if (!edit.empty()) {
        studioTargetId_ = edit;
        activeTab_ = NavTab::Studio;
    }

    if (confirm) ImGui::OpenPopup("Remove wallpaper?");
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {22 * scale, 18 * scale});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16 * scale);
    if (ImGui::BeginPopupModal("Remove wallpaper?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (auto* entry = cfg_.FindWallpaper(removeId_)) {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 360 * scale);
            ImGui::Text("Remove %s from your library? The original file will stay on disk.", entry->name.c_str());
            ImGui::PopTextWrapPos();
        }
        ImGui::Spacing();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, th.danger);
        if (ImGui::Button("Remove")) {
            RemoveWallpaperById(removeId_);
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
}

bool AppUI::DrawLibraryCard(WallpaperEntry& w, bool active, float width, float height, const ThemeColors& th) {
    const float s = UiScale();
    auto* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 end(p.x + width, p.y + height);
    const float round = 14 * s;
    const bool apply = ImGui::InvisibleButton("preview", {width, height}, ImGuiButtonFlags_EnableNav);
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) ImGui::OpenPopup("actions");
    const bool hover = ImGui::IsItemHovered();
    if (hover) ImGui::SetTooltip("Apply %s", w.name.c_str());
    if (void* tex = GetOrLoadThumbnailTex(w)) {
        dl->AddImageRounded(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(tex)),
                            p, end, {0, 0}, {1, 1}, IM_COL32_WHITE, round);
    } else {
        dl->AddRectFilled(p, end, ImGui::GetColorU32(th.controlBg), round);
        const char* message = thumbCache_.count(w.id) ? "Preview unavailable" : "Loading preview...";
        ImGui::PushFont(fonts_.caption);
        dl->AddText({p.x + (width - ImGui::CalcTextSize(message).x) / 2, p.y + height / 2 - 8 * s},
                    ImGui::GetColorU32(th.textMuted), message);
        ImGui::PopFont();
    }
    if (hover) dl->AddRect(p, end, ImGui::GetColorU32(th.textPrimary), round, 0, 2 * s);
    if (active) {
        const ImVec2 a(p.x + 10 * s, p.y + 10 * s);
        dl->AddRectFilled(a, {a.x + 70 * s, a.y + 24 * s}, IM_COL32(12,12,12,210), 12 * s);
        dl->AddCircleFilled({a.x + 13 * s, a.y + 12 * s}, 3 * s, IM_COL32(80,225,171,255));
        ImGui::PushFont(fonts_.caption);
        dl->AddText({a.x + 22 * s, a.y + 4 * s}, IM_COL32_WHITE, "Active");
        ImGui::PopFont();
    }

    const float y = end.y + 9 * s;
    ImGui::SetCursorScreenPos({p.x, y});
    ImGui::PushFont(fonts_.semibold);
    EllipsizedText(w.name, width - 72 * s);
    ImGui::PopFont();
    ImGui::SetCursorScreenPos({p.x, y + 22 * s});
    ImGui::PushFont(fonts_.caption);
    const char* kind = w.kind == MediaKind::Video ? "Video" : w.kind == MediaKind::AnimatedGif ? "GIF" : "Image";
    std::string meta = kind;
    if (w.width && w.height) meta += "   " + std::to_string(w.width) + " x " + std::to_string(w.height);
    if (w.durationSec > 0) meta += "   " + FormatDuration(w.durationSec);
    if (w.fps > 0) meta += "   " + std::to_string(int(std::round(w.fps))) + " fps";
    ImGui::PushStyleColor(ImGuiCol_Text, th.textMuted);
    EllipsizedText(meta, width - 72 * s);
    ImGui::PopStyleColor();
    ImGui::PopFont();

    for (int i = 0; i < 2; ++i) {
        ImVec2 c(end.x - (i ? 16 : 50) * s, y + 17 * s);
        ImGui::SetCursorScreenPos({c.x - 16 * s, c.y - 16 * s});
        if (ImGui::InvisibleButton(i ? "more" : "star", {32 * s, 32 * s}, ImGuiButtonFlags_EnableNav)) {
            if (i) ImGui::OpenPopup("actions");
            else {
                w.favorite = !w.favorite;
                filterDirty_ = true;
                savePending_ = true;
            }
        }
        ImGui::SetItemTooltip("%s", i ? "More options" : w.favorite ? "Remove from favorites" : "Add to favorites");
        if (ImGui::IsItemHovered()) dl->AddCircleFilled(c, 16 * s, ImGui::GetColorU32(th.controlBg));
        if (i) {
            for (int x = -1; x <= 1; ++x)
                dl->AddCircleFilled({c.x + x * 5 * s, c.y}, 1.6f * s, ImGui::GetColorU32(th.textPrimary));
        } else {
            DrawStarIcon(dl, c, 9 * s, w.favorite, ImGui::GetColorU32(w.favorite ? th.warn : th.textMuted));
        }
    }
    return apply;
}

void AppUI::DrawStudioPage(const EngineStatusSnapshot&, const ThemeColors& th) {
    float scale = UiScale();

    if (studioTargetId_.empty() || !cfg_.FindWallpaper(studioTargetId_)) {
        studioTargetId_ = cfg_.activeWallpaperId;
    }
    WallpaperEntry* wp = cfg_.FindWallpaper(studioTargetId_);
    if (!wp && !cfg_.library.empty()) {
        wp = &cfg_.library.front();
        studioTargetId_ = wp->id;
    }

    if (fonts_.title) ImGui::PushFont(fonts_.title);
    ImGui::TextColored(th.textPrimary, "Studio");
    if (fonts_.title) ImGui::PopFont();
    if (fonts_.caption) ImGui::PushFont(fonts_.caption);
    ImGui::TextColored(th.textMuted, "Adjust the fit, playback and colors of your wallpaper.");
    if (fonts_.caption) ImGui::PopFont();
    ImGui::Spacing();

    if (!wp) {
        ImGui::TextColored(th.textMuted, "Add a wallpaper in Library to start editing.");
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
        if (ImGui::Button("Apply", ImVec2(0, 32 * scale))) {
            ApplyWallpaperById(wp->id);
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
    }

    if (ImGui::Button("Reset all", ImVec2(100 * scale, 32 * scale))) {
        wp->fitMode = FitMode::Fill;
        wp->playbackSpeed = 1.0f;
        wp->loop = true;
        wp->adjustments = ColorAdjustments{};
        SaveAndPushConfig(false);
    }

    ImGui::Spacing();
    if (fonts_.caption) ImGui::PushFont(fonts_.caption);
    ImGui::TextColored(th.textMuted, "Presets");
    if (fonts_.caption) ImGui::PopFont();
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
        ImGui::TextColored(th.textPrimary, "Fit and playback");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();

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
        ImGui::TextColored(th.textPrimary, "Color and effects");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();

        float colW = std::floor((ImGui::GetContentRegionAvail().x - 34 * scale) * 0.5f);
        ImGui::BeginChild("##ColLeft", ImVec2(colW, 0), ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        if (ModernSliderFloat("Brightness", &wp->adjustments.brightness, -0.5f, 0.5f, "%+.2f", th)) changed = true;
        if (ModernSliderFloat("Contrast", &wp->adjustments.contrast, 0.5f, 1.8f, "%.2f", th)) changed = true;
        if (ModernSliderFloat("Saturation", &wp->adjustments.saturation, 0.0f, 2.0f, "%.2f", th)) changed = true;
        if (ModernSliderFloat("Gamma", &wp->adjustments.gamma, 0.6f, 1.6f, "%.2f", th)) changed = true;
        ImGui::EndChild();

        ImGui::SameLine(0, 34 * scale);

        ImGui::BeginChild("##ColRight", ImVec2(-1, 0), ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        if (ModernSliderFloat("Hue Shift (deg)", &wp->adjustments.hueShiftDeg, -180.0f, 180.0f, "%.0f", th)) changed = true;
        if (ModernSliderFloat("Soft Blur", &wp->adjustments.blur, 0.0f, 1.0f, "%.2f", th)) changed = true;
        if (ModernSliderFloat("Vignette", &wp->adjustments.vignette, 0.0f, 1.0f, "%.2f", th)) changed = true;
        if (ModernSliderFloat("Tint Strength", &wp->adjustments.tintStrength, 0.0f, 0.85f, "%.2f", th)) changed = true;
        float tint[3] = {wp->adjustments.tintR, wp->adjustments.tintG, wp->adjustments.tintB};
        ImGui::TextUnformatted("Tint color");
        ImGui::SetNextItemWidth(-1);
        if (ImGui::ColorEdit3("##Tint", tint)) {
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
    float scale = UiScale();

    if (fonts_.title) ImGui::PushFont(fonts_.title);
    ImGui::TextColored(th.textPrimary, "Displays");
    if (fonts_.title) ImGui::PopFont();
    ImGui::SameLine();
    if (ImGui::Button("Refresh")) engine_.RefreshDisplays();
    ImGui::SameLine();
    if (ImGui::Button("Reconnect desktop")) engine_.TriggerReattachDesktop();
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
    ImGui::TextColored(th.textPrimary, "Connected displays");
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
    float scale = UiScale();

    if (fonts_.title) ImGui::PushFont(fonts_.title);
    ImGui::TextColored(th.textPrimary, "Performance");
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
        if (fonts_.caption) ImGui::PushFont(fonts_.caption);
        ImGui::TextColored(th.textMuted, "Hide to tray to release preview memory.");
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
        ImGui::TextColored(th.textPrimary, "Resolution and frame rate");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();

        if (fonts_.caption) ImGui::PushFont(fonts_.caption);
        ImGui::TextColored(th.textMuted, "Lower resolutions use less GPU memory and may look softer.");
        if (fonts_.caption) ImGui::PopFont();
        ImGui::Spacing();

        const char* resNames[] = {"Native", "1080p", "900p", "720p", "540p", "Custom %"};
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

        ImGui::Text("Frame rate");
        ImGui::PushID("fps");
        const int fpsVals[] = {15, 24, 30, 60, 0};
        const char* fpsLabels[] = {"15 FPS", "24 FPS", "30 FPS", "60 FPS", "Native"};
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
        ImGui::PopID();
        const char* decModes[] = {"Auto (Hardware DXVA/D3D11 First)", "Hardware Decode Only", "Software Fallback"};
        int dm = static_cast<int>(cfg_.decodePreference);
        ImGui::SetNextItemWidth(290 * scale);
        if (ImGui::Combo("Video decoder", &dm, decModes, 3)) {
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
        ImGui::TextColored(th.textPrimary, "Power and memory");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();

        if (SettingRowToggle("Free unused memory", "Releases unused OS & GPU driver pages on load, pause, and tray hide.", &cfg_.ecoTrimMemory, th, fonts_)) changed = true;
        if (SettingRowToggle("Release audio resources when muted", "Completely deselects audio decoder & shuts down WASAPI when muted.", &cfg_.unloadAudioWhenMuted, th, fonts_)) changed = true;
        if (SettingRowToggle("Pause for full-screen apps", "Stops decoding immediately when a fullscreen game or video runs.", &cfg_.pauseOnFullscreen, th, fonts_)) changed = true;
        if (SettingRowToggle("Pause for maximized windows", "Pauses wallpaper whenever any window is maximized.", &cfg_.pauseOnMaximized, th, fonts_)) changed = true;
        if (SettingRowToggle("Pause when the desktop is covered", "Pauses when windows cover >= 94% of your primary desktop.", &cfg_.pauseOnDesktopCovered, th, fonts_)) changed = true;
        if (SettingRowToggle("Pause in battery saver", "Automatically pauses playback when Windows Battery Saver is active.", &cfg_.pauseOnBatterySaver, th, fonts_)) changed = true;
        if (SettingRowToggle("Pause on battery power", "Stops animated playback anytime laptop is unplugged.", &cfg_.pauseOnBattery, th, fonts_)) changed = true;
        if (SettingRowToggle("Pause when locked or using Remote Desktop", "Pauses playback while workstation is locked or over RDP.", &cfg_.pauseOnRemoteOrLock, th, fonts_)) changed = true;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    if (changed) SaveAndPushConfig(false);
}

void AppUI::DrawSettingsPage(const EngineStatusSnapshot&, const ThemeColors& th) {
    float scale = UiScale();
    bool changed = false;

    if (fonts_.title) ImGui::PushFont(fonts_.title);
    ImGui::TextColored(th.textPrimary, "Settings");
    if (fonts_.title) ImGui::PopFont();
    ImGui::Spacing();

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * scale, 15 * scale));
    ImGui::BeginChild("##SettingsCard", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.textPrimary, "Startup and shutdown");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();

        if (SettingRowToggle("Open at sign-in", "Start FeatherWall when you sign in to Windows.", &cfg_.runAtStartup, th, fonts_)) {
            SetRunAtStartup(cfg_.runAtStartup);
            changed = true;
        }
        if (SettingRowToggle("Start in the system tray", "Start playback without opening this window.", &cfg_.startMinimized, th, fonts_)) changed = true;
        if (SettingRowToggle("Keep playing when I close the window", "Reopen FeatherWall from the system tray.", &cfg_.minimizeToTrayOnClose, th, fonts_)) changed = true;
        if (SettingRowToggle("Restore my background on exit", "Show your previous Windows wallpaper when FeatherWall quits.", &cfg_.restoreStaticWallpaperOnExit, th, fonts_)) changed = true;

        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.textPrimary, "Playlist");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();
        if (SettingRowToggle("Change wallpapers automatically", "Cycles automatically through your saved wallpaper library.", &cfg_.playlistEnabled, th, fonts_)) changed = true;
        if (SettingRowToggle("Shuffle wallpapers", "Selects random next wallpapers when advancing.", &cfg_.playlistShuffle, th, fonts_)) changed = true;

        const int ivals[] = {0, 30, 60, 300, 900, 1800, 3600};
        const char* ilabels[] = {"On Video End", "Every 30 Seconds", "Every 1 Minute", "Every 5 Minutes", "Every 15 Minutes", "Every 30 Minutes", "Every 1 Hour"};
        int curIvalIdx = 0;
        for (int i = 0; i < 7; ++i) {
            if (cfg_.playlistIntervalSec == ivals[i]) { curIvalIdx = i; break; }
        }
        ImGui::SetNextItemWidth(230 * scale);
        if (ImGui::Combo("Change wallpaper", &curIvalIdx, ilabels, 7)) {
            cfg_.playlistIntervalSec = ivals[curIvalIdx];
            changed = true;
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.textPrimary, "Appearance and shortcuts");
        if (fonts_.semibold) ImGui::PopFont();
        ImGui::Spacing();

        if (SettingRowToggle("Dark mode", "Use a dark background throughout FeatherWall.", &cfg_.darkMode, th, fonts_)) {
            themePending_ = true;
            changed = true;
        }
        if (SettingRowToggle("Global shortcuts", "Press Ctrl+Alt with P to pause, N to skip or M to mute.", &cfg_.hotkeysEnabled, th, fonts_)) {
            if (cfg_.hotkeysEnabled) RegisterGlobalHotkeys();
            else UnregisterGlobalHotkeys();
            changed = true;
        }

        ImGui::Text("Accent color");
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
            auto swatch = GetThemeColors(cfg_.darkMode, presets[i].r, presets[i].g, presets[i].b);
            ImGui::PushStyleColor(ImGuiCol_Button, swatch.accent);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, swatch.accentHover);
            ImGui::PushStyleColor(ImGuiCol_Text, swatch.accentText);
            if (ImGui::Button(presets[i].name, ImVec2(72 * scale, 28 * scale))) {
                cfg_.accentR = presets[i].r;
                cfg_.accentG = presets[i].g;
                cfg_.accentB = presets[i].b;
                themePending_ = true;
                changed = true;
            }
            ImGui::PopStyleColor(3);
        }

        float customCol[3] = {cfg_.accentR, cfg_.accentG, cfg_.accentB};
        ImGui::SetNextItemWidth(220 * scale);
        if (ImGui::ColorEdit3("Custom color", customCol)) {
            cfg_.accentR = customCol[0];
            cfg_.accentG = customCol[1];
            cfg_.accentB = customCol[2];
            themePending_ = true;
            changed = true;
        }

        if (ModernSliderFloat("Interface size", &cfg_.uiScale, 0.85f, 1.50f, "%.2fx", th)) {
            fontRebuildPending_ = true;
            themePending_ = true;
            changed = true;
        }

        ImGui::Separator();
        ImGui::Spacing();

        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.textPrimary, "Maintenance");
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
            themePending_ = true;
            changed = true;
        }
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, th.controlBg);
        ImGui::PushStyleColor(ImGuiCol_Text, th.danger);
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
    float scale = UiScale();

    if (fonts_.title) ImGui::PushFont(fonts_.title);
    ImGui::TextColored(th.textPrimary, "Diagnostics");
    if (fonts_.title) ImGui::PopFont();
    ImGui::Spacing();

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * scale, 15 * scale));
    ImGui::BeginChild("##DiagCard", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
        if (fonts_.semibold) ImGui::PushFont(fonts_.semibold);
        ImGui::TextColored(th.textPrimary, "Desktop and playback");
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

        if (ImGui::Button("Reconnect desktop Host", ImVec2(190 * scale, 32 * scale))) {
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
    const float s = UiScale();
    const float width = ImGui::GetWindowWidth();
    ImGui::Separator();
    auto* wp = cfg_.FindWallpaper(cfg_.activeWallpaperId);
    const float nameW = std::clamp(width * .24f, 150 * s, 308 * s);
    ImGui::SetCursorPos({20 * s, 18 * s});
    ImGui::PushFont(fonts_.semibold);
    EllipsizedText(wp ? wp->name : "No wallpaper selected", nameW);
    ImGui::PopFont();
    if (wp) ImGui::SetItemTooltip("Open in Studio");
    if (wp && ImGui::IsItemClicked()) {
        studioTargetId_ = wp->id;
        activeTab_ = NavTab::Studio;
    }
    ImGui::SetCursorPos({20 * s, 42 * s});
    ImGui::PushFont(fonts_.caption);
    std::string state = !wp ? "Choose one in Library" : status.ecoPaused ? status.ecoPauseReason
        : status.manuallyPaused ? "Paused" : status.primaryMedia.isVideo ? "Playing" : "Active";
    if (wp && status.activeRenderWidth > 0) {
        state += "    " + std::to_string(status.activeRenderWidth) + " x " + std::to_string(status.activeRenderHeight);
    }
    ImGui::PushStyleColor(ImGuiCol_Text, th.textMuted);
    EllipsizedText(state, nameW);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    if (wp) ImGui::SetItemTooltip("Change resolution");
    if (wp && ImGui::IsItemClicked()) activeTab_ = NavTab::Performance;

    const ImVec2 icon(36 * s, 36 * s);
    ImGui::SetCursorPos({nameW + 32 * s, 21 * s});
    ImGui::BeginDisabled(cfg_.library.empty());
    if (VectorIconButton("PrevBtn", icon, 0, th)) engine_.StepPlaylistPrev();
    ImGui::SameLine(0, 4 * s);
    if (VectorIconButton("PlayPauseBtn", icon, 1, th, true, status.manuallyPaused)) engine_.ToggleManualPaused();
    ImGui::SameLine(0, 4 * s);
    if (VectorIconButton("NextBtn", icon, 2, th)) engine_.StepPlaylistNext(true);
    ImGui::SameLine(0, 4 * s);
    if (VectorIconButton("StopBtn", icon, 3, th)) {
        cfg_.activeWallpaperId.clear();
        SaveAndPushConfig(true);
    }
    ImGui::EndDisabled();

    const float audioX = width - 225 * s;
    if (wp && status.primaryMedia.isVideo && status.primaryMedia.durationSec > 0.1) {
        ImGui::SameLine(0, 10 * s);
        float cur = static_cast<float>(status.primaryMedia.currentTimeSec);
        float dur = static_cast<float>(status.primaryMedia.durationSec);
        ImGui::SetNextItemWidth(audioX - ImGui::GetCursorPosX() - 8 * s);
        std::string time = FormatDuration(cur) + " / " + FormatDuration(dur);
        if (ImGui::SliderFloat("##Seek", &cur, 0, dur, time.c_str())) engine_.SeekPrimary(cur);
    }
    if (wp) {
        ImGui::SetCursorPos({audioX, 21 * s});
        if (VectorIconButton("MuteBtn", icon, 4, th, false, wp->muted)) {
            wp->muted = !wp->muted;
            SaveAndPushConfig(false);
        }
        ImGui::SameLine(0, 6 * s);
        ImGui::SetNextItemWidth(88 * s);
        int volume = int(wp->volume * 100 + .5f);
        if (ImGui::SliderInt("##Vol", &volume, 0, 100, "%d%%")) {
            wp->volume = volume / 100.f;
            if (volume > 0) wp->muted = false;
            SaveAndPushConfig(false);
        }
    }
    ImGui::SetCursorPos({width - 82 * s, 21 * s});
    // Destroying the ImGui context in the middle of a frame would invalidate draw data.
    if (ImGui::Button("Tray", {66 * s, 36 * s})) hidePending_ = true;
    ImGui::SetItemTooltip("Hide FeatherWall in the system tray");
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
