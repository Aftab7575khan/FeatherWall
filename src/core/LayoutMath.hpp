#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace luminawall {

enum class FitMode : int {
    Fill = 0,     // Scale preserving aspect ratio to cover entire screen (crop edges)
    Fit = 1,      // Scale preserving aspect ratio inside screen (letterbox/pillarbox)
    Stretch = 2,  // Stretch to fill entire screen ignoring aspect ratio
    Center = 3,   // Render at native pixel size centered
    Span = 4      // Span across full virtual desktop
};

enum class MultiMonitorMode : int {
    PrimaryOnly = 0,
    Duplicate = 1,
    SpanAll = 2,
    PerMonitor = 3
};

enum class DecodePreference : int {
    AutoHardwareFirst = 0,
    HardwareOnly = 1,
    SoftwareFallback = 2
};

enum class ResolutionPreset : int {
    Native = 0,      // 100% display resolution
    Cap1080p = 1,    // Max height 1080 (preserves monitor aspect ratio)
    Cap900p = 2,     // Max height 900
    Cap720p = 3,     // Max height 720 (huge GPU/VRAM savings)
    Cap540p = 4,     // Max height 540 (ultra-eco)
    CustomScale = 5  // Percentage scale (40% - 100%)
};

enum class MediaKind : int {
    Unknown = 0,
    Video = 1,
    Image = 2,
    AnimatedGif = 3
};

struct ColorAdjustments {
    float brightness = 0.0f;    // [-0.50, +0.50]
    float contrast = 1.0f;      // [ 0.50,  1.80]
    float saturation = 1.0f;    // [ 0.00,  2.00]
    float gamma = 1.0f;         // [ 0.60,  1.60]
    float hueShiftDeg = 0.0f;   // [-180.0, +180.0]
    float vignette = 0.0f;      // [ 0.00,  1.00]
    float blur = 0.0f;          // [ 0.00,  1.00]
    float tintStrength = 0.0f;  // [ 0.00,  0.85]
    float tintR = 0.12f;
    float tintG = 0.45f;
    float tintB = 0.85f;
    bool flipH = false;
    bool flipV = false;

    void Clamp() {
        brightness = std::clamp(brightness, -0.50f, 0.50f);
        contrast = std::clamp(contrast, 0.50f, 1.80f);
        saturation = std::clamp(saturation, 0.00f, 2.00f);
        gamma = std::clamp(gamma, 0.60f, 1.60f);
        hueShiftDeg = std::clamp(hueShiftDeg, -180.0f, 180.0f);
        vignette = std::clamp(vignette, 0.00f, 1.00f);
        blur = std::clamp(blur, 0.00f, 1.00f);
        tintStrength = std::clamp(tintStrength, 0.00f, 0.85f);
        tintR = std::clamp(tintR, 0.0f, 1.0f);
        tintG = std::clamp(tintG, 0.0f, 1.0f);
        tintB = std::clamp(tintB, 0.0f, 1.0f);
    }

    bool IsIdentity() const {
        return std::fabs(brightness) < 1e-4f &&
               std::fabs(contrast - 1.0f) < 1e-4f &&
               std::fabs(saturation - 1.0f) < 1e-4f &&
               std::fabs(gamma - 1.0f) < 1e-4f &&
               std::fabs(hueShiftDeg) < 1e-3f &&
               vignette < 1e-4f &&
               blur < 1e-4f &&
               tintStrength < 1e-4f &&
               !flipH && !flipV;
    }
};

struct RectI {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    int Width() const { return std::max(0, right - left); }
    int Height() const { return std::max(0, bottom - top); }
};

inline void ComputeScaledRenderSize(
    int monitorW,
    int monitorH,
    ResolutionPreset preset,
    int customScalePct,
    int& outW,
    int& outH)
{
    if (monitorW <= 0 || monitorH <= 0) {
        outW = 1280;
        outH = 720;
        return;
    }

    double scale = 1.0;
    int maxHeight = monitorH;
    switch (preset) {
        case ResolutionPreset::Native:
            scale = 1.0;
            break;
        case ResolutionPreset::Cap1080p:
            maxHeight = 1080;
            if (monitorH > maxHeight) scale = static_cast<double>(maxHeight) / static_cast<double>(monitorH);
            break;
        case ResolutionPreset::Cap900p:
            maxHeight = 900;
            if (monitorH > maxHeight) scale = static_cast<double>(maxHeight) / static_cast<double>(monitorH);
            break;
        case ResolutionPreset::Cap720p:
            maxHeight = 720;
            if (monitorH > maxHeight) scale = static_cast<double>(maxHeight) / static_cast<double>(monitorH);
            break;
        case ResolutionPreset::Cap540p:
            maxHeight = 540;
            if (monitorH > maxHeight) scale = static_cast<double>(maxHeight) / static_cast<double>(monitorH);
            break;
        case ResolutionPreset::CustomScale:
            scale = static_cast<double>(std::clamp(customScalePct, 40, 100)) / 100.0;
            break;
    }

    int w = std::max(320, static_cast<int>(std::lround(monitorW * scale)));
    int h = std::max(180, static_cast<int>(std::lround(monitorH * scale)));
    outW = std::min(monitorW, (w + 1) & ~1);
    outH = std::min(monitorH, (h + 1) & ~1);
}

struct UvViewportTransform {
    float uvOffsetX = 0.0f;
    float uvOffsetY = 0.0f;
    float uvScaleX = 1.0f;
    float uvScaleY = 1.0f;
    float spanOriginX = 0.0f;
    float spanOriginY = 0.0f;
    float spanSizeX = 1.0f;
    float spanSizeY = 1.0f;
};

inline UvViewportTransform ComputeUvTransform(
    int srcW, int srcH,
    int dstW, int dstH,
    FitMode mode,
    const RectI* monitorRect = nullptr,
    const RectI* virtualDesktopRect = nullptr)
{
    UvViewportTransform t{};
    if (srcW <= 0 || srcH <= 0 || dstW <= 0 || dstH <= 0) {
        return t;
    }

    int targetW = dstW;
    int targetH = dstH;

    if (mode == FitMode::Span && monitorRect && virtualDesktopRect &&
        virtualDesktopRect->Width() > 0 && virtualDesktopRect->Height() > 0 &&
        monitorRect->Width() > 0 && monitorRect->Height() > 0)
    {
        float vw = static_cast<float>(virtualDesktopRect->Width());
        float vh = static_cast<float>(virtualDesktopRect->Height());
        t.spanOriginX = static_cast<float>(monitorRect->left - virtualDesktopRect->left) / vw;
        t.spanOriginY = static_cast<float>(monitorRect->top - virtualDesktopRect->top) / vh;
        t.spanSizeX = static_cast<float>(monitorRect->Width()) / vw;
        t.spanSizeY = static_cast<float>(monitorRect->Height()) / vh;
        targetW = virtualDesktopRect->Width();
        targetH = virtualDesktopRect->Height();
    }

    const float srcAspect = static_cast<float>(srcW) / static_cast<float>(srcH);
    const float dstAspect = static_cast<float>(targetW) / static_cast<float>(targetH);

    if (mode == FitMode::Stretch) {
        t.uvScaleX = 1.0f;
        t.uvScaleY = 1.0f;
        t.uvOffsetX = 0.0f;
        t.uvOffsetY = 0.0f;
        return t;
    }

    if (mode == FitMode::Center) {
        float visibleFracX = static_cast<float>(targetW) / static_cast<float>(srcW);
        float visibleFracY = static_cast<float>(targetH) / static_cast<float>(srcH);
        t.uvScaleX = visibleFracX;
        t.uvScaleY = visibleFracY;
        t.uvOffsetX = (1.0f - t.uvScaleX) * 0.5f;
        t.uvOffsetY = (1.0f - t.uvScaleY) * 0.5f;
        return t;
    }

    if (mode == FitMode::Fill || mode == FitMode::Span) {
        if (srcAspect > dstAspect) {
            t.uvScaleX = dstAspect / srcAspect;
            t.uvScaleY = 1.0f;
            t.uvOffsetX = (1.0f - t.uvScaleX) * 0.5f;
            t.uvOffsetY = 0.0f;
        } else {
            t.uvScaleX = 1.0f;
            t.uvScaleY = srcAspect / dstAspect;
            t.uvOffsetX = 0.0f;
            t.uvOffsetY = (1.0f - t.uvScaleY) * 0.5f;
        }
        return t;
    }

    if (srcAspect > dstAspect) {
        t.uvScaleX = 1.0f;
        t.uvScaleY = srcAspect / dstAspect;
        t.uvOffsetX = 0.0f;
        t.uvOffsetY = (1.0f - t.uvScaleY) * 0.5f;
    } else {
        t.uvScaleX = dstAspect / srcAspect;
        t.uvScaleY = 1.0f;
        t.uvOffsetX = (1.0f - t.uvScaleX) * 0.5f;
        t.uvOffsetY = 0.0f;
    }
    return t;
}

enum class MemoryHealth {
    Optimal = 0,
    Healthy = 1,
    NearLimit = 2,
    OverBudget = 3
};

inline MemoryHealth ClassifyMemoryUsageMB(double privateMb) {
    if (privateMb < 35.0) return MemoryHealth::Optimal;
    if (privateMb < 45.0) return MemoryHealth::Healthy;
    if (privateMb <= 50.0) return MemoryHealth::NearLimit;
    return MemoryHealth::OverBudget;
}

inline MediaKind DetectMediaKindFromExtension(const std::string& pathUtf8) {
    auto dot = pathUtf8.find_last_of('.');
    if (dot == std::string::npos) return MediaKind::Unknown;
    std::string ext;
    ext.reserve(pathUtf8.size() - dot);
    for (size_t i = dot + 1; i < pathUtf8.size(); ++i) {
        char c = pathUtf8[i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        ext.push_back(c);
    }
    if (ext == "mp4" || ext == "m4v" || ext == "mov" || ext == "mkv" ||
        ext == "webm" || ext == "avi" || ext == "wmv" || ext == "ts" ||
        ext == "mpg" || ext == "mpeg") {
        return MediaKind::Video;
    }
    if (ext == "gif") {
        return MediaKind::AnimatedGif;
    }
    if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "bmp" ||
        ext == "webp" || ext == "tif" || ext == "tiff") {
        return MediaKind::Image;
    }
    return MediaKind::Unknown;
}

inline const char* FitModeName(FitMode m) {
    switch (m) {
        case FitMode::Fill: return "Fill";
        case FitMode::Fit: return "Fit";
        case FitMode::Stretch: return "Stretch";
        case FitMode::Center: return "Center";
        case FitMode::Span: return "Span";
    }
    return "Fill";
}

inline const char* MultiMonitorModeName(MultiMonitorMode m) {
    switch (m) {
        case MultiMonitorMode::PrimaryOnly: return "Primary Display";
        case MultiMonitorMode::Duplicate: return "Duplicate (1 Decoder)";
        case MultiMonitorMode::SpanAll: return "Span All Displays";
        case MultiMonitorMode::PerMonitor: return "Per-Monitor";
    }
    return "Primary Display";
}

inline const char* ResolutionPresetName(ResolutionPreset r) {
    switch (r) {
        case ResolutionPreset::Native: return "Native (100%)";
        case ResolutionPreset::Cap1080p: return "1080p (Full HD)";
        case ResolutionPreset::Cap900p: return "900p (Balanced)";
        case ResolutionPreset::Cap720p: return "720p (Eco GPU)";
        case ResolutionPreset::Cap540p: return "540p (Ultra Eco)";
        case ResolutionPreset::CustomScale: return "Custom Scale";
    }
    return "Native (100%)";
}

} // namespace luminawall
