#include "audio/sound_manager.h"

#include "assets/bin_archive.h"
#include "assets/bin_manifest.h"

#include <SDL.h>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace osaka::audio {

namespace {

// Exact 24 SFX entries from g_SoundSfxTable (VA 0x004E5BF0..0x004E5CAF)
// plus the ending track from Sound_LoadEndingTrack (VA 0x00458000 / 0x0050D600).
constexpr SoundCatalogEntry kSoundCatalog[] = {
    {"tvJingle",      "sound00", "sound/Azu_005.wav"},
    {"tvRegi",        "sound00", "sound/register.wav"},
    {"chime",         "sound00", "sound/chime000.wav"},
    {"lightSaber",    "sound00", "sound/s_001.wav"},
    {"teleporterIn",  "sound00", "sound/esp_001.wav"},
    {"teleporterOut", "sound00", "sound/esp_000.wav"},
    {"conga0",        "sound00", "sound/conga1.wav"},
    {"conga1",        "sound00", "sound/conga3b.wav"},
    {"conga2",        "sound00", "sound/conga4.wav"},
    {"conga3",        "sound00", "sound/conga2.wav"},
    {"otama",         "sound00", "sound/otama.wav"},
    {"bodyBlade",     "sound00", "sound/heli2.wav"},
    {"doorOut",       "sound00", "sound/LF001_eL.wav"},
    {"doorIn",        "sound00", "sound/LF010_eL.wav"},
    {"chair0",        "sound00", "sound/ko.wav"},
    {"chair1",        "sound00", "sound/ga.wav"},
    {"furo0",         "sound00", "sound/zabar.wav"},
    {"furo1",         "sound00", "sound/pitya_1.wav"},
    {"furo2",         "sound00", "sound/pitya_2.wav"},
    {"furo3",         "sound00", "sound/hanauta_1.wav"},
    {"kettei",        "sound00", "sound/kettei.wav"},
    {"cancel",        "sound00", "sound/cansel.wav"},
    {"open",          "sound00", "sound/open.wav"},
    {"tvBroken",      "sound00", "sound/bakuhatu.wav"},
    {"ending",        "sound01", "sound/ed_mix_master.wav"},
};

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) {
            return false;
        }
    }
    return true;
}

} // namespace

std::span<const SoundCatalogEntry> sound_catalog() {
    return std::span<const SoundCatalogEntry>(kSoundCatalog);
}

const SoundCatalogEntry* find_sound_entry(std::string_view logical_id) {
    for (const auto& entry : kSoundCatalog) {
        if (entry.logical_id == logical_id) {
            return &entry;
        }
    }
    for (const auto& entry : kSoundCatalog) {
        if (iequals(entry.logical_id, logical_id)) {
            return &entry;
        }
    }
    return nullptr;
}

SoundManager::~SoundManager() {
    shutdown();
}

bool SoundManager::init_empty(bool enabled, AudioBackend backend, std::string* error_out) {
    shutdown();
    enabled_ = enabled;
    master_volume_ = 1.0f;

    if (backend == AudioBackend::Sdl2) {
        if ((SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) == 0u) {
            if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
                if (error_out) {
                    *error_out = std::string("SDL_InitSubSystem(AUDIO) failed: ") + SDL_GetError();
                }
                return false;
            }
            sdl_audio_owned_ = true;
        }

        SDL_AudioSpec desired{};
        desired.freq = static_cast<int>(kMixerSampleRate);
        desired.format = AUDIO_F32SYS;
        desired.channels = static_cast<Uint8>(kMixerChannels);
        desired.samples = 1024;
        desired.callback = &SoundManager::sdl_audio_callback;
        desired.userdata = this;

        SDL_AudioSpec obtained{};
        device_id_ = SDL_OpenAudioDevice(nullptr, 0, &desired, &obtained, 0);
        if (device_id_ == 0u) {
            if (error_out) {
                *error_out = std::string("SDL_OpenAudioDevice failed: ") + SDL_GetError();
            }
            shutdown();
            return false;
        }
        SDL_PauseAudioDevice(device_id_, 0);
    }

    return true;
}

bool SoundManager::init(const std::filesystem::path& data_dir,
                        const osaka::platform::AppConfig& cfg,
                        AudioBackend backend,
                        std::string* error_out) {
    if (!init_empty(cfg.sound_mode != 0, backend, error_out)) {
        return false;
    }
    data_dir_ = data_dir;

    const auto* sound00_desc = osaka::assets::find_archive("sound00");
    if (sound00_desc == nullptr) {
        if (error_out) {
            *error_out = "Missing sound00 archive descriptor";
        }
        shutdown();
        return false;
    }

    osaka::assets::BinArchive sound00;
    if (!sound00.load(data_dir_, *sound00_desc, error_out)) {
        shutdown();
        return false;
    }

    for (const auto& entry : kSoundCatalog) {
        if (std::strcmp(entry.archive_id, "sound00") != 0) {
            continue;
        }
        const auto wav_bytes = sound00.find(entry.archive_path);
        if (wav_bytes.empty()) {
            if (error_out) {
                *error_out = std::string("Missing WAV in sound00.bin: ") + entry.archive_path;
            }
            shutdown();
            return false;
        }
        auto decoded = std::make_shared<DecodedAudio>();
        std::string derr;
        if (!decode_wav_pcm(wav_bytes, *decoded, &derr)) {
            if (error_out) {
                *error_out = std::string("Failed to decode ") + entry.archive_path + ": " + derr;
            }
            shutdown();
            return false;
        }
        clips_.emplace(entry.logical_id, std::move(decoded));
    }

    return true;
}

void SoundManager::shutdown() {
    stop_all();
    if (device_id_ != 0u) {
        SDL_CloseAudioDevice(device_id_);
        device_id_ = 0u;
    }
    if (sdl_audio_owned_) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        sdl_audio_owned_ = false;
    }
    {
        std::lock_guard<std::mutex> lock(mix_mutex_);
        for (auto& v : voices_) {
            v = Voice{};
        }
    }
    clips_.clear();
    ending_clip_.reset();
    data_dir_.clear();
}

void SoundManager::register_clip(std::string_view logical_id,
                                 std::shared_ptr<const DecodedAudio> clip) {
    if (logical_id == "ending") {
        ending_clip_ = std::move(clip);
    } else {
        clips_[std::string(logical_id)] = std::move(clip);
    }
}

bool SoundManager::load_ending_track(std::string* error_out) {
    if (ending_clip_ != nullptr) {
        return true;
    }
    const auto* sound01_desc = osaka::assets::find_archive("sound01");
    if (sound01_desc == nullptr) {
        if (error_out) {
            *error_out = "Missing sound01 archive descriptor";
        }
        return false;
    }
    osaka::assets::BinArchive sound01;
    if (!sound01.load(data_dir_, *sound01_desc, error_out)) {
        return false;
    }
    const auto wav_bytes = sound01.find("sound/ed_mix_master.wav");
    if (wav_bytes.empty()) {
        if (error_out) {
            *error_out = "Missing sound/ed_mix_master.wav in sound01.bin";
        }
        return false;
    }
    auto decoded = std::make_shared<DecodedAudio>();
    if (!decode_wav_pcm(wav_bytes, *decoded, error_out)) {
        return false;
    }
    ending_clip_ = std::move(decoded);
    return true;
}

void SoundManager::unload_ending_track() {
    stop_all();
    ending_clip_.reset();
}

uint32_t SoundManager::start_clip_locked(const std::shared_ptr<const DecodedAudio>& clip,
                                         float volume,
                                         bool loop) {
    if (!enabled_ || clip == nullptr || clip->frame_count() == 0u) {
        return 0u;
    }

    // Prefer an inactive slot; if all 32 voices are busy, steal the oldest voice.
    Voice* target = nullptr;
    uint32_t oldest_handle = UINT32_MAX;
    for (auto& v : voices_) {
        if (!v.active) {
            target = &v;
            break;
        }
        if (v.handle < oldest_handle) {
            oldest_handle = v.handle;
            target = &v;
        }
    }
    if (target == nullptr) {
        return 0u;
    }

    const uint32_t handle = next_handle_++;
    if (next_handle_ == 0u) {
        next_handle_ = 1u;
    }
    target->handle = handle;
    target->clip = clip;
    target->cursor_frame = 0u;
    target->volume = std::clamp(volume, 0.0f, 4.0f);
    target->loop = loop;
    target->active = true;
    return handle;
}

uint32_t SoundManager::play(std::string_view logical_id, float volume, bool loop) {
    if (iequals(logical_id, "ending")) {
        return play_ending(volume, loop);
    }

    std::shared_ptr<const DecodedAudio> clip;
    const auto it = clips_.find(std::string(logical_id));
    if (it != clips_.end()) {
        clip = it->second;
    } else {
        for (const auto& [k, v] : clips_) {
            if (iequals(k, logical_id)) {
                clip = v;
                break;
            }
        }
    }
    if (clip == nullptr) {
        return 0u;
    }

    std::lock_guard<std::mutex> lock(mix_mutex_);
    return start_clip_locked(clip, volume, loop);
}

uint32_t SoundManager::play_ending(float volume, bool loop) {
    if (!enabled_) {
        return 0u;
    }
    if (ending_clip_ == nullptr && !data_dir_.empty()) {
        if (!load_ending_track(nullptr)) {
            return 0u;
        }
    }
    std::lock_guard<std::mutex> lock(mix_mutex_);
    return start_clip_locked(ending_clip_, volume, loop);
}

void SoundManager::stop_voice(uint32_t voice_handle) {
    if (voice_handle == 0u) {
        return;
    }
    std::lock_guard<std::mutex> lock(mix_mutex_);
    for (auto& v : voices_) {
        if (v.active && v.handle == voice_handle) {
            v.active = false;
            v.clip.reset();
            break;
        }
    }
}

void SoundManager::stop_all() {
    std::lock_guard<std::mutex> lock(mix_mutex_);
    for (auto& v : voices_) {
        v.active = false;
        v.clip.reset();
    }
}

void SoundManager::set_enabled(bool enabled) {
    // Matches Sound_SetEnabled (VA 0x00458180): disabling immediately silences all voices.
    std::lock_guard<std::mutex> lock(mix_mutex_);
    enabled_ = enabled;
    if (!enabled_) {
        for (auto& v : voices_) {
            v.active = false;
            v.clip.reset();
        }
    }
}

void SoundManager::set_master_volume(float volume) {
    std::lock_guard<std::mutex> lock(mix_mutex_);
    master_volume_ = std::clamp(volume, 0.0f, 2.0f);
}

size_t SoundManager::active_voice_count() const {
    std::lock_guard<std::mutex> lock(mix_mutex_);
    size_t count = 0;
    for (const auto& v : voices_) {
        if (v.active) {
            ++count;
        }
    }
    return count;
}

const DecodedAudio* SoundManager::find_clip(std::string_view logical_id) const {
    if (iequals(logical_id, "ending")) {
        return ending_clip_.get();
    }
    const auto it = clips_.find(std::string(logical_id));
    if (it != clips_.end()) {
        return it->second.get();
    }
    for (const auto& [k, v] : clips_) {
        if (iequals(k, logical_id)) {
            return v.get();
        }
    }
    return nullptr;
}

void SoundManager::mix_frames(float* out_stereo, size_t frame_count) {
    if (out_stereo == nullptr || frame_count == 0u) {
        return;
    }
    std::fill_n(out_stereo, frame_count * kMixerChannels, 0.0f);

    std::lock_guard<std::mutex> lock(mix_mutex_);
    if (!enabled_ || master_volume_ <= 0.0f) {
        return;
    }

    for (auto& v : voices_) {
        if (!v.active || v.clip == nullptr) {
            continue;
        }
        const size_t clip_frames = v.clip->frame_count();
        if (clip_frames == 0u) {
            v.active = false;
            v.clip.reset();
            continue;
        }

        const float gain = v.volume * master_volume_;
        const float* src = v.clip->stereo_samples.data();
        size_t written = 0;

        while (written < frame_count) {
            const size_t avail = clip_frames - v.cursor_frame;
            const size_t chunk = std::min(avail, frame_count - written);
            for (size_t i = 0; i < chunk; ++i) {
                const size_t s_idx = (v.cursor_frame + i) * 2u;
                const size_t d_idx = (written + i) * 2u;
                out_stereo[d_idx + 0u] += src[s_idx + 0u] * gain;
                out_stereo[d_idx + 1u] += src[s_idx + 1u] * gain;
            }
            written += chunk;
            v.cursor_frame += chunk;

            if (v.cursor_frame >= clip_frames) {
                if (v.loop) {
                    v.cursor_frame = 0u;
                } else {
                    v.active = false;
                    v.clip.reset();
                    break;
                }
            }
        }
    }

    // Clamp final mixed output to [-1.0, +1.0] to prevent harsh wraparound distortion.
    for (size_t i = 0; i < frame_count * kMixerChannels; ++i) {
        out_stereo[i] = std::clamp(out_stereo[i], -1.0f, 1.0f);
    }
}

void SDLCALL SoundManager::sdl_audio_callback(void* userdata, Uint8* stream, int len) {
    auto* self = static_cast<SoundManager*>(userdata);
    if (self == nullptr || stream == nullptr || len <= 0) {
        return;
    }
    const size_t frame_bytes = sizeof(float) * kMixerChannels;
    const size_t frames = static_cast<size_t>(len) / frame_bytes;
    self->mix_frames(reinterpret_cast<float*>(stream), frames);
}

} // namespace osaka::audio
