#pragma once

#ifdef _WIN32
#include "../core/WinUtils.hpp"
#endif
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

#ifdef _WIN32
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


    float s = std::clamp(totalScale, 0.85f, 2.25f);
    float szBody = std::round(18.0f * s);
    float szSemi = std::round(18.0f * s);
    float szTitle = std::round(29.0f * s);
    float szSmall = std::round(15.5f * s);

    ImFontConfig cfg{};
    cfg.OversampleH = 2;
    cfg.OversampleV = 1;
    cfg.PixelSnapH = false;

    if (hasReg || hasVar) {
        out.body = io.Fonts->AddFontFromFileTTF(bodyPath.c_str(), szBody, &cfg);
        out.semibold = io.Fonts->AddFontFromFileTTF(semiPath.c_str(), szSemi, &cfg);
        out.title = io.Fonts->AddFontFromFileTTF(semiPath.c_str(), szTitle, &cfg);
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

#endif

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
    auto gray = [](int value) {
        const float v = value / 255.0f;
        return ImVec4(v, v, v, 1.0f);
    };
    t.canvas = gray(darkMode ? 33 : 255);
    t.sidebar = gray(darkMode ? 23 : 249);
    t.card = gray(darkMode ? 39 : 255);
    t.cardHover = gray(darkMode ? 49 : 245);
    t.border = gray(darkMode ? 65 : 226);
    t.textPrimary = gray(darkMode ? 244 : 27);
    t.textMuted = gray(darkMode ? 175 : 100);
    t.controlBg = gray(darkMode ? 53 : 242);
    t.controlHover = gray(darkMode ? 68 : 227);
    t.success = darkMode ? ImVec4(.24f,.82f,.61f,1) : ImVec4(.02f,.46f,.32f,1);
    t.warn = darkMode ? ImVec4(1,.75f,.35f,1) : ImVec4(.61f,.37f,.04f,1);
    t.danger = darkMode ? ImVec4(1,.47f,.45f,1) : ImVec4(.77f,.15f,.15f,1);

    // Choose readable text even for a user-defined accent.
    auto linear = [](float v) { return v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f); };
    const float luminance = .2126f * linear(ar) + .7152f * linear(ag) + .0722f * linear(ab);
    t.accentText = gray(luminance > .179f ? 0 : 255);
    t.accentHover = ImLerp(t.accent, gray(luminance > .179f ? 255 : 0), .12f);
    return t;
}

inline void ApplyModernTheme(bool darkMode, float ar, float ag, float ab, float totalScale) {
    ThemeColors t = GetThemeColors(darkMode, ar, ag, ab);
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle();

    s.WindowRounding = 0.0f;
    s.ChildRounding = 12.0f;
    s.FrameRounding = 11.0f;
    s.PopupRounding = 10.0f;
    s.ScrollbarRounding = 10.0f;
    s.GrabRounding = 8.0f;
    s.TabRounding = 8.0f;

    s.WindowPadding = ImVec2(0, 0);
    s.FramePadding = ImVec2(13, 8);
    s.ItemSpacing = ImVec2(10, 9);
    s.ItemInnerSpacing = ImVec2(8, 6);
    s.ScrollbarSize = 9.0f;
    s.GrabMinSize = 14.0f;
    s.WindowBorderSize = 0.0f;
    s.ChildBorderSize = 1.0f;
    s.FrameBorderSize = 0.0f;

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
    c[ImGuiCol_ScrollbarGrab] = t.border;
    c[ImGuiCol_ScrollbarGrabHovered] = t.textMuted;
    c[ImGuiCol_ScrollbarGrabActive] = t.textMuted;
    c[ImGuiCol_NavCursor] = t.textPrimary;
    c[ImGuiCol_TitleBgActive] = t.card;
    c[ImGuiCol_TitleBg] = t.card;
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, .48f);

    s.ScaleAllSizes(std::clamp(totalScale, 0.85f, 2.25f));
}

// Stylized crisp FeatherWall emblem drawn with smooth Bezier curves
inline void DrawFeatherLogo(ImDrawList* dl, ImVec2 center, float size, const ThemeColors& th) {
    float r = size * 0.5f;
    ImVec2 p0(center.x - r, center.y - r);
    ImVec2 p1(center.x + r, center.y + r);

    dl->AddRectFilled(p0, p1, ImGui::GetColorU32(th.textPrimary), size * .31f);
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
    dl->PathFillConvex(ImGui::GetColorU32(th.canvas));

    // Crisp central quill shaft
    dl->AddBezierCubic(
        tail,
        ImVec2(center.x - r * 0.15f, center.y + r * 0.18f),
        ImVec2(center.x + r * 0.15f, center.y - r * 0.18f),
        ImVec2(center.x + r * .30f, center.y - r * .30f),
        ImGui::GetColorU32(th.textPrimary),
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
    float hitH = ImGui::GetFrameHeight() * .7f;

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
    float trackH = hitH * .19f;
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
    float kr = hitH * ((active || hovered) ? .34f : .28f);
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
