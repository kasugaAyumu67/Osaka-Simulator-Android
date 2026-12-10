# 09 — Lógica de Jogo, Máquina de Estados, `TSU_HANTV`, Inventário e Encerramento

Especificação técnica da lógica principal de gameplay de `tsu_han.exe` (`ImageBase = 0x00400000`) e sua arquitetura modular em `src/game/`.

---

## 1. Orquestração do Frame (`App_System_FrameTick`, VA `0x00459880`)

A cada frame o loop principal executa na ordem exata:
1. **`Input_PollAll` (`0x00467CF0`):** atualiza buffers de teclado/mouse; verifica saída (`ESC`).
2. **`App_System_HitTestCursor` (`0x00459BF0`):** classifica o cursor em:
   - `0` = menu aberto ou câmera bloqueada
   - `1` = borda externa da janela *Clipper* (arraste)
   - `2` = controle de câmera manual
   - `3` = botão de compra do `TSU_HANTV` (`Osaka_HitTestTsuHanTV` `0x0044DDC0` → `TsuHanTV_HitTestBuyButton` `0x00426860`)
3. **Prioridade de estados modais:**
   - **Se `Ending` ativo (`+0x230`):** executa `Ending_Update` (`0x0041D150`). Enquanto retorna `1`, pula o update normal da cena; ao retornar `2`, destrói o `Ending` e retorna à sala.
   - **Senão, se `ConfigMenu` aberto (`+0x22C`):** executa `ConfigMenu_Update` (`0x0042A950`) congelando `dt = 0.0` da simulação.
4. **Update da cena:**
   - `Room_UpdateTimeOfDay` (`0x0045B5F0`): controla o ciclo Dia/Tarde/Noite pelo relógio do sistema (`07:00–11:59` Dia, `12:00–15:59` Tarde, `16:00–17:59` Entardecer, `18:00–06:59` Noite, com crossfade suave na hora anterior à transição).
   - `Osaka_Update` (`0x00445630`): atualiza `TsuHanTV` (`+0xB8`), máquina de estados comportamentais (`Osaka_StateMachine_Tick` `0x00411210`), sombra `maruKage` (`y = 1.0f`) e alvo da câmera (`koshi`). Se retornar `1`, instancia `Ending_Ctor` (`0x0041B4F0`).
   - `ScreenSaver_Update` (`0x00420CB0`): após inatividade (`30.000 ms` = `0x46EA6000`), aciona a animação `screenSaver.hga`.

---

## 2. Máquina de Estados Autônoma da Osaka (`Osaka_StateMachine_Tick`, VA `0x00411210`)

As 180 animações de `animation00.bin` organizam-se em **rotinas compostas de 3 fases (`Enter` → `Loop` → `Exit`)** ou ações curtas (`OneShot`), garantindo transições anatomicamente contínuas sem saltos entre posturas:

```mermaid
stateDiagram-v2
    [*] --> IdleStand
    IdleStand --> RoutineEnter : escolhe rotina disponivel
    RoutineEnter --> RoutineLoop : fim da animacao In
    RoutineLoop --> RoutineLoop : repete ciclos (1..3x)
    RoutineLoop --> RoutineExit : fim dos ciclos
    RoutineExit --> IdleStand : fim da animacao Out
    IdleStand --> TsuHanTVBroadcast : timer de oferta ou clique TV
    TsuHanTVBroadcast --> IdleStand : compra / timeout
    TsuHanTVBroadcast --> EndingSequence : compra item "ending"
    EndingSequence --> IdleStand : fim dos creditos
```

### 2.1 Principais Rotinas e Vínculos de Inventário/Áudio
| Rotina | Item exigido em `tsu_han.dat` | Animação `Enter` | Animação `Loop` | Animação `Exit` | SFX disparados |
| --- | --- | --- | --- | --- | --- |
| **Cadeira (`Chair`)** | `chair` | `OSAKACHAIRDOWN00` | `OSAKACHAIR00` | `OSAKACHAIRUP00` | `chair0`, `chair1` |
| **Cadeira Rodando (`ChairRide`)** | `chair` | `OSAKACHAIRRIDEON00` | `OSAKACHAIRRIDE00` / `01` | `OSAKACHAIRRIDEOFF00` | `chair0`, `chair1` |
| **Kotatsu (`Kotatsu`)** | `kotatsu` | `OSAKAKOTATSUIN00` | `OSAKAKOTATSU00..07` | `OSAKAKOTATSUOUT00` | — |
| **TV (`WatchTV`)** | `tv` | `OSAKATVDOWN00` | `OSAKATV00` | `OSAKATVUP00` | `chime` |
| **Dormir (`Sleep`)** | *(sempre)* | `OSAKASLEEPIN00` | `OSAKASLEEP00..04` | `OSAKASLEEPOUT00` | — |
| **Comer / Sorvete / Leite** | `iceCream` / `milk` | `OSAKAEATDOWN00` | `OSAKAEAT00` | `OSAKAEATUP00` | — |
| **Conga (`Conga`)** | `conga` | `OSAKACONGAON00` | `OSAKACONGA00` | `OSAKACONGAOFF00` | `conga0..3` |
| **Segway (`Segway`)** | `segway` | `OSAKASEGWAYON00` | `OSAKASEGWAY04` / `06` | `OSAKASEGWAYOFF02` | — |
| **Ventilador (`Senpuki`)** | `senpuki` | `OSAKASENPUKION00` | `OSAKASENPUKI00` / `01` | `OSAKASENPUKIOFF00` | — |
| **Geladeira (`Reizouko`)** | `reizouko` | `OSAKAREIZOUKOON00` | `OSAKAREIZOUKO00` | `OSAKAREIZOUKOON01` | — |
| **Sabre de Luz (`LightSaber`)** | `lightSaber` | — | `OSAKALIGHTSABER00..02` | — | `lightSaber` |
| **Teleporte (`Teleporter`)** | `teleporter` | — | `OSAKATELEPORTER00..02` | — | `teleporterIn`, `teleporterOut` |
| **Banho (`Furo`)** | *(sempre)* | — | `OSAKAFURO00` | — | `furo0..3` |
| **Porta (`Door`)** | `door` | — | `OSAKADOOR00` | — | `doorOut`, `doorIn` |
| **Rolar (`Roll`)** | *(sempre)* | — | `OSAKAROLL00` | — | — |
| **Andar / Parada (`Walk` / `Stand`)** | *(sempre)* | — | `OSAKAWALK00` / `OSAKASTAND00` | — | — |

---

## 3. Catálogo dos 85 Itens, Economia e Loja `TSU_HANTV`

### 3.1 Categorias dos 85 Itens de `tsu_han.dat`
Os 85 registros ordenados alfabeticamente em `tsu_han.dat` dividem-se em 4 categorias funcionais:
1. **Roupas (`Outfit`, 22 itens):** `clothDefault`, `clothPink`, `clothPink2`, `clothBlue`, `clothAzmanga`, `clothCheerLeader`, `clothHatan`, `clothTrainingA`, `clothTrainingB`, `clothYamayuri`, `chuchu`, `etona`, `haibane`, `jazi`, `jaziYellow`, `leotard`, `momo`, `pajamaOrange`, `swim`, `swimNoSholder1`, `swimNoSholder2`, `swimSholder1`, `swimSholder2` — aplicam overrides de textura em `osaka_skinBody`, `osaka_skinArm`, `osaka_skinLeg`, `osaka_skinNeck` e habilitam malhas `DYNAMICSCLOTH*` quando aplicável.
2. **Chapéus / Orelhas / Acessórios (`Accessory`, 35 itens):** `akazukinCap`, `alianCap`, `antenaCap`, `aoringoCap`, `asukaMimi`, `chiyoCap`, `chiyoMimi`, `etonaBraceletL/R`, `etonaKubiwa`, `etonaOsage`, `etonaWing`, `greenCap`, `haibaneRing`, `helmetCap`, `henshinBelt`, `kitarouCap`, `kosmosCap`, `kumaMimi`, `kurobuchiMegane`, `maidCap`, `momoMimi`, `mugiwaraCap`, `multiMimi`, `nekoMimi`, `nekoShippo`, `nenekoCap`, `nurseCap`, `osageCap`, `reiMimi`, `ribbonDeFronCap`, `saruMimi`, `saruShippo`, `shampooCap`, `starMegane`, `summerCap`, `usaMimi`, `witchCap` — controlam visibilidade dos sub-nós sob `headAcce` em `OSAKA.hgm`.
3. **Objetos e Brinquedos do Quarto (`RoomItem`, 27 itens):** `bodyBlade`, `bodyVac`, `bodyVibrator`, `chair`, `conga`, `diabolos`, `domohornWinkle`, `door`, `flypanB`, `furin`, `houchou`, `iceCream`, `kotatsu`, `lightSaber`, `milk`, `otama`, `papaMakura`, `punchingBag`, `reizouko`, `segway`, `senpuki`, `teleporter`, `tv` — desbloqueiam rotinas interativas da Osaka.
4. **Item Especial de Encerramento (`Ending`, 1 item):** `ending`.

### 3.2 Seleção de Ofertas e Compra (`Osaka_PickNextShopOffer` `0x004452F0`, `TsuHanTV_StartBroadcast` `0x004257A0`, `TsuHanTV_Update` `0x00425AD0`)
- O saldo em ienes (`money`, salvo em `tsu_han.dat`) acumula passivamente com o tempo de execução (mesada periódica) e com interações.
- **`Osaka_PickNextShopOffer` (`0x004452F0`):**
  - Se restar **apenas 1 item não adquirido** e esse item for **`"ending"`**, seleciona obrigatoriamente `"ending"` e toca a transmissão especial `tsu_hanTVEnding.hga`.
  - Caso contrário, sorteia dentre os itens não adquiridos com `price <= money`, atribuindo **peso 4×** a itens interativos do quarto (`RoomItem`) e **peso 1×** a roupas/acessórios.
- **Fluxo de compra (`TsuHanTV_Update`, `0x00425AD0`):**
  1. Abre transmissão tocando `"tvJingle"` (`Azu_005.wav`), animando `tsu_hanTV.hga` e `TVAnimateTexture.hga`.
  2. Ao clicar em **Comprar** (`TsuHanTV_HitTestBuyButton` `0x00426860`) com saldo suficiente: subtrai `price`, marca `count = 1` no inventário, toca `"tvRegi"` (`register.wav`), anima a rolagem suave do `moneyDial` até o novo saldo e persiste `tsu_han.dat` (fora do diretório somente leitura original, em `--save-dir`).
  3. Se o item comprado for `"ending"`, dispara `EndingSequence`.

---

## 4. Sequência de Encerramento (`Ending_Ctor` `0x0041B4F0`, `Ending_Update` `0x0041D150`)

- Carrega sob demanda `model03/ENDROLL.hgm` + `animation03/ENDROLL.hga`, `model03/SMOKE.hgm` e `sound01/ED_MIX_MASTER.wav` (`Sound_LoadEndingTrack` `0x00458000`).
- Reproduz `ed_mix_master.wav` (`131,50 s`) sincronizado com os créditos rolando em `endRoll.hga`.
- Permite pular/encerrar com `ESC` ou aguardar a conclusão natural da faixa, descarregando `sound01.bin` (`Sound_UnloadEndingTrack` `0x00458120`) e retornando ao loop normal da sala.

---

## 5. Símbolos Renomeados no Ghidra (Fase 7)

| VA | Nome no Ghidra | Papel confirmado |
| --- | --- | --- |
| `0x00411210` | `Osaka_StateMachine_Tick` | Dispatcher de rotinas e fila de ações da Osaka |
| `0x0041B4F0` | `Ending_Ctor` | Construtor da sequência de encerramento (`0xA7C` bytes) |
| `0x0041D150` | `Ending_Update` | Atualização por frame do encerramento (`1` = ativo, `2` = concluído) |
| `0x00420CB0` | `ScreenSaver_Update` | Timer de inatividade (`30 s`) e disparo de `screenSaver.hga` |
| `0x00424660` | `TsuHanTV_LoadAnimations` | Carrega `tsu_hanTV.hga`, `tsu_hanTVEnding.hga` e `TVAnimateTexture.hga` |
| `0x004257A0` | `TsuHanTV_StartBroadcast` | Inicia transmissão de venda, posiciona TV e `moneyDial` |
| `0x00425AD0` | `TsuHanTV_Update` | Loop de compra (`tvJingle` / `tvRegi`), rolagem de saldo e save |
| `0x00426860` | `TsuHanTV_HitTestBuyButton` | Hit-test do botão de compra na tela da TV |
| `0x004452F0` | `Osaka_PickNextShopOffer` | Sorteio ponderado (4× itens, 1× roupas) e gatilho do `"ending"` |
| `0x0044DDC0` | `Osaka_HitTestTsuHanTV` | Encaminha hit-test do cursor ao controlador `TsuHanTV` |
| `0x0045B5F0` | `Room_UpdateTimeOfDay` | Ciclo Dia/Tarde/Entardecer/Noite pelo relógio do sistema |
