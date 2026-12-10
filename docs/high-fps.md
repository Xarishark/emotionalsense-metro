# Alto FPS (`--high-fps`) — CE-KR (ULKS-46190)

O jogo continua rodando a **59,94 Hz** (lógica, áudio, entrada, janelas de julgamento e pontuação intactos). Em telas acima de 60 Hz (75, 90, 120, 144, 240+ Hz) com **Vulkan direct present**, o presenter redesenha o quadro entre dois vblanks extrapolando as notas da pista até a linha de julgamento, sem adicionar latência de entrada.

## Opções
| Opção | Valores | Padrão | CLI do host | Variável de ambiente | Chave `launcher.json` |
|---|---|---|---|---|---|
| Alto FPS | `auto`, `off`, `on`, ou taxa > 60 Hz (`75`, `90`, `120`, `144`, `240`...) | `auto` | `--high-fps` | `EMOTIONALSENSE_METRO_HIGH_FPS` | `high_fps` |

- `auto` (padrão): liga automaticamente em monitores de taxa fixa acima de `62 Hz` e desliga em `60 Hz` ou monitores **VRR** (que já seguem os quadros do jogo).
- `EMOTIONALSENSE_METRO_HIGH_FPS_RATE=<Hz>` (ou passar taxa numérica em `--high-fps 120`) força o ritmo de referência do presenter.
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
