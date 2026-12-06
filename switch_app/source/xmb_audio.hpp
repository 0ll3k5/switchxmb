#pragma once

#include <cstdint>
#include <switch.h>

namespace xmb {

/**
 * Lightweight 48 kHz PCM synthesizer using libnx audout for crystalline PS3 XMB clicks
 * without external WAV files or SDL2_mixer dependencies.
 */
class XmbAudio {
public:
    bool Init();
    void Shutdown();

    void PlayTick(bool enabled);
    void PlayConfirm(bool enabled);
    void PlayCancel(bool enabled);

private:
    void PlayTone(float freqStart, float freqEnd, float durationMs, float gain);

    bool initialized_ = false;
    bool bufferInFlight_ = false;
    uint8_t* pcmBuf_ = nullptr;
    size_t bufSize_ = 0;
    AudioOutBuffer audBuf_{};
};

} // namespace xmb
