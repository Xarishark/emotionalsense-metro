# Upscaling de texturas por IA e filtro em tempo real (CE-KR, ULKS-46190; BS-KR desde a Rodada 34)

Nos moldes do EmotionalSense-P3, usando o motor do `psprecomp` (Vulkan). Prioridade de amostragem: **pack > filtro em tempo real > textura original**.

## Opções
| Opção | Valores | Padrão | CLI do host | Variável de ambiente | Chave `launcher.json` |
|---|---|---|---|---|---|
| Pack de texturas | `auto`, `on`, `off`, `<dir>` | `auto` | `--tex-pack` | `EMOTIONALSENSE_METRO_TEX_PACK` | `tex_pack` |
| Filtro em tempo real | `off`, `lanczos` | `off` | `--tex-filter` | `EMOTIONALSENSE_METRO_TEX_FILTER` | `tex_filter` |
| Dump de texturas | `<dir>` | — | `--tex-dump` | `EMOTIONALSENSE_METRO_TEX_DUMP` | — |
| Modelo do pack (launcher) | `avideo4`, `dat2` | `avideo4` | `--tex-model` | — | `tex_model` |
| Upscaler automático (launcher) | `on`, `off` | `on` | `--texpack-auto` (launcher) | `EMOTIONALSENSE_METRO_TEXPACK_AUTO` | `texpack_auto` |

- `auto` (padrão): igual a `on` quando `texpack/` tem `.png`/`.estx` e nenhuma geração ficou pela metade (`.metro-building`); senão, `off`. Um `launcher.json` antigo com `"off"` e sem pack gerado vira `auto` (era só o padrão antigo).
- `--tex-pack on` carrega texturas de `<data>/texpack/` em threads de fundo e ativa a fila automática `<data>/texqueue/` para capturar chaves ainda ausentes no pack.
- `--tex-filter lanczos` aplica **Lanczos-3 4×** em thread auxiliar para texturas `>= 8×8` sem entrada no pack.
- Texturas mapeadas por `game/buttons.c` são ignoradas pelo pack automaticamente no `psprecomp` (`g_pack_glyph_skipped`), preservando os símbolos de botão.

## Pacote próprio (texturas HD feitas à mão)

- Pasta: `<data>/texpack/` (Clazziquai) e `<data>/editions/bs_kr/texpack/` (Black Square).
- **Um pacote por modelo** (`metro_texpack.pack_dir`, `host.c:metro_pack_dir`): `texpack-<modelo>/` se existir; senão `texpack/`, a não ser que outro modelo o tenha feito (aí o novo vai para `texpack-<modelo>/`). Arquivos colocados à mão em `texpack/` continuam valendo. Trocar de modelo não apaga nada.
- Nomes: os do port, `<16 dígitos hex>.png` (ou `.estx`), como saem de `--tex-dump <pasta>` e de `<data>/texqueue/`.
- Pacotes no formato do PPSSPP (`textures.ini` e nomes do PPSSPP) **não** são suportados.
- Basta colocar os arquivos: `auto` os usa. Se o gerador rodar sobre a pasta, ele não sobrescreve os seus arquivos e não apaga o pack ao mudar de regras ou modelo.

## Pack automático (Rodada 21): `--build-texpack`

Do disco do jogador ao pack, tudo na máquina dele (nada disso entra em pacote). CLI: `python3 -m launcher --data <dir> --build-texpack --tex-model avideo4|dat2`
(Ctrl-C cancela; rodar de novo retoma). GTK: botão **Build texture pack** (confirma download e tempo estimado, mostra a atribuição, progresso e **Cancel**).
Com `auto` ele passa a ser usado sozinho. O launcher oferece a geração logo depois de preparar o jogo; no RecompLauncher é a opção `ai_pack` do preparo (`--prepare --build-texpack`).

```
tools   launcher/metro_texdl.py: download com sha256 fixado -> <data>/tools (avideo4: realesrgan-ncnn-vulkan + realesr-animevideov3;
        dat2: onnxruntime (wheel PyPI fixado; CUDA se o sistema tiver CUDA 13 + cuDNN 9, DirectML no Windows, senão CPU) + 4xTextureDAT2 .onnx)
dump    o jogo headless (Vulkan, SDL dummy, --tex-pack off) ao longo de scripts/dump/routes.txt, numa cópia descartável dos dados
        (<data>/texdump/.scratch-*): a rota `boot` roda num save vazio e deixa o perfil das outras; Season 2 só se houver ULKS46190DAT
build   metro_texpack.build_pack: borda e alfa (abaixo), upscale em lotes por tamanho, PNG atômico em <data>/texpack
BC7     host --compress-textures <data>/texpack: PNG -> .estx; as chaves de glifo de botão (buttons.c) ficam PNG
marker  <data>/texpack/.metro-complete = {"textures": N, "model": "..."}
```

- **Rotas** (`scripts/dump/*.script` no CE e `scripts/dump/<edição>/` nas outras (Rodada 34), só entradas de controle; `routes.txt`: nome, quadros, `s2`): `boot` (950), `menus` (3000: carrossel do título, seleção de modo, rolagem
  da lista), `play_2b` (1300), `play_4b` (7600, flag `ap`: termina na tela de resultado), `clubtour` (2200), `season2` (1900, com `DATA.TPA`). Rodam 1 a 4 ao mesmo tempo (`METRO_DUMP_JOBS`), em tempo real (60 fps).
  `METRO_DUMP_LOG=1` guarda o log de cada rota em `texdump/<rota>.log`.
- **Troca de modelo:** pack pronto feito com outro modelo é apagado e refeito (`needs_rebuild`), nunca misturado. Pack pela metade, ou de outro modelo que o escolhido,
  não é carregado (`--tex-pack` recebe uma pasta inexistente: `texpack-disabled`); a fila `texqueue/` continua sendo coletada.
- **Fila:** `--process-texqueue` (ou **Upscale texqueue**) passa a fila pelo mesmo construtor, com o modelo do pack, comprime e esvazia a fila.
- **Prioridade baixa:** o `realesrgan-ncnn-vulkan` roda em `nice 19`; o ONNX Runtime em thread com `nice 19` (Linux).
- **dat2:** TextureDAT2 em todas as texturas (janelas de 512 px com margem de 16, contexto refletido de 8 px, múltiplo de 32). O P3 mistura por classe (pista/interface/ilustração com waifu2x); o Metro só separa `sprite` e `text` (Lanczos), ver Rodada 21b.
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

### Resultado e franja magenta (correções pós-R21)
- **Resultado:** o `play_4b` com as entradas da rota falhava a música em tempo real (as entradas foram feitas para outra cadência): a tela ficava em *GAME OVER* (menu parado), por isso nunca havia `[TIME CHECK:Result]`.
  Agora a rota roda com `EMOTIONALSENSE_METRO_AUTOPLAY=1` (flag `ap` em `routes.txt`; o host faz `sceKernelGetGPI` devolver o bit 7, o autoplay de debug do próprio jogo, ver `timing-ce.md`; desligado por padrão):
  a música acaba em `[TIME CHECK:Result]` com 7600 quadros (127 s). A rota passou de 84 para 101 texturas; **o pack foi de 144 para 168 texturas (+24)**, 71 MiB (164 `.estx` + 4 PNG), 205 s do zero com o dump das outras rotas refeito.
- **Franja magenta:** a textura `1f96d19674357c38` (atlas 256x256 do trilho dourado) tem metade da área em `#FF00FF` opaco (área não usada). O modelo borra esse magenta para dentro do ouro ao lado (achada por bissecção do pack: só ela eleva as
  1259 px magenta da captura original para 2062). Correção no builder (`_bleed`): área de `#FF00FF` opaco >= 10 % da textura é tratada como preenchimento e sangrada a partir dos vizinhos (e desde 2026-12-23 fica com alfa 0: é a cor-chave do jogo, e com alfa 255 os cantos do gear viravam um retângulo cinza); magenta isolado na arte permanece. Captura de gameplay 1920x1088: pixels magenta
  **original 1259 / pack antes 2240 / pack depois 1** (região x 600-720: 378 / 815 / 0).

### Regras de sprite/texto e mips (Rodada 21b)
Estudo (pack dat2 de 168 texturas, teste do usuário): (1) **nota longa escura**: a textura `e87186f1…` (atlas de nota, 256x32, alfa binário) tem o degradê cinza do corpo do hold afundado
em 25 a 60 níveis de luminância pelos dois modelos; o Lanczos 4x com o mesmo bleed reproduz o original (não é `_bleed`, `bleed_rgb` nem o magenta). (2) **texto da seleção borrado**: as listas de títulos sozinhas saem legíveis;
o dano é a soma de várias texturas de UI e, sobretudo, a amostragem: o motor lia o pack 4x com `texelFetch` no nível 0 (1 texel em 16 na escala interna 1).

- **Regras (`metro_texpack.classify`, pelos pixels, sem lista de chaves):** `sprite` = lado menor <= 32 px e alfa só 0/255; `text` = lado <= 256 px, <= 16 cores (4 bits por canal), >= 80 % dos pixels visíveis quase brancos ou quase
  pretos, menos de 90 % opaca e borda de alfa dura (média de |dA| entre vizinhos >= 30; um brilho com alfa suave fica com o modelo). As duas classes saem por **Lanczos 4x** (mesmo bleed/borda); o resto, pelo modelo.
  O marcador ganha `"rules": 1` (`RULES_VERSION`); pack sem a versão atual é refeito (`needs_rebuild`). O log do build mostra as contagens.
- **As 168 texturas do dump:** 31 `sprite`, 17 `text`, 120 pelo modelo. `e87186f1…` é `sprite`; as chaves de texto do estudo (`018394e2`, `0a56200a`, `a84dda67`, `d3cf78f0`, `e5384abc`, `82715750`, `a758bce6`, `7e33a8f6`) são `text`;
  nenhuma capa nem ilustração entrou. Miniaturas conferidas em `~/.cache/metro-study/r21b/classes_{sprite,text}.png`. Limite conhecido: os `sprite` incluem tiras e quadrados 8x8 sólidos (inofensivo: Lanczos de cor chapada) e a lista de títulos `817b1f91` (512x32, 5 cores, alfa suave) fica com o modelo.
- **Mips (`psprecomp`, `EMOTIONALSENSE_PACK_MIPS=1`, ligado pelo host do Metro; o P3 fica sem):** cadeia completa por textura do pack na thread de carga (RGBA: filtro de caixa; BC7: decodifica, reduz e recodifica cada nível; o `.estx` em disco não muda, então pack antigo segue valendo; ASTC sem mips) e
  amostragem pelo sampler (`F_MIPS`). **Escolha para `.estx`:** gerar na carga, não gravar no arquivo (formato e conversor intactos, 1,8 s de CPU em segundo plano para as 168 texturas; gravar no build poderia ser feito depois se o tempo de carga incomodar). Detalhes em `psprecomp/docs/RENDERER.md`.
- **Medidas** (seleção de música, rota `menus` quadro 1100, RMSE do recorte x >= 150 contra o original; 168 texturas):

| escala interna | modelo | pack anterior sem mips | pack novo sem mips | pack novo com mips |
|---|---|---|---|---|
| 1 | avideo4 | 10,28 | 9,85 | **8,17** |
| 1 | dat2 | 12,28 | 11,86 | **8,03** |
| 2 | avideo4 | 12,60 | 11,81 | **10,56** |
| 2 | dat2 | 15,09 | 14,47 | **12,18** |

  Linha de luminância do hold (y 100, x 330..430 passo 6; escala 2): original `73 76 172 197 82 102 88 174 192 124 45`; dat2 anterior `49 67 128 145 87 108 89 137 141 105 45`; **dat2 novo `44 77 174 196 85 104 91 186 192 127 48`**.
  RAM do pack (dat2, 168 texturas): 72,8 MiB sem mips, 97,1 MiB com mips (+33 %); GPU idem pela conta dos formatos; pack pronto em 0,02 s sem mips e **0,62 s** com (1,79 s de CPU em 3 threads de fundo); sem quadro acima de 100 ms causado pelo pack
  (os picos de 96 a 243 ms da rota aparecem igualmente com e sem mips: transições do jogo).
- **P3 intacto:** o P3 compilado numa cópia contra o `psprecomp` novo: `ctest` 11/11; mesma rota (`gameplay_fast`, Vulkan, pack de 272 texturas): "tex pack: ready ... 272 textures, 682,7 MiB" idêntico com e sem a mudança e cena 3 alcançada nos dois.

### Classe "interface" (Rodada 21c, regras v2)
Teste do usuário com o pack de 21b: os rótulos cinza do painel de recordes da seleção ("HIGH COMBO", "CURRENT COMBO", "HIGH SCORE") e os da tela de resultado ("BREAK", "1%", "10~50%", "MAX", "JUD.") continuavam deformados.
Chaves: `475b91c8` (256x256, painel de recordes, 118 cores, 82 % visível, alfa suave) e `8368fee9` (512x256, painéis do resultado + "STAGE CLEARED!", 328 cores, cinza). As regras v1 não pegaram: `text` exige <= 16 cores e quase só branco/preto; `sprite` exige lado menor <= 32 px e alfa binário.
- **Regra v2:** só **ilustração** vai pelo modelo: >= 300 cores (4 bits por canal) **e** croma médio >= 40 (capa, foto, arte colorida), ou disco 128x128 (70 a 85 % visível: capa com poucas cores). Tudo o mais é `interface` e sai por Lanczos 4x, além de `sprite` e `text`. `RULES_VERSION = 2` (pack v1 é refeito).
  O croma separa `8368fee9` (26) das capas (57 a 68). Limite conhecido: foto pouco saturada (`7cc23555`, retrato 512x256) cai em `interface`.
- **Contagens nas 168 texturas:** 31 sprite, 17 text, **101 interface**, **19 modelo** (v1: 31 / 17 / 0 / 120). Ficam no modelo: capas, discos, atlas coloridos de UI (números de combo, fases, menus). Miniaturas em `~/.cache/metro-study/r21b/classes_interface_new.png` e `classes_illustration.png`.
- **Medidas (dat2, escala 2, RMSE contra o original):** painel de recordes da seleção (x < 130): v1 7,59, **v2 5,78**; seleção toda (x >= 150): 12,18 -> 11,22; rótulos da tela de resultado (rota `play_4b` com autoplay, recorte 520x82): v1 26,78, **v2 5,53**. Comparações em `r21b/panel_cmp.png` e `result_cmp.png`.
- Consequência: o modelo agora só trata ~11 % das texturas do dump; as capas que chegam pela fila continuam indo por ele.

### Pendências conhecidas
- A franja magenta foi corrigida para o avideo4; o dat2 passa pelo mesmo `_bleed` e foi refeito na Rodada 21b.
- `menus` e `season2` acabam entrando numa música (provável demo).

## Upscaler automático durante o jogo (Rodada 28)
O que as rotas do dump não pegam chega pela `texqueue/` enquanto se joga. Antes só `--process-texqueue` (manual) a transformava em pack; agora o launcher faz isso sozinho, como no P3.

- **Quando liga:** o launcher que abre o jogo (CLI `run_game`, janela Tk `launch`) chama `metro_texpack.start_auto` **antes** de abrir cada processo (o reinício 76 ganha um novo) e `stop()` quando ele termina (exceção e Ctrl+C incluídos; a janela também ao fechar). Só com `tex_pack: on` (a pasta padrão, nunca uma escolhida à mão), pack do modelo escolhido pronto (`.metro-complete`, regras atuais) e as ferramentas dele já em `<data>/tools` (`tools_ready`): **nada é baixado durante o jogo**. Vale para os dois modelos. O `dat2` vai um arquivo por vez (o que termina já fica), com metade dos núcleos, e a inferência em curso é interrompida quando a música começa (`RunOptions.terminate`).
- **Nunca durante a música:** o host (`game/texqueue.c`, uma vez por vblank) grava `<data>/texqueue/.scene` (`play` quando a cena é MainGame, Club Tour incluído; `out` no resto) **só quando muda** (temp + rename). O upscaler lê o arquivo a cada segundo (e a cada 0,1 s durante um lote): se virar `play` no meio de um lote, mata o `realesrgan-ncnn-vulkan`, descarta o staging e **deixa os arquivos na fila**; ao voltar para `out` retoma na hora (não espera o período de 30 s). Nos 30 s iniciais do jogo ele não roda (boot).
- **Lotes:** 8 arquivos por vez, com mais de 3 s de idade (o jogo pode estar escrevendo), em `nice 19` (BELOW_NORMAL no Windows), copiados para `<data>/texbatch`, ampliados para `<data>/texstage` pelo mesmo `build_pack` (regras sprite/texto/interface, Lanczos e modelo), comprimidos (BC7) e movidos para `texpack/` por `rename` (o jogo nunca vê meio arquivo), `.metro-complete` atualizado (com `rules`) e `.added` incrementado (o motor recarrega, `render_vulkan.c`, e só fora da música). Três falhas seguidas encerram o upscaler (o jogo segue).
- **Aviso no jogo:** o launcher escreve `texqueue/.status` (`run <n> <seq>` / `done <n> <seq>` / `idle 0 <seq>`); o host o lê no máximo 1 vez por segundo, nunca na música, e desenha no canto inferior direito, em inglês, "Upscaling textures (N)" / "Textures upscaled (N)" (`mfont` Noto Sans Bold): fade de 15 vb, 180 vb parado, fade de 30 vb. É um cliente do `metro_overlay_add` (gen 0 parado, não custa nada). Sem `EMOTIONALSENSE_TEX_QUEUE` (pack off) o host não grava, não lê e não desenha nada.
- **Arquivos temporários na pasta de dados:** `texbatch/`, `texstage/` (apagados no fim de cada lote e ao iniciar), `texqueue/.scene`, `.status` (apagados ao iniciar o jogo).
- **Testes:** `launcher/tests/test_texpack_auto.py` (11 casos, portados do P3 e adaptados); o host, por captura (abaixo).
- **Medido (Rodada 28, cópia dos dados com o pack da R21 menos 5 texturas que a rota usa, fila vazia, *Flea* 2B com autoplay interno, Vulkan sem janela, áudio `dummy`, `launcher --run`, duas sessões idênticas de 185 s, com auto e sem):**
  - `.scene`: `out` em vb 0, `play` em vb 623, `out` em vb 6879 (os mesmos vb nas duas sessões).
  - Nenhum lote durante a música: o log do auto mostra "song started" em 30,06 s (fim da espera de boot de 30 s, a música já tocava desde 10,94 s) e o primeiro "batch start" só em 116,07 s, **0,18 s depois** do `out` (115,89 s). Quatro lotes (8+8+8+2 = 26 texturas, Lanczos e modelo) terminaram em 117,62 s, **1,7 s depois da música**; as 5 texturas apagadas voltaram ao pack no primeiro lote. Mais 4 chegaram à fila na tela de resultado e entraram às 148,97 s.
  - O motor recarregou o pack no log `tex pack: +26 new files` em 126,75 s, **10,9 s depois do fim da música** (ele só olha o `.added` quando a cena muda; pendência: o teste "nunca dentro da música" do motor, `psp_scene_now() != 3` em `render_vulkan.c`, é o da cena de partida do P3; no Metro a cena de música é `0x19`, então o `.added` também pode ser lido ao entrar nela (o auto nunca escreve durante a música)).
  - Dentro da música (vb 623..6879, 105 amostras de `perf` de 1 s): **sem auto** 1 quadro > 100 ms (252 ms) e 2 underruns; **com auto** 1 quadro > 100 ms (238 ms) e 2 underruns; quadro médio 16,74 ms nas duas. (Áudio `dummy`: os underruns valem como comparação entre as duas sessões, não como valor absoluto.)
- **Aviso no jogo, por captura** (`EMOTIONALSENSE_SHOT_OVERLAY=1`, `.status` escrito à mão, escala interna 2): com `run 7 1` o aviso "Upscaling textures (7)" está a ~50 % no quadro 8 (entrada de 15 vb), cheio nos quadros 25 e 120, a ~67 % em 205 e ~33 % em 215 (saída de 195 a 225) e ausente em 260; com `done 5 2`, "Textures upscaled (5)". Sem `EMOTIONALSENSE_TEX_QUEUE` (`--tex-pack off`) nada é gravado (`texqueue/` só tem o arquivo escrito à mão), nada vai ao log e a captura não tem o aviso. O tributo de Supersonic segue (captura no quadro 7220, duas linhas; `tribute: UI fade started` em 6908, `stage ended` em 7038), e o aviso não aparece nele (a cena é Result mas nada na fila).

## Black Square (Rodada 34)
O pack, o upscaler automático e a fila funcionam no BS-KR (`METRO_HAS_TEXQUEUE`, `UNAVAILABLE["bs_kr"]` vazio). O launcher escolhe as rotas pela edição (`metro_texpack.routes_dir(edition)`: CE em `scripts/dump/`, BS em `scripts/dump/bs_kr/` com `routes.txt` próprio; `Job` e `dump_textures` recebem a edição).
- **Rotas do BS (`scripts/dump/bs_kr/`):** `boot` (1000 quadros, a de `scripts/routes/bs_boot_title`, num save vazio), `menus` (1600: opções do título, carrossel, lista de modos, seleção 4B com rolagem, efetor, L/R), `clubtour` (1650: mapa, seleção do club, caixa de saída), `play_4b` (7000: a música 4B inteira até o Result, **sem** `ap`: o BS não importa `sceKernelGetGPI`, então a rota aperta todos os botões do pad, menos START/SELECT, a cada 6 quadros, com uma pausa em 1500 e o Continue em 1570). Texturas por rota: 43, 85, 93, 125; **união 206**.
- **Pack construído (avideo4, GPU, do zero com o download de 45 MB):** 206 texturas (200 `.estx` BC7 + 6 PNG de glifo, as seis chaves de `bs_kr_glyphs.inc`), 75 MiB em disco, 156 s no total (a partir do download da ferramenta); regras v2: 37 sprite, 20 text, 133 interface por Lanczos 4x e 16 ilustrações pelo modelo. Marcador `{"textures": 206, "model": "avideo4", "rules": 2}`. Nenhuma rota teve `bad_mem` nem `dispatch_misses`. O jogo carrega o pack em 0,60 s (3 threads, 101 MiB na memória).
- **Com e sem pack (música 4B inteira, Vulkan, áudio `dummy`, 101 amostras de `perf` de 1 s dentro da música, o mesmo roteiro):** quadro médio **16,74 ms sem pack, 16,75 ms com pack**; 1 amostra com quadro > 100 ms nas duas (180,5 e 179,2 ms; um pico único nas duas sessões, não investigado); underruns 6 nas duas (acumulados; `dummy` serve só de comparação). Com o pack os símbolos dos botões continuam (capturas Xbox no rodapé do mapa e da seleção e nas pílulas da pausa).
- **Fila e upscaler automático (`launcher --run --edition bs_kr`, pack com 5 texturas removidas, 15 chaves na fila):** o host grava `.scene` (`play` no vb 618, `out` no 6764, o mesmo do roteiro sem pack); o auto registrou "song started", **nenhum lote dentro da música** e "song over" + "batch start" no mesmo segundo do Result; 8 + 7 texturas em ~3 s; o pack foi de 201 para **216** (as 5 removidas voltaram e 10 novas entraram); na música, quadro médio 16,71 ms, 1 amostra > 100 ms (133,8 ms) e 6 underruns: igual à sessão sem auto. O recarregamento no motor (`tex pack: +N new files`) não apareceu: a sessão acabou 14 s depois do lote, e ele só olha o `.added` quando a cena muda (a mesma pendência da R28).
- **Comparação com o CE (R21):** 206 texturas contra 168; 156 s do zero (download incluído) contra 158 s.

### Classe "gear" (regras v3)
O atlas do gear (um por jogo nas rotas de dump: 256x256, 41 % no BS e 51 % no CE de folga `#FF00FF`) vai sempre pelo
`avideo4`, mesmo num pack `dat2`; escolha do usuário entre Lanczos, waifu2x, mistura e IA pura (2026-12-22). Regra:
`classify` devolve `gear` quando a folga magenta opaca é >= `FILLER_MIN`. Um pack dat2 baixa também o `realesrgan`.

## Licenças
BSD-3-Clause (Real-ESRGAN, realesr-animevideov3, realesrgan-ncnn-vulkan, ncnn), CC BY 4.0 (4xTextureDAT2_otf), MIT (ONNX Runtime). Nenhum modelo NC. Nada é distribuído
pelo projeto: o launcher baixa de cada release oficial e confere o sha256 fixado em `launcher/metro_texdl.py` antes de usar (`--tex-pack` e as ferramentas ficam em `<data>/`).

### Erro de digitação "CUARENT COMBO" (Rodada 22)
No painel de recordes da seleção, a textura `475b91c892321343` (256x256) escreve "CUARENT COMBO" (texto girado, lê de baixo para cima). Correção procedural na máquina do jogador, sem dado do jogo no repo
(`game/texfix.c`: só a chave e as coordenadas): o "R" seguinte (x 137..147, y 57..60) é copiado sobre o "A" (y 62..65) na **cópia do jogo na RAM**, na primeira vez que a textura aparece com o conteúdo original
(`psp_render_set_tex_patches` / `psp_tex_copy_rect`, `psprecomp/src/render_vulkan.c`, antes do hash). Como o conteúdo muda, a textura corrigida tem outra chave (`53c47b4d33edc9c8` aqui): dump, pack e upscale
já trabalham sobre a arte corrigida, **com o pack ligado ou desligado**. Um pack feito antes da regra não tem entrada para a chave nova (a textura cai no original, sem upscale) até ser refeito; chave que não bate (outra
versão do disco) não aplica nada. Só Vulkan. Log: `tex patch: key=475b91c892321343 applied`. Medido: diferença de pixels do dump só em x 139..144, y 62..65 (alfa igual), as outras 62 texturas do dump da rota `menus` idênticas.
