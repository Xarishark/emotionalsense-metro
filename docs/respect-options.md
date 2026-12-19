# Opções Respect (CE-KR, ULKS-46190)

Três recursos opcionais, independentes. O host sozinho tem todos com padrão `original` (comportamento idêntico ao jogo base);
desde a Rodada 66 o launcher (PC e Android) parte de `respect` para Fever e Pontuação e mantém Velocidade `original`.
**Club Tour / Missão sempre roda `original`**, qualquer que seja a opção.

**Black Square (R71).** O Fever do BS é um **effector** da tela de seleção (triângulo), global em `0x1ACDF4`: 0 = OFF (sem Fever
nenhum: o medidor interno até sobe, mas `Fever+0x195` = 1 e nem o botão dispara), 1 = x5 (manual), 2 = AUTO x5 (o do jogo), 3 = x7
(carregado segurando). Um save novo vem em OFF. Com `--fever respect`:
- **x5:** o host aperta o botão pelo jogador (`Fever::Tick` `0x64D98` → `0x63704`), como no CE.
- **AUTO x5:** vale o auto do próprio jogo. O gatilho não serve aqui: nesse modo o jogo não marca o nível pendente (`Fever+0x48`) e o
  Fever ficava em x1 (medido). O auto do jogo pede um medidor maior por nível (`+0x52`: 50/120/180/240/300) que o botão (`+0x50`:
  50/70/130/200/240), nas linhas de 22 bytes a partir de `Fever+0x4C`; o host copia a coluna do botão sobre a do auto.
- **x7:** também dispara sozinho (`0x63704` desvia o x7 para o início próprio dele, `0x631C4`); medido com um save real: níveis 1 a 7.
  No CE o x7 continua manual (o gatilho dele não tem esse desvio; não medido).
- **OFF** continua sem Fever. O botão é sempre ×.

Rota de regressão: `bs_fever`.

| Opção | Valores | CLI do host | Variável de ambiente | Chave em `launcher.json` |
|---|---|---|---|---|
| Velocidade | `original`, `respect` | `--speed` | `EMOTIONALSENSE_METRO_SPEED` | `speed` |
| Fever | `original`, `respect` | `--fever` | `EMOTIONALSENSE_METRO_FEVER` | `fever` |
| Pontuação | `original`, `respect` | `--score` | `EMOTIONALSENSE_METRO_SCORE` | `score` |
| Desbloqueio | `on` (padrão), `off` | `--unlock-all` | `EMOTIONALSENSE_METRO_UNLOCK_ALL` | `unlock_all` |

As três opções só do Black Square (abertura analógica, tecla errada, notas verdes) estão em [bs-play-options.md](bs-play-options.md).

Precedência: CLI > variável de ambiente > `launcher.json` > padrão (`original` para Respect no host cru, `on` para Desbloqueio). Valor inválido é ignorado com aviso no log. O launcher grava o dicionário completo, então escolhas explícitas antigas — inclusive `original` — são preservadas; os padrões novos (`fever`/`score` = `respect`) valem para instalações novas ou chaves ausentes.
O launcher (CLI `--speed/--fever/--score/--unlock-all`, combos "Speed/Fever/Score" e caixa "Unlock all songs & items" no GTK) repassa os valores ao host.

## Auto Velocity (`--speed respect`)
- A velocidade é escolhida em décimos (1,0 a 7,0) e ajustada em passos de 0,1 com **L/R** durante a música.
- A velocidade efetiva da pista é normalizada pelo BPM base da música:
  `alvo = escala_base * (v / 10) * (100 / BPM)`. Mudanças de BPM durante a música mantêm a razão.
- O valor escolhido fica em `<data>/metro_speed.json` (a opção de velocidade do jogo, no `SD.BIN`, só recebe o índice válido mais próximo).
- **Seleção de música (R25):** L/R também andam de 0,1 em 0,1 (antes 0,5 em 0,5, os índices nativos). O jogo chama `0x000B18D0(obj, dir)` (L com `dir != 0`) para dar um passo do índice; o Respect deixa o passo nativo rodar e depois avança `g_v` em 0,1 e grava de volta o índice válido mais próximo (o `SD.BIN` fica legal). O seletor do canto superior direito (barra com os pilares L/R, a caixa "3.0x" e os dígitos) e o rótulo "SPEED x 2.0" da música **mostravam o índice nativo (0,5 em 0,5)**: foi o que o usuário via na música, embora a velocidade real já andasse de 0,1 (log `tgt=`). No Respect o `psprecomp` não desenha essas peças (`psp_render_set_hide_rules`: a barra `0xb68b...`, a moldura `0x10f5...` e os dígitos `0x4939...` da seleção, os dígitos `0x2a4a...` da música) e informa onde o jogo as desenharia em cada quadro (`psp_render_hide_seen`: caixa e alpha; as posições valem para o quadro exportado, por isso seguem a animação). O host desenha o seu (`speed.c`): barra, pílulas L/R com o rótulo do estilo de botão (L/R, LB/RB, L1/R1), caixa com o décimo ("2.1x") e os dígitos "2.1" da música, em Noto Sans Bold, com as medidas lidas das texturas do jogo. O modo Original não esconde nada. `EMOTIONALSENSE_DRAW_TRACE=x0,y0,x1,y1` lista as chaves/retângulos das texturas desenhadas numa região (para achar novas peças). Na música o passo já era de 0,1.
- **Pausa (R45):** o slider "SPEED SLIDER" da tela de pause andava um índice nativo por toque (0,5 em 0,5 até 4.0x, depois 1,0 em 1,0) e a velocidade real não seguia o Respect (ao voltar para a música ficava `g_v`). O caminho: o objeto do slider fica em `MainGame + 0x349A0` (BS `+0x34A6C`), o valor (índice 0..10, com volta por 0,5x) em `+0xB4`. A atualização por quadro do widget (CE `0x0005927C`, BS `0x00071C28`) chama o passo de L/R (CE `0x00059864`, BS `0x000718A4`) **dentro do mesmo arquivo gerado**, onde um `--wrap` não alcança; por isso o host embrulha a atualização (`METRO_FN_PAUSE_SLIDER_UPDATE`), só em Respect, em MainGame e com o ScorePlayer pausado (estado 2): lê a direção pelo índice que o jogo deixou, avança `g_v` em 0,1 (limites 1,0..7,0, sem a volta por 0,5x), regrava o índice válido no widget e aplica o alvo no Panel (passos de 0,1 quase sempre mantêm o índice, então o empurrão do jogo, `0x00042400`/BS `0x00059D9C`, não viria). A caixa do slider usa os mesmos dois sprites da seleção (moldura e dígitos, chaves em `METRO_SPEEDUI_*`), em outro lugar da tela: duas regras de ocultação a mais (`METRO_SPEEDUI_PAUSE_*_RECT`) e a caixa do host mostra `g_v` com os décimos (dígitos brancos no CE, vermelhos `#A53431` no BS). Log `speed: pause R|L -> AV ...`. Com `original` nada muda. Rotas `speed_pause` e `bs_speed_pause` (R R R L = +0,1 +0,1 +0,1 -0,1).
- Com Fever `original`, a aceleração do Fever soma +0,5 ao valor escolhido e é desfeita ao fim do Fever.

## Auto Fever (`--fever respect`)
- O Fever dispara sozinho quando o medidor enche (`READY` = 1), **sem o desconto do Auto Fever nativo do CE**, e pode acumular até x5; impede também a aceleração da pista nos níveis altos (inclusive o restaurar da velocidade ao terminar).
- Se o jogo desabilita o Fever no modo/equipamento atual (ou é Club Tour), ele continua como no jogo. Com `--fever original` nada muda (nem o Auto Fever que o jogo oferece pelo menu).
- **Onde está o desconto (CE, medido na Rodada 35):** a flag `Fever+0x166` manda `0x0004BAA8` para `0x0004BAE4` em vez de `0x0004D264` (o caminho do botão). O `0x0004BAE4` limita o nível a 2 (x3, `slt` em `0x0004BBC4`) e lê o medidor da coluna `+78` da tabela por nível (stride 22 a partir de `Fever+0x4C`: 50 / 120 / 250 / 300 / 400); o caminho do botão vai até o nível 4 (x5) e usa a coluna `+76` (50 / 80 / 130 / 200 / 270). O ganho por julgamento (`+72`) é o mesmo nos dois. Medido, mesma rota: flag nativa `max` 50 -> 120 -> 250, nível 2 no máximo; por botão/trigger `max` 50 -> 80 -> 130 -> 200 -> 270, nível 4.
- **Solução (CE-KR):** `Fever+0x166` fica 0 e o host envolve `Fever::Tick` (`0x0004C774`, `METRO_FN_FEVER_TICK`): quando `READY` = 1 chama o mesmo `0x0004BAA8` do botão, antes do Tick original. Não depende de entender o desconto inteiro. A BS segue com a flag nativa (`METRO_FN_FEVER_TICK` só existe no `ce_kr.h`) e, desde a Rodada 66, **nunca ativa Auto Fever**: o comportamento nativo não é confiável, a opção fica oculta nos menus e o host do BS força `original` (`METRO_HAS_FEVER=0` em `game/editions/bs_kr.h`) depois de ler JSON, ambiente e CLI.
- Trace: `EMOTIONALSENSE_METRO_TRACE_RESPECT=1` (`fev(... lvl=<0..4> cur/max)`); `EMOTIONALSENSE_METRO_POKE` aceita várias escritas separadas por `;`. Rota `respect_fever` da `check_scripts.sh` (autoplay + POKE da tabela de ganho, só para encher o medidor logo) prova o nível 4.

## Pontuação Respect (`--score respect`)
- `pontos = round(1.000.000 * soma / (100 * n))` em inteiros de 64 bits, com pesos `MAX 100%` = 100, `90%` = 90, ..., `10%` = 10, `1%` = 1, `BREAK` = 0 e `n` o total de notas (nunca via percentual arredondado).
- Mostrada durante a música e na tela de resultado (valor trocado só durante o desenho; o `SD.BIN` não é alterado).
- Recordes em `<data>/metro_scores.json` (chave `modo:música:dificuldade`; mantém o maior). Club Tour nunca grava.
- **"NEW RECORD" no gameplay (Rodada 22):** o rótulo do canto superior esquerdo aparece quando o placar ao vivo passa o recorde da música. O MainGame lê o recorde uma vez, no início (`0x000B9F8C` a partir de `0x00041380`, que chama `0x000BA3A8` na tabela do perfil) e o entrega ao HUD em `0x000606E8` (guarda em `obj+24/+28`; recorde 0 = rótulo desde a primeira nota). O host troca só essa cópia do HUD por `0x7FFFFFFF` quando o rótulo não deve aparecer: **`--score respect`: nunca** (o HUD mostra a escala Respect, o recorde é da original); **`--score original`: como o jogo, exceto recorde 0 / música nunca jogada: não aparece**. Club Tour segue o original. O perfil, a tela de resultado, a seleção e a gravação (`SD.BIN`, `metro_scores.json`) não mudam. Log: `newrecord: respect=<0|1> record=<n> -> hud record <m> (label as the game|label off)`.

## Desbloqueio de conteúdo (`--unlock-all on`, padrão)
- Habilitado por padrão (`on`); use `--unlock-all off` (ou desmarque no GTK) para manter a progressão original.
- Ao inicializar o perfil na RAM (a partir da tela de título), marca como desbloqueadas apenas as entradas bloqueadas nas tabelas de músicas/modos e de itens (Gears, Notes, Characters, Movies, Images, OST 1–3 e Effectors).
- Entradas já desbloqueadas/jogadas e recordes pré-existentes no `SD.BIN` nunca são sobrescritos.

## Como testar à mão
```bash
emotionalsense-metro --data <data> --speed respect --fever respect --score respect
EMOTIONALSENSE_METRO_TRACE_RESPECT=1 EMOTIONALSENSE_METRO_LOG=1 ...   # traça velocidade/Fever/pontos no log
```
Fórmulas puras testadas em `tests/test_respect_calc.c` (`ctest`).

## Black Square (Round 33)
Speed (L/R in the song, L/R in the selection, AV 0,1), Fever (Auto Fever + no speed-up) and the 1M score with New Record work on the BS with its own table (`game/editions/bs_kr.h`, section "Respect"). How each address was found is in [bringup-bs.md](bringup-bs.md) §7. Differences from the CE that the code now knows: the Panel writes only `Panel+0x1B44` lanes (5 in 4B) of the 11-lane arrays, so the host does too (`METRO_PANEL_OFF_LANES`); the BS has a second Fever restore site (`METRO_RA_FEVER_SPEED_BREAK2`); `Fever + 0x16` (no speed-up) is 1 from the start in the BS. `metro_scores.json` is per edition because the BS data folder is `<data>/editions/bs_kr`. Measured: AV 1.5 at 120 BPM (before the chart BPM is read) and at 150 BPM gives `tgt` 1.25 and 1.0; L/R change it by 0.1; a whole SuperSonic played from its own chart scores 962212 (sum 64372, 669 judged units) with `score: respect result ... saved=1`.
**Not observed in the BS:** a Fever activation (the gauge never filled in the scripted runs), so the four `Panel::SetSpeedIndex` return addresses of Fever were matched by the shape of their call sites, not seen firing.
**Round 66:** because that native Auto Fever path was never observed working, the BS no longer offers it: the option is hidden in every menu (launcher, Android, in-game dialog) and the host forces `original` whatever the source. Speed and Score Respect still work on the BS.

## Widgets de velocidade no Black Square (Rodada 34)
Capturados em Vulkan (janela real, `--high-fps off`, com e sem pack de texturas): na seleção a barra do host com o décimo (`1.5x` → três L → `1.2x`; duas R → `1.7x`) no lugar da do jogo, pílulas L/R com o rótulo do estilo (LB/RB no Xbox); no HUD da música os dígitos do host (`2.6`, `2.7`) ao lado do rótulo "SPEED x" que o jogo desenha. Achado: no BS os dígitos do HUD **não apareciam**. O rótulo chegava ao repouso (x 419) com o retângulo escondido igual de um quadro para o outro, então o hash de `box_gen` não mudava quando `g_hud_still` passava de `HUD_STILL` e o overlay guardado (sem dígitos) era reaproveitado. Correção: o hash inclui `g_hud_still >= HUD_STILL` (`game/speed.c`); vale também para o CE (um redesenho a mais, na hora em que os dígitos passam a ser desenhados). Os dígitos do host são brancos sem contorno e em fundo claro (como no CE) ficam fracos; não alterei.
