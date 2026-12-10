# 07 — Subsistema de Áudio (DirectMusic 8 → Mixer PCM Portátil)

Especificação técnica do motor de áudio de `tsu_han.exe` (`ImageBase = 0x00400000`) e sua reimplementação portátil em `src/audio/` usando decodificador RIFF/WAV + mixer PCM multi-voz com saída SDL2 Audio (e modo headless/null para testes automatizados).

---

## 1. Arquitetura Original (`Sound_Manager`, VA `0x00457840..0x0045829F`)

O objeto `"sound"` (`sizeof = 0x34`, vtable `0x004E5CB0`) gerencia toda a reprodução de efeitos sonoros e música via **DirectMusic 8** (COM):

| Offset | Tipo | Campo | Descrição |
| :---: | --- | --- | --- |
| `+0x00..+0x0F` | `NamedObj` | base (`"sound"`) | Inicializado via `FUN_00418830` |
| `+0x10` | `bool` (`uint8_t`) | `sound_enabled` | Lido de `Config::GetSoundMode()` (`vtable + 0x78`) em `Sound_InitManager` (`0x00457840`) |
| `+0x14` | `IDirectMusicPerformance8*` | `performance` | Inicializado via `InitAudio(NULL, NULL, NULL, DMUS_APATH_SHARED_STEREOPLUSREVERB (8), 32, DMUS_AUDIOF_ALL (0x3F), NULL)` |
| `+0x18` | `IDirectMusicLoader8*` | `loader` | Carrega buffers WAV de memória via `DMUS_OBJECTDESC` (`DMUS_OBJ_CLASS | DMUS_OBJ_MEMORY = 0x402`, `dwSize = 0x350`) |
| `+0x1C..+0x27` | `std::map<string, IDirectMusicSegment8*>` | `sfx_map` | 24 segmentos carregados de `sound00.bin` |
| `+0x28` | `BinArchive*` | `sound00_archive` | Aberto no boot via `BinArchive_OpenSoundById(0)` |
| `+0x2C` | `IDirectMusicSegment8*` | `ending_segment` | `sound/ed_mix_master.wav`, carregado sob demanda em `Sound_LoadEndingTrack` (`0x00458000`) |
| `+0x30` | `BinArchive*` | `sound01_archive` | Aberto sob demanda via `BinArchive_OpenSoundById(1)` durante o encerramento |

### 1.1 Métodos Confirmados no Ghidra

| VA | Nome no Ghidra | Comportamento |
| --- | --- | --- |
| `0x00457840` | `Sound_InitManager` | Lê `SoundMode`, cria COM DirectMusic 8 (32 pchannels), abre `sound00.bin` e pré-carrega os 24 SFX listados em `g_SoundSfxTable` (`0x004E5BF0`). |
| `0x00457D30` | `Sound_LoadWavSegment` | Envelopa um slice `{data, size}` em `DMUS_OBJECTDESC` (`DMUS_OBJ_MEMORY`) e chama `IDirectMusicLoader8::GetObject`. |
| `0x00457E40` | `Sound_Dtor` | Para todos os canais (`Stop`), libera os 24 segmentos, `CloseDown()`, `CoUninitialize()`, libera `sound00.bin`/`sound01.bin`. |
| `0x00457FA0` | `Sound_PlayByName` *(bloco não-função)* | Se `performance != NULL && sound_enabled`, busca `id` em `sfx_map` e chama `PlaySegmentEx(seg, 0..0)`. |
| `0x00458000` | `Sound_LoadEndingTrack` | Abre `sound01.bin`, extrai `sound/ed_mix_master.wav` (`0x0050D600`), carrega em `ending_segment` (`+0x2C`) e chama `Download(performance)`. |
| `0x004580E0` | `Sound_PlayEnding` *(bloco não-função)* | Se `performance != NULL && sound_enabled && ending_segment != NULL`, reproduz `ed_mix_master.wav` via `PlaySegmentEx`. |
| `0x00458120` | `Sound_UnloadEndingTrack` | Chama `Sound_StopAll` e descarrega `ending_segment` + `sound01.bin`. |
| `0x00458160` | `Sound_StopAll` | Chama `IDirectMusicPerformance8::Stop(NULL, NULL, 0, 0)` silenciando todas as vozes imediatamente. |
| `0x00458180` | `Sound_SetEnabled` *(bloco não-função)* | Quando `enabled == false`, chama `Stop(NULL, NULL, 0, 0)` imediatamente e grava `sound_enabled = enabled` em `+0x10`. |
| `0x004581B0` | `Sound_PlayCmd_Ctor` | Constrói comando disparado por eventos de animação (`(Sound_Manager*, string id)`), invocando `Sound_PlayByName` em `0x00458290`. |

---

## 2. Catálogo Completo dos 25 Áudios (`g_SoundSfxTable`, VA `0x004E5BF0` + `0x0050D600`)

Todos os 25 payloads são **RIFF/WAV PCM linear 16-bit signed little-endian (`wFormatTag = 1`)**. Sete arquivos possuem chunks de metadados extras (`cue `, `LIST`) após `data` que o decodificador deve ignorar com segurança.

| # | ID Lógico (`0x004E5BF0`) | Arquivo no `.bin` | Arquivo `.bin` | Canais | Taxa (Hz) | Bits | Tamanho (B) | Duração |
| ---: | --- | --- | --- | :---: | ---: | :---: | ---: | ---: |
| 0 | `tvJingle` | `sound/Azu_005.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 374.148 | 4,24 s |
| 1 | `tvRegi` | `sound/register.wav` | `sound00.bin` | 1 (Mono) | **22050** | 16 | 63.556 | 1,44 s |
| 2 | `chime` | `sound/chime000.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 263.374 | 2,99 s |
| 3 | `lightSaber` | `sound/s_001.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 58.844 | 0,67 s |
| 4 | `teleporterIn` | `sound/esp_001.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 71.192 | 0,81 s |
| 5 | `teleporterOut` | `sound/esp_000.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 74.714 | 0,85 s |
| 6 | `conga0` | `sound/conga1.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 46.790 | 0,53 s |
| 7 | `conga1` | `sound/conga3b.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 51.788 | 0,59 s |
| 8 | `conga2` | `sound/conga4.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 45.320 | 0,51 s |
| 9 | `conga3` | `sound/conga2.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 66.636 | 0,76 s |
| 10 | `otama` | `sound/otama.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 30.240 | 0,34 s |
| 11 | `bodyBlade` | `sound/heli2.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 15.440 | 0,17 s |
| 12 | `doorOut` | `sound/LF001_eL.wav` | `sound00.bin` | 1 (Mono) | **22050** | 16 | 52.188 | 1,18 s |
| 13 | `doorIn` | `sound/LF010_eL.wav` | `sound00.bin` | 1 (Mono) | **22050** | 16 | 40.544 | 0,92 s |
| 14 | `chair0` | `sound/ko.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 22.298 | 0,25 s |
| 15 | `chair1` | `sound/ga.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 23.250 | 0,26 s |
| 16 | `furo0` | `sound/zabar.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 506.566 | 5,74 s |
| 17 | `furo1` | `sound/pitya_1.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 268.532 | 3,04 s |
| 18 | `furo2` | `sound/pitya_2.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 207.334 | 2,35 s |
| 19 | `furo3` | `sound/hanauta_1.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 947.128 | 10,74 s |
| 20 | `kettei` | `sound/kettei.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 50.198 | 0,57 s |
| 21 | `cancel` | `sound/cansel.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 68.210 | 0,77 s |
| 22 | `open` | `sound/open.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 78.364 | 0,89 s |
| 23 | `tvBroken` | `sound/bakuhatu.wav` | `sound00.bin` | 1 (Mono) | 44100 | 16 | 867.434 | 9,83 s |
| 24 | `ending` | `sound/ed_mix_master.wav` | `sound01.bin` | 2 (Estéreo) | 44100 | 16 | 23.195.872 | 131,50 s |

---

## 3. Implementação Portátil (`src/audio/`)

- **Formato interno unificado do mixer:** `44100 Hz`, **2 canais (estéreo intercalado)**, `float` `[-1.0, +1.0]` com saturação suave/clamp `[-1.0, +1.0]` na saída `AUDIO_F32SYS` (SDL2 Audio).
- **Decodificador WAV (`src/audio/wav_decoder.{h,cpp}`):** lê RIFF/WAVE little-endian (8-bit unsigned PCM ou 16-bit signed PCM, mono ou estéreo), ignora chunks auxiliares (`cue `, `LIST`, `fact`, `JUNK`), converte para `float` estéreo e realiza reamostragem linear para `44100 Hz` (tratando perfeitamente os 3 arquivos `22050 Hz`).
- **Mixer polifônico + Backend SDL2 (`src/audio/sound_manager.{h,cpp}`):**
  - Até **32 vozes simultâneas** (igualando os `0x20` pchannels de `InitAudio`), com controle de volume master, volume por voz, loop opcional (ex.: `ed_mix_master.wav`), `play(id, volume, loop)`, `play_ending(loop)`, `stop(voice_id)`, `stop_all()` e `set_enabled(bool)` (que silencia imediatamente todas as vozes ativas quando `SoundMode == 0`, igual a `0x00458180`).
  - **Modo Headless / Null (`AudioBackend::Null`):** permite acionar `mix_frames(float* out, size_t frames)` diretamente sem dispositivo de áudio para testes automatizados (`ctest`) em CI/sandbox.
  - **Proteção thread-safe:** acesso às vozes protegido por `SDL_LockAudioDevice` (ou `std::mutex` em modo Null).
