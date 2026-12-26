#include "AudioSink.hpp"

#ifdef _WIN32
#include "../core/WinUtils.hpp"
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <algorithm>
#include <cstring>

namespace luminawall {

struct AudioSink::Impl {
    ComPtr<IMMDeviceEnumerator> mmEnum;
    ComPtr<IMMDevice> mmDevice;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> renderClient;
    ComPtr<ISimpleAudioVolume> volumeCtrl;
    UINT32 bufferFrames = 0;
    UINT32 blockAlign = 0;
    bool active = false;
};

AudioSink::~AudioSink() {
    Shutdown();
}

bool AudioSink::Initialize(float volume, uint32_t& outSampleRate, uint16_t& outChannels, uint16_t& outBlockAlign) {
    Shutdown();
    impl_ = new Impl();

    if (FAILED(CoCreateInstance(
            __uuidof(MMDeviceEnumerator),
            nullptr,
            CLSCTX_ALL,
            IID_PPV_ARGS(impl_->mmEnum.Put())))) {
        Shutdown();
        return false;
    }

    if (FAILED(impl_->mmEnum->GetDefaultAudioEndpoint(eRender, eConsole, impl_->mmDevice.Put()))) {
        Shutdown();
        return false;
    }

    if (FAILED(impl_->mmDevice->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, impl_->client.PutVoid()))) {
        Shutdown();
        return false;
    }

    WAVEFORMATEX* mix = nullptr;
    if (FAILED(impl_->client->GetMixFormat(&mix)) || !mix) {
        Shutdown();
        return false;
    }

    outSampleRate = mix->nSamplesPerSec;
    outChannels = mix->nChannels;
    outBlockAlign = mix->nBlockAlign;
    impl_->blockAlign = mix->nBlockAlign;

    HRESULT hr = impl_->client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1200000, 0, mix, nullptr);
    CoTaskMemFree(mix);
    if (FAILED(hr)) {
        Shutdown();
        return false;
    }

    if (FAILED(impl_->client->GetBufferSize(&impl_->bufferFrames)) ||
        FAILED(impl_->client->GetService(IID_PPV_ARGS(impl_->renderClient.Put())))) {
        Shutdown();
        return false;
    }

    if (SUCCEEDED(impl_->client->GetService(IID_PPV_ARGS(impl_->volumeCtrl.Put())))) {
        impl_->volumeCtrl->SetMasterVolume(std::clamp(volume, 0.0f, 1.0f), nullptr);
    }

    impl_->client->Start();
    impl_->active = true;
    return true;
}

void AudioSink::Shutdown() {
    if (!impl_) return;
    if (impl_->client) {
        impl_->client->Stop();
    }
    delete impl_;
    impl_ = nullptr;
}

bool AudioSink::IsActive() const {
    return impl_ && impl_->active;
}

void AudioSink::SetVolume(float volume) {
    if (impl_ && impl_->volumeCtrl) {
        impl_->volumeCtrl->SetMasterVolume(std::clamp(volume, 0.0f, 1.0f), nullptr);
    }
}

uint32_t AudioSink::AvailableFrames() const {
    if (!impl_ || !impl_->client || !impl_->active) return 0;
    UINT32 padding = 0;
    if (FAILED(impl_->client->GetCurrentPadding(&padding))) return 0;
    if (padding >= impl_->bufferFrames / 2) return 0;
    return impl_->bufferFrames - padding;
}

bool AudioSink::WriteFrames(const void* data, uint32_t frameCount) {
    if (!impl_ || !impl_->renderClient || !data || frameCount == 0 || impl_->blockAlign == 0) return false;
    BYTE* dst = nullptr;
    if (FAILED(impl_->renderClient->GetBuffer(frameCount, &dst)) || !dst) return false;
    std::memcpy(dst, data, static_cast<size_t>(frameCount) * impl_->blockAlign);
    impl_->renderClient->ReleaseBuffer(frameCount, 0);
    return true;
}

} // namespace luminawall

#else

namespace luminawall {
AudioSink::~AudioSink() = default;
bool AudioSink::Initialize(float, uint32_t&, uint16_t&, uint16_t&) { return false; }
void AudioSink::Shutdown() {}
bool AudioSink::IsActive() const { return false; }
void AudioSink::SetVolume(float) {}
uint32_t AudioSink::AvailableFrames() const { return 0; }
bool AudioSink::WriteFrames(const void*, uint32_t) { return false; }
} // namespace luminawall

#endif
