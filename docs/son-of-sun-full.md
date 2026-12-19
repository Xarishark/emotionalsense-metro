# Son of Sun (full version) no Arcade e no Freestyle do Black Square (Rodada 43)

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

## Freestyle (correção da Rodada 43)
O Freestyle não lê arquivo de lista: o jogo monta a lista na memória a cada entrada e a cada troca de modo (SELECT: 4B, 5B, 6B, 4BFX, 6BFX), percorrendo as linhas da lista de músicas na ordem do id (passo de 67 bytes, a partir de 0x1AE450, função 0x0001D3A0/0x0001D454) e **pulando de propósito o índice 48 (`beql s1, 0x30`)**, que é a full. O resultado fica em 0x001ACE38: entradas de 20 bytes (o id no primeiro word), contagem em +1044 e, por último, a ficha RANDOM (id 0x33). Sem a lista em arquivo, não há como virtualizá-la; por isso `metro_sos_full_tick()` (a cada vblank, só na cena 12) copia as entradas e põe a full logo abaixo da original, incrementando a contagem ("24/50"). Só mexe se a lista estiver pronta e a original estiver nela: com `unlock_all` desligado, em perfil novo, a original some da lista (a lista só mostra o que está liberado) e a full também, igual a ela. A full tem fase nos cinco modos, como a original, então não há checagem por modo. O vblank entre o jogo montar a lista e o tick pode mostrar um quadro com "1/49" (sem a full). Medido (software, perfil novo, unlock-all): 4B (Lv 10), 5B (Lv 15), 6B (Lv 9), 4BFX (Lv 13), 6BFX (Lv 15), todos com o título "SON OF SUN Full ver~" e a arte do disco da original em 24/50. A rota `bs_sos_full_free` entra no Freestyle 4B, desce 23 vezes até a full e confere o byte da música = 48 ao iniciar.

## Rota e limites do teste
`scripts/routes/bs_sos_full.script` (4B FX, Stage I, onde a lista de arquivo mantém a ordem): cinco DOWN na original, um na full, CIRCLE toca. O jogo exibe a linha
abaixo da original (6/11, 7/11; sem a opção, 6/10) e a partida roda com o byte da música em 48. Uma partida inteira até o Result não foi obtida: o roteiro de acertos
(`gen_bs_hits.py`) cai em GAME OVER por volta dos 9 s neste chart (mais denso), e sem entradas o GAME OVER vem aos 6,5 s.

## Recordes e save
As tabelas do perfil têm 51 músicas (918 entradas de 10 bytes, 18 por música): o id 48 tem as suas, sem relação com o id 22. Medido em `DEVOLUTIVA.md`.

## Padrão: ligada (R71, 2026-12-19)
Esteve desligada de 2026-12-14 a 2026-12-19: no Arcade e no Freestyle a jogada da full quebrava combo, holds, fever e pontuação
depois do fim do vídeo. A causa (o laço principal sem a espera do vídeo, [bga-end.md](bga-end.md)) foi corrigida em `883ebf7`. Medido na
R71: uma partida inteira até o Result (acertos gerados do chart, vida segura por `POKE`), com o vídeo acabando no vblank 7800 de ~12900:
29..31 leituras de pad por 30 vblanks até o fim, combo sem disparar (máximo 156), pontuação sempre crescente, Result e seleção normais.
O host também liga por padrão; `EMOTIONALSENSE_METRO_SON_OF_SUN_FULL=0` desliga, e é o que os launchers passam com `son_of_sun_full: off`. Quem já
tem a chave salva como `off` no `launcher.json` continua desligado até mudar a opção.

## Contêiner: bloco final
O jogo lê o corpo cifrado de um `.tpk` em blocos inteiros de 16 B e os arquivos originais terminam alinhados. O corpo montado por `lk_tpk_build` agora
termina alinhado também (zeros depois do marcador de fim do último registro LZO): sem isso o último registro era decifrado de forma torta (o jogo
pedia 18 MB de memória e travava).
