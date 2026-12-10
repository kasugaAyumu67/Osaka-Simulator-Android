# AGENTS.md — Regras Permanentes do Projeto OsakaSimulatorRecomp

Este documento define as diretrizes permanentes de engenharia, organização de repositório e fluxo de engenharia reversa para o port/recompilação nativa de **Osaka Simulator (`tsu_han.exe`)** para Linux e Windows modernos.

---

## 1. Integridade dos Assets Originais (Regra Crítica)

- O diretório **`Osaka Simulator FINAL/`** é **estritamente somente leitura**.
- **NUNCA** crie, altere, renomeie, descompacte ou apague arquivos dentro de `Osaka Simulator FINAL/`.
- **NUNCA** versione arquivos originais do jogo no Git (nem com `git add -f`). O `.gitignore` bloqueia `Osaka Simulator FINAL/`, `analysis/`, `*.exe`, `*.dll`, `*.gpr`, `*.rep/`, `*.idb`, `*.i64`.
- Ferramentas auxiliares e o executável recompilado devem ler os arquivos `.bin`, `.cfg` e `.dat` diretamente do diretório original (ou de um caminho informado via CLI/variável de ambiente) como entrada somente leitura. Qualquer saída extraída, cache, log ou save de teste deve ir para `build/`, `/tmp/` ou diretório de dados do usuário fora da pasta original.
- **Não** embutir assets protegidos por direitos autorais (modelos, texturas, áudios, bitmaps ou binários originais) no código-fonte ou no repositório.

---

## 2. Organização do Repositório

Todo arquivo criado no projeto deve respeitar estritamente a seguinte estrutura:

| Diretório | Finalidade | Versionado no Git? |
| --- | --- | --- |
| `src/` | Todo o código-fonte reconstruído do jogo e da engine (`assets/`, `hg/`, `render/`, `platform/`, `audio/`, `engine/`, `ui/`, `game/`). | Sim |
| `tools/` | Ferramentas auxiliares de inspeção, extração, conversão e validação (ex.: `bin_extractor`, `hgm_inspect`, `hg_viewer`, `sound_test`). | Sim |
| `docs/` | Documentação técnica de engenharia reversa, especificações de formatos, mapas de endereços e roadmap (`01-triagem.md`, `ROADMAP.md`, `02-*.md`, etc.). | Sim |
| `tests/` | Testes automatizados (unitários e de integração/regressão) executáveis via `ctest`. | Sim |
| `analysis/` | Banco do Ghidra e arquivos locais de análise estática. | **Não** |
| `build/` | Artefatos de compilação e saídas temporárias de validação. | **Não** |
| `Osaka Simulator FINAL/` | Instalação original intacta do jogo (**somente leitura**). | **Não** |

---

## 3. Higiene e Sincronização do Ghidra via MCP

O banco do Ghidra conectado a `tsu_han.exe` (ImageBase fixo `0x00400000`) é a fonte de verdade da engenharia reversa. Para mantê-lo limpo e navegável:

1. **Renomeie imediatamente ao confirmar**: toda função, variável global, tabela de dados, vtable ou campo de struct cuja finalidade for comprovada deve ser renomeada diretamente no Ghidra via ferramentas MCP (`rename_function_by_address`, `rename_data`, `rename_variable`, `set_function_prototype`, `set_local_variable_type`, `set_decompiler_comment`).
2. **Prefira ferramentas baseadas em endereço**: use endereços virtuais absolutos (`0x004xxxxx`) em vez de nomes genéricos (`FUN_*`), evitando ambiguidade.
3. **Convenção de nomenclatura no Ghidra**:
   - **Engine proprietária `Hg`**: prefixo `Hg` (ex.: `Hg_ParseChunkStream`, `Hg_InitD3D8`, `Hg_LoadShaderTable`, `Hg_MeshChunk_Read`).
   - **Arquivos `.bin` / VFS**: prefixo `BinArchive_` (ex.: `BinArchive_Ctor`, `BinArchive_XorBuffer`, `BinArchive_FindEntry`, `BinArchive_OpenById`).
   - **Áudio (DirectMusic 8)**: prefixo `Sound_` (ex.: `Sound_InitManager`, `Sound_LoadWavSegment`, `Sound_PlayById`).
   - **Input (DirectInput 8)**: prefixo `Input_` (ex.: `Input_InitDirectInput8`, `Input_InitKeyboard`, `Input_Poll`).
   - **Aplicação / Config / Save / Clipper**: prefixo `App_` ou `Config_` (ex.: `Config_LoadCfg`, `Config_LoadDat`, `Config_SaveDat`, `Clipper_LoadMask`).
   - **Lógica do jogo**: prefixo `Game_` ou por módulo (`Osaka_`, `TsuHanTV_`, `Ending_`, `ScreenSaver_`).
   - **Bibliotecas estáticas identificadas**: prefixo claro (`MFC_`, `D3DX8_`, `CRT_`, `STL_`) para isolar o que **não** precisa ser portado.
4. **Rastreabilidade obrigatória**: toda documentação em `docs/` e cabeçalho de módulo relevante em `src/` deve citar os endereços virtuais (`VA`) correspondentes em `tsu_han.exe`.
5. **Não chute nomes**: se uma função tiver papel parcial ou hipotético, marque explicitamente como provisório em comentário no decompiler até confirmar via xrefs/chamadores.

---

## 4. Diretrizes Técnicas do Port

- **Alvos**: Linux (x86_64, GCC/Clang) e Windows moderno (x64, MSVC/MinGW-w64) usando **CMake**.
- **Stack portátil padrão**:
  - Janela, eventos, input e timer: **SDL2**
  - Renderização 3D e shaders: **OpenGL 3.3 Core** (GLSL 330 core, traduzido fielmente dos shaders DX8 `Hg*.vsa`/`.psa`)
  - Áudio PCM: **miniaudio** (ou SDL2 Audio) reproduzindo os `.wav` extraídos dos `.bin`
- **Portabilidade desde o dia 1**:
  - Usar tipos de largura fixa (`uint8_t`, `uint32_t`, `int32_t`, `float`) e leitura explícita little-endian em todos os parsers binários (nunca depender de `sizeof(long)`, alinhamento implícito de struct ou ponteiros de 32 bits em arquivos).
  - Tratar nomes de arquivos internos de forma case-insensitive e normalizar separadores `/` e `\` (os assets originais misturam `.tga` e `.TGA`).
  - Lidar explicitamente com texto **Shift-JIS (CP932)** em `tsu_han.cfg` e strings originais.
- **Validação incremental**: cada fase do `docs/ROADMAP.md` só é considerada concluída quando seu entregável compila sem erros e passa nos critérios de validação definidos.
- **Navegação do código reconstruído (`codebase-memory-mcp`)**: utilize o grafo do `codebase-memory-mcp` (indexando apenas `src/`, `tools/`, `tests/` e `docs/`, mantendo `Osaka Simulator FINAL/`, `analysis/` e `build/` ignorados) para consultar símbolos, traçar chamadas e preservar consistência arquitetural à medida que a base C++ cresce. Reindexe após adições relevantes de módulos.

---

## 5. Política de Git e Commits

- **Commits pequenos, atômicos e frequentes**: faça um commit dedicado a cada entrega ou alteração lógica concluída, utilizando **Conventional Commits** (`docs:`, `feat:`, `fix:`, `build:`, `test:`, `refactor:`).
- **Verificação obrigatória antes de commitar**: rode `git status` antes de cada commit para garantir que nenhum arquivo de `Osaka Simulator FINAL/`, `analysis/` ou `build/` esteja no staging. **NUNCA** utilize `git add -f`.
- **Qualidade garantida antes do commit**: só faça commit de código após compilar sem erros e passar em todos os testes da etapa correspondente.
- **Push apenas sob demanda**: **NUNCA** execute `git push` automaticamente sem autorização explícita do usuário.
