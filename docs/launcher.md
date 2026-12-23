# Launcher, pipeline ISO → build e bateria roteirizada (`ce_kr`)

Documentação técnica do launcher (`launcher/`), do pipeline de preparação ponta a ponta, dos guardas de higiene/recompilação (`scripts/release_guard.py`, `scripts/check_delay_slots.py`) e da bateria roteirizada (`scripts/check_scripts.sh` + `scripts/routes/`) para o **DJMAX Portable Clazziquai Edition** (`ULKS-46190`, `ce_kr`).

> **Nota legal:** nenhum arquivo, byte, textura, fonte proprietária, chave, save ou código C gerado derivado do jogo é versionado neste repositório ou distribuído. Todo o material extraído, decifrado, gerado e compilado permanece exclusivamente na pasta de dados do jogador (`<data>`, fora do repositório).

---

## 1. Arquitetura do `launcher/`

| Módulo | Responsabilidade |
|---|---|
| `launcher/metro_launcher.py` (`python3 -m launcher`) | Ponto de entrada: abre a janela (sem argumentos) ou roda a CLI (`--check-iso`, `--prepare`, `--run`, `--status`, `--build-texpack`, `--shots`, `--smoke`). |
| `launcher/metro_gui.py` | A janela (Tk Canvas + Pillow, portada do launcher do P3): telas SETUP, LOADING, PLAY, OPTIONS e TEXTURES, teclado, gamepad, tema e idioma. Cada tela é uma imagem Pillow; testes e capturas não precisam de display. |
| `launcher/metro_theme.py` | Os dois temas desenhados do zero (claro, na linguagem do Clazziquai; escuro, na do Black Square), fontes (Lato e Noto Sans CJK de `third_party/`) e detecção do tema do sistema. |
| `launcher/metro_i18n.py`, `launcher/locales/` | Idioma (en, pt-BR, es, ja, ko) e as strings, um JSON por idioma com as mesmas chaves. |
| `launcher/metro_pad.py` | Gamepad pelo SDL2 já presente (ctypes, só a API de game controller). |
| `launcher/assets/build_assets.py` | Gera os PNG de fundo, cabeçalho e barra de seleção dos dois temas (`launcher/assets/generated/`, fora do git; a janela os desenha na partida se faltarem). |
| `launcher/metro_pipeline.py` | Pipeline idempotente em 7 passos (imagem → `<data>/game/emotionalsense-metro`), leitor ISO9660 e parser `PARAM.SFO`. |
| `launcher/metro_kit.py` | Compila o jogo com o kit (`manifest.json`/`target.json`): Linux e Windows geram a biblioteca da edição (`.so`, DLL) e o shell; também o `--selftest`. |
| `launcher/metro_edition.py` | Tabela de edições suportadas (`ce_kr`: `ULKS46190` ver `1.04`; `bs_kr`: `ULKS46189` ver `1.13`, Rodada 30), validação do SHA-256 do `eboot.raw.elf` decifrado e gravação de `<data>/disc_lba.txt`. |
| `launcher/metro_prxreloc.py` | Aplicação estática das relocações segment-relative `PT_PRXRELOC`/`SHT_PRXRELOC` (`0x700000A0`) antes da recompilação; rejeita `0x700000A1`. |
| `launcher/metro_cso.py` / `launcher/metro_chd.py` | Leitura transparente de imagens comprimidas **CSO** (deflate), **ZSO** (LZ4 em Python puro) e **CHD** (via `libchdr` por `ctypes`), sem criar ISO temporário. |
| `launcher/metro_config.py` | Persistência em `<data>/launcher.json`, validação de opções, montagem da linha de comando e variáveis `EMOTIONALSENSE_METRO_*`. |
| `launcher/metro_env.py` | Higienização do ambiente de subprocessos (`LD_LIBRARY_PATH` / `LD_PRELOAD` de bundlers ou Steam Runtime; manter via `EMOTIONALSENSE_METRO_KEEP_STEAM_ENV=1`). |
| `scripts/make_manifest.py`, `scripts/make_kit.py` | Manifesto e montagem do kit que viaja no pacote (fontes, compilador, libs, `pspdecrypt`, `libchdr`, `allegrexrecomp`); o kit não leva nada do jogo. |
| `scripts/build_launcher.py`, `recomplauncher.json` | Launcher PyInstaller + kit + licenças; `.tar.gz`/`.zip`, AppImage com `gh-releases-zsync` e `.zsync`, e o manifesto para RecompLauncher/Quiver. |

### Pasta de dados padrão e variáveis de ambiente
- **Pasta padrão (`<data>`):** `$EMOTIONALSENSE_METRO_DATA`, senão `$RECOMPLAUNCHER_DATA`, senão `recompdata/` ao lado do programa (quando existe: instalação gerida por RecompLauncher/Quiver, sem atualização própria), senão `EmotionalSense-Metro-data/` ao lado do programa (do `.AppImage` ou do `.exe`; num checkout, a raiz do repositório). Programa em pasta sem escrita: mensagem de erro, sem cair para a pasta do usuário. Caches e temporários (`cache/`, `tmp/`) ficam dentro dela.
- **Mudança da pasta antiga** (`launcher/metro_migrate.py`, só no programa empacotado e nunca com `--data` avulso ou `EMOTIONALSENSE_METRO_DATA`): o que está em `%LOCALAPPDATA%`/`~/.local/share` `emotionalsense-metro` passa para `<data>`. Destino vazio: a pasta inteira. Destino já em uso: saves, recordes, opções e o que faltar; o que existe nos dois lados fica o do destino e o antigo vai para `<data>/save-backup/<data-hora>/`. Entre discos diferentes, o jogo preparado não é copiado (prepara de novo).
- **Layout dentro de `<data>`:**
  - `disc/PSP_GAME/...` — arquivos extraídos da imagem do jogador
  - `disc_lba.txt` — tabela `disc0:/<caminho> <lba>` gerada a partir do diretório ISO9660
  - `module/eboot.raw.elf` e `module/eboot.elf` — módulo decifrado e relocado
  - `gen/metro_*.c` — C gerado pelo `allegrexrecomp`
  - `build/` — diretório de build CMake/Ninja isolado fora do repositório
  - `game/emotionalsense-metro` — binário nativo final
  - `ms/` — Memory Stick virtual (`ms0:/`, saves `SD.BIN` e Media Install), **um só para todas as edições** (Rodada 31)
  - `launcher.json` e `prepared.json` — preferências e metadados da última preparação
  - `metro_prepared.json` — edições preparadas (o `done` do `recomplauncher.json`)

### Opções expostas pelo launcher (suportadas por `game/host.c`)
Apenas opções já suportadas pelo host atual são expostas na CLI e na janela (todas têm linha e dica nas abas Video, Textures, Controls, Rules, Audio e General):
- `renderer`: `auto` (Vulkan com fallback software), `vulkan`, `software`, `null`
- `scale`: escala da janela (`0` = auto, `1`..`8`)
- `internal_scale`: escala interna (`0` = automática, padrão: a menor que cobre a resolução da tela, até 4x, 2x no Android; `1`..`8`). Um `1` salvo por versões antigas vira `0` uma vez (`internal_scale_migrated`)
- `fullscreen`: `auto` (lembra último modo), `0` (janela), `1` (tela cheia)
- `verbose`: `--verbose` / `EMOTIONALSENSE_METRO_LOG=1`
- `perf`: `EMOTIONALSENSE_METRO_PERF=1`
- `trace_audio`: `EMOTIONALSENSE_METRO_TRACE_AUDIO=1`
- `speed`: `original` (padrão) ou `respect`; `fever`: `respect` (padrão desde a Rodada 66; só Clazziquai — no Black Square fica sempre `original` e a opção não aparece) ou `original`; `score`: `respect` (padrão desde a Rodada 66) ou `original`; ver [respect-options.md](respect-options.md)
- `judgment` (o Club Tour fica sempre original, e os recordes vão para o mesmo save):
  - `portable3` (padrão): o MAX 100% passa a ter 90% da janela do MAX 90% do próprio jogo; inspirado no DJMAX Portable 3.
  - `respect`: as 11 janelas Normal do DJMAX Respect V, em ms (MAX 100% ±42, 90% ±59, 80% ±76, 70% ±93, 60% ±110, 50% ±120, 40% ±130, 30% ±140, 20% ±150, 10% ±160, 1% ±170), iguais em qualquer música, modo e dificuldade. Valores de engenharia reversa feita por fãs (<https://ccccclovemiku.xyz/zh/note-4>), não oficiais. Notas analógicas mantêm a tabela do disco.
  - `original`: o tempo do disco.
- `unlock_all`: `on` (padrão, desbloqueia músicas/modos/itens sem sobrescrever recordes) ou `off` (progressão original); ver [respect-options.md](respect-options.md)
- `key_match`, `green_notes` (só Black Square): `strict` / `normal` (padrões desde a Rodada 66: autocorrect e notas verdes desligados) ou `original` (comportamento do disco; a abertura analógica `analog_intro` está oculta desde a Rodada 44); ver [bs-play-options.md](bs-play-options.md)
- `link_charts` (Clazziquai Edition): `on` (padrão) ou `off`; `--link-charts` / `EMOTIONALSENSE_METRO_LINK_CHARTS`; ver [link-charts.md](link-charts.md)
- `buttons`: `auto` (padrão, segue o último controle usado), `playstation`, `xbox`, `steamdeck`, `nintendo` ou `keyboard` (símbolos de botão nos menus, Vulkan); ver [buttons.md](buttons.md)
- `confirm`: `original` (padrão, ○ confirma) ou `cross` (✕ confirma fora das músicas); ver [buttons.md](buttons.md)
- `high_fps` ("Limite de quadros" na tela): `auto` (padrão, segue a taxa da tela: liga em tela de taxa fixa; em 60 Hz, no PC, ritma como 75 Hz para suavizar as notas; desliga com VRR), `off` ("Fixo": os 60 fps originais), `on` ("Sem limite": até a taxa da tela) ou taxa em Hz (`75`, `90`, `120`, `144`, `240`...); ver [high-fps.md](high-fps.md)
- `tex_pack`: `off` (padrão), `on` (`<data>/texpack/`) ou caminho de pack de texturas; ver [tex-upscale.md](tex-upscale.md)
- `tex_filter`: `off` (padrão) ou `lanczos` (filtro 4× em tempo real quando não há arquivo no pack); ver [tex-upscale.md](tex-upscale.md)
- `audio_offset`: inteiro em ms, `-200`..`200` (padrão `0` = original); `--audio-offset` / `EMOTIONALSENSE_METRO_AUDIO_OFFSET`. Positivo atrasa notas e `Judge` em relação à música; ver [timing-ce.md](timing-ce.md) §4
- `theme`: `system` (padrão; segue o claro/escuro do sistema), `light` (aparência Clazziquai) ou `dark` (aparência Black Square); `--theme`. Só do launcher: o jogo ignora a chave.
- `language`: `auto` (padrão; idioma do sistema), `en`, `pt-BR`, `es`, `ja` ou `ko`; `--language`. Só do launcher.
- `tex_model`: `avideo4` (padrão, BSD-3) ou `dat2` (CC BY 4.0). Cada modelo tem o seu pacote e trocar alterna entre os já criados; também no menu do jogo
- `texpack_auto`: `on` (padrão) ou `off`; `--texpack-auto` / `EMOTIONALSENSE_METRO_TEXPACK_AUTO` (a env ganha do arquivo). Só do launcher: com o jogo aberto, pack do modelo escolhido pronto (os dois modelos; regras atuais) e ferramentas já baixadas, amplia em segundo plano as texturas que o jogo enfileirou, **só fora das músicas**; ver [tex-upscale.md](tex-upscale.md#upscaler-automático-durante-o-jogo-rodada-28). Na janela: aba Textures, linha "Upscale while playing".

---

## 2. Pipeline ponta a ponta (ISO/CHD/CSO/ZSO → build)

```text
Imagem (ISO/CHD/CSO/ZSO, somente leitura)
  └─ [1/7] check    : com kit, confere alvo/ferramentas do kit e recusa psp-files/; sem kit (checkout-fonte), verifica cmake, ninja/make, cc, pkg-config
  └─ [2/7] verify   : lê PSP_GAME/PARAM.SFO e confirma edição suportada (ce_kr / ULKS46190 1.04, bs_kr / ULKS46189 1.13)
  └─ [3/7] extract  : extrai PSP_GAME/... para <data>/disc/ e gera <data>/disc_lba.txt
  └─ [4/7] decrypt  : executa pspdecrypt (GPL-3.0, processo separado, nunca linkado) -> valida SHA-256 -> metro_prxreloc -> <data>/module/eboot.elf
  └─ [5/7] toolkit  : usa o allegrexrecomp do kit; sem kit, reutiliza ou compila no build do toolkit
  └─ [6/7] recomp   : allegrexrecomp funcs + emit (prefixo metro) -> <data>/gen/ -> scripts/check_delay_slots.py
  └─ [7/7] compile  : com kit, zig/llvm-mingw (`metro_kit.py`) -> biblioteca+shell (Linux e Windows); sem kit, CMake; depois prepared.json
```

### Edições e pastas de dados (Rodada 30)
- `ce_kr` usa a raiz da pasta de dados (`<data>/disc`, `<data>/game`, ...); as outras edições usam `<data>/editions/<chave>/` (`metro_edition.edition_dir`). Cada edição é preparada e roda sozinha: `--prepare --edition bs_kr` numa pasta **sem** o CE funciona (medido na Rodada 30, ver [bringup-bs.md](bringup-bs.md)).
- `bs_kr` (Black Square, Coreia, `ULKS46189` `1.13`; `sha256` do `eboot.raw.elf` decifrado `718df390...ef130`): `python3 launcher/metro_launcher.py --iso <BS.iso> --edition bs_kr --prepare --data <pasta>` e `--run --edition bs_kr`. O binário sai de `-DMETRO_EDITION=bs_kr`; os recursos do host que dependem de endereços da edição (`METRO_HAS_*`, `game/edition.h`) valem no BS desde a Rodada 33 (Respect, destrave, tributo, diálogos, AV offset, alto FPS); botões, fila de texturas e upscaler em jogo valem no BS desde a Rodada 34 (o texfix não: o BS não tem o defeito do CE).
- **Várias edições (Rodada 31):** o jogador prepara só o CE, só o BS ou os dois.
  - **Padrão:** `edition` no `launcher.json`. Com um só jogo pronto ele é o padrão (`metro_config.settle_edition`/`load_ready`, aplicado ao abrir a janela, ao jogar e depois de preparar); com os dois, vale a escolha salva e nada a troca sozinho.
  - **CLI:** `--prepare --iso <disco>` lê a edição do `PARAM.SFO` (`inspect_image`) e prepara na pasta dela; `--edition` só força. Sem `--edition`, `--run`, `--build-texpack` e `--process-texqueue` usam o `edition` do `launcher.json`. `--disc <edição>=<imagem>` é `--iso` com `--edition` num argumento só e recusa o disco do outro jogo. Com `--progress-lines` e sem imagem, `--prepare` refaz cada edição já extraída, sem abrir a janela.
  - **RecompLauncher:** cada edição é um jogo em `games` (`clazziquai`, `blacksquare`), com o próprio disco e `--edition`; saves, opções e `done` são comuns aos dois. O id de cada entrada (`ce_kr`, `bs_kr`) é a chave da edição, usada em `wrong-input <id>`.
  - **Janela:** SETUP aceita o disco de qualquer edição suportada; o PLAY mostra o nome do jogo padrão; "Adicionar outro disco" não troca a edição que existe; com as duas prontas aparece a linha "Jogo" (←/→ ou OK alterna CE/BS e grava) e a mesma chave na aba General. Os nomes dos jogos não se traduzem.
  - **Recursos que uma edição não tem** (`metro_edition.UNAVAILABLE`, vazio desde a Rodada 34: o BS tem tudo) ficam desabilitados com a dica "ainda não disponível no ...". `--build-texpack` recusa com mensagem; o auto não liga; `--tex-pack` não é passado ao jogo. O mecanismo segue, testado com uma tabela simulada. `--build-texpack --edition bs_kr` usa as rotas de `scripts/dump/bs_kr/`.
- **`ms0:` compartilhado (Rodada 31):** o launcher passa sempre `--ms <data>/ms` (a raiz) a todas as edições, como num PSP: cada jogo vê os saves e o `ULKS46189LINK` do outro.
  - **Host:** `--ms <dir>` ou `EMOTIONALSENSE_METRO_MS` (a pasta deve se chamar `ms`; o padrão continua `<data>/ms`). O `psprecomp` mapeia `ms0:` para `<root>/ms`; sem mudar o `psprecomp`, o host põe a raiz de E/S na pasta-mãe do `ms` e aponta o `disc0:` para `<data>` (`psp_io_set_disc_root`). A pasta de texturas não depende da raiz (o host fixa `EMOTIONALSENSE_TEX_PACK`).
  - **Migração (uma vez, ao rodar ou preparar):** `metro_edition.migrate_ms` move arquivo a arquivo o que um launcher antigo deixou em `<data>/editions/<chave>/ms` para `<data>/ms`. Nunca sobrescreve nem apaga: um arquivo já presente na pasta comum fica, e a cópia antiga também (log `ms0: ... exists, the old copy stays in ...`). Só pastas vazias são removidas. Cada arquivo movido é logado.
  - O `metro_texpack` continua usando `<edata>/ms` do CE (`edata` do CE é a raiz, que é a pasta comum).
- **Jogar pelo shell (Rodadas 39, 47 e 81, Linux e Windows):** no Linux o `step_compile` faz **uma** compilação por edição (`<edata>/build`, `-DMETRO_SHELL_LIB=ON`): a biblioteca `libmetro_game_<edição>.so` (pasta `game/` da edição) e o `emotionalsense-metro-shell` (`<data>/shell/`); não há mais executável do jogo (CE 102 s -> 47 s medidos). No Windows é igual desde a Rodada 81 (`metro_game_<edição>.dll` e `emotionalsense-metro-shell.exe`; `metro_env.game_lib_name`/`shell_name`); uma edição feita antes (o executável do Windows) conta como "de outra versão" em `stale_editions` e é refeita do disco já extraído, sem pedir a imagem, e o executável velho é apagado. `game_binary` devolve a biblioteca no Linux e no Windows. "Jogar" (`metro_config.build_launch_cmd`) **sempre** abre o shell (Linux e Windows), com uma edição ou duas, com ou sem save (primeiro boot) e com qualquer renderer: `software` e `null` ganham uma janela comum (o shell só pede `SDL_WINDOW_VULKAN` aos demais, e cai para janela comum se o SDL não fizer a Vulkan). A troca R1 só existe com as duas edições e os dois saves (o shell confere). `--game` usa `\x1f` (`metro_config.SEP`) no lugar de vírgula, então caminhos com vírgula valem. Quem precisa do jogo sem a janela do shell (despejo de texturas, `--compress-textures`, rotas) usa `metro_config.game_cmd`: `shell --nowindow --game g=<lib>\x1f<edata> --start g -- <args>`; o jogo abre a própria janela, como o executável, e o código de saída é o dele. O shell começa na edição escolhida (ou na primeira pronta). As opções do launcher chegam iguais (as comuns depois de `--`; `--edition` e `--tex-pack` por jogo via `--game-arg`; escala e tela cheia viram `--window`/`--fullscreen` do shell). Com a janela, o relatório de crash/Vulkan olha a pasta `crashes/` das edições prontas.
- **Ainda presume o CE:** os testes de `test_gui` fora de `TestEditions`; o Link Disc só compartilha a pasta (nada foi testado entre os jogos).

### Uso rápido (janela e CLI)
```bash
# Abrir a janela (Tk + Pillow; no Linux: python3-tk e python3-pil)
python3 -m launcher
# Abrir com outro tema e escolher o idioma (ficam em launcher.json)
python3 -m launcher --theme dark --language pt-BR
# Capturas de todas as telas nos dois temas, sem display
python3 -m launcher --shots ~/.cache/capturas

# Inspecionar imagem sem extrair
python3 launcher/metro_launcher.py --check-iso /caminho/para/ce_kr.iso

# Preparar ponta a ponta (ISO -> binário) em uma pasta de dados
python3 launcher/metro_launcher.py --iso /caminho/para/ce_kr.iso --prepare --data /caminho/para/dados

# Consultar estado da preparação
python3 launcher/metro_launcher.py --status --data /caminho/para/dados

# Executar o jogo preparado (argumentos após -- vão direto para o host)
python3 launcher/metro_launcher.py --run --data /caminho/para/dados --renderer vulkan
# Ajustar buffer de áudio (auto=32ms/512 frames no desktop, low=16ms, normal=32ms, high=40ms, ou 5..100 ms)
python3 launcher/metro_launcher.py --run --data /caminho/para/dados --audio-buf auto
# Atrasar as notas em 40 ms em relação à música (som chega tarde)
python3 launcher/metro_launcher.py --run --data /caminho/para/dados --audio-offset 40
```

---

### A janela (`metro_gui.py`)
- **Telas:** SETUP (escolher o disco: o launcher reconhece pelo `PARAM.SFO`), LOADING (as 7 etapas do pipeline, progresso, última linha do log, cancelar com Esc), PLAY (Jogar, Opções, Tema, pasta de dados, outro disco, Sair), OPTIONS (6 abas: todas as chaves do `launcher.json`, com dica por linha; as ações "Criar o pacote de texturas" e "Ampliar a fila" ficam na aba Textures) e TEXTURES (confirmar, progresso, resultado).
- **Entrada:** setas e Enter/Esc; Q/E ou Ctrl+Tab trocam a aba; **Tab** troca o tema em qualquer tela. Gamepad: d-pad ou analógico, o botão sul/leste é OK/Voltar conforme a opção `confirm`, LB/RB ou LT/RT trocam a aba, Y (botão de cima) troca o tema.
- **Tema:** começa pelo do sistema (Windows: `AppsUseLightTheme` no registro; Linux: portal `org.freedesktop.appearance color-scheme`, depois `gsettings`, depois `GTK_THEME`; claro se nada responder). A troca (Y no controle, Tab no teclado, ou a aba General) grava a escolha explícita (`light`/`dark`) em `launcher.json`.
- **Jogo:** Jogar roda o binário com as opções do `launcher.json`; os códigos de saída 76 (reiniciar) e 75 (abrir o launcher) do diálogo de opções do jogo são tratados, e a janela lê de novo o `launcher.json` ao voltar.
- **Aparência e legal:** nada vem do jogo ou do disco; só paletas e formas escritas como números em `metro_theme.py` e as fontes abertas já no repositório.
- **Windows:** o código usa só Python, Tk e Pillow (registro do Windows para o tema, `os.startfile`, `%LOCALAPPDATA%`). O pipeline usa o kit (`pspdecrypt.exe`, a DLL do jogo e o shell `.exe`, as ferramentas, DLLs ao lado); o `release.yml` monta o kit e roda o selftest em `windows-latest`. O pipeline ainda não foi exercitado à mão num Windows real; o jogo pelo shell (DLL) foi exercitado no Wine, não no Windows (ver `docs/shell.md`, "Windows").

---

## 3. Testes unitários e guardas (`scripts/`)

- **Testes unitários do launcher** (`launcher/tests/`, sem depender de arquivos do jogo):
  ```bash
  python3 -m unittest discover -s launcher/tests -v
  ```
  Cobre `metro_edition` (`ce_kr`, `disc_lba.txt`, SHA-256), `metro_prxreloc` (ELF sintético com `R_MIPS_32/26/HI16/LO16` e rejeição de `0x700000A1`), ISO9660/SFO/CSO/ZSO sintéticos, `metro_config`/`launcher.json`, sanitização de ambiente, CLI, a janela (`test_gui.py`: detecção do tema com ambiente simulado, i18n, carga e gravação de cada opção, fluxo das telas e capturas dos dois temas em 5 idiomas), pipeline mockada ponta a ponta, `release_guard` e `check_delay_slots`.
- **Guarda de limpeza e legalidade (`scripts/release_guard.py`):**
  ```bash
  python3 scripts/release_guard.py                 # verifica git ls-files do repositório
  python3 scripts/release_guard.py <artefato...>   # verifica diretórios, .zip, .apk, .tar.*, .AppImage
  ```
  Falha se encontrar C gerado (`metro_*.c`), ELF/PRX, `*.tpa/*.tpk/*.iso/*.cso/*.zso/*.chd`, `SD.BIN`, `disc_lba.txt`, binários preparados, pastas de dados (`disc/`, `module/`, `ms/`, `gen/`, `psp-files/`) ou pastas de `DISC_ID`.
- **Verificador de delay slots (`scripts/check_delay_slots.py`):**
  ```bash
  python3 scripts/check_delay_slots.py <data>/gen
  ```
  Falha se alguma função gerada em `metro_funcs_*.c` encerrar com transferência de controle (`j`, `jr`, `jal`, `jalr`, `b*`) caindo no bloco seguinte sem emitir o delay slot.

---

## 4. Bateria roteirizada (`scripts/check_scripts.sh` + `scripts/routes/`)

Rotas determinísticas contendo apenas sequências `vblank:mascara_botoes:duracao` (sem nenhum dado derivado do jogo):
- `scripts/routes/boot_title.script`: abertura `1.pmf` → idioma → criação de perfil (`SD.BIN`) → `[TIME CHECK:Title]`.
- `scripts/routes/arcade_2b_play.script`: recarga de `SD.BIN` → carrossel de título (`ARCADE`) → `2B INTRO MODE` → `[TIME CHECK:FreeSelectMusic]` → `[TIME CHECK:MainGame - Start]` → inputs de gameplay → menu `PAUSE`.
- `scripts/routes/season2_smoke.script`: cópia isolada de `ULKS46190DAT/DATA.TPA` em `<tmp>/ms/PSP/SAVEDATA/ULKS46190DAT/` → confirma abertura case-insensitive em `ms0:`, `DATA_ALL_PACK : data.tpa` e chegada em `[TIME CHECK:FreeSelectMusic]`.

O script `scripts/check_scripts.sh`:
- Recusa rodar se `METRO_CHECK_DATA` apontar para `psp-files/` ou para a pasta padrão do usuário (`~/.local/share/emotionalsense-metro`), para uma `EmotionalSense-Metro-data/` ou para uma `recompdata/`.
- Cria sempre uma cópia temporária descartável (`ln -s disc module`, cópia de `disc_lba.txt`, `ms/` isolado).
- Executa em modo headless (`SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`, `--renderer null` por padrão) e exige `bad_mem=0`, `dispatch_misses=0`, zero ocorrências de `(unimplemented)` e exit status 0 em todas as rotas.

```bash
# Bateria completa
METRO_CHECK_DATA=/caminho/para/launcher_data scripts/check_scripts.sh

# Rota rápida isolada
METRO_CHECK_DATA=/caminho/para/launcher_data scripts/check_scripts.sh boot_title
```

Crash and Vulkan reports after a run: [diagnostics.md](diagnostics.md).
