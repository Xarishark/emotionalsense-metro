#!/usr/bin/env python3
"""Step 3: function signature matching across Metro discs and P3 KR 1.00.

Pairs measured:
  ce_kr -> bs_kr
  bs_kr -> bs_jp
  p3_kr100 -> ce_kr, bs_kr, bs_jp
Also maps P3 host addresses (collected read-only from P3_REPO/game/*.c and game/CMakeLists.txt)
from p3_kr100 into each Metro disc.
"""
from __future__ import annotations

import bisect
import collections
import difflib
import hashlib
import json
import re
import struct
import sys
from common import DISCS, OUT, P3_REPO
import sig

P3_HOST_FILES = (
    "host", "hle_djmax", "guest_patches", "speed", "score", "buttons",
    "exit_dialog", "speed_glyphs", "hfps", "crash", "exit_text",
)
LIT = re.compile(r"(?<![\w.])0[xX]([0-9A-Fa-f]{2,8})[uU]?(?![\w.])")
NOT_ADDR = {
    0x10000: "size returned by sceMpegQueryMemSize",
    0xFFFF: "mask",
    0x2000: "pad mask (circle)",
    0x4000: "pad mask (cross)",
    0x4C0DA: "DATA.TPA magic",
}


def strip_comments(s: str) -> str:
    out, i, n = [], 0, len(s)
    while i < n:
        if s.startswith("/*", i):
            j = s.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("".join(c if c == "\n" else " " for c in s[i:j]))
            i = j
        elif s.startswith("//", i):
            j = s.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif s[i] == '"':
            j = i + 1
            while j < n and s[j] != '"':
                j += 2 if s[j] == "\\" else 1
            out.append('"' + " " * (j - i - 1) + '"')
            i = j + 1
        else:
            out.append(s[i])
            i += 1
    return "".join(out)


def collect_p3_hostaddrs(text_end: int, data_end: int = 0x140000) -> list[dict]:
    """Read the canonical KR 1.00 edition table from P3_REPO/game/editions/kr100.h."""
    res = []
    hdr = P3_REPO / "game/editions/kr100.h"
    if not hdr.exists():
        return res
    for ln, raw in enumerate(hdr.read_text().splitlines(), 1):
        m = re.match(r"^\s*#define\s+(ES_FN_\w+)\s+([0-9A-Fa-f]{8})\b", raw)
        if m:
            res.append({"name": m.group(1), "addr": int(m.group(2), 16), "kind": "wrap",
                        "where": f"kr100.h:{ln}", "ctx": raw.strip()[:110]})
            continue
        m = re.match(r"^\s*#define\s+(ES_(?:CALL|RA)_\w+)\s+0x([0-9A-Fa-f]+)u?\b", raw)
        if m:
            res.append({"name": m.group(1), "addr": int(m.group(2), 16), "kind": "text",
                        "where": f"kr100.h:{ln}", "ctx": raw.strip()[:110]})
            continue
        m = re.match(r"^\s*#define\s+(ES_(?!O_|UI_|PATH_|NATIVE_|EDITION_|GLYPH_)\w+)\s+0x([0-9A-Fa-f]+)u?\b", raw)
        if m:
            v = int(m.group(2), 16)
            if v < 0x08000000:
                kind = "text" if v < text_end else "data"
                res.append({"name": m.group(1), "addr": v, "kind": kind,
                            "where": f"kr100.h:{ln}", "ctx": raw.strip()[:110]})
    # Also include the anti-copy timing check function from P3 docs/anti-copy.md (0x14868)
    res.append({"name": "P3_ANTICOPY_CHECK", "addr": 0x14868, "kind": "text",
                "where": "docs/anti-copy.md", "ctx": "anti-copy timing check"})
    return res


def h(words: list[int]) -> bytes:
    return hashlib.sha1(struct.pack("<%dI" % len(words), *words)).digest()[:10]


class Ed:
    def __init__(self, ed: str):
        self.ed = ed
        self.img = sig.Image(ed)
        self.an = []
        for i in range(len(self.img.starts)):
            w = self.img.func_words(i)
            self.an.append(sig.analyse(w, self.img.starts[i]))
        self.strict = [h(a[0]) for a in self.an]
        self.index: dict[bytes, list[int]] = collections.defaultdict(list)
        for i, k in enumerate(self.strict):
            self.index[k].append(i)
        self.ctx = []
        for i in range(len(self.img.starts)):
            c = []
            for w in self.img.func_words(i):
                if w >> 26 == 3:
                    tgt = ((w & 0x3FFFFFF) << 2) | (self.img.base & 0xF0000000)
                    j = self.img.fn_of.get(tgt)
                    c.append(self.strict[j] if j is not None else b"?")
            self.ctx.append(tuple(c))
        self.sh = None
        self.inv: dict[int, set[int]] = collections.defaultdict(set)

    def shingles(self):
        if self.sh is None:
            self.sh = []
            self.inv = collections.defaultdict(set)
            for i, a in enumerate(self.an):
                l = a[1]
                s = {hash(tuple(l[k:k + 3])) for k in range(max(1, len(l) - 2))}
                self.sh.append(s)
                for x in s:
                    self.inv[x].add(i)
        return self.sh


def match_funcs(src: Ed, tgt: Ed) -> dict[int, tuple[str, int | None, float]]:
    res: dict[int, tuple[str, int | None, float]] = {}
    uniq_anchor = []
    for i in range(len(src.strict)):
        c = tgt.index.get(src.strict[i], [])
        if len(c) == 1:
            res[i] = ("unique", c[0], 1.0)
            uniq_anchor.append((i, c[0]))
    anchors_k = [a for a, _ in uniq_anchor]
    for i in range(len(src.strict)):
        if i in res:
            continue
        c = tgt.index.get(src.strict[i], [])
        if c:
            c2 = [j for j in c if tgt.ctx[j] == src.ctx[i]]
            if len(c2) == 1:
                res[i] = ("context", c2[0], 1.0)
                continue
            c = c2 or c
            p = bisect.bisect_right(anchors_k, i) - 1
            if p >= 0:
                after = [j for j in c if j > uniq_anchor[p][1]]
                if after:
                    first = min(after)
                    q = p + 1
                    if q >= len(uniq_anchor) or first < uniq_anchor[q][1]:
                        res[i] = ("order", first, float(len(c)))
                        continue
            res[i] = ("ambiguous", None, float(len(c)))
            continue
        if len(src.an[i][1]) < 8:
            res[i] = ("none", None, 0.0)
            continue
        tgt.shingles()
        a = {hash(tuple(src.an[i][1][k:k + 3])) for k in range(max(1, len(src.an[i][1]) - 2))}
        cnt = collections.Counter()
        for x in a:
            for j in tgt.inv.get(x, ()):
                cnt[j] += 1
        best = []
        for j, n in cnt.most_common(8):
            best.append((n / (len(a) + len(tgt.sh[j]) - n), j))
        best.sort(reverse=True)
        if best and best[0][0] >= 0.80 and (len(best) == 1 or best[0][0] - best[1][0] >= 0.05):
            res[i] = ("similar", best[0][1], round(best[0][0], 3))
        else:
            res[i] = ("none", None, round(best[0][0], 3) if best else 0.0)

    good = sorted((i, v[1]) for i, v in res.items() if v[0] in ("unique", "context"))
    gk = [g[0] for g in good]
    claimed = {v[1] for v in res.values() if v[1] is not None}
    tgt.shingles()
    for i in range(len(src.strict)):
        if res[i][0] not in ("none", "ambiguous"):
            continue
        p = bisect.bisect_right(gk, i) - 1
        lo = good[p][1] + 1 if p >= 0 else 0
        hi = good[p + 1][1] if p + 1 < len(good) else len(tgt.strict)
        cands = [j for j in range(lo, hi) if j not in claimed]
        if not cands or len(cands) > 6:
            continue
        a = {hash(tuple(src.an[i][1][k:k + 3])) for k in range(max(1, len(src.an[i][1]) - 2))}
        sc = sorted(((len(a & tgt.sh[j]) / max(1, len(a | tgt.sh[j])), j) for j in cands), reverse=True)
        if len(cands) == 1 and sc[0][0] >= 0.3 or (sc[0][0] >= 0.5 and (len(sc) == 1 or sc[0][0] - sc[1][0] >= 0.1)):
            res[i] = ("bracket", sc[0][1], round(sc[0][0], 3))

    byctx: dict[tuple, list[int]] = collections.defaultdict(list)
    for j, c in enumerate(tgt.ctx):
        if len(c) >= 2:
            byctx[c].append(j)
    for i in range(len(src.strict)):
        if res[i][0] in ("none", "ambiguous") and len(src.ctx[i]) >= 2 and b"?" not in src.ctx[i]:
            c = [j for j in byctx.get(src.ctx[i], []) if j not in claimed]
            if len(c) == 1:
                res[i] = ("callees", c[0], 1.0)
    return res


_aln: dict = {}


def align(src: Ed, tgt: Ed, i: int, j: int) -> dict[int, int]:
    key = (src.ed, tgt.ed, i, j)
    if key in _aln:
        return _aln[key]
    a, b = src.an[i][1], tgt.an[j][1]
    if a == b:
        m = {k: k for k in range(len(a))}
    else:
        m = {}
        sm = difflib.SequenceMatcher(None, a, b, autojunk=False)
        for x, y, n in sm.get_matching_blocks():
            for d in range(n):
                m[x + d] = y + d
    _aln[key] = m
    return m


def map_text(src: Ed, tgt: Ed, fm, addr: int):
    i = src.img.func_containing(addr)
    if i < 0:
        return ("none", None, "not in a function")
    st, j, sc = fm[i]
    if j is None:
        return (st, None, sc)
    k = (addr - src.img.starts[i]) // 4
    m = align(src, tgt, i, j)
    if k not in m:
        return ("none", None, "instruction not aligned")
    ta = tgt.img.starts[j] + 4 * m[k]
    return (st, ta, sc)


def map_data(src: Ed, tgt: Ed, fm, addr: int):
    votes = collections.Counter()
    nref = 0
    for i, a in enumerate(src.an):
        for k, v in a[2]:
            if v != addr:
                continue
            nref += 1
            st, j, sc = fm[i]
            if j is None:
                continue
            m = align(src, tgt, i, j)
            if k in m:
                for k2, v2 in tgt.an[j][2]:
                    if k2 == m[k]:
                        votes[v2] += 1
    if nref == 0:
        return ("noref", None, "no direct ref")
    if not votes:
        return ("none", None, f"{nref} refs, none mapped")
    top, n = votes.most_common(1)[0]
    if len(votes) == 1 or n >= 0.9 * sum(votes.values()):
        return ("unique", top, f"{n}/{nref} refs")
    return ("conflict", top, f"{dict((hex(a), c) for a, c in votes.most_common(3))} of {nref}")


def summarize(fm: dict, n_src: int, n_tgt: int) -> dict:
    cnt = collections.Counter(v[0] for v in fm.values())
    matched = sum(v for k, v in cnt.items() if k not in ("none", "ambiguous"))
    return {
        "n_src": n_src,
        "n_tgt": n_tgt,
        "counts": dict(cnt),
        "matched": matched,
        "matched_pct": round(100.0 * matched / max(1, n_src), 1),
        "unique_pct": round(100.0 * cnt.get("unique", 0) / max(1, n_src), 1),
        "ambiguous_pct": round(100.0 * cnt.get("ambiguous", 0) / max(1, n_src), 1),
        "none_pct": round(100.0 * cnt.get("none", 0) / max(1, n_src), 1),
    }


def main() -> None:
    eds = {name: Ed(name) for name in list(DISCS) + ["p3_kr100"]}
    pairs = [
        ("ce_kr", "bs_kr"),
        ("bs_kr", "bs_jp"),
        ("ce_kr", "p3_kr100"),
        ("bs_kr", "p3_kr100"),
        ("bs_jp", "p3_kr100"),
        ("p3_kr100", "ce_kr"),
        ("p3_kr100", "bs_kr"),
        ("p3_kr100", "bs_jp"),
    ]
    out: dict = {"pairs": {}, "p3_hostaddrs": {}}
    fms = {}
    for s, t in pairs:
        fm = match_funcs(eds[s], eds[t])
        fms[(s, t)] = fm
        sm = summarize(fm, len(eds[s].strict), len(eds[t].strict))
        out["pairs"][f"{s}->{t}"] = sm
        print(f"{s:8} -> {t:8}: matched={sm['matched']}/{sm['n_src']} ({sm['matched_pct']}%) "
              f"unique={sm['counts'].get('unique', 0)} ({sm['unique_pct']}%) "
              f"ambig={sm['counts'].get('ambiguous', 0)} none={sm['counts'].get('none', 0)} {sm['counts']}",
              flush=True)

    # Map P3 host addresses (from P3 KR 1.00) into each Metro disc
    p3 = eds["p3_kr100"]
    addrs = collect_p3_hostaddrs(p3.img.text_size, 0x140000)
    out["p3_hostaddrs"]["rows"] = [
        {"name": a["name"], "addr": hex(a["addr"]), "kind": a["kind"], "where": a["where"], "ctx": a["ctx"]}
        for a in addrs
    ]
    for tgt_name in DISCS:
        fm = fms[("p3_kr100", tgt_name)]
        mapped_rows = []
        for a in addrs:
            r = (map_text(p3, eds[tgt_name], fm, a["addr"])
                 if a["kind"] in ("wrap", "text")
                 else map_data(p3, eds[tgt_name], fm, a["addr"]))
            mapped_rows.append({
                "name": a["name"],
                "p3_addr": hex(a["addr"]),
                "kind": a["kind"],
                "status": r[0],
                "target": hex(r[1]) if r[1] is not None else None,
                "detail": str(r[2]),
            })
        ok = sum(1 for r in mapped_rows if r["target"] is not None)
        out["p3_hostaddrs"][tgt_name] = {"mapped": ok, "total": len(mapped_rows), "rows": mapped_rows}
        print(f"P3 hostaddrs -> {tgt_name}: {ok}/{len(mapped_rows)} mapped", flush=True)

    (OUT / "match.json").write_text(json.dumps(out, indent=2))
    print("Wrote", OUT / "match.json")


if __name__ == "__main__":
    main()
