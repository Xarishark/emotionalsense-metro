# Opções Respect (CE-KR, ULKS-46190)

Três recursos opcionais, independentes, todos com padrão `original` (comportamento idêntico ao jogo base).
**Club Tour / Missão sempre roda `original`**, qualquer que seja a opção.

| Opção | Valores | CLI do host | Variável de ambiente | Chave em `launcher.json` |
|---|---|---|---|---|
| Velocidade | `original`, `respect` | `--speed` | `EMOTIONALSENSE_METRO_SPEED` | `speed` |
| Fever | `original`, `respect` | `--fever` | `EMOTIONALSENSE_METRO_FEVER` | `fever` |
| Pontuação | `original`, `respect` | `--score` | `EMOTIONALSENSE_METRO_SCORE` | `score` |
| Desbloqueio | `on` (padrão), `off` | `--unlock-all` | `EMOTIONALSENSE_METRO_UNLOCK_ALL` | `unlock_all` |

Precedência: CLI > variável de ambiente > `launcher.json` > padrão (`original` para Respect, `on` para Desbloqueio). Valor inválido é ignorado com aviso no log.
O launcher (CLI `--speed/--fever/--score/--unlock-all`, combos "Speed/Fever/Score" e caixa "Unlock all songs & items" no GTK) repassa os valores ao host.

## Auto Velocity (`--speed respect`)
- A velocidade é escolhida em décimos (1,0 a 7,0) e ajustada em passos de 0,1 com **L/R** durante a música.
- A velocidade efetiva da pista é normalizada pelo BPM base da música:
  `alvo = escala_base * (v / 10) * (100 / BPM)`. Mudanças de BPM durante a música mantêm a razão.
- O valor escolhido fica em `<data>/metro_speed.json` (a opção de velocidade do jogo, no `SD.BIN`, só recebe o índice válido mais próximo).
- **Seleção de música (R25):** L/R também andam de 0,1 em 0,1 (antes 0,5 em 0,5, os índices nativos). O jogo chama `0x000B18D0(obj, dir)` (L com `dir != 0`) para dar um passo do índice; o Respect deixa o passo nativo rodar e depois avança `g_v` em 0,1 e grava de volta o índice válido mais próximo (o `SD.BIN` fica legal). O seletor do canto superior direito (barra com os pilares L/R, a caixa "3.0x" e os dígitos) e o rótulo "SPEED x 2.0" da música **mostravam o índice nativo (0,5 em 0,5)**: foi o que o usuário via na música, embora a velocidade real já andasse de 0,1 (log `tgt=`). No Respect o `psprecomp` não desenha essas peças (`psp_render_set_hide_rules`: a barra `0xb68b...`, a moldura `0x10f5...` e os dígitos `0x4939...` da seleção, os dígitos `0x2a4a...` da música) e informa onde o jogo as desenharia em cada quadro (`psp_render_hide_seen`: caixa e alpha; as posições valem para o quadro exportado, por isso seguem a animação). O host desenha o seu (`speed.c`): barra, pílulas L/R com o rótulo do estilo de botão (L/R, LB/RB, L1/R1), caixa com o décimo ("2.1x") e os dígitos "2.1" da música, em Noto Sans Bold, com as medidas lidas das texturas do jogo. O modo Original não esconde nada. `EMOTIONALSENSE_DRAW_TRACE=x0,y0,x1,y1` lista as chaves/retângulos das texturas desenhadas numa região (para achar novas peças). Na música o passo já era de 0,1.
- Com Fever `original`, a aceleração do Fever soma +0,5 ao valor escolhido e é desfeita ao fim do Fever.

## Auto Fever (`--fever respect`)
- Liga o Auto Fever nativo do jogo (o Fever dispara sozinho ao encher o medidor) e impede a aceleração da pista nos níveis altos do Fever (inclusive o restaurar da velocidade ao terminar).
- Se o jogo desabilita o Fever no modo/equipamento atual, ele continua desabilitado.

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
