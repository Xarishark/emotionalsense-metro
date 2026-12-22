# Third-party notices

EmotionalSense-Metro (this repository, including the launcher and the
`psprecomp` runtime) is MIT licensed (`LICENSE`). The launcher package carries
the following third-party software. The game, its data and anything derived
from them are **not** part of any release.

| Component | Where | Licence | Source / notes |
|---|---|---|---|
| **psprecomp** | git submodule; runtime and sources in the kit | MIT (`licenses/psprecomp-LICENSE.txt`) | https://github.com/burnermanx/psprecomp (fork of https://github.com/sp00nznet/psprecomp) |
| **pspdecrypt** | `kit/bin/pspdecrypt` (separate program, run by `subprocess`, never linked) | **GPL-3.0** | https://github.com/John-K/pspdecrypt at revision `c156627db7634d395c380c0a9589130f603307fc`; the source archive of that revision is attached to every release; see `licenses/pspdecrypt-SOURCE-OFFER.txt` |
| **libchdr** | `kit/bin/libchdr.so` or `chdr.dll`, loaded by the launcher with `ctypes` to read CHD disc images | BSD-3-Clause (`licenses/libchdr-LICENSE.txt`) | https://github.com/rtissera/libchdr at revision `47d794151b2b64f6aba60304e6480f4f5a2bc24b`, built by `release.yml`. It carries, compiled in: LZMA SDK 26.02 (public domain), miniz 3.1.2 (MIT), zstd 1.5.7 (BSD-3-Clause, dual GPL-2.0, used under BSD), dr_flac (public domain or MIT-0); their texts are in `licenses/libchdr-deps-LICENSES.txt`. No licence asks for the source to be attached |
| SDL2 | shared library beside the game | zlib (`licenses/SDL2-zlib.txt`) | https://libsdl.org |
| FFmpeg (libavcodec, libavutil, libswresample on PC; libavcodec, libavutil on Android) | shared libraries beside the game and in the Android APK | **LGPL-2.1-or-later** (build without `--enable-gpl`; `licenses/FFmpeg-LGPL-2.1.txt`) | PC: BtbN/FFmpeg-Builds `lgpl-shared`, FFmpeg n8.1.3-1018-g945159fc5b, mirrored in this repository's `deps-ffmpeg-n8.1.3-1018-g945159fc5b` pre-release (source: https://github.com/FFmpeg/FFmpeg, commit 945159fc5b). Android: FFmpeg 7.1 built by `scripts/android_build_deps.sh` (https://ffmpeg.org/releases/ffmpeg-7.1.tar.xz). Dynamically linked: replace the shared libraries in the game folder to use another build |
| zig 0.17.1 (Linux kit) | `kit/compiler/` | MIT; contains LLVM/clang/lld (Apache-2.0 with LLVM exceptions) and libc sources (glibc LGPL-2.1, musl MIT, mingw-w64) | https://ziglang.org |
| llvm-mingw (Windows kit) | `kit/compiler/` | Apache-2.0 with LLVM exceptions; mingw-w64 (ZPL-2.1, public domain, BSD parts), winpthreads (MIT) | https://github.com/mstorsjo/llvm-mingw |
| Python 3.13 and Tcl/Tk | launcher runtime | PSF-2.0; Tcl/Tk BSD-style | https://python.org, https://tcl.tk |
| PyInstaller (bootloader) | launcher executable | GPL-2.0 **with the bootloader exception** (the produced executable is not GPL) | https://pyinstaller.org |
| Pillow | launcher | MIT-CMU (HPND) | https://python-pillow.org |
| certifi (Mozilla's CA certificates) | Windows launcher, to verify HTTPS downloads | MPL-2.0 (`licenses/certifi-MPL-2.0.txt`) | https://github.com/certifi/python-certifi |
| stb_truetype | compiled into the game | MIT or public domain (Sean Barrett) | https://github.com/nothings/stb; `third_party/stb/SOURCE.txt` |
| Lato Light and Bold | compiled into the game (tribute text) | SIL OFL 1.1 | https://www.latofonts.com/; `third_party/lato/OFL.txt` |
| Noto Sans and Noto Sans CJK (subsets) | compiled into the game (dialog text and `sceLibFont`) and used by the launcher | SIL OFL 1.1 | https://github.com/notofonts; `third_party/noto/OFL-*.txt` |
| Real-ESRGAN: `realesrgan-ncnn-vulkan` and the model `realesr-animevideov3` (release `v0.2.5.0`) | PC: **not shipped**, downloaded on demand by the launcher into `<data>/tools` (pinned URL and sha256) to build the optional AI texture pack | **BSD-3-Clause** (c) Xintao Wang, https://github.com/xinntao/Real-ESRGAN/blob/master/LICENSE, full text in `licenses/Real-ESRGAN-LICENSE.txt` (the ncnn-Vulkan port: MIT, https://github.com/xinntao/Real-ESRGAN-ncnn-vulkan) | https://github.com/xinntao/Real-ESRGAN . The textures it produces are made on the player's device from the player's own disc and are never distributed |
| ONNX Runtime 1.32.0 (CPU, CUDA) / onnxruntime-directml 1.24.4 | **not shipped**: the PyPI wheel is downloaded on demand into `<data>/tools/ort` (pinned URL and sha256) for the same purpose | MIT (Microsoft) | https://github.com/microsoft/onnxruntime |
| 4xTextureDAT2_otf (`4xTextureDAT2_otf_fp32_opset17.onnx`) | **not shipped**: downloaded on demand from its author's release into `<data>/tools/models` (pinned URL and sha256); used unmodified | **CC BY 4.0** (c) Philip Hofmann (Phhofm), https://creativecommons.org/licenses/by/4.0/ | https://github.com/Phhofm/models/releases/tag/4xTextureDAT2_otf . The textures it produces are made on the player's machine from the player's own disc and are never distributed |
| Vulkan loader | **not shipped**: the system's `libvulkan` is used | Apache-2.0 | provided by the graphics driver |
| **OpenSSL 3.4.0** (libcrypto.a) | Android kit: statically linked into `libpspdecrypt.so` (the GPL-3.0 decryptor) | Apache-2.0 (`licenses/OpenSSL-LICENSE.txt`) | https://openssl.org ; source pinned by `scripts/android_build_deps.sh` |
| **Termux clang/lld and runtime packages** (clang 21, lld 21, libllvm, libc++, libffi, libiconv, liblzma, libxml2, zlib, zstd) | Android kit inside the APK (`libclang21.so`, `liblld.so`, ...) | Apache-2.0 with LLVM exceptions (`licenses/LLVM-LICENSE.txt`, `licenses/Apache-2.0.txt`) and the licences of the individual packages (`licenses/termux-kit-LICENSES.txt`) | https://packages.termux.dev/apt/termux-main ; versions pinned by `scripts/android_build_deps.sh` |
| **apksig 9.1.1** | Android app dependency, signs the module mini-APK on the device | Apache-2.0 (`licenses/Apache-2.0.txt`) | https://developer.android.com |
| **AndroidX Activity Compose and Jetpack Compose (BOM 2025.05.00)** | Android launcher UI | Apache-2.0 (`licenses/Apache-2.0.txt`) | https://developer.android.com/jetpack/compose |

## Fonts in the game

The game embeds the open Lato and Noto fonts as C arrays at build time
(`game/CMakeLists.txt`), for the tribute text, the `sceLibFont` stand-in and
the host's dialogs. The fonts are subset to the characters the project's own
text needs; the OFL permits this and the subsets keep the reserved font name
rules (they are not sold on their own). Translations for Spanish, Japanese,
Korean and Portuguese were written with an AI assistant and may need native
review. No game art is used.
