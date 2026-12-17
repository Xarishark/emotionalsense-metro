# Black Square: três opções de jogabilidade (Rodada 42)

Só no Black Square (ULKS-46189). O Clazziquai não tem essas mecânicas e não mostra as opções. No host cru o padrão de todas é o
comportamento original do disco; desde a Rodada 66 o launcher (PC e Android) parte de `key_match=strict` (autocorrect desligado)
e `green_notes=normal` (notas verdes desligadas). Escolhas explícitas antigas, inclusive `original`, são preservadas.

| Opção | Valores | CLI do host | Variável de ambiente | Chave em `launcher.json` |
|---|---|---|---|---|
| Abertura analógica (**oculta**, Rodada 44) | `original`, `skip` | `--analog-intro` | `EMOTIONALSENSE_METRO_ANALOG_INTRO` | (ignorada) |
| Tecla errada numa nota | `original`, `strict` | `--key-match` | `EMOTIONALSENSE_METRO_KEY_MATCH` | `key_match` |
| Notas verdes | `original`, `normal` | `--green-notes` | `EMOTIONALSENSE_METRO_GREEN_NOTES` | `green_notes` |

**Rodada 44:** `analog_intro` saiu do launcher e do diálogo e o host ignora `launcher.json`; só a CLI e a variável de ambiente
ficam (recurso de teste, código marcado `shortcut:`), até a opção ficar estável (pular a abertura quebrava músicas).

Precedência: CLI > variável de ambiente > `launcher.json` > padrão. Todas valem ao vivo no diálogo de opções do jogo
(valem na próxima música) e aparecem no launcher na aba Regras, só quando a edição escolhida é o Black Square.
O código está em `game/bsplay.c`; os endereços, em `game/editions/bs_kr.h` (BS-KR 1.13).

## O que o disco faz (medido)

- **Nota de abertura.** Toda fase tem uma nota na pista analógica (pista 13) com tipo 10 no tick 768, exatamente uma por
  fase (cerca de 150 fases medidas: 4B, 5B, 6B, 4B fx, 8B, NM, HD, MX). É a etapa "Try your ability. Do it!" (voz
  `doit.vce`). A música **começa muda**: `Judge+412` e `ScorePlayer+9596` valem -5000 (atenuação do BGM, aplicada por
  `0x00010EAC`). Acertar a nota de tipo 10 zera os dois e toca a voz; errar mantém mudo (`0x000656D0`). Só o tipo 10 faz
  isso; as outras notas analógicas (tipos 3, 4, 5) nunca silenciam.
- **"Notas verdes".** São as notas de tipo 10 (u16 em +15 do evento). Há dois conjuntos de eventos na fase: a lista do
  ScorePlayer (`+77740`, em ordem de tempo), onde as colunas jogáveis têm tipo 0, e a **tabela de notas do Judge/Panel**
  (`+4958`, 36 bytes por nota, por pista), onde **cerca de 20 notas por fase nas colunas 3..11 têm tipo 10** (3079 em 144
  fases medidas, também 5B/6B/8B) e a nota de abertura da pista 13. Errar uma nota verde muta a música até acertar outra
  (`0x000656D0`). O Panel desenha o tipo 10 com sprite próprio (`0x00069C54`, +180 em vez de +176). (A primeira versão da
  rodada só olhava a lista do ScorePlayer e por isso só achou a nota de abertura.)
- **Tecla errada.** O avaliador de notas da pista (`0x00066918` para toques, `0x00065B00` para segurar) casa a nota da
  coluna L com **qualquer** botão livre recém-apertado. O da versão japonesa (BS-JP `0x0005C650`) só aceita o bit do
  botão da própria coluna. Estrito = comportamento japonês.

## Como cada opção funciona

- **`analog_intro=skip`.** O Judge e o Panel pegam as notas de cada pista da tabela de notas da fase por
  `0x00075580` (primeira) e `0x00075764` (próxima); a nota de abertura é a primeira da pista 13, então o gancho em
  `0x00075580` pede a próxima no lugar (ou nenhuma). A nota não desce, não é julgada e não dá BREAK. O volume começa em 0:
  ganchos em `Judge::Reset` `0x00067ABC`, na inicialização/reset do ScorePlayer `0x00077918`/`0x00077968` e na chamada que
  muta o objeto de BGM quando a música começa (`0x00010EAC` com -5000, retorno `0x00057714`). As outras notas analógicas
  continuam.
  - **Silêncio da abertura.** A música (BGM, canal 8 do host, `sceVaudio`) começa com o ScorePlayer, mas é silêncio por ~2,8 s
    (era onde a voz "Try your ability. Do it!" tocava, a partir do tempo da nota de abertura, e durava ~1,7 s). Sem a nota,
    o host descarta essa parte do BGM (`psp_audio_skip_ms` no psprecomp: o decodificador do jogo corre por ela depressa) e,
    quando o BGM chega ao ponto, põe o relógio do ScorePlayer no mesmo ponto (como um `--audio-offset` negativo). O ponto é o
    tempo da nota de abertura + 1700 ms (fim da fala), no máximo 2 s antes da primeira nota jogável. Mover o relógio no começo
    deixaria as notas adiantadas do som pelo tempo que o decodificador leva (0,4 a 0,7 s medidos), por isso ele espera.
- **`green_notes=normal`.** A nota de tipo 10 sai dos mesmos ganchos como tipo 0 nas colunas jogáveis (um toque comum, com a
  cor da coluna) e como tipo 5 na pista analógica; errar não muta. O volume também começa em 0.
- **`key_match=strict`.** O passo por nota do Judge (`0x00066E8C`) chama o leitor de tempo do ScorePlayer
  (`0x00077420`) antes de casar; esse é o gancho: enquanto a nota é avaliada, o estado de entrada
  (`u16` em +2, botões recém-apertados, bit = índice da pista) mostra só o bit da própria coluna, e o próximo passo
  devolve os bits que não foram usados. Notas ocultas, a pista analógica e sons (código de pista >= 12) não mudam.

## Evidência

`scripts/check_scripts.sh bs_analog_intro bs_green_notes bs_key_match` (precisa de `METRO_CHECK_BS_DATA`), com os valores
de `ScorePlayer+0x257C` (volume), `+0x256C` (tick) e dos contadores de julgamento (`MainGame+0x343F8+0x168` BREAK, `+0x194` 100%):

| Rota | Original | Com a opção |
|---|---|---|
| `bs_analog_intro` | volume -5000, 1 BREAK da nota de abertura em ~vblank 786, tick 756 no vblank 780 | volume 0, 0 BREAK, tick 2008 no vblank 780 (+1252) (relógio no ponto do BGM) |
| `bs_green_notes` | volume -5000 e 1 BREAK; no meio da música, errar a primeira verde muta (volume -5000 no vblank 1260) | volume 0 depois do BREAK e volume 0 no vblank 1260: nada muta |
| `bs_key_match` | 14 toques com a tecla da coluna vizinha: 14 contados | os mesmos toques: 0 contados (BREAK) |

Medidas do salto do silêncio (SuperSonic 4B, 156 BPM, saída de áudio gravada com o driver `disk` do SDL; início = ScorePlayer):
fala "Try your ability. Do it!" de 14,35 s a ~16,05 s do arquivo, ou seja ~1,7 s, a partir do tempo em que se acerta a nota
(tick 768 = 1,54 s depois do início); primeiro som de música em 15,18 s (2,8 s depois do início). Com a opção: o BGM descartado
são 3238 ms, o decodificador leva 0,73 s e a música soa 1,07 s depois do início do arquivo (antes: 2,8 s); o relógio vai a 3238 ms
quando o BGM chega. A música ficou 2,50 s antes no arquivo e a primeira nota jogável (tick 3840) vem 2,51 s mais cedo (vblank 999
contra 1152): a diferença entre os dois é 0,01 s, dentro da medida, então o desvio nota/som é o do original.

Com os padrões nada muda: o toque certo continua dando 14 acertos nos dois modos, e as rotas BS existentes não mudaram.
`EMOTIONALSENSE_METRO_TRACE_BSPLAY=1` registra cada passo de nota com botão apertado.

## Limites

- O diálogo do jogo é só em inglês (como as outras linhas); o launcher tem os 5 idiomas.
- A fala dura 1700 ms (medida só na SuperSonic 4B; não medi em outras fases);
  `skip` pula só a primeira nota de tipo 10 da pista 13 e `normal` converte todas as de tipo 10.
- O descarte do BGM usa o canal 8 do host (`sceVaudio`) e vale até 5 s; o jogo nunca perde mais que isso.
- Mudar a opção no meio de uma música vale na próxima música (os ganchos leem a opção ao carregar a nota).
