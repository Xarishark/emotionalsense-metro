# EmotionalSense-Metro no Android (arm64 e x86_64, v0.1.0)

App Android completo, portado da mecânica do EmotionalSense-P3 (SAF, foreground service, kit on-device, mini-APK do
módulo, W^X) para o Metro. **Nada derivado dos jogos entra no APK nem no repositório**: o disco é o do jogador, extraído
no aparelho; o C gerado, o `eboot.elf` e o `.so` do jogo ficam em `filesDir` e são compilados/instalados só no aparelho.
O APK leva o app e o kit (compilador clang/lld do Termux, sysroot NDK, SDL2, FFmpeg LGPL, pspdecrypt GPL como processo
separado, allegrexrecomp, `metro_prxreloc`, `libpsprecomp.a`, objetos do host e as fontes/locales/PNGs do launcher).

## Visual: o tema do launcher PC do Metro (decisão de 2026-12-16)

O launcher Android **não usa o visual do P3**: usa o mesmo visual do launcher PC do Metro, com os dois temas de
`launcher/metro_theme.py` — **claro** (Clazziquai) e **escuro** (Black Square) — seguindo o modo claro/escuro do Android
por padrão (`theme: system`). Os PNGs de fundo/cabeçalho/faixa são os gerados por `launcher/assets/build_assets.py`
(copiados para `android/app/src/main/assets/theme/`), as cores são as tabelas de `metro_theme.py` (um teste compara),
a tipografia é Lato Bold + Noto Sans CJK (assets OFL de `third_party/`, copiados pelo Gradle) e as telas
SETUP / LOADING / PLAY / OPTIONS são desenhadas em **Jetpack Compose** nativo (`MetroComposeUi.kt`), adaptadas para
retrato e paisagem com troca rápida de edição (Clazziquai / Black Square) em 1 toque no topo da tela principal. O tema
troca em runtime pelo cabeçalho, pela opção `theme`, por Tab ou Y (controle/teclado). `StageBackgroundView.kt` e as
cores/visual do P3 não foram copiados.

## Como montar

Requisitos: Android SDK (compileSdk 36), NDK 27.2.12479018, JBR do Android Studio e os mesmos downloads do P3
(SDL2 2.30.11, FFmpeg 7.1, OpenSSL 3.4.0, Termux clang/lld, pspdecrypt no revision fixo). O script baixa/trava as
versões; `build-android/dl` pode ser copiado de uma árvore já montada.

```bash
# 1. Kit + runtime + compilador on-device em build-android/stage/<abi>/ (arm64-v8a ou x86_64)
scripts/android_build_deps.sh --abi arm64-v8a --api 26
scripts/android_build_deps.sh --abi x86_64 --api 26

# 2. APK (debug para testes; o release usa as mesmas chaves do PC quando ANDROID_KEYSTORE_* existem)
export JAVA_HOME=/opt/android-studio/jbr ANDROID_HOME=$HOME/Android/Sdk
(cd android && ./gradlew :app:assembleDebug)
# saída: android/app/build/outputs/apk/debug/app-debug.apk (debug)
```

Release (mesmo certificado em todos os upgrades do app):

```bash
ANDROID_KEYSTORE_PATH=... ANDROID_KEYSTORE_PASS=... ANDROID_KEY_ALIAS=... ANDROID_KEY_PASS=... \
  (cd android && ./gradlew :app:assembleRelease)
```

O `build.gradle.kts` empacota `build-android/stage/<abi>/kit/<abi>/` como `assets/kit-<abi>.tgz` (o
`kit_manifest.json` ganha o `kit_version`) e gera `assets/gamemodule_manifest.bin` com aapt2. `packageAndroidKit`,
`buildGameModuleManifest` e `stageMetroAssets` (locales do PC + fontes) rodam antes do `preBuild`. O release do
GitHub gera um APK por ABI (`-PandroidAbis=arm64-v8a` e `-PandroidAbis=x86_64`); o debug padrão empacota as ABIs
cujos kits estão no stage. Um kit velho no stage gera um APK velho: rode o script de novo quando o host/psprecomp
mudar (o stamp do kit entra no dex).

## Como funciona

1. **LauncherActivity** (tema do Metro): SAF (`ACTION_OPEN_DOCUMENT`) escolhe ISO/CSO/ZSO; o SFO identifica a edição
   (`ce_kr` = ULKS46190 1.04, `bs_kr` = ULKS46189 1.13). SETUP/LOADING/PLAY/OPTIONS; o log e o progresso do trabalho
   vêm do `PrepareJob` (sobrevive à rotação e ao app em segundo plano) com notificação do `PrepareService`.
2. **Preparo no aparelho** (`RecompPipeline`): antes de gravar qualquer coisa, confere tamanho e SHA-256 da imagem
   (setores de 2048 bytes; tabela em `Edition.kt`, igual à de `launcher/metro_edition.py`). Depois extrai o disco para
   `filesDir` (ou `editions/bs_kr/`), com o marcador `.extracted.json` (o SHA-256) gravado por último; grava
   `disc_lba.txt`, executa `libpspdecrypt.so` como processo separado, confere o SHA-256 do EBOOT decifrado,
   reloca com `libmetro_prxreloc.so`, roda `liballegrexrecomp.so funcs` + `emit ... metro --extern ...` para
   `gen/metro_*.c`, compila com `libclang21.so` do kit e linka com `liblld.so`. O kit tem `objs/` do host por edição e
   `--wrap=psp_func_<hex>` de `game/editions/<key>.h` (`METRO_FN_*`).
3. **Instalação W^X**: o `.so` do jogo vai para um mini-APK `com.burnermanx.emotionalsense.metro.gamemodule`, STORED
   e alinhado a 16 KiB, assinado pelo próprio app (chave RSA local em `filesDir/signing`) e instalado via
   `PackageInstaller` (é preciso permitir "instalar apps desconhecidos"). `module_state.json` por edição decide
   ISO → preparar → instalar → jogar; o mini-APK leva as bibliotecas de todas as edições preparadas.
4. **GameActivity** (`SDLActivity`, processo `:game`): carrega `libSDL2.so`, `libavutil.so`, `libavcodec.so` e o `.so`
   da edição pelo `nativeLibraryDir` do pacote do módulo (`System.load`). Passa `--data` (pasta da edição),
   `--config filesDir`, `--edition`, `--ms filesDir/ms`; o host lê o `launcher.json` (o mesmo do PC) e o app aplica
   por env/CLI o que o host não lê do JSON (`verbose`, `perf`, `trace_audio`, `link_charts`, `son_of_sun_full`,
   `renderer`, `internal_scale`, `fps`). O diálogo de opções do jogo grava `launcher.json`; ao voltar, o launcher relê.
   "Abrir o launcher"/"Reiniciar o jogo" usam JNI no host (`openLauncherFromGame`/`restartFromGame`).
5. **Toque**: o overlay atual do Metro (PAD simples, `TouchOverlay.java`) é mantido; a opção Android "Controles na
   tela" (`touch_mode`: auto/on/off) mostra/esconde (auto = esconde com gamepad físico). Os gestos/teclado do P3 não
   foram portados.

## Dados e custódia

`filesDir/` = raiz de dados do PC: `launcher.json`, `disc/`, `disc_lba.txt`, `module/`, `gen/`, `build/`, `ms/`,
`logs/` (ce_kr na raiz; `bs_kr` em `editions/bs_kr/`), `kit/`, `signing/`, `module_state.json`. Tudo é local; o app
não tem permissão de INTERNET. `psp-files/` nunca é tocado pelo Android.

## O que ficou fora (nível mínimo desta entrega)

- **Pacote de texturas IA** (`tex_pack`, `tex_model`, `texpack_auto`, botões de criar/ampliar/remover) e rotas de
  dump: não portados; a aba Texturas mostra só o filtro 4x (`tex_filter`).
- **Verificador/instalador de atualização do app** (`AppUpdate`) e atualizações PBOOT: o Metro não tem updates de
  edição (só `ce_kr`/`bs_kr` completos); o app não tem INTERNET.
- **CHD**: o leitor PC usa libchdr; o kit Android não o tem. Aceita ISO, CSO e ZSO (o mesmo que o P3 aceita); CHD é
  recusado com mensagem. A UI diz ISO/CSO/ZSO.
- **Toque por gestos/teclado do P3** e os diálogos nativos desenhados pelo host do P3: não portados; o overlay do
  Metro continua o PAD.
- Opções PC só de janela (`scale`, `fullscreen`) não aparecem (Android é sempre tela cheia); `tex_pack`/`tex_model`/
  `texpack_auto` e a ação "abrir pasta de dados" ficam fora. `open_data` foi trocado por "Exportar logs" (perf/renderer
  é o que o jogador consegue compartilhar). `edition`, `language`, `theme`, `renderer`, `internal_scale`, `fps`,
  `high_fps`, `tex_filter`, `buttons`, `confirm`, `speed`, `fever`, `score`, `unlock_all`, `key_match`, `green_notes`,
  `link_charts`, `son_of_sun_full`, `audio_buf`, `audio_offset`, `verbose`, `perf` e `trace_audio` estão na UI.

## Testes

```bash
python3 -m unittest discover -s launcher/tests -v     # inclui test_android_edition e test_android_config
python3 scripts/release_guard.py <apk>                # o APK debug/release deve sair "clean"
# CMake host: alvo metro_prxreloc + teste tools/test_prxreloc.py (mesma semântica do metro_prxreloc.py do PC)
```

Strings: os textos vêm de `launcher/locales/*.json` (copiados pelo Gradle) e de `android/app/src/main/assets/android-locales/`
(5 idiomas, mesmas chaves, teste estático). Onde o PC falava de CHD/computador, o texto Android sobrescreve a chave.
O teste `test_android_config.py` compara defaults/choices/cores do tema com `metro_config.py`/`metro_theme.py`.

## Verificação nesta rodada

O kit arm64 e o APK debug foram gerados/rodados conforme `DEVOLUTIVA.md` (worktree `round-60-android`). O kit
x86_64 e o APK debug x86_64 foram instalados no emulador; o fluxo SAF, preparo, instalação do módulo e jogo foi
validado nesse emulador. **Sem aparelho arm64 conectado**: o mesmo fluxo ainda falta em hardware.
