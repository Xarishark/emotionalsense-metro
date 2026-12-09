# Mapa de endereços de gameplay — DJMAX Portable Clazziquai Edition (`ce_kr`)

> **Aviso legal e de escopo:** todos os endereços, deslocamentos e métricas abaixo são **específicos do disco `ULKS-46190` (`DISC_VERSION 1.04`, FW `4.05`, base de módulo `0x00000000`)** e devem ser reconfirmados para qualquer outra edição ou revisão (Black Square, versões JP/US, etc.). Nenhum byte proprietário, chave, tabela de desbloqueio ou código do jogo está incluído neste documento.

## Método de mapeamento e confirmação

O levantamento seguiu o fluxo validado na série (sem depender de endereços fixos de heap):

1. **Ponteiro global estável:** localizar em `.data`/`.bss` o ponteiro da máquina de cenas (`0x00134240`) e os IDs de cena (`0x00134248` / `0x0013424C`).
2. **Diff de RAM entre estados:** dumps do objeto de cena ativo (`*0x00134240`) e da `.bss` durante rotas roteirizadas em `EMOTIONALSENSE_METRO_CLOCK=virtual` (`--renderer null`, fora do repositório em `~/.cache/metro-study/ce_kr_r6/`).
3. **Watch de escrita (`EMOTIONALSENSE_METRO_WATCH_W`):** capturar o endereço de retorno e a pilha de chamadas das escritas reais em velocidade e estado durante gameplay.
4. **Confirmação em runtime (poll por caminho de ponteiros):** validar cada endereço/deslocamento observando transições ao vivo em rotas roteirizadas (boot → título → seleção → gameplay → pausa → retorno; mudanças de velocidade com `L`/`R`; acertos/erros de notas com `MAX 100%`/`90%`/`BREAK`; enchimento e ativação do Fever; medição de CPU da cifra `.TPA`/`.TPK`).

---

## 1. Máquina de cenas, modo de jogo e pausa

### Globais estáveis (`.data`/`.bss`)

| Símbolo (`ce_kr.h`) | Endereço | Tipo | Papel confirmado em runtime |
|---|---|---|---|
| `METRO_APP_PTR` | `0x00134240` | `ptr` | Ponteiro para o objeto da cena ativa (`*cur_state`). Muda a cada cena. |
| `METRO_SCENE_PREV_WORD` | `0x00134248` | `u32` | ID da cena anterior (`0x1E` antes da inicialização). |
| `METRO_SCENE_WORD` | `0x0013424C` | `u32` | ID da cena atual (`0x1E` antes da inicialização). |
| `METRO_SCENE_TABLE` | `0x00134254` | `ptr[30]` | Tabela de ponteiros de cenas indexada pelo ID (`0..29`). |
| `METRO_GAME_STATE_BASE` | `0x0019D060` | `struct` | Estado global de sessão de gameplay. |
| `METRO_GAME_MODE_BYTE` | `0x0019D065` | `u8` | Modo de jogo ativo (`0` = 2B Intro, `1` = 4B, `12` = Club Tour). |
| `METRO_STAGE_INDEX_BYTE` | `0x0019D06A` | `u8` | Índice do estágio atual (usado para indexar `METRO_STAGE_RESULT_BASE`). |
| `METRO_MAX_FEVER_BYTE` | `0x0019D074` | `u8` | Nível máximo de Fever alcançado no estágio. |
| `METRO_OPT_BASE` | `0x0019D0A0` | `struct` | Estrutura global de opções/perfil. |

### IDs de cena confirmados em runtime (`METRO_SCENE_WORD`)

| ID (hex / dec) | Cena | Evidência em runtime |
|---|---|---|
| `0x00` (0) | Boot / Logo inicial | `vb=1` no boot |
| `0x01` (1) | Abertura / transição | `vb=146` no boot sem skip |
| `0x02` (2) | Vídeo de abertura (`1.pmf`) | `vb=177` no boot sem skip |
| `0x1D` (29) | Checagem / carregamento de perfil | `vb=783` no boot sem skip |
| `0x03` (3) | Título (carrossel de modos) | `vb=132` (com skip) / `vb=790` (sem skip) |
| `0x0C` (12) | `FreeSelectMusic` / Seleção de música Arcade | `vb=514` após selecionar Arcade |
| `0x0D` (13) | Network / AdHoc | `vb=477` após dois `RIGHT` no título |
| `0x10` (16) | Club Tour (mapa/menu) | `vb=385` após confirmar Club Tour no título |
| `0x19` (25) | `MainGame` (gameplay ativo) | `vb=625` (Arcade) / `vb=643` (Club Tour) |

### Indicador de "notas descendo vs pausado"

A pausa é interna à cena `MainGame` (`METRO_SCENE_WORD` permanece `0x19`). O indicador confiável confirmado em runtime é o estado do `ScorePlayer`:

- **Caminho:** `*0x00134240 + 0x30D28` (`u32`, `METRO_MG_OFF_SP_STATE`), válido somente quando `METRO_SCENE_WORD == 0x19`.
- **Valores medidos em runtime (`item1_pause.log`):**
  - `0` = inicializando / parado (antes de começar a música)
  - `1` = **jogando / notas descendo** (`vb=629`)
  - `2` = **pausado** (`vb=1222`, após `START` em `vb=1220`)
  - `1` = **retomado** (`vb=1295`, após `CIRCLE` em RESUME em `vb=1290`)

### Funções de cena

- `0x00017C1C` (`METRO_ADDR_SCENE_CHANGE`): executa transição de cena e atualiza `0x00134240` / `0x0013424C`.
- `0x0001821C` (`METRO_ADDR_SCENE_REGISTER`): registra os ponteiros de cena em `0x00134254`.

---

## 2. Velocidade (base para Auto Velocity / Respect)

### Endereços e deslocamentos confirmados

- **Índice global de opção:** `0x0019FFB0` (`u8`, `METRO_OPT_SPEED_BYTE` = `0x0019D0A0 + 0x2F10`).
- **BPM base da música:** `*0x00134240 + 0x0000009C` (`f32`, `METRO_MG_OFF_BPM_BASE`). Medido: `120.0000`.
- **BPM atual da música (`ScorePlayer`):** `*0x00134240 + 0x00030D1C` (`f32`, `METRO_MG_OFF_BPM_CUR`). Medido: `120.0000`.
- **Sub-objeto `Panel`:** `*0x00134240 + 0x00030D3C` (`METRO_MG_OFF_PANEL`).
  - `Panel + 0x1A28` (`MainGame + 0x32764`, `f32`): escala base de velocidade (`base_speed_scale`).
  - `Panel + 0x1A30` (`MainGame + 0x3276C`, `f32[11]`): velocidade **atual** por pista (`cur_speed[lane]`). Converge suavemente para `tgt_speed` a cada quadro (exponencialmente até o snap final).
  - `Panel + 0x1A5C` (`MainGame + 0x32798`, `f32[11]`): velocidade **alvo** por pista (`tgt_speed[lane]`).
  - `Panel + 0x1A88` (`MainGame + 0x327C4`, `u32`): índice de velocidade ativo no painel (`0..10`).
  - `Panel + 0x1B38` (`MainGame + 0x32874`, `u8`): cópia `u8` do índice de velocidade.

### Mapeamento índice → multiplicador (`0x00052128`, jump table `0x00121F00`)

`Panel::SetSpeed` (`0x00052128`) multiplica `base_speed_scale` pelo fator do índice (`0..10`) e grava em `tgt_speed[lane]`:

| Índice | Multiplicador |
|---|---|
| `0` | `1.0x` |
| `1` | `1.5x` |
| `2` | `2.0x` |
| `3` | `2.5x` |
| `4` | `3.0x` |
| `5` | `3.5x` |
| `6` | `4.0x` |
| `7` | `5.0x` |
| `8` | `6.0x` |
| `9` | `7.0x` |
| `10` (`0xA`) | `0.5x` |

### Funções de velocidade confirmadas (via `WATCH_W`)

- `0x00052074` (`METRO_ADDR_SPEED_UP`, botão `R`): incrementa índice (`10 → 0 → 1 → ... → 9`), chama `0x00052128` e grava `0x0019FFB0`.
- `0x00051FE8` (`METRO_ADDR_SPEED_DOWN`, botão `L`): decrementa índice (`1 → 0 → 10`, senão `idx - 1`), chama `0x00052128` e grava `0x0019FFB0`.
- `0x00052100` (`METRO_ADDR_PANEL_GET_SPD_IDX`): lê `Panel + 0x1A88`.
- `0x00052108` (`METRO_ADDR_PANEL_SET_SPD_IDX`): grava `Panel + 0x1A88` e aplica via `0x0005226C` → `0x00052128`.
- `0x00052128` (`METRO_ADDR_PANEL_SET_SPEED`): conversão índice → `tgt_speed` (switch de 11 casos).

**Evidência em runtime (`item2_poll.log`):** pressionando `R` (`vb=780`, `vb=860`) e `L` (`vb=940`) em gameplay, `opt_spd` (`0x0019FFB0`) e `panel_idx` (`+0x327C4`) transitaram `1 → 2 → 3 → 2`, `tgt0` (`+0x32798`) transitou `1.5000 → 2.0000 → 2.5000 → 2.0000`, e `cur0` (`+0x3276C`) convergiu suavemente até cada alvo (`2.4902 → 2.5000`, `2.0098 → 2.0000`).

---

## 3. Fever (base para Auto Fever / Respect)

### Sub-objeto `Fever` (`*0x00134240 + 0x00034824`)

| Offset em `Fever` | Offset em `MainGame` | Tipo | Papel confirmado |
|---|---|---|---|
| `+0x014` (`20`) | `+0x34838` | `u8` | `active`: `1` enquanto Fever está ativo. |
| `+0x015` (`21`) | `+0x34839` | `u8` | `ready`: `1` quando o medidor está cheio esperando ativação. |
| `+0x016` (`22`) | `+0x3483A` | `u8` | Flag de controle de aceleração (`0` permite acelerar em nível ≥ 3). |
| `+0x017` (`23`) | `+0x3483B` | `u8` | `speed_boosted`: `1` quando o Fever acelerou a pista (+1 passo). |
| `+0x028` (`40`) | `+0x3484C` | `u16` | `gauge_cur`: pontos acumulados do medidor de Fever. |
| `+0x02C` (`44`) | `+0x34850` | `u16` | `gauge_max`: meta de pontos para encher o nível atual (`50` inicial, `120` no x2→x3). |
| `+0x034` (`52`) | `+0x34858` | `u8` | `saved_speed_idx`: índice de velocidade salvo antes da aceleração por Fever. |
| `+0x040` (`64`) | `+0x34864` | `u8` | `level`: `0` = inativo, `1` = x2, `2` = x3, `3` = x4, `4` = x5. |
| `+0x041` (`65`) | `+0x34865` | `u8` | `level_acc`: nível acumulado (máximo salvo em `0x0019D074`). |
| `+0x042` (`66`) | `+0x34866` | `u8` | `multiplier`: multiplicador inicial `1` (sobe com o nível de Fever). |
| `+0x165` (`357`) | `+0x34989` | `u8` | `disabled`: `1` quando Fever está desabilitado no modo/equipamento (ex.: 2B Intro). |
| `+0x166` (`358`) | `+0x3498A` | `u8` | `auto`: `1` habilita o **Auto Fever nativo** (`0x0004C89C`). |
| `+0x167` (`359`) | `+0x3498B` | `u8` | `type2_hold`: `1` para Fever Type 2 (segurar botão para carregar `0x16C`). |
| `+0x16C` (`364`) | `+0x34990` | `f32` | `charge_f32`: carga `0.0..1.0` do Fever Type 2 (limiares `0.70`, `0.85`, `0.95`, `1.00`). |

### Aceleração da pista em níveis altos de Fever no CE-KR

**Confirmado: SIM, o CE-KR acelera a velocidade da pista em +1 passo de índice em níveis altos de Fever**, da mesma forma que o Portable 3:

- No Fever Type 1 (`0x0004D264`): ao atingir `level >= 3` (**x4 / x5**), quando `Fever + 0x16 == 0`, o jogo grava `Fever + 0x17 = 1`, salva `Fever + 0x34 = Panel::GetSpeedIndex()`, e chama `Panel::SetSpeedIndex(idx + 1)` (se `idx + 1 < 9`).
- No Fever Type 2 (`0x0004CF8C`): ao atingir carga máxima (`>= 0.95..1.00`, `level = 4`), também marca `Fever + 0x17 = 1` e chama `Panel::SetSpeedIndex(idx + 1)` (se `idx + 1 < 9`).
- Ao encerrar (`0x0004CBB4`) ou quebrar (`0x0004D99C`) o Fever, se `Fever + 0x17 != 0`, o jogo restaura `Panel::SetSpeedIndex(Fever + 0x34)`.
- Para o modo **Respect** (Rodada 7), impedir a aceleração do Fever pode ser feito interceptando/desativando essas chamadas de `0x00052108` vindas de `0x0004D264` / `0x0004CF8C` (e o Auto Fever pode habilitar `Fever + 0x166 = 1` ou disparar `0x0004BAA8` quando `ready == 1`, mantendo `MISSION` sempre original).

### Evidência em runtime

- Com `disabled = 0` (`vb=800`), ao acertar notas até `gauge_cur == 50` (`gauge_max == 50`), `ready` (`+0x34839`) transitou `0 → 1` em `vb=3157`.
- Com `disabled = 0` e `auto = 1` (`vb=1001`), ao completar `gauge_cur == 50`, o Auto Fever nativo disparou em `vb=3224`: `active: 0 → 1`, `level: 0 → 1` (x2), `level_acc: 0 → 1`, `gauge_max: 50 → 120`.

---

## 4. Julgamentos, pontuação e avaliação de cifra `.TPA`/`.TPK`

### Sub-objeto `Judge` (`*0x00134240 + 0x000343AC`)

| Offset em `Judge` | Offset em `MainGame` | Tipo | Papel confirmado em runtime |
|---|---|---|---|
| `+0x10C` (`268`) | `+0x344B8` | `u32` | `max_combo` (`Judge::GetMaxCombo`, `0x0004FEC4`). |
| `+0x110` (`272`) | `+0x344BC` | `u32` | `combo` atual (`Judge::GetCombo`, `0x0004FEBC`; zera no `BREAK`). |
| `+0x11C` (`284`) | `+0x344C8` | `u32` | `score` atual (`Judge::GetScore` `0x0004E868`, `Judge::AddScore` `0x0004E870`). |
| `+0x128` (`296`) | `+0x344D4` | `u32[14]` | Contadores de julgamento (`Judge::GetJudgeCount`, `0x0004E880`). |

Mapeamento dos buckets `Judge + 0x128 + idx * 4` (pesos confirmados em `Judge::CalcResult`, `0x00050890`):

| `idx` | Offset em `Judge` | Offset em `MainGame` | Julgamento | Peso na precisão |
|---|---|---|---|---|
| `1` | `+0x12C` | `+0x344D8` | `BREAK` | `0` |
| `2` | `+0x130` | `+0x344DC` | `MAX 1%` | `1` |
| `3..11` | `+0x134..+0x154` | `+0x344E0..+0x34500` | `MAX 10%..90%` | `10..90` (passo 10) |
| `12` | `+0x158` | `+0x34504` | `MAX 100%` | `100` |

**Evidência em runtime (`item34_play.log`):** com inputs reais em gameplay (`vb=923..2632`), observou-se `score`: `0 → 20 → 72 → ... → 1144`, `combo`: `0 → 1 → ... → 17 → 0` (em `vb=1774`, simultâneo a `BREAK: 0 → 1`), `max_combo` retido em `17`, `MAX 100%`: `0 → 4`, `MAX 90%`: `0 → 3`, `BREAK`: `0 → 9`.

### Estrutura global de resultado e exibição de score

- **Array de resultado por estágio:** `0x001A1110 + stage * 100` (`METRO_STAGE_RESULT_BASE`, preenchido por `0x00041B20` / `0x00041D40` via `Judge::CalcResult` `0x00050890`):
  - `+0x04`: `MAX 100%` (`u32`)
  - `+0x08`: `BREAK` (`u32`)
  - `+0x0C`: `max_combo` (`u32`)
  - `+0x10`: `accuracy` (`f32`, `0.0..100.0`)
  - `+0x14`: `score` (`u32`)
  - `+0x28..+0x58`: cópia de `judge_counts[0..12]` (`u32[13]`)
  - `+0x5C`: `total_notes` (`u32`)
  - `+0x60`: `max_fever` (`u8`)
- **Exibição na tela de resultado:** `0x00063ED4` (`METRO_ADDR_RESULT_RENDER`) chama `0x00062B9C` (`METRO_ADDR_RESULT_DRAW_NUM`) para desenhar `MAX 100%`, `BREAK`, `MAX COMBO`, `ACCURACY` e `SCORE` (faixa de sprites `0x46..0x4C` = **7 dígitos**, comportando `1.000.000` para pontuação Respect).
- **Exibição na seleção de música:** `0x000BA280` (`METRO_ADDR_PROFILE_GET_SCORE`) consulta o recorde salvo (chamado em `FreeSelectMusic` e `Result`).

### Avaliação objetiva de custo de cifra `.TPA`/`.TPK` (Rijndael)

O leitor de arquivos `.TPA`/`.TPK` (`0x000DFDC4`, `0x000E02D0`, `0x000E0734`) chama `0x000E3464` (key schedule) e `0x000E31B0` (decrypt buffer, Rijndael). Medição de tempo real de CPU com wrappers `--wrap` em `EMOTIONALSENSE_METRO_CLOCK=virtual` (`--renderer null --fps 0`, Linux x86_64):

| Trecho medido | Chamadas `0x000E3464` | Tempo key setup | Chamadas `0x000E31B0` | Tempo decrypt | Tempo total do trecho | Parcela Rijndael |
|---|---|---|---|---|---|---|
| Boot → Título (`200` vblanks) | `6` | `0,017 ms` | `6` | `107,606 ms` | `230 ms` | **~46,8%** |
| Boot → Seleção (`550` vblanks) | `10` | `0,026 ms` | `10` | `154,893 ms` | `480 ms` | **~32,3%** |
| Seleção → Gameplay (`550..700` vblanks) | `+0` | `+0,000 ms` | `+0` | `+0,000 ms` | `+90 ms` | **0%** |

**Conclusão:** no PC (x86_64), o custo total de Rijndael até entrar em gameplay é de apenas **~155 ms** (média de ~15,5 ms por chamada, com 0 chamadas durante o carregamento da música em si), portanto **não há gargalo perceptível nem necessidade de wrap nativo para PC na Rodada 7**. Como representa ~47% do tempo de boot em CPU guest recompilada, um wrap nativo de `0x000E31B0` pode valer a pena como otimização opcional de boot na futura porta Android (aparelhos ARM modestos).
