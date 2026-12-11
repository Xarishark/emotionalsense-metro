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

## Pack automático (Rodada 21): `--build-texpack`

Do disco do jogador ao pack, tudo na máquina dele (nada disso entra em pacote). CLI: `python3 -m launcher --data <dir> --build-texpack --tex-model avideo4|dat2`
(Ctrl-C cancela; rodar de novo retoma). GTK: botão **Build texture pack** (confirma download e tempo estimado, mostra a atribuição, progresso e **Cancel**).
Depois, `--tex-pack on` (ou a caixa **Tex pack**) liga o pack.

```
tools   launcher/metro_texdl.py: download com sha256 fixado -> <data>/tools (avideo4: realesrgan-ncnn-vulkan + realesr-animevideov3;
        dat2: onnxruntime (wheel PyPI fixado; CUDA se o sistema tiver CUDA 13 + cuDNN 9, DirectML no Windows, senão CPU) + 4xTextureDAT2 .onnx)
dump    o jogo headless (Vulkan, SDL dummy, --tex-pack off) ao longo de scripts/dump/routes.txt, numa cópia descartável dos dados
        (<data>/texdump/.scratch-*): a rota `boot` roda num save vazio e deixa o perfil das outras; Season 2 só se houver ULKS46190DAT
build   metro_texpack.build_pack: borda e alfa (abaixo), upscale em lotes por tamanho, PNG atômico em <data>/texpack
BC7     host --compress-textures <data>/texpack: PNG -> .estx; as chaves de glifo de botão (buttons.c) ficam PNG
marker  <data>/texpack/.metro-complete = {"textures": N, "model": "..."}
```

- **Rotas** (`scripts/dump/*.script`, só entradas de controle; `routes.txt`: nome, quadros, `s2`): `boot` (950), `menus` (3000: carrossel do título, seleção de modo, rolagem
  da lista), `play_2b` (1300), `play_4b` (4400), `clubtour` (2200), `season2` (1900, com `DATA.TPA`). Rodam 1 a 4 ao mesmo tempo (`METRO_DUMP_JOBS`), em tempo real (60 fps).
  `METRO_DUMP_LOG=1` guarda o log de cada rota em `texdump/<rota>.log`.
- **Troca de modelo:** pack pronto feito com outro modelo é apagado e refeito (`needs_rebuild`), nunca misturado. Pack pela metade, ou de outro modelo que o escolhido,
  não é carregado (`--tex-pack` recebe uma pasta inexistente: `texpack-disabled`); a fila `texqueue/` continua sendo coletada.
- **Fila:** `--process-texqueue` (ou **Upscale texqueue**) passa a fila pelo mesmo construtor, com o modelo do pack, comprime e esvazia a fila.
- **Prioridade baixa:** o `realesrgan-ncnn-vulkan` roda em `nice 19`; o ONNX Runtime em thread com `nice 19` (Linux).
- **dat2:** TextureDAT2 em todas as texturas (janelas de 512 px com margem de 16, contexto refletido de 8 px, múltiplo de 32). O P3 mistura por classe (pista/interface/ilustração com waifu2x); o Metro ainda não classifica.
- **Atribuição (também na GUI e no README):** Real-ESRGAN, realesr-animevideov3 e realesrgan-ncnn-vulkan (BSD-3-Clause, Xintao Wang); ncnn (BSD-3-Clause, Tencent);
  ONNX Runtime (MIT, Microsoft); 4xTextureDAT2_otf, Philip Hofmann (CC BY 4.0, <https://github.com/Phhofm/models>).
- **Tratamento de borda e alfa:** lado `<= 8 px` reflete 8 px antes e recorta depois (o `realesrgan-ncnn-vulkan` devolve preto nessas texturas); a cor dos texels transparentes
  vem dos visíveis, o alfa passa pelo modelo como imagem cinza e se junta sem divisão (alfa `< 4` vira 0).

### Medidas (RTX 3060, Ryzen/Linux, CE-KR; dump com 6 rotas)
| | avideo4 | dat2 |
|---|---|---|
| Download | 45 MB (ferramenta); `tools/` 56 MiB | 288 MB; `tools/` 391 MiB (onnxruntime-gpu 343 MiB + modelo 47,8 MiB) |
| Tempo total do zero (download + dump + upscale + BC7) | 158 s | 284 s (CUDA) |
| Texturas coletadas / no pack | 144 / 144 | 144 / 144 |
| Disco do pack | 67 MiB (140 `.estx` BC7 + 4 PNG de glifo) | 67 MiB |
| Dump (PNG originais, `texdump/`) | 47 MiB | 47 MiB |

Texturas distintas por rota (antes do merge): `boot` 29, `menus` 62, `play_2b` 67, `play_4b` 83, `clubtour` 58, `season2` 56; união 144 a 146 (varia 2 entre rodadas). Nenhuma rota teve
`bad_mem` ou `dispatch_misses`. Só entram no dump as texturas que se repetem em 3 batches: capas e imagens de uso único vêm pela fila (`texqueue/`) durante o jogo.
RAM do jogo na rota `play_2b` (1300 quadros, Vulkan, escala interna 1): **250 MiB sem pack, 321 MiB com pack avideo4 e 323 MiB com dat2** (pico de RSS; o pack ocupa 68,2 MiB em memória,
carregado em 0,02 s em 3 threads em segundo plano). Tempo até o primeiro quadro: 0,35 s sem pack (`--frames 1`).

### Pendências conhecidas
- A tela de resultado não foi alcançada em tempo real: `play_4b` com 12 500 quadros (208 s) não chega a `[TIME CHECK:Result]` (nas rodadas antigas, com renderer `null` e sem limite de fps, chegava em 6200). Nenhuma rota cobre o resultado.
- Franja magenta fina vista na borda esquerda do trilho dourado com o pack avideo4 (escala interna 4); a causa não foi isolada.

## Licenças
BSD-3-Clause (Real-ESRGAN, realesr-animevideov3, realesrgan-ncnn-vulkan, ncnn), CC BY 4.0 (4xTextureDAT2_otf), MIT (ONNX Runtime). Nenhum modelo NC. Nada é distribuído
pelo projeto: o launcher baixa de cada release oficial e confere o sha256 fixado em `launcher/metro_texdl.py` antes de usar (`--tex-pack` e as ferramentas ficam em `<data>/`).
