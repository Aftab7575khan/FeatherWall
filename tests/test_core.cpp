#include "core/Library.hpp"
#include "core/LayoutMath.hpp"
#include "core/MonitorManager.hpp"
#include "helpers/SubprocessHelpers.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace luminawall;

namespace {

bool Near(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

void TestMediaDetectionAndIds() {
    assert(DetectMediaKindFromExtension("C:\\Videos\\cyberpunk.MP4") == MediaKind::Video);
    assert(DetectMediaKindFromExtension("/home/user/loop.webm") == MediaKind::Video);
    assert(DetectMediaKindFromExtension("loop.mkv") == MediaKind::Video);
    assert(DetectMediaKindFromExtension("anim.GIF") == MediaKind::AnimatedGif);
    assert(DetectMediaKindFromExtension("sky.PNG") == MediaKind::Image);
    assert(DetectMediaKindFromExtension("photo.jpeg") == MediaKind::Image);
    assert(DetectMediaKindFromExtension("readme.txt") == MediaKind::Unknown);
    assert(DetectMediaKindFromExtension("noext") == MediaKind::Unknown);

    assert(MakeStableIdFromPath("C:\\Walls\\Loop.mp4") == MakeStableIdFromPath("c:/walls/loop.mp4"));
    assert(ExtractFilenameStem("C:\\Users\\Me\\Neon City.1080p.mp4") == "Neon City.1080p");
    assert(ExtractFilenameStem("simple") == "simple");
}

void TestLibrary() {
    AppConfig cfg;
    const auto first = ImportMedia(cfg, {"skip.txt", "C:/Sky.mp4", "c:\\sky.MP4", "Loop.gif", "Sky.png"}, "cache");
    assert(cfg.library.size() == 3);
    assert(first == cfg.library[0].id);
    assert(cfg.library[0].thumbPath == "cache\\" + first + ".bmp");
    cfg.library[0].id = "legacy";
    cfg.library[0].favorite = true;
    assert(ImportMedia(cfg, {"c:/sky.mp4", "loop.gif"}, "cache") == "legacy");
    assert(cfg.library.size() == 3);
    assert(MatchesWallpaper(cfg.library[0], LibFilter::Favorites, "sKY"));
    assert(!MatchesWallpaper(cfg.library[2], LibFilter::Favorites, "sky"));
    assert(MatchesWallpaper(cfg.library[0], LibFilter::Videos, ""));
    assert(!MatchesWallpaper(cfg.library[0], LibFilter::Images, ""));
    assert(MatchesWallpaper(cfg.library[1], LibFilter::Images, "oo"));
    assert(!MatchesWallpaper(cfg.library[1], LibFilter::All, "sky"));
    assert(ImportMedia(cfg, {"skip.txt"}, "cache").empty());
}

void TestLayoutMath() {
    // 16:9 source on 16:9 screen -> identity UV in Fill and Fit
    auto t1 = ComputeUvTransform(1920, 1080, 1920, 1080, FitMode::Fill);
    assert(Near(t1.uvOffsetX, 0.0f) && Near(t1.uvOffsetY, 0.0f));
    assert(Near(t1.uvScaleX, 1.0f) && Near(t1.uvScaleY, 1.0f));

    // 16:9 video on 21:9 ultrawide in Fill -> crops vertically (scaleY < 1, offsetY > 0)
    auto tWideFill = ComputeUvTransform(1920, 1080, 2560, 1080, FitMode::Fill);
    assert(Near(tWideFill.uvScaleX, 1.0f));
    assert(tWideFill.uvScaleY < 1.0f && tWideFill.uvOffsetY > 0.0f);
    assert(Near(tWideFill.uvOffsetY * 2.0f + tWideFill.uvScaleY, 1.0f));

    // 16:9 video on 21:9 ultrawide in Fit -> pillarbox left/right (scaleX > 1, offsetX < 0)
    auto tWideFit = ComputeUvTransform(1920, 1080, 2560, 1080, FitMode::Fit);
    assert(Near(tWideFit.uvScaleY, 1.0f));
    assert(tWideFit.uvScaleX > 1.0f && tWideFit.uvOffsetX < 0.0f);

    // Multi-monitor span: two 1920x1080 monitors side by side, left monitor at x = -1920
    RectI vdesk{-1920, 0, 1920, 1080};
    RectI leftMon{-1920, 0, 0, 1080};
    RectI rightMon{0, 0, 1920, 1080};
    auto sLeft = ComputeUvTransform(3840, 1080, 1920, 1080, FitMode::Span, &leftMon, &vdesk);
    auto sRight = ComputeUvTransform(3840, 1080, 1920, 1080, FitMode::Span, &rightMon, &vdesk);
    assert(Near(sLeft.spanOriginX, 0.0f) && Near(sLeft.spanSizeX, 0.5f));
    assert(Near(sRight.spanOriginX, 0.5f) && Near(sRight.spanSizeX, 0.5f));
    assert(Near(sLeft.uvScaleX, 1.0f) && Near(sLeft.uvScaleY, 1.0f));

    // Resolution scaling presets
    int rw = 0, rh = 0;
    ComputeScaledRenderSize(1920, 1080, ResolutionPreset::Native, 100, rw, rh);
    assert(rw == 1920 && rh == 1080);

    ComputeScaledRenderSize(3840, 2160, ResolutionPreset::Cap1080p, 100, rw, rh);
    assert(rw == 1920 && rh == 1080);

    ComputeScaledRenderSize(1920, 1080, ResolutionPreset::Cap1080p, 100, rw, rh);
    assert(rw == 1920 && rh == 1080);

    ComputeScaledRenderSize(1920, 1080, ResolutionPreset::Cap900p, 100, rw, rh);
    assert(rw == 1600 && rh == 900);

    ComputeScaledRenderSize(2560, 1440, ResolutionPreset::Cap720p, 100, rw, rh);
    assert(rw == 1280 && rh == 720);

    ComputeScaledRenderSize(1920, 1080, ResolutionPreset::Cap540p, 100, rw, rh);
    assert(rw == 960 && rh == 540);

    ComputeScaledRenderSize(1920, 1080, ResolutionPreset::CustomScale, 50, rw, rh);
    assert(rw == 960 && rh == 540);

    ComputeScaledRenderSize(1920, 1080, ResolutionPreset::CustomScale, 10, rw, rh);
    assert(rw == 768 && rh == 432); // clamped to 40% min

    ComputeScaledRenderSize(2560, 1080, ResolutionPreset::Cap720p, 100, rw, rh);
    assert((rw % 2) == 0 && (rh % 2) == 0 && rh == 720 && rw > 1280);
}

void TestColorAndMemoryHealth() {
    ColorAdjustments adj;
    assert(adj.IsIdentity());
    adj.brightness = 5.0f;
    adj.contrast = -2.0f;
    adj.saturation = 10.0f;
    adj.gamma = 0.01f;
    adj.hueShiftDeg = 999.0f;
    adj.vignette = 2.0f;
    adj.blur = -1.0f;
    adj.tintStrength = 1.0f;
    adj.Clamp();
    assert(!adj.IsIdentity());
    assert(Near(adj.brightness, 0.50f));
    assert(Near(adj.contrast, 0.50f));
    assert(Near(adj.saturation, 2.00f));
    assert(Near(adj.gamma, 0.60f));
    assert(Near(adj.hueShiftDeg, 180.0f));
    assert(Near(adj.vignette, 1.00f));
    assert(Near(adj.blur, 0.00f));
    assert(Near(adj.tintStrength, 0.85f));

    assert(ClassifyMemoryUsageMB(22.5) == MemoryHealth::Optimal);
    assert(ClassifyMemoryUsageMB(39.0) == MemoryHealth::Healthy);
    assert(ClassifyMemoryUsageMB(49.5) == MemoryHealth::NearLimit);
    assert(ClassifyMemoryUsageMB(50.1) == MemoryHealth::OverBudget);
}

void TestConfigJsonRoundTrip() {
    AppConfig cfg;
    cfg.activeWallpaperId = "wp_1";
    cfg.multiMonitorMode = MultiMonitorMode::PerMonitor;
    cfg.fpsLimit = 30;
    cfg.resolutionPreset = ResolutionPreset::Cap720p;
    cfg.resolutionScalePct = 75;
    cfg.darkMode = false;
    cfg.decodePreference = DecodePreference::HardwareOnly;
    cfg.ecoTrimMemory = true;
    cfg.unloadAudioWhenMuted = true;
    cfg.pauseOnFullscreen = true;
    cfg.pauseOnBatterySaver = true;
    cfg.playlistEnabled = true;
    cfg.playlistShuffle = true;
    cfg.playlistIntervalSec = 300;
    cfg.accentR = 0.16f;
    cfg.accentG = 0.80f;
    cfg.accentB = 0.52f;
    cfg.uiScale = 1.15f;
    cfg.monitorBindings.push_back({"\\\\.\\DISPLAY1", "wp_1"});
    cfg.monitorBindings.push_back({"\\\\.\\DISPLAY2", "wp_2"});

    WallpaperEntry w1;
    w1.id = "wp_1";
    w1.name = "Neon \"City\" \\ 1080p";
    w1.path = "C:\\Users\\Demo\\Videos\\Neon \"City\".mp4";
    w1.thumbPath = "C:\\Cache\\wp_1.bmp";
    w1.kind = MediaKind::Video;
    w1.width = 1920;
    w1.height = 1080;
    w1.fps = 30.0;
    w1.durationSec = 45.5;
    w1.favorite = true;
    w1.fitMode = FitMode::Fit;
    w1.muted = false;
    w1.volume = 0.72f;
    w1.playbackSpeed = 1.25f;
    w1.loop = true;
    w1.adjustments.brightness = -0.12f;
    w1.adjustments.contrast = 1.22f;
    w1.adjustments.saturation = 1.35f;
    w1.adjustments.gamma = 0.92f;
    w1.adjustments.hueShiftDeg = -45.0f;
    w1.adjustments.vignette = 0.40f;
    w1.adjustments.blur = 0.20f;
    w1.adjustments.tintStrength = 0.30f;
    w1.adjustments.flipH = true;
    cfg.library.push_back(w1);

    std::string json = SerializeConfigToJson(cfg);
    AppConfig loaded;
    assert(DeserializeConfigFromJson(json, loaded));

    assert(loaded.activeWallpaperId == cfg.activeWallpaperId);
    assert(loaded.multiMonitorMode == MultiMonitorMode::PerMonitor);
    assert(loaded.fpsLimit == 30);
    assert(loaded.resolutionPreset == ResolutionPreset::Cap720p);
    assert(loaded.resolutionScalePct == 75);
    assert(!loaded.darkMode);
    assert(loaded.decodePreference == DecodePreference::HardwareOnly);
    assert(loaded.playlistEnabled && loaded.playlistShuffle && loaded.playlistIntervalSec == 300);
    assert(loaded.monitorBindings.size() == 2);
    assert(loaded.monitorBindings[0].deviceName == "\\\\.\\DISPLAY1");
    assert(loaded.library.size() == 1);

    const auto& lw = loaded.library[0];
    assert(lw.id == w1.id);
    assert(lw.name == w1.name);
    assert(lw.path == w1.path);
    assert(lw.width == 1920 && lw.height == 1080);
    assert(lw.favorite && !lw.muted);
    assert(lw.fitMode == FitMode::Fit);
    assert(Near(lw.volume, 0.72f) && Near(lw.playbackSpeed, 1.25f));
    assert(Near(lw.adjustments.brightness, -0.12f));
    assert(Near(lw.adjustments.hueShiftDeg, -45.0f));
    assert(lw.adjustments.flipH && !lw.adjustments.flipV);

    // Invalid JSON rejected cleanly
    AppConfig bad;
    assert(!DeserializeConfigFromJson("{ invalid json", bad));
    assert(!DeserializeConfigFromJson("[]", bad));

    // File persistence roundtrip
    std::filesystem::path tmpCfg = std::filesystem::temp_directory_path() / "featherwall_test_cfg.json";
    assert(SaveConfigFile(tmpCfg.string(), cfg));
    AppConfig fromDisk;
    assert(LoadConfigFile(tmpCfg.string(), fromDisk));
    assert(fromDisk.library.size() == 1 && fromDisk.library[0].path == w1.path);
    assert(!fromDisk.darkMode && fromDisk.resolutionPreset == ResolutionPreset::Cap720p);
    std::filesystem::remove(tmpCfg);
}

void TestCliAndFolderScan() {
    auto opts = ParseCommandLineArgs({"FeatherWall.exe", "--minimized", "--apply", "D:\\wall.mp4"});
    assert(opts.startMinimized);
    assert(opts.applyPath == "D:\\wall.mp4");
    assert(!opts.pickFiles && !opts.makeThumb);

    auto thumbOpts = ParseCommandLineArgs({"FeatherWall.exe", "--make-thumb", "in.mp4", "out.bmp"});
    assert(thumbOpts.makeThumb && thumbOpts.thumbInput == "in.mp4" && thumbOpts.thumbOutput == "out.bmp");

    auto setupOpts = ParseCommandLineArgs({"FeatherWall.exe", "--setup"});
    assert(setupOpts.installWizard && !setupOpts.uninstallApp);

    auto installOpts = ParseCommandLineArgs({"FeatherWall.exe", "--install"});
    assert(installOpts.installWizard);

    auto uninstallOpts = ParseCommandLineArgs({"FeatherWall.exe", "--uninstall"});
    assert(uninstallOpts.uninstallApp && !uninstallOpts.installWizard);

    auto portableOpts = ParseCommandLineArgs({"FeatherWall.exe", "--portable"});
    assert(portableOpts.portableMode && !portableOpts.installedLaunch);

    auto installedOpts = ParseCommandLineArgs({"FeatherWall.exe", "--installed"});
    assert(installedOpts.installedLaunch && !portableOpts.installedLaunch);

    std::filesystem::path tmpDir = std::filesystem::temp_directory_path() / "featherwall_scan_test";
    std::filesystem::create_directories(tmpDir);
    std::ofstream(tmpDir / "a.mp4").put('x');
    std::ofstream(tmpDir / "b.png").put('x');
    std::ofstream(tmpDir / "ignore.txt").put('x');
    auto found = ScanFolderForMedia(tmpDir.string());
    assert(found.size() == 2);
    std::filesystem::remove_all(tmpDir);
}

} // namespace

int main() {
    TestMediaDetectionAndIds();
    TestLibrary();
    TestLayoutMath();
    TestColorAndMemoryHealth();
    TestConfigJsonRoundTrip();
    TestCliAndFolderScan();
    std::printf("ALL_CORE_TESTS_PASSED\n");
    return 0;
}
