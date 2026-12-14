# Son of Sun (full version) no Arcade do Black Square (Rodada 43)

A versão completa de Son of Sun já está no disco do Black Square (linha da lista de músicas, pacote de charts, áudio e vídeo) e o jogo só a usa numa
missão do Club Tour. Aqui ela entra nas listas do Arcade, **logo abaixo da Son of Sun original**. Código: `game/sosfull.c` (+ `game/linkvfile.h`,
`game/linktpk.c`), chave AES em `METRO_SOS_KEY_ADDR` (`game/editions/bs_kr.h`). Nada é gravado e nada derivado do jogo está no repositório.

## O que o jogo já tem
- Música de lista `no,name,...`: a linha `sos` e a linha `sosfull` (ids 22 e 48; o código lê os ids em tempo de execução pelo nome).
- Pacote `song/sosfull/sosfull.tpk` na `data.tpa` com charts **NM** em 4B, 5B, 6B, 4B FX e 6B FX (a original tem NM/HD/MX em alguns).
  Os níveis da full (linha da lista): 4B 10, 5B 15, 6B 9, 4B FX 13, 6B FX 15 (a original: 8, 8, 9, 8, 10). Charts de ~69 KB contra ~48 KB. 4B NM, medido no jogo (eventos do chart carregado): a full tem 993 notas (42 longas) até 185,7 s e fim em 190,8 s;
  a original, 467 notas (46 longas), última em 105,3 s e fim em 110,4 s (200 BPM nas duas).
- Áudio `song/sosfull/sosfull.at3` (em `streams.tpa`): 190,8 s contra 108,0 s da original; vídeo de fundo `sosfull.pmf` (`streamv.tpa`), 16,2 MB.
- Título da lista e do painel: a imagem "SON OF SUN Full ver~" do próprio jogo (o texto não é gerado por nós). Artista: o da original.
- **Não tem** arte de disco própria (a seleção mostrava "RANDOM").

## O que faltava
As listas do Arcade ficam no pacote `system/portable_newselectmusic.tpk` (da `data.tpa`): por modo (`<modo>_list` e `<modo>_list_easy`) um texto
`[STAGE1]`, `[STAGE2]`, `[STAGE3]` com um id de música por linha. A original está em uma delas por modo; a full estava em outras (Stage II
do 4B FX e do 5B, Stage III do 6B FX) e ausente em 4B. As cópias em `common_script.tpk` são lidas no boot e sobrescritas por estas ao entrar
na seleção: só as da `data.tpa` valem.

## O que o host faz
Uma `data.tpa` virtual (`psp_io_add_virtual`, como o Link Charts do CE; também sobre `ms0:psp/savedata/ulks46189dat/data.tpa`, se existir):
- reescreve o pacote das listas: tira a linha da full de onde ela estiver e a põe depois da original em cada lista que tem a original;
- acrescenta ao `system/disc.tpk` as artes de disco `sosfull_<dif>` como cópias das da original (a full usa a arte da original);
- esses pacotes vão ao fim do arquivo virtual e a tabela aponta para eles; o resto do arquivo é lido do disco.
Os níveis, o título, o áudio e os charts são os do próprio jogo. Um modo em que a full não tem chart (nível 0) não a mostra, como o jogo faz.
Log (`EMOTIONALSENSE_METRO_LOG=1`): `son of sun full: song 48 after 22 in 9 lists, 3 disc pictures`.

## Rota e limites do teste
`scripts/routes/bs_sos_full.script` (4B FX, Stage I, onde a lista de arquivo mantém a ordem): cinco DOWN na original, um na full, CIRCLE toca. O jogo exibe a linha
abaixo da original (6/11, 7/11; sem a opção, 6/10) e a partida roda com o byte da música em 48. Uma partida inteira até o Result não foi obtida: o roteiro de acertos
(`gen_bs_hits.py`) cai em GAME OVER por volta dos 9 s neste chart (mais denso), e sem entradas o GAME OVER vem aos 6,5 s.

## Recordes e save
As tabelas do perfil têm 51 músicas (918 entradas de 10 bytes, 18 por música): o id 48 tem as suas, sem relação com o id 22. Medido em `DEVOLUTIVA.md`.

## Desligar
`EMOTIONALSENSE_METRO_SON_OF_SUN_FULL=0` (testes). Sem opção no launcher nesta rodada.

## Contêiner: bloco final
O jogo lê o corpo cifrado de um `.tpk` em blocos inteiros de 16 B e os arquivos originais terminam alinhados. O corpo montado por `lk_tpk_build` agora
termina alinhado também (zeros depois do marcador de fim do último registro LZO): sem isso o último registro era decifrado de forma torta (o jogo
pedia 18 MB de memória e travava).
