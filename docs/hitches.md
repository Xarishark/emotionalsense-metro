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

**Não enviado.** O próximo passo é pré-carregar/demuxar só o áudio do filme antes do leitor do jogo (ou corrigir o
fim do filme para tolerar a leitura adiantada); qualquer uma das duas exige rodada própria.
