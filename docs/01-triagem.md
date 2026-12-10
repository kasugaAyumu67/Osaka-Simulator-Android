# 01 — Triagem Inicial (`tsu_han.exe`)

Consolidação da análise estática preliminar do executável e dos assets originais do jogo **Osaka Simulator FINAL** (mantidos intactos em `Osaka Simulator FINAL/`, somente leitura).

---

## 1. Resumo Executivo e Identificação do Binário

| Propriedade | Valor |
| --- | --- |
| Arquivo analisado | `Osaka Simulator FINAL/tsu_han.exe` |
| Tamanho | `1.806.336` bytes (`1,72 MiB` / `1.764 KiB`) |
| MD5 | `85123f9cdf6f11d359cc304fb0fda4de` |
| SHA-1 | `405ca1d3ec4b6b5c34a2fb91722bc32d71aacb7d` |
| SHA-256 | `2bdf5be89f1ce01fbf9b5dc034e3ab4ee9c3960f2f508cc968a1a657c1f304d0` |
| Formato | PE32 x86 (`Machine = 0x014C`, `Magic = 0x010B`) |
| Subsistema | Windows GUI (`2`, versão mínima `4.0`) |
| Empacotamento / Proteção | **Não empacotado** (sem packer, sem ofuscação de seções, sem overlay: `0` bytes após `.rsrc`) |
| Timestamp PE | `0x3FD02712` (`2003-12-05 06:34:58 UTC`) |
| Toolchain identificada | Microsoft Visual C++ 6.0 (`Linker 6.0`, Rich Header presente com chave `0xF4CD5E9F`) |
| Bibliotecas estáticas | MSVC CRT, **MFC 4.2** (`AfxWnd42s`, 77 classes RTTI MFC/OLE), **D3DX8** (`DisableD3DXPSGP`) |
| Motor interno observado | Engine própria prefixada por `Hg` (`HgConstantShader.vsa`, `HgLambertShader*.vsa/.psa`, `HgVertexShaderRegisterMap.h`, malhas `.hgm`) |

---

## 2. Estrutura PE32 e Seções

### Metadados principais
- `e_lfanew`: `0x00000120`
- `ImageBase`: `0x00400000`
- `EntryPoint`: RVA `0x000ACDFB` (VA `0x004ACDFB`)
- `SizeOfImage`: `0x001CA000` (`1.875.968` bytes)
- `Characteristics`: `0x010F` (executável 32-bit, sem relocações)
- `DllCharacteristics`: `0x0000` (sem ASLR/DEP — endereço base fixo em `0x00400000`)
- Diretórios de dados ativos:
  - **Import**: RVA `0x001025E0`, tamanho `0x140` (`320` bytes)
  - **Resource**: RVA `0x00130000`, tamanho `0x99320` (`627.488` bytes)
  - **IAT**: RVA `0x000E3000`, tamanho `0x5E4` (`1.508` bytes)
  - Sem diretório de Export, Debug/PDB, TLS ou BaseReloc.

### Tabela de seções

| Seção | VA | VirtualSize | RawOffset | RawSize | Permissões | Entropia (Shannon) | Observações |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `.text` | `0x00001000` | `0x000E158E` (`923.022` B ≈ **923 KB**) | `0x00001000` | `0x000E2000` (`925.696` B / `904,0 KiB`) | `R-X` | `6,654` | Código x86 nativo não empacotado (jogo + engine `Hg` + MFC + D3DX8 + CRT) |
| `.rdata` | `0x000E3000` | `0x0002152E` (`136.494` B) | `0x000E3000` | `0x00022000` (`139.264` B / `136,0 KiB`) | `R--` | `4,787` | IAT, GUIDs COM/DirectX, tabelas de índice e chaves XOR dos `.bin`, RTTI |
| `.data` | `0x00105000` | `0x00029FE8` (`172.008` B) | `0x00105000` | `0x00019000` (`102.400` B / `100,0 KiB`) | `RW-` | `5,016` | Dados inicializados + área BSS (`~69,6 KB` não inicializados) |
| `.data1` | `0x0012F000` | `0x00000900` (`2.304` B) | `0x0011E000` | `0x00001000` (`4.096` B / `4,0 KiB`) | `RW-` | `2,508` | Dados graváveis auxiliares |
| `.rsrc` | `0x00130000` | `0x00099320` (`627.488` B) | `0x0011F000` | `0x0009A000` (`630.784` B / `616,0 KiB`) | `R--` | `3,215` | Recursos Win32: 5 bitmaps (`615.332` B), 4 ícones, 6 cursores, 1 menu, 1 diálogo, 11 string tables |

> **Nota sobre `.text`:** a seção de código possui exatamente `923.022` bytes em memória (~`923 KB` decimais / `901,4 KiB`), com entropia `6,654` típica de código x86 compilado pelo MSVC 6.0, confirmando ausência de compactação ou criptografia no executável.

---

## 3. Subsistemas e Tabela de Importações

O binário importa **362 funções** distribuídas em **15 DLLs**:

| Subsistema | DLL | Qtd. | Principais APIs / Detalhes |
| --- | --- | --- | --- |
| **Gráficos 3D** | `d3d8.dll` | 1 | `Direct3DCreate8`. Usa shaders em assembly DirectX 8 (`HgConstantShader.vsa/.psa`, `HgLambertShader*.vsa/.psa`) e D3DX8 estática. |
| **Entrada** | `DINPUT8.dll` | 1 | `DirectInput8Create`. GUIDs em `.rdata` (`0x004E65D4..0x004E6643`) confirmam `IID_IDirectInput8A`, `GUID_SysKeyboard` e `GUID_SysMouse`. |
| **Temporização** | `WINMM.dll` | 3 | `timeBeginPeriod`, `timeEndPeriod`, `timeGetTime` (loop de tempo/frame pacing). |
| **COM / Áudio** | `ole32.dll` | 18 | `CoInitialize`, `CoUninitialize`, `CoCreateInstance`, `OleInitialize`, `CreateILockBytesOnHGlobal`, `StgOpenStorageOnILockBytes`, etc. |
| **OLE / Automação** | `OLEAUT32.dll` | 9 | Importações por ordinal (infraestrutura MFC/OLE). |
| **OLE / UI** | `OLEPRO32.DLL`, `oledlg.dll` | 2 | 1 ordinal cada (MFC/OLE). |
| **Sistema / Win32** | `KERNEL32.dll` | 134 | E/S de arquivos (`CreateFileA`, `ReadFile`, `WriteFile`, `SetFilePointer`), threads, sincronização, recursos, `LoadLibraryA`/`GetProcAddress`, perfil INI (`GetProfileStringA`, `WritePrivateProfileStringA`). |
| **Janela / UI** | `USER32.dll` | 133 | Janela Win32, loop de mensagens (`PeekMessageA`/`GetMessageA`), menus, diálogos, hooks MFC, `WINNLSEnableIME`, `SetWindowRgn` (compatível com o modo *Window&Clip*). |
| **GDI** | `GDI32.dll` | 49 | Contextos gráficos, bitmaps/DIBs, fontes e regiões (`CreateRectRgn`, `CombineRgn`). |
| **Registro / Shell / MFC** | `ADVAPI32.dll` (6), `WINSPOOL.DRV` (3), `comdlg32.dll` (1), `SHELL32.dll` (1), `COMCTL32.dll` (1) | 12 | Acesso ao Registro (`RegOpenKeyExA`, `RegQueryValueExA`, etc.), ícone na bandeja (`Shell_NotifyIconA`), diálogos e suporte padrão MFC 4.2. |

### Observação sobre Áudio via COM (DirectMusic 8)
Não há importação direta de `dsound.dll` nem uso de `waveOut*`/`PlaySound` em `WINMM.dll`. Em contrapartida, `.rdata` (`0x004E6574..0x004E65CF`) contém os GUIDs do **DirectMusic 8**, instanciados via `CoCreateInstance`:
- `CLSID_DirectMusicPerformance` (`D2AC2881-B39B-11D1-8704-00600893B1BD`) / `IID_IDirectMusicPerformance8`
- `CLSID_DirectMusicLoader` (`D2AC2892-B39B-11D1-8704-00600893B1BD`) / `IID_IDirectMusicLoader8`
- `CLSID_DirectMusicSegment` (`D2AC2882-B39B-11D1-8704-00600893B1BD`) / `IID_IDirectMusicSegment8`

Os segmentos carregados correspondem aos arquivos `.wav` empacotados em `sound/sound00.bin` e `sound/sound01.bin`.

---

## 4. Configuração, Logs e Arquivos Auxiliares

### `tsu_han.cfg` (`441` bytes — Shift-JIS / CP932, quebras CRLF)
Arquivo texto de configuração com linhas de comentário `//` (incluindo texto em japonês codificado em **Shift-JIS**) seguidas pelo valor numérico na linha posterior:

| Parâmetro | Descrição (original / traduzida) | Valor atual |
| --- | --- | --- |
| `ShaderMode` | `0`: usar hardware se disponível (`ハードウェアが利用可能であれば利用する`); `1`: sempre software (`常にソフトウェア実行`) | `0` |
| `WindowConfig` | `0`: `640x640`, `1`: `800x800`, `2`: `1200x1200` | `2` |
| `WindowMode` | `0`: `Window&Clip`, `1`: `Window`, `2`: `Fullscreen` | `2` |
| `TopmostMode` | `0`: `Not topmost`, `1`: `Topmost` | `0` |
| `FixMode` | `0`: `Not fix`, `1`: `Fix` | `0` |
| `InitX` | Posição inicial X da janela | `512` |
| `InitY` | Posição inicial Y da janela | `384` |
| `SoundMode` | `0`: `Off`, `1`: `On` | `1` |
| `CameraMode` | `0`: `Manual`, `1`: `Auto` | `1` |
| `HirahiraMode` | `0`: `Off`, `1`: `On` | `1` |
| `ClearMode` | `0`: `Not clear data`, `1`: `Clear data` | `0` |

### Outros arquivos na raiz de `Osaka Simulator FINAL/`
- **`init.log` (`166` bytes, ASCII/CRLF)**: log gerado na inicialização do Direct3D 8. Na cópia presente registra:
  ```text
  Start Initial FullScreen Mode...
  Use Hardware Processing
  Try [D3DFMT_X8R8G8B8] [D3DFMT_D32]...Failed
  Try [D3DFMT_X8R8G8B8] [D3DFMT_D24X8]...Success
  Init Success
  ```
- **`tsu_han.dat` (`1.225` bytes, binário)**: arquivo de dados persistidos/save do jogo. Inicia com um cabeçalho numérico (incluindo valores float/inteiros e contagem `0x55` = `85` entradas) seguido de registros com string ASCII precedida por tamanho (ex.: `akazukinCap`, `alianCap`, `antenaCap`, `aoringoCap`, `asukaMimi`, `bodyVibrator`, `clothAzm...`) e estado associado.
- **`Uninst.isu` (`6.707` bytes)**: log de desinstalação do InstallShield (fora do escopo de recompilação).

---

## 5. Arquivos `.bin` e Ofuscação XOR de 4 Bytes

O jogo armazena seus assets em **17 arquivos `.bin`** distribuídos em 4 subdiretórios (`animation/`, `clipper/`, `model/`, `sound/`), totalizando **`49.067.651` bytes (~`46,79 MiB`)**.

### Indício e confirmação do esquema de ofuscação
A inspeção estatística dos `.bin` revelou sequências recorrentes de **4 bytes alinhados** (típicas de regiões preenchidas com `0x00000000` após XOR cíclico de 4 bytes). Ao aplicar XOR com o bloco de 4 bytes dominante, emergiram assinaturas padrão (`RIFF....WAVEfmt `, `BM` de BMP, cabeçalhos TGA e nomes de objetos como `bodyVibratorRoot.000`).

O cruzamento dessas chaves com `tsu_han.exe` confirmou o mecanismo exato:
1. Cada arquivo `.bin` é ofuscado com uma **chave XOR fixa de 4 bytes**, diferente por arquivo, repetida a cada 4 bytes.
2. O arquivo `.bin` contém os payloads concatenados, enquanto o **índice de offsets/tamanhos** e a **chave XOR** residem hardcoded dentro de `tsu_han.exe`:
   - **Modelos, animações, clipper e sons**: tabela em `.rdata` (`0x004E51F8..0x004E528F`) composta por descritores de 12 bytes `{ const char* path; uint32_t xor_key; const void* index_table; }`.
   - **Texturas (`texture00..04.bin`)**: argumentos imediatos empilhados diretamente em `.text` (`0x00408250..0x00408360`) antes da chamada ao carregador em `0x00415F50`.

### Inventário completo dos `.bin`

| Arquivo | Tamanho (bytes) | Entropia | Chave XOR (4 bytes na ordem do arquivo) | `uint32_t` LE no binário | Referência em `tsu_han.exe` (VA) | Conteúdo / assinatura após XOR |
| --- | ---: | ---: | --- | --- | --- | --- |
| `animation/animation00.bin` | `8.412.608` | `6,705` | `56 ac 5f 32` | `0x325FAC56` | `0x004E5238` (`.rdata`) | Dados de animação proprietários |
| `animation/animation01.bin` | `58.020` | `6,635` | `f9 4e c4 a7` | `0xA7C44EF9` | `0x004E5244` (`.rdata`) | Dados de animação proprietários |
| `animation/animation02.bin` | `3.920` | `5,711` | `a5 34 a9 78` | `0x78A934A5` | `0x004E5250` (`.rdata`) | Dados de animação proprietários |
| `animation/animation03.bin` | `31.424` | `6,078` | `a1 9b e6 e5` | `0xE5E69BA1` | `0x004E525C` (`.rdata`) | Dados de animação proprietários |
| `clipper/clipper00.bin` | `2.492.834` | `2,762` | `b9 5a 74 d2` | `0xD2745AB9` | `0x004E5268` (`.rdata`) | Bitmaps Windows (`BM`, máscaras de janela `640x640`, `800x800`, `1200x1200`) |
| `model/model00.bin` | `1.062.066` | `6,885` | `64 3a 57 5c` | `0x5C573A64` | `0x004E51F8` (`.rdata`) | Malhas proprietárias `.hgm` (ex.: `bodyVibratorRoot.000`) |
| `model/model01.bin` | `446.152` | `6,874` | `c9 2d 33 d8` | `0xD8332DC9` | `0x004E5204` (`.rdata`) | Malhas proprietárias `.hgm` (ex.: `money_dial.0`) |
| `model/model02.bin` | `24.626` | `5,565` | `c3 7a 7b 96` | `0x967B7AC3` | `0x004E5210` (`.rdata`) | Malhas proprietárias `.hgm` (ex.: `Menu.000`) |
| `model/model03.bin` | `21.156` | `5,341` | `5f 19 86 ab` | `0xAB86195F` | `0x004E521C` (`.rdata`) | Malhas proprietárias `.hgm` (ex.: `BackGround.0`) |
| `model/model04.bin` | `906.068` | `6,945` | `be db 95 87` | `0x8795DBBE` | `0x004E5228` (`.rdata`) | Malhas proprietárias `.hgm` (ex.: `chuchu.0`) |
| `model/texture00.bin` | `1.407.327` | `7,643` | `43 db d9 83` | `0x83D9DB43` | `0x00408255` (`.text`) | Texturas TGA (ex.: tipo `0x02` true-color) |
| `model/texture01.bin` | `3.688.407` | `5,139` | `d1 25 67 fe` | `0xFE6725D1` | `0x00408296` (`.text`) | Texturas TGA (ex.: tipo `0x0A` RLE) |
| `model/texture02.bin` | `156.848` | `6,975` | `54 32 89 75` | `0x75893254` | `0x004082D3` (`.text`) | Texturas TGA (ex.: tipo `0x0A` RLE) |
| `model/texture03.bin` | `391.491` | `7,305` | `a5 47 3d 32` | `0x323D47A5` | `0x00408310` (`.text`) | Texturas TGA (tipo `0x02` true-color, `TRUEVISION-XFILE`) |
| `model/texture04.bin` | `2.474.744` | `7,838` | `fc 7f d5 98` | `0x98D57FFC` | `0x0040834E` (`.text`) | Texturas TGA (tipo `0x0A` RLE) |
| `sound/sound00.bin` | `4.294.088` | `7,292` | `3d c4 5b 6e` | `0x6E5BC43D` | `0x004E5278` (`.rdata`) | Áudio PCM `RIFF....WAVEfmt ` (efeitos sonoros) |
| `sound/sound01.bin` | `23.195.872` | `7,791` | `74 2a 83 fd` | `0xFD832A74` | `0x004E5284` (`.rdata`) | Áudio PCM `RIFF....WAVEfmt ` (música / faixa de encerramento) |

---

## 6. Implicações para a Recompilação e Próximos Passos

1. **Alvo favorável para engenharia reversa estática**: binário x86 não empacotado, base fixa (`0x00400000`), sem relocações, com strings descritivas da engine `Hg`, RTTI MFC e tabelas de assets legíveis em `.rdata`.
2. **Separação clara entre código do jogo e bibliotecas**: parte expressiva dos `923 KB` de `.text` corresponde a MFC 4.2, MSVC 6.0 CRT e D3DX8 estática — identificar/rotular essas funções (ex.: via FLIRT/FID no Ghidra) reduzirá drasticamente o volume de código proprietário a reimplementar.
3. **Subsistemas a substituir/abstrair**:
   - **Janela / MFC / Clipper**: substituir MFC + `SetWindowRgn` por camada moderna (ex.: SDL2).
   - **Renderização (Direct3D 8 + `.vsa`/`.psa`)**: documentar os registradores e shaders `Hg*` para portá-los para shader moderno (GLSL/HLSL/WGSL).
   - **Entrada (DirectInput 8)**: mapear teclado e mouse diretamente para eventos da camada de janela.
   - **Áudio (DirectMusic 8 via COM)**: substituir por reprodutor PCM simples (ex.: SDL2/miniaudio), já que os dados internos são `.wav` padrão.
   - **Assets (`.bin`)**: documentar o layout exato das tabelas de índice apontadas por `.rdata` e do leitor em `0x00415F50` para implementar um leitor/extrator em `tools/` sem modificar `Osaka Simulator FINAL/`.
