#!/bin/sh
# Builds third_party/noto/*-sub.* from the unmodified Noto fonts (see third_party/noto/SOURCE.txt for the URLs and sha256).
# The input is the font, never the game. Usage: scripts/subset_noto.sh <folder with the downloaded fonts> [out folder]
set -eu
src="${1:?folder with NotoSans-Regular.ttf, NotoSans-Bold.ttf, NotoSansCJKkr-Regular.otf, NotoSansCJKjp-Regular.otf}"
out="${2:-$(cd "$(dirname "$0")/.." && pwd)/third_party/noto}"
# Latin, Greek, Cyrillic, punctuation, arrows, a few symbols (stb_truetype reads no GPOS: no layout features kept)
lat="U+0020-007E,U+00A0-024F,U+0370-03FF,U+0400-04FF,U+2010-2027,U+2030-203A,U+20AC,U+2122,U+2190-2193,U+25A0-25CF,U+2605-2606"
# Korean: Hangul syllables (all 11172) and jamo
kr="U+1100-11FF,U+3130-318F,U+AC00-D7A3"
# Japanese: CJK punctuation, kana, fullwidth forms, and the 2965 kanji of JIS X 0208 level 1 (what the codec says rows 16..47 are)
kanji=$(python3 -I -c '
print(",".join("U+%04X" % ord(bytes([r, c]).decode("euc_jp")) for r in range(0xB0, 0xD0) for c in range(0xA1, 0xFF) if bytes([r, c]).decode("euc_jp", "ignore")))')
jp="U+3000-303F,U+3040-309F,U+30A0-30FF,U+FF00-FFEF,$kanji"
for w in Regular Bold; do
  pyftsubset "$src/NotoSans-$w.ttf" --unicodes="$lat" --layout-features= --no-hinting --drop-tables+=GPOS,GSUB,GDEF,kern,STAT,fvar,gvar,HVAR \
    --output-file="$out/NotoSans-$w-sub.ttf"
done
pyftsubset "$src/NotoSansCJKkr-Regular.otf" --unicodes="$kr" --layout-features= --no-hinting --desubroutinize \
  --output-file="$out/NotoSansCJKkr-Regular-sub.otf"
pyftsubset "$src/NotoSansCJKjp-Regular.otf" --unicodes="$jp" --layout-features= --no-hinting --desubroutinize \
  --output-file="$out/NotoSansCJKjp-Regular-sub.otf"
ls -l "$out"
