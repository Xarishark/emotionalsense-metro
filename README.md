# EmotionalSense-Metro

Static recompilation of **DJMAX Portable Clazziquai Edition** and **DJMAX Portable Black Square** (PSP) to native
code, built on [psprecomp](https://github.com/burnermanx/psprecomp), the same toolkit as EmotionalSense-P3.

Early stage: the toolkit builds; the study of the discs comes first.

Nothing from the games is in this repository or in any package: you build the game from your own disc.

```bash
git submodule update --init --recursive
cmake -B build -G Ninja && cmake --build build
(cd build && ctest)
```

## Third-party code and fonts

- [`stb_truetype.h`](https://github.com/nothings/stb) (Sean Barrett, MIT or public domain), in `third_party/stb/`.
- [Lato](https://www.latofonts.com/) Light and Bold (Lukasz Dziedzic, SIL Open Font License 1.1), in `third_party/lato/` with its
  `OFL.txt`; used only for the Supersonic tribute text (see [docs/tribute.md](docs/tribute.md)).
- [Noto Sans](https://github.com/notofonts/latin-greek-cyrillic) Regular and Bold (The Noto Project Authors) and
  [Noto Sans CJK KR](https://github.com/notofonts/noto-cjk) Regular (Adobe), SIL Open Font License 1.1, as subsets (glyphs
  dropped, nothing redrawn) in `third_party/noto/` with both licences and the source URLs and sha256; they draw the text the game
  asks of `sceLibFont` and the host's dialogs (see [docs/options-dialog.md](docs/options-dialog.md)).

## AI texture models (downloaded on demand, never shipped)

The optional AI texture pack (`--build-texpack`, see [docs/tex-upscale.md](docs/tex-upscale.md)) downloads these from their official
releases, checks their sha256 and keeps them in `<data>/tools/` on your machine: Real-ESRGAN, realesr-animevideov3 and
realesrgan-ncnn-vulkan (BSD-3-Clause, Xintao Wang); ncnn (BSD-3-Clause, Tencent); ONNX Runtime (MIT, Microsoft);
4xTextureDAT2_otf by Philip Hofmann ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/),
<https://github.com/Phhofm/models>).

Sources, commits and hashes: `third_party/*/SOURCE.txt`.
