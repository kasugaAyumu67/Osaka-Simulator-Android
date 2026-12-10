# OsakaSimulatorRecomp

Port e recompilação nativa multiplataforma (**Linux x86_64** e **Windows x64**) do desktop toy **Osaka Simulator FINAL (`tsu_han.exe`)**, reconstruído em **C++20 + CMake + SDL2 + OpenGL 3.3 Core** a partir de engenharia reversa completa da engine proprietária `Hg`.

---

## Aviso Legal e Assets Originais

Este repositório **não contém nem redistribui** nenhum asset protegido por direitos autorais do jogo original (`.bin`, `.hgm`, `.hga`, `.tga`, `.wav`, `.bmp`, `.cfg`, `.dat` ou executáveis originais).

Para executar `osaka-sim`, você precisa fornecer a sua própria cópia da pasta original **`Osaka Simulator FINAL/`**:
- O diretório dos assets originais é tratado como **estritamente somente leitura** (`--data-dir`).
- Todo progresso (`tsu_han.dat`) e configurações alteradas (`tsu_han.cfg`) são salvos separadamente em `--save-dir` (padrão: `build/user_save`), com proteção explícita que recusa gravar qualquer arquivo dentro de `--data-dir`.

---

## Recursos Implementados

- **VFS `.bin` nativo:** leitura direta em memória dos 17 arquivos `.bin` (509 entradas com XOR `0x89` / `0xF3`), sem extrair nada para disco.
- **Engine `Hg` reconstruída (`src/hg/`, `src/render/`):** parser unificado para todos os 44 `.hgm` e 185 `.hga`, skinning 2/3/4 pesos em GLSL 330 Core, iluminação Lambert direcional/pontual, interpolação de rotação SLERP em $SO(3)$ e **Anti-Aliasing MSAA 4x** com fallback automático (`4x → 2x → 0x`).
- **Plataforma e Clipper (`src/platform/`):** janela SDL2 com presets `640×640` / `800×800` / `1200×1200` (Clipper redondo via `SDL_CreateShapedWindow` + fallback gracioso), modo janela normal (`640×480` / `800×600` / `1280×1024`), fullscreen (`F11`), arraste nativo por `SDL_SetWindowHitTest`, leitor/escritor Shift-JIS de `tsu_han.cfg` e serialização byte-a-byte compatível com `tsu_han.dat`.
- **Áudio PCM 32 vozes (`src/audio/`):** mixer portável via SDL2 Audio (com backend `Null` para testes headless) reproduzindo os 24 SFX de `sound00.bin` e a música de encerramento `ed_mix_master.wav` de `sound01.bin`.
- **Física, Câmera e UI 3D (`src/engine/`, `src/ui/`):** simulação de tecido *Hirahira* (Verlet + Jakobsen), câmera Auto/Manual com limites originais, raycast 3D, `ScreenSaver` (opt-in via `--screensaver`), `BitmapFont` (`FONTTABLE.tga`) e painel 3D clicável `CONFIGMENU.hgm` (pausa a simulação enquanto aberto, **padronizado em inglês por padrão**, com japonês original via `--lang jp`).
- **Gameplay Completo (`src/game/`):** máquina de estados autônoma da Osaka (17 rotinas `Enter → Loop → Exit`), 23 móveis/objetos 3D animados no quarto, 10 malhas de roupas 3D e 35 acessórios reais em `OSAKA.hgm`, loja 3D clicável **`TSU_HANTV`** (Chiyo-chichi, `TVAnimateTexture`, preview 3D giratório de móveis/acessórios, sprites de roupa e 8 cilindros `MoneyDial`), ciclo Dia/Tarde/Noite e sequência final (`ENDROLL` + `SMOKE` + `ed_mix_master.wav`).

---

## Dependências

### Linux (Ubuntu / Debian / Mint)
```bash
sudo apt install build-essential cmake libsdl2-dev libgl-dev
```

### Windows (x64)
- **Visual Studio 2022** (MSVC) ou **MinGW-w64**
- **CMake >= 3.21**
- **SDL2** (ex.: via `vcpkg install sdl2:x64-windows` ou pacote de desenvolvimento MinGW)

---

## Compilação e Empacotamento (CMake Presets)

### Linux — Release (recomendado)
```bash
cmake --preset linux-release
cmake --build --preset linux-release -j
ctest --preset linux-release
```

### Linux — Debug e Sanitizers (ASan + UBSan)
```bash
cmake --preset linux-debug
cmake --build --preset linux-debug -j
ctest --preset linux-debug

cmake --preset linux-asan
cmake --build --preset linux-asan -j
ctest --preset linux-asan
```

### Empacotamento Portável (CPack)
Gera um pacote `.tar.gz` (Linux) ou `.zip` (Windows) contendo o executável e documentação (sem assets proprietários):
```bash
cpack --config build/linux-release/CPackConfig.cmake -B build/dist
```

### Windows — MSVC / MinGW-w64
```powershell
# MSVC (com vcpkg):
cmake --preset windows-msvc-release -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build --preset windows-msvc-release
cpack --config build/windows-msvc-release/CPackConfig.cmake -B build/dist

# Cross-compile MinGW-w64 a partir do Linux (apontando para o SDL2 MinGW):
cmake --preset windows-mingw-release -DCMAKE_PREFIX_PATH=/caminho/para/sdl2-mingw
cmake --build --preset windows-mingw-release
```

---

## Como Executar

Coloque (ou aponte via `--data-dir`) sua cópia original de `Osaka Simulator FINAL/` na raiz do projeto e execute:

```bash
./build/linux-release/osaka-sim
```

### Opções de Linha de Comando
| Opção | Descrição |
| --- | --- |
| `--data-dir <dir>` | Diretório somente leitura dos assets originais (padrão: `Osaka Simulator FINAL`) |
| `--save-dir <dir>` | Diretório gravável para `tsu_han.dat` e `tsu_han.cfg` fora do `--data-dir` (padrão: `build/user_save`) |
| `--lang <en\|jp>` | Idioma do `CONFIGMENU` 3D (`en` = inglês padrão; `jp` = textura original japonesa) |
| `--msaa <0\|2\|4>` | Amostras de Anti-Aliasing MSAA com fallback automático (padrão: `4`) |
| `--screensaver` | Ativa overlay de protetor de tela após 30s de inatividade (modo `.scr` original) |
| `--debug` | Ativa overlay de debug e atalhos de desenvolvedor (também alternável via `F3`) |
| `--window-config <0..2>` | Preset de resolução (`0`=640, `1`=800, `2`=1200/1280) |
| `--window-mode <0..2>` | Modo de janela (`0`=Window&Clip, `1`=Window, `2`=Fullscreen) |
| `--time <day\|evening\|night>` | Força o período do dia na sala (padrão: relógio do sistema) |
| `--routine <id>` | Rotina inicial da Osaka (ex.: `chair`, `chairRide`, `kotatsu`, `watchTV`) |
| `--no-audio` | Usa backend de áudio silencioso (`Null`) |
| `--smoke-test` | Renderiza 1 frame e encerra sem gravar save |
| `--version` / `--help` | Exibe versão ou ajuda |

---

## Android (APK, OpenGL ES 3.0)

O workflow `Android APK` (`.github/workflows/android.yml`) gera `OsakaSimulatorRecomp-android.apk` como artefato do run (aba **Actions**, `release-android`). O APK não é anexado às releases do GitHub (arm64-v8a e x86_64, Android 8.0+). Assim como no desktop, **o APK não contém os assets do jogo**.

### Importar os dados originais (.zip)
A tela de configuração só aparece enquanto os dados não estão instalados. Toque em **Importar datos (.zip)**, escolha o `.zip` no seletor de arquivos do Android e aguarde. Quando todos os 17 arquivos `.bin` estiverem presentes, o jogo abre sozinho. Nas próximas vezes, o app vai direto ao jogo sem essa tela.

O `.zip` pode ter a pasta `Osaka Simulator FINAL/` na raiz ou dentro de outra pasta, e pode usar `\` ou `/` nos caminhos. A estrutura interna precisa ser a original (`model/`, `animation/`, `clipper/`, `sound/`). Nomes de arquivo são sensíveis a maiúsculas. Uma nova importação substitui a anterior. Se a importação falhar, a instalação atual não é alterada.

Os arquivos ficam em `Android/data/com.osakasimulator.recomp/files/Osaka Simulator FINAL/`. Progresso e configurações são salvos em `.../files/save/`.

Alternativa via ADB, sem o seletor:
```bash
adb push "Osaka Simulator FINAL" /sdcard/Android/data/com.osakasimulator.recomp/files/
```

### Atualizações do APK (sem desinstalar)
Uma nova versão instala por cima da anterior, sem apagar o app, desde que:
- seja assinada com a **mesma chave** de release (o Android recusa a atualização se a assinatura mudar);
- tenha um `versionCode` maior (o workflow usa o número da execução do GitHub Actions).

Configuração única do repositório (**Settings → Secrets and variables → Actions**):

```bash
keytool -genkeypair -v -keystore osaka-release.jks -alias osaka \
  -keyalg RSA -keysize 2048 -validity 10000
base64 -w0 osaka-release.jks > keystore.b64
```

Crie os secrets `ANDROID_KEYSTORE_BASE64` (conteúdo de `keystore.b64`), `ANDROID_KEYSTORE_PASSWORD`, `ANDROID_KEY_ALIAS` (`osaka`) e `ANDROID_KEY_PASSWORD`. Guarde o `.jks` e as senhas em local seguro: se a chave se perder, nenhuma versão futura consegue atualizar as instalações existentes, e os usuários precisam desinstalar e reinstalar. Sem o secret, o workflow falha de propósito, para não gerar um APK que não atualiza.

Os dados do jogo ficam em `Android/data/...`. Atualizar o app preserva esses arquivos e o progresso. Desinstalar apaga tudo.

### Controles por toque
Cada ação do mouse no PC tem um equivalente no celular:

| Ação no PC | No celular | Uso |
| --- | --- | --- |
| Clique esquerdo | **Toque** com um dedo | Comprar na `TSU_HANTV`, interagir com a UI 3D, confirmar diálogos |
| Segurar e arrastar (esquerdo) | **Arrastar** com um dedo | Orbitar a câmera manual |
| Roda do mouse | **Pinça** (afastar ou aproximar dois dedos) | Zoom da câmera manual |
| Clique direito | **Segurar** um dedo parado (~0,45 s) ou **tocar com dois dedos** | Cancelar diálogos (Sair / Inicializar), abrir ou fechar o `CONFIGMENU` |
| Tecla `M` | — | Continua disponível só no PC |
| `ESC` | **Botão Voltar** | Fecha o menu ou sai salvando o progresso |
| Tecla `F3` | Botão **[DBG]** no canto inferior direito | Liga ou desliga o HUD de debug (amarelo = ligado) |

Os gestos de dois dedos não disparam clique direito ao pousar o segundo dedo, só ao soltar os dois sem mover, então a pinça não abre o menu por engano.

### Proporção de tela
O Android sempre roda em tela cheia. A perspectiva usa a proporção real do drawable, então telas ultrawide mostram mais cena nas laterais sem esticar a imagem. A janela usa o modo de recorte de tela `shortEdges` (`OsakaGameTheme`), assim a imagem ocupa também a área da câmera frontal ou da muesca, sem faixa preta lateral. Clipper (janela redonda), presets `1/2/3` e `F11` não se aplicam no celular.

### Compilação local (opcional)
Requer Android SDK, NDK `26.1.10909125`, CMake `3.22.1`, JDK 17 e as fontes do SDL2 `release-2.30.0` em `android/third_party/SDL`:
```bash
cd android && gradle :app:assembleDebug
```

## Controles

> **Fidelidade ao original (`tsu_han.exe`):** Osaka é um *desktop toy* totalmente autônomo — **clicar na Osaka não dispara reações nem gera dinheiro**. Dentro da sala, o botão esquerdo do mouse é usado exclusivamente para orbitar a Câmera Manual (quando ativa) ou comprar itens na tela da `TSU_HANTV`.

### Gameplay Normal
- **Botão esquerdo na tela da `TSU_HANTV`:** compra o item anunciado, gira o `MoneyDial`, desbloqueia/equipa o item e salva `tsu_han.dat`.
- **Botão direito** (ou **`M`**): abre/fecha o menu 3D **`CONFIGMENU`** (pausa a simulação enquanto aberto).
- **Arrastar na borda do Clipper:** move a janela redonda (quando `FixMode` está desligado).
- **Arrastar com botão esquerdo / scroll (Câmera Manual):** orbita e aproxima/afasta a câmera.
- **`1` / `2` / `3`:** alterna presets de tamanho (`640` / `800` / `1200`).
- **`F11`:** alterna tela cheia.
- **`F3`:** ativa/desativa o modo debug e overlay.
- **`ESC`:** fecha menu, pula encerramento ou sai salvando o progresso.

### Modo Debug (`F3` ou `--debug`)
- **`T`** abre/fecha transmissão da `TSU_HANTV` | **`O`** troca roupa | **`A`** troca acessório | **`N`** caminha para próxima rotina | **`F`** troca expressão facial | **`Y`** `+5000` ienes | **`D`** alterna Dia/Entardecer/Noite | **`E`** inicia/para encerramento.

---

## Ferramentas Auxiliares (`tools/`)

- `tools/bin_extractor` — lista e extrai entradas dos 17 `.bin` (recusa gravar em `--data-dir`).
- `tools/hgm_inspect` — inspeciona hierarquia `--tree` e exporta `.hgm` para `.obj` / glTF 2.0.
- `tools/hg_viewer` — visualizador 3D standalone de sala + personagem + animação.
- `tools/sound_test` — testa todos os 25 `.wav` do catálogo de áudio.

---

## Documentação Técnica (`docs/`)

Consulte [docs/ROADMAP.md](docs/ROADMAP.md) e as especificações em `docs/01-triagem.md` até `docs/09-logica-jogo-e-estados.md` com o mapeamento completo de endereços virtuais (`VA`) de `tsu_han.exe`.
