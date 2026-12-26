#pragma once

#include "../core/Config.hpp"
#include "AudioSink.hpp"
#include "D3D11Renderer.hpp"

#ifdef _WIN32
#include "../core/WinUtils.hpp"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wincodec.h>
#endif

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace luminawall {

struct MediaTelemetry {
    bool loaded = false;
    bool isHardwareDecoded = false;
    bool isVideo = false;
    bool hasAudio = false;
    bool audioActive = false;
    bool ended = false;
    int width = 0;
    int height = 0;
    double sourceFps = 0.0;
    double currentTimeSec = 0.0;
    double durationSec = 0.0;
    std::string pixelFormatName;
    std::string errorMessage;
};

class MediaSourceSlot {
public:
    MediaSourceSlot() = default;
    ~MediaSourceSlot();

    MediaSourceSlot(const MediaSourceSlot&) = delete;
    MediaSourceSlot& operator=(const MediaSourceSlot&) = delete;

    bool Open(
        int slotIndex,
        D3D11Renderer& renderer,
        const WallpaperEntry& entry,
        DecodePreference decodePref,
        bool unloadAudioWhenMuted);

    void Close(D3D11Renderer& renderer);

    // Advances playback according to wall-clock time; returns true if a new frame was uploaded or needs redraw.
    bool Step(
        D3D11Renderer& renderer,
        bool paused,
        int fpsLimit,
        const WallpaperEntry& entry,
        bool unloadAudioWhenMuted,
        int64_t qpcNow,
        int64_t qpcFreq,
        bool& outNeedsPresent);

    bool Seek(double seconds);
    void SyncAudioSettings(bool muted, float volume, float speed, bool unloadAudioWhenMuted);
    void ResetClock(int64_t qpcNow);
    void ForceRedrawNextStep() { forceRedraw_ = true; }

    const MediaTelemetry& Telemetry() const { return telemetry_; }
    int SlotIndex() const { return slotIndex_; }
    const std::string& LoadedPath() const { return loadedPath_; }

private:
#ifdef _WIN32
    bool OpenVideo(D3D11Renderer& renderer, const std::wstring& wpath, DecodePreference decodePref, bool enableAudio);
    bool OpenStaticImage(D3D11Renderer& renderer, const std::wstring& wpath);
    bool OpenAnimatedGif(D3D11Renderer& renderer, const std::wstring& wpath);
    bool StepVideo(
        D3D11Renderer& renderer,
        bool paused,
        int fpsLimit,
        const WallpaperEntry& entry,
        int64_t qpcNow,
        int64_t qpcFreq,
        bool& outNeedsPresent);
    bool StepAnimatedGif(
        D3D11Renderer& renderer,
        bool paused,
        const WallpaperEntry& entry,
        int64_t qpcNow,
        int64_t qpcFreq,
        bool& outNeedsPresent);
    bool InitAudioStreamAndWasapi(float volume);
    void ShutdownAudio();
    void PumpAudioUntil(int64_t target100ns);
    void ExtractMediaTypeFormat(IMFMediaType* type);
#endif

    int slotIndex_ = 0;
    std::string loadedPath_;
    MediaKind kind_ = MediaKind::Unknown;
    MediaTelemetry telemetry_{};
    bool forceRedraw_ = false;
    bool staticUploaded_ = false;

    int64_t clockAnchorQpc_ = 0;
    int64_t clockMediaAnchor100ns_ = 0;
    int64_t lastSample100ns_ = -1;
    int64_t lastPresentQpc_ = 0;
    float lastSpeed_ = 1.0f;

#ifdef _WIN32
    ComPtr<IMFDXGIDeviceManager> dxgiManager_;
    UINT dxgiResetToken_ = 0;
    ComPtr<IMFSourceReader> reader_;
    FrameDescriptor frameDesc_{};

    // Optional WASAPI audio (only alive when unmuted & volume > 0)
    bool hasAudioStream_ = false;
    bool audioMuted_ = true;
    float audioVolume_ = 0.5f;
    uint16_t audioBlockAlign_ = 0;
    AudioSink audioSink_;

    // Lazy animated GIF state (decodes 1 frame at a time)
    ComPtr<IWICImagingFactory> gifFactory_;
    ComPtr<IWICBitmapDecoder> gifDecoder_;
    UINT gifFrameCount_ = 0;
    UINT gifCurrentFrame_ = 0;
    int64_t gifNextFrameQpc_ = 0;
    std::vector<uint8_t> gifCanvas_;
#endif
};

void InitializeMediaSubsystem();
void ShutdownMediaSubsystem();

} // namespace luminawall
