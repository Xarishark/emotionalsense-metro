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
