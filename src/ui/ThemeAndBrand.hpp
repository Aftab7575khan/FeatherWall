#pragma once

#ifdef _WIN32
#include "../core/WinUtils.hpp"
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cmath>
#include <string>

namespace luminawall {

struct FontSet {
    ImFont* body = nullptr;
    ImFont* semibold = nullptr;
    ImFont* title = nullptr;
    ImFont* caption = nullptr;
};

inline void LoadModernFonts(ImGuiIO& io, float totalScale, FontSet& out) {
    out = FontSet{};
    wchar_t winDir[MAX_PATH]{};
    GetWindowsDirectoryW(winDir, MAX_PATH);
    std::wstring fontsDir = std::wstring(winDir) + L"\\Fonts\\";

    std::wstring regFont = fontsDir + L"segoeui.ttf";
    std::wstring varFont = fontsDir + L"SegUIVar.ttf";
    std::wstring sbFont = fontsDir + L"seguisb.ttf";
    std::wstring bdFont = fontsDir + L"segoeuib.ttf";

    bool hasReg = (GetFileAttributesW(regFont.c_str()) != INVALID_FILE_ATTRIBUTES);
    bool hasVar = (GetFileAttributesW(varFont.c_str()) != INVALID_FILE_ATTRIBUTES);
    bool hasSb = (GetFileAttributesW(sbFont.c_str()) != INVALID_FILE_ATTRIBUTES);
    bool hasBd = (GetFileAttributesW(bdFont.c_str()) != INVALID_FILE_ATTRIBUTES);

    // Prefer static hinted Segoe UI (sharper and avoids variable-font default thin weight in stb_truetype)
    std::string bodyPath = WideToUtf8(hasReg ? regFont : varFont);
    std::string semiPath = WideToUtf8(hasSb ? sbFont : (hasBd ? bdFont : (hasReg ? regFont : varFont)));
    std::string boldPath = hasBd ? WideToUtf8(bdFont) : semiPath;

    float s = std::clamp(totalScale, 0.85f, 2.25f);
    float szBody = std::round(15.5f * s);
    float szSemi = std::round(15.5f * s);
    float szTitle = std::round(23.0f * s);
    float szSmall = std::round(13.0f * s);

    ImFontConfig cfg{};
    cfg.OversampleH = 2;
    cfg.OversampleV = 1;
    cfg.PixelSnapH = true;

    if (hasReg || hasVar) {
        out.body = io.Fonts->AddFontFromFileTTF(bodyPath.c_str(), szBody, &cfg);
        out.semibold = io.Fonts->AddFontFromFileTTF(semiPath.c_str(), szSemi, &cfg);
        out.title = io.Fonts->AddFontFromFileTTF(boldPath.c_str(), szTitle, &cfg);
        out.caption = io.Fonts->AddFontFromFileTTF(bodyPath.c_str(), szSmall, &cfg);
    }

    if (!out.body || !io.Fonts->Build()) {
        io.Fonts->Clear();
        out.body = io.Fonts->AddFontDefault();
        out.semibold = out.body;
        out.title = out.body;
        out.caption = out.body;
        io.Fonts->Build();
    }
    if (!out.semibold) out.semibold = out.body;
    if (!out.title) out.title = out.body;
    if (!out.caption) out.caption = out.body;
    io.FontDefault = out.body;
}

struct ThemeColors {
    ImVec4 canvas;
    ImVec4 sidebar;
    ImVec4 card;
    ImVec4 cardHover;
    ImVec4 border;
    ImVec4 textPrimary;
    ImVec4 textMuted;
    ImVec4 controlBg;
    ImVec4 controlHover;
    ImVec4 accent;
    ImVec4 accentHover;
    ImVec4 accentText;
    ImVec4 success;
    ImVec4 warn;
    ImVec4 danger;
};

inline ThemeColors GetThemeColors(bool darkMode, float ar, float ag, float ab) {
    ThemeColors t{};
    t.accent = ImVec4(ar, ag, ab, 1.0f);
    t.accentHover = ImVec4(std::min(1.0f, ar + 0.09f), std::min(1.0f, ag + 0.09f), std::min(1.0f, ab + 0.09f), 1.0f);
    t.accentText = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);

    if (darkMode) {
        t.canvas = ImVec4(0.047f, 0.058f, 0.082f, 1.0f);
        t.sidebar = ImVec4(0.068f, 0.084f, 0.116f, 1.0f);
        t.card = ImVec4(0.084f, 0.103f, 0.142f, 1.0f);
        t.cardHover = ImVec4(0.108f, 0.132f, 0.180f, 1.0f);
        t.border = ImVec4(0.175f, 0.215f, 0.290f, 0.85f);
        t.textPrimary = ImVec4(0.945f, 0.960f, 0.988f, 1.0f);
        t.textMuted = ImVec4(0.565f, 0.625f, 0.725f, 1.0f);
        t.controlBg = ImVec4(0.118f, 0.145f, 0.198f, 1.0f);
        t.controlHover = ImVec4(0.160f, 0.196f, 0.265f, 1.0f);
        t.success = ImVec4(0.20f, 0.84f, 0.52f, 1.0f);
        t.warn = ImVec4(0.96f, 0.68f, 0.22f, 1.0f);
        t.danger = ImVec4(0.93f, 0.30f, 0.35f, 1.0f);
    } else {
        t.canvas = ImVec4(0.948f, 0.958f, 0.976f, 1.0f);
        t.sidebar = ImVec4(0.982f, 0.986f, 0.995f, 1.0f);
        t.card = ImVec4(1.000f, 1.000f, 1.000f, 1.0f);
        t.cardHover = ImVec4(0.965f, 0.974f, 0.990f, 1.0f);
        t.border = ImVec4(0.845f, 0.875f, 0.925f, 1.0f);
        t.textPrimary = ImVec4(0.065f, 0.095f, 0.155f, 1.0f);
        t.textMuted = ImVec4(0.390f, 0.450f, 0.545f, 1.0f);
        t.controlBg = ImVec4(0.922f, 0.940f, 0.968f, 1.0f);
        t.controlHover = ImVec4(0.875f, 0.902f, 0.945f, 1.0f);
        t.success = ImVec4(0.08f, 0.64f, 0.38f, 1.0f);
        t.warn = ImVec4(0.82f, 0.50f, 0.06f, 1.0f);
        t.danger = ImVec4(0.82f, 0.18f, 0.24f, 1.0f);
    }
    return t;
}

inline void ApplyModernTheme(bool darkMode, float ar, float ag, float ab, float totalScale) {
    ThemeColors t = GetThemeColors(darkMode, ar, ag, ab);
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle();

    s.WindowRounding = 0.0f;
    s.ChildRounding = 12.0f;
    s.FrameRounding = 8.0f;
    s.PopupRounding = 10.0f;
    s.ScrollbarRounding = 10.0f;
    s.GrabRounding = 8.0f;
    s.TabRounding = 8.0f;

    s.WindowPadding = ImVec2(0, 0);
    s.FramePadding = ImVec2(12, 7);
    s.ItemSpacing = ImVec2(10, 9);
    s.ItemInnerSpacing = ImVec2(8, 6);
    s.ScrollbarSize = 9.0f;
    s.GrabMinSize = 14.0f;
    s.WindowBorderSize = 0.0f;
    s.ChildBorderSize = 1.0f;
    s.FrameBorderSize = darkMode ? 1.0f : 1.0f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = t.textPrimary;
    c[ImGuiCol_TextDisabled] = t.textMuted;
    c[ImGuiCol_WindowBg] = t.canvas;
    c[ImGuiCol_ChildBg] = t.card;
    c[ImGuiCol_PopupBg] = t.card;
    c[ImGuiCol_Border] = t.border;
    c[ImGuiCol_FrameBg] = t.controlBg;
    c[ImGuiCol_FrameBgHovered] = t.controlHover;
    c[ImGuiCol_FrameBgActive] = ImVec4(t.accent.x, t.accent.y, t.accent.z, 0.18f);
    c[ImGuiCol_Button] = t.controlBg;
    c[ImGuiCol_ButtonHovered] = t.controlHover;
    c[ImGuiCol_ButtonActive] = ImVec4(t.accent.x, t.accent.y, t.accent.z, 0.28f);
    c[ImGuiCol_Header] = ImVec4(t.accent.x, t.accent.y, t.accent.z, darkMode ? 0.22f : 0.14f);
    c[ImGuiCol_HeaderHovered] = ImVec4(t.accent.x, t.accent.y, t.accent.z, darkMode ? 0.34f : 0.22f);
    c[ImGuiCol_HeaderActive] = ImVec4(t.accent.x, t.accent.y, t.accent.z, darkMode ? 0.45f : 0.30f);
    c[ImGuiCol_CheckMark] = t.accent;
    c[ImGuiCol_SliderGrab] = t.accent;
    c[ImGuiCol_SliderGrabActive] = t.accentHover;
    c[ImGuiCol_PlotLines] = t.accent;
    c[ImGuiCol_PlotHistogram] = t.accent;
    c[ImGuiCol_Separator] = ImVec4(t.border.x, t.border.y, t.border.z, 0.65f);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = darkMode ? ImVec4(0.28f, 0.33f, 0.43f, 0.72f) : ImVec4(0.68f, 0.73f, 0.82f, 0.78f);
    c[ImGuiCol_ScrollbarGrabHovered] = darkMode ? ImVec4(0.38f, 0.45f, 0.56f, 0.92f) : ImVec4(0.52f, 0.58f, 0.68f, 0.92f);
    c[ImGuiCol_ScrollbarGrabActive] = t.accent;

    s.ScaleAllSizes(std::clamp(totalScale, 0.85f, 2.25f));
}

// Stylized crisp FeatherWall emblem drawn with smooth Bezier curves
inline void DrawFeatherLogo(ImDrawList* dl, ImVec2 center, float size, const ThemeColors& th) {
    float r = size * 0.5f;
    ImVec2 p0(center.x - r, center.y - r);
    ImVec2 p1(center.x + r, center.y + r);

    // Squircle badge background
    dl->AddRectFilledMultiColor(
        p0, p1,
        IM_COL32(22, 34, 62, 255),
        IM_COL32(30, 52, 98, 255),
        IM_COL32(44, 34, 92, 255),
        IM_COL32(18, 26, 48, 255));
    // Rounded border clip feel via translucent outer stroke
    dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(ImVec4(th.accent.x, th.accent.y, th.accent.z, 0.65f)), size * 0.24f, 0, 1.5f);

    // Outer cyan-blue feather vane
    ImVec2 tail(center.x - r * 0.56f, center.y + r * 0.56f);
    ImVec2 tip(center.x + r * 0.58f, center.y - r * 0.58f);

    ImVec2 upperCtrl1(center.x - r * 0.42f, center.y - r * 0.50f);
    ImVec2 upperCtrl2(center.x + r * 0.14f, center.y - r * 0.64f);
    ImVec2 lowerCtrl1(center.x + r * 0.54f, center.y - r * 0.08f);
    ImVec2 lowerCtrl2(center.x + r * 0.22f, center.y + r * 0.44f);

    // Fill stylized feather silhouette
    dl->PathClear();
    dl->PathLineTo(ImVec2(center.x - r * 0.28f, center.y + r * 0.28f));
    dl->PathBezierCubicCurveTo(upperCtrl1, upperCtrl2, tip, 14);
    dl->PathBezierCubicCurveTo(lowerCtrl1, lowerCtrl2, ImVec2(center.x - r * 0.16f, center.y + r * 0.36f), 14);
    dl->PathFillConvex(IM_COL32(62, 198, 255, 235));

    // Inner bright highlight barb
    dl->PathClear();
    dl->PathLineTo(ImVec2(center.x - r * 0.14f, center.y + r * 0.14f));
    dl->PathBezierCubicCurveTo(
        ImVec2(center.x - r * 0.18f, center.y - r * 0.28f),
        ImVec2(center.x + r * 0.18f, center.y - r * 0.44f),
        tip, 12);
    dl->PathBezierCubicCurveTo(
        ImVec2(center.x + r * 0.24f, center.y - r * 0.08f),
        ImVec2(center.x + r * 0.04f, center.y + r * 0.18f),
        ImVec2(center.x - r * 0.10f, center.y + r * 0.20f), 12);
    dl->PathFillConvex(IM_COL32(165, 234, 255, 230));

    // Crisp central quill shaft
    dl->AddBezierCubic(
        tail,
        ImVec2(center.x - r * 0.15f, center.y + r * 0.18f),
        ImVec2(center.x + r * 0.15f, center.y - r * 0.18f),
        tip,
        IM_COL32(246, 252, 255, 255),
        std::max(1.5f, size * 0.068f));
}

inline void DrawSunMoonIcon(ImDrawList* dl, ImVec2 c, float r, bool isDarkMode, ImU32 col, ImU32 bgCol) {
    float t = std::max(1.4f, r * 0.17f);
    if (isDarkMode) {
        dl->AddCircle(c, r * 0.44f, col, 16, t);
        for (int i = 0; i < 8; ++i) {
            float a = i * (3.1415926f / 4.0f);
            dl->AddLine(
                ImVec2(c.x + std::cos(a) * r * 0.65f, c.y + std::sin(a) * r * 0.65f),
                ImVec2(c.x + std::cos(a) * r * 0.90f, c.y + std::sin(a) * r * 0.90f),
                col, t);
        }
    } else {
        dl->AddCircleFilled(c, r * 0.66f, col, 20);
        dl->AddCircleFilled(ImVec2(c.x + r * 0.30f, c.y - r * 0.24f), r * 0.56f, bgCol, 20);
    }
}

inline bool ModernSliderFloat(const char* label, float* v, float vmin, float vmax, const char* fmt, const ThemeColors& th) {
    ImGui::PushID(label);
    float fullW = ImGui::GetContentRegionAvail().x;
    ImGui::TextColored(th.textPrimary, "%s", label);
    char valBuf[48];
    std::snprintf(valBuf, sizeof(valBuf), fmt, *v);
    float valW = ImGui::CalcTextSize(valBuf).x;
    ImGui::SameLine(std::max(80.0f, fullW - valW));
    ImGui::TextColored(th.textMuted, "%s", valBuf);

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 4));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));

    ImVec2 p = ImGui::GetCursorScreenPos();
    float trackW = std::max(60.0f, ImGui::GetContentRegionAvail().x);
    float hitH = 20.0f;

    ImGui::InvisibleButton("##sl", ImVec2(trackW, hitH));
    bool changed = false;
    bool active = ImGui::IsItemActive();
    bool hovered = ImGui::IsItemHovered();
    if (active && ImGui::IsMouseDown(0)) {
        float t = std::clamp((ImGui::GetIO().MousePos.x - p.x) / trackW, 0.0f, 1.0f);
        float nv = vmin + t * (vmax - vmin);
        if (std::fabs(nv - *v) > 1e-5f) {
            *v = nv;
            changed = true;
        }
    }

    float norm = std::clamp((*v - vmin) / std::max(1e-5f, vmax - vmin), 0.0f, 1.0f);
    float cy = p.y + hitH * 0.5f;
    float trackH = 4.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(
        ImVec2(p.x, cy - trackH * 0.5f),
        ImVec2(p.x + trackW, cy + trackH * 0.5f),
        ImGui::ColorConvertFloat4ToU32(th.controlBg),
        trackH * 0.5f);
    dl->AddRectFilled(
        ImVec2(p.x, cy - trackH * 0.5f),
        ImVec2(p.x + trackW * norm, cy + trackH * 0.5f),
        ImGui::ColorConvertFloat4ToU32(th.accent),
        trackH * 0.5f);
    float kx = p.x + trackW * norm;
    float kr = (active || hovered) ? 7.5f : 6.0f;
    dl->AddCircleFilled(ImVec2(kx, cy), kr + 1.5f, ImGui::ColorConvertFloat4ToU32(ImVec4(th.accent.x, th.accent.y, th.accent.z, 0.25f)));
    dl->AddCircleFilled(ImVec2(kx, cy), kr, ImGui::ColorConvertFloat4ToU32(th.accent));
    dl->AddCircleFilled(ImVec2(kx, cy), kr * 0.48f, IM_COL32(255, 255, 255, 255));

    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar();
    ImGui::Spacing();
    ImGui::PopID();
    return changed;
}

} // namespace luminawall
#endif
