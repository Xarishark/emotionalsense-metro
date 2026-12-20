# Android (arm64 e x86_64): arquitetura do port do Metro

Documento técnico do app Android do EmotionalSense-Metro (v0.1.0), portado da **mecânica** do EmotionalSense-P3.
O visual é o do launcher PC do Metro (ver `android/README.md`).

## Decisão de visual (2026-12-16)

O launcher Android reproduz `launcher/metro_theme.py` + `launcher/metro_gui.py`, não o `StageBackgroundView`/cores do P3:

| Elemento | Android |
|---|---|
| Fundo, cabeçalho, faixa de seleção | `android/app/src/main/assets/theme/{light,dark}-{bg,header,band}.png`, gerados por `launcher/assets/build_assets.py` e copiados |
| Cores | `MetroTheme.kt` (mesmos números de `LIGHT`/`DARK`; `test_android_config.py` compara) |
| Tipografia | `third_party/lato/Lato-Bold.ttf` + `third_party/noto/NotoSansCJK{jp,kr}-Regular-sub.otf`, copiados para `assets/fonts/` pelo Gradle (`stageMetroAssets`) |
| Telas | SETUP, LOADING, PLAY, OPTIONS em **Jetpack Compose** (`MetroComposeUi.kt`) mantendo as cores de `MetroTheme.kt`, com troca rápida de edição CE ↔ BS em 1 toque |
| Tema | `theme` de `launcher.json` (`system`/`light`/`dark`); `system` lê `Configuration.UI_MODE_NIGHT_MASK`; troca por toque no cabeçalho, opção, Tab ou Y |
| Textos | `launcher/locales/*.json` (copiados pelo Gradle) + `android-locales/*.json` próprios; pt-BR/en/es/ja/ko |
| Ícone do app | adaptativo simples em `res/mipmap-anydpi-v26/` (dourado + rubi), sem arte de jogo |

Desde a Rodada 68, o launcher usa Jetpack Compose nativo em edge-to-edge (`enableEdgeToEdge` para Android 16 +
`OnBackPressedCallback`, retrato e paisagem com insets); a `GameActivity` roda em `sensorLandscape` fullscreen e
exibe, apenas na tela título, botões flutuantes no topo-centro para abrir as opções in-game (`nativeOnTitle` /
`nativeOpenOptions`) e trocar rapidamente entre CE e BS com fade para preto.

## Componentes

| Arquivo | Papel |
|---|---|
| `LauncherActivity.kt`, `MetroComposeUi.kt` | estado, SAF, jobs, ações, entrada e UI Jetpack Compose (inclui seletor rápido CE ↔ BS) |
| `MetroConfig.kt` | defaults/choices/`launcher.json` (porta de `metro_config.py`) |
| `MetroTheme.kt`, `MetroAssets.kt` | temas e assets/fontes |
| `Edition.kt` | `ce_kr`/`bs_kr` (porta de `metro_edition.py`; teste compara) |
| `IsoExtractor.kt` | ISO9660 + CSO/ZSO no aparelho, extração, `disc_lba.txt`, SFO |
| `RecompPipeline.kt` | kit → extrair → pspdecrypt → reloc → allegrexrecomp → clang/lld → `.so` |
| `ModuleState.kt`, `GameModulePackager.kt` | estado por edição, mini-APK assinado, instalação W^X |
| `PrepareJob.kt`, `PrepareService.kt` | trabalho em thread única + foreground service/wake lock + notificação |
| `GameActivity.kt`, `TouchControlsOverlay.kt` | SDLActivity carrega o `.so` do módulo; overlay adaptativo/clássico com analógico 360° e háptica; opções e JNI |
| `LogShareProvider.kt` | compartilha `perf.log`/`renderer.log` de ce e bs (read-only, por nome) |
| `Txt.kt` | `App` e textos por idioma dos JSONs |

## Kit (`scripts/android_build_deps.sh`)

- ABIs `arm64-v8a` e `x86_64` no release (um APK para cada), API 26, NDK 27.2.12479018.
- SDL2 2.30.11 (Java do SDL já está versionado em `android/app/src/main/java/org/libsdl/app/`, idêntico ao 2.30.11),
  FFmpeg 7.1 LGPL compartilhado (atrac3/atrac3p/h264), OpenSSL 3.4.0 só estático para o pspdecrypt, pspdecrypt no
  revision fixo (GPL-3.0, processo separado), Termux clang 21/lld 21 + libLLVM/libc++/libiconv/libz/libzstd/libxml2
  com SONAMEs renomeados, sysroot mínimo do NDK, `libclang_rt.builtins-<arch>-android.a` (aarch64 ou x86_64).
- `libpsprecomp.a`, `allegrexrecomp` standalone, `metro_prxreloc` (C, do P3, mesma semântica do
  `launcher/metro_prxreloc.py`; o Python continua no PC) e os objetos do host: os que incluem `game/edition.h` são
  compilados por edição em `objs/<key>/`, os outros uma vez em `objs/`.
- `kit_manifest.json` (formato 3) lista, por edição, `wrap` (`psp_func_<hex>` de `METRO_FN_*`) e `host_objs`.
  O `build.gradle.kts` acrescenta `kit_version` no tar e usa o stamp para invalidar o kit no aparelho.

## Preparo e W^X

`RecompPipeline` mantém os nomes do launcher PC: `module/eboot.raw.elf`, `module/eboot.elf`, `gen/metro_*.c`,
`build/libemotionalsense_metro_game.so`, `gen/.recomp_stamp` (muda com recompilador, ELF e externs), `prepared.json`.
O EBOOT decifrado é conferido contra o SHA-256 da edição. O `.so` fica no build da edição e é empacotado no mini-APK
como `lib/<abi>/libemotionalsense_metro_game.so` (ce_kr) ou `..._bs_kr.so` (bs_kr); a assinatura é v2, chave RSA 2048
local (`filesDir/signing/module_key.pk8` + cert DER). O `PackageInstaller` pede a confirmação do sistema; o app pede
"instalar apps desconhecidos". `module_state.json` guarda `preparedKitStamp`/`preparedSoSha256`/`preparedVersionCode` e
os `installed*`; `ReadinessState` é o mesmo do P3.

## Opções

O único armazenamento é `filesDir/launcher.json` (mais `metro_prefs` só para `touch_mode`). O host lê o JSON; o
`GameActivity` passa por CLI `--renderer`/`--internal-scale`/`--fps` (`--internal-scale` sempre; `0` = automática, até 2x) e por env
`EMOTIONALSENSE_METRO_LOG/PERF/TRACE_AUDIO/LINK_CHARTS`, além de `--data`, `--config`, `--edition`
e `--ms`. O jogo escreve o mesmo `launcher.json` pelo diálogo de opções; o launcher relê ao voltar.

A UI expõe: `renderer`, `internal_scale` (automática, até 2x, ou 1..8; host limita a 4 no Android), `high_fps`, `tex_filter`,
`buttons`, `confirm`, `touch_mode` (Android), `speed`, `fever` (só em ce_kr; no BS fica oculto e sempre `original`),
`score`, `judgment`, `unlock_all`, `key_match`, `green_notes` (só em bs_kr), `link_charts`, `audio_buf`,
`audio_offset`, `edition` (com duas edições preparadas), `language`, `theme`, `verbose`, `perf`, `trace_audio` e
"Exportar logs". Fora: `scale`, `fullscreen`, pacote de texturas IA (`tex_pack`/`tex_model`/`texpack_auto` e ações),
e a ação "abrir pasta de dados". Os padrões são os mesmos do PC (`MetroConfig.kt` espelha `metro_config.py`; desde a
Rodada 66 `fever`/`score` = `respect`, `key_match` = `strict`, `green_notes` = `normal`).

## Host

`game/host.c` ganhou, só no Android, `metro_android_leave` (JNI `openLauncherFromGame`/`restartFromGame`) para os
códigos 75/76 do diálogo de opções, como o P3. `GameActivity` define os dois métodos; `restartFromGame` faz relay
pela `LauncherActivity` (`EXTRA_RELAUNCH_EDITION`, atraso de 350 ms) para o processo `:game` encerrar antes de abrir a
nova instância. O `EMOTIONALSENSE_LAUNCHER_BACK=1` faz o diálogo oferecer essas linhas. Em `game/hle_djmax.c`,
`hle_SasSetVolume` normaliza volumes negativos de pan da Pentavision (evita cancelamento de fase no alto-falante mono).

## Limites conhecidos

- Sem CHD (libchdr não está no kit Android), sem pacote IA, sem update do app, sem gestos/teclado de toque do P3.
- O overlay do jogo (`TouchControlsOverlay.kt`, desde a Rodada 69) adapta-se por cena e padrão (`2B`/`4B`/`4B FX`/`5B`/`6B`/`6B FX` em leque aberto C3-A, `FX` e `FEVER` curvos no leque direito, analógico 360° flutuante à esquerda, tema branco/dourado no CE e preto/rubi no BS, glifos dinâmicos e feedback tátil), com opção `Clássico` e `touch_mode` (`auto`/`on`/`off`).
- O launcher desenha em Canvas: não usa widgets Android (acessibilidade de leitor de tela limitada); o foco é o visual
  do PC.
- Não medido em aparelho nesta rodada; `adb devices` estava vazio. O caminho completo preparo/instalação/jogo no
  aparelho precisa de uma rodada com telefone arm64.
