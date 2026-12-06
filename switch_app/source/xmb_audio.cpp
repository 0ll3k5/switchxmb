#include "xmb_audio.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <malloc.h>

namespace xmb {

static constexpr uint32_t kSampleRate = 48000;
static constexpr uint32_t kMaxSamples = 4800; // 100 ms max buffer

bool XmbAudio::Init() {
    if (R_FAILED(audoutInitialize())) {
        return false;
    }
    if (R_FAILED(audoutStartAudioOut())) {
        audoutExit();
        return false;
    }

    // libnx audout requires 0x1000-byte aligned buffer
    size_t rawBytes = kMaxSamples * 2 * sizeof(int16_t);
    bufSize_ = (rawBytes + 0xFFF) & ~static_cast<size_t>(0xFFF);
    pcmBuf_ = static_cast<uint8_t*>(memalign(0x1000, bufSize_));
    if (!pcmBuf_) {
        audoutStopAudioOut();
        audoutExit();
        return false;
    }
    std::memset(pcmBuf_, 0, bufSize_);

    initialized_ = true;
    return true;
}

void XmbAudio::Shutdown() {
    if (!initialized_) return;
    audoutStopAudioOut();
    audoutExit();
    if (pcmBuf_) {
        free(pcmBuf_);
        pcmBuf_ = nullptr;
    }
    initialized_ = false;
}

void XmbAudio::PlayTone(float freqStart, float freqEnd, float durationMs, float gain) {
    if (!initialized_ || !pcmBuf_) return;

    if (bufferInFlight_) {
        AudioOutBuffer* released = nullptr;
        u32 releasedCount = 0;
        if (R_SUCCEEDED(audoutGetReleasedAudioOutBuffer(&released, &releasedCount)) && releasedCount > 0) {
            bufferInFlight_ = false;
        } else {
            return;
        }
    }

    uint32_t samples = std::min<uint32_t>(
        kMaxSamples,
        static_cast<uint32_t>((durationMs / 1000.0f) * kSampleRate)
    );
    auto* out = reinterpret_cast<int16_t*>(pcmBuf_);
    std::memset(pcmBuf_, 0, bufSize_);

    float phase = 0.0f;
    for (uint32_t i = 0; i < samples; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(samples);
        float freq = freqStart + (freqEnd - freqStart) * t;
        phase += (2.0f * 3.14159265f * freq) / static_cast<float>(kSampleRate);
        float env = (1.0f - t) * (1.0f - t);
        if (i < 60) env *= (static_cast<float>(i) / 60.0f);
        float val = std::sin(phase) * env * gain * 32767.0f;
        int16_t s = static_cast<int16_t>(val);
        out[i * 2]     = s;
        out[i * 2 + 1] = s;
    }

    audBuf_.next = nullptr;
    audBuf_.buffer = pcmBuf_;
    audBuf_.buffer_size = bufSize_;
    audBuf_.data_size = samples * 2 * sizeof(int16_t);
    audBuf_.data_offset = 0;

    if (R_SUCCEEDED(audoutAppendAudioOutBuffer(&audBuf_))) {
        bufferInFlight_ = true;
    }
}

void XmbAudio::PlayTick(bool enabled) {
    if (enabled) PlayTone(1850.0f, 1180.0f, 18.0f, 0.14f);
}

void XmbAudio::PlayConfirm(bool enabled) {
    if (enabled) PlayTone(1120.0f, 1760.0f, 48.0f, 0.20f);
}

void XmbAudio::PlayCancel(bool enabled) {
    if (enabled) PlayTone(760.0f, 440.0f, 40.0f, 0.18f);
}

} // namespace xmb
