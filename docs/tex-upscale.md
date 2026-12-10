# Upscaling de texturas por IA e filtro em tempo real (CE-KR, ULKS-46190)

Nos moldes do EmotionalSense-P3, usando o motor do `psprecomp` (Vulkan). Prioridade de amostragem: **pack > filtro em tempo real > textura original**.

## Opções
| Opção | Valores | Padrão | CLI do host | Variável de ambiente | Chave `launcher.json` |
|---|---|---|---|---|---|
| Pack de texturas | `off`, `on`, `<dir>` | `off` | `--tex-pack` | `EMOTIONALSENSE_METRO_TEX_PACK` | `tex_pack` |
| Filtro em tempo real | `off`, `lanczos` | `off` | `--tex-filter` | `EMOTIONALSENSE_METRO_TEX_FILTER` | `tex_filter` |
| Dump de texturas | `<dir>` | — | `--tex-dump` | `EMOTIONALSENSE_METRO_TEX_DUMP` | — |
| Modelo do pack (launcher) | `avideo4`, `dat2` | `avideo4` | `--tex-model` | — | `tex_model` |

- `--tex-pack on` carrega texturas de `<data>/texpack/` em threads de fundo e ativa a fila automática `<data>/texqueue/` para capturar chaves ainda ausentes no pack.
- `--tex-filter lanczos` aplica **Lanczos-3 4×** em thread auxiliar para texturas `>= 8×8` sem entrada no pack.
- Texturas mapeadas por `game/buttons.c` são ignoradas pelo pack automaticamente no `psprecomp` (`g_pack_glyph_skipped`), preservando os símbolos de botão.

## Pipeline do Launcher (`launcher/metro_texpack.py`)
- **Modelos permitidos (sem restrição NC):** `avideo4` (`realesr-animevideov3`, BSD-3, padrão) via `realesrgan-ncnn-vulkan` e `dat2` (`TextureDAT2`, CC BY 4.0).
- **Tratamento de borda e alfa:**
  - Lado `<= 8 px`: reflete borda de `8 px` antes da inferência e recorta `(8 * scale)` depois, evitando saída preta em preenchimentos pequenos (`4×256`, `128×8`).
  - Canal alfa: sangra RGB dos texels visíveis para os transparentes e escala o alfa separadamente em escala de cinza, recombinando RGBA sem divisão.
- **Execução retomável e cancelável:** pula chaves já presentes em `texpack/`, grava via arquivo temporário atômico e pode ser disparada pela CLI (`python3 -m launcher --process-texqueue --data <dir>`) ou pelo botão **Upscale texqueue** no GTK.
