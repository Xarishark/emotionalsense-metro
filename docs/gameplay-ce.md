# Gameplay, save, anti-cópia, `sceLibFont` e Season 2 do Clazziquai Edition (`ULKS-46190`, `ce_kr`)

Documentação técnica das validações e implementações da Rodada 3 para o **DJMAX Portable Clazziquai Edition** (Coreia, `ULKS-46190`, versão `1.04`, firmware `4.05`) em PC Linux (Vulkan) e validação de compilação Android NDK.

> **Nota legal:** nenhum arquivo, byte, textura, fonte proprietária, chave, save ou captura derivada do jogo é versionado neste repositório. Todos os artefatos de medição (saves temporários, logs, capturas) ficam exclusivamente fora do repositório (`~/.cache/metro-study/ce_kr_r3/`). Endereços de código citados são específicos do disco `ULKS-46190` ver `1.04` e devem ser verificados em qualquer outra revisão.

---

## 1. Gameplay roteirizado (Arcade 2B), áudio e desempenho

Executado em cópia isolada (`SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`, `--renderer vulkan`, NVIDIA RTX 3060, `EMOTIONALSENSE_METRO_PERF=1`):

| Rota | Frames (`vblanks`) | Tempo | FPS médio (gameplay) | `bad_mem` | `dispatch_misses` | `unimplemented` | Verificação visual (fora do repo) |
|---|---|---|---|---|---|---|---|
| Arcade 2B + inputs + pausa/reinício (`item1`) | 1.450 | 24,95 s | 58,1 (~60,0 em jogo) | 0 | 0 | 0 | Seleção de música (`2B STAGE 1`), pista + notas descendo + BGA H.264, brilho de tecla na linha de julgamento, acertos (`NEW RECORD 302`, combo `2`), menu `PAUSE` e reinício |
| Arcade 2B — 3 músicas seguidas (`item2_3songs`) | 2.700 | 46,19 s | 58,4 (~60,0 em jogo) | 0 | 0 | 0 | 3 músicas distintas carregadas e jogadas via `PAUSE` → `MUSIC SELECT`, BGAs distintos decodificando normalmente |

Estatísticas de áudio (`item1`, 1.450 vblanks):
- `ch1`: 49 blocos (2048 amostras/bloco), **0 underruns**, fila média 56,5 ms (`sceMpegAtracDecode` / vídeo).
- `ch2`: 4.338 blocos (256 amostras/bloco), **0 underruns em gameplay** (`play=0 other=1`), fila média 57,8 ms (`__sceSasCore` / `sceAudioOutputPannedBlocking`).
- `ch8`: 427 blocos (2048 amostras/bloco), **0 underruns**, fila média 57,2 ms (`sceAtracDecodeData` / `sceVaudioOutputBlocking`).

Observação visual (Rodada 3 → corrigida na Rodada 5): na Rodada 3, as bordas externas da moldura dourada da pista 2B exibiam faixas magenta puro (`#FF00FF`) porque os comandos de **Color Test** do GE (`0x27` `GE_CTE`, `0xD8` `GE_CTST`, `0xD9` `GE_CREF`, `0xDA` `GE_CMSK`) ainda não eram decodificados pelo `psprecomp`. Na Rodada 5, o Color Test GE foi implementado nos rasterizadores software e Vulkan (`psprecomp`), removendo completamente as faixas magenta (864 → 0 pixels `#FF00FF` no quadro 920 da pista 2B, tanto em Vulkan quanto em software) e deixando o BGA visível de forma limpa.

Voltou acima de 1x (Rodada 48): o Color Test descarta o texel `#FF00FF`, mas o filtro bilinear (o do jogo no BS; forçado acima de 1x em toda textura da memória principal no CE, porque `tex_bilinear` compara `>= PSP_VRAM_BASE` e pega também `0x08...`) mistura o magenta com o ouro ao lado, e a mistura passa no teste: uma franja de 1 pixel na borda dos trilhos (CE 639, BS 530 pixels a 4x). Corrigido no shader (`sample_keyed`: amostra cujo texel mais próximo é a chave continua sendo a chave; as outras filtram só os taps que não são a chave) e no ampliador Lanczos (`psp_tex_upscale` preenche a chave antes e a devolve inteira depois); `scripts/check_purple.sh` conta os pixels roxos da faixa a 4x.

---

## 2. Save (`SD.BIN`) e anti-cópia UMD (`0x000DAE30`)

### 2.1 Criação, gravação e recarga de `SD.BIN`
- Em um `ms/` temporário vazio (`~/.cache/metro-study/ce_kr_r3/data/ms/`), a rota de primeiro boot (`language` → `ENGLISH` → `inputProfile` → `DJ.A` → `END` → `YES` → `YES` → `OK`) aciona `sceUtilitySavedataInitStart(mode=1)` e grava `SD.BIN` (**12.080 bytes**) em `<ms>/PSP/SAVEDATA/ULKS46190/SD.BIN`. O jogo passa `saveName` `"<>"`, que o firmware e o PPSSPP tratam como vazio. A pasta é só o ID do jogo, igual no Linux, no Windows e num PSP. Builds anteriores gravavam em `ULKS46190<>`; essa pasta é renomeada uma vez, se a nova ainda não existir.
- Na segunda execução, `sceUtilitySavedataInitStart(mode=0, ra=0x00003C40)` no `vblank=134` carrega os 12.080 bytes sem erro: o jogo pula a seleção de idioma e a criação de perfil, preserva o idioma `ENGLISH` e o perfil `DJ.A`, e vai direto à tela de título.

### 2.2 Anti-cópia UMD (`0x000DAE30` / `0x000DAF4C`) no CE-KR `1.04`
- **Medição dinâmica (`PSPRECOMP_TRACE_IO=1` em 3 músicas seguidas):** **0 chamadas** a `sceIoIoctl` (`0x01F100A6` / `0x01F30003`), **0 aberturas** de `umd0:` e **0 falhas/punições**.
- **Confirmação estática no EBOOT (`ULKS-46190` ver `1.04`):** o bloco de código em `0x000DA8C4..0x000DB58C` (que contém `0x000DAE30`, os 4 `sceIoIoctl`, a string ofuscada `"vne1;"` e o CRC `0xD3402F21`) consulta `sceIoGetstat` para `disc0:/PSP_GAME/USRDIR/all6.mp` e `disc0:/PSP_GAME/USRDIR/all7.mp` — nomes de containers herdados do DJMAX Portable 2 que **não existem** no disco do Clazziquai Edition (`data.tpa`/`stream.tpa`). Além disso, nenhuma função fora desse arquivo objeto (`0x000DA8C4..0x000DB58C`) chama essas rotinas diretamente: trata-se de código residual/desativado da biblioteca anti-CFW linkado no executável do CE-KR `1.04`.

---

## 3. Rasterização real de glifos em `sceLibFont`

- **Implementação própria (clean-room, licença MIT):**
  - `game/mfont.c`: o `sceLibFont` com Noto Sans (Rodada 23, `docs/options-dialog.md`); a tabela bitmap 8×8 (`font_bitmap.h`) saiu.
  - `game/hle_djmax.c`:
    - `hle_FontGetFontInfo`: preenche as métricas inteiras 26.6 fixed-point em `+0x00..+0x24` (`maxGlyphBaseYI` em `+0x14` define a linha de base lida pelo CE-KR; antes, com `0`, `y0` ficava em `-10` e cortava os glifos), os floats em `+0x28..+0x4C` e dimensões u16 em `+0x50..+0x56`.
    - `hle_FontGetCharGlyphImage`: rasteriza o glifo (escalado verticalmente para `8×12`, com dobra de ASCII fullwidth `0xFF01..0xFF5E`) diretamente no buffer guest, suportando os 5 formatos padrão da API PSP (`4bpp`, `4bpp_rev`, `8bpp`, `24bpp`, `32bpp`), com recorte seguro e `psp_mem_note_write`.
- **Validação visual (`shots_font2`, fora do repo):** popups de sistema que antes exibiam caixa em branco agora mostram texto nítido e centralizado (*"Register your profile."*, *"Please try again."*), com `bad_mem = 0`, `dispatch_misses = 0` e 59,2 fps em Vulkan.

---

## 4. Suporte a Season 2 / Media Install (`ULKS46190DAT/DATA.TPA`) via `ms0:` case-insensitive

- **Alteração no submódulo `psprecomp` (`psprecomp/src/hle/iofilemgr.c`):**
  - `map_path` reconhece prefixos de dispositivo (`disc0:`, `umd0:`, `ms0:`, `flash0:`, `host0:`) de forma case-insensitive, aceita caminhos com ou sem `/` após o dispositivo (`ms0:PSP/...` e `ms0:/PSP/...`), normaliza `\` para `/`, e em sistemas POSIX (`!defined(_WIN32)`) resolve caminhos em `ms0:` componente a componente de forma case-insensitive quando o caminho exato não existe (espelhando o FAT32 do Memory Stick do PSP, com zero custo adicional quando o caminho exato já existe).
- **Validação com cópia isolada de Season 2 (`data_s2`, fora do repo):**
  - Com uma cópia de `ULKS46190DAT(CE Season2)/` em `<ms_temp>/PSP/SAVEDATA/ULKS46190DAT/`, `PSPRECOMP_TRACE_IO=1` confirmou:
    - `io: open "ms0:psp/savedata/ulks46190dat/data.tpa" -> ".../ms/PSP/SAVEDATA/ULKS46190DAT/DATA.TPA" flags 0x1: ok`
    - `DATA_ALL_PACK : data.tpa`
  - O jogo iniciou, entrou no menu, seleção de música e gameplay normalmente (`vblanks=1050`, `fps=58.0`, `bad_mem=0`, `dispatch_misses=0`, 0 `unimplemented`).

---

## 5. Higiene, `ctest` e compilação Android NDK

- Build padrão do toolkit (`cmake -B build -G Ninja && cmake --build build`) e `ctest`: **3/3 (100%)**.
- Compilação cruzada Android NDK (`aarch64-linux-android26-clang -std=c11 -O2 -Wall -Wextra -c`) dos arquivos alterados (`psprecomp/src/hle/iofilemgr.c` e `game/hle_djmax.c` com `game/font_bitmap.h`): **0 erros, 0 warnings**.
