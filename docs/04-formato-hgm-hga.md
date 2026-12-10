# 04 — Formato Unificado `Hg` de Modelos (`.hgm`) e Animações (`.hga`)

Especificação binária completa do formato proprietário baseado em chunks da engine `Hg`, usado integralmente pelos **44 modelos `.hgm`** (`model00..04.bin`) e pelas **185 animações `.hga`** (`animation00..03.bin`) de **Osaka Simulator (`tsu_han.exe`)**.

Todos os 10 handlers foram revertidos diretamente via Ghidra MCP (`Hg_ParseChunkStream`, VA `0x0045EDE0`) e validados byte-a-byte sobre todos os **68.316 chunks** presentes nos 229 arquivos originais.

---

## 1. Estrutura de Stream de Chunks (`Hg_ParseChunkStream`, VA `0x0045EDE0`)

Tanto `.hgm` quanto `.hga` são sequências contíguas de chunks little-endian sem cabeçalho global de arquivo:

```c
struct HgChunkHeader {
    uint32_t type; // ID do tipo do chunk (0..11; bitmask (1 << type) filtrada pelo chamador)
    uint32_t size; // Tamanho total do chunk em bytes, INCLUINDO este cabeçalho de 8 bytes
};
// Payload imediato: uint8_t payload[size - 8]
```

### Codificação de campos empacotados (`Hg_ReadPackedFields`, VA `0x00475180`)
Os parsers de chunk leem campos estruturados usando uma mini-linguagem de formato (`'l'`, `'f'`, `'w'`, `'s'`):

| Spec | Tipo | Avanço no stream |
| --- | --- | --- |
| `'l'` | `uint32_t` / `int32_t` little-endian | `4` bytes |
| `'f'` | IEEE-754 `float` little-endian | `4` bytes |
| `'w'` | `uint16_t` little-endian | `2` bytes |
| `'s'` | String ASCII terminada em `'\0'` com padding de 4 bytes | `((strlen(s) / 4) * 4) + 4` bytes (`(len & ~3) + 4`) |

> **Atenção sobre `'s'`:** quando `strlen(s)` é múltiplo exato de 4 (ex.: `0`, `4`, `8`), o terminador `'\0'` ocupa o início da palavra seguinte e mais 3 bytes de padding completam os 4 bytes (`(len & ~3) + 4`).

---

## 2. Inventário dos 10 Chunk Handlers

| ID | Handler no Ghidra (VA) | Objeto `Hg` | Ocorrências (229 arquivos) | Descrição |
| --: | --- | --- | ---: | --- |
| `0` | `Hg_Chunk_ReadGeometry` (`0x0045EEF0`) | `HgGeometry` | `424` | Buffer de vértices, esfera envolvente, flag double-sided e strips de índices `uint16` |
| `1` | `Hg_Chunk_ReadMaterial` (`0x0045F080`) | `HgMaterial` | `332` | Shader (`0..8`), textura, cores RGBA, lista de ossos e molas de tecido (`DynamicsBone`) |
| `2` | `Hg_Chunk_ReadMesh` (`0x00460EF0`) | `HgMesh` | `240` | Associação de pares `(material_name, geometry_name)` |
| `3` | `Hg_Chunk_ReadTexture` (`0x00460E00`) | `HgTexture` | `81` | Nome lógico, arquivo `.tga` e parâmetros de filtro/wrap/alpha |
| `4` | `Hg_Chunk_ReadTransform` (`0x004617F0`) | `HgTransform` | `369` | Nó de transformação: visibilidade + `T(xyz)`, `R(xyz)` (radianos), `S(xyz)` |
| `7` | `Hg_Chunk_ReadAnimChannel` (`0x00461290`) | `HgAnimChannel` | `33.279` | Liga uma `HgAnimCurve` (tipo `8`) a uma propriedade de um nó/osso/textura alvo |
| `8` | `Hg_Chunk_ReadAnimCurve` (`0x00461190`) | `HgAnimCurve` | `33.279` | Sequência de segmentos lineares `{duration, delta, start_value}` |
| `9` | `Hg_Chunk_ReadAnimClip` (`0x00461490`) | `HgAnimClip` | `185` | Agrupa uma lista de nomes de `HgAnimChannel` (tipo `7`) em um clipe nomeado |
| `10` | `Hg_Chunk_ReadSceneGraph` (`0x00461630`) | `HgSceneNode` | `48` | Árvore hierárquica recursiva `(name, node_type, child_count, children...)` |
| `11` | `Hg_Chunk_ReadJoint` (`0x00461930`) | `HgJoint` | `79` | Osso de esqueleto: cabeçalho de `HgTransform` + matriz inversa de bind `4x3` (12 floats) |

---

## 3. Especificação Byte-a-Byte de Cada Chunk

### Chunk `0` — `HgGeometry` (`0x0045EEF0`, formato `"slllllll"`)
1. `s name`
2. `float bound_radius`, `float bound_center[3]` (`x, y, z`)
3. `uint32_t double_sided` (`0` → `D3DCULL_CW`, `!= 0` → `D3DCULL_NONE`; verificado em `0x00473490`)
4. `uint32_t fvf_mask` (bits `0..18`, stride calculado por `Hg_CalcVertexStride` em `0x00475130`)
5. `uint32_t skip_flag` (se `!= 0`, encerra o chunk; nos assets originais é sempre `0`)
6. `uint32_t vertex_count`
7. `uint8_t vertex_bytes[vertex_count * stride(fvf_mask)]`
8. `uint32_t prim_count`
9. Para cada primitiva (`prim_count` vezes):
   - `uint32_t prim_type` (nos 44 `.hgm` originais é sempre `1` = **`D3DPT_TRIANGLESTRIP`** com triângulos degenerados interligando strips)
   - `uint32_t index_count`
   - `uint16_t indices[index_count]`

#### Tabela de bits de vértice (`g_HgVertexBitStrides`, VA `0x004E6524..0x004E656F`)
Os 19 bits suportados têm tamanhos `[12, 12, 12, 12, 16, 16, 4, 4, 4, 4, 16, 8, 8, 8, 8, 8, 8, 8, 8]`. Apenas **5 combinações** ocorrem nos 424 chunks do jogo:

| `fvf_mask` | Qtd. | Stride | Layout exato dos campos (em ordem crescente de bit) |
| --- | ---: | ---: | --- |
| `0x00000803` | `174` | `32 B` | `bit 0`: `float3 pos` (12B), `bit 1`: `float3 normal` (12B), `bit 11`: `float2 uv0` (8B) |
| `0x00000813` | `217` | `48 B` | `pos` (12B), `normal` (12B), `bit 4`: `float4 color_rgba` (16B), `uv0` (8B) |
| `0x00000CC3` | `12` | `56 B` | `pos` (12B), `normal` (12B), `bit 6..7`: `float w0, w1` (8B), `bit 10`: `float4 bone_reg_idx` (16B), `uv0` (8B) |
| `0x00000DC3` | `14` | `60 B` | `pos` (12B), `normal` (12B), `bit 6..8`: `float w0..w2` (12B), `bit 10`: `float4 bone_reg_idx` (16B), `uv0` (8B) |
| `0x00000FC3` | `7` | `64 B` | `pos` (12B), `normal` (12B), `bit 6..9`: `float w0..w3` (16B), `bit 10`: `float4 bone_reg_idx` (16B), `uv0` (8B) |

> **Nota sobre `bone_reg_idx` (`bit 10`):** os 4 floats armazenam `bone_index * 3.0f` (offset direto em registradores constantes `3x4` do vertex shader DX8 `vs_1_1`). O índice real do osso na paleta do material é `round(bone_reg_idx[k] / 3.0f)`.

---

### Chunk `1` — `HgMaterial` (`0x0045F080`, formato `"sl"` + variante)
1. `s name`
2. `uint32_t shader_type` (`0..8`)
3. `s texture_name` (`"__NOTEX__"` indica ausência de textura e é mapeado internamente para `"dummyTex"`)
4. `float color0[4]` (diffuse RGBA)
5. Se `shader_type != 0`: `float color1[4]` (ambient/emissive RGBA)
6. Se `shader_type` ∈ `{2, 3, 4}` (skinning de 2, 3 e 4 pesos):
   - `uint32_t bone_count`, seguido por `bone_count` strings `s bone_name`
7. Se `shader_type` ∈ `{6, 7, 8}` (dinâmica de tecido + skinning):
   - `uint32_t bone_count`, seguido por `bone_count` strings `s bone_name` (osso cujo nome inicia por `"DynamicsBone"` marca o índice de dinâmica)
   - `uint32_t spring_data_bytes` (`int32_t` array de `spring_data_bytes / 4` elementos; cada valor `>= 0` adiciona mola `(vertex_a, value, 1.0f)` e cada `-1` incrementa `vertex_a`)

| `shader_type` | Classe / Shader associado | Ocorrências |
| --: | --- | ---: |
| `0` | `HgConstantShader` | `0` |
| `1` | `HgLambertShader` (estático) | `215` |
| `2` | `HgLambertShader2WS` (skinning 2 pesos) | `12` |
| `3` | `HgLambertShader3WS` (skinning 3 pesos) | `12` |
| `4` | `HgLambertShader4WS` (skinning 4 pesos) | `7` |
| `5` | `HgLambertShaderVC` (vertex color) | `81` |
| `6` | `HgLambertShaderDY` + 2WS/dinâmica de tecido (`FUN_0046cea0`) | `3` |
| `7` | `HgLambertShaderDY` + 3WS/dinâmica de tecido (`FUN_0046e750`) | `2` |
| `8` | `HgLambertShaderDY` + 4WS/dinâmica de tecido (`FUN_0046b280`) | `0` |

---

### Chunk `2` — `HgMesh` (`0x00460EF0`)
1. `s name`
2. `uint32_t submesh_count`
3. `submesh_count` vezes (`"ss"`): `s material_name` (tabela `1`), `s geometry_name` (tabela `0`)

---

### Chunk `3` — `HgTexture` (`0x00460E00`, formato `"ssllllll"`)
1. `s name` (nome lógico referenciado por `HgMaterial`)
2. `s filename` (nome do arquivo `.tga`, ex.: `"osaka_skinBody.tga"`)
3. `uint32_t param0..param4` (filtros/endereçamento UV — tipicamente `(2, 2, 2, 0, 0)`)
4. `float alpha_flag` (opcional; comparado contra `1.0f` em `0x004E3610`).
   - **Caso legado (`model02/SCREENSAVER.hgm`):** este único arquivo possui apenas 5 palavras (`20` bytes) após as duas strings (`phong1_sc_mozi` / `sc_mozi.tga`). O parser seguro deve tratar a 6ª palavra ausente como `0.0f` sem over-read.

---

### Chunk `4` — `HgTransform` (`0x004617F0`, formato `"sllllllllll"`)
1. `s name`
2. `uint32_t visible` (convertido para `float` em `+0x124`)
3. `float tx, ty, tz` (translação local)
4. `float rx, ry, rz` (rotação Euler local em radianos)
5. `float sx, sy, sz` (escala local)

---

### Chunk `7` — `HgAnimChannel` (`0x00461290`, formato `"sssll"`)
1. `s name`
2. `s curve_name` (referência a `HgAnimCurve`, tabela `8`)
3. `s target_name` (referência ao objeto alvo na tabela `target_type`)
4. `uint32_t target_type` (`4` = `HgTransform`, `11` = `HgJoint`, `3` = `HgTexture`, etc.)
5. `uint32_t property_id`:
   - `0, 1, 2` → `translate.x, y, z`
   - `3, 4, 5` → `rotate.x, y, z`
   - `6, 7, 8` → `scale.x, y, z`
   - `9` → `visibility`

---

### Chunk `8` — `HgAnimCurve` (`0x00461190`, formato `"sl"` + `"l"` + `N × "lll"`)
1. `s name`
2. `uint32_t skip_flag` (se `!= 0`, curva vazia)
3. `uint32_t segment_count`
4. `segment_count` vezes: `float duration`, `float delta`, `float start_value`
   - `Hg_AnimCurve_AddSegment` (`0x0045CFE0`) acumula `start_time` a partir de `0.0f` (`next_start_time = prev_start_time + prev_duration`).
   - Avaliação linear no segmento ativo `[start_time, start_time + duration]`:
     `value(t) = start_value + delta * ((t - start_time) / duration)` (se `duration == 0`, retorna `start_value`).

---

### Chunk `9` — `HgAnimClip` (`0x00461490`)
1. `s name`
2. `uint32_t channel_count`
3. `channel_count` vezes: `s channel_name` (tabela `7`)

---

### Chunk `10` — `HgSceneGraph` (`0x00461630`, recursivo)
Cada nó na árvore tem layout (`"sll"`):
1. `s node_name`
2. `uint32_t node_type` (ex.: `4` = `HgTransform`, `11` = `HgJoint`, `2` = `HgMesh`)
3. `uint32_t child_count`
4. `child_count` sub-árvores recursivas no mesmo formato.

---

### Chunk `11` — `HgJoint` (`0x00461930`)
1. Mesmo cabeçalho `"sllllllllll"` de `HgTransform` (`name`, `visible`, `T`, `R`, `S`).
2. `float inv_bind_4x3[12]`: matriz inversa de bind `4x4` com a 4ª coluna implícita `(0, 0, 0, 1)`, armazenada em **3 colunas de 4 floats** (`for col = 0..2: for row = 0..3: mat[row][col] = next_float()`).

---

## 4. Símbolos Renomeados no Ghidra (Fase 2)

| VA | Nome no Ghidra | Papel |
| --- | --- | --- |
| `0x0045CFE0` | `Hg_AnimCurve_AddSegment` | Acumula `start_time` e adiciona segmento `{start, dur, delta, val0}` |
| `0x0045EEF0` | `Hg_Chunk_ReadGeometry` | Handler do Chunk `0` (`HgGeometry`) |
| `0x0045F080` | `Hg_Chunk_ReadMaterial` | Handler do Chunk `1` (`HgMaterial`) |
| `0x00460E00` | `Hg_Chunk_ReadTexture` | Handler do Chunk `3` (`HgTexture`) |
| `0x00460EF0` | `Hg_Chunk_ReadMesh` | Handler do Chunk `2` (`HgMesh`) |
| `0x00461190` | `Hg_Chunk_ReadAnimCurve` | Handler do Chunk `8` (`HgAnimCurve`) |
| `0x00461290` | `Hg_Chunk_ReadAnimChannel` | Handler do Chunk `7` (`HgAnimChannel`) |
| `0x00461490` | `Hg_Chunk_ReadAnimClip` | Handler do Chunk `9` (`HgAnimClip`) |
| `0x00461630` | `Hg_Chunk_ReadSceneGraph` | Handler do Chunk `10` (árvore recursiva) |
| `0x004617F0` | `Hg_Chunk_ReadTransform` | Handler do Chunk `4` (`HgTransform`) |
| `0x00461930` | `Hg_Chunk_ReadJoint` | Handler do Chunk `11` (`HgJoint`) |
| `0x00462580` | `Hg_Transform_Ctor` | Construtor de `HgTransform` |
| `0x00472C80` | `Hg_Geometry_Ctor` | Construtor de `HgGeometry` (VB/IB) |
| `0x00473370` | `Hg_Geometry_AddPrimitive` | Registra primitiva de índices `uint16` |
| `0x00475130` | `Hg_CalcVertexStride` | Calcula stride de vértice a partir da `fvf_mask` |
| `0x00475180` | `Hg_ReadPackedFields` | Leitor variádico de campos `'l'`, `'f'`, `'w'`, `'s'` |
| `0x004E6524` | `g_HgVertexBitStrides` | Tabela de 19 strides por bit de vértice |
