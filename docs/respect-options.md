# Opções Respect (CE-KR, ULKS-46190)

Três recursos opcionais, independentes, todos com padrão `original` (comportamento idêntico ao jogo base).
**Club Tour / Missão sempre roda `original`**, qualquer que seja a opção.

| Opção | Valores | CLI do host | Variável de ambiente | Chave em `launcher.json` |
|---|---|---|---|---|
| Velocidade | `original`, `respect` | `--speed` | `EMOTIONALSENSE_METRO_SPEED` | `speed` |
| Fever | `original`, `respect` | `--fever` | `EMOTIONALSENSE_METRO_FEVER` | `fever` |
| Pontuação | `original`, `respect` | `--score` | `EMOTIONALSENSE_METRO_SCORE` | `score` |

Precedência: CLI > variável de ambiente > `launcher.json` > `original`. Valor inválido é ignorado com aviso no log.
O launcher (CLI `--speed/--fever/--score` e linhas "Speed/Fever/Score" nas Opções do GTK) repassa os valores ao host.

## Auto Velocity (`--speed respect`)
- A velocidade é escolhida em décimos (1,0 a 7,0) e ajustada em passos de 0,1 com **L/R** durante a música.
- A velocidade efetiva da pista é normalizada pelo BPM base da música:
  `alvo = escala_base * (v / 10) * (100 / BPM)`. Mudanças de BPM durante a música mantêm a razão.
- O valor escolhido fica em `<data>/metro_speed.json` (a opção de velocidade do jogo, no `SD.BIN`, só recebe o índice válido mais próximo).
- Com Fever `original`, a aceleração do Fever soma +0,5 ao valor escolhido e é desfeita ao fim do Fever.

## Auto Fever (`--fever respect`)
- Liga o Auto Fever nativo do jogo (o Fever dispara sozinho ao encher o medidor) e impede a aceleração da pista nos níveis altos do Fever (inclusive o restaurar da velocidade ao terminar).
- Se o jogo desabilita o Fever no modo/equipamento atual, ele continua desabilitado.

## Pontuação Respect (`--score respect`)
- `pontos = round(1.000.000 * soma / (100 * n))` em inteiros de 64 bits, com pesos `MAX 100%` = 100, `90%` = 90, ..., `10%` = 10, `1%` = 1, `BREAK` = 0 e `n` o total de notas (nunca via percentual arredondado).
- Mostrada durante a música e na tela de resultado (valor trocado só durante o desenho; o `SD.BIN` não é alterado).
- Recordes em `<data>/metro_scores.json` (chave `modo:música:dificuldade`; mantém o maior). Club Tour nunca grava.

## Como testar à mão
```bash
emotionalsense-metro --data <data> --speed respect --fever respect --score respect
EMOTIONALSENSE_METRO_TRACE_RESPECT=1 EMOTIONALSENSE_METRO_LOG=1 ...   # traça velocidade/Fever/pontos no log
```
Fórmulas puras testadas em `tests/test_respect_calc.c` (`ctest`).
