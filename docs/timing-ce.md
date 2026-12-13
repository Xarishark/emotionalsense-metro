# Auditoria de Timing e Precisão de Julgamento (CE-KR)

Medições realizadas na Rodada 17 em **DJMAX Portable Clazziquai Edition (`ULKS-46190`, `ce_kr`)**, comparando `--high-fps off` (60 Hz) e `--high-fps 75` (75 Hz) em *Flea* 2B (`126 BPM`, `3.0x`), e comparando o código HLE/host com o EmotionalSense-P3.

## 1. Como o `Judge` e o `ScorePlayer` medem o tempo
- **Relógio (`0x000E8CF8`):** lê `sceKernelGetSystemTimeWide()` e converte para ms (`0x00104064`). O fio de timer do `ScorePlayer` (`0x0005EE88`) soma os deltas desse relógio e avança os ticks (`ScorePlayer + 9580`, getter `0x0005DB94`); ver §4.
- **Ticks de partitura:** `192 ticks/beat` (`192 * BPM / 60000` ticks/ms). Em *Flea* (`126 BPM`), equivale a `0,4032 ticks/ms` (**`1 tick = 2,480 ms`**).
- **Janelas do `Judge` (`0x0004EB6C` → `0x0004F888`, `*0x00134240 + 0x343AC`):**
  Tabela `Judge + 4..48` = `[64, 58, 52, 50, 46, 42, 40, 38, 34, 30, 26, 15, 10]` multiplicada por `*(float *)(Judge + 440) = 1,1000` (`trunc.w.s`):
  - `MAX 100%` (`cnt[12]`): `trunc(15 × 1,1) = 16 ticks` → **`±39,7 ms`**
  - `MAX 90%` (`cnt[11]`): `trunc(26 × 1,1) = 28 ticks` → **`±69,4 ms`**
  - `MAX 80%` (`cnt[10]`): `trunc(30 × 1,1) = 33 ticks` → **`±81,8 ms`**
- **Autoplay interno (`0x000E8F74(7)` em `0x0004EBF0`):** quando ativo, força `0xC` (`MAX 100%`) assim que `note_tick < cur_tick`.

## 2. Alinhamento Vídeo × `Judge` (60 Hz vs 75 Hz)
Teste determinístico em *Flea* 2B (`3.0x`, `14` notas iniciais pressionadas exatamente quando `cy ≈ 199.0`):

| Modo | `MAX 100%` (`cnt[12]`) | `respect` | `judge` | `tick` em `vb=1277` |
|---|---|---|---|---|
| `--high-fps off` (60 Hz) | **14 / 14** | `1.000.000` | `1456` | `3272` |
| `--high-fps 75` (75 Hz) | **14 / 14** | `1.000.000` | `1456` | `3266` |

- `line_y = 199.0f` e a fase `phi` do `hfps` têm **0 px** de erro visual em relação ao `Judge`.
- A diferença de `6 ticks` (`~15 ms`) em `vb=1277` deve-se a 1 vblank de diferença no início de `MainGame` (`vb=791` vs `vb=792`) após o carregamento assíncrono no `readThread`, sem drift durante a música.

## 3. Latência de Áudio e Input (Metro vs P3)
- **Áudio antes (`psprecomp/src/hle/audio_hist.c`):** com `want.samples = 1024` (`23,2 ms`) e piso `r->block + 18 ms` (`64,4 ms` para blocos BGM de `2048` frames), o `queue_ms` ficava em **`46,4–92,9 ms`** (`total ~70–116 ms`).
- **Áudio depois (Rodada 18, `--audio-buf auto`):** no desktop, `want.samples = 512` (**`11,6 ms`**) e `prefill target = 32,0 ms` (`1411` frames, limitando o piso de bloco a `2 * g_dev_samples`) reduzem `queue_ms` em gameplay 75 Hz para **`23,2–69,7 ms`** (`34,8–58,0 ms` típico, total **`~46–70 ms`**) com **`underruns = (+0)`**. Opção `--audio-buf <auto|low|normal|high|ms>` exposta no host, CLI e GTK.
- **Input (`psprecomp/src/window.c`, `misc.c`):** idêntico ao P3 (`SDL_PollEvent` → `sceCtrlReadBufferPositive` lido a 60 Hz, quantização normal de `0–16,7 ms`).

## 4. `--audio-offset` (Rodada 19): atrasar a partitura em relação à música
- **Opção:** `--audio-offset <ms>` (`EMOTIONALSENSE_METRO_AUDIO_OFFSET`, `audio_offset` no `launcher.json`), inteiro `-200..200`, padrão `0` (comportamento original, sem hook ativo). Valor inválido vira `0` com aviso no log.
- **Sinal:** **positivo = notas e `Judge` atrasados** (compensa som que chega tarde; as notas descem mais tarde e a janela do `Judge` acompanha). Negativo adianta. As janelas do `Judge` não mudam. Vale também no Club Tour (calibração de hardware).
- **Por que não é um deslocamento do relógio:** o `ScorePlayer` não lê o tempo absoluto. Um fio de timer (`0x0005EE88`, passo de 1 ms) integra deltas do relógio (`0x000E8CF8`): `restante -= (agora - último)`; quando `restante <= 0` avança um tick (`0x0005E970`). Um deslocamento constante do relógio se cancela no delta (e um delta negativo viraria `~4,29e9 ms`, `bltzl` em `0x0005EEF4`). A BGM não parte da partitura: o MainGame (`0x00044AAC`) chama o ATRAC (`SetData` em `0x0000FF18`, bomba de decodificação em `0x00010070`) e depois `ScorePlayer::Start` (`0x0005D818`) cerca de `0,1 ms` depois; os keysounds (`sas: KeyOn`) é que saem de eventos da partitura.
- **Implementação (`game/av_offset.c`):** `--wrap` de `ScorePlayer::Start`; logo depois do `Start` real (que zera o timer), uma vez por música (nunca em pausa/retomada: `ScorePlayer + 9600 == 0`), escreve em `ScorePlayer + 8`: `+16` (`f32` ms até o próximo tick) `= +offset` para atrasar, ou `+20` (último ms do relógio) `-= |offset|` para adiantar. Sem salto de relógio no meio da música.
- **Calibrar de ouvido:** comece com a latência medida da fila de áudio (`queue_ms` do `--audio-buf auto`, ver §3: algo como `40`-`50` ms) e ajuste de 5 em 5 ms em *Flea* 2B; se o som chega depois da nota (acerta-se cedo pelo ouvido), aumente; se chega antes, diminua. O valor sugerido **não** é o padrão.


## Black Square (Round 33): `--audio-offset`
`ScorePlayer::Start` is `0x000770FC` (CE `0x0005D818`); the timer thread `0x000782D8` is byte for byte the CE's `0x0005EE88` (timer object at `ScorePlayer + 8`, `+16` ms left, `+20` last clock). Only the "started" word moved: `ScorePlayer + 9604` (CE 9600). Measured the CE way (the score tick at a fixed vblank): in SuperSonic (156 BPM, 0.4992 ticks/ms) `--audio-offset 200` puts the score 100 ticks behind `--audio-offset 0` (= 200.3 ms), at vblank 750 and at later vblanks with no drift (Honeymoon, 150 BPM: 96 ticks = 200 ms). Route `bs_audio_offset` checks 94..106 ticks.
