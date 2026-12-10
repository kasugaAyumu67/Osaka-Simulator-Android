// Automated unit + integration tests for Phase 5 (WAV PCM decoder, resampling, 32-voice
// software PCM mixer, looping, SoundMode=0 muting, and decoding all 25 WAVs from
// sound00.bin and sound01.bin). Reads strictly read-only from --data-dir.

#include "audio/sound_manager.h"
#include "audio/wav_decoder.h"
#include "platform/config.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void fail(const std::string& msg) {
    std::fprintf(stderr, "[FAIL] %s\n", msg.c_str());
    ++g_failures;
}

std::vector<uint8_t> make_pcm16_wav(uint16_t channels,
                                    uint32_t sample_rate,
                                    const std::vector<int16_t>& samples) {
    const uint32_t data_bytes = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
    const uint32_t riff_size = 36u + data_bytes;
    const uint32_t byte_rate = sample_rate * channels * 2u;
    const uint16_t block_align = static_cast<uint16_t>(channels * 2u);

    std::vector<uint8_t> buf;
    buf.reserve(44u + data_bytes);
    auto push_tag = [&](const char tag[4]) {
        buf.insert(buf.end(), tag, tag + 4);
    };
    auto push_u16 = [&](uint16_t v) {
        buf.push_back(static_cast<uint8_t>(v & 0xFFu));
        buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    };
    auto push_u32 = [&](uint32_t v) {
        buf.push_back(static_cast<uint8_t>(v & 0xFFu));
        buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
        buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
        buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
    };

    push_tag("RIFF");
    push_u32(riff_size);
    push_tag("WAVE");
    push_tag("fmt ");
    push_u32(16u);
    push_u16(1u); // PCM
    push_u16(channels);
    push_u32(sample_rate);
    push_u32(byte_rate);
    push_u16(block_align);
    push_u16(16u);
    push_tag("data");
    push_u32(data_bytes);
    for (int16_t s : samples) {
        push_u16(static_cast<uint16_t>(s));
    }
    return buf;
}

void test_wav_decoder_and_mixer_unit() {
    using namespace osaka::audio;

    // 1. Decode synthetic 22050 Hz mono 16-bit WAV -> resampled to 44100 Hz stereo.
    std::vector<int16_t> mono_22k(100, 16384); // ~+0.5 amplitude
    const auto wav_bytes = make_pcm16_wav(1u, 22050u, mono_22k);
    DecodedAudio decoded{};
    std::string err;
    if (!decode_wav_pcm(wav_bytes, decoded, &err)) {
        fail("decode_wav_pcm synthetic failed: " + err);
        return;
    }
    if (decoded.meta.channels != 1u || decoded.meta.sample_rate != 22050u ||
        decoded.meta.bits_per_sample != 16u || decoded.frame_count() != 200u) {
        fail("decode_wav_pcm 22050->44100 resample metadata mismatch");
        return;
    }
    if (std::fabs(decoded.stereo_samples[0] - 0.5f) > 1e-3f ||
        std::fabs(decoded.stereo_samples[1] - 0.5f) > 1e-3f) {
        fail("decode_wav_pcm sample amplitude mismatch");
    }

    // 2. Test SoundManager polyphonic overlap, loop, clamping, and SoundMode=0 muting.
    SoundManager mgr;
    if (!mgr.init_empty(true, AudioBackend::Null, &err)) {
        fail("SoundManager::init_empty failed: " + err);
        return;
    }

    auto clip_a = std::make_shared<DecodedAudio>();
    clip_a->stereo_samples.assign(8u * kMixerChannels, 0.4f); // 8 frames at +0.4

    auto clip_b = std::make_shared<DecodedAudio>();
    clip_b->stereo_samples.assign(4u * kMixerChannels, 0.3f); // 4 frames at +0.3

    mgr.register_clip("toneA", clip_a);
    mgr.register_clip("toneB", clip_b);

    const uint32_t h1 = mgr.play("toneA", 1.0f, false);
    const uint32_t h2 = mgr.play("toneB", 1.0f, true); // looping
    if (h1 == 0u || h2 == 0u || mgr.active_voice_count() != 2u) {
        fail("SoundManager simultaneous playback failed to start 2 voices");
        return;
    }

    std::vector<float> mix(10u * kMixerChannels, 0.0f);
    mgr.mix_frames(mix.data(), 10u);

    // Frames 0..7: toneA (+0.4) + toneB (+0.3, looping) = +0.7.
    // Frames 8..9: toneA finished, toneB still looping = +0.3.
    if (std::fabs(mix[0] - 0.7f) > 1e-4f || std::fabs(mix[7 * 2] - 0.7f) > 1e-4f ||
        std::fabs(mix[8 * 2] - 0.3f) > 1e-4f || mgr.active_voice_count() != 1u) {
        fail("SoundManager simultaneous mix or loop behavior mismatch");
    }

    // SoundMode = 0 must immediately silence all active voices and block new plays.
    mgr.set_enabled(false);
    if (mgr.active_voice_count() != 0u || mgr.play("toneA") != 0u) {
        fail("SoundManager::set_enabled(false) did not silence/block voices");
    }
    mgr.mix_frames(mix.data(), 4u);
    for (size_t i = 0; i < 4u * kMixerChannels; ++i) {
        if (mix[i] != 0.0f) {
            fail("SoundManager emitted non-zero audio while muted");
            break;
        }
    }

    // Re-enabling SoundMode allows playback again with master volume scaling.
    mgr.set_enabled(true);
    mgr.set_master_volume(0.5f);
    if (mgr.play("toneA", 1.0f, false) == 0u) {
        fail("SoundManager did not resume playback after set_enabled(true)");
    }
    mgr.mix_frames(mix.data(), 2u);
    if (std::fabs(mix[0] - 0.2f) > 1e-4f) {
        fail("SoundManager master volume scaling mismatch");
    }
}

void test_all_25_original_wavs(const fs::path& data_dir) {
    using namespace osaka::audio;

    osaka::platform::AppConfig cfg = osaka::platform::AppConfig::defaults();
    std::string err;
    const fs::path cfg_path = data_dir / "tsu_han.cfg";
    if (fs::exists(cfg_path)) {
        if (!osaka::platform::load_cfg_file(cfg_path, cfg, &err)) {
            fail("load_cfg_file failed: " + err);
            return;
        }
    }

    SoundManager mgr;
    if (!mgr.init(data_dir, cfg, AudioBackend::Null, &err)) {
        fail("SoundManager::init failed on original data: " + err);
        return;
    }

    if (mgr.loaded_sfx_count() != 24u) {
        fail("Expected 24 preloaded SFX from sound00.bin, got " +
             std::to_string(mgr.loaded_sfx_count()));
    }
    if (mgr.is_enabled() != (cfg.sound_mode != 0)) {
        fail("SoundManager enabled state did not mirror tsu_han.cfg SoundMode");
    }

    // Load ending track on demand from sound01.bin (23.2 MB stereo 44.1kHz).
    if (!mgr.load_ending_track(&err) || !mgr.is_ending_loaded()) {
        fail("SoundManager::load_ending_track failed: " + err);
        return;
    }

    // Verify all 25 catalog entries are decoded, finite, and non-empty.
    size_t verified = 0;
    double total_sec = 0.0;
    for (const auto& entry : sound_catalog()) {
        const DecodedAudio* clip = mgr.find_clip(entry.logical_id);
        if (clip == nullptr || clip->frame_count() == 0u) {
            fail(std::string("Missing or empty decoded clip: ") + entry.logical_id);
            continue;
        }
        if (clip->meta.format_tag != 1u || clip->meta.bits_per_sample != 16u) {
            fail(std::string("Unexpected PCM format for ") + entry.logical_id);
            continue;
        }
        for (float sample : clip->stereo_samples) {
            if (!std::isfinite(sample) || sample < -1.01f || sample > 1.01f) {
                fail(std::string("Invalid/out-of-range sample in ") + entry.logical_id);
                break;
            }
        }
        total_sec += clip->duration_seconds();
        ++verified;
    }

    if (verified != 25u) {
        fail("Expected 25 verified WAV assets, got " + std::to_string(verified));
    }

    // Exercise simultaneous SFX + ending loop + immediate mute on real assets.
    mgr.set_enabled(true);
    const uint32_t v_sfx1 = mgr.play("kettei");
    const uint32_t v_sfx2 = mgr.play("tvRegi"); // 22050 Hz resampled asset
    const uint32_t v_end = mgr.play_ending(0.8f, true);
    if (v_sfx1 == 0u || v_sfx2 == 0u || v_end == 0u || mgr.active_voice_count() != 3u) {
        fail("Failed to overlap 3 real audio voices");
    }

    std::vector<float> mix(512u * kMixerChannels, 0.0f);
    mgr.mix_frames(mix.data(), 512u);
    float peak = 0.0f;
    for (float s : mix) {
        peak = std::max(peak, std::fabs(s));
    }
    if (peak <= 1e-4f || peak > 1.0f) {
        fail("Unexpected mixed peak amplitude on real audio voices: " + std::to_string(peak));
    }

    mgr.set_enabled(false);
    if (mgr.active_voice_count() != 0u) {
        fail("SoundMode=0 failed to stop active real voices");
    }

    mgr.unload_ending_track();
    if (mgr.is_ending_loaded()) {
        fail("unload_ending_track did not release ed_mix_master.wav");
    }

    std::printf("[ok] Decoded & verified all %zu WAV assets (24 SFX + ed_mix_master.wav, "
                "total=%.2fs, 3-voice mix peak=%.3f)\n",
                verified,
                total_sec,
                peak);
}

} // namespace

int main(int argc, char* argv[]) {
    fs::path data_dir;
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--data-dir" && i + 1 < argc) {
            data_dir = argv[++i];
        }
    }

    test_wav_decoder_and_mixer_unit();

    if (!data_dir.empty()) {
        if (fs::exists(data_dir)) {
            test_all_25_original_wavs(data_dir);
        } else {
            std::printf("[skip] Data directory not found (%s)\n", data_dir.string().c_str());
        }
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "[FAILED] %d assertion(s) failed.\n", g_failures);
        return 1;
    }
    return 0;
}
