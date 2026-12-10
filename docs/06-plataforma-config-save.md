# 06 — Plataforma, Configuração (`tsu_han.cfg`), Save (`tsu_han.dat`), Input e Clipper

Especificação técnica da camada de plataforma de `tsu_han.exe` (`ImageBase = 0x00400000`) e seu mapeamento portátil para SDL2 em `src/platform/`.

---

## 1. Arquivo de Configuração (`tsu_han.cfg`)

O arquivo `tsu_han.cfg` (441 bytes na instalação original) é um arquivo de texto plano em **Shift-JIS (CP932)** com quebras de linha CRLF (`\r\n`), manipulado por `CfgFile_Ctor` (`0x004159D0`), `CfgFile_Load` (`0x00415A00`), `CfgFile_Save` (`0x00415C40`) e `Config_SetDefaults` (`0x0045A130`).

### 1.1 Regra exata de parsing (`CfgFile_Load`, VA `0x00415A00`)
1. Lê o arquivo linha por linha (`fgets` com buffer de 1024 bytes).
2. Ignora qualquer linha cujos dois primeiros bytes sejam `"//"` (`line[0] == '/' && line[1] == '/'`) — comentários em Shift-JIS/ASCII não são parseados.
3. Nas demais linhas, percorre os bytes até `'\n'` ou `'\0'` procurando o **primeiro dígito decimal ASCII** (`'0'..'9'`).
   - Observação: `CfgFile_Load` aceita apenas dígitos `'0'..'9'` (no port aceitamos também sinal `'-'` opcional para coordenadas `InitX`/`InitY` negativas em setups multi-monitor, preservando compatibilidade total com arquivos originais).
4. Converte a substring via `atoi` e atribui **posicionalmente** (índices `0..10`) aos 11 campos inteiros do struct `CfgFile` (`sizeof = 0x30`, offsets `+0x04..+0x2C`).
5. Valida faixas exatas antes de aceitar o arquivo (se qualquer valor estiver fora da faixa ou o arquivo não existir, `Config_Ctor` mantém os defaults de `Config_SetDefaults`, VA `0x0045A130`):

| Índice | Offset em `CfgFile` | Nome no comentário | Faixa válida (`0x00415A00`) | Default (`0x0045A130`) | Significado |
| :---: | :---: | --- | :---: | :---: | --- |
| `0` | `+0x04` | `ShaderMode` | `0..1` | `0` | `0` = HW se disponível, `1` = sempre software |
| `1` | `+0x08` | `WindowConfig` | `0..2` | `0` | Preset de resolução (ver §4.1) |
| `2` | `+0x0C` | `WindowMode` | `0..2` | `0` (`1` se flag init = 0) | `0` = `Window&Clip`, `1` = `Window`, `2` = `Fullscreen` |
| `3` | `+0x10` | `TopmostMode` | `0..1` | `0` | `0` = normal, `1` = sempre no topo (`AlwaysOnTop`) |
| `4` | `+0x14` | `FixMode` | `0..1` | `0` | `0` = janela arrastável, `1` = posição fixa |
| `5` | `+0x18` | `InitX` | qualquer `int32` | `screen_w / 2` | Posição X inicial da janela |
| `6` | `+0x1C` | `InitY` | qualquer `int32` | `screen_h / 2` | Posição Y inicial da janela |
| `7` | `+0x20` | `SoundMode` | `0..1` | `1` | `0` = áudio desligado, `1` = áudio ligado |
| `8` | `+0x24` | `CameraMode` | `0..1` | `1` | `0` = manual, `1` = automático |
| `9` | `+0x28` | `HirahiraMode` | `0..1` | `1` | `0` = dinâmica de tecido desligada, `1` = ligada |
| `10` | `+0x2C` | `ClearMode` | `0..1` | `0` | `0` = preserva save, `1` = reinicia `tsu_han.dat` |

### 1.2 Gravação (`CfgFile_Save`, VA `0x00415C40`)
Grava as 11 linhas de comentário originais em Shift-JIS (strings estáticas em `0x00506DA0..0x00506F4B`) intercaladas por `"%d\r\n"`.

---

## 2. Arquivo de Save Binário (`tsu_han.dat`)

O arquivo `tsu_han.dat` (1.225 bytes na instalação original) é um stream binário **little-endian** gravado via MFC `CArchive` por `Config_SaveDat` (`0x0045A2F0`, slot `[7]` de `Config_Vtable`) e lido por `Config_LoadDat` (`0x0045A1E0`, slot `[6]`). Ambas as operações delegam à cadeia bidirecional `App_System_SerializeDat` (`0x004597B0`).

### 2.1 Layout Binário Completo

| Offset | Tamanho | Tipo | Campo | Função / Origem no Ghidra | Valor no `.dat` original |
| --- | ---: | --- | --- | --- | --- |
| `0x0000` | `4` | `uint32_t` | `version` | `Config_LoadDat` (`0x0045A1E0`) / `Config_SaveDat` (`0x0045A2F0`) — rejeita se `version > 0x00010000` | `0x00010000` (`65536`) |
| `0x0004` | `4` | `float` | `camera_distance` | `Camera_SerializeDat` (`0x0040D410`, offset `+0x2C8` no objeto câmera) via `SceneManager_SerializeDat` (`0x00453870`) | `1719.8610f` |
| `0x0008` | `4` | `float` | `camera_target_x` | `Camera_SerializeDat` (`0x0040D410`, offset `+0x2BC`) | `19.3472f` |
| `0x000C` | `4` | `float` | `camera_target_y` | `Camera_SerializeDat` (`0x0040D410`, offset `+0x2C0`) | `45.1140f` |
| `0x0010` | `4` | `float` | `camera_target_z` | `Camera_SerializeDat` (`0x0040D410`, offset `+0x2C4`) | `32.7231f` |
| `0x0014` | `4` | `int32_t` | `money` | `Osaka_Money_SerializeDat` (`0x00410DB0`, via `Osaka_Stats_SerializeDat` `0x004111C0`) | `7940` (`0x00001F04`) |
| `0x0018` | `4` | `int32_t` | `item_count` | `Inventory_SerializeDat` (`0x00422990`, via `Osaka_SerializeDat` `0x004450D0`) | `85` (`0x55`) |
| `0x001C..EOF` | variável | `ItemEntry[item_count]` | `items` | `Inventory_SerializeDat` (`0x00422990`, percurso in-order da árvore `std::map<string, Item*>`) | 85 registros (1.197 bytes) |

> **Nota sobre `SceneManager_SerializeDat` (`0x00453870`):** no carregamento, há um ramo legado para `version == 0x00010001` que pula 4 bytes extras; a versão de gravação efetiva em `Config_SaveDat` (`0x0045A2F0`) é fixa em `0x00010000`.

### 2.2 Formato de Cada `ItemEntry` (MFC `CArchive` `CString` + `int32`)
1. **Prefixo de comprimento de `CString` (`AfxReadStringLength` / `AfxWriteStringLength`):**
   - Se `len < 255`: 1 byte `uint8_t(len)`.
   - Se `255 <= len < 65534`: `0xFF` + `uint16_t(len)` LE.
   - Se `len >= 65534`: `0xFF` + `0xFFFE` + `uint32_t(len)` LE (neste jogo todos os nomes têm `2..21` caracteres ASCII).
2. **`len` bytes de nome ASCII** (sem terminador `'\0'`), em ordem alfabética crescente (`akazukinCap`, `alianCap`, ..., `usaMimi`, `witchCap`).
3. **`int32_t` LE `unlocked_count`** (`0` = bloqueado, `1` = desbloqueado/possuído; no `.dat` original 19 dos 85 itens possuem valor `1`).

---

## 3. Entrada (DirectInput 8 → SDL2)

O subsistema original vive em `0x00466A50..0x00467FFF`:
- **`Input_InitDirectInput8` (`0x00467830`):** cria instância `IDirectInput8` (`dwVersion = 0x0800`), instancia backend de teclado (`mode == 1` → DirectInput `Input_InitKeyboard` `0x00466A70`, `mode == 2` → Win32 polling, fallback → stub nulo) e backend de mouse (`mode == 1` → DirectInput `Input_InitMouse` `0x00466F30`, `mode == 2` → Win32 `GetCursorPos`/mensagens, fallback → stub nulo).
- **`Input_InitKeyboard` (`0x00466A70`):** cria `GUID_SysKeyboard`, usa `c_dfDIKeyboard`, cooperative level `0x16` (`DISCL_NONEXCLUSIVE | DISCL_BACKGROUND | DISCL_NOWINKEY`) e aloca dois buffers de 256 bytes (`+0x0C` estado atual, `+0x10C` estado anterior) para detecção de borda (`held`, `pressed`, `released`).
- **`Input_InitMouse` (`0x00466F30`):** cria `GUID_SysMouse`, usa `c_dfDIMouse` (`DIMOUSESTATE`), cooperative level `0x05`, checa `GetSystemMetrics(SM_SWAPBUTTON)` (`0x17`) e rastreia 3 botões (esquerdo, direito, meio) + deltas `dx, dy, dz` (scroll wheel).
- **`Input_PollAll` (`0x00467CF0`):** chamado no início de `App_System_FrameTick` (`0x00459880`) para atualizar buffers de teclado e mouse.
- **Tabela `DIK_* → VK_*` (`0x004E6184`, 256 bytes):** mapeia scancodes DirectInput para virtual keys Win32:
  - `0x01` (`DIK_ESCAPE`) → `0x1B` (`VK_ESCAPE`)
  - `0x02..0x0B` (`DIK_1..0`) → `'1'..'0'`
  - `0x10..0x19` (`DIK_Q..P`), `0x1E..0x26` (`DIK_A..L`), `0x2C..0x32` (`DIK_Z..M`) → `'A'..'Z'`
  - `0x1C` (`DIK_RETURN`) / `0x9C` (`DIK_NUMPADENTER`) → `0x0D` (`VK_RETURN`)
  - `0x39` (`DIK_SPACE`) → `0x20` (`VK_SPACE`)
  - `0x3B..0x44` (`DIK_F1..F10`), `0x57..0x58` (`DIK_F11..F12`) → `0x70..0x7B`
  - `0xC8/0xCB/0xCD/0xD0` (`UP/LEFT/RIGHT/DOWN`) → `0x26/0x25/0x27/0x28`
  - Modificadores: `0x2A/0x36` (`L/RSHIFT`), `0x1D/0x9D` (`L/RCONTROL`), `0x38/0xB8` (`L/RALT`).

### Mapeamento Portátil (`src/platform/input.{h,cpp}`)
`InputState` consome eventos SDL2 (`SDL_KEYDOWN`/`SDL_KEYUP`, `SDL_MOUSEMOTION`, `SDL_MOUSEBUTTONDOWN`/`SDL_MOUSEBUTTONUP`, `SDL_MOUSEWHEEL`) mantendo `curr`/`prev` para todos os `SDL_SCANCODE_*` e 3 botões do mouse (`Left`, `Right`, `Middle`), posição absoluta `(x, y)` em coordenadas da janela, delta acumulado `(dx, dy)` por frame e `wheel_y`, além de helpers de borda (`key_down`, `key_pressed`, `key_released`, `mouse_down`, `mouse_pressed`, `mouse_released`).

---

## 4. Janela, Resoluções, Clipper e Temporização

### 4.1 Tabela Exata de Resoluções (`Config_GetWidth` `0x0045A430` / `Config_GetHeight` `0x0045A480`)
O binário escolhe dimensões **distintas** entre o modo circular `Window&Clip` (`WindowMode == 0`) e os modos retangulares `Window` (`1`) / `Fullscreen` (`2`):

| `WindowConfig` | `WindowMode == 0` (`Window&Clip`) | `WindowMode == 1` (`Window`) / `2` (`Fullscreen`) | Máscara em `clipper00.bin` |
| :---: | :---: | :---: | --- |
| `0` | `640 × 640` | `640 × 480` | `clipper/clipper_640_640.bmp` |
| `1` | `800 × 800` | `800 × 600` | `clipper/clipper_800_800.bmp` |
| `2` | `1200 × 1200` | `1280 × 1024` | `clipper/clipper_1200_1200.bmp` |

### 4.2 Posicionamento e Arraste (`App_MainWnd_CalcRectAndStyle` `0x00427430` e `App_System_HitTestCursor` `0x00459BF0`)
- Em modo janela (`WindowMode != 2`), usa `InitX`/`InitY` desde que pelo menos 8 pixels da janela permaneçam dentro dos limites do monitor (`8 - w <= InitX <= screen_w - 8` e `8 - h <= InitY <= screen_h - 8`); caso contrário reinicia a coordenada para `0`.
- Em `WindowMode == 0` (`Window&Clip`) com `FixMode == 0`, clicar fora do raio interno da área central (`App_System_HitTestCursor`, `0x00459BF0`, retorna `1`) permite arrastar a janela sem bordas pela área de trabalho.
- `TopmostMode == 1` aplica `SDL_WINDOW_ALWAYS_ON_TOP`.

### 4.3 Modo Clipper (`Clipper_LoadMask` `0x00427920`, `ClipperBmp_Ctor` `0x00456980`, `ClipperBmp_BuildRegion` `0x00456A60`)
- Abre `clipper/clipper00.bin` (`BinArchive` com chave XOR `0x223E79AA`) e extrai `CLIPPER_<W>_<H>.bmp`.
- Os 3 bitmaps originais são **BMP 8-bit paletizados sem compressão** (`BI_RGB`, `1078` bytes de cabeçalho + paleta BGRA de 256 cores):
  - Índice `0` = `RGB(0, 0, 0)` (interior circular opaco, `~78,5%` ≈ `π/4` dos pixels).
  - Índice `250` = `RGB(0, 255, 0)` (**color key `0x00FF00`** — transparente/recortado).
- No port SDL2 (`src/platform/clipper.{h,cpp}` + `src/platform/window.{h,cpp}`):
  - `decode_clipper_bmp()` decodifica BMP 8-bit/24-bit/32-bit em máscara binária (`alpha = 0` para `RGB(0,255,0)`, `255` caso contrário) e gera `SDL_Surface` RGBA.
  - Em `WindowMode == 0`, `PlatformWindow` tenta criar a janela recortada via `SDL_CreateShapedWindow` + `SDL_SetWindowShape` (usando XShape no X11 e `SetWindowRgn` no Windows).
  - Quando o compositor/driver não suporta janelas recortadas (ex.: Wayland sem XShape ou ambiente restrito), faz **fallback gracioso** para janela SDL2 padrão (`SDL_CreateWindow`) mantendo o renderizador 100% funcional e reportando `clipper_active() == false`.

### 4.4 Temporização e Frame Pacing (`Hg_FrameTimer_Tick` `0x00465DF0`, `Hg_Clock_Reset` `0x00475340`, `Hg_Clock_ElapsedMs` `0x00475370`)
- O original mede tempo decorrido em milissegundos via `WINMM!timeGetTime()`, acumula média móvel a cada 60 frames (`iVar4 % 60 == 0`) e limita o framerate usando a tabela em `0x004E6148`:
  - `[0] = 16.6667 ms` (60 FPS), `[1] = 33.3333 ms` (30 FPS), `[2] = 50.0 ms` (20 FPS), `[3] = 66.6667 ms` (15 FPS), `[4] = 83.3333 ms` (12 FPS), `[5] = 100.0 ms` (10 FPS).
- No port (`src/platform/clock.{h,cpp}`), `MonotonicClock` usa `std::chrono::steady_clock` (funciona inclusive em testes headless sem `SDL_Init`), fornece `dt_seconds` (com clamp opcional para evitar saltos ao pausar/arrastar janela), `elapsed_ms`, média de FPS a cada 60 frames e `pace_frame(target_fps)` opcional.
