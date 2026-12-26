#pragma once

#include "LayoutMath.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace luminawall {

struct WallpaperEntry {
    std::string id;
    std::string name;
    std::string path;
    std::string thumbPath;
    MediaKind kind = MediaKind::Video;
    int width = 0;
    int height = 0;
    double fps = 0.0;
    double durationSec = 0.0;
    bool favorite = false;

    // Per-wallpaper settings
    FitMode fitMode = FitMode::Fill;
    bool muted = true;
    float volume = 0.5f;
    float playbackSpeed = 1.0f;
    bool loop = true;
    ColorAdjustments adjustments{};
};

struct MonitorBinding {
    std::string deviceName;
    std::string wallpaperId;
};

struct AppConfig {
    int version = 2;
    std::string activeWallpaperId;
    MultiMonitorMode multiMonitorMode = MultiMonitorMode::Duplicate;
    std::vector<MonitorBinding> monitorBindings;

    // Performance, Resolution & Eco Engine
    int fpsLimit = 30; // 0 = Native, 15, 24, 30, 60
    ResolutionPreset resolutionPreset = ResolutionPreset::Native;
    int resolutionScalePct = 100; // 40..100 when CustomScale
    DecodePreference decodePreference = DecodePreference::AutoHardwareFirst;
    bool ecoTrimMemory = true;
    bool unloadAudioWhenMuted = true;
    bool pauseOnFullscreen = true;
    bool pauseOnMaximized = false;
    bool pauseOnDesktopCovered = false;
    bool pauseOnBattery = false;
    bool pauseOnBatterySaver = true;
    bool pauseOnRemoteOrLock = true;

    // Playlist
    bool playlistEnabled = false;
    bool playlistShuffle = false;
    int playlistIntervalSec = 0; // 0 = Advance on video end

    // System & UI Theme
    bool darkMode = true;
    bool runAtStartup = false;
    bool startMinimized = false;
    bool minimizeToTrayOnClose = true;
    bool restoreStaticWallpaperOnExit = true;
    bool showTrayNotifications = true;
    bool hotkeysEnabled = true;
    float accentR = 0.22f;
    float accentG = 0.58f;
    float accentB = 0.98f;
    float uiScale = 1.0f;

    std::vector<WallpaperEntry> library;

    WallpaperEntry* FindWallpaper(const std::string& id);
    const WallpaperEntry* FindWallpaper(const std::string& id) const;
    WallpaperEntry* FindWallpaperByPath(const std::string& path);
    void ClampAll();
};

std::string MakeStableIdFromPath(const std::string& pathUtf8);
std::string ExtractFilenameStem(const std::string& pathUtf8);

std::string SerializeConfigToJson(const AppConfig& cfg);
bool DeserializeConfigFromJson(const std::string& jsonText, AppConfig& outCfg);

bool LoadConfigFile(const std::string& filePathUtf8, AppConfig& outCfg);
bool SaveConfigFile(const std::string& filePathUtf8, const AppConfig& cfg);

struct CliOptions {
    bool startMinimized = false;
    bool openSettings = false;
    bool exitExisting = false;
    bool runDiagnostics = false;
    bool pickFiles = false;
    bool pickFolder = false;
    bool makeThumb = false;
    bool installWizard = false;
    bool uninstallApp = false;
    bool portableMode = false;
    bool installedLaunch = false;
    std::string thumbInput;
    std::string thumbOutput;
    std::string applyPath;
};

CliOptions ParseCommandLineArgs(const std::vector<std::string>& args);

} // namespace luminawall
