# EmotionalSense-Metro: Estudo Inicial (Rodada 1)

Estudo técnico dos discos do **Metro Project** da Pentavision para PSP — **DJMAX Portable Clazziquai Edition** (`ULKS-46190`) e **DJMAX Portable Black Square** (`ULKS-46189` Coreia, `ULJM-06034` Japão) — medido com `scripts/study/` a partir das cópias locais do usuário (somente leitura) e saídas gravadas exclusivamente fora do repositório (`~/metro-study/`).

> **Nota legal:** este documento registra apenas método, estatísticas, endereços de código observados nos executáveis e arquitetura do projeto. Nenhum arquivo, byte, textura, chave, tabela de conteúdo ou captura derivada dos jogos é incluído no repositório. Endereços listados são específicos dos discos medidos e devem ser verificados em cada build.
>
> **Decisão de escopo (2026-12-09):** o desenvolvimento começa **somente** pelo **DJMAX Portable Clazziquai Edition (`ULKS-46190`)**. Os dados do Black Square (Coreia e Japão) levantados neste estudo permanecem documentados para manter a arquitetura extensível a ele (e ao Link Disc) em uma etapa posterior.

---

## 1. Ferramental e baseline

- Submódulo `psprecomp` fixado na revisão `cb438c6` (a mesma revisão usada pela `main` do EmotionalSense-P3), sem alterações.
- Build CMake/Ninja com `PSPRECOMP_REAL_THREADS=ON`, `PSPRECOMP_VULKAN=ON`, `PSPRECOMP_SDL2=ON`.
- `ctest`: **3/3** verdes (`raster`, `emit`, `keymap`).
- Scripts de estudo em `scripts/study/` (`common.py`, `prxreloc.py`, `sig.py`, `s1_extract.py`, `s2_recomp.py`, `s3_match.py`, `s4_data.py`, `s5_anticopy.py`), adaptados de `EmotionalSense/scripts/edition_study/`.

---

## 2. Decifração e recompilação dos 3 executáveis

Os três `PSP_GAME/SYSDIR/EBOOT.BIN` foram decifrados via `pspdecrypt` (processo separado, GPL-3.0) e relocados estaticamente em base `0` com `prxreloc.py` (formato clássico `PT_PRXRELOC` `0x700000A0`, dois segmentos `PT_LOAD` em todos os discos). Todos os três recompilaram sem erros com `allegrexrecomp` (`funcs` e `emit`) e passaram 100% na checagem de sintaxe (`clang -fsyntax-only`).

| Disco | `DISC_ID` / Ver / FW | Tag `~PSP` (`0xD0`) | Decifra? | Relocs (aplicados / total) | `.text` (B) | Alcance `.text` | Funções | Arquivos C | Sintaxe OK | Decode (`cover`) | Traps VFPU (`emit`) | Jump tables (`indirect`) | Imports (libs) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| **CE-KR** | `ULKS46190` / `1.04` / `4.05` | `0xc0cb167c` | Sim | 8.176 / 47.185 | 1.157.008 | 93,0% | 9.381 | 149 | 149/149 | 100,00% (0 unk) | 78 (0,03%) | 0 sites; 75 tabelas -> 3.270 alvos | 231 (29 libs) |
| **BS-KR** | `ULKS46189` / `1.13` / `5.01` | `0xc0cb167c` | Sim | 9.253 / 50.612 | 1.202.260 | 93,0% | 9.823 | 156 | 156/156 | 100,00% (0 unk) | 56 (0,02%) | 0 sites; 78 tabelas -> 3.822 alvos | 234 (29 libs) |
| **BS-JP** | `ULJM06034` / `1.01` / `6.60` | `0xd91613f0` | Sim | 9.346 / 51.625 | 1.237.968 | 87,4% | 9.325 | 148 | 148/148 | 100,00% (0 unk) | 67 (0,02%) | 0 sites; 96 tabelas -> 7.044 alvos | 235 (29 libs) |

Observações sobre o recompilador (`allegrexrecomp`, inalterado):
- **Nenhuma mudança no `allegrexrecomp` foi necessária** para gerar C compilável em qualquer dos 3 discos.
- `BOOT.BIN`: em CE-KR e BS-KR é ELF não cifrado (`7f454c46`); em BS-JP é zerado (`00000000`). O pipeline usa sempre `EBOOT.BIN`.
- Ocorrências de `psp_unimplemented` no C gerado do CE-KR (204 ao todo): `vfpu?` (77), `?` (36, 0,01% — padding/dados alcançados), `break` (27, divisão por zero do GCC), `jr` (16), `sll` (12), `unlisted import` (1), e instruções esparsas. Apenas 25 funções (0,3%) tocam VFPU não emitido.
- Bibliotecas de firmware (29 em todos os discos): as mesmas do P3 mais `sceNet`, `sceNetAdhoc`, `sceNetAdhocctl`, `sceNetAdhocMatching`, `sceLibFont` e `sceHprm`.

---

## 3. Código comum (casamento de assinaturas)

Medido com `scripts/study/s3_match.py` (assinaturas estritas mascarando relocações + contexto de callees + ordem de link + 3-gram Jaccard ≥ 0,80 + bracket), comparando os três discos entre si e com o **P3 KR 1.00** (`~/es-v0/kr100`, somente leitura):

| Par (`origem -> alvo`) | Funções origem | Casadas (total) | `%` casadas | `unique` | `context` / `order` / `callees` | `similar` / `bracket` | `ambiguous` | `none` |
|---|---|---|---|---|---|---|---|---|
| **CE-KR -> BS-KR** | 5.485 | 3.836 | **69,9%** | 2.149 (39,2%) | 110 / 805 / 67 | 596 / 109 | 238 (4,3%) | 1.411 (25,7%) |
| **BS-KR -> BS-JP** | 5.975 | 4.901 | **82,0%** | 3.409 (57,1%) | 152 / 786 / 14 | 377 / 163 | 471 (7,9%) | 603 (10,1%) |
| **CE-KR -> P3 KR 1.00** | 5.485 | 1.257 | **22,9%** | 686 (12,5%) | 19 / 350 / 7 | 158 / 37 | 363 (6,6%) | 3.865 (70,5%) |
| **BS-KR -> P3 KR 1.00** | 5.975 | 1.150 | **19,2%** | 610 (10,2%) | 21 / 298 / 15 | 168 / 38 | 657 (11,0%) | 4.168 (69,8%) |
| **BS-JP -> P3 KR 1.00** | 5.465 | 1.070 | **19,6%** | 632 (11,6%) | 21 / 211 / 13 | 168 / 25 | 338 (6,2%) | 4.057 (74,2%) |
| **P3 KR 1.00 -> CE-KR** | 3.249 | 1.099 | **33,8%** | 638 (19,6%) | 20 / 277 / 5 | 120 / 39 | 140 (4,3%) | 2.010 (61,9%) |
| **P3 KR 1.00 -> BS-KR** | 3.249 | 956 | **29,4%** | 559 (17,2%) | 21 / 192 / 11 | 135 / 38 | 222 (6,8%) | 2.071 (63,7%) |
| **P3 KR 1.00 -> BS-JP** | 3.249 | 992 | **30,5%** | 613 (18,9%) | 21 / 201 / 11 | 120 / 26 | 212 (6,5%) | 2.045 (62,9%) |

### Mapeamento da tabela de endereços do host do P3 (`game/editions/kr100.h`)

Das 61 entradas da tabela do P3 KR 1.00 (18 funções `--wrap`, globals de cena/opções/AES/desbloqueio, endereços de retorno de velocidade/Fever/pontuação e a função de checagem anti-cópia):

| Símbolo no P3 (`kr100.h`) | P3 KR 1.00 | CE-KR | BS-KR | BS-JP | Observação |
|---|---|---|---|---|---|
| `ES_FN_UMD_CHECK_LOG` | `0x61270` | `0xf8d7c` (`unique`) | `0x104c88` (`unique`) | `0xe5bbc` (`unique`) | Formatador de log (`sprintf` da libc) usado também pelo verificador anti-cópia |
| `ES_FN_AES_BLOCK` | `0x81294` | não casa | `0xf1964` (`unique`) | `0xde46c` (`unique`) | Bloco AES idêntico no BS; no CE precisa ser verificado diretamente no binário |
| `ES_FN_SOUND_START_B` | `0x7718c` | `0x5f000` (`bracket`) | `0x785d8` (`bracket`) | `0x6d654` (`bracket`) | Casamento apenas por `bracket` — confirmar em runtime |
| Velocidade (`LANE_UP`/`DOWN`, `EFFECT_STEP`, `LIST_*`, `SPEED_BYTE`) | vários | não casa | não casa | não casa | Engine evoluiu entre CE/BS (2008) e P3 (2010); localizar diretamente no CE |
| Fever / Judge (`JUDGE_INIT`, `FEVER_*`) | vários | não casa | não casa | não casa | Localizar diretamente no CE |
| Pontuação (`GET_SCORE`, `SET_NUMBER`) | vários | não casa | não casa | não casa | Localizar diretamente no CE |
| Cena (`APP_PTR`, `SCENE_WORD`) | `0xc8b30` | não casa | não casa | não casa | Localizar diretamente no CE |
| Glifos de botão / desbloqueio | vários | não casa | não casa | não casa | Atlas e tabelas são específicos de cada jogo |
| Anti-cópia (`0x14868`) | `0x14868` | não casa por assinatura | não casa por assinatura | ausente | Localizada diretamente via ioctls UMD (Seção 5) |

**Conclusão:** CE-KR e BS-KR compartilham **~70%** das funções (e BS-KR ↔ BS-JP **82%**), mas entre P3 e Metro apenas **~20–34%** das funções casam (principalmente libc/utilitários/AES). Os recursos específicos de jogo (Auto Velocity/Respect, pontuação Respect, Fever, cena, glifos) terão de ser mapeados diretamente no CE-KR seguindo o mesmo método do P3; quando o BS entrar depois, boa parte do mapeamento do CE deverá transferir com alta taxa de acerto.

---

## 4. Formato dos dados, `save_data/` e save

### 4.1 Containers nos discos
Os três discos usam **o mesmo cabeçalho de 12 bytes do P3** (`<III`: `magic`, `w2` com contagem em `w2 >> 16`, `body_len` onde `body_len + 12 == size`):
- **`.tpa`**: magic `0x0004C0DA` (idêntico ao `DATA.TPA` do P3).
- **`.tpk`**: magic `0x0004C0DE` (mesmo cabeçalho de 12 bytes com `body_len + 12 == size`; usado para scripts comuns, pacotes internos e `linkdata`).

Diferença de layout em relação ao P3: no Metro os arquivos ficam em `PSP_GAME/USRDIR/` (em minúsculas), não em `INSDIR/`:
- **CE-KR**: `USRDIR/data.tpa` (330,3 MB, 611 entradas, LBA 65104), `USRDIR/stream.tpa` (1,27 GB, 631 entradas, LBA 226368), `USRDIR/common_script.tpk` (7,9 KB, 21 entradas), `USRDIR/movie/1.pmf` (20,5 MB), `USRDIR/libfont.prx` (21,6 KB).
- **BS-KR**: `USRDIR/data.tpa` (346,7 MB, 496 entradas), `USRDIR/streams.tpa` (269,4 MB), `USRDIR/streamv.tpa` (916,3 MB), `USRDIR/streami.tpa` (37,1 KB, magic `0x0004C0DE`), `USRDIR/linkdata/linkdata00..61.tpk`, `USRDIR/DATA00.tpk` (272 B).
- **BS-JP**: `USRDIR/data.tpa` (391,7 MB, 784 entradas), `USRDIR/streams.tpa` (299,0 MB), `USRDIR/streamv.tpa` (783,7 MB), `USRDIR/common.tpk`, `USRDIR/common_script.tpk`, `USRDIR/movie/1..3.pmf`, sem `linkdata/`.

### 4.2 O que são os dados em `psp-files/save_data/` (confirmado pelo código e `PARAM.SFO`)

| Pasta em `psp-files/save_data/` | `SAVEDATA_DIRECTORY` / `SAVEDATA_TITLE` | Conteúdo | Como o código usa (strings no ELF) |
|---|---|---|---|
| `ce-season2/ULKS46190DAT(CE Season2)/` | `ULKS46190DAT` — *CLAZZIQUAI EDITION - Install Data* | `DATA.TPA` (330.253.529 B, magic `0x4c0da`, 407 entradas — mesmo tamanho exato de `data.tpa` do disco, que tem 611 entradas) | CE-KR abre `ms0:PSP/SAVEDATA/ULKS46190DAT/data.tpa` (Media Install). Trata-se de um **Media Install modificado/expansão ("Season 2")** que substitui o `data.tpa` lido do disco. |
| `blacksquare-ranking/ULKS46189DAT(BS bug Fix)/ULKS46189DAT/` | `ULKS46189DAT` — *BLACK SQUARE - Install Data* | `DATA.TPA` (346.672.980 B, magic `0x4c0da`, 496 entradas — mesmo tamanho de `data.tpa` do disco BS-KR) | BS-KR abre `ms0:PSP/SAVEDATA/ULKS46189DAT/data.tpa` (Media Install com patch de correção de bugs). |
| `blacksquare-link/ULKS46189LINK(BS LINK DISC)/ULKS46189LINK/` | `ULKS46189LINK` — *BLACK SQUARE - LinkDisc Data* | `DATA00.TPK` (272 B) + `DATA01..61.TPK` (magic `0x4c0de`, mesmos tamanhos de `linkdata01..61.tpk` do disco BS-KR) | **Ambos os jogos** leem `ULKS46189LINK`: o CE-KR referencia `ms0:PSP/SAVEDATA/ULKS46189LINK/DATA01..07.TPK` e `ms0:PSP/SAVEDATA/%sLINK/DATA%02d.TPK` (além de `common_script/hidden/hidden_link_disc.csv`); o BS-KR lê `DATA00..61.TPK`. |

> **Atenção para o HLE de IO (`ms0:`):** no CE-KR, o código abre `ms0:PSP/SAVEDATA/ULKS46190DAT/data.tpa` **sem barra** após `ms0:` e com `data.tpa` em **minúsculas**, enquanto os pacotes do Memory Stick têm `DATA.TPA` em maiúsculas. No Linux (case-sensitive), o HLE de `ms0:` precisa normalizar `ms0:` sem `/` e resolver nomes de forma case-insensitive (como FAT32).

### 4.3 Formato do save e menções a PSN / outras edições (apenas pelo código)
- **Save:** `SD.BIN` dentro de `ms0:PSP/SAVEDATA/<DISC_ID>/` (`%s - SAVEDATA`, pede > 300 KB livres no Memory Stick Duo), gerenciado via `sceUtilitySavedata*` (mesmo padrão do P3).
- **Outras edições / PSN:** **nenhuma menção** a IDs PSN (`NP*`), EUA (`ULUS*`) ou Europa (`ULES*`) em nenhum dos três ELFs. Os únicos IDs presentes no código são os discos físicos coreanos da série Pentavision (`ULKS46050`, `ULKS46059`, `ULKS46116`, `ULKS46189`, `ULKS46190`, usados para Link Disc / bônus de save anterior) e `ULJM06034` no BS-JP.

---

## 5. Anti-cópia e UMD

Medido com `scripts/study/s5_anticopy.py` e inspeção da função no C gerado em `~/metro-study/ce_kr/gen/`:

| Disco | Checagem UMD crua? | Função | Ioctls UMD | Detalhes observados |
|---|---|---|---|---|
| **CE-KR** (`ULKS-46190`) | **Sim** | `0x000DAE30` / `0x000DAF4C` | `0x01F100A6` (`0x000DAF90`), `0x01F30003` (`0x000DAFE4`) | Mesma arquitetura do P3: string ofuscada `"vne1;"` (`"umd0:"` + 1), mensagens `RES_EXCEEDSPEED2:%d`, `RES_INVALIDTAG`, `RES_EXCEEDSPEED3:%d`, `RES_EXCEEDSPEED:%d`, `OK,...` e log formatado via `0x000F8D7C`. Leitura 1 exige `>= 30 ms` (`sltiu $a1, $a0, 30`) e compara CRC32 de 512 B (`0x000DA088`) com `0xD3402F21`. Referencia `disc0:/PSP_GAME/USRDIR/all6.mp` e `all7.mp` na rodata vizinha (`0x12CD00`). |
| **BS-KR** (`ULKS-46189`) | **Sim** | `0x000CE9C8` | `0x01F100A6` (`0x000CED04`), `0x01F30003` (`0x000CED60`) | Mesmos ioctls; constante CRC32 `0x308CDC03` bate exatamente com os primeiros 512 B de `PSP_GAME/USRDIR/linkdata/linkdata00.tpk`. |
| **BS-JP** (`ULJM-06034`) | **Não** | — | nenhum | Sem ioctls `0x01F1`/`0x01F3` (lançamento tardio FW 6.60, como o P3 US PSN 2.00). |

**O que o host / HLE precisará fazer para o CE-KR:**
- Manter a política do projeto (não desativar a checagem; emular o UMD fielmente).
- O `psprecomp` já emula `0x01F100A6` (25 ms) e `0x01F30003` (35 ms >= 30 ms), mas sua tabela embutida `g_disc_lba[]` tem os arquivos do P3 (`INSDIR/DATA.TPA`, etc.). Para o CE-KR, basta gerar `<data>/disc_lba.txt` na extração do ISO com os LBAs reais dos arquivos de `PSP_GAME/USRDIR/` (ou verificar na rodada de bring-up exatamente qual LBA `0x000DAE30` solicita via `PSPRECOMP_TRACE_IO=1` e se `all6.mp`/`all7.mp` ou `data.tpa`/`stream.tpa` são abertos em `sceIoGetstat`).

---

## 6. Primeiro boot do CE-KR (tentativa curta, `psprecomp` inalterado)

Compilado em `~/metro-study/ce_kr/boot_test/` (fora do repo) com os 149 arquivos C gerados + um host mínimo de ~100 linhas linkado contra `build/psprecomp/libpsprecomp.a`, rodando 8 segundos com `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy` e software rasterizer:

1. **Primeira tentativa (com `psp_ctors_run` automático):** abortou antes de `module_start` com `dispatch miss` dentro de `psp_func_0012D480`, chamado por `psp_ctors_run` a partir da tabela heurística `ctors=0x00136240 (10)`. Trata-se de **falso positivo da heurística `psp_ctors_find`** (tabela de ponteiros/vtable confundida com lista de construtores).
2. **Segunda tentativa (`mod.ctors = 0`, `psprecomp` puro sem nenhum stub extra):**
   - `bad_mem = 0`, `dispatch_misses = 0`, `479 vblanks` (59,9 fps).
   - O jogo alocou memória (`1.310.720 B`), imprimiu seus logs no `sceKernelStdout` (`TOTAL_FREE_MEM_SIZE`, `MAX_FREE_MEM_SIZE`, `[TIME CHECK:iso]`), submeteu `3` display lists (`271` comandos GE) e ficou aguardando `sceUmdGetDriveStat` (`0x6B4A146C`).
3. **Terceira tentativa (adicionando apenas 8 stubs de `sceUmdUser`/`sceUtility`/`sceImpose` no host de teste, ainda sem mudar o `psprecomp`):**
   - **Avançou até a inicialização completa do jogo e reprodução do vídeo de abertura (`movie/1.pmf`)!**
   - Logs do próprio jogo: `[TIME CHECK:iso]`, `[TIME CHECK:CheckUMD]`, `[Memory Info]` (`Custom Max Memory: 17440 kb`), `[TIME CHECK:movie]`, `[TIME CHECK:CreateDM] : 0.065000 sec`.
   - Contadores em 8 s: `vblanks = 479`, `threads_created = 6`, `threads_started = 6`, `switches = 56.181`, `GE: 9 lists, 350 commands, 4 finishes, 12 vertices, 522.240 pixels`, **`bad_mem = 0`**, **`dispatch_misses = 0`**.
   - Captura gerada em `~/metro-study/ce_kr/boot_test/shot.png` (391.695 B, PPM 480×272).
   - Áudio ativo: `__sceSasCore` (1.391x), `sceAudioOutputPannedBlocking` (1.391x).
   - Loop principal ativo: `sceCtrlReadBufferPositive` (476x), `sceKernelPowerTick` (477x).
   - **Onde parou:** aguardando o HLE de `sceMpeg` (`sceMpegRingbufferAvailableSize`, `sceMpegGetAvcAu`, `sceMpegAvcDecodeYCbCr`, `sceMpegGetAtracAu`, `sceMpegAtracDecode`) — **todos já implementados no `game/hle_djmax.c` do P3**.

### Cobertura de imports do CE-KR
Dos **230** imports distintos no `metro_imports.c` do CE-KR:
- **118 (51,3%)** já existem no `psprecomp`.
- **+64** já existem no `game/hle_djmax.c` do P3 → **182/230 (79,1%)** cobertos sem código novo.
- Dos **48** faltantes: **28** são rede ad-hoc (`sceNet*`, stubs simples para single-player), **8** `sceLibFont`, **4** `sceUtility` (provavelmente OSK/Net), **2** `sceHprm`, **2** `sceUmdUser`, **2** `SysMemUserForUser` (`sceKernelTotalFreeMemSize` e `sceKernelSetCompiledSdkVersion`), e **2** miscelâneos (`sceKernelSetGPO`, `sceImpose`/`ModuleMgr`/`sceDisplay`/`ThreadMan`).

---

## 7. Recomendação de arquitetura, reaproveitamento e próximas rodadas

### 7.1 Arquitetura (alinhada à decisão de entregar Clazziquai Edition primeiro)
**Recomendação:** **um único repositório com tabela de edições (`game/editions/<chave>.h`)**, no mesmo modelo que já funciona em produção no EmotionalSense-P3, começando exclusivamente com a edição `ce_kr` (`ULKS-46190`).
- **Por quê:** CE-KR e BS-KR compartilham ~70% das funções, a mesma engine de IO/container (`0x0004C0DA`/`0x0004C0DE`), o mesmo conjunto de 29 bibliotecas de firmware, o mesmo esquema de anti-cópia e até integração cruzada via `ULKS46189LINK`. Manter a estrutura `editions/ce_kr.h` desde a Rodada 2 não adiciona custo ao bring-up do CE-KR e deixa o caminho pronto para adicionar `bs_kr` e `bs_jp` (e o suporte a Link Disc / Media Install) depois, sem refatoração.

### 7.2 Reaproveitamento do EmotionalSense-P3 (copiando e adaptando; P3 permanece só leitura)

| Componente do P3 | Destino no Metro | Esforço |
|---|---|---|
| `psprecomp` (submódulo) | Reaproveita direto (`cb438c6`) | Zero no início; avaliar depois apenas `psp_ctors_find` e `ms0:` case-insensitive |
| `game/hle_djmax.c`, `avc_dec.c`, `avc_csc.c`, `at3_dec.c` | Copia e adapta (remove endereços do P3; adiciona `sceKernelTotalFreeMemSize`, `sceLibFont` mínimo, stubs `sceNet*`/`sceHprm`) | Baixo — já cobre 79,1% dos imports do CE-KR |
| `game/host.c`, `crash.c`, `opt_json.c`, `exit_dialog.c`, `hfps.c` | Copia e adapta (desliga `mod.ctors` heurístico até validar, troca prefixo/título/ID) | Baixo |
| `launcher/` (`es_pipeline.py`, `es_prxreloc.py`, `es_chd.py`, CLI/GTK) | Copia e adapta para `ULKS46190` e layout `USRDIR/` + `disc_lba.txt` | Baixo/Médio |
| `scripts/release_guard.py`, `scripts/check_delay_slots.py`, testes de launcher | Copia e adapta nomes/regras | Baixo |
| `game/speed.c`, `score.c`, `buttons.c`, `guest_patches.c`, `game/editions/*.h` | **Não reaproveita endereços** (casamento P3 → CE foi 0% em gameplay); reaproveita apenas a arquitetura/padrões após mapear o CE-KR | Médio (rodadas dedicadas após o jogo rodar) |
| Android (`android/`) | Reaproveita a arquitetura completa depois que o CE-KR estiver jogável no PC | Adiar para pós-jogável |

### 7.3 Proposta de nomes (decisão do usuário — nada foi fixado)

| Item | Proposta A (paralelo exato ao P3) | Proposta B (curta) |
|---|---|---|
| Nome do app / janela | `EmotionalSense-Metro` (ou `EmotionalSense-CE` enquanto só houver CE) | `EmotionalSense-Metro` |
| Binário do jogo | `EmotionalSense-Metro-game` | `es-metro-game` |
| Prefixo de variáveis de ambiente | `ESMETRO_` (ex.: `ESMETRO_LOG=1`, `ESMETRO_CLOCK=virtual`) | `EMOTIONALSENSE_METRO_` |
| ID do app Android (futuro) | `com.burnermanx.emotionalsense.metro` | `com.burnermanx.esmetro` |
| Pasta de dados padrão | `~/.local/share/EmotionalSense-Metro` (Linux) / `%LOCALAPPDATA%\EmotionalSense-Metro` (Windows) | idem |

### 7.4 Lista das próximas rodadas (Clazziquai Edition primeiro)

1. **Rodada 2 — Bring-up do CE-KR até o título e menu (PC Linux):**
   - Portar o host mínimo + `hle_djmax.c` (`sceMpeg`/FFmpeg, `sceAtrac3plus`, `sceUtilitySavedata`, `sceUmdUser`, `sceKernelTotalFreeMemSize`, stubs `sceNet*`/`sceHprm`, `sceLibFont` se necessário) e `CMakeLists.txt` com `game/editions/ce_kr.h`.
   - Extrair e gerar `disc_lba.txt` para o CE-KR; confirmar `bad_mem = 0`, `dispatch_misses = 0`, vídeo de abertura (`1.pmf`) rodando e chegada à tela de título e menu principal (software + Vulkan).
2. **Rodada 3 — Gameplay jogável do CE-KR, áudio, save e anti-cópia:**
   - Criar rota roteirizada até entrar em uma música (4B/2B), confirmar teclas, notas no tempo, áudio sem estalos, criação/leitura de `SD.BIN` em cópia de teste, e confirmar veredito `OK` da checagem anti-cópia (`0x000DAE30` / `0x000F8D7C`) sem punição após 2–3 músicas.
   - Avaliar suporte a `ULKS46190DAT/DATA.TPA` (Media Install / CE Season 2) via `ms0:` case-insensitive.
3. **Rodada 4 — Launcher, `release_guard` e empacotamento PC:**
   - Adaptar `launcher/` (CLI + GTK), `es_pipeline.py` (ISO/CHD/CSO → `disc` → `pspdecrypt` → `prxreloc` → `allegrexrecomp` → build), `scripts/release_guard.py`, testes unitários e bateria roteirizada.
4. **Rodada 5 — Recursos opcionais do CE-KR (estilo P3):**
   - Mapear diretamente no CE-KR: cena global, velocidade (Auto Velocity / Respect), Fever, pontuação Respect, símbolos de botão e AES nativo (se o CE usar AES em carregamento).
5. **Rodada 6+ — Android e/ou expansão para Black Square (`bs_kr`, `bs_jp`) e Link Disc (`ULKS46189LINK`):**
   - A definir conforme prioridade do usuário após o CE-KR estar estável no PC.

---

## 8. Achados relevantes para levar futuramente ao `emotionalsense-recomp-kit`

1. **Falso positivo de `psp_ctors_find` em vtable (`psp-recomp-bringup`):** no CE-KR, `psp_ctors_find` apontou `0x00136240 (10)` como tabela de construtores, mas era uma tabela de ponteiros/vtable que disparou `dispatch miss` antes de `module_start`. Vale documentar explicitamente o teste rápido "zerar `mod.ctors = 0` no primeiro boot" quando um `SIGABRT` ocorrer dentro de `psp_ctors_run`.
2. **Caminhos `ms0:` sem barra e case-insensitivity de FAT32 (`psp-recomp-bringup` / `djmax-pentavision`):** jogos da Pentavision (CE e BS) abrem `ms0:PSP/SAVEDATA/<ID>DAT/data.tpa` sem `/` após `ms0:` e em minúsculas, enquanto pacotes de Memory Stick trazem `DATA.TPA` em maiúsculas.
3. **Containers `.tpk` (`0x0004C0DE`) ao lado de `.tpa` (`0x0004C0DA`) (`djmax-pentavision`):** CE e BS usam o mesmo cabeçalho de 12 bytes do P3 tanto para `.tpa` (`0x4c0da`) quanto para `.tpk` (`0x4c0de`), e em `USRDIR/` em vez de `INSDIR/`.
4. **Anti-cópia Pentavision consistente (`djmax-pentavision`):** CE-KR e BS-KR usam os mesmos ioctls (`0x01F100A6` e `0x01F30003`) e a mesma string ofuscada `"vne1;"` (`"umd0:"` + 1) do P3, com limiar mínimo de **30 ms** já na leitura 1 no CE-KR (no P3 era 20 ms na 1 e 30 ms na 2); o lançamento tardio BS-JP (FW 6.60) não tem os ioctls, exatamente como o P3 US PSN 2.00.
5. **Queda brusca de casamento de assinaturas entre gerações da mesma engine (`djmax-pentavision`):** dentro da mesma geração (CE ↔ BS: 70%; BS-KR ↔ BS-JP: 82%) o `s3_match.py` funciona muito bem, mas entre gerações (Metro 2008 ↔ P3 2010: ~20–34%) **nenhuma** função de gameplay casa automaticamente — o método do P3 se transfere, mas os endereços precisam ser medidos do zero no primeiro jogo de cada geração.
