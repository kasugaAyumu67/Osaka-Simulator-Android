# 08 — Dinâmica de Tecido (`Hirahira`), Câmera, Raycast/Picking, Fontes e UI 3D

Especificação técnica dos sistemas intermediários da engine `Hg` de `tsu_han.exe` (`ImageBase = 0x00400000`) e sua reconstrução modular em `src/engine/` e `src/ui/`.

---

## 1. Dinâmica de Tecido (`Hirahira`, `DYNAMICSCLOTH*`)

O sistema de simulação de saia/vestido dinâmico (`model04/DYNAMICSCLOTHPINK.hgm` e `model04/DYNAMICSCLOTHBLUE.hgm`, cada um com 450 vértices, 698 triângulos e 717 restrições de mola no Chunk 1 com `shader_type = 6..8`) usa **integração Verlet + relaxamento de restrições de distância (Jakobsen)** combinada com skinning híbrido via osso sentinela `"DynamicsBone"`.

### 1.1 Funções e Constantes Reversas no Ghidra

| VA | Nome no Ghidra | Papel confirmado |
| --- | --- | --- |
| `0x00473DE0` | `Hg_ClothSim_Ctor` | Inicializa `gravity = (0, -0.8166667, 0)` (`0xBF511111`), `mass_divisor = 5` (`1 / 5 = 0.2`), `damping = 0` (configurável em runtime). |
| `0x00473F00` | `Hg_ClothSim_AllocSprings` | Aloca array de molas (16 bytes cada: `int32 a, int32 b, float half_stiffness, float rest_len`). |
| `0x00473F80` | `Hg_ClothSim_AddSpring` | Calcula `rest_len = ||pos[a] - pos[b]||` na pose inicial e armazena `half_stiffness = stiffness * 0.5f`. |
| `0x004741A0` | `Hg_ClothSim_StepVerlet` | Executa 1 passo Verlet em todas as partículas seguido de 1 passagem de relaxamento em todas as molas. |
| `0x00474600` | `Hg_ClothSim_WeldSeamSprings` | Costura vértices duplicados em bordas de UV (`rest_len <= eps` → `pos[a] = pos[b]`). |
| `0x0046B7C0` | `Hg_ClothMaterial_Update` | Calcula posições/normais skinned por 4 ossos, consulta o peso em `DynamicsBone` (`+0x8C`), mescla partículas simuladas com a pose skinned e atualiza o buffer de vértices dinâmico. |

### 1.2 Equações Exatas (`Hg_ClothSim_StepVerlet`, VA `0x004741A0`)
Para cada partícula $i$:
$$\mathbf{v}_i = (\mathbf{p}_i - \mathbf{p}_i^{\text{prev}}) \cdot \text{damping}, \qquad \mathbf{p}_i^{\text{prev}} \leftarrow \mathbf{p}_i, \qquad \mathbf{p}_i \leftarrow \mathbf{p}_i + \mathbf{v}_i + \frac{\mathbf{g}}{m}$$
Para cada mola $(a, b, k_{\text{half}}, L_0)$ com distância atual $d = \|\mathbf{p}_a - \mathbf{p}_b\| > 0$:
$$c = \frac{L_0 - d}{d} \cdot k_{\text{half}}, \qquad \mathbf{p}_a \leftarrow \mathbf{p}_a + (\mathbf{p}_a - \mathbf{p}_b)\,c, \qquad \mathbf{p}_b \leftarrow \mathbf{p}_b - (\mathbf{p}_a - \mathbf{p}_b)\,c$$
Em seguida `Hg_ClothSim_WeldSeamSprings` (`0x00474600`) iguala vértices de costura (`L_0 <= eps`), e vértices com peso `0` em `DynamicsBone` permanecem **ancorados (pinned)** à pose skinned da personagem. Quando `HirahiraMode == 0`, o solver é desligado e o tecido acompanha rigidamente o skinning padrão.

---

## 2. Sistema de Câmera (Manual vs. Auto e Limites)

A câmera principal (`Hg_SceneManager_Ctor` `0x00452D30`, `Camera_Ctor` `0x0040CEA0`, subobjeto em `0x00409AE0`) modela uma câmera fixa no canto do quarto olhando para um alvo móvel `(tx, ty, tz)` com zoom óptico (variação de FOV).

### 2.1 Geometria e Equação de Altura/FOV (`Camera_SetLookAtAndZoom`, VA `0x00409D60`)
- **Posição XZ fixa do olho:** `eye.x = 950.0` (`0x446D8000`), `eye.z = 850.0` (`0x44548000`).
- **Altura dinâmica do olho (`eye.y`):**
  ```cpp
  float horiz = std::max(500.0f, std::hypot(target.x - 950.0f, target.z - 850.0f));
  float eye_y = 650000.0f / horiz - 50.0f; // 0x491EB100 / horiz + 0xC2480000
  ```
- **Zoom óptico (FOV vertical):** `fov_y = zoom * 0.00026179939f` (`0x3989421D` ≈ $\pi / 12000$ rad/unid). Com `zoom = 1200.0` (default) → `18.0°`; com `zoom = 1719.86` (valor salvo em `tsu_han.dat`) → `25.8°`.
- **Planos de recorte:** `near = 100.0f`, `far = 10000.0f` (`DAT_0050D29C` / `DAT_0050D2A0`).

### 2.2 Limites da Câmera (`CameraLimiter_Ctor` `0x0040A200`, `CameraLimiter_ClampTarget` `0x0040A2A0`)
| Parâmetro | Mínimo (hex / float) | Máximo (hex / float) |
| --- | --- | --- |
| `target.x` | `0xC3FA0000` (`-500.0`) | `0x43E10000` (`+450.0`) |
| `target.y` | `0xC2C80000` (`-100.0`) | `0x43960000` (`+300.0`) |
| `target.z` | `0xC3480000` (`-200.0`) | `0x43AF0000` (`+350.0`) |
| `zoom` | `0x44480000` (`800.0`) | `0x4528C000` (`2700.0`) |

### 2.3 Modos de Operação (`CameraMode`)
- **Manual (`CameraMode = 0`, `CameraManual_Update` `0x0040CBC0`):** arraste do mouse desloca `target` / gira visão em torno da câmera; roda do mouse (ou arraste com modificador) ajusta `zoom`, sempre respeitando `CameraLimiter`.
- **Auto (`CameraMode = 1`, `FUN_0040A370`):** rastreia suavemente a posição mundial de `koshi` (pelve da Osaka) e enquadra a personagem com amortecimento exponencial sem saltos, respeitando os mesmos limites do `CameraLimiter`.

---

## 3. Raycast / Picking 3D e UI 2D/3D

- **Raycast 3D (`src/engine/raycast.{h,cpp}`):** desprojeta coordenadas de pixel `(mouse_x, mouse_y)` através de `inv(View * Proj)` para gerar um raio `(origin, dir)` no espaço do mundo Left-Handed, com testes exatos de interseção **Raio–Esfera** (para `bound_center`/`bound_radius` das geometrias `.hgm`) e **Raio–AABB** / **Raio–Triângulo (Möller–Trumbore)** para clique na Osaka e nos objetos do quarto.
- **Picking 2D de UI (`ConfigMenu_ScreenToUi` `0x0042A8E0`, `ConfigMenu_HitTestPanel` `0x0042B820`):** centraliza `(mouse_x, mouse_y)` em relação ao centro da janela `(w * 0.5, h * 0.5)` e divide pela escala de UI para testar retângulos AABB `[x0, y0, x1, y1]`.

---

## 4. Fonte Bitmap (`fontTable.TGA`, `Hg_BitmapFont_Ctor` VA `0x00475440`)

- Carrega `texture00/FONTTABLE.tga` (`256 × 256`, 24-bit RGB, grade **16 × 16** de células **16 × 16 px**).
- Renderiza texto em projeção ortográfica (`640 × 480`, `z = 0.1..1000`, `eye = (0,0,10)`) gerando 2 triângulos (6 vértices com `pos` + `uv`) por caractere em um batch único com `HgConstantShader` (`shader_type = 0`).
- Em `src/ui/bitmap_font.{h,cpp}`: gera malhas de quads UV mapeando ASCII `0x20..0x7E` na grade `16×16` de `fontTable.TGA` (com suporte a escala, quebra de linha `\n`, alinhamento e cor tint), testável tanto em CPU (headless) quanto via OpenGL 3.3 Core.

---

## 5. Elementos de UI 3D (`configMenu.hgm`, `screenSaver.hgm`, `moneyDial.hgm`, `TVAnimateTexture.hgm`)

### 5.1 `ConfigMenu` (`model02/CONFIGMENU.hgm`, `ConfigMenu_Update` VA `0x0042A950`)
- 47 sub-malhas usando `texture03/CONFIG.tga`, exibindo 7 grupos de rádio + 3 botões de ação + 2 diálogos de confirmação:
  - `WindowConfig` (`0..2`), `WindowMode` (`0..2`), `FixMode` (`0..1`), `TopmostMode` (`0..1`), `CameraMode` (`0..1`), `HirahiraMode` (`0..1`), `SoundMode` (`0..1`), `Exit` (com confirmação Sim/Não), `ClearData` (com confirmação Sim/Não → `ClearMode=1`) e `Close`.
  - Dispara os sons `"open"`, `"kettei"` e `"cancel"` via `SoundManager`.
  - Exibe saldo em ienes (limitado a `100.000.000`) e porcentagem de coleção de itens desbloqueados.

### 5.2 `ScreenSaver`, `MoneyDial` e `TVAnimateTexture`
- **`ScreenSaver`** (`model02/SCREENSAVER.hgm` + `animation02/SCREENSAVER.hga`): modelo de texto/banner animado que entra em cena após período de inatividade (`sc_mozi.tga`).
- **`MoneyDial`** (`model01/MONEYDIAL.hgm`, `dialNumbers.tga`): mostrador numérico de dígitos de saldo para a loja `TSU_HANTV`.
- **`TVAnimateTexture`** (`model01/TVANIMATETEXTURE.hgm` + `animation01/TVANIMATETEXTURE.hga`): 4 planos animados (`shopping_table`, `shopping_arrowA`, `shopping_bubble`, `shopping_arrowB`) para a tela da TV.
