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

Sources, commits and hashes: `third_party/*/SOURCE.txt`.
