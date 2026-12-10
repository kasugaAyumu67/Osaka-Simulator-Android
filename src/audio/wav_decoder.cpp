#include "audio/wav_decoder.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace osaka::audio {

namespace {

uint16_t read_u16_le(const uint8_t* p) {
    return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) |
                                 (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t read_u32_le(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

int16_t read_i16_le(const uint8_t* p) {
    return static_cast<int16_t>(read_u16_le(p));
}

bool tag_eq(const uint8_t* p, const char tag[4]) {
    return std::memcmp(p, tag, 4) == 0;
}

} // namespace

bool decode_wav_pcm(std::span<const uint8_t> bytes,
                    DecodedAudio& out_audio,
                    std::string* error_out) {
    if (bytes.size() < 12u || !tag_eq(bytes.data(), "RIFF") || !tag_eq(bytes.data() + 8, "WAVE")) {
        if (error_out) {
            *error_out = "Invalid RIFF/WAVE header";
        }
        return false;
    }

    WavMetadata meta{};
    bool has_fmt = false;
    bool has_data = false;
    size_t data_offset = 0;
    size_t data_size = 0;

    size_t off = 12u;
    while (off + 8u <= bytes.size()) {
        const uint8_t* hdr = bytes.data() + off;
        const uint32_t chunk_size = read_u32_le(hdr + 4);
        off += 8u;
        if (chunk_size > bytes.size() - off) {
            if (error_out) {
                *error_out = "Truncated WAV chunk payload";
            }
            return false;
        }

        if (tag_eq(hdr, "fmt ")) {
            if (chunk_size < 16u) {
                if (error_out) {
                    *error_out = "Truncated WAV fmt chunk";
                }
                return false;
            }
            const uint8_t* f = bytes.data() + off;
            meta.format_tag = read_u16_le(f + 0);
            meta.channels = read_u16_le(f + 2);
            meta.sample_rate = read_u32_le(f + 4);
            meta.bits_per_sample = read_u16_le(f + 14);
            has_fmt = true;
        } else if (tag_eq(hdr, "data")) {
            data_offset = off;
            data_size = chunk_size;
            has_data = true;
        }

        off += chunk_size;
        if ((chunk_size & 1u) != 0u && off < bytes.size()) {
            ++off; // RIFF chunks are word-aligned
        }
    }

    if (!has_fmt || !has_data) {
        if (error_out) {
            *error_out = "WAV missing fmt or data chunk";
        }
        return false;
    }
    if (meta.format_tag != 1u) {
        if (error_out) {
            *error_out = "Unsupported WAV format tag (expected PCM=1, got " +
                         std::to_string(meta.format_tag) + ")";
        }
        return false;
    }
    if (meta.channels != 1u && meta.channels != 2u) {
        if (error_out) {
            *error_out = "Unsupported WAV channel count: " + std::to_string(meta.channels);
        }
        return false;
    }
    if (meta.bits_per_sample != 8u && meta.bits_per_sample != 16u) {
        if (error_out) {
            *error_out = "Unsupported WAV bit depth: " + std::to_string(meta.bits_per_sample);
        }
        return false;
    }
    if (meta.sample_rate == 0u || meta.sample_rate > 192000u) {
        if (error_out) {
            *error_out = "Invalid WAV sample rate: " + std::to_string(meta.sample_rate);
        }
        return false;
    }

    const size_t bytes_per_sample = meta.bits_per_sample / 8u;
    const size_t frame_stride = bytes_per_sample * meta.channels;
    const size_t src_frames = data_size / frame_stride;
    meta.source_frames = static_cast<uint32_t>(src_frames);

    // Decode source PCM into interleaved stereo float at source sample rate.
    std::vector<float> src_stereo(src_frames * kMixerChannels);
    const uint8_t* pcm = bytes.data() + data_offset;
    for (size_t i = 0; i < src_frames; ++i) {
        const uint8_t* frame_ptr = pcm + i * frame_stride;
        float left = 0.0f;
        float right = 0.0f;
        if (meta.bits_per_sample == 16u) {
            left = static_cast<float>(read_i16_le(frame_ptr)) / 32768.0f;
            right = (meta.channels == 2u)
                        ? (static_cast<float>(read_i16_le(frame_ptr + 2u)) / 32768.0f)
                        : left;
        } else {
            left = (static_cast<float>(frame_ptr[0]) - 128.0f) / 128.0f;
            right = (meta.channels == 2u)
                        ? ((static_cast<float>(frame_ptr[1]) - 128.0f) / 128.0f)
                        : left;
        }
        src_stereo[i * 2u + 0u] = left;
        src_stereo[i * 2u + 1u] = right;
    }

    DecodedAudio result{};
    result.meta = meta;

    if (meta.sample_rate == kMixerSampleRate || src_frames == 0u) {
        result.stereo_samples = std::move(src_stereo);
    } else {
        // Linear resampling to kMixerSampleRate (e.g. exact 22050 -> 44100 Hz).
        const double ratio =
            static_cast<double>(meta.sample_rate) / static_cast<double>(kMixerSampleRate);
        const size_t dst_frames = std::max<size_t>(
            1u, static_cast<size_t>(std::llround(static_cast<double>(src_frames) / ratio)));
        result.stereo_samples.resize(dst_frames * kMixerChannels);
        for (size_t i = 0; i < dst_frames; ++i) {
            const double src_pos = static_cast<double>(i) * ratio;
            const size_t i0 = std::min<size_t>(static_cast<size_t>(src_pos), src_frames - 1u);
            const size_t i1 = std::min<size_t>(i0 + 1u, src_frames - 1u);
            const float frac = static_cast<float>(src_pos - static_cast<double>(i0));
            const float l0 = src_stereo[i0 * 2u + 0u];
            const float r0 = src_stereo[i0 * 2u + 1u];
            const float l1 = src_stereo[i1 * 2u + 0u];
            const float r1 = src_stereo[i1 * 2u + 1u];
            result.stereo_samples[i * 2u + 0u] = l0 + (l1 - l0) * frac;
            result.stereo_samples[i * 2u + 1u] = r0 + (r1 - r0) * frac;
        }
    }

    out_audio = std::move(result);
    return true;
}

} // namespace osaka::audio
