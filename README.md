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
