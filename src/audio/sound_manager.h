#pragma once

// Portable 32-voice PCM audio mixer replacing DirectMusic 8 (Sound_InitManager VA 0x00457840,
// Sound_LoadWavSegment VA 0x00457D30, Sound_LoadEndingTrack VA 0x00458000,
// Sound_StopAll VA 0x00458160, Sound_SetEnabled VA 0x00458180, g_SoundSfxTable VA 0x004E5BF0).

#include "audio/wav_decoder.h"
#include "platform/config.h"

#include <SDL_audio.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

namespace osaka::audio {

struct SoundCatalogEntry {
    const char* logical_id;   // Logical ID in g_SoundSfxTable (VA 0x004E5BF0) or "ending"
    const char* archive_id;   // "sound00" or "sound01"
    const char* archive_path; // Path inside the .bin archive
};

// Returns all 25 cataloged audio assets (24 SFX from sound00.bin + ending track from sound01.bin).
std::span<const SoundCatalogEntry> sound_catalog();

// Finds a sound catalog entry by logical ID (case-sensitive or case-insensitive fallback).
const SoundCatalogEntry* find_sound_entry(std::string_view logical_id);

enum class AudioBackend : uint8_t {
    Sdl2 = 0, // Opens real SDL2 audio device (falls back gracefully if unavailable)
    Null = 1, // Headless software mixer (for automated CTest / CI)
};

class SoundManager {
public:
    static constexpr size_t kMaxVoices = 32u; // Matches InitAudio pchannels=0x20 (VA 0x00457913)

    SoundManager() = default;
    ~SoundManager();

    SoundManager(const SoundManager&) = delete;
    SoundManager& operator=(const SoundManager&) = delete;

    // Initializes audio device (or Null backend) and preloads all 24 SFX from sound00.bin.
    // Respects cfg.sound_mode (VA 0x00457840). Never writes to data_dir.
    bool init(const std::filesystem::path& data_dir,
              const osaka::platform::AppConfig& cfg,
              AudioBackend backend = AudioBackend::Sdl2,
              std::string* error_out = nullptr);

    // Initializes only the audio backend without loading game archives (for synthetic unit tests).
    bool init_empty(bool enabled = true,
                    AudioBackend backend = AudioBackend::Null,
                    std::string* error_out = nullptr);

    void shutdown();

    // Registers a decoded clip under a logical ID (useful for tests or custom clips).
    void register_clip(std::string_view logical_id, std::shared_ptr<const DecodedAudio> clip);

    // Loads sound/ed_mix_master.wav on demand from sound01.bin (Sound_LoadEndingTrack VA 0x00458000).
    bool load_ending_track(std::string* error_out = nullptr);

    // Stops playback and frees ed_mix_master.wav (Sound_UnloadEndingTrack VA 0x00458120).
    void unload_ending_track();

    // Plays a preloaded SFX by logical ID (Sound_PlayByName VA 0x00457FA0).
    // Returns active voice handle (> 0), or 0 if sound is disabled or ID not found.
    uint32_t play(std::string_view logical_id, float volume = 1.0f, bool loop = false);

    // Plays ed_mix_master.wav (auto-loads if not yet loaded, Sound_PlayEnding VA 0x004580E0).
    uint32_t play_ending(float volume = 1.0f, bool loop = false);

    void stop_voice(uint32_t voice_handle);

    // Silences all active voices immediately (Sound_StopAll VA 0x00458160).
    void stop_all();

    // Toggles SoundMode (Sound_SetEnabled VA 0x00458180): disabling immediately silences all voices.
    void set_enabled(bool enabled);
    bool is_enabled() const { return enabled_; }

    void set_master_volume(float volume);
    float master_volume() const { return master_volume_; }

    size_t loaded_sfx_count() const { return clips_.size(); }
    bool is_ending_loaded() const { return ending_clip_ != nullptr; }
    size_t active_voice_count() const;
    bool is_device_open() const { return device_id_ != 0u; }
    const DecodedAudio* find_clip(std::string_view logical_id) const;

    // Renders `frame_count` interleaved stereo float frames into `out_stereo`.
    // Invoked automatically by the SDL2 audio callback or manually in Null/headless tests.
    void mix_frames(float* out_stereo, size_t frame_count);

private:
    struct Voice {
        uint32_t handle = 0;
        std::shared_ptr<const DecodedAudio> clip;
        size_t cursor_frame = 0;
        float volume = 1.0f;
        bool loop = false;
        bool active = false;
    };

    static void SDLCALL sdl_audio_callback(void* userdata, Uint8* stream, int len);
    uint32_t start_clip_locked(const std::shared_ptr<const DecodedAudio>& clip,
                               float volume,
                               bool loop);

    std::filesystem::path data_dir_;
    SDL_AudioDeviceID device_id_ = 0;
    bool sdl_audio_owned_ = false;
    bool enabled_ = true;
    float master_volume_ = 1.0f;
    uint32_t next_handle_ = 1;

    std::unordered_map<std::string, std::shared_ptr<const DecodedAudio>> clips_;
    std::shared_ptr<const DecodedAudio> ending_clip_;

    mutable std::mutex mix_mutex_;
    std::array<Voice, kMaxVoices> voices_{};
};

} // namespace osaka::audio
