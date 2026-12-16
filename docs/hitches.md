# Hitches da música (Rodada 52, investigação)

Rota `song_ce` (Arcade 4B, primeira música, autoplay, 7600 vblanks), renderer `null`, Janela/PC; logs do jogo com
`EMOTIONALSENSE_METRO_LOG=1 PSPRECOMP_TRACE_IO=1 EMOTIONALSENSE_METRO_TRACE_MPEG=1`.

## O que apareceu

| Hitch | Onde | `perf.log` | Log do próprio jogo | I/O em volta |
|---|---|---|---|---|
| Início da música | ~s 12–13 (`perf[13]`) | fps 42, `frame_ms` máx. **239,88 ms**, `switches/s` 11.781, underrun +1 | `[TIME CHECK:MainGame - Start] : 0.200000 sec` e `[TIME CHECK:MainGame] : 0.298000 sec` | `io: read fd 6` 16×64 KB (~1,0 MB) de `stream.tpa`, `open stream.tpa`; MPEG já em 30 AU/s |
| Result | ~s 117–118 (`perf[118]`) | fps 56, `frame_ms` máx. **332,90 ms**, underrun +1 | `[TIME CHECK:Result] : 0.305000 sec` | `io: read fd 3` 6 blocos (~670 KB) de `data.tpa` + `stream.tpa` 64 KB; `[Memory Info]` antes |

`perf[13]` e `perf[118]` são os únicos frames > 50 ms fora do boot/troca de cena; a janela estável tem 3 underruns, os
outros 2 são esses dois hitches (total 5 na corrida).

## Causa

- **Não é o BGA/MPEG:** no início da música o `mpegrate` já está em `avcau=30 decode=30 csc=60` por 60 vblanks; o
  travamento é a inicialização síncrona da cena `MainGame` (o `TIME CHECK` do jogo, ~0,30 s, bate com o frame máximo).
  O BGA termina bem antes do Result (~vblank 6900) e o `perf` fica em 60 fps até lá.
- **Não é o renderer:** os mesmos hitches aparecem em `null` e Vulkan (ver `PERF.md`, seção 3); o `null` agora nem
  chama `SDL_RenderPresent`.
- **Não é o disco:** são ~1,0 MB (início) e ~0,67 MB (Result) de leituras de `stream.tpa`/`data.tpa`, já em page cache;
  o tempo está no processamento do jogo (carregar chart/áudio/recursos da cena), não em `read()`.
- **`--high-fps`/VI não interfere:** o mesmo padrão existe com `--high-fps off`.

## O que faria diferença (não feito)

Antecipar o carregamento síncrono do jogo: iniciar a leitura/parse do pacote da música ainda na seleção (para o
`MainGame`), e os recursos do Result durante os últimos segundos da música; ou sobrepor o setup a um frame de
transição. Isso exige mexer nos ganchos de carregamento do jogo (ou reestruturar o I/O do host para ler adiante os
blocos que serão pedidos), com risco de mudar timing de notas/áudio; não há correção segura só no host. No Android o
mesmo hitch é muito maior (807–914 ms) e o `data` está em FUSE; testar armazenamento interno continua como primeira
hipótese lá. Os underruns isolados de menu (2 no título, 4 na seleção) não foram investigados.

## Rodada 56 — P2: acordar o stream feeder e caminhos rápidos no carregamento; P3: causa e limite

### P2 — o que realmente esperava no `MainGame - Start` e no `Result`

O `TIME CHECK` de 0,200 s (`MainGame - Start`) e 0,296 s (`Result`) não era só CPU do carregamento: o
**stream feeder** (`stream_sound_poll_thread`) dorme `sceKernelDelayThread(100 ms)` (ou 10 ms) entre lotes, e o
carregamento espera o próximo lote. Limitar só os sonos longos desse thread a **1 ms**
(`EMOTIONALSENSE_STREAM_POLL_US`, padrão 1000; `0` restaura o comportamento antigo — `src/hle/threadman.c`,
`hle_DelayThread`) remove quase toda a espera. Medido em `song_ce_cross3`/autoplay (CE, 8000 vb) e
`bs_arcade4b_cross_play` (BS, 7200 vb), `--renderer null`:

| | CE antes (QA) | CE depois | BS antes (`song_bs_repro1`) | BS depois |
|---|---|---|---|---|
| `MainGame - Start` | 0,200 s | **0,010 s** | — | — |
| `MainGame` total | 0,298 s | **0,059 s** | — | — |
| `Result` | 0,296 s | **0,021 s** | — | — |
| frame máx. início (perf) | 238,71 ms | **110,45 ms** | 182,70 ms | **156,30 ms** |
| frame máx. Result | 328,23 ms | **41,18 ms** | 328,13 ms | **50,12 ms** |
| frame máx. retorno à seleção | ~s133 | **sem hitch >34 ms** | 188,44 ms | **178,05 ms** |

Além disso, dois caminhos rápidos no host (`game/hitch.c`, CE `0xFA700`/`0xE8048`, BS `0x10660C`/`0xF4178`):
`memset` do convidado para blocos ≥1 KiB e o decodificador LZO1X do convidado (o mesmo `lk_lzo1x_decompress` do
`linktpk.c`) decodificando direto na memória do convidado. Em `--renderer null`, o perfil de 1 ms mostra o
restante do carregamento em AES, VFPU, cópias e acessos de memória do jogo.

**O que ainda sobra (não corrigido):** o frame do `MainGame` ainda tem **110 ms (CE) / 156 ms (BS)** e o retorno do
Result à seleção no BS ainda tem **178 ms** (baseline 188 ms); são trabalho síncrono do jogo. Para zerar isso é
preciso antecipar o carregamento na seleção/transição (ganchos do jogo) ou mais caminhos rápidos (AES/VFPU);
não é uma espera de host. O `s3` (152–170 ms) é o carregamento de título/seleção, fora do P2.

### P3 — underruns da abertura: causa e tentativas

A abertura BS tem **19 underruns** no canal 1 (ATRAC3+ do `1.pmf`; CE: 6). `Trace_AUDIO`/`Trace_MPEG` mostram
`GetAtracAu` devolvendo `NO_DATA`/`SHORT` e o jogo chamando-o a 40–60/s (normal 23/s) enquanto `frame_ms` fica em
16,68 ms e `hold_max_ms` ≤1,2 ms: o áudio do filme fica sem AU porque o FIFO de 1 MiB (vídeo+áudio) só libera
espaço conforme o vídeo é consumido; `RingbufferPut` entrega ~64 KiB (~6 AUs ≈ 276 ms de áudio) por vez.

- Orçamento de FIFO 4 MiB (leitura adiantada): 19→1 underruns, mas o título vem em **110,7 s** em vez de 125,6 s
  (o leitor do jogo chega ao EOF ~15 s antes e encerra o filme).
- 4 MiB + trava de cauda (`remaining+1 MiB`): 19→1 underruns, mas o título **não aparece** (preso no fim do filme).
- `stream_sound_poll` limitado a 1 ms não muda os 19 underruns (não é o feeder de áudio do filme).

### Solução (Rodada 57) — pré-carga só do áudio da abertura

`hle_djmax.c` lê `movie/1.pmf` numa thread própria e demuxa **só o áudio** (ATRAC3+) para um FIFO do host. O leitor e
o ringbuffer do jogo continuam lendo/decodificando o arquivo como antes; o `GetAtracAu` serve do FIFO do jogo quando
há AU e cai no FIFO pré-carregado quando o do jogo ainda está vazio (contadores de duplicata mantêm os dois em
sincronia). Assim o EOF e o tempo de título continuam os do jogo, e o PTS vem dos mesmos PES, pelo mesmo
`ts_take`/`ts_interp_next`. Só ativa quando o tamanho do stream é o do `movie/1.pmf` (abertura; BGA de música não
ativa). No fim do áudio da abertura o canal 1 é aposentado com `psp_audio_channel_stop(1)` quando o `GetAtracAu`
devolve `NO_DATA` — sem isso sobrava um underrun de fim de filme.

| | antes | depois |
|---|---|---|
| BS abertura (canal 1) | 19 underruns | **0** |
| CE abertura (canal 1) | 6 underruns | **0** |
| BS título | vb 7535 | **vb 7534** |
| CE título | vb 6853 | **vb 6852** |

Áudio: mesmos `blocks`/`mean_dBFS` (BS 2705, −20,6 dBFS; CE 2461, −21,7 dBFS; `silence=0` no canal 1). Sobram só
2 underruns de **fim de execução** nos canais 2/8 (título) no último vblank do run (BS vb 9000; CE vb 7200), artefato
de encerramento do teste, não da abertura. Rotas de BGA (`bs_arcade_2b_play`, `arcade_2b_play`) passam sem ativar a
pré-carga.

### P2 residual — o que sobrou (Rodada 57, perfil de 1 ms)

- **CE `MainGame` (~110 ms):** o perfil mostra `AES` (`0xE4398`/`0xE4148`), `VFPU` (`sv_q`/`lv_q`/`vfpu_regs`),
  cópias do convidado (`0xFA644`) e o LZO do host, mais ~40 ms de espera em futex do baton enquanto outras threads
  do jogo carregam. `MainGame - Start` já é 0,010 s; o resto é trabalho síncrono do jogo.
- **BS retorno à seleção (~178 ms):** o frame de 180 ms tem 90 amostras, 82 na thread principal do jogo, quase todas
  no carregamento (`psp_read32` 15, `0xF15FC` 12, `psp_write32` 9, LZO do host 8) — não é espera de host.
- Não há caminho rápido de host que resolva isso sem redirecionar o carregamento do jogo (antecipar na seleção ou
  dividir entre frames); AES/VFPU do convidado estão em funções chamadas por `psp_call_guest_fn`/mesma TU, fora do
  `--wrap`.

### P2 residual — experimentos da Rodada 58 (sem ganho; nada enviado)

- **Forçar inline dos acessores de memória** (`psp_read32`/`psp_write32`... em `mem.h`): o código gerado realmente chamava
  as cópias out-of-line; com `always_inline` as chamadas sumiram, mas o tempo não mudou (CE `MainGame` 0,070 s vs
  0,058–0,059 s; frame máx. 112 vs 110 ms); o custo está nos testes de faixa/cópias e no trabalho do jogo, não na
  chamada. Revertido.
- **Tuning do cap do stream feeder**: 1 ms continua o melhor (10 ms: `MainGame` 0,058 s, `Result` 0,030 s,
  frame 110,27 ms; 1 ms: 0,058–0,059 s, `Result` 0,021–0,030 s, frame 110,45 ms). Mantido 1 ms.
- **Pré-carga/ganchos**: o carregamento do `MainGame` (CE) e do retorno à seleção (BS) é AES/VFPU/cópias do
  convidado + LZO do host; o AES do convidado está em funções chamadas por `psp_call_guest_fn`/mesma TU e o carregamento
  é síncrono.

### (a) AES/TPA no host (Rodada 58)

- `psprecomp`: novo `psp_set_guest_call_hook` (chamado por `psp_call_guest_fn` antes de entrar no convidado; `NULL` por
  padrão, sem efeito no P3). `game/hitch.c` instala o hook e intercepta as chamadas de Rijndael do leitor TPA:
  CE `0xE31B0(ctx, in, out, len)` (buffer inteiro, modo 0/ECB) nos retornos `0xDFEE8`/`0xE03B0`/`0xE083C`, e BS
  `0xF1964(ctx, in, out)` por bloco de 16 B nos retornos `0xF1E10`/`0xF1F10`. O AES-128-ECB roda no host com o
  `libavutil` e a chave TPA do EBOOT (CE `0x12D3CC`, BS `0x139108`); qualquer modo/geometria/ponteiro fora do esperado
  cai na rotina do convidado.
- **Verificação exata:** `EMOTIONALSENSE_VERIFY_AES=1` roda o convidado e o host sobre o mesmo buffer e compara byte a
  byte: CE 8 registros (12.752 a 1.302.592 B) e BS 8 blocos, **bad=0**.
- **Gate para não mudar o timing das rotas:** o host AES só atua em `scene==25` (jogo), `scene==12` vindo do Result
  (`prev==26/29`) e, no CE, também na primeira seleção (as rotas CE não dependem do tempo dela; as do BS dependem, então
  a seleção inicial do BS fica com o convidado). `EMOTIONALSENSE_HOST_AES=0` desliga tudo.
- **CE (rota completa, null):** o hitch da seleção (`perf[11]`) caiu de **~115 ms para 49,6 ms** (rollback: 140,6 ms);
  `MainGame` (`perf[13]`) ficou em 72,1 ms (inalterado: não há AES no carregamento do MainGame; é VFPU/cópias + espera
  de baton); `Result` 41,0 ms; `MainGame - Start` 0,011 s; rota até Result completa.
- **BS (rota completa, null):** `perf[9]` 101,8 ms (seleção inicial, gate off), `perf[11]` 157,0 ms (MainGame),
  `perf[113]` 51,5 ms (Result), `perf[115]` 181,0 ms (retorno à seleção) — **inalterados**. O hook confirma hits no
  retorno à seleção (vb 6764), mas o AES do BS é só ~15 ms dos 181 ms (perfil: `0xF15FC`/`0xF13D8`); o resto é
  `psp_read32/write32`, LZO do host e parsing do convidado.
- `ctest` 9/9 CE/BS; `check_scripts` `arcade_2b_play`, `bs_arcade_2b_play`, `buttons_auto`, `bs_buttons_footer` PASS;
  `bad_mem=0`.
- **Próximo — (b):** pré-carga do `MainGame` na cena de seleção (CE/BS) e/ou do retorno à seleção durante o Result;
  o AES sozinho não resolve o MainGame nem o retorno BS.
