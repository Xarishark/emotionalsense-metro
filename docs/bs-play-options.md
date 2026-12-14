# Black Square: três opções de jogabilidade (Rodada 42)

Só no Black Square (ULKS-46189). O Clazziquai não tem essas mecânicas e não mostra as opções. O padrão de todas é o
comportamento original do disco.

| Opção | Valores | CLI do host | Variável de ambiente | Chave em `launcher.json` |
|---|---|---|---|---|
| Abertura analógica | `original`, `skip` | `--analog-intro` | `EMOTIONALSENSE_METRO_ANALOG_INTRO` | `analog_intro` |
| Tecla errada numa nota | `original`, `strict` | `--key-match` | `EMOTIONALSENSE_METRO_KEY_MATCH` | `key_match` |
| Notas verdes | `original`, `normal` | `--green-notes` | `EMOTIONALSENSE_METRO_GREEN_NOTES` | `green_notes` |

Precedência: CLI > variável de ambiente > `launcher.json` > padrão. Todas valem ao vivo no diálogo de opções do jogo
(valem na próxima música) e aparecem no launcher na aba Regras, só quando a edição escolhida é o Black Square.
O código está em `game/bsplay.c`; os endereços, em `game/editions/bs_kr.h` (BS-KR 1.13).

## O que o disco faz (medido)

- **Nota de abertura.** Toda fase tem uma nota na pista analógica (pista 13) com tipo 10 no tick 768, exatamente uma por
  fase (cerca de 150 fases medidas: 4B, 5B, 6B, 4B fx, 8B, NM, HD, MX). É a etapa "Try your ability. Do it!" (voz
  `doit.vce`). A música **começa muda**: `Judge+412` e `ScorePlayer+9596` valem -5000 (atenuação do BGM, aplicada por
  `0x00010EAC`). Acertar a nota de tipo 10 zera os dois e toca a voz; errar mantém mudo (`0x000656D0`). Só o tipo 10 faz
  isso; as outras notas analógicas (tipos 3, 4, 5) nunca silenciam.
- **"Notas verdes".** São as notas de tipo 10. Em todas as fases medidas a única é a da abertura, então as opções 1 e 3
  mexem na mesma nota. O Panel desenha o tipo 10 com um sprite próprio (`0x00069C54`, sprite em +180 em vez de +176); a
  barra analógica troca de cor em ciclo (verde, laranja, vermelho), por isso a cor "normal" do tipo 5 não se distingue do
  tipo 10 em captura. Não há texto "Try your ability" na memória (é voz/textura).
- **Tecla errada.** O avaliador de notas da pista (`0x00066918` para toques, `0x00065B00` para segurar) casa a nota da
  coluna L com **qualquer** botão livre recém-apertado. O da versão japonesa (BS-JP `0x0005C650`) só aceita o bit do
  botão da própria coluna. Estrito = comportamento japonês.

## Como cada opção funciona

- **`analog_intro=skip`.** O Judge e o Panel pegam as notas de cada pista da tabela de notas da fase por
  `0x00075580` (primeira) e `0x00075764` (próxima); a nota de abertura é a primeira da pista 13, então o gancho em
  `0x00075580` pede a próxima no lugar (ou nenhuma). A nota não desce, não é julgada e não dá BREAK. O volume começa em 0
  (ganchos em `Judge::Reset` `0x00067ABC` e na inicialização/reset do ScorePlayer `0x00077918`/`0x00077968`, que chamam
  `0x00010EAC` com 0, como o jogo faz ao acertar a nota). As outras notas analógicas continuam.
- **`green_notes=normal`.** A nota de tipo 10 sai dos mesmos ganchos como tipo 5 (analógica comum, qualquer direção): a
  cor é a do sprite normal da pista, que o jogo escolhe pelo tipo; errar não muta. Mesmo sem mutar, o volume começa em 0.
- **`key_match=strict`.** O passo por nota do Judge (`0x00066E8C`) chama o leitor de tempo do ScorePlayer
  (`0x00077420`) antes de casar; esse é o gancho: enquanto a nota é avaliada, o estado de entrada
  (`u16` em +2, botões recém-apertados, bit = índice da pista) mostra só o bit da própria coluna, e o próximo passo
  devolve os bits que não foram usados. Notas ocultas, a pista analógica e sons (código de pista >= 12) não mudam.

## Evidência

`scripts/check_scripts.sh bs_analog_intro bs_green_notes bs_key_match` (precisa de `METRO_CHECK_BS_DATA`), com os valores
de `ScorePlayer+0x257C` (volume) e dos contadores de julgamento (`MainGame+0x343F8+0x168` BREAK, `+0x194` 100%):

| Rota | Original | Com a opção |
|---|---|---|
| `bs_analog_intro` | volume -5000, 1 BREAK da nota de abertura em ~vblank 786 | volume 0, 0 BREAK, a nota não desce (captura) |
| `bs_green_notes` | volume -5000, 1 BREAK | volume 0 depois do BREAK (não muta) |
| `bs_key_match` | 14 toques com a tecla da coluna vizinha: 14 contados | os mesmos toques: 0 contados (BREAK) |

Com os padrões nada muda: o toque certo continua dando 14 acertos nos dois modos, e as rotas BS existentes não mudaram.
`EMOTIONALSENSE_METRO_TRACE_BSPLAY=1` registra cada passo de nota com botão apertado.

## Limites

- O diálogo do jogo é só em inglês (como as outras linhas); o launcher tem os 5 idiomas.
- Não foram vistas fases com mais de uma nota de tipo 10; se existir, `skip` só pula a primeira da pista 13 e `normal`
  converte todas.
- Mudar a opção no meio de uma música vale na próxima música (os ganchos leem a opção ao carregar a nota).
