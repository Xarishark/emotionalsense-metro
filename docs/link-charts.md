# Link Charts: NM, HD e MX do Link Disc no Clazziquai Edition

O CE mostra e joga os charts HD e MX (e o chart "DP") do Link Disc do Black Square, cada um no próprio slot e com o próprio
nível, **sem Link Disc nem save**. Estudo e formato: `docs/link-disc-study.md`. Código: `game/linkcharts.c` (montagem),
`game/linktpk.c` (djb2, LZO1X, contêiner `.tpk`; testado por `tests/test_linktpk.c`), `psprecomp` `psp_io_add_virtual`.

## RD (Redesign)
"RD" é a quarta dificuldade das telas do jogo (`nm hd mx rd` no EBOOT, "FX NM HD RD MX" nas tabelas de resultado do BS). Nos dados ele aparece
como o chart **`<música>_<modo>_dp.pt`** (+ `_e`) e as colunas `dptypekey` (modo: 1=4B, 2=5B, 3=6B) e `dplevel` da lista de músicas. No Link
Disc há dois para músicas do CE, em modos diferentes: um em 4B e um em 5B (e o BS tem 14 no próprio `data.tpa`). O CE já desenha o selo
"RD" e joga o chart (conferido em 4B e 5B por captura e partida), então entra na sobreposição como qualquer outra dificuldade
(slot `dp`). Não há `_rd.pt` em nenhum pacote. Os samples próprios do Redesign: ver a ressalva em `DEVOLUTIVA.md` (Rodada 41).

## De onde vem
Só dos arquivos do jogador, em tempo de execução. Nada é gravado e nada vai para o repositório.
- **Charts e lista:** `<data>/editions/bs_kr/disc/PSP_GAME/USRDIR/linkdata/linkdata06.tpk` (lista de músicas) e
  `linkdata09..56.tpk` (um por música do CE, `song/<m>/<m>_<modo>_<dif>.pt` + `_e.pt`). Ou seja, o Black Square precisa estar
  preparado (disco do BS KR) ao lado do CE. Sem ele nada muda (a leitura de `data.tpa` é a de sempre, byte a byte).
- **Chave AES dos contêineres:** os 16 bytes que o EBOOT do próprio CE carrega (`METRO_LINK_KEY_ADDR` em `game/editions/ce_kr.h`),
  lidos da memória do módulo carregado. A chave não está em nenhum arquivo do repositório. Se a tabela de `data.tpa` não
  decifrar para valores coerentes (chave errada), o recurso desliga com uma linha no log.

## O que entra
Para cada música da lista do CE e cada modo `3k 4k 5k 6k 4kfx` (**não** `6kfx`: o CE não tem 6B FX) e dificuldade `nm hd mx dp`:
- chart do Link Disc que o CE não tem: **acrescentado** ao pacote da música (`song/<m>/<m>.tpk`), no slot dele;
- chart que o CE tem e é **diferente** (hoje só o `4k_nm` de `flea`, uma correção): o do Link Disc (BS) vale;
- o resto fica como está, incluindo o NM original do CE.
**Níveis:** a lista do Link Disc escreve o chart que acrescentou ou corrigiu como `100 + nível` (o NM corrigido de `flea` é 104 onde o CE tem 4). O CE
não conhece esse +100 e desenhava os 4 bits baixos (109 virava "13", 112 virava "?", o NM de `flea` virava 8): na mistura, as colunas
`*_nm/_hd/_mx` e `dplevel` com valor >= 100 perdem os 100 (109 vira 9). Sem tabela no código: só essa conta.
**Arte:** o CE escolhe a arte do disco em `system/disc.tpk` (`system/disc/<música>_<dif>.gim`) e cai no "random" quando falta; o pacote só tinha NM e HD.
Os `.gim` de `system/disc/` (e os jackets `song/<m>/<m>_<dif>_<1|2>.gim`) que o `linkdata` traz (arquivo 61 e 09..56) e o CE não tem entram nos pacotes, como os charts.
A lista de músicas (`common_script.tpk`) ganha, linha a linha pelo nome da música, as colunas do Link Disc (níveis HD/MX, `dptypekey`,
`dplevel`, "abertura inicial"), menos as `6kfx_*` (ficam 0). O `data.tpa` e a lista são **arquivos virtuais** do `iofilemgr`:
a tabela corrigida e os pacotes novos são servidos na leitura (pedaços do arquivo original mais pedaços em memória); nada de
cópia de 330 MB. Custo medido: 35 a 90 ms na partida.

Linha no log (`EMOTIONALSENSE_METRO_LOG=1`): `link charts: N songs, +A charts, R replaced, L list rows updated; season 2: ...`.

## Season 2 (`ULKS46190DAT/DATA.TPA`)
Com esse arquivo presente o jogo o usa no lugar de `data.tpa` (e continua abrindo o `data.tpa` do disco): a sobreposição é
montada sobre **os dois**. A Season 2 pôs o chart HD/MX de alguns modos no slot **NM** (o NM mostrava o nível do MX). Quando o chart do
slot NM da Season 2 é igual a um chart HD/MX/DP do Link Disc da mesma música e modo, o NM original do disco volta ao slot NM e o chart
vai para o slot certo, com o nível certo. NM da Season 2 que não vem do Link Disc (ajustes próprios dela) ficam como estão.

## Desligar
`EMOTIONALSENSE_METRO_LINK_CHARTS=0`, ou `link_charts: off` no `launcher.json` / `--link-charts off` (o launcher passa a
variável; ver [launcher.md](launcher.md)).

## Limites
- 6B FX não existe no CE (código e UI): fora.
- A lista só é trocada se o disco do BS estiver preparado; edição BS e BS-JP não usam.
- Memória: os registros lidos somam **29,9 MB** (11,2 MB de charts PTFF + 18,7 MB de imagens MIG); 21,0 MB são usados nos arquivos virtuais e 8,9 MB não são. Um protótipo da Rodada 52 que liberava os 8,9 MB não usados não reduziu o RSS (o delta título CE com/sem Link Charts ficou em **37,1 MB**, contra 37,3 MB antes; o ganho de RSS do título veio do apresentador `null`, não daqui) e foi revertido. Carregar os 21 MB usados sob demanda (segmentos preguiçosos nos arquivos virtuais) continua como oportunidade; o total fica vivo até o fim do processo (no shell, até o `dlclose`).
- Android/Windows: compila no NDK; não medido lá.
