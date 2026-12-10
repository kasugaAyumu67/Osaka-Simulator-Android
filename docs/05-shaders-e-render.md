# 05 — Shaders `Hg*` (`.vsa`/`.psa`) e Pipeline de Renderização OpenGL 3.3

Disassembly integral dos **15 shaders DirectX 8** (`13` vertex shaders `vs_1_1` + `2` pixel shaders `ps_1_1`) embarcados em `.data` (`0x0050DB38..0x005149xx`), mapa completo de registradores (`HgVertexShaderRegisterMap.h`), convenção matemática de matrizes/skinning validada sobre `osaka.hgm` e equivalência em **GLSL 330 core**.

---

## 1. Inventário Completo dos 15 Shaders Embarcados

Registrados em `0x00468FC0` e referenciados pelas classes de material `Hg_Material*_Ctor` (`0x00469DB0..0x0046E750`):

| # | VA em `.data` | Perfil | Nome original (`FILE` comment) | Instrs | Uso |
| --: | --- | --- | --- | ---: | --- |
| 0 | `0x0050DB38` | `vs_1_1` | `..\Shader\HgConstantShader.vsa` | 6 | Cor constante + textura (`shader_type = 0`) |
| 1 | `0x0050DF54` | `ps_1_1` | `..\Shader\HgConstantShader.psa` | 2 | `tex t0; mul r0, v0, t0` |
| 2 | `0x0050E050` | `vs_1_1` | `..\Shader\HgLambertShaderA1D1.vsa` | 13 | Estático + Half-Lambert Direcional + UV matrix (`c91..c92`) |
| 3 | `0x0050E608` | `vs_1_1` | `..\Shader\HgLambertShaderA1P1.vsa` | 18 | Estático + Half-Lambert Pontual + UV matrix (`c91..c92`) |
| 4 | `0x0050EC8C` | `vs_1_1` | `..\Shader\HgLambertShaderDYA1D1.vsa` | 12 | Tecido dinâmico (espaço mundo) + Direcional |
| 5 | `0x0050F20C` | `vs_1_1` | `..\Shader\HgLambertShaderDYA1P1.vsa` | 17 | Tecido dinâmico (espaço mundo) + Pontual |
| 6 | `0x0050F858` | `vs_1_1` | `..\Shader\HgLambertShader2WSA1D.vsa` | 32 | Skinning 2 pesos + Half-Lambert Direcional |
| 7 | `0x00510138` | `vs_1_1` | `..\Shader\HgLambertShader2WSA1P1.vsa` | 42 | Skinning 2 pesos + Half-Lambert Pontual |
| 8 | `0x00510BD0` | `vs_1_1` | `..\Shader\HgLambertShader3WSA1D.vsa` | 41 | Skinning 3 pesos + Half-Lambert Direcional |
| 9 | `0x00511628` | `vs_1_1` | `..\Shader\HgLambertShader3WSA1P1.vsa` | 51 | Skinning 3 pesos + Half-Lambert Pontual |
| 10 | `0x00512238` | `vs_1_1` | `..\Shader\HgLambertShader4WSA1D.vsa` | 55 | Skinning 4 pesos + Direcional (*nota abaixo*) |
| 11 | `0x00512EC4` | `vs_1_1` | `..\Shader\HgLambertShader4WSA1P1.vsa` | 60 | Skinning 4 pesos + Half-Lambert Pontual |
| 12 | `0x00513C58` | `vs_1_1` | `..\Shader\HgLambertShaderVCA1D.vsa` | 13 | Vertex Color + Half-Lambert Direcional |
| 13 | `0x0051420C` | `vs_1_1` | `..\Shader\HgLambertShaderVCA1P1.vsa` | 19 | Vertex Color + Half-Lambert Pontual |
| 14 | `0x005148C0` | `ps_1_1` | `..\Shader\HgLambertShader.psa` | 2 | `tex t0; mul r0, v0, t0` |

> **Achado arqueológico em `HgLambertShader4WSA1D.vsa` (`0x00512238`):** logo após acumular os 4 ossos em `r1`/`r3`, o bytecode original contém `mov r1.xyz, v0.xyz; mov r3.xyz, v1.xyz` (sobrescrevendo o skinning em modo direcional), ausente em `4WSA1P1.vsa` (`0x00512EC4`). No port GLSL, o skinning de 4 pesos é aplicado corretamente em ambos os modos de iluminação.

---

## 2. Mapa de Registradores (`HgVertexShaderRegisterMap.h`)

### Registradores de Constantes (`c0..c92`)

| Registrador | Conteúdo |
| --- | --- |
| `c0..c3` | Matriz `WorldViewProj` (4×4 transposta para `dp4`) — malhas estáticas e `VC` |
| `c4..c7` | Matriz `ViewProj` (ou `WorldViewProj`) — malhas de dinâmica de tecido (`DY`) |
| `c8..c11` | Matriz `ViewProj` (4×4 transposta para `dp4`) — malhas com skinning (`2WS`/`3WS`/`4WS`) |
| `c12..c71` | Paleta de ossos: até `20` matrizes afins `3×4` (3 regs/osso, indexadas por `a0.x = bone_idx * 3`) |
| `c74` | Multiplicador global de cor / fade (`vec4`, padrão `(1, 1, 1, 1)`) |
| `c75` | Vetor de constantes `(0.0, 0.5, 1.0, ...)` — `c75.y = 0.5`, `c75.z = 1.0` |
| `c76` | Vetor `(1.0, 1.0, 1.0, 1.0)` — clamp superior e componente homogêneo `w = 1.0` |
| `c78` | Cor difusa do material (`HgMaterial::color0`, RGBA) |
| `c80` | Cor da luz ambiente (`rgb`) |
| `c81` | Cor difusa da luz principal (`rgb`) |
| `c82` | Luz em espaço de objeto: `vec4(0.5 * L_obj, 0.5)` (`A1D1`) ou `lightPos_obj` (`A1P1`) |
| `c83` | Luz em espaço de mundo (skinning): `vec4(0.5 * L_world, 0.5)` (`A1D`) ou `lightPos_world` (`A1P1`) |
| `c84` | Posição da luz pontual em espaço de mundo para `DYA1P1` |
| `c91..c92` | Matriz 2D de transformação de UV (`oT0.x = dot(uv, c91)`, `oT0.y = dot(uv, c92)`) |

### Atributos de Vértice (`v0..v4`, declarações D3D8 em `0x005149F4`)

| Modo | `v0` | `v1` | `v2` | `v3` | `v4` |
| --- | --- | --- | --- | --- | --- |
| `Constant` | `float3 pos` | `float2 uv0` | — | — | — |
| `Lambert` (`A1D1`/`A1P1`/`DY`) | `float3 pos` | `float3 normal` | `float2 uv0` | — | — |
| `LambertVC` (`0x0813`) | `float3 pos` | `float3 normal` | `float4 color` | `float2 uv0` | — |
| `Lambert{2,3,4}WS` (`0x0CC3`/`0x0DC3`/`0x0FC3`) | `float3 pos` | `float3 normal` | `float2..4 weights` | `float4 bone_idx*3` | `float2 uv0` |

---

## 3. Equação de Iluminação Half-Lambert e Pixel Shader

Todos os shaders `HgLambertShader*` utilizam **Half-Lambert por vértice** (que confere o sombreamento suave característico do estilo anime):

```glsl
// Direcional (A1D1 / A1D): L é direção unitária em direção à fonte de luz
// Pontual   (A1P1):        L = normalize(lightPos - position)
float ndotl_half = 0.5 * dot(normalize(N), L) + 0.5;
vec3 lit = min(uAmbientColor + uLightColor * ndotl_half, vec3(1.0));
// Em LambertVC (shader_type == 5), aplica-se: lit = min(lit * aVertexColor.rgb, vec3(1.0));
vec4 vColor = vec4(lit, 1.0) * uMaterialColor * uGlobalTint;
```

Ambos os pixel shaders (`HgConstantShader.psa` e `HgLambertShader.psa`) executam exatamente:
```asm
ps_1_1
tex t0
mul r0, v0, t0
```
Equivalente GLSL 330 core:
```glsl
fragColor = vColor * texture(uTex0, vUV);
```

---

## 4. Disassembly de Referência dos Shaders Principais

### `HgLambertShaderA1D1.vsa` (`0x0050E050`) e `HgLambertShaderA1P1.vsa` (`0x0050E608`)
```asm
; A1D1 (Directional)                   ; A1P1 (Point)
dp4 oPos.x, v0, c0                     dp4 oPos.x, v0, c0
dp4 oPos.y, v0, c1                     dp4 oPos.y, v0, c1
dp4 oPos.z, v0, c2                     dp4 oPos.z, v0, c2
dp4 oPos.w, v0, c3                     dp4 oPos.w, v0, c3
dp4 r0, v1, c82                        add r1, c82, -v0
mov r0.w, c75.z                        dp3 r1.w, r1, r1
mul r0, r0, c81                        rsq r1.w, r1.w
add r0.xyz, r0.xyz, c80.xyz            mul r1, r1, r1.w
min r0, r0, c76                        mul r1, r1, c75.y
mul r0, r0, c78                        mov r1.w, c75.y
mul oD0, r0, c74                       dp4 r0, v1, r1
dp4 oT0.x, v2, c91                     mov r0.w, c75.z
dp4 oT0.y, v2, c92                     mul r0, r0, c81
                                       add r0.xyz, r0.xyz, c80.xyz
                                       min r0, r0, c76
                                       mul oD0, r0, c78
                                       dp4 oT0.x, v2, c91
                                       dp4 oT0.y, v2, c92
```

### `HgLambertShader2WSA1P1.vsa` (`0x00510138` — análogo para `3WS`/`4WS`)
```asm
; Para cada osso k em {x, y[, z[, w]]}:
mov a0.x, v3.x
dp4 r1.x, c[a0.x+12], v0   ; pos_world += weight[k] * (BoneMat[k] * v0)
dp4 r1.y, c[a0.x+13], v0
dp4 r1.z, c[a0.x+14], v0
dp3 r3.x, c[a0.x+12], v1   ; norm_world += weight[k] * (mat3(BoneMat[k]) * v1)
dp3 r3.y, c[a0.x+13], v1
dp3 r3.z, c[a0.x+14], v1
mul r1.xyz, r1.xyz, v2.x   ; (nos ossos seguintes usa mad)
mul r3.xyz, r3.xyz, v2.x
...
; Iluminação Half-Lambert em espaço de mundo (c83) + projeção via c8..c11 (ViewProj)
```

### `HgLambertShaderVCA1D.vsa` (`0x00513C58`)
Idêntico a `A1D1`, inserindo `mul r0, r0, v2` (cor por vértice `COLOR_0`) entre `add r0.xyz, r0.xyz, c80.xyz` e `min r0, r0, c76`, e passando `mov oT0.xy, v3`.

---

## 5. Convenção Matemática Confirmada (`OSAKA.hgm`, 57 ossos)

Validado diretamente sobre todas as 57 juntas de `model04/OSAKA.hgm` com erro máximo `0,000025` em `InvBind * World_bind == I`:

1. **Vetor-linha Direct3D (`row-vector`):** `v_out = v_in * M_local * M_parent`, translação na linha 3 (`m[3][0..2]`).
2. **Ordem de composição local:**
   $$M_{\text{local}} = S \cdot R_x(+r_x) \cdot R_y(+r_y) \cdot R_z(+r_z) \cdot T$$
   com matrizes de rotação Direct3D Left-Handed (eixo positivo horário visto da origem):
   - $R_x(\theta)$: linhas `(1,0,0), (0,c,s), (0,-s,c)`
   - $R_y(\theta)$: linhas `(c,0,-s), (0,1,0), (s,0,c)`
   - $R_z(\theta)$: linhas `(c,s,0), (-s,c,0), (0,0,1)`
3. **Hierarquia:** `World[child] = Local[child] * World[parent]`.
4. **Paleta de Skinning:** `BoneMatrix[i] = InvBind[i] * World[joint_i]`.
5. **Upload para OpenGL 3.3 Core:** como o armazenamento row-major de `M` (row-vector) coincide byte-a-byte com o armazenamento column-major de `M^T` (column-vector), o upload com `glUniformMatrix4fv(..., GL_FALSE, &M.m[0][0])` faz `M_gl * vec4(v, 1.0)` produzir exatamente o mesmo vetor sem transposição extra.
6. **Culling (`0x00473490`):** `double_sided == false` → `D3DCULL_CW` (`glFrontFace(GL_CCW)` + `glCullFace(GL_BACK)`); `double_sided == true` → `glDisable(GL_CULL_FACE)`.
7. **Escala da Osaka, Sombra (`maruKage`) e Depth Write:**
   - Em `FUN_0042d8c0` (`0x0042E5B7`), o jogo escala o nó `osakaRoot` por **`16.66f`** (`0x418547AE`, inverso da escala `0.06` dos acessórios), levando a malha da Osaka (`0..9,09`) para `~151,4` unidades (compatível com `room.hgm` e `maruKage`).
   - Em `Osaka_Update` (`0x00445630`, linha `0x00445749`), o disco de sombra `maruKage` acompanha `(koshi.x, 1.0f, koshi.z)` — **`1,0` unidade acima do chão** (`0x3F800000`).
   - Em `Hg_RenderQueue_Flush` (`0x004715F0`), o passe opaco usa `D3DRS_ZWRITEENABLE = TRUE` e o passe transparente usa **`D3DRS_ZWRITEENABLE = FALSE`** (`glDepthMask(GL_FALSE)` + `glPolygonOffset` negativo no OpenGL). A câmera principal original (`0x0050D29C`) usa `z_near = 100.0f`, `z_far = 10000.0f`.

---

## 6. Símbolos Renomeados no Ghidra (Fase 3)

| VA | Nome no Ghidra | Papel |
| --- | --- | --- |
| `0x00469DB0` | `Hg_MaterialConstant_Ctor` | Construtor de material `shader_type = 0` (`HgConstantShader`) |
| `0x00469ED0` | `Hg_MaterialLambert_Ctor` | Construtor de material `shader_type = 1` (`HgLambertShader`) |
| `0x0046A020` | `Hg_MaterialLambert2WS_Ctor` | Construtor de material `shader_type = 2` (2-weight skinning) |
| `0x0046A560` | `Hg_MaterialLambert3WS_Ctor` | Construtor de material `shader_type = 3` (3-weight skinning) |
| `0x0046ABF0` | `Hg_MaterialLambert4WS_Ctor` | Construtor de material `shader_type = 4` (4-weight skinning) |
| `0x0046B130` | `Hg_MaterialLambertVC_Ctor` | Construtor de material `shader_type = 5` (vertex color) |
| `0x0046CEA0` | `Hg_MaterialLambertDY2WS_Ctor` | Construtor de material `shader_type = 6` (cloth dynamics 2WS) |
| `0x0046E750` | `Hg_MaterialLambertDY3WS_Ctor` | Construtor de material `shader_type = 7` (cloth dynamics 3WS) |
| `0x0046B280` | `Hg_MaterialLambertDY4WS_Ctor` | Construtor de material `shader_type = 8` (cloth dynamics 4WS) |

---

## 7. Polimento Planejado (Fase 8): Anti-Aliasing (MSAA 4x)

- O executável original D3D8 não ativa MSAA por padrão em todos os modos de janela (`D3DMULTISAMPLE_NONE`), produzindo serrilhado visível nas silhuetas 3D de `osaka.hgm` e `room.hgm`.
- Na etapa de polimento (Fase 8), habilitar **MSAA 4x** na criação do contexto SDL2/OpenGL (`SDL_GL_MULTISAMPLEBUFFERS = 1`, `SDL_GL_MULTISAMPLESAMPLES = 4`, `glEnable(GL_MULTISAMPLE)`) com **fallback gracioso** (tentar 4x → 2x → 0x caso `SDL_CreateWindow` ou `SDL_GL_CreateContext` falhe em GPUs/compositors sem suporte).
