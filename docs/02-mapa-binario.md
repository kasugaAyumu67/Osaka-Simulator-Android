# 02 — Mapa do Binário (`tsu_han.exe`) e Fronteiras de `.text`

Mapeamento de fronteiras da seção `.text` (`0x00401000..0x004E258E`, `923.022` bytes), símbolos-raiz renomeados no Ghidra e árvore de inicialização/loop principal de `tsu_han.exe` (`ImageBase = 0x00400000`, `8.666` funções).

---

## 1. Divisão Macro da Seção `.text`

Cerca de **47,7% (`~440 KB`)** do código em `.text` corresponde a bibliotecas estáticas e stubs de tratamento de exceções do MSVC 6.0 que **não precisam ser portados**. Todo o código proprietário (jogo + engine `Hg` + instâncias STLport) reside estritamente antes de `0x004758E0`.

| Intervalo VA | Tamanho aprox. | Categoria | Portar? | Principais componentes |
| --- | ---: | --- | --- | --- |
| `0x00401000..0x0045EDDF` | `~384 KB` | **Aplicação / Jogo + STLport** | **Sim** (exceto inlines STLport) | Arquivos `.bin`, texturas, janela/clipper, `ConfigMenu`, Osaka/itens, `TSU_HANTV`, `Ending`/`EndRoll`, cena/câmera/tecido, áudio, bootstrap |
| `0x0045EDE0..0x004758DF` | `~93 KB` | **Engine Proprietária `Hg`** | **Sim** | Parser `.hgm`/`.hga`, grafo de cena, renderer Direct3D 8, shaders `Hg*`, input DirectInput 8, timer |
| `0x004758E0..0x004A3CF5` | `~185 KB` | **D3DX8 Estática (`d3dx8.lib`) + thunks DX8** | **Não** | `Direct3DCreate8` (`0x004758E0`), matemática/codecs D3DX8 (`DisableD3DXPSGP` em `0x0047A669`), `DirectInput8Create` (`0x004A3CF0`) |
| `0x004A3CF6..0x004BBFFF` | `~98 KB` | **MSVC 6.0 CRT + Runtime C++** | **Não** | `__CxxThrowException@8` (`0x004ABFD5`), `entry` / `WinMainCRTStartup` (`0x004ACDFB`), heap/stdio/math CRT |
| `0x004BC000..0x004CE895` | `~74 KB` | **MFC 4.2 Estática (`nafxcw.lib`)** | **Não** | `MFC_WinMain` (`0x004C1967`), `CRT_OperatorNew` (`0x004C3470`), `CWnd` (`0x004C35B2`/`0x004C3F13`), `MFC_AfxWinMain` (`0x004C9178`), `MFC_AfxWinTerm` (`0x004CE7E1`) |
| `0x004CE896..0x004E258E` | `~81 KB` | **MSVC 6.0 EH / Unwind Thunks** | **Não** | Funclets de destruição de stack (`LAB_004ce8d0`..`LAB_004e25xx`) gerados pelo compilador |

---

## 2. Mapa Detalhado do Código Proprietário (`0x00401000..0x004758DF`)

| Sub-faixa VA | Módulo / Subsistema | Referências confirmadas |
| --- | --- | --- |
| `0x00401000..0x004159CF` | Utilitários STLport + Carregador de Texturas | `BinArchive_LoadAllTextures` (`0x00408220` — `texture00..04.bin`) |
| `0x004159D0..0x0041882F` | Config parser + VFS `.bin` (XOR 32-bit) | `FUN_004159d0` (`.cfg`), `BinArchive_Ctor` (`0x00415F50`), `BinArchive_FindEntry` (`0x00416530`), `BinArchive_XorBuffer` (`0x00417CD0`), `BinArchive_ReadFile` (`0x00417D10`), `BinArchive_OpenById` (`0x00418240`), `Hg_LoadAssetFromArchive` (`0x00418500`) |
| `0x00418830..0x0041B3EF` | Base de objetos nomeados / gerenciadores | `FUN_00418830` (construtor base usado por `setting`, `system`, som) |
| `0x0041B3F0..0x004203FF` | `ScreenSaver` e `Ending` | `FUN_0041b3f0` (`screenSaver.hgm/.hga`), `FUN_0041b4f0` / `FUN_0041d150` (`ending`) |
| `0x00420400..0x004245BF` | `EndRoll` e `Smoke` | `FUN_00420400` / `FUN_00420490` / `FUN_00420cb0` |
| `0x004245C0..0x00426FAF` | Televendas (`TSU_HANTV` / Japanet) | `FUN_004245c0` / `FUN_00424660` (`tsu_hanTV`, `moneyDial`, `TVAnimateTexture`) |
| `0x00426FB0..0x00428ECF` | Janela principal MFC + Clipper | `0x004270F1` (chamada de `App_Bootstrap`), `App_MainWnd_Ctor` (`0x00427260`), `Clipper_LoadMask` (`0x00427920`) |
| `0x00428ED0..0x0042CD5F` | Menu de configuração in-game | `FUN_00428ed0` (`configMenu.hgm`), `FUN_0042a950` (update), `FUN_0042b800` (estado aberto) |
| `0x0042CD60..0x00452D2F` | Osaka: modelos, animações, IA, roupas e itens | `Osaka_LoadModels` (`0x0042CD60`), `Osaka_LoadAnimations` (`0x0042CFC0`), `FUN_00445630` (tick principal da Osaka) |
| `0x00452D30..0x0045783F` | Gerenciador de cena, câmera e tecido (`Hirahira`) | `FUN_00452d30` (ctor), `FUN_004538e0` (update), `FUN_00453930` / `FUN_00453960` (render) |
| `0x00457840..0x004590FF` | Subsistema de áudio (DirectMusic 8) | `Sound_InitManager` (`0x00457840`), `Sound_LoadWavSegment` (`0x00457D30`), tabela `.wav` em `0x004E5CAC` |
| `0x00459100..0x0045AEEF` | Sistema principal, Config/Save e Bootstrap | `App_System_Ctor` (`0x00459100`), `App_System_InitAll` (`0x00459310`), `App_System_FrameTick` (`0x00459880`), `Config_Ctor` (`0x00459FE0`), `Config_LoadDat` (`0x0045A1E0`), `App_InitConfig` (`0x0045A7A0`), `App_Bootstrap` (`0x0045A850`) |
| `0x0045AEF0..0x0045EDDF` | Controlador de Sala (`room.hgm`) | `FUN_0045aef0`, `FUN_0045af80`, `FUN_0045b5f0` |
| `0x0045EDE0..0x0046519F` | Engine `Hg`: parser `.hgm`/`.hga` e grafo de cena | `Hg_ParseChunkStream` (`0x0045EDE0` + 10 chunk handlers `0..4, 7..11`) |
| `0x004651A0..0x00466A6F` | Engine `Hg`: Direct3D 8 e Renderer base | `Hg_InitD3D8` (`0x004651A0`), `Hg_CreateD3D8Device` (`0x00465490`), `Hg_ResetFrameTimer` (`0x00465EB0`), `Hg_Renderer_Ctor` (`0x004660C0`) |
| `0x00466A70..0x00468FBF` | Engine `Hg`: DirectInput 8 (teclado e mouse) | `Input_InitKeyboard` (`0x00466A70`), `Input_InitDirectInput8` (`0x00467830`), `FUN_004677e0`/`FUN_00467cf0` (singleton/poll) |
| `0x00468FC0..0x004758DF` | Engine `Hg`: Shaders `Hg*`, renderização e timer | Registro de shaders (`0x00468FC0`), traversal de render (`FUN_00471420`), timer (`FUN_00475340`) |

---

## 3. Árvore de Inicialização e Loop Principal

```text
entry (0x004ACDFB) [CRT WinMainCRTStartup]
 └─ MFC_WinMain (0x004C1967)
     └─ MFC_AfxWinMain (0x004C9178)
         └─ CWinApp::InitInstance (bloco ~0x00426FB0..0x00427100)
             ├─ App_InitConfig (0x0045A7A0)
             │   └─ Config_Ctor (0x00459FE0) -> lê tsu_han.cfg; Config_LoadDat (0x0045A1E0) -> lê tsu_han.dat
             ├─ App_MainWnd_Ctor (0x00427260)
             │   └─ Clipper_LoadMask (0x00427920) -> clipper/clipper_%d_%d.bmp
             └─ App_Bootstrap (0x0045A850)
                 ├─ App_System_Ctor (0x00459100, sizeof = 0x234)
                 │   └─ Hg_Renderer_Ctor (0x004660C0)
                 │       └─ Hg_InitD3D8 (0x004651A0) -> Direct3DCreate8 + Hg_CreateD3D8Device (0x00465490)
                 ├─ App_System_InitAll (0x00459310)
                 │   ├─ Scene/Camera/Dynamics (FUN_00452d30)
                 │   ├─ Sound_InitManager (0x00457840) -> DirectMusic 8 + sound00/01.bin
                 │   ├─ Room (FUN_0045aef0 / FUN_0045af80)
                 │   ├─ Osaka_LoadModels (0x0042CD60) + Osaka_LoadAnimations (0x0042CFC0)
                 │   ├─ TsuHanTV (FUN_004245c0 / FUN_00424660)
                 │   ├─ ConfigMenu (FUN_00428ed0)
                 │   ├─ Ending/EndRoll (FUN_00420400 / FUN_00420490)
                 │   ├─ ScreenSaver (FUN_0041b3f0)
                 │   └─ Input_InitDirectInput8 (0x00467830) -> teclado + mouse
                 └─ Hg_ResetFrameTimer (0x00465EB0)

Loop por frame (OnIdle -> App_System_Vtable[3]):
 App_System_FrameTick (0x00459880)
  ├─ Input poll (FUN_004677e0 -> FUN_00467cf0) + checagem de saída (ESC/quit)
  ├─ Controle de câmera/mouse (FUN_00459bf0)
  ├─ Se Ending ativo (+0x230): atualiza Ending (FUN_0041d150); se retorna 1 pula update normal
  ├─ Senão, se ConfigMenu aberto (+0x22C): atualiza ConfigMenu (FUN_0042a950)
  ├─ Scene/Dynamics update (FUN_004538e0 em +0x218)
  ├─ Room update (FUN_0045b5f0 em +0x220)
  ├─ Osaka/Game update (FUN_00445630 em +0x224) -> se retorna 1, instancia Ending ("ending", 0xA7C bytes)
  ├─ TsuHanTV/EndRoll update (FUN_00420cb0 em +0x228)
  └─ Render da cena (FUN_00453930 -> FUN_00471420 + FUN_00453960 em +0x218)
```

### Layout Preliminar de `App_System` (`sizeof = 0x234`, vtable `0x004E5E7C`)

| Offset | Tipo (inferido) | Descrição |
| --- | --- | --- |
| `+0x000..+0x1F3` | `Hg_Renderer` | Subobjeto base de renderização Direct3D 8 (`Hg_Renderer_Ctor`) |
| `+0x1F4` (`500`) | `NamedObj` (`"system"`) | Base de objeto nomeado (`FUN_00418830`) |
| `+0x204` | `HWND` | Handle da janela principal |
| `+0x208` | `Config*` | Instância de configuração/save (`"setting"`) |
| `+0x20C` | `int32_t` | Contador inicial de frames (limitado a `10`) |
| `+0x214` | `float` | Fator de escala de tempo (`1.0f` = `0x3F800000`) |
| `+0x218` | `Hg_SceneManager*` | Gerenciador de cena/câmera/dinâmica (`FUN_00452d30`) |
| `+0x21C` | `Sound_Manager*` | Gerenciador de áudio (`Sound_InitManager`) |
| `+0x220` | `Room_Controller*` | Controlador da sala (`room.hgm`) |
| `+0x224` | `Osaka_Controller*` | Controlador principal da Osaka / gameplay (`FUN_00445630`) |
| `+0x228` | `EndRoll_Controller*` | Controlador de `endRoll` / `smoke` (`FUN_00420cb0`) |
| `+0x22C` | `ConfigMenu_Controller*` | Menu de configuração in-game (`configMenu.hgm`) |
| `+0x230` | `Ending_Controller*` | Sequência de encerramento ativa (`"ending"`, `0xA7C` bytes) |

---

## 4. Símbolos Renomeados no Ghidra (Fase 0)

| VA | Nome no Ghidra | Tipo | Papel confirmado |
| --- | --- | --- | --- |
| `0x00408220` | `BinArchive_LoadAllTextures` | Função | Abre `model/texture00..04.bin` e tabelas de índice |
| `0x00415F50` | `BinArchive_Ctor` | Função | Construtor de arquivo `.bin` (lê, aplica XOR, popula mapa) |
| `0x00416530` | `BinArchive_FindEntry` | Função | Resolve recurso por nome dentro de um `BinArchive` |
| `0x00417CD0` | `BinArchive_XorBuffer` | Função | Aplica XOR cíclico de 4 bytes no buffer |
| `0x00417D10` | `BinArchive_ReadFile` | Função | Lê todo o `.bin` via `ReadFile` |
| `0x00418240` | `BinArchive_OpenById` | Função | Instancia `BinArchive` a partir de `g_BinArchiveTable` |
| `0x00418500` | `Hg_LoadAssetFromArchive` | Função | Extrai `.hgm`/`.hga` do `.bin` e chama `Hg_ParseChunkStream` |
| `0x00427260` | `App_MainWnd_Ctor` | Função | Constrói janela principal MFC e chama `Clipper_LoadMask` |
| `0x00427920` | `Clipper_LoadMask` | Função | Carrega `clipper/clipper_%d_%d.bmp` para recorte de janela |
| `0x0042CD60` | `Osaka_LoadModels` | Função | Carrega os `.hgm` da Osaka e objetos do quarto |
| `0x0042CFC0` | `Osaka_LoadAnimations` | Função | Carrega os `.hga` de animação da Osaka |
| `0x00457840` | `Sound_InitManager` | Função | Inicializa DirectMusic 8 e carrega `sound00/01.bin` |
| `0x00457D30` | `Sound_LoadWavSegment` | Função | Carrega buffer `.wav` em `IDirectMusicSegment8` |
| `0x00459100` | `App_System_Ctor` | Função | Construtor de `App_System` (`0x234` bytes) |
| `0x00459310` | `App_System_InitAll` | Função | Inicialização mestre de áudio, cenas, assets e input |
| `0x00459880` | `App_System_FrameTick` | Função | Loop principal de atualização e renderização por frame |
| `0x00459FE0` | `Config_Ctor` | Função | Construtor de configuração (`tsu_han.cfg`) |
| `0x0045A1E0` | `Config_LoadDat` | Função | Leitor do save binário `tsu_han.dat` |
| `0x0045A7A0` | `App_InitConfig` | Função | Inicializa objeto `"setting"` e valida configuração |
| `0x0045A850` | `App_Bootstrap` | Função | Instancia `App_System`, chama `App_System_InitAll` e inicia timer |
| `0x0045EDE0` | `Hg_ParseChunkStream` | Função | Dispatcher unificado de chunks `.hgm`/`.hga` |
| `0x004651A0` | `Hg_InitD3D8` | Função | Chama `Direct3DCreate8` e inicializa subsistema 3D |
| `0x00465490` | `Hg_CreateD3D8Device` | Função | Seleciona formato backbuffer/depth e gera `init.log` |
| `0x00465EB0` | `Hg_ResetFrameTimer` | Função | Reinicia temporizador de frame |
| `0x004660C0` | `Hg_Renderer_Ctor` | Função | Construtor da classe base do renderer `Hg` |
| `0x00466A70` | `Input_InitKeyboard` | Função | Inicializa dispositivo de teclado DirectInput 8 |
| `0x00467830` | `Input_InitDirectInput8` | Função | Chama `DirectInput8Create` para teclado e mouse |
| `0x004C1967` | `MFC_WinMain` | Função | Wrapper `WinMain` estático do MFC 4.2 |
| `0x004C3470` | `CRT_OperatorNew` | Função | `operator new` estático da CRT MSVC 6.0 |
| `0x004C9178` | `MFC_AfxWinMain` | Função | `AfxWinMain` do MFC 4.2 |
| `0x004CE7E1` | `MFC_AfxWinTerm` | Função | `AfxWinTerm` do MFC 4.2 |
| `0x004E51F8` | `g_BinArchiveTable` | Dados | Tabela de 12 descritores `.bin` (caminho, chave XOR, TOC) |
| `0x004E5E7C` | `App_System_Vtable` | Dados | Vtable de `App_System` (slot `[3]` = `App_System_FrameTick`) |
| `0x004E5E90` | `Config_Vtable` | Dados | Vtable do gerenciador de configuração/save |
| `0x004E6174` | `Hg_Renderer_Vtable` | Dados | Vtable base do renderer `Hg` |
