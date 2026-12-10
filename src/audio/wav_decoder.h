#pragma once

// Portable RIFF/WAVE PCM decoder with resampling to 44100 Hz stereo float.
// Supports all 25 WAV assets in sound00.bin and sound01.bin (16-bit PCM mono/stereo,
// 22050 Hz and 44100 Hz, with optional trailing cue/LIST chunks).

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace osaka::audio {

constexpr uint32_t kMixerSampleRate = 44100u;
constexpr uint32_t kMixerChannels = 2u;

struct WavMetadata {
    uint16_t format_tag = 0; // 1 = WAVE_FORMAT_PCM
    uint16_t channels = 0;
    uint32_t sample_rate = 0;
    uint16_t bits_per_sample = 0;
    uint32_t source_frames = 0;
};

struct DecodedAudio {
    WavMetadata meta{};
    // Interleaved stereo float samples [-1.0, +1.0] resampled to kMixerSampleRate (44100 Hz).
    std::vector<float> stereo_samples;

    size_t frame_count() const { return stereo_samples.size() / kMixerChannels; }
    double duration_seconds() const {
        return static_cast<double>(frame_count()) / static_cast<double>(kMixerSampleRate);
    }
};

bool decode_wav_pcm(std::span<const uint8_t> bytes,
                    DecodedAudio& out_audio,
                    std::string* error_out = nullptr);

} // namespace osaka::audio
