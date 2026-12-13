#!/usr/bin/env python3
"""R40: parse Pentavision .tpa/.tpk containers (12-byte header, AES-128-ECB table, key read at run time from the
user's decrypted EBOOT, never stored here). Usage: s6_link.py <eboot.elf> <container> [more...]  -> JSON summary on stdout.
Needs the `openssl` CLI. Nothing derived from the game is written to the repo."""
import json, struct, subprocess, sys

KEY_FILE_OFF = 0x11B0F4 + 0x12D3CC - 0x11B080  # CE-KR 1.04 .rodata; address 0x12D3CC read by 0xE073C..0xE0820

def key_from_elf(path, off=KEY_FILE_OFF):
    with open(path, "rb") as f:
        f.seek(off); return f.read(16).hex()

def aes_ecb_dec(key_hex, data):
    n = len(data) & ~15
    out = subprocess.run(["openssl", "enc", "-d", "-aes-128-ecb", "-K", key_hex, "-nopad"], input=data[:n],
                         capture_output=True, check=True).stdout
    return out + data[n:]

def aes_ecb_enc(key_hex, data):
    n = len(data) & ~15  # the game only decrypts whole blocks; a short tail stays in the clear
    out = subprocess.run(["openssl", "enc", "-e", "-aes-128-ecb", "-K", key_hex, "-nopad"], input=data[:n],
                         capture_output=True, check=True).stdout
    return out + data[n:]

def djb(name):
    """Name hash of the containers: djb2 (h*33+c) of the lower-cased path (matches 87 of the CE EBOOT's strings)."""
    h = 5381
    for c in name.lower().encode(): h = (h * 33 + c) & 0xFFFFFFFF
    return h

def parse(path, key):
    with open(path, "rb") as f:
        h = f.read(12)
        magic, flags, count, total = struct.unpack("<HHHxx", h[:8])[0], h[5], struct.unpack_from("<H", h, 6)[0], struct.unpack_from("<I", h, 8)[0]
        enc = h[5] == 1
        tb = f.read(16 * count)
        if enc: tb = aes_ecb_dec(key, tb)
        ents = [dict(zip(("hash", "size", "off", "w3"), struct.unpack_from("<IIII", tb, 16 * i))) for i in range(count)]
    return {"magic": hex(magic), "type": h[4], "enc": enc, "count": count, "total": total, "entries": ents}

def lzo1x(src):
    """Minimal LZO1X decompressor (same algorithm as the game's 0xE8048; follows the kernel's lzo1x_decompress_safe)."""
    out = bytearray(); i = 0
    def ext(i, base):
        while src[i] == 0: base += 255; i += 1
        return i + 1, base + src[i]
    state = 0  # 0 = after a match with no trailing literals; 1..3 = trailing literals; 4 = after a literal run
    if src[0] > 17:
        n = src[0] - 17; out += src[1:1 + n]; i = 1 + n; state = 4 if n >= 4 else n
    while True:
        t = src[i]; i += 1
        if t < 16:
            if state == 0:
                if t == 0: i, t = ext(i, 15)
                n = t + 3; out += src[i:i + n]; i += n
                t = src[i]; i += 1
                if t < 16:  # 3-byte match right after a literal run
                    d = 2049 + (t >> 2) + (src[i] << 2); i += 1
                    for _ in range(3): out.append(out[-d])
                    state = t & 3
                    if state: out += src[i:i + state]; i += state
                    continue
            elif state == 4:  # only reached after the initial long literal run
                d = 2049 + (t >> 2) + (src[i] << 2); i += 1
                for _ in range(3): out.append(out[-d])
                state = t & 3
                if state: out += src[i:i + state]; i += state
                continue
            else:
                d = 1 + (t >> 2) + (src[i] << 2); i += 1
                for _ in range(2): out.append(out[-d])
                state = t & 3
                if state: out += src[i:i + state]; i += state
                continue
        if t >= 64:
            d = 1 + ((t >> 2) & 7) + (src[i] << 3); i += 1; l = (t >> 5) + 1; state = t & 3
        elif t >= 32:
            l = t & 31
            if l == 0: i, l = ext(i, 31)
            l += 2; d = 1 + ((src[i] | (src[i + 1] << 8)) >> 2); state = src[i] & 3; i += 2
        else:
            l = t & 7
            if l == 0: i, l = ext(i, 7)
            l += 2; v = src[i] | (src[i + 1] << 8); d = 16384 + ((t & 8) << 11) + (v >> 2); state = v & 3; i += 2
            if d == 16384: return bytes(out)
        for _ in range(l): out.append(out[-d])
        if state: out += src[i:i + state]; i += state

def lzo1x_store(data):
    """Literal-only LZO1X stream (valid for the game's decoder; no compression), used to rebuild records."""
    n = len(data)
    if n <= 238: return bytes([17 + n]) + data + b"\x11\x00\x00"
    v = n - 18; k = (v - 1) // 255
    return b"\x00" + b"\x00" * k + bytes([v - 255 * k]) + data + b"\x11\x00\x00"

def tpk_entries(path, key):
    """Container with flag byte [4]==1 and no table: records [hash][csize][..][..] + csize bytes; header byte 4 = LZO1X, byte 5 = body AES-ECB (as in 0xE0734)."""
    raw = open(path, "rb").read()
    count = struct.unpack_from("<H", raw, 6)[0]
    body = aes_ecb_dec(key, raw[12:]) if raw[5] == 1 else raw[12:]
    p = 0; res = []
    for _ in range(count):
        h, cs = struct.unpack_from("<II", body, p)
        data = body[p + 16:p + 16 + cs]
        res.append({"hash": h, "csize": cs, "data": lzo1x(data) if raw[4] == 1 else data, "lzo": raw[4] == 1, "enc": raw[5] == 1})
        p += 16 + cs
    return res

if __name__ == "__main__":
    key = key_from_elf(sys.argv[1])
    res = {p: parse(p, key) for p in sys.argv[2:]}
    json.dump(res, sys.stdout)
