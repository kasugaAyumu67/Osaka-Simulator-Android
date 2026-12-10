# 03 — Formato dos Arquivos `.bin` e Sistema de Arquivos Virtual (`BinArchive`)

Especificação completa do formato proprietário de arquivos `.bin` de **Osaka Simulator (`tsu_han.exe`)**, revertida diretamente via Ghidra MCP (`ImageBase = 0x00400000`) e validada sobre os 17 arquivos originais (`509` assets, `49.067.651` bytes).

---

## 1. Visão Geral da Arquitetura

Os arquivos `.bin` em disco contêm **apenas os payloads concatenados e contíguos** (sem cabeçalho interno nem índice embarcado no `.bin`), ofuscados com uma chave XOR fixa de 32 bits por arquivo.

Toda a tabela de conteúdo (**TOC** — *Table of Contents*), bem como o caminho relativo do `.bin` e a chave XOR, fica hardcoded na seção `.rdata` (e strings em `.data`) de `tsu_han.exe`:

| Estrutura / Tabela | VA em `tsu_han.exe` | Conteúdo |
| --- | --- | --- |
| `g_BinArchiveTable` | `0x004E51F8..0x004E5233` | 5 descritores de modelos (`model/model00..04.bin`) |
| `g_BinAnimArchiveTable` | `0x004E5238..0x004E5267` | 4 descritores de animações (`animation/animation00..03.bin`) |
| `g_BinClipperArchiveTable` | `0x004E5268..0x004E5273` | 1 descritor de máscaras (`clipper/clipper00.bin`) |
| `g_BinSoundArchiveTable` | `0x004E5278..0x004E528F` | 2 descritores de áudio (`sound/sound00..01.bin`) |
| `BinArchive_LoadAllTextures` | `0x00408220` (`.text`) | 5 chamadas diretas a `BinArchive_Ctor` para `model/texture00..04.bin` |

---

## 2. Estruturas Binárias no Executável

### `BinArchiveDesc` (`12` bytes em `.rdata`)
```c
struct BinArchiveDesc {
    const char*        archive_path; // caminho relativo (ex.: "model/model00.bin")
    uint32_t           xor_key;      // chave XOR 32-bit little-endian
    const BinTocEntry* toc;          // ponteiro para array terminado em name == NULL
};
```

### `BinTocEntry` (`12` bytes em `.rdata`)
```c
struct BinTocEntry {
    uint32_t    offset; // offset em bytes desde o início do .bin
    uint32_t    size;   // tamanho exato do payload em bytes
    const char* name;   // chave normalizada (ASCII MAIÚSCULA, sem diretório/extensão); NULL encerra a tabela
};
```

### `BinArchive` em memória (`0x28` bytes, vtable `0x004E4544`)
Instanciado por `BinArchive_Ctor` (`0x00415F50`):
- `+0x00`: ponteiro da vtable (`0x004E4544`)
- `+0x04..+0x0F`: `std::vector<uint8_t>` contendo o arquivo `.bin` inteiro já decodificado em memória (`BinArchive_ReadFile` em `0x00417D10` + `BinArchive_XorBuffer` em `0x00417CD0`)
- `+0x10..+0x1B`: `std::map<std::string, BinTocEntry>` populado a partir da TOC até `entry->name == NULL`
- `+0x1C..+0x27`: `std::map<std::string, std::vector<uint8_t>*>` — cache de arquivos soltos em disco (*loose-file override*)

---

## 3. Algoritmo de Decodificação XOR (`BinArchive_XorBuffer`, VA `0x00417CD0`)

**Detalhe crítico confirmado no disassembly:**

```c
// VA 0x00417CD0: iVar2 = (int)(size + ((int)size >> 31 & 3U)) >> 2;
size_t word_count = byte_size / 4; // divisão inteira truncada!
for (size_t i = 0; i < word_count; ++i) {
    uint32_t w = read_le32(data + i * 4);
    write_le32(data + i * 4, w ^ xor_key);
}
// Os últimos (byte_size % 4) bytes (0..3 bytes) NÃO sofrem XOR!
```

### Prova empírica nos arquivos originais
Cinco dos 17 `.bin` possuem tamanho não múltiplo de 4 (`model00.bin`, `model02.bin`, `clipper00.bin`, `texture00.bin`, `texture01.bin`, `texture03.bin` — seis arquivos). Mantendo os últimos `byte_size % 4` bytes intactos:
- `texture00.bin` (`% 4 == 3`), `texture01.bin` (`% 4 == 3`) e `texture03.bin` (`% 4 == 3`) terminam exatamente com o rodapé TGA v2 literal `TRUEVISION-XFILE.\0`.
- `clipper00.bin` (`% 4 == 2`) termina exatamente com o preenchimento de pixels `0xFA 0xFA` do BMP `CLIPPER_800_800`.
- `model00.bin` (`% 4 == 2`) e `model02.bin` (`% 4 == 2`) preservam os bytes finais do último chunk `.hgm`.

Aplicar XOR byte-a-byte nos bytes finais excedentes corromperia os últimos 1..3 bytes do último asset desses 6 arquivos.

---

## 4. Normalização de Chaves e Resolução de Assets

### `BinArchive_NormalizeKey` (VA `0x00416840`)
Quando o jogo requisita um caminho como `"model/osaka/osaka.hgm"`, `"clipper/clipper_640_640.bmp"` ou `"whiteTex.TGA"`, `BinArchive_FindEntry` (`0x00416530`) normaliza a chave seguindo exatamente esta ordem:

1. Localiza o **último `.`** na string e descarta daquele ponto em diante (remove a extensão).
2. Localiza o **último separador `\` ou `/`** (`DAT_00506f50 = "\\/"`) antes da extensão e descarta o prefixo de diretório (fica apenas o *stem* do nome do arquivo).
3. Converte para **MAIÚSCULAS** (`MFC_CString_MakeUpper` em `0x004C340E` → `_mbsupr` em `0x004ADEB9`).
4. Substitui qualquer `.` restante (`0x2E`) por `_` (`0x5F`).

Exemplos:
- `"model/osaka/osaka.hgm"` → `"OSAKA"`
- `"model/japanet/tsu_hanTV.hgm"` → `"TSU_HANTV"`
- `"whiteTex.TGA"` → `"WHITETEX"`
- `"clipper/clipper_640_640.bmp"` → `"CLIPPER_640_640"`

### Ordem de busca (`BinArchive_FindEntry`, VA `0x00416530`)
1. Verifica cache de *loose files* em `this + 0x1C` usando a chave normalizada.
2. Caso não esteja em cache, tenta abrir o caminho original diretamente no disco (`CreateFileA`). Se existir, lê e armazena em cache (permitindo sobrescrever assets soltos em desenvolvimento).
3. Caso não exista arquivo solto, busca a chave normalizada no mapa da TOC (`this + 0x10`) e retorna `{ base_ptr + entry.offset, entry.size }`.

---

## 5. Inventário Completo dos 17 Arquivos `.bin` (`509` Entradas)

Todos os 17 arquivos possuem entradas estritamente contíguas (`0` lacunas, `0` sobreposições) e `offset_final + size_final == tamanho_exato_do_arquivo`.

| # | Arquivo `.bin` | Categoria | Extensão lógica | Chave XOR (`uint32` LE) | VA da TOC em `.rdata` | Qtd. Entradas | Tamanho (bytes) | `size % 4` |
| --: | --- | --- | --- | --- | --- | ---: | ---: | --: |
| 0 | `model/model00.bin` | Modelos (comuns) | `.hgm` | `0x5C573A64` | `0x004E4548` | `26` | `1.062.066` | `2` |
| 1 | `model/model01.bin` | Modelos (japanet) | `.hgm` | `0xD8332DC9` | `0x004E4690` | `3` | `446.152` | `0` |
| 2 | `model/model02.bin` | Modelos (indicator) | `.hgm` | `0x967B7AC3` | `0x004E46C0` | `2` | `24.626` | `2` |
| 3 | `model/model03.bin` | Modelos (ending) | `.hgm` | `0xAB86195F` | `0x004E46E8` | `2` | `21.156` | `0` |
| 4 | `model/model04.bin` | Modelos (osaka) | `.hgm` | `0x8795DBBE` | `0x004E4710` | `11` | `906.068` | `0` |
| 5 | `animation/animation00.bin` | Animações (osaka) | `.hga` | `0x325FAC56` | `0x004E47A0` | `180` | `8.412.608` | `0` |
| 6 | `animation/animation01.bin` | Animações (japanet) | `.hga` | `0xA7C44EF9` | `0x004E5020` | `3` | `58.020` | `0` |
| 7 | `animation/animation02.bin` | Animações (indicator) | `.hga` | `0x78A934A5` | `0x004E5050` | `1` | `3.920` | `0` |
| 8 | `animation/animation03.bin` | Animações (ending) | `.hga` | `0xE5E69BA1` | `0x004E5068` | `1` | `31.424` | `0` |
| 9 | `clipper/clipper00.bin` | Máscaras de janela | `.bmp` | `0xD2745AB9` | `0x004E5080` | `3` | `2.492.834` | `2` |
| 10 | `sound/sound00.bin` | Efeitos sonoros | `.wav` | `0x6E5BC43D` | `0x004E50B0` | `24` | `4.294.088` | `0` |
| 11 | `sound/sound01.bin` | Música de encerramento | `.wav` | `0xFD832A74` | `0x004E51E0` | `1` | `23.195.872` | `0` |
| 12 | `model/texture00.bin` | Texturas (comuns) | `.tga` | `0x83D9DB43` | `0x004E3720` | `33` | `1.407.327` | `3` |
| 13 | `model/texture01.bin` | Texturas (japanet/TV) | `.tga` | `0xFE6725D1` | `0x004E38B8` | `124` | `3.688.407` | `3` |
| 14 | `model/texture02.bin` | Texturas (indicator) | `.tga` | `0x75893254` | `0x004E3E98` | `2` | `156.848` | `0` |
| 15 | `model/texture03.bin` | Texturas (ending) | `.tga` | `0x323D47A5` | `0x004E3EC0` | `9` | `391.491` | `3` |
| 16 | `model/texture04.bin` | Texturas (osaka) | `.tga` | `0x98D57FFC` | `0x004E3F38` | `84` | `2.474.744` | `0` |
| | **Total** | | | | | **509** | **49.067.651** | |

---

## 6. Símbolos Adicionais Renomeados no Ghidra (Fase 1)

| VA | Nome no Ghidra | Papel |
| --- | --- | --- |
| `0x00416840` | `BinArchive_NormalizeKey` | Normaliza caminho para chave MAIÚSCULA sem diretório/extensão (`.` → `_`) |
| `0x004182C0` | `BinArchive_SetModelSearchDir` | Define diretório de busca de modelos (`model/osaka/`, `model/common/`, etc.) |
| `0x00418380` | `BinArchive_OpenAnimById` | Instancia `BinArchive` a partir de `g_BinAnimArchiveTable` |
| `0x00418400` | `BinArchive_OpenClipperById` | Instancia `BinArchive` a partir de `g_BinClipperArchiveTable` |
| `0x00418480` | `BinArchive_OpenSoundById` | Instancia `BinArchive` a partir de `g_BinSoundArchiveTable` |
| `0x004C340E` | `MFC_CString_MakeUpper` | `CString::MakeUpper` usado por `BinArchive_NormalizeKey` |
| `0x004E5238` | `g_BinAnimArchiveTable` | Tabela de descritores de `animation00..03.bin` |
| `0x004E5268` | `g_BinClipperArchiveTable` | Descritor de `clipper00.bin` |
| `0x004E5278` | `g_BinSoundArchiveTable` | Tabela de descritores de `sound00..01.bin` |
| `0x004E3720..0x004E50B0` | `g_Toc_Texture00..04`, `g_Toc_Model00`, `g_Toc_Anim00`, `g_Toc_Clipper00`, `g_Toc_Sound00` | Tabelas de entradas TOC em `.rdata` |
