# Auditoria de Timing e Precisão de Julgamento (CE-KR)

Medições realizadas na Rodada 17 em **DJMAX Portable Clazziquai Edition (`ULKS-46190`, `ce_kr`)**, comparando `--high-fps off` (60 Hz) e `--high-fps 75` (75 Hz) em *Flea* 2B (`126 BPM`, `3.0x`), e comparando o código HLE/host com o EmotionalSense-P3.

## 1. Como o `Judge` e o `ScorePlayer` medem o tempo
- **Relógio (`0x000E8CF8`):** lê `sceKernelGetSystemTimeWide()`, converte para ms (`0x00104064`) e alimenta o `ScorePlayer` (`ScorePlayer + 9580`, `0x0005DB94`).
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
