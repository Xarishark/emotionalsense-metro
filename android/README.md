# EmotionalSense-Metro — Android (test harness)

Status: **primeiro estágio do port**, para rodar o jogo no aparelho e medir. O app é um
harness mínimo (`GameActivity` sobre o `SDLActivity`); ainda **não** tem launcher/SAF,
preparação do ISO no aparelho, compilador on-device nem atualização.
O jogo em si é o mesmo código de `game/` e `psprecomp/` (as correções do `AUDIT.md`);
só o ponto de entrada Android e o empacotamento são novos.

## O que já funciona

- `game/host.c` inclui `SDL_main.h` no Android (`SDL_main` exportado pela biblioteca).
- `game/CMakeLists.txt` já compila `libemotionalsense_metro_game.so` como `SHARED` no
  Android; o build abaixo gera uma biblioteca por edição (`ce_kr`, `bs_kr`).
- `android/` empacota `libSDL2.so`, `libavutil.so`, `libavcodec.so` e as duas bibliotecas
  do jogo num APK de teste (`com.burnermanx.emotionalsense.metro`).
- `android/app/src/main/java/org/libsdl/app/` é o `SDLActivity` do SDL2 2.30.11 (licença zlib),
  copiado do estágio do P3; o restante do app é só o `GameActivity` deste port.
- `GameActivity` aceita extras de `adb` para escolher edição, dados, renderer, frames,
  rota e opções (`--es edition bs`, `--es frames 3600`, `--es script @...`, `--ez perf true`,
  `--ez autoplay true`, `--es env 'K=V;K=V'`). O data dir é a pasta externa do app;
  `disc/`, `module/`, `ms/`, `launcher.json`, `disc_lba.txt` e `routes/` são empurrados
  por `adb push` (o `disc`/`module` de `r31` são somente leitura; `ms` é cópia).
- **Controles de toque básicos** (`TouchOverlay.java` + JNI `nativeSetTouchState` em
  `game/host.c`): D-pad, △○✕□, L/R, SELECT e START desenhados sobre a tela; cada toque vira
  um bit de botão PSP (`psp_window_set_touch_state`). Liga quando não há rota (`--es script`)
  e pode ser forçado/desligado com `--ez touch true|false`; nas rotas de medição fica
  desligado para não alterar CPU/GPU. É um layout fixo de botões (sem analógico, gestos ou
  pistas deslizantes); o overlay completo do P3 é o próximo refinamento.

## Como foi montado (host Linux)

Dependências Android (SDL2 + FFmpeg LGPL) vieram do estágio já construído do P3
(`~/Projects/Recomp/EmotionalSense/build-android/stage/arm64-v8a`), reutilizado só para
esta primeira medição; o próximo passo do port é um `android_build_deps.sh` próprio do Metro.

```sh
NDK=$HOME/Android/Sdk/ndk/27.2.12479018
DEPS=$HOME/Projects/Recomp/EmotionalSense/build-android/stage/arm64-v8a
WT=$HOME/.cache/metro-study/r36s/wt
# exemplo CE; para BS troque METRO_GEN_DIR/METRO_EDITION e o nome do .so
cmake -S "$WT" -B /tmp/metro-ce -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DPSPRECOMP_BUILD_RECOMPILER=OFF \
  -DSDL2_INCLUDE_DIR="$DEPS/include;$DEPS/include/SDL2" \
  -DSDL2_LIBRARY="$DEPS/jniLibs/arm64-v8a/libSDL2.so" \
  -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384" \
  -DMETRO_GEN_DIR="$HOME/.cache/metro-study/r36s/ld/gen" -DMETRO_EDITION=ce_kr \
  -DFFMPEG_INCLUDE_DIRS="$DEPS/include" \
  -DFFMPEG_LIBRARIES="$DEPS/jniLibs/arm64-v8a/libavcodec.so;$DEPS/jniLibs/arm64-v8a/libavutil.so"
cmake --build /tmp/metro-ce --target emotionalsense-metro -j8
```

O APK lê `build-android/stage/arm64-v8a/jniLibs/arm64-v8a/` (ignorado no git):

```sh
mkdir -p "$WT/build-android/stage/arm64-v8a/jniLibs/arm64-v8a"
cp "$DEPS/jniLibs/arm64-v8a/libSDL2.so" "$DEPS/jniLibs/arm64-v8a/libavcodec.so" \
   "$DEPS/jniLibs/arm64-v8a/libavutil.so" "$WT/build-android/stage/arm64-v8a/jniLibs/arm64-v8a/"
cp /tmp/metro-ce/game/libemotionalsense_metro_game.so \
   "$WT/build-android/stage/arm64-v8a/jniLibs/arm64-v8a/libemotionalsense_metro_game_ce.so"
# idem BS -> libemotionalsense_metro_game_bs.so
cd "$WT/android" && JAVA_HOME=/opt/android-studio/jbr ANDROID_HOME=$HOME/Android/Sdk \
  ./gradlew --offline -PandroidCompileSdk=36 assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

## Rodar

```sh
S=192.168.31.151:41917
D=/sdcard/Android/data/com.burnermanx.emotionalsense.metro/files
adb -s "$S" shell "am start -n com.burnermanx.emotionalsense.metro/.GameActivity \
  --es edition ce --es data '$D' --es renderer vulkan --es internal_scale 1 \
  --es frames 500 --ez perf true --es script '@$D/routes/title_ce.script' --es link_charts off"
```

Para jogar à mão (overlay de toque ligado, sem rota):

```sh
adb -s "$S" shell "am start -n com.burnermanx.emotionalsense.metro/.GameActivity \
  --es edition ce --es data '$D' --es renderer vulkan --es internal_scale 1"
# BS:
adb -s "$S" shell "am start -n com.burnermanx.emotionalsense.metro/.GameActivity \
  --es edition bs --es data '$D/bs' --es renderer vulkan --es internal_scale 1"
```

`perf.log` e `renderer.log` ficam em `$D/logs` (ou `$D/bs/logs`); o `EmotionalSense` do
`logcat` mostra as mesmas linhas. O processo do jogo é o do próprio pacote (sem `:game`).

## Limitações conhecidas / próximos passos

- Sem launcher/SAF: o disco é preparado no PC e empurrado por `adb push` (~4 min por
  edição em Wi-Fi; CE e BS ocupam ~1,5 GB cada no aparelho).
- Sem compilador on-device e sem `GameActivity` de troca de edição: cada execução escolhe
  CE ou BS via `--es edition`; não há `--auto-switch` no Android.
- Controles de toque são básicos (botões PSP fixos); as medições usam rotas
  `EMOTIONALSENSE_METRO_SCRIPT` com o overlay desligado. O overlay do P3 (Kotlin, com
  gestos/analógico) é o próximo refinamento; um gamepad físico já funciona pelo SDL.
- O `internal_scale` é fixado em 1 na medição; a GPU (Adreno 512) fica perto do budget
  de 16,7 ms/frame (ver `PERF.md`, seção Android).
- O `host.c` já limita `MAX_INTERNAL_SCALE` a 4 no Android (como o host do P3) e o `psprecomp`
  compartilhado traz ADPF/prioridade; ainda faltam `es_android_leave`/JNI completo do P3 (não há
  launcher para onde voltar neste harness) e o overlay de toque é básico.
- O overlay do host no Vulkan compõe só a caixa não transparente (scissor; Rodada 52,
  `EMOTIONALSENSE_OVERLAY_FULL=1` restaura a caixa inteira): no Zenfone o overlay do título caiu
  de 1,77/1,81 para **0,22 ms/frame** (CE) e de 1,58 para **0,20** (BS); ver `PERF.md`.
- O host do Metro usa tick de 2 ms (`game/host.c`; `EMOTIONALSENSE_HOST_TICK_US=400` volta ao
  antigo): A/B no aparelho deu −2,5 p.p. de CPU no título, `switches/s` ~1.130 vs ~2.120.
