# Shell de janela única, jogo como biblioteca (rodadas 36 e 37, Linux; Windows na rodada 81)

O `emotionalsense-metro-shell` (`shell/main.c`) abre **uma** janela SDL (com `SDL_WINDOW_VULKAN`) e carrega, com `dlopen`, a
biblioteca de cada edição (`libmetro_game_<edição>.so`). A biblioteca é o jogo inteiro com o runtime do `psprecomp` dentro;
`metro_game_run(api, argc, argv)` roda o jogo e **devolve** ao terminar (`game/shell_api.h`). Descarregar a biblioteca
(`dlclose`) zera o "console" daquele jogo: todo o estado estático (guest, GE, renderer, áudio, opções do host) some junto.

No Linux e no Windows o shell é o **único** caminho (Rodadas 47 e 81): o launcher compila só a biblioteca e o shell (uma compilação por edição) e "Jogar" abre o shell. O P3 segue com o executável. No Windows a biblioteca é `metro_game_<edição>.dll` e o shell `emotionalsense-metro-shell.exe` (ver "Windows" no fim).

## Como compilar e rodar

```bash
# uma pasta de build por edição; o jogo vira biblioteca, o shell é construído junto
cmake -S . -B build-ce -G Ninja -DMETRO_GEN_DIR=<gen do CE> -DMETRO_EDITION=ce_kr -DMETRO_SHELL_LIB=ON
cmake -S . -B build-bs -G Ninja -DMETRO_GEN_DIR=<gen do BS> -DMETRO_EDITION=bs_kr -DMETRO_SHELL_LIB=ON
ninja -C build-ce && ninja -C build-bs

# jogar: CE primeiro; com os dois saves, L no título leva ao CE e R ao BS
build-ce/shell/emotionalsense-metro-shell \
  --game ce=build-ce/game/libmetro_game_ce_kr.so,<data CE>  --save ce=<ms>/PSP/SAVEDATA/ULKS46190/SD.BIN \
  --game bs=build-bs/game/libmetro_game_bs_kr.so,<data BS>  --save bs=<ms>/PSP/SAVEDATA/ULKS46189/SD.BIN \
  --start ce --switch
```

Testes: `--seq ce,ce,bs,...` (cada jogo termina `--hold` vblanks depois do título; imprime RSS, threads, fds, `/proc/self/maps` e os
tempos de cada fase), `--auto-switch N` (N voltas CE → R → BS → R → CE por roteiro de botões).

## O que o `psprecomp` ganhou (todo opcional; só `psp_runtime_shutdown()` e `psp_window_adopt()` ligam o caminho novo)

| Peça | Antes | Agora |
|---|---|---|
| Threads de guest (`threadman.c`, `host_thread_create`) | nunca terminavam antes do processo | `psp_threadman_shutdown()`: marca `terminated`, acorda, cede o baton até cada uma sair pelo `check_terminated`, faz `join` |
| Thread do GE (`ge.c`) | `pthread_detach`, laço infinito | `g_ge_stop` + `pthread_join` (`psp_ge_shutdown`) |
| Threads de textura/pack/upscale (`render_vulkan.c`) | `pthread_detach`, laço infinito | `aux_spawn` guarda o `pthread_t`; `g_aux_stop` + `join` em `vk_shutdown` |
| Vulkan | `vk_shutdown` só esperava a GPU | `vk_track.h` lembra todo objeto criado e `vk_shutdown` destrói tudo, o device e a instância |
| Janela (`window.c`) | cria e destrói a janela SDL na própria thread; em `--nowindow` o thread era `SDL_DetachThread` e o `psp_window_stop()` não o esperava (corrida no `dlclose` com `--auto-switch`/`mtrace`) | `psp_window_adopt(SDL_Window*)`: usa a janela do shell, não a destrói; `psp_window_start` **sempre** guarda o thread e `psp_window_stop()` espera os threads da janela/present antes de descarregar a biblioteca |
| Áudio (`audio_hist.c`) | dispositivo SDL aberto até o fim | `psprecomp_audio_shutdown()` fecha o dispositivo e os anéis |
| Memória, arquivos, tabela de funções, cópias de quadro, `/dev/null` do log | liberados pelo fim do processo | `psp_mem_free` (inclui o módulo, 50 MB), `psp_io_reset` (arquivos e diretórios), `psp_dispatch_free`, `psp_display_free`, `psp_log_close` |

No lado do jogo (`game/`): `metro_game_run` no lugar de `main` (com `METRO_SHELL_LIB`), `crash.c` desligado (sem sinais, tee nem
watchdog que sobrevivam à biblioteca), variáveis de ambiente que o host põe com `setenv(..., 0)` são removidas ao fim,
decodificadores FFmpeg abertos pelo jogo são fechados (`metro_hle_shutdown`; as threads de fatia do FFmpeg não saíam).

## O que ainda impede (anotado para o Android, que estas rodadas não tocaram)

- **Android:** o jogo já é `SHARED` (`game/CMakeLists.txt`), mas a atividade/SDL é dona da janela e do ciclo de vida; o shell seria a
  atividade e a troca seria `dlclose`/`dlopen` dentro dela. O `psp_render_direct_suspend` já tem o caminho de perder a superfície.
- O áudio **fecha e reabre** a cada jogo (cerca de 10 ms de silêncio); deixá-lo do shell pede um callback indireto.
- O Vulkan também é recriado por jogo (instância e device). Manter instância/device no shell reduziria o tempo da troca, mas
  exige que os objetos do jogo sejam todos destruídos antes (o `vk_track.h` já os conhece).

## Medidas (PC Linux, RTX 3060, Wayland, janela real; CE e BS KR com save)

`--seq` com o título atingido pelo roteiro `120:8:6,160:2000:6` (START pula a abertura) e `--hold 60`; "shell antes" = o processo já com a janela e
sem jogo (RSS 96 MB, 13 threads, 42 fds).

| Teste | Execuções | Abrir (`dlopen`) | Desligar (`stop->back`) | `dlclose` | RSS (1ª, última) | Threads | Fds |
|---|---|---|---|---|---|---|---|
| CE x10 | 10/10 ok | 4-5 ms | 49-97 ms | 1 ms | 64 -> 81 MB | 13 -> 11 | 27 -> 24 |
| CE x30 | 30/30 ok | 4-5 ms | 48-95 ms (média 65) | 1 ms | 64 -> 94 MB (patamar) | idem | idem |
| CE -> BS -> CE, 10 vezes (30 execuções) | 30/30 ok | 4-5 ms | 42-97 ms (média 69) | 1 ms | 64 -> 93 MB (patamar) | idem | idem |

`/proc/self/maps` não guarda a biblioteca depois do `dlclose` em nenhuma das execuções (`mapped 0`): descarregar é seguro e o plano B
(`RTLD_LOCAL` com as duas carregadas) não foi preciso.

Troca L/R no título (rodada 37), `--auto-switch 5` (5 voltas CE -> R -> BS -> L -> CE, a abertura do destino pulada com `20:8:6`):

| Fase | Mín / média / máx |
|---|---|
| Desligar o jogo que sai (`stop->back`) | 42 / 54 / 66 ms |
| `dlclose` + `dlopen` | 1 + 4 ms |
| Do `metro_game_run` ao título do destino (`start->title`) | 799 / 938 / 973 ms |
| **Troca inteira (decisão de sair -> título do destino)** | **996 / 1012 / 1036 ms** |

Sem a abertura pulada (a primeira execução do `--seq`, START em 120) o jogo chega ao título em cerca de 2,6 s; com START em 20 chega em
cerca de 0,95 s (START em 3 é cedo demais: o jogo termina). As trocas deixam o `SD.BIN` dos dois jogos com o mesmo md5.

Vazamentos achados e fechados no caminho (cada ciclo crescia 14 MB de RSS, 3 threads e 4 fds): módulo de 50 MB (`psp_mem_map_module`), diários
do alto FPS e do overlay (`xf_init`), tabela de funções, cópias de quadro, anéis de áudio, FIFO do vídeo, ATRAC abertos, arquivos e
diretórios do guest, `/dev/null` do log e três threads de fatia do FFmpeg no decodificador de vídeo. Achados com
`LD_PRELOAD=libc_malloc_debug.so.0 MALLOC_TRACE=<arq>` mais `mtrace()` no shell.

## Abertura pulada e indicador (continuação da rodada 37)

- O destino de uma troca (`skip_opening` em `shell_api.h`) recebe START por dois vblanks a cada dez, a partir do vblank 6, **até a cena do título**
  (`dialog.c`, filtro do pad), com prazo no vblank 900 (log `skip:`). Vale nas duas direções. Nenhum START cego num vblank fixo.
  Chega ao título em cerca de 0,77 s; **7 a 9 quadros do vídeo** ainda são convertidos antes do START valer (o filme começa em torno do vblank 1;
  pulsar mais cedo, em 2, subiu para 10-11 quadros e atrasou o título). O CE não tem telas extras antes do título nas medições.
- Com a troca ligada o título mostra `[R1] Black Square` no canto inferior direito (CE) ou `[R1] Clazziquai Edition` no canto superior direito
  (BS); o símbolo segue `--buttons` (R1, RB, R); branco com sombra no BS, escuro com halo no CE.
- **Transição (2026-12-14):** ao apertar R1 o título escurece até o preto em 15 vblanks (0,25 s, `FADE_FRAMES` em `game/dialog.c`), o jogo não recebe botões nesse tempo e só então pede a troca; o jogo seguinte fica preto até o título (como antes) e clareia em 15 vblanks. Só imagem: o psprecomp não tem volume geral, então o som do título corta na troca. Medido com `EMOTIONALSENSE_SHOT_OVERLAY=1`: brilho médio 0 -> ~165 no título do CE e ~45 -> 0 no do BS.
- **Botões automáticos na troca (2026-12-14):** cada biblioteca começa sem controle visto (`psp_window_pad_kind` = 0), então o estilo `auto` voltava a PlayStation até o primeiro botão. O jogo devolve ao shell o estilo resolvido (`metro_shell_api.pad_style`) e o próximo começa com ele (log `buttons: auto starts as ...`).
- **Link Disc** (R75): o item Link Disc do menu de título, no CE ou no BS, faz o shell carregar o Black Square até o título do Link Disc; ver `docs/link-disc.md`.
- **R1 troca nos dois sentidos** (2026-12-14, pedido do usuário; antes L levava ao CE e R ao BS). L fica com o jogo.
- No título do CE a versão fica no canto inferior esquerdo, acima de "Press [SELECT] for options".
- `--auto-switch 5` final: troca inteira 821 / 829 / 849 ms (mín/média/máx), desligar 42-62 ms, jogo novo até o título 756-793 ms.

## Abertura escondida, crash e launcher (rodadas 36/37 continuação e 39)

- **Abertura escondida.** Enquanto `skip_opening` vale e a cena não é o título (`metro_skip_active()`, `dialog.c`), o overlay da janela pinta tudo de preto
  e o áudio do filme (`hle_MpegAtracDecode`) sai mudo; ao chegar no título volta ao normal. Os 7 a 9 quadros do filme continuam sendo convertidos
  (o log `skip:` os conta), só não chegam à tela. A troca não piorou (média de 836 ms em `--auto-switch 5`, antes 829).
- **Relatório de crash ligado no shell.** `es_crash_shutdown()` (`crash.c`) desfaz o que `es_crash_init` fez antes do `dlclose`: o watchdog (variável de condição,
  `pthread_join` sem esperar o segundo), as threads do tee (o `dup2` devolve o fd 1/2 e o pipe dá EOF), os handlers de sinal, o `sigaltstack` e os ganchos de log/HLE/miss.
  Um crash em qualquer jogo escreve `crashes/crash-*.txt` na pasta da edição que rodava (`edition:` no cabeçalho) e o processo morre como antes.
  Medido com `EMOTIONALSENSE_METRO_CRASH_TEST=segv` e `hang` nas duas edições, pelo shell.
- **Argumentos do shell para o launcher:** `--game-arg KEY=ARG` (repetível, só para aquele jogo: `--edition`, `--tex-pack`), `--fullscreen on|off|auto`
  (auto: tela cheia só no gamescope), `--window LxA`. Códigos 75 ("abrir o launcher") e 76 ("reiniciar") do jogo saem como código do shell.
- **O que o jogo-no-shell não faz igual ao executável (anotado):** a janela é do shell, então o ícone, o título e a escala automática do jogo não valem
  (o launcher passa 2x se a escala é "auto") e `--fullscreen auto` não lembra o último estado; só o renderer Vulkan (`auto` ou `vulkan`) abre pelo shell;
  o upscaler automático de texturas roda só para a edição escolhida no launcher.


## "Restart the game" dentro do shell (rodada 46)

- No diálogo de opções, Restart (Sim) escurece a tela (`FADE_FRAMES`, 0,25 s), o jogo devolve `METRO_RUN_RESTART` (14, `shell_api.h`; `metro_shell_mode`
  em `dialog.c` decide entre isso e o código 76) e o shell roda **a mesma edição** de novo: mesmo processo, mesma janela. O reinício usa a abertura curta
  (`skip_opening`, como a troca R1): o jogador já viu a abertura e o título volta em cerca de 0,8 s, com o fade de entrada. Fora do shell (executável solo,
  Windows) o código 76 segue para o launcher.
- **Opções novas valem.** O shell tem `--config <raiz>` (repassado ao jogo; o launcher o passa também no executável solo): é a pasta do `launcher.json`
  que o host lê e o diálogo grava (`cfgdir` em `host.c`). No CE a pasta de dados já era a raiz; no BS (`--data <raiz>/editions/bs_kr`) o diálogo gravava
  num arquivo da edição que o launcher não lê, então uma opção mudada no BS não voltava no reinício (nem no solo). Agora as duas edições leem o da raiz.
  No primeiro reinício o shell deixa de repassar as 12 opções do diálogo (`--speed --fever --score --unlock-all --buttons --confirm --key-match --green-notes
  --high-fps --tex-pack --tex-filter --audio-buf`, de `--` e de `--game-arg`) e apaga as variáveis `EMOTIONALSENSE_METRO_*` delas, porque o host dá a
  precedência CLI > env > launcher.json. Limite: o `--tex-pack` do launcher (que aponta para uma pasta desativada se o pacote está pela metade) também
  cai; o `tex_pack` volta como `on`/`off` do `launcher.json`.
- O roteiro de teste (`EMOTIONALSENSE_METRO_SCRIPT`, `--script`) vale só para a primeira execução; a reiniciada é jogada à mão ou termina por `--frames`.
- Teste: `scripts/check_shell_restart.sh` (CE e BS).

## Linux: só a biblioteca (rodada 47)

- **Uma compilação.** `step_compile` (`launcher/metro_pipeline.py`) roda `cmake -DMETRO_SHELL_LIB=ON` e compila `emotionalsense-metro` (a biblioteca) e `emotionalsense-metro-shell`
  numa pasta só (`<edata>/build`); o executável do jogo não existe mais no Linux. Medido (CE, `-j16`, do zero): antes executável 35 s + biblioteca e shell 67 s = **102 s**; agora **47 s**
  (BS 34 s). Windows igual (executável).
- **Um jogo só.** O shell abre com um jogo (sem troca; o `[R1]` não aparece, o `switch_enabled` é 0) e também sem save ainda (primeiro boot: o jogo cria o `SD.BIN`; a troca fica ligada
  só se, ao abrir, os dois saves existem). O shell escolhe a edição inicial; o launcher passa a escolhida, ou a primeira pronta.
- **Renderers.** O shell lê `--renderer` (depois de `--`) ou `EMOTIONALSENSE_METRO_RENDERER`: `software` e `null` abrem janela comum (sem `SDL_WINDOW_VULKAN`) e o `psprecomp` usa o renderer SDL na
  janela adotada (o mesmo ramo de quando o Vulkan falha); os demais (`auto`, `vulkan`) pedem uma janela Vulkan e, se o SDL não conseguir (sem driver, `SDL_VIDEODRIVER=dummy`), o shell
  cria uma comum. Medido com janela real: `software` e `vulkan` com CE sem save, BS e os dois com `auto`, todos terminaram em `--frames` (rc 10).
- **`--nowindow`.** Equivale ao executável: o shell não abre janela nem inicia o SDL, carrega uma biblioteca, e o jogo abre a própria janela (e o dispositivo Vulkan); o código de saída
  do shell é o do jogo. É o que `metro_config.game_cmd` usa para o despejo de texturas do launcher, `--compress-textures` e `scripts/check_scripts.sh` (rotas `null`/`software`/`vulkan`).
  O thread da janela é sempre esperado no `psp_window_stop()` (Rodada 52): 20 trocas com `--nowindow` e `LD_PRELOAD=libc_malloc_debug` terminam com `rc=0`, sem o crash de `present_main`/`dlclose`.
- **Renderers `null`/`software`.** Só `software` usa o renderer SDL; com `null` o thread `psp_present` não cria renderer/textura nem faz `SDL_UpdateTexture`/`SDL_RenderPresent` (só a janela/input continua), o que tirou ~3 p.p. de CPU do `null` no título/seleção/música. O `software` continua com o caminho SDL.
- **Tick do host e arenas.** O **host do Metro** define `EMOTIONALSENSE_HOST_TICK_US=2000` quando o usuário não definiu (400 µs continua sendo o padrão do `psprecomp`, para o P3 não mudar; a variável aceita 400..5000), ~0,4 p.p. de CPU a menos; o shell limita as arenas do glibc a 4 (`mallopt(M_ARENA_MAX, 4)`), levando o patamar do `--auto-switch 10` de ~108 para ~73 MB com 3 repetições.
- **`--game KEY=LIB<US>DATA[<US>MS]`:** o separador é `\x1f` se aparecer em LIB (o launcher sempre o usa), senão a vírgula de antes.
- **Devbridge** (Steam Deck): `push` leva `bin/libmetro_game_<ed>.so` e `bin/emotionalsense-metro-shell`; o `run-dev.sh` abre o shell com `--fullscreen auto` e as opções depois de `--`.

## Windows (rodada 81)

Mesma ideia do Linux; o que mudou, e o que **não vale** do mecanismo do Linux:

- **Biblioteca e shell.** `game/CMakeLists.txt` (`METRO_SHELL_LIB`) e o alvo `shared` do kit (`make_kit.py`: `lib_format` `metro_game_%s.dll`, `shared_ldflags` só `-shared`, sem `-Bsymbolic` nem
  `--no-as-needed`, que são do ELF) geram a DLL e o shell. A DLL exporta **só** `metro_game_run` (`METRO_EXPORT` em `game/shell_api.h`): com um `dllexport` o linker
  deixa de exportar todo o resto (o código gerado tem milhares de símbolos, o limite da DLL é 65535). SDL2, FFmpeg e winpthreads são DLLs compartilhadas: uma instância por processo.
- **Camada do shell** (`shell/main.c`): `LoadLibraryExA(caminho absoluto, LOAD_WITH_ALTERED_SEARCH_PATH)` procura as DLLs vizinhas (FFmpeg, winpthreads) na pasta da própria DLL do jogo;
  o `SDL2.dll` já carregado pelo shell é reaproveitado pelo carregador (mesmo nome). `FreeLibrary` descarrega; "mapped" usa `GetModuleHandleA` (0 depois de descarregar). O relógio é o
  `QueryPerformanceCounter`, o mesmo de `host_monotonic_seconds` (o jogo carimba `start_s`/`stop_s` com ele). `setenv`/`unsetenv` viram `_putenv_s` (a CRT é a UCRT compartilhada, o jogo vê o mesmo ambiente).
  Contadores de RSS, threads, fds e `mallinfo2` são do Linux: no Windows imprimem 0/-1.
- **O que não vale do Linux: a janela feita pela thread principal do shell.** Uma janela Win32 pertence à thread que a criou, e mudá-la de outra thread (a thread de janela do jogo põe o
  título e o estado de tela cheia da janela adotada: `SDL_SetWindowTitle`, `SDL_SetWindowFullscreen`) é uma mensagem enviada à dona, que precisa estar bombeando mensagens. A thread principal do
  shell roda o jogo e depois fica em `psp_window_start` (`SDL_Delay`), sem bombear: o jogo travava antes do primeiro vblank. **Evidência (Wine 11, `x86_64-w64-mingw32` UCRT, DLL e shell feitos pelo kit
  do Windows):** com a janela criada pela thread principal, `EMOTIONALSENSE_METRO_LOG` e `fprintf(stderr)` temporários em `window_main` pararam em `SDL_SetWindowTitle` (driver `windows`) e o
  relatório de hang (`crashes/`) saiu aos 20 s com `vblank: 0`; com `--nowindow` (o jogo faz a própria janela) funciona. Correção só no shell: no Windows uma thread do shell (`window_owner`) faz o
  `SDL_Init`, cria a janela, bombeia (`SDL_PumpEvents` a cada 2 ms) durante toda a sessão e a destrói; as threads do jogo continuam lendo os eventos da fila do SDL. Sem mudança no `psprecomp`.
- **Relatório de falhas** (`game/crash.c`): `es_crash_shutdown` no Windows devolve o `SetUnhandledExceptionFilter`, o `signal(SIGABRT)` e o `_set_abort_behavior` anteriores e termina a thread de watchdog
  (um evento no lugar do `Sleep`, `SetEvent` + `WaitForSingleObject`). O **tee** de stdout/stderr **não** é iniciado dentro do shell no Windows (o EOF do pipe e o `join` da thread do tee não foram provados lá;
  o PR #24 foi justamente um travamento ali); as linhas do log do `psprecomp` continuam entrando no relatório pelo gancho, só o texto solto do `printf` fica de fora. `PeekNamedPipe` não volta.
- **Medido no Wine, não no Windows** (`--auto-switch 10`, Z: com a pasta de dados copiada, renderers `null` e `vulkan` pela `winevulkan`): 21 execuções e 20 trocas CE <-> BS sem falha, `mapped 0` em todas, troca inteira
  cerca de 0,8 a 1,0 s; "Reiniciar o jogo" (código 14) dentro do shell, com as opções novas lidas do `launcher.json` na segunda execução. Wine não é Windows: a VM continua sendo o teste.

