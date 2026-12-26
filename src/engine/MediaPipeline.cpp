#include "MediaPipeline.hpp"

#ifdef _WIN32
#include <mferror.h>
#include <propvarutil.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace luminawall {

namespace {

bool g_mfStarted = false;

int64_t GetQpcNow() {
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

std::vector<uint8_t> PackNv12Contiguous(const BYTE* src, LONG srcPitch, int width, int height) {
    // Only used on rare software-decoded NV12 fallback with non-compact pitch
    size_t yBytes = static_cast<size_t>(width) * static_cast<size_t>(height);
    size_t uvBytes = static_cast<size_t>(width) * static_cast<size_t>(height / 2);
    std::vector<uint8_t> packed(yBytes + uvBytes);
    for (int r = 0; r < height; ++r) {
        std::memcpy(packed.data() + static_cast<size_t>(r) * width, src + static_cast<size_t>(r) * srcPitch, width);
    }
    const BYTE* srcUv = src + static_cast<size_t>(height) * srcPitch;
    for (int r = 0; r < height / 2; ++r) {
        std::memcpy(
            packed.data() + yBytes + static_cast<size_t>(r) * width,
            srcUv + static_cast<size_t>(r) * srcPitch,
            width);
    }
    return packed;
}

} // namespace

void InitializeMediaSubsystem() {
    if (!g_mfStarted) {
        if (SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
            g_mfStarted = true;
        }
    }
}

void ShutdownMediaSubsystem() {
    if (g_mfStarted) {
        MFShutdown();
        g_mfStarted = false;
    }
}

MediaSourceSlot::~MediaSourceSlot() {
    ShutdownAudio();
    reader_.Reset();
    dxgiManager_.Reset();
    gifDecoder_.Reset();
    gifFactory_.Reset();
}

void MediaSourceSlot::Close(D3D11Renderer& renderer) {
    ShutdownAudio();
    reader_.Reset();
    dxgiManager_.Reset();
    dxgiResetToken_ = 0;
    gifDecoder_.Reset();
    gifFactory_.Reset();
    gifCanvas_.clear();
    gifCanvas_.shrink_to_fit();
    renderer.ReleaseSourceSlot(slotIndex_);

    loadedPath_.clear();
    kind_ = MediaKind::Unknown;
    telemetry_ = MediaTelemetry{};
    staticUploaded_ = false;
    forceRedraw_ = false;
    lastSample100ns_ = -1;
}

bool MediaSourceSlot::Open(
    int slotIndex,
    D3D11Renderer& renderer,
    const WallpaperEntry& entry,
    DecodePreference decodePref,
    bool unloadAudioWhenMuted)
{
    Close(renderer);
    slotIndex_ = slotIndex;
    loadedPath_ = entry.path;
    audioMuted_ = entry.muted;
    audioVolume_ = entry.volume;
    lastSpeed_ = entry.playbackSpeed;

    MediaKind detected = entry.kind;
    if (detected == MediaKind::Unknown) {
        detected = DetectMediaKindFromExtension(entry.path);
    }
    kind_ = detected;

    std::wstring wpath = Utf8ToWide(entry.path);
    if (wpath.empty()) {
        telemetry_.errorMessage = "Empty media path";
        return false;
    }

    if (kind_ == MediaKind::Image) {
        return OpenStaticImage(renderer, wpath);
    }
    if (kind_ == MediaKind::AnimatedGif) {
        return OpenAnimatedGif(renderer, wpath);
    }

    InitializeMediaSubsystem();
    bool enableAudio = !entry.muted && entry.volume > 0.001f && !unloadAudioWhenMuted;
    return OpenVideo(renderer, wpath, decodePref, enableAudio || !unloadAudioWhenMuted);
}

void MediaSourceSlot::ExtractMediaTypeFormat(IMFMediaType* type) {
    if (!type) return;
    UINT32 w = 0, h = 0;
    if (SUCCEEDED(MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &w, &h))) {
        telemetry_.width = static_cast<int>(w);
        telemetry_.height = static_cast<int>(h);
        frameDesc_.texWidth = static_cast<int>(w);
        frameDesc_.texHeight = static_cast<int>(h);
        frameDesc_.visibleWidth = static_cast<int>(w);
        frameDesc_.visibleHeight = static_cast<int>(h);
    }

    MFVideoArea area{};
    UINT32 areaSize = 0;
    if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof(area), &areaSize)) &&
        areaSize == sizeof(area) && area.Area.cx > 0 && area.Area.cy > 0) {
        telemetry_.width = static_cast<int>(area.Area.cx);
        telemetry_.height = static_cast<int>(area.Area.cy);
        frameDesc_.visibleWidth = static_cast<int>(area.Area.cx);
        frameDesc_.visibleHeight = static_cast<int>(area.Area.cy);
    }

    UINT32 num = 0, den = 1;
    if (SUCCEEDED(MFGetAttributeRatio(type, MF_MT_FRAME_RATE, &num, &den)) && den > 0) {
        telemetry_.sourceFps = static_cast<double>(num) / static_cast<double>(den);
    }

    UINT32 yuvMatrix = 0;
    if (SUCCEEDED(type->GetUINT32(MF_MT_YUV_MATRIX, &yuvMatrix))) {
        frameDesc_.isBt709 = (yuvMatrix == MFVideoTransferMatrix_BT709);
    } else {
        frameDesc_.isBt709 = (telemetry_.height >= 720);
    }

    UINT32 nomRange = 0;
    if (SUCCEEDED(type->GetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, &nomRange))) {
        frameDesc_.isLimitedRange = (nomRange != MFNominalRange_0_255);
    } else {
        frameDesc_.isLimitedRange = true;
    }
}

bool MediaSourceSlot::OpenVideo(
    D3D11Renderer& renderer,
    const std::wstring& wpath,
    DecodePreference decodePref,
    bool enableAudio)
{
    auto tryCreate = [&](bool hwAccel, bool videoProcessing, const GUID& targetSubtype) -> bool {
        reader_.Reset();
        dxgiManager_.Reset();

        ComPtr<IMFAttributes> attrs;
        if (FAILED(MFCreateAttributes(attrs.Put(), 4))) return false;

        if (hwAccel && renderer.Device()) {
            if (SUCCEEDED(MFCreateDXGIDeviceManager(&dxgiResetToken_, dxgiManager_.Put()))) {
                if (SUCCEEDED(dxgiManager_->ResetDevice(renderer.Device(), dxgiResetToken_))) {
                    attrs->SetUnknown(MF_SOURCE_READER_D3D_MANAGER, dxgiManager_.Get());
                    attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
                }
            }
        }
        attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, videoProcessing ? TRUE : FALSE);

        HRESULT hr = MFCreateSourceReaderFromURL(wpath.c_str(), attrs.Get(), reader_.Put());
        if (FAILED(hr) || !reader_) return false;

        ComPtr<IMFMediaType> nativeType;
        if (FAILED(reader_->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nativeType.Put()))) {
            return false;
        }
        ExtractMediaTypeFormat(nativeType.Get());

        ComPtr<IMFMediaType> outType;
        if (FAILED(MFCreateMediaType(outType.Put()))) return false;
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, targetSubtype);

        hr = reader_->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, outType.Get());
        if (FAILED(hr)) return false;

        ComPtr<IMFMediaType> currentType;
        if (SUCCEEDED(reader_->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, currentType.Put()))) {
            ExtractMediaTypeFormat(currentType.Get());
        }

        frameDesc_.isBgra = (targetSubtype == MFVideoFormat_RGB32);
        telemetry_.isHardwareDecoded = hwAccel && (dxgiManager_.Get() != nullptr);
        telemetry_.pixelFormatName = frameDesc_.isBgra ? "RGB32" : "NV12";
        return true;
    };

    bool opened = false;
    if (decodePref != DecodePreference::SoftwareFallback) {
        opened = tryCreate(true, false, MFVideoFormat_NV12);
        if (!opened && decodePref == DecodePreference::AutoHardwareFirst) {
            opened = tryCreate(true, true, MFVideoFormat_RGB32);
        }
    }
    if (!opened && decodePref != DecodePreference::HardwareOnly) {
        opened = tryCreate(false, false, MFVideoFormat_NV12);
        if (!opened) {
            opened = tryCreate(false, true, MFVideoFormat_RGB32);
        }
    }

    if (!opened || !reader_) {
        telemetry_.errorMessage = "Unsupported video codec or missing Media Foundation decoder";
        return false;
    }

    // Query duration
    PROPVARIANT var;
    PropVariantInit(&var);
    if (SUCCEEDED(reader_->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &var))) {
        if (var.vt == VT_UI8) {
            telemetry_.durationSec = static_cast<double>(var.uhVal.QuadPart) / 10000000.0;
        } else if (var.vt == VT_I8) {
            telemetry_.durationSec = static_cast<double>(var.hVal.QuadPart) / 10000000.0;
        }
        PropVariantClear(&var);
    }

    // Check if media contains an audio stream
    ComPtr<IMFMediaType> audioNative;
    hasAudioStream_ = SUCCEEDED(reader_->GetNativeMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, audioNative.Put()));
    telemetry_.hasAudio = hasAudioStream_;

    if (hasAudioStream_) {
        if (enableAudio && std::fabs(lastSpeed_ - 1.0f) < 0.05f) {
            InitAudioStreamAndWasapi(audioVolume_);
        } else {
            reader_->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, FALSE);
        }
    }

    telemetry_.loaded = true;
    telemetry_.isVideo = true;
    telemetry_.ended = false;
    clockAnchorQpc_ = GetQpcNow();
    clockMediaAnchor100ns_ = 0;
    lastSample100ns_ = -1;
    lastPresentQpc_ = 0;
    forceRedraw_ = true;
    return true;
}

bool MediaSourceSlot::InitAudioStreamAndWasapi(float volume) {
    if (!reader_ || !hasAudioStream_) return false;
    ShutdownAudio();

    uint32_t sampleRate = 48000;
    uint16_t channels = 2;
    uint16_t blockAlign = 8;
    if (!audioSink_.Initialize(volume, sampleRate, channels, blockAlign)) {
        reader_->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, FALSE);
        return false;
    }

    reader_->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);

    ComPtr<IMFMediaType> pcmType;
    if (FAILED(MFCreateMediaType(pcmType.Put()))) {
        ShutdownAudio();
        return false;
    }
    pcmType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    pcmType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    pcmType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 32);
    pcmType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, channels);
    pcmType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, sampleRate);
    pcmType->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, channels * 4);
    pcmType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, sampleRate * channels * 4);

    if (FAILED(reader_->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, pcmType.Get()))) {
        ShutdownAudio();
        reader_->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, FALSE);
        return false;
    }

    audioBlockAlign_ = blockAlign;
    telemetry_.audioActive = true;
    return true;
}

void MediaSourceSlot::ShutdownAudio() {
    audioSink_.Shutdown();
    telemetry_.audioActive = false;
}

void MediaSourceSlot::SyncAudioSettings(bool muted, float volume, float speed, bool unloadAudioWhenMuted) {
    audioMuted_ = muted;
    audioVolume_ = volume;
    bool speedChanged = std::fabs(lastSpeed_ - speed) > 0.01f;
    if (speedChanged) {
        int64_t now = GetQpcNow();
        LARGE_INTEGER freq{};
        QueryPerformanceFrequency(&freq);
        if (freq.QuadPart > 0) {
            double elapsedWall = static_cast<double>(now - clockAnchorQpc_) / static_cast<double>(freq.QuadPart);
            clockMediaAnchor100ns_ += static_cast<int64_t>(elapsedWall * lastSpeed_ * 10000000.0);
            clockAnchorQpc_ = now;
        }
        lastSpeed_ = speed;
    }

    if (!reader_ || !hasAudioStream_) return;

    bool shouldBeActive = (!muted && volume > 0.001f && std::fabs(speed - 1.0f) < 0.05f);
    if (!shouldBeActive) {
        if (unloadAudioWhenMuted) {
            if (audioSink_.IsActive()) {
                ShutdownAudio();
                reader_->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, FALSE);
            }
        } else if (audioSink_.IsActive()) {
            audioSink_.SetVolume(0.0f);
        }
    } else {
        if (!audioSink_.IsActive()) {
            InitAudioStreamAndWasapi(volume);
        } else {
            audioSink_.SetVolume(volume);
        }
    }
}

void MediaSourceSlot::PumpAudioUntil(int64_t target100ns) {
    if (!audioSink_.IsActive() || !reader_) return;

    for (int iter = 0; iter < 4; ++iter) {
        uint32_t avail = audioSink_.AvailableFrames();
        if (avail == 0) break;

        DWORD flags = 0;
        LONGLONG ts = 0;
        ComPtr<IMFSample> sample;
        HRESULT hr = reader_->ReadSample(
            MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, &ts, sample.Put());
        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM) || !sample) {
            break;
        }

        ComPtr<IMFMediaBuffer> buf;
        if (SUCCEEDED(sample->ConvertToContiguousBuffer(buf.Put())) && buf) {
            BYTE* ptr = nullptr;
            DWORD len = 0;
            if (SUCCEEDED(buf->Lock(&ptr, nullptr, &len)) && ptr && len > 0 && audioBlockAlign_ > 0) {
                uint32_t frames = len / audioBlockAlign_;
                uint32_t toWrite = std::min(frames, avail);
                if (toWrite > 0) {
                    audioSink_.WriteFrames(ptr, toWrite);
                }
                buf->Unlock();
            }
        }
        if (ts > target100ns + 800000) break;
    }
}

bool MediaSourceSlot::Seek(double seconds) {
    if (!reader_ || !telemetry_.isVideo) return false;
    double clamped = std::clamp(seconds, 0.0, std::max(0.0, telemetry_.durationSec));
    int64_t target100ns = static_cast<int64_t>(clamped * 10000000.0);

    reader_->Flush(MF_SOURCE_READER_ALL_STREAMS);
    PROPVARIANT var;
    PropVariantInit(&var);
    var.vt = VT_I8;
    var.hVal.QuadPart = target100ns;
    HRESULT hr = reader_->SetCurrentPosition(GUID_NULL, var);
    PropVariantClear(&var);
    if (FAILED(hr)) return false;

    clockAnchorQpc_ = GetQpcNow();
    clockMediaAnchor100ns_ = target100ns;
    lastSample100ns_ = target100ns - 1;
    telemetry_.currentTimeSec = clamped;
    telemetry_.ended = false;
    forceRedraw_ = true;
    return true;
}

void MediaSourceSlot::ResetClock(int64_t qpcNow) {
    clockAnchorQpc_ = qpcNow;
    if (lastSample100ns_ >= 0) {
        clockMediaAnchor100ns_ = lastSample100ns_;
    }
}

bool MediaSourceSlot::Step(
    D3D11Renderer& renderer,
    bool paused,
    int fpsLimit,
    const WallpaperEntry& entry,
    bool unloadAudioWhenMuted,
    int64_t qpcNow,
    int64_t qpcFreq,
    bool& outNeedsPresent)
{
    outNeedsPresent = false;
    if (!telemetry_.loaded) return false;

    if (kind_ == MediaKind::Image) {
        if (forceRedraw_) {
            forceRedraw_ = false;
            outNeedsPresent = staticUploaded_;
        }
        return true;
    }

    if (kind_ == MediaKind::AnimatedGif) {
        return StepAnimatedGif(renderer, paused, entry, qpcNow, qpcFreq, outNeedsPresent);
    }

    SyncAudioSettings(entry.muted, entry.volume, entry.playbackSpeed, unloadAudioWhenMuted);
    return StepVideo(renderer, paused, fpsLimit, entry, qpcNow, qpcFreq, outNeedsPresent);
}

bool MediaSourceSlot::StepVideo(
    D3D11Renderer& renderer,
    bool paused,
    int fpsLimit,
    const WallpaperEntry& entry,
    int64_t qpcNow,
    int64_t qpcFreq,
    bool& outNeedsPresent)
{
    if (!reader_) return false;

    if (paused) {
        ResetClock(qpcNow);
        if (forceRedraw_ && lastSample100ns_ >= 0) {
            forceRedraw_ = false;
            outNeedsPresent = true;
        }
        return true;
    }

    double elapsedSec = static_cast<double>(qpcNow - clockAnchorQpc_) / static_cast<double>(std::max<int64_t>(1, qpcFreq));
    int64_t target100ns = clockMediaAnchor100ns_ + static_cast<int64_t>(elapsedSec * entry.playbackSpeed * 10000000.0);

    // Re-anchor clock if system slept/stalled (> 0.5s behind) so video never fast-forwards frantically
    if (lastSample100ns_ >= 0 && (target100ns - lastSample100ns_) > 5000000LL) {
        clockAnchorQpc_ = qpcNow;
        clockMediaAnchor100ns_ = lastSample100ns_;
        target100ns = lastSample100ns_;
    }

    // Check FPS cap pacing
    bool presentIntervalReached = true;
    if (fpsLimit > 0 && lastPresentQpc_ > 0) {
        double sincePresent = static_cast<double>(qpcNow - lastPresentQpc_) / static_cast<double>(std::max<int64_t>(1, qpcFreq));
        if (sincePresent < (1.0 / static_cast<double>(fpsLimit)) * 0.92) {
            presentIntervalReached = false;
        }
    }

    if (lastSample100ns_ >= 0 && lastSample100ns_ > target100ns) {
        if (forceRedraw_) {
            forceRedraw_ = false;
            outNeedsPresent = true;
        }
        return true;
    }

    // Decode up to 3 samples if catching up slightly, uploading only the newest sample when interval reached
    ComPtr<IMFSample> latestSample;
    LONGLONG latestTs = lastSample100ns_;
    bool hitEnd = false;

    for (int step = 0; step < 3; ++step) {
        DWORD flags = 0;
        LONGLONG ts = 0;
        ComPtr<IMFSample> sample;
        HRESULT hr = reader_->ReadSample(
            MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &ts, sample.Put());

        if (FAILED(hr)) {
            telemetry_.errorMessage = "Video read error";
            return false;
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            hitEnd = true;
            break;
        }
        if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
            ComPtr<IMFMediaType> cur;
            if (SUCCEEDED(reader_->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, cur.Put()))) {
                ExtractMediaTypeFormat(cur.Get());
            }
        }
        if (sample) {
            latestSample = std::move(sample);
            latestTs = ts;
            if (latestTs >= target100ns) break;
        }
    }

    if (latestSample && (presentIntervalReached || lastSample100ns_ < 0 || forceRedraw_)) {
        ComPtr<IMFMediaBuffer> buf;
        if (SUCCEEDED(latestSample->GetBufferByIndex(0, buf.Put())) && buf) {
            bool uploaded = false;
            ComPtr<IMFDXGIBuffer> dxgiBuf;
            if (SUCCEEDED(buf->QueryInterface(IID_PPV_ARGS(dxgiBuf.Put()))) && dxgiBuf) {
                ComPtr<ID3D11Texture2D> srcTex;
                UINT subIdx = 0;
                if (SUCCEEDED(dxgiBuf->GetResource(IID_PPV_ARGS(srcTex.Put()))) &&
                    SUCCEEDED(dxgiBuf->GetSubresourceIndex(&subIdx))) {
                    uploaded = renderer.UploadGpuTexture(slotIndex_, srcTex.Get(), subIdx, frameDesc_);
                }
            }

            if (!uploaded) {
                ComPtr<IMF2DBuffer> buf2d;
                if (SUCCEEDED(buf->QueryInterface(IID_PPV_ARGS(buf2d.Put()))) && buf2d) {
                    BYTE* ptr = nullptr;
                    LONG pitch = 0;
                    if (SUCCEEDED(buf2d->Lock2D(&ptr, &pitch)) && ptr) {
                        if (!frameDesc_.isBgra && pitch != frameDesc_.texWidth) {
                            auto packed = PackNv12Contiguous(ptr, pitch, frameDesc_.texWidth, frameDesc_.texHeight);
                            uploaded = renderer.UploadCpuPixels(
                                slotIndex_, packed.data(), frameDesc_.texWidth, frameDesc_.texWidth, frameDesc_);
                        } else {
                            uploaded = renderer.UploadCpuPixels(slotIndex_, ptr, pitch, pitch, frameDesc_);
                        }
                        buf2d->Unlock2D();
                    }
                } else {
                    BYTE* ptr = nullptr;
                    DWORD curLen = 0;
                    if (SUCCEEDED(buf->Lock(&ptr, nullptr, &curLen)) && ptr) {
                        int pitch = frameDesc_.isBgra ? (frameDesc_.texWidth * 4) : frameDesc_.texWidth;
                        uploaded = renderer.UploadCpuPixels(slotIndex_, ptr, pitch, pitch, frameDesc_);
                        buf->Unlock();
                    }
                }
            }

            if (uploaded) {
                lastSample100ns_ = latestTs;
                telemetry_.currentTimeSec = static_cast<double>(latestTs) / 10000000.0;
                lastPresentQpc_ = qpcNow;
                outNeedsPresent = true;
                forceRedraw_ = false;
            }
        }
        latestSample.Reset();
    } else if (forceRedraw_ && lastSample100ns_ >= 0) {
        forceRedraw_ = false;
        outNeedsPresent = true;
    }

    if (audioSink_.IsActive()) {
        PumpAudioUntil(target100ns);
    }

    if (hitEnd) {
        if (entry.loop) {
            Seek(0.0);
        } else {
            telemetry_.ended = true;
        }
    }
    return true;
}

bool MediaSourceSlot::OpenStaticImage(D3D11Renderer& renderer, const std::wstring& wpath) {
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(
            CLSID_WICImagingFactory,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(factory.Put())))) {
        telemetry_.errorMessage = "Failed to initialize WIC";
        return false;
    }

    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromFilename(
            wpath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.Put()))) {
        telemetry_.errorMessage = "Cannot open image file";
        return false;
    }

    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, frame.Put()))) return false;

    UINT w = 0, h = 0;
    if (FAILED(frame->GetSize(&w, &h)) || w == 0 || h == 0) return false;

    ComPtr<IWICFormatConverter> conv;
    if (FAILED(factory->CreateFormatConverter(conv.Put()))) return false;
    if (FAILED(conv->Initialize(
            frame.Get(),
            GUID_WICPixelFormat32bppBGRA,
            WICBitmapDitherTypeNone,
            nullptr,
            0.0,
            WICBitmapPaletteTypeCustom))) {
        return false;
    }

    // Cap absurdly massive images (e.g. > 3840px) only if needed, otherwise upload direct BGRA
    UINT stride = w * 4;
    std::vector<uint8_t> pixels(static_cast<size_t>(stride) * h);
    if (FAILED(conv->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()))) {
        return false;
    }

    frameDesc_ = FrameDescriptor{};
    frameDesc_.texWidth = static_cast<int>(w);
    frameDesc_.texHeight = static_cast<int>(h);
    frameDesc_.visibleWidth = static_cast<int>(w);
    frameDesc_.visibleHeight = static_cast<int>(h);
    frameDesc_.isBgra = true;

    bool ok = renderer.UploadCpuPixels(slotIndex_, pixels.data(), static_cast<int>(stride), 0, frameDesc_);
    // Temporary buffer + WIC factory freed immediately upon return -> 0MB static image CPU overhead!
    if (!ok) return false;

    telemetry_.loaded = true;
    telemetry_.isVideo = false;
    telemetry_.width = static_cast<int>(w);
    telemetry_.height = static_cast<int>(h);
    telemetry_.pixelFormatName = "BGRA (Static)";
    staticUploaded_ = true;
    forceRedraw_ = true;
    return true;
}

bool MediaSourceSlot::OpenAnimatedGif(D3D11Renderer& renderer, const std::wstring& wpath) {
    if (FAILED(CoCreateInstance(
            CLSID_WICImagingFactory,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(gifFactory_.Put())))) {
        return false;
    }
    if (FAILED(gifFactory_->CreateDecoderFromFilename(
            wpath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, gifDecoder_.Put()))) {
        return false;
    }
    if (FAILED(gifDecoder_->GetFrameCount(&gifFrameCount_)) || gifFrameCount_ == 0) {
        return false;
    }
    if (gifFrameCount_ == 1) {
        gifDecoder_.Reset();
        gifFactory_.Reset();
        return OpenStaticImage(renderer, wpath);
    }

    ComPtr<IWICBitmapFrameDecode> firstFrame;
    if (FAILED(gifDecoder_->GetFrame(0, firstFrame.Put()))) return false;
    UINT w = 0, h = 0;
    firstFrame->GetSize(&w, &h);
    if (w == 0 || h == 0) return false;

    frameDesc_ = FrameDescriptor{};
    frameDesc_.texWidth = static_cast<int>(w);
    frameDesc_.texHeight = static_cast<int>(h);
    frameDesc_.visibleWidth = static_cast<int>(w);
    frameDesc_.visibleHeight = static_cast<int>(h);
    frameDesc_.isBgra = true;

    gifCanvas_.assign(static_cast<size_t>(w) * h * 4, 0);
    gifCurrentFrame_ = 0;
    gifNextFrameQpc_ = 0;

    telemetry_.loaded = true;
    telemetry_.isVideo = true;
    telemetry_.width = static_cast<int>(w);
    telemetry_.height = static_cast<int>(h);
    telemetry_.pixelFormatName = "BGRA (GIF)";
    forceRedraw_ = true;
    return true;
}

bool MediaSourceSlot::StepAnimatedGif(
    D3D11Renderer& renderer,
    bool paused,
    const WallpaperEntry& entry,
    int64_t qpcNow,
    int64_t qpcFreq,
    bool& outNeedsPresent)
{
    if (!gifDecoder_ || !gifFactory_ || gifFrameCount_ == 0) return false;
    if (paused) {
        if (forceRedraw_) {
            forceRedraw_ = false;
            outNeedsPresent = true;
        }
        return true;
    }
    if (gifNextFrameQpc_ > 0 && qpcNow < gifNextFrameQpc_) {
        if (forceRedraw_) {
            forceRedraw_ = false;
            outNeedsPresent = true;
        }
        return true;
    }

    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(gifDecoder_->GetFrame(gifCurrentFrame_, frame.Put()))) return false;

    UINT fw = 0, fh = 0;
    frame->GetSize(&fw, &fh);
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(gifFactory_->CreateFormatConverter(conv.Put()))) return false;
    if (FAILED(conv->Initialize(
            frame.Get(),
            GUID_WICPixelFormat32bppBGRA,
            WICBitmapDitherTypeNone,
            nullptr,
            0.0,
            WICBitmapPaletteTypeCustom))) {
        return false;
    }

    if (fw == static_cast<UINT>(frameDesc_.texWidth) && fh == static_cast<UINT>(frameDesc_.texHeight)) {
        UINT stride = fw * 4;
        conv->CopyPixels(nullptr, stride, static_cast<UINT>(gifCanvas_.size()), gifCanvas_.data());
        renderer.UploadCpuPixels(slotIndex_, gifCanvas_.data(), static_cast<int>(stride), 0, frameDesc_);
    }

    // Read GIF delay metadata (in 10ms ticks)
    double delaySec = 0.08;
    ComPtr<IWICMetadataQueryReader> meta;
    if (SUCCEEDED(frame->GetMetadataQueryReader(meta.Put())) && meta) {
        PROPVARIANT prop;
        PropVariantInit(&prop);
        if (SUCCEEDED(meta->GetMetadataByName(L"/grctlext/Delay", &prop))) {
            if (prop.vt == VT_UI2 && prop.uiVal > 0) {
                delaySec = std::max(0.02, static_cast<double>(prop.uiVal) * 0.01);
            }
            PropVariantClear(&prop);
        }
    }

    delaySec /= std::max(0.25f, entry.playbackSpeed);
    gifNextFrameQpc_ = qpcNow + static_cast<int64_t>(delaySec * static_cast<double>(qpcFreq));
    gifCurrentFrame_ = (gifCurrentFrame_ + 1) % gifFrameCount_;
    if (gifCurrentFrame_ == 0 && !entry.loop) {
        telemetry_.ended = true;
    }
    outNeedsPresent = true;
    forceRedraw_ = false;
    return true;
}

} // namespace luminawall

#else

namespace luminawall {
void InitializeMediaSubsystem() {}
void ShutdownMediaSubsystem() {}
MediaSourceSlot::~MediaSourceSlot() = default;
bool MediaSourceSlot::Open(int, D3D11Renderer&, const WallpaperEntry&, DecodePreference, bool) { return true; }
void MediaSourceSlot::Close(D3D11Renderer&) {}
bool MediaSourceSlot::Step(D3D11Renderer&, bool, int, const WallpaperEntry&, bool, int64_t, int64_t, bool& p) { p = false; return true; }
bool MediaSourceSlot::Seek(double) { return true; }
void MediaSourceSlot::SyncAudioSettings(bool, float, float, bool) {}
void MediaSourceSlot::ResetClock(int64_t) {}
} // namespace luminawall

#endif
