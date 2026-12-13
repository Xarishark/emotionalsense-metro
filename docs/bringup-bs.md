# Bring-up do DJMAX Portable Black Square coreano (`bs_kr`, `ULKS-46189`)

Rodada 30. Modelo: [bringup-ce.md](bringup-ce.md). Disco `ULKS46189`, `DISC_VERSION 1.13`, FW `5.01`, En/Ja/Ko. Resultado: **abertura, título, mode list, seleção de música, uma música 4B inteira (ATRAC3+ e keysounds) e a tela de resultado**, `bad_mem = 0`, `dispatch_misses = 0`, sem nenhuma chamada HLE `(unimplemented)` na rota.

> **Nota legal:** nada derivado do jogo está no repositório. Gen, ELF, disco extraído, binário, capturas e logs ficam em `~/.cache/metro-study/r30/`. Endereços são específicos deste disco (`game/editions/bs_kr.h`).

## 1. O que foi preciso

| Item | O que foi feito |
|---|---|
| Recursos por edição | `game/edition.h` define `METRO_HAS_<X>` (padrão 0); o `ce_kr.h` liga todos. Sem o recurso, o `.c` compila com stubs (opções aceitas e ignoradas) e os `--wrap` não são gerados. Recursos: `RESPECT` (speed, fever, score, New Record), `BUTTONS`, `TEXFIX`, `TRIBUTE`, `UNLOCK`, `TEXQUEUE`, `HFPS_MOTION`, `AUDIO_OFFSET`, `DIALOG`. Verificado: CE com `check_scripts.sh` 13/13 e `ctest` 8/8. |
| Launcher | `Edition("bs_kr", "ULKS46189", "1.13", ..., sha256)`; pasta `<data>/editions/bs_kr`. `--prepare` passou de ponta a ponta numa pasta **sem** o CE (etapas 1 a 7, 157 arquivos C, 56 de 279.586 instruções VFPU como traps). |
| Imports | 233 distintos; só 5 não estão no CE: `sceSasCore` `0x787D04D5` (`__sceSasSetPause`) e `0x2C8E6AB3` (`GetPauseFlag`), `sceUmdUser` `0xAEE7404D` (`RegisterUMDCallBack`), `scePower` `0xB1A52C83` (`scePowerGetCpuClockFrequencyFloat`, SHA-1 confirma) e `scePower` `0xEBD177D6` (sem nome; devolve 0, variante SDK 5.x de `scePowerSetClockFrequency`). Os três primeiros já existiam (psprecomp e `hle_djmax.c`); os dois `scePower` entram em `hle_djmax.c` como stubs (`hle_ok`). Só `0xEBD177D6` é chamado nas rotas; o outro não foi chamado. O BS **não** importa `sceKernelGetGPI` (`0x37FB5C42`): não há autoplay de debug. |
| Ctors | `psp_ctors_find` acha 10 ctors em `0x00138B54` que são texto da `.rodata` (disassembla como ASCII): sem `METRO_SKIP_CTORS` há 8 `unimplemented ... vfpu?` no boot. `bs_kr.h` define `METRO_SKIP_CTORS 1` e o jogo não precisa deles (mesmo caso do CE, em outro endereço). |
| Anti-cópia | Mesmas ioctls (`0x01F100A6` + `0x01F30003`) e mesmos erros (`RES_EXCEEDSPEED2`, `RES_INVALIDTAG`), em `0x000CE9C8` (chamada por 6 sites via ponteiro). **No BS ela roda** (no CE é código morto, ver `gameplay-ce.md`): duas leituras brutas a cada início de música, de `USRDIR/linkdata/linkdata00.tpk` (CRC32 dos 512 primeiros bytes `0x308CDC03`, confere com o disco) e de `streami.tpa`, no LBA que o jogo pede por `sceIoGetstat` (`st_private`). O `psprecomp` só conhecia 4 contêineres do P3, e o `getstat` devolvia LBA 0 (leitura de 0 bytes). **Correção no `psprecomp`** (`iofilemgr.c`, commit próprio): `disc_lba.txt` aceita qualquer caminho (até 512); com isso o log mostra `raw read lba 69552 (+0 in .../linkdata00.tpk) 2048 bytes -> 2048`, `seek` 25 ms e `read` 35 ms. O P3 não muda (as quatro entradas embutidas e o resto do comportamento são os mesmos). Limite: o veredito do jogo (CRC e tempos) não foi lido; evidência indireta: dados do arquivo real, tempos iguais aos do P3, nenhuma degradação visual ou de áudio. |
| `disc_lba`, fonte, `sceLibFont` | `disc_lba.txt` gerado pela extração (a pipeline do CE já o gerava). `sceLibFont` do CE serve sem mudança: o coreano da criação de perfil e dos menus aparece (mesmo `METRO_FONT_*`). Confirmação: círculo (rodapé do menu: `X cancelar, O confirmar`), `METRO_NATIVE_CONFIRM_CROSS 0`. |

## 2. Cenas e endereços (`bs_kr.h`)

Mapeados do CE por casamento de assinaturas (`scripts/study/s3_match.py`: 69,9 % das funções do CE casam no BS; para os globais, `map_data` votou 5/5 referências no ponteiro da cena) e **confirmados em execução** com `EMOTIONALSENSE_METRO_TRACE_SCENE=1` (novo: loga cada troca da palavra de cena; `=2` também as mudanças dos 1024 primeiros bytes do objeto da cena).

| Símbolo | BS (`ULKS46189` 1.13) | CE (`ULKS46190` 1.04) | Verificação |
|---|---|---|---|
| `METRO_APP_PTR` | `0x001403D8` | `0x00134240` | em execução (aponta objetos em `0x0800xxxx`) |
| `METRO_SCENE_WORD` | `0x001403E4` | `0x0013424C` | em execução (valores abaixo) |
| `METRO_SCENE_NEXT_WORD` / `PREV` / `TABLE` | `0x1403DC` / `0x1403E0` / `0x1403EC` | `0x134244` / `0x134248` / `0x134254` | só mapeados |

IDs de cena (a numeração é a do CE): `0` boot e abertura, `1` e `2` primeira execução (idioma e nome), `29` gravação do perfil, `3` **título**, `12` seleção de música, `25` **MainGame**, `26` **Resultado**; depois do resultado vem `29` e volta à `12`. (O Club Tour do BS não foi percorrido.) Rota medida: `0 -> 3` vb 131 (abertura pulada) ... `3 -> 12` vb 514, `12 -> 25` vb 619, `25 -> 26` vb 6663 (música de ~100,7 s), `26 -> 29 -> 12` vb 6758..6765.

### Título e boot (para a troca de jogo pela tela de título)
- **Cena do título:** `3`. O objeto tem vtable `0x00143B1C` e o byte `+0xEF` vale **1 no título propriamente dito** (carrossel `CLUB TOUR | BS`, "PRESS START BUTTON") e **0 na mode list** depois de START (cancelar volta; medido: 1 de vb 136 a 442, 0 após START em 440, 1 outra vez após CROSS em 520). É o equivalente do `METRO_TITLE_CLASS`/`METRO_TITLE_FLAG_OFF` do CE (`+0xB7`); estão em `bs_kr.h`. O carrossel começa em CLUB TOUR; um RIGHT chega ao "arcade BS game".
- **Abertura:** um único vídeo, `PSP_GAME/USRDIR/movie/1.pmf` (125 s, 28 MB), cena `0`. Com perfil existente e **sem pular**, a cena `3` começa em vb **7522 (125,4 s)**; pulando com START em vb 120 (não medi a partir de quando o START é aceito) o título vem em vb **131**. Sem perfil: `0 -> 1` vb 145, `1 -> 2` vb 178, `2 -> 29` vb 783, `29 -> 3` vb 790 (com o roteiro de criação de perfil).
- **Mode list:** "MODE SELECT" com `4B Stylish Performance` (primeiro item) e `DYNAMIC (easy mode)`; confirma-se com círculo e entra-se na cena `12`.

## 3. Rotas (`scripts/check_scripts.sh`, `scripts/routes/`)
`METRO_CHECK_BS_DATA=<data>/editions/bs_kr` (e `METRO_BS_GAME` para outro binário) liga `bs_boot_title` e `bs_arcade_2b_play` (rodam depois das 13 do CE se nenhuma rota é dada):
- `bs_boot_title`: ms vazio, abertura pulada, criação de perfil, chega ao título (cena 3) e cria o `SD.BIN`. 1000 quadros.
- `bs_arcade_2b_play`: com o `SD.BIN`, título -> mode list (4B) -> seleção -> primeira música -> resultado (cenas 12, 25, 26) e a leitura bruta da anti-cópia no log. 6900 quadros (~115 s). **Sem autoplay** (o BS não importa `sceKernelGetGPI`): depois de iniciar a música o roteiro pulsa todos os botões (máscara `F3F0`, sem START/SELECT) a cada 6 quadros, o bastante para sobreviver ("GAME OVER" sem isso: o medidor zera em ~16 s e a cena fica em `25`).
- O "2B" do plano é o nome do CE; no BS o primeiro modo da lista é **4B**.

## 4. Medidas (`--renderer null`, áudio `dummy`)
| | CE (arcade 2B, 1400 quadros) | BS (música 4B inteira, 8300 quadros, 2 músicas) |
|---|---|---|
| fps | 58,5 | 59,4 |
| `bad_mem` / `dispatch_misses` | 0 / 0 | 0 / 0 |
| underruns ATRAC3+ (ch8) | 4 (1 em jogo) | 6 (1 em jogo; os outros no início de cada faixa) |
| keysounds SAS (ch2) | 0 | 0 |
| nível médio / pico | -21,6 / 0 dBFS | -12,3 / 0 dBFS |
Áudio medido só pelos contadores do `psprecomp` (não foi ouvido). Capturas em `~/.cache/metro-study/r30/`: opening (créditos), nome do perfil, título, mode list, seleção, jogo e `GAME OVER`.

## 5. Media Install / Link Disc (só medida)
Cópia de `ULKS46189DAT` ("BS bug Fix", `DATA.TPA` de 346.672.980 B, mesmo tamanho do `USRDIR/data.tpa` do disco, mas **cabeçalho diferente**: md5 dos primeiros 6588 B `d38aba3f...` contra `adddabd8...`) em `ms0:PSP/SAVEDATA/ULKS46189DAT/`:
- O jogo **procura** `ms0:PSP/SAVEDATA/ULKS46189DAT/data.tpa` logo no boot, antes de abrir o `data.tpa` do disco. Sem a cópia: `not found`; com ela: abre (o `ms0:` é sem diferença de caixa) e lê o cabeçalho (12 + 6576 bytes).
- Em 1000 quadros (título -> música) a sequência de cenas, as leituras e o resultado são iguais com e sem a cópia (a variação entre duas execuções sem a cópia é do mesmo tamanho da diferença). O efeito do conteúdo do `DATA.TPA` no jogo não foi medido; nada foi mudado.
- Strings do executável: `ms0:PSP/SAVEDATA/ULKS46189LINK/DATAnn.TPK` (Link Disc, `nn` 00..61), `ULKS46189DAT/data.tpa`, `%sLINK` com `ULKS46190` (ligação com o CE), `DJMAXBSLINKDISC`, `disc0:/PSP_GAME/USRDIR/SAVEDATA/LINK_BS/{ICON0,PIC1}.PNG`. Nesta rodada nenhum `LINK` foi aberto (nem existia no `ms0:` de teste); o Link Disc não foi testado.

**`ms0:` comum (Rodada 31):** o launcher passa `--ms <data>/ms` ao BS, o mesmo do CE (antes eram dois: `<data>/ms` e `<data>/editions/bs_kr/ms`). `ULKS46189DAT`, `ULKS46189LINK` e o `SD.BIN` do BS ficam ao lado de `ULKS46190*`. A rota `bs_shared_ms` do `check_scripts.sh` prova a escrita em `ULKS46189*` na pasta comum e que os saves do CE não mudam. O que já estava em `editions/bs_kr/ms` é movido na primeira execução (sem sobrescrever). O Link Disc continua sem teste.

## 7. Resources of the host (Round 33)
Each resource was turned on only when its test passed (`game/editions/bs_kr.h`). Method: pair the CE function with the BS one (`scripts/study/s3_match.py`, then `cmp` of the disassembly: identical code with moved offsets shows the new offset), confirm in a running 4B song (host dev traces `EMOTIONALSENSE_METRO_PEEK`, `_MEMDUMP`, `_POKE`, `EMOTIONALSENSE_DRAW_TRACE`).

| Resource | State | Notes |
|---|---|---|
| `DIALOG` | on | Only the title object (already measured). Routes `bs_exit_dialog`, `bs_options_dialog`. |
| `AUDIO_OFFSET` | on | `ScorePlayer::Start` `0x000770FC`, "started" at `ScorePlayer + 9604`. 200 ms = 100 ticks at 156 BPM (route `bs_audio_offset`). |
| `UNLOCK` | on | Profile `0x001A9BC0`; 51 songs (918 entries), first mode slot unused, probe entry = song 1 mode 1 chart 0. Items: one contiguous run from `0x001AC1D8` (261 entries): the split chars/movies/images was **not** measured (movies/images counts 0). Measured on a copy of the profile: 788 song entries and 239 items unlocked, the only bytes that changed are the low bits of the song words and the first word of each item; the song select goes from 9 to 16 songs and shows RD/HD; the save's records are untouched. |
| `RESPECT` | on | Speed, Fever, score, New Record; table in the header. Select step `0x000CCC18`, L/R `0x0006ECFC`/`0x0006ABC8`, Panel `+0x30D54` (fields CE+0x24), Judge `+0x343F8` (fields CE+0x3C), Fever `+0x348C0` (flags `0x195..0x197`), result code identical to the CE. Texture keys of the speed widgets found with `EMOTIONALSENSE_DRAW_TRACE`. Fever activation not observed (see respect-options.md). |
| `HFPS_MOTION` | on | `K = 48`, `line_y = 202`. Partial measurement (high-fps.md). |
| `TRIBUTE` | on | SuperSonic song 27, fade tick 51363; whole route measured (tribute.md). |
| `BUTTONS` | on (R34) | 13 rules in 6 textures (`bs_kr_glyphs.inc`), measured in Vulkan with the five styles and `--confirm cross`; see buttons.md. |
| `TEXQUEUE` | on (R34) | `.scene` and the notice work as in the CE; the BS pack and the automatic upscaler are measured (tex-upscale.md, "Black Square"). |
| `TEXFIX` | off (no defect) | The CE patch fixes `CUARENT COMBO` in the record panel of the selection. The BS panel has no combo rows (`HIGH SCORE`, `JUD. %`) and no other typo was seen in the screens walked (title, Club Tour, select, pause, Game Over, Result), so there is nothing to patch. |

Routes added to `scripts/check_scripts.sh` (with `METRO_CHECK_BS_DATA`): `bs_exit_dialog`, `bs_options_dialog`, `bs_audio_offset`, `bs_supersonic` (a whole SuperSonic with Respect speed and score, the tribute, the Result).

## 6. Pendências
- Veredito da anti-cópia não lido diretamente; Club Tour, 2B/5B/6B e o resultado em detalhe do BS; BS-JP (sem anti-cópia) e Link Disc; o launcher ainda presume o CE na janela (ver `launcher.md`).
