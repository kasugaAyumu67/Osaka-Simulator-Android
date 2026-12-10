# ROADMAP — Port Nativo de Osaka Simulator (`tsu_han.exe`)

Plano faseado de engenharia reversa e reconstrução nativa de **Osaka Simulator FINAL** (`tsu_han.exe`, PE32 x86, MSVC 6.0, DirectX 8, MFC 4.2) para **Linux e Windows modernos** usando **C/C++ + CMake + SDL2 + OpenGL 3.3 Core + áudio PCM (`miniaudio`/SDL2)**.

Baseado em [01-triagem.md](01-triagem.md) e no reconhecimento direto do binário via Ghidra MCP (`ImageBase = 0x00400000`, `8.666` funções, `359` imports).

---

## Visão Geral das Fases

| Fase | Status | Escopo | Entregável Principal |
| --- | --- | --- | --- |
| **Fase 0** | Concluída | Higiene do Ghidra, mapa de `.text` e esqueleto CMake | `docs/02-mapa-binario.md` + app mínimo SDL2/OpenGL compilando |
| **Fase 1** | Concluída | Arquivos `.bin` (XOR 32-bit + tabelas `.rdata`) | `tools/bin_extractor` + `src/assets/` validando 100% dos 17 `.bin` |
| **Fase 2** | Concluída | Parser unificado `Hg` de `.hgm` (modelos) e `.hga` (animações) | `src/hg/` + `tools/hgm_inspect` parseando todos os 44 `.hgm` e 185 `.hga` |
| **Fase 3** | Concluída | Shaders `Hg*` (`.vsa`/`.psa` → GLSL) e renderer OpenGL 3.3 | `src/render/` + `tools/hg_viewer` exibindo Osaka/sala animados no Linux |
| **Fase 4** | Concluída | Janela, Clipper, `tsu_han.cfg`, `tsu_han.dat`, timer e input SDL2 | `src/platform/` + testes round-trip de `.cfg`/`.dat` e input funcional |
| **Fase 5** | Concluída | Subsistema de áudio (DirectMusic 8 → mixer PCM) | `src/audio/` + `tools/sound_test` tocando os 25 `.wav` |
| **Fase 6** | Concluída | Dinâmica de tecido (`Hirahira`), câmera, fontes e UI 3D | `src/engine/` + `src/ui/` com câmera, tecido e `configMenu.hgm` interativos |
| **Fase 7** | Concluída | Lógica de jogo, IA da Osaka, `TSU_HANTV`, roupas e `endRoll` | `src/game/` jogável ponta-a-ponta com persistência completa |
| **Fase 8** | Concluída | MSAA 4x, menu EN (`--lang jp`), presets CMake/CPack e polimento | `CMakePresets.json`, CPack (`TGZ`/`ZIP`), ASan/UBSan e `README.md` |

---

## Fase 0 — Higiene do Ghidra, Mapa de `.text` e Esqueleto CMake

**Objetivo:** separar o código proprietário (jogo + engine `Hg`) do volume de código estático de bibliotecas (MFC 4.2, D3DX8, MSVC 6.0 CRT, STLport `_STL`) e estabelecer a base de build multiplataforma.

### Alvos no Ghidra
- **Bootstrap e ciclo de vida:**
  - `0x004ACDFB` (EntryPoint CRT) e `0x004270F1` (chamador do bootstrap)
  - `FUN_0045a7a0` (inicialização de `setting` / config)
  - `FUN_0045a850` (criação do sistema principal e chamada do init mestre)
  - `FUN_00459100` (construtor do sistema principal — aloca `0x234` bytes, configura vtable `0x004E5E7C`)
  - `FUN_00459310` (init mestre: áudio, modelos, animações, input e cenas)
  - `FUN_00459880` (slot `[3]` da vtable `0x004E5E7C` — atualização/renderização por frame)
- **Fronteiras de bibliotecas estáticas:**
  - Mapear intervalos de endereços em `.text` (`0x00401000..0x004E258E`) pertencentes ao jogo, engine `Hg`, D3DX8, MFC 4.2 (`0x004Axxxx..0x004Dxxxx`) e CRT (`FUN_004c3470` = `operator new`, etc.).
  - Renomear funções-raiz e vtables principais (`0x004E5E7C`, `0x004E5E90`, `0x004E6174`) no Ghidra.

### Entregável e Validação
- **Entregável:**
  - `docs/02-mapa-binario.md` com o mapa de fronteiras da seção `.text` e árvore de inicialização.
  - `CMakeLists.txt` estruturado (`src/`, `tools/`, `tests/`) com SDL2, OpenGL 3.3 Core (loader GLAD) e alvo `osaka-sim` mínimo.
- **Validação:**
  - `cmake -B build && cmake --build build` compila sem erros nem warnings relevantes no Linux.
  - Executar `./build/osaka-sim` abre e fecha uma janela SDL2 com contexto OpenGL 3.3 Core válido e limpa a tela com cor sólida.
  - Banco do Ghidra atualizado com funções-raiz e fronteiras de biblioteca rotuladas.

---

## Fase 1 — Sistema de Arquivos Virtual (`.bin` XOR) e Extrator de Assets

**Objetivo:** dominar 100% do empacotamento proprietário dos 17 arquivos `.bin` (~46,79 MiB) para leitura direta em runtime e extração/inspeção offline.

### Alvos no Ghidra
- **Leitor e decodificador `.bin`:**
  - `FUN_00415f50` (construtor `BinArchive` de `0x28` bytes, vtable `0x004E4544`: abre com `CreateFileA`, lê em buffer, aplica XOR e popula `std::map` interno com entradas de 12 bytes)
  - `FUN_00417d10` (leitura integral do arquivo para memória)
  - `FUN_00417cd0` (rotina de XOR 32-bit cíclico)
  - `FUN_00416530` (consulta/resolução de asset por nome no mapa interno)
- **Tabelas de descritores e índices hardcoded:**
  - `FUN_00418240` + tabela em `.rdata` `0x004E51F8..0x004E528F` (12 arquivos: `model00..04`, `animation00..03`, `clipper00`, `sound00..01`)
  - `FUN_00408220` + tabelas de índice de texturas (`0x004E3720`, `0x004E38B8`, `0x004E3E98`, `0x004E3EC0`, `0x004E3F38` para `texture00..04.bin`)
  - `FUN_004182c0`, `FUN_00418380`, `FUN_00418480` e tabela de prefixos (`PTR_s_model_common__00507004`)
- **Structs a definir e renomear:**
  - `BinArchiveDesc` (`{ const char* path; uint32_t xor_key; const BinTocEntry* toc; }`)
  - `BinTocEntry` (`{ uint32_t offset; uint32_t size; const char* name; }` — confirmar ordem exata dos campos no Ghidra)
  - `BinArchive` (`0x28` bytes)

### Entregável e Validação
- **Entregável:**
  - `docs/03-formato-bin.md` documentando o layout exato das TOCs e o manifesto completo dos 17 `.bin`.
  - Biblioteca reutilizável `src/assets/bin_archive.{h,cpp}` + tabela de manifestos.
  - Ferramenta CLI `tools/bin_extractor` que extrai qualquer ou todos os `.bin` para um diretório de saída (ex.: `build/extracted/`), mantendo `Osaka Simulator FINAL/` intacto.
- **Validação:**
  - Extração completa dos 17 `.bin` com **0 erros de bounds** e soma dos tamanhos compatível com cada arquivo.
  - Validação automatizada (script/teste `ctest`) dos magic headers de cada categoria extraída:
    - Todos os 25 `.wav` iniciam com `RIFF....WAVEfmt `.
    - Todos os `clipper/clipper_%d_%d.bmp` iniciam com `BM` e têm dimensões coerentes (`640x640`, `800x800`, `1200x1200`).
    - Todas as texturas em `texture00..04.bin` possuem cabeçalho TGA válido (tipo `0x02` ou `0x0A`, dimensões válidas).
    - Todos os `.hgm` e `.hga` possuem sequência de chunks consistente até o fim do buffer.

---

## Fase 2 — Parser Unificado `Hg` de Modelos (`.hgm`) e Animações (`.hga`)

**Objetivo:** decodificar completamente o formato binário baseado em chunks da engine `Hg`, usado tanto por malhas/esqueletos/materiais (`.hgm`) quanto por animações (`.hga`).

### Alvos no Ghidra
- **Despachante unificado de chunks:**
  - `FUN_00418500` (busca recurso no `BinArchive` e invoca o parser)
  - `FUN_0045ede0` (loop de chunks `{ uint32_t type; uint32_t size; byte payload[size - 8]; }` filtrados pela bitmask `param_3`)
- **Todos os 10 handlers de chunk em `FUN_0045ede0`:**
  - `case 0`: `FUN_0045eef0`
  - `case 1`: `FUN_0045f080`
  - `case 2`: `FUN_00460ef0`
  - `case 3`: `FUN_00460e00`
  - `case 4`: `FUN_004617f0`
  - `case 7`: `FUN_00461290`
  - `case 8`: `FUN_00461190`
  - `case 9`: `FUN_00461490`
  - `case 10`: `FUN_004634b0` + `FUN_00461630`
  - `case 11 (0x0B)`: `FUN_00461930`
- **Carregadores de alto nível (uso dos flags e associações):**
  - `FUN_0042cd60` (carregamento dos modelos `.hgm` da Osaka e objetos comuns)
  - `FUN_0042cfc0` (carregamento das animações `.hga` da Osaka)
  - `FUN_004245c0` / `FUN_00424660` (modelos e animações de `japanet/`: `tsu_hanTV`, `moneyDial`, `TVAnimateTexture`)
  - `FUN_00420400` / `FUN_00420490` (modelos e animações de `ending/`: `smoke`, `endRoll`)
- **Structs a definir e renomear:**
  - `HgChunkHeader`, `HgScene`, `HgNode`, `HgMesh`, `HgVertex` (variantes estática, vertex-color, dynamics e skinning 2/3/4 weights), `HgMaterial`, `HgSkeleton`/`HgBone`, `HgAnimClip`/`HgAnimTrack`.

### Entregável e Validação
- **Entregável:**
  - `docs/04-formato-hgm-hga.md` com especificação byte-a-byte de todos os chunk IDs (`0, 1, 2, 3, 4, 7, 8, 9, 10, 11`).
  - Biblioteca `src/hg/` (estruturas de cena, parser `.hgm`/`.hga` e avaliador de curvas/keyframes).
  - Ferramenta CLI `tools/hgm_inspect` capaz de listar hierarquia/estatísticas e exportar malhas para `.obj` / `.gltf`.
- **Validação:**
  - Teste automatizado (`ctest`) parseando **100% dos 43 `.hgm` e todos os `.hga`** dos `.bin` originais sem erros, sem bytes não consumidos e sem valores `NaN`/`Inf` em vértices, normais, UVs, pesos ou matrizes.
  - Exportação de `model/osaka/osaka.hgm` e `model/common/room.hgm` para `.obj`/`.gltf` verificável em Blender/visualizador externo com geometria e UVs corretos.

---

## Fase 3 — Shaders `Hg*`, Pipeline OpenGL 3.3 e Visualizador 3D

**Objetivo:** traduzir fielmente todos os shaders DirectX 8 (`vs_1_1` / `ps_1_1`) para GLSL 330 core e reconstruir o pipeline gráfico `Hg` (skinning em GPU, iluminação Lambert, texturas TGA, culling, transparência e câmera) sobre OpenGL 3.3.

### Alvos no Ghidra
- **Inicialização e loop do renderer D3D8:**
  - `FUN_004651a0` (`Direct3DCreate8` e criação do `IDirect3DDevice8`)
  - `FUN_00465490` (negociação de formato de backbuffer/depth e escrita de `init.log`)
  - `FUN_004660c0` (construtor do renderer base, vtable `0x004E6174`)
  - `FUN_00466630` (render pass principal base, slot `[3]` de `0x004E6174`)
  - Estados D3D8 (render states, texture stage states, alpha blending, depth test, matriz de projeção LH e viewport).
- **Shaders `Hg*` embarcados em `.data` (`0x0050DB38..0x005149xx`):**
  - Rotina de registro/carregamento de shaders em `0x00468fc0` e funções adjacentes (`0x00468000..0x0046BFFF`).
  - Desmontar os 13 vertex shaders (`vs_1_1`) e 2 pixel shaders (`ps_1_1`), aproveitando os comentários de debug preservados (`HgVertexShaderRegisterMap.h`):
    - `HgConstantShader.vsa` / `HgConstantShader.psa`
    - `HgLambertShaderA1D1.vsa` / `HgLambertShaderA1P1.vsa`
    - `HgLambertShaderDYA1D1.vsa` / `HgLambertShaderDYA1P1.vsa`
    - `HgLambertShader{2WS,3WS,4WS}A1{D,P1}.vsa` (skinning de 2, 3 e 4 pesos)
    - `HgLambertShaderVCA1{D,P1}.vsa` (vertex color)
    - `HgLambertShader.psa`
- **Texturas e avaliação de esqueleto:**
  - Carregamento de texturas TGA a partir de `DAT_0051d438..DAT_0051d448`, textura fallback `whiteTex.TGA` (`0x0050D910`) e troca dinâmica de texturas de roupa (`0x0050C64C..0x0050CF84`).
  - Cálculo de matrizes de mundo, bone palette e envio de constantes de shader (`SetVertexShaderConstant`).

### Entregável e Validação
- **Entregável:**
  - `docs/05-shaders-e-render.md` com o disassembly completo dos 15 shaders DX8, mapa de registradores `c0..c95`/`v0..v15` e equivalência GLSL.
  - Módulo `src/render/` (carregador TGA, gerenciador de texturas, shaders GLSL 330 core, renderer de malhas estáticas/skinned/vertex-color).
  - Aplicativo de validação `tools/hg_viewer` (SDL2 + OpenGL 3.3).
- **Validação:**
  - Abrir `room.hgm` + `osaka.hgm` no `hg_viewer` em Linux com texturas carregadas de `texture00..04.bin`.
  - Reproduzir animações `.hga` (ex.: `osakaChair00.hga`, `osakaKotatsu00.hga`, `osakaIceCream00.hga`) verificando skinning de 2/3/4 ossos sem distorção de malha.
  - Alternar entre luz direcional (`A1D1`) e pontual (`A1P1`), testar troca de textura de uniforme e confirmar ausência de erros OpenGL (`GL_NO_ERROR` / debug callback limpo).

---

## Fase 4 — Janela, Configuração (`tsu_han.cfg`), Save (`tsu_han.dat`), Tempo e Input

**Objetivo:** substituir toda a camada Win32/MFC/DirectInput8/WINMM por uma camada de plataforma portátil em SDL2 mantendo compatibilidade total com os arquivos de configuração e save originais.

### Alvos no Ghidra
- **Configuração e persistência:**
  - `FUN_00459fe0` + `FUN_004159d0` (parser de `tsu_han.cfg` com comentários `//` em Shift-JIS e 11 parâmetros)
  - `FUN_0045a1e0` + `FUN_004597b0` (leitura de `tsu_han.dat` — cabeçalho + lista de 85 registros nomeados)
  - `FUN_0045a2f0` (gravação de `tsu_han.dat`) e demais métodos da vtable `0x004E5E90` (`0x0045a0e0..0x0045a420`)
- **Entrada (DirectInput 8):**
  - `FUN_00467830` (`DirectInput8Create` para teclado e mouse)
  - `FUN_00466a70` (aquisição e buffers de estado do teclado)
  - Tabela de conversão scancode→ASCII em `0x004E6184` e rotinas de polling/edge detection (`0x00466A00..0x00467FFF`)
- **Janela, Clipper e Temporização:**
  - `FUN_00427920` (`clipper/clipper_%d_%d.bmp`) e `FUN_00427260` (gerenciador de janela, modos `Window&Clip`, `Window`, `Fullscreen`, `TopmostMode`, `FixMode`, `InitX`/`InitY`)
  - `FUN_00465eb0` e `FUN_00475340` (controle de delta-time / frame pacing via `timeGetTime`)

### Entregável e Validação
- **Entregável:**
  - `docs/06-plataforma-config-save.md` especificando o formato binário completo de `tsu_han.dat`, regras de `tsu_han.cfg`, mapa de teclas/mouse e modo Clipper.
  - Módulo `src/platform/` (janela SDL2, suporte a máscaras de recorte/transparência para `Window&Clip` quando o compositor suportar + fallback gracioso em janela padrão, input SDL2, relógio monotônico, leitor/escritor `.cfg` e `.dat`).
- **Validação:**
  - Teste unitário `ctest` lendo `Osaka Simulator FINAL/tsu_han.cfg` (todos os 11 parâmetros conferidos) e `Osaka Simulator FINAL/tsu_han.dat` (85 registros), re-serializando em memória e validando **equivalência byte-a-byte** com o `.dat` original.
  - Teste interativo confirmando resoluções `640x640`/`800x800`/`1200x1200`, fullscreen, arraste/movimento de janela, polling de teclas/cliques/scroll e estabilidade do delta-time.

---

## Fase 5 — Subsistema de Áudio (DirectMusic 8 → Mixer PCM Portátil)

**Objetivo:** substituir as chamadas COM de DirectMusic 8 por um motor de áudio multiplataforma reproduzindo com fidelidade todos os efeitos sonoros e a música de encerramento.

### Alvos no Ghidra
- **Inicialização e gerenciamento de segmentos:**
  - `FUN_00457840` (construtor do gerenciador de som: `CoInitialize`, `CoCreateInstance` de `DirectMusicPerformance8` e `DirectMusicLoader8`, abertura de `sound00.bin` e `sound01.bin`)
  - `FUN_00457d30` (carregamento de buffer `.wav` em `IDirectMusicSegment8` via `DMUS_OBJECTDESC`)
  - `FUN_00458000`, `FUN_004582a0`, `FUN_004585e0` e demais métodos em `0x00457800..0x00458FFF` (play one-shot, loop, stop, volume/atenuação, controle de `SoundMode`)
- **Tabela de sons:**
  - Tabela de ponteiros em `0x004E5CAC` referenciando os 25 arquivos `.wav` (`0x0050D42C..0x0050D600`: `bakuhatu.wav` até `ed_mix_master.wav`).

### Entregável e Validação
- **Entregável:**
  - `docs/07-audio.md` mapeando todos os IDs de som, comportamento de loop/sobreposição e política de canais.
  - Módulo `src/audio/` usando **miniaudio** (ou SDL2 Audio) carregando os `.wav` diretamente de `BinArchive`.
  - Utilitário `tools/sound_test` para acionar qualquer um dos 25 sons via CLI/teclado.
- **Validação:**
  - Teste automatizado (backend null/headless) decodificando todos os 25 `.wav` de `sound00.bin` e `sound01.bin` sem erro de formato/taxa de amostragem.
  - Teste auditivo no Linux confirmando reprodução limpa de SFX simultâneos, loop/parada da faixa `ed_mix_master.wav` e silenciamento imediato com `SoundMode=0`.

---

## Fase 6 — Dinâmica de Tecido (`Hirahira`), Câmera, Fontes e UI 3D

**Objetivo:** implementar os sistemas intermediários da engine que dão vida à cena: simulação de tecido da roupa, câmera manual/automática, renderização de texto e interfaces 3D.

### Alvos no Ghidra
- **Simulação de tecido e câmera:**
  - `FUN_00452d30` e cluster `0x00452000..0x004577FF` (atualização de vértices dinâmicos para `dynamicsClothBlue.hgm` / `dynamicsClothPink.hgm` e shaders `HgLambertShaderDYA1D1` / `DYA1P1`, flag `HirahiraMode`)
  - Controlador de câmera (`CameraMode` Manual vs. Auto: órbita, zoom, limites, transições suaves)
- **UI 3D, fontes e indicadores:**
  - Xrefs de `fontTable.TGA` (`0x005151E8`) — sistema de quads/sprites de texto bitmap
  - `FUN_00428ed0` (`model/indicator/configMenu.hgm` — menu de configuração in-game e hit-testing/picking por mouse)
  - `FUN_0041b3f0` (`model/indicator/screenSaver.hgm` e `screenSaver.hga`)
  - Textura animada da TV (`model/japanet/TVAnimateTexture.hgm` + `animation/japanet/TVAnimateTexture.hga`) e mostrador numérico (`model/japanet/moneyDial.hgm`)

### Entregável e Validação
- **Entregável:**
  - `docs/08-fisica-camera-ui.md` documentando as equações de integração do tecido (`Hirahira`), parâmetros da câmera e funcionamento da UI 3D.
  - Módulos `src/engine/` (`cloth_dynamics`, `camera`, `raycast/picking`) e `src/ui/` (`bitmap_font`, `config_menu`, `screen_saver`).
- **Validação:**
  - Executável rodando a sala com Osaka animada, permitindo alternar `CameraMode` (órbita/zoom manual com mouse vs. câmera automática) e `HirahiraMode` (tecido reagindo a movimento sem explosão numérica).
  - Abrir e interagir com `configMenu.hgm` usando o mouse, alterando opções em tempo real e renderizando textos via `fontTable.TGA`.

---

## Fase 7 — Lógica de Jogo, Máquina de Estados, `TSU_HANTV` e Encerramento

**Objetivo:** reconstruir integralmente a jogabilidade de *Osaka Simulator*, incluindo a IA/rotinas da personagem, o sistema de televendas, todos os itens/roupas desbloqueáveis e a sequência final.

### Alvos no Ghidra
- **Orquestração por frame:**
  - `FUN_00459310` (conexão de todos os subsistemas e entidades no boot)
  - `FUN_00459880` (dispatch de update/render a cada frame)
- **Controladores de gameplay (clusters a mapear e renomear):**
  - **Osaka e objetos do quarto (`0x0042C000..0x00452CFF`):** máquina de estados comportamentais (kotatsu, cadeira, TV, banho/furo, geladeira, porta, interações com os ~25 objetos de `model/common/*.hgm`, temporizadores, probabilidades, sincronização de eventos de som `.wav` em frames específicos das `.hga`).
  - **Sistema de roupas e acessórios (`0x0050C64C..0x0050CF84` e `tsu_han.dat`):** mapeamento completo dos 85 identificadores (`akazukinCap`, `alianCap`, `clothAzm...`, etc.) para malhas/sub-objetos visíveis e trocas de textura `.tga`.
  - **Televendas `TSU_HANTV` (`0x004245C0..0x00428ECF`):** fluxo de compra, economia (`moneyDial.hgm`), entrega de itens e desbloqueio persistido em `tsu_han.dat`.
  - **Encerramento `TSU_HANTVENDING` (`0x00420400..0x004245BF`):** condição de disparo, `smoke.hgm`, `endRoll.hgm/.hga`, `tsu_hanTVEnding.hga` e sincronização com `ed_mix_master.wav`.

### Entregável e Validação
- **Entregável:**
  - `docs/09-logica-jogo.md` com diagrama da máquina de estados, tabela dos 85 itens/acessórios e gatilhos de som/animação.
  - Implementação completa em `src/game/`.
- **Validação:**
  - Checklist funcional ponta-a-ponta rodando nativamente no Linux:
    1. Boot com `tsu_han.cfg` e carregamento de progresso de `tsu_han.dat`.
    2. Rotinas autônomas da Osaka funcionando sem travamento de estado (incluindo transições `In`/`Loop`/`Out` como kotatsu e cadeira).
    3. Interação com objetos comprados, menu de televendas `TSU_HANTV`, alteração de saldo no `moneyDial` e salvamento persistente em `tsu_han.dat`.
    4. Troca de roupas/acessórios (incluindo malhas de tecido dinâmico e variantes de textura).
    5. Gatilho e reprodução integral do encerramento (`endRoll` + `smoke` + `ed_mix_master.wav`).
    6. `ClearMode=1` reiniciando corretamente o progresso.

---

## Fase 8 — Polimento, Paridade Linux + Windows, Testes e Empacotamento

**Objetivo:** estabilizar o executável nativo para uso cotidiano em Linux e Windows modernos, com validação de memória, build reproduzível e empacotamento limpo (sem redistribuir assets originais).

### Alvos no Ghidra
- Auditoria pontual de divergências residuais comparando comportamento do port com `tsu_han.exe` (timing de eventos, limites de câmera, valores default quando `tsu_han.cfg`/`tsu_han.dat` estão ausentes, comportamento de saída/fechamento, ícones e título da janela em `.rsrc`).

### Entregável e Validação
- **Entregável:**
  - **Anti-Aliasing (MSAA 4x):** habilitar `SDL_GL_MULTISAMPLEBUFFERS=1` / `SDL_GL_MULTISAMPLESAMPLES=4` + `glEnable(GL_MULTISAMPLE)` na criação do contexto SDL2/OpenGL com fallback gracioso para `0` amostras quando o driver/compositor não suportar, eliminando serrilhado nas bordas 3D.
  - Suporte completo a CLI (`--data-dir <caminho>`, `--save-dir <caminho>`, overrides de resolução/janela).
  - Build reproduzível para **Linux x86_64** (GCC/Clang) e **Windows x64** (MSVC / cross-compile MinGW-w64), opcionalmente com pipeline CI.
  - `README.md` atualizado com instruções claras de compilação, uso dos assets originais do usuário e controles.
- **Validação:**
  - `ctest --output-on-failure` 100% verde.
  - Sessão de smoke test de 10+ minutos compilada com `-fsanitize=address,undefined` (ASan + UBSan) no Linux com **0 vazamentos críticos e 0 erros de UB**.
  - Execução validada em X11/Wayland (Linux) e Windows moderno apontando para uma cópia somente leitura de `Osaka Simulator FINAL/`.
