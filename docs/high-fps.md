# Alto FPS (`--high-fps`) — CE-KR (ULKS-46190)

O jogo continua rodando a **59,94 Hz** (lógica, áudio, entrada, janelas de julgamento e pontuação intactos). Em telas acima de 60 Hz (75, 90, 120, 144, 240+ Hz) com **Vulkan direct present**, o presenter redesenha o quadro entre dois vblanks extrapolando as notas da pista até a linha de julgamento, sem adicionar latência de entrada.

## Opções
| Opção | Valores | Padrão | CLI do host | Variável de ambiente | Chave `launcher.json` |
|---|---|---|---|---|---|
| Alto FPS | `auto`, `off`, `on`, ou taxa > 60 Hz (`75`, `90`, `120`, `144`, `240`...) | `auto` | `--high-fps` | `EMOTIONALSENSE_METRO_HIGH_FPS` | `high_fps` |

- `auto` (padrão): liga em telas de taxa fixa e desliga em **VRR** (que já segue os quadros do jogo).
- Tela de até `62 Hz` no PC (desde 2026-12-23, `psp_render_high_fps_60`): o presenter ritma como `75 Hz`, e cada quadro mostra as notas onde estarão na hora da tela. Testado pelo usuário numa TV de 60 Hz; no Android não liga.
- `EMOTIONALSENSE_METRO_HIGH_FPS_RATE=<Hz>` (ou passar taxa numérica em `--high-fps 120`) força o ritmo de referência do presenter.
- **VRR** (`--vrr auto|on|off`, `EMOTIONALSENSE_METRO_VRR`, `launcher.json:vrr`, opção no launcher e no menu do jogo, só PC): o `auto` só detecta onde o sistema informa (GNOME/gamescope). No Windows responde "cannot tell" e trata a tela como fixa; com G-Sync/FreeSync, usar `on` (o alto FPS `auto` então fica desligado).
- Requer renderer **Vulkan** com apresentação direta; em `software` ou `present=copy` fica desligado.

## Fórmula e constantes medidas no CE-KR (`game/hfps.c`, `game/editions/ce_kr.h`)
- Callback `motion_cb` registrado em `psp_render_set_hfps_motion`:
  - `active = 1` **apenas** quando `METRO_SCENE_WORD == 0x19` (`MainGame`) e `ScorePlayer` state (`+0x30D28`) `== 1` (nunca em pausa `2`, menus ou tela de resultado).
  - `vy = (bpm_cur / 60.0f) * K * cur_speed / 59.94f` (pixels por vblank em `480×272`), lendo `bpm_cur` (`+0x30D1C`) e `cur_speed` (`Panel + 0x1A30`).
  - `K = 48.0f` (`METRO_LANE_K`, confirmado também no C gerado em `0x00050C08`).
  - `line_y = 199.0f` (`METRO_LANE_LINE_Y`, linha vermelha de julgamento em `y = 196..201`).

Medição em 2 músicas do CE-KR (quadros `480×272` consecutivos, `1.0x` e `2.0x`):
- Música 1 (`Love mode`, `120.0 BPM`) @ `2.0x`: medido `3.2059 px/vb`, previsto `3.2032 px/vb` (erro `0.0027 px/vb`, `K = 48.040`).
- Música 2 (`150.0 BPM`) @ `1.0x`: medido `1.9974 px/vb`, previsto `2.0020 px/vb` (erro `0.0046 px/vb`, `K = 47.890`).

## Como testar no monitor de alto refresh
```bash
emotionalsense-metro --data ~/.local/share/emotionalsense-metro/ce_kr --renderer vulkan --high-fps auto
# ou forçando taxa / log de velocidade:
EMOTIONALSENSE_METRO_PERF=1 EMOTIONALSENSE_METRO_HFPS_LOG=1 emotionalsense-metro ... --high-fps 144
```

## Subpixel na pista e GNOME + VRR (Rodada 13)
- Em `game/host.c`, `psp_set_scene_source_ptr(0, 0, METRO_SCENE_WORD)` + `psp_set_scene_gameplay_id(METRO_SCENE_MAINGAME)` ativam a precisão subpixel (1/16 px em `psprecomp/src/hle/ge.c`) durante `MainGame` (`0x19`) acima de 1x, eliminando arredondamento de ±1 px na base do journal e quedas para `hold`/`repeat` no Alto FPS (75 Hz e 120 Hz com 0% de presents cruas durante notas ativas e avanço monotônico verificado quadro a quadro).
- Em monitores **VRR** no GNOME Mutter (Wayland + NVIDIA) onde a tela cheia a 60 Hz apague vídeo/áudio HDMI/DP por *direct scanout*, use `EMOTIONALSENSE_VRR=off` (ou `--high-fps 75` junto de `EMOTIONALSENSE_VRR=off`) para manter a taxa fixa com Alto FPS ativo, ou `SDL_VIDEODRIVER=x11` / `EMOTIONALSENSE_VSYNC=0` (`MAILBOX`) para diagnóstico.

## Hold notes, borda de UV >1x e fluidez sem notas na pista (Rodadas 14–15)
- **Borda de textura >1x (`psprecomp/src/render_vulkan.c`):** acima de 1x com filtro bilinear, draws com UVs inteiramente dentro de `[0, tex_w/h]` forçam `clamp`, evitando que o feixe vermelho das teclas (`086f1fc0`) envolva a borda inferior para o topo em `--internal-scale 2+`.
- **Corpos de *hold notes* (`psprecomp/src/hfps.c`):** a regra `grow == 1` aceita `u->y1 <= mo->line_y + 18.0f` (`217.0` com `line_y = 199.0`), cobrindo tanto o clamp do P3 (`207.0`) quanto o do CE-KR (`215.5`, logo acima da tampa inferior `215.5..220.0`) e excluindo o feixe das teclas (`y1 = 220.0`) em `vy` alto.
- **Pista vazia no início/entre frases (`psprecomp/src/vk_present_impl.h`):** `g_xj_ready` permanece ativo enquanto `r->mo.active` (`MainGame`, `sp_state == 1`) mesmo quando `r->nmov == 0`, evitando congelamentos de `hold` (`XF_HOLD_VB`) e quedas para `not-ready` no BGA/apresentação durante trechos sem notas.
- **Quadros repetidos pelo guest no início da música (`psprecomp/src/hfps.c`, `psprecomp/src/vk_present_impl.h`):** quando o guest publica um quadro consecutivo com `dy == 0` nas unidades da pista (`moved == 0`, `lane_on`), o `hfps_plan` propaga `lane = 1`, `sy = mo->vy`, `grow` e `capy` apenas para unidades efetivamente estacionárias (`dx == 0, dy == 0`), e `xj_publish` preserva `vb`/`t_pub_us` anteriores, mantendo o avanço monotônico sem recuos nem saltos de `2x`.
- **Dígitos de combo estáveis após *holds* em velocidade alta (`psprecomp/src/hfps.c`):** o *matcher* de pista rejeita unidades que no quadro anterior estavam paradas (`!p->lane && abs(dy) < 0.5`) ou subindo (`dy < -0.5`), impedindo que o *bounce* dos dígitos do combo em `3.0x` (`vy ≈ 5 px/vb`) seja classificado como `lane = 1` nem propagado pelo *carry-forward* quando `moved == 0`.

## Black Square (Round 33)
`METRO_HAS_HFPS_MOTION` is on in the BS with `K = 48.0` (the note position code `0x0006844C` is the CE's `0x00050C08`; measured: 1.5x at 156 BPM scrolls 3.0 px per vblank over eight consecutive guest frames, prediction 3.123) and `line_y = 202.0` (the red judgment line is the CE's sprite 3 pixels lower, rows 199..204 against 196..201). Checked on a 75 Hz monitor with `EMOTIONALSENSE_HFPS_SHOT_EXTRA=both`: the extra frame carries the notes ahead of the real one by `phase * vy` (7.5 px at phase 2.31, vy 3.2), the real frames equal the raw ones, no 75 Hz present without an extra. Only that capture was taken; a frame-by-frame monotonic check as in Round 13 and a 120 Hz run were not done on the BS.
