#!/usr/bin/env python3
"""Step 2: run allegrexrecomp info/cover/funcs/emit on each decrypted+relocated ELF into ~/metro-study/<disc>/,
and check C syntax with clang -fsyntax-only."""
from __future__ import annotations

import json
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from common import DISCS, RECOMP, REPO, ed_dir


def run(ed: str) -> dict | None:
    d = ed_dir(ed)
    elf = d / "eboot.elf"
    if not elf.exists():
        print(ed, "no decrypted executable")
        return None
    w = d / "work"
    w.mkdir(exist_ok=True)
    res: dict = {"disc": ed}
    t0 = time.time()

    r_info = subprocess.run([str(RECOMP), "info", str(elf)], cwd=w, capture_output=True, text=True)
    res["info_rc"] = r_info.returncode
    (d / "recomp_info.txt").write_text(r_info.stdout + r_info.stderr)

    r_cov = subprocess.run([str(RECOMP), "cover", str(elf)], cwd=w, capture_output=True, text=True)
    res["cover_rc"] = r_cov.returncode
    res["cover_lines"] = [l.strip() for l in r_cov.stdout.splitlines() if l.strip()][:25]
    (d / "recomp_cover.txt").write_text(r_cov.stdout + r_cov.stderr)

    r_fn = subprocess.run([str(RECOMP), "funcs", str(elf)], cwd=w, capture_output=True, text=True)
    res["funcs_rc"] = r_fn.returncode
    res["funcs_summary"] = [l.strip() for l in r_fn.stdout.splitlines()[1:10] if l.strip()]
    res["funcs_tail"] = r_fn.stdout.splitlines()[-6:] + r_fn.stderr.splitlines()[-5:]
    (d / "recomp_funcs.txt").write_text(r_fn.stdout + r_fn.stderr)

    g = d / "gen"
    if g.exists():
        shutil.rmtree(g)
    g.mkdir()
    r_em = subprocess.run([str(RECOMP), "emit", str(elf), str(g), "metro"], cwd=w, capture_output=True, text=True)
    res["emit_rc"] = r_em.returncode
    res["emit_stdout"] = r_em.stdout.splitlines()[-15:]
    res["emit_stderr"] = r_em.stderr.splitlines()[-15:]
    (d / "recomp_emit.txt").write_text(r_em.stdout + r_em.stderr)

    cfiles = sorted(g.glob("*.c"))
    res["gen_files"] = len(cfiles)

    inc = ["-I", str(REPO / "psprecomp/include"), "-I", str(g)]

    def chk(f):
        r = subprocess.run(["clang", "-fsyntax-only", "-w", *inc, str(f)], capture_output=True, text=True)
        return (r.returncode, f.name, r.stderr[:300] if r.returncode else "")

    with ThreadPoolExecutor(16) as ex:
        checks = list(ex.map(chk, cfiles))
    res["syntax_ok"] = sum(1 for rc, _, _ in checks if rc == 0)
    res["syntax_fail"] = sum(1 for rc, _, _ in checks if rc != 0)
    if res["syntax_fail"]:
        res["syntax_errors"] = [(n, err) for rc, n, err in checks if rc != 0][:5]

    res["secs"] = round(time.time() - t0, 1)
    (d / "recomp.json").write_text(json.dumps(res, indent=2))
    print(f"{ed}: funcs_rc={res['funcs_rc']} emit_rc={res['emit_rc']} gen_files={res['gen_files']} "
          f"syntax={res['syntax_ok']}/{res['gen_files']} ({res['secs']}s)")
    for l in res["funcs_summary"][:6]:
        print("  ", l)
    return res


if __name__ == "__main__":
    for ed in (sys.argv[1:] or list(DISCS)):
        run(ed)
