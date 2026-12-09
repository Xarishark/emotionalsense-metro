# Bring-up do DJMAX Portable Clazziquai Edition (`ULKS-46190`, `ce_kr`)

Documentação técnica do bring-up do **Clazziquai Edition** (Coreia, `ULKS-46190`, versão `1.04`, firmware `4.05`) em PC Linux até a tela de título e o menu principal (Rodada 2).

> **Nota legal:** nenhum arquivo, byte, textura, chave, save ou captura derivada do jogo é versionado neste repositório. Os artefatos gerados para medição (C gerado, binário compilado, disco extraído, `disc_lba.txt`, logs e capturas) ficam exclusivamente fora do repositório (`~/.cache/metro-study/`). Endereços de código citados são específicos do disco `ULKS-46190` ver `1.04` e devem ser verificados em qualquer outra revisão.

---

## 1. Estrutura adicionada (`game/`, `cmake/`, `scripts/`)

- **`game/edition.h` e `game/editions/ce_kr.h`**: tabela de edição para `ce_kr` (`ULKS46190`), com `METRO_SKIP_CTORS = 1` (evita o falso positivo de `psp_ctors_find` em `0x00136240 (10)` observado na Rodada 1), `METRO_NATIVE_CONFIRM_CROSS = 0` e endereços já confirmados na Rodada 1 (`0x000DAE30`, `0x000DAF4C`, `0x000F8D7C`). Campos de gameplay/cena ainda não mapeados permanecem zerados.
- **`game/host.c` e `game/host_compat.h`**: host nativo (`emotionalsense-metro`) adaptado do EmotionalSense-P3, com pasta de dados padrão `~/.local/share/emotionalsense-metro` (Linux) / `%LOCALAPPDATA%\emotionalsense-metro` (Windows), prefixo `EMOTIONALSENSE_METRO_*` (com ponte para as variáveis internas do `psprecomp` sem alterar o submódulo), relatório `<data>/logs/renderer.log` e resumo final (`vblanks`, `fps`, `bad_mem`, `dispatch_misses`, GE, áudio e contagem HLE).
- **`game/crash.c`, `game/crash.h`, `game/crash_scrub.h`, `game/opt_json.c`, `game/opt_json.h`**: relatórios de crash/hang sem vazamento de ambiente/home e leitura/escrita de `launcher.json`, compatíveis com C11 estrito (validados com Android NDK `aarch64-linux-android26-clang`).
- **`game/hle_djmax.c`, `game/avc_dec.c`, `game/avc_csc.c`, `game/at3_dec.c`**: HLE de firmware (`sceUmdUser`, `Kernel_Library`, `sceDisplay`, `sceRtc`, `sceUtility`, `sceVaudio`, `sceAtrac3plus`, `sceMpeg` via FFmpeg LGPL dinâmico) acrescido dos **51 imports** específicos do CE-KR identificados via SHA-1:
  - `SysMemUserForUser`: `sceKernelTotalFreeMemSize` (`0xF919F628`), `0xEBD5C3E6` (unnamed)
  - `ThreadManForUser`: `sceKernelSysClock2USec` (`0xBA6B92E2`)
  - `ModuleMgrForUser`: `sceKernelLoadModule` (`0x977DE386`)
  - `UtilsForUser`: `sceKernelSetGPO` (`0x6AD345D7`)
  - `sceDisplay`: `sceDisplayWaitVblankStart` (`0x984C27E7`)
  - `sceImpose`: `sceImposeSetUMDPopup` (`0x72189C48`)
  - `sceUmdUser`: `sceUmdReplaceProhibit` (`0x87533940`), `sceUmdReplacePermit` (`0xCBE9F02A`)
  - `sceUtility`: `sceUtilityNetconf*` (4 funções)
  - `sceHprm`: `sceHprmPeekLatch`, `sceHprmReadLatch`
  - `sceNet*` (28 stubs seguros para single-player: `sceNet`, `sceNetAdhoc`, `sceNetAdhocctl`, `sceNetAdhocMatching`)
  - `sceLibFont` (8 funções mínimas para criação/abertura de fonte e métricas básicas)
- **`CMakeLists.txt`, `game/CMakeLists.txt`, `cmake/version.cmake`**: o build padrão (sem `METRO_GEN_DIR`) continua compilando apenas o toolkit `psprecomp` e os 3 testes `ctest`. Quando `-DMETRO_GEN_DIR=<dir>` aponta para os `metro_*.c` gerados a partir do disco do jogador, o alvo `emotionalsense-metro` é construído.
- **`scripts/gen_disc_lba.py`**: gera `<data>/disc_lba.txt` (e opcionalmente extrai `<data>/disc/`) a partir do ISO9660 do jogador em modo somente leitura.

---

## 2. Correções indispensáveis no submódulo `psprecomp`

Durante o bring-up do CE-KR, duas lacunas reais de fidelidade do hardware PSP no `psprecomp` bloquearam o avanço após a tela de idioma e a entrada na tela de título:

1. **VFPU `matrix_cols` (`psprecomp/src/vfpu.c`)**:
   - **Sintoma:** logo após confirmar o idioma (`vb 251`), a rotina `memcpy_vfpu` da Sony SDK (`0x0010854C`) copiava blocos desalinhados (`src % 16 == 4`) usando `vmmov.t E000, E110` (`psp_vmmov(32, 37, 3)`). Como `matrix_cols` ignorava o offset de coluna (`vd & 3`) e o bit de linha (`vd & 0x40`) em submatrizes 2×2 e 3×3, a cópia deslocava 4 bytes no cabeçalho GIM de `common/message`, causando tamanho negativo no realinhamento `memmove` (`0x00007118`) e corrupção da pilha.
   - **Correção:** preservar `col0 = (size == 4) ? 0 : (vd & 3)` e `row_bit = (size == 4) ? 0 : (vd & 0x40)` em `matrix_cols`. Compatível com o P3 e validado com `ctest` (3/3) e NDK.
2. **`sceKernelStartThread` (`psprecomp/src/hle/threadman.c`)**:
   - **Sintoma:** ao entrar na tela de título (`[TIME CHECK:Title]`), uma thread auxiliar (`0x000B75B0`) lia lixo (`0xFFFF5526`) de `128($a1)` gerando 634 `bad_mem`, porque o caller passava argumentos alocados em sua própria pilha e retornava antes de `guest_thread_main` iniciar.
   - **Correção:** copiar o bloco de `arglen` bytes de `argp` para o topo da pilha da nova thread dentro de `hle_StartThread` (comportamento do kernel real do PSP) e posicionar `$sp` abaixo dessa cópia em `guest_thread_main`. Zerou os 634 `bad_mem` (`bad_mem = 0`).

---

## 3. Medições de bring-up (fora do repo, `~/.cache/metro-study/ce_kr_bringup/`)

Executado em cópia isolada (`SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`, `PSPRECOMP_TRACE_IO=1`):

| Execução | Renderer | Frames (`vblanks`) | Tempo | FPS | `bad_mem` | `dispatch_misses` | Telas alcançadas e verificadas |
|---|---|---|---|---|---|---|---|
| Abertura (`1.pmf`) | `software` | 600 | 10,01 s | 59,9 | 0 | 0 | Vídeo `1.pmf` (H.264 303 frames + ATRAC3+ 219 blocos, logo PONGLOW) |
| Rota completa (título + menu) | `vulkan` (NVIDIA RTX 3060) | 900 | 15,12 s | 59,5 | 0 | 0 | Abertura `1.pmf` → Título/Carrossel (`CLUB TOUR`, `PRESS START BUTTON`) → `CLUB TOUR` (`1st Avenue`, perfil `DJ.A`) |
| Rota completa (título + menu) | `software` | 600 | 22,46 s | 26,7 | 0 | 0 | Abertura `1.pmf` → Título/Carrossel (`ARCADE`, `PRESS START BUTTON`) |

Estatísticas da execução Vulkan (900 vblanks):
- **GE:** 15.235 display lists, 777.044 comandos, 902 finishes, 460.037.399 pixels escritos.
- **Áudio:** `sceAtracDecodeData` (256x), `sceVaudioOutputBlocking` (256x), `__sceSasCore` (2.634x), `sceAudioOutputPannedBlocking` (2.690x), `sceMpegAtracDecode` (57x).
- **Chamadas HLE sem implementação (`unimplemented`):** 0.
- **Anti-cópia (`PSPRECOMP_TRACE_IO=1`):** nenhum `ioctl` em `umd0:` foi acionado do boot até a tela de título e o menu principal (`Club Tour`), comportamento idêntico ao P3 (a verificação ocorre ao entrar em músicas — a ser medida na Rodada 3).

---

## 4. Pendências observadas para a Rodada 3

- **Renderização de texto via `sceLibFont`:** os textos dentro de popups de sistema (ex.: caixa de diálogo de criação de perfil e aviso inicial do `Club Tour`) aparecem em branco porque `sceFontGetCharGlyphImage` está como stub mínimo sem rasterização de glifos.
- **Gameplay, save e anti-cópia:** entrar em músicas (2B/4B), medir `PSPRECOMP_TRACE_IO=1` quando `0x000DAE30` disparar, expandir `g_disc_lba` se necessário para `USRDIR/data.tpa`/`stream.tpa`, e validar `ULKS46190DAT/DATA.TPA` (Season 2) com `ms0:` case-insensitive.
