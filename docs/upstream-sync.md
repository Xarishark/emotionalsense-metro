# Syncing `psprecomp` with the original (sp00nznet)

`psprecomp/` is a fork (`burnermanx/psprecomp`). The original, `sp00nznet/psprecomp`, is the `upstream` remote.
Both game projects (this one and the P3) use the same fork, so a sync is checked in both before anything is pushed.

Procedure (merge, never rebase, never force push):

1. In `psprecomp/`: `git fetch upstream && git merge upstream/main` on the fork's `main`. Resolve each conflict keeping
   what the games depend on and adopting what upstream added; record each choice in the round report.
2. Build and run the toolkit's `ctest` (`-DPSPRECOMP_SDL2=ON -DPSPRECOMP_REAL_THREADS=ON`). Compare the failing set with
   the previous commit's: the thread/`hle` tests fail on both and are not caused by a sync.
3. Regenerate the C with the merged `allegrexrecomp` (the emitter changes the generated code) and build both games with
   it; the old generated C only proves the runtime.
4. Metro: `unittest`, `ctest`, `scripts/check_scripts.sh` (every route's vblanks must match the last round).
   P3: its `ctest` and `scripts/check_scripts.sh`, on a data copy (disc/module linked, `ms` copied).
5. Publish in order, checking each exit code: fork `main`, Metro `main` (fast forward), P3 branch and PR (never merge it).

Differences kept from the fork on purpose (see the merge commit): host-clock timestamps in `sceCtrlReadBufferPositive`,
64 MB RAM, `sceIoGetstat` with overlay and LBA, `umd0:` raw device, the `lui`+`addiu` entry scan (skipped only for a PRX
relocated by `--base`), `EMOTIONALSENSE_FN_RANGE`.
