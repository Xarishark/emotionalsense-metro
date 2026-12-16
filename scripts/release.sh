#!/bin/sh
# Prepare a release. Does not tag and does not push: it prints the commands.
#
#   scripts/release.sh 0.1.0
#
# Sets project(VERSION) in CMakeLists.txt, moves whatever is under
# "## [Unreleased]" in CHANGELOG.md into a "## [x.y.z] - <date>" section, and
# runs the tests. Creating the tag and publishing the release is your call.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
version=${1:-}

case $version in
    [0-9]*.[0-9]*.[0-9]*) ;;
    *) echo "usage: $0 MAJOR.MINOR.PATCH" >&2; exit 2 ;;
esac

cd "$root"
if [ -n "$(git status --porcelain)" ]; then
    echo "working tree is not clean; commit or stash first" >&2
    git status --short >&2
    exit 1
fi

sed -i "s/^project(emotionalsense_metro VERSION [0-9.]*/project(emotionalsense_metro VERSION $version/" CMakeLists.txt

today=$(date -u +%Y-%m-%d)
python3 - "$version" "$today" <<'PY'
import re, sys
version, today = sys.argv[1], sys.argv[2]
text = open("CHANGELOG.md", encoding="utf-8").read()
if f"## [{version}]" in text:
    sys.exit(f"CHANGELOG.md already has a section for {version}")
m = re.search(r"^## \[Unreleased\][^\n]*\n(.*?)(?=^## \[|\Z)", text, re.M | re.S)
body = (m.group(1).strip() if m else "")
if not body:
    body = "### Changed\n\n- (nothing recorded yet)\n"
section = f"## [{version}] - {today}\n\n{body}\n\n"
if m:
    text = text[:m.end()] + section + text[m.end():]
else:
    text = text.rstrip("\n") + "\n\n" + section
open("CHANGELOG.md", "w", encoding="utf-8").write(text)
print(f"CHANGELOG.md: {version} ({today})")
PY

echo "== building"
cmake -B build -G Ninja >/dev/null
ninja -C build >/dev/null
echo "== ctest"
(cd build && ctest -R "raster|emit" --output-on-failure)
echo "== launcher tests"
python3 -m unittest discover -s launcher/tests
echo "== release guard"
python3 scripts/release_guard.py

echo
echo "version set to $version. Tag and publish with:"
echo "  git commit -am \"release: $version\""
echo "  git tag -a v$version -m \"emotionalsense-metro $version\""
echo "  git push && git push --tags"
echo
echo "The tag pushes release.yml, which drafts the release with the source"
echo "tarball, the notes and SHA256SUMS. Publishing the draft is your call."
