#pragma once

#include <cstdint>

namespace luminawall {

// Lightweight WASAPI shared-mode PCM float sink; completely unloaded when muted.
class AudioSink {
public:
    AudioSink() = default;
    ~AudioSink();

    AudioSink(const AudioSink&) = delete;
    AudioSink& operator=(const AudioSink&) = delete;

    // Initializes WASAPI using default endpoint mix format; outputs negotiated sample rate & channels.
    bool Initialize(float volume, uint32_t& outSampleRate, uint16_t& outChannels, uint16_t& outBlockAlign);
    void Shutdown();

    bool IsActive() const;
    void SetVolume(float volume);
    uint32_t AvailableFrames() const;
    bool WriteFrames(const void* data, uint32_t frameCount);

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

} // namespace luminawall
