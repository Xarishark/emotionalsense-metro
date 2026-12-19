#!/bin/sh
# Mirror the FFmpeg versions pinned in release.yml into a pre-release of this
# repository. release.yml tries this mirror before the BtbN autobuilds, which
# are deleted after a few weeks. Run it after bumping the FFmpeg pins; it needs
# gh auth with release permission and network access to BtbN.
# A mirror published after a release candidate shadows it for the candidate AppImages' updater (latest-all takes the
# newest release): publish a new candidate after mirroring.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
workflow="$root/.github/workflows/release.yml"
value() { sed -n "s/^  $1:[[:space:]]*//p" "$workflow"; }

tag=$(value FFMPEG_TAG)
build=$(value FFMPEG_BUILD)
sha_linux=$(value FFMPEG_LINUX_SHA256)
sha_win=$(value FFMPEG_WIN_SHA256)
release="deps-ffmpeg-$build"
linux="ffmpeg-$build-linux64-lgpl-shared-8.1.tar.xz"
win="ffmpeg-$build-win64-lgpl-shared-8.1.zip"
repo=burnermanx/emotionalsense-metro

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

for file in "$linux" "$win"; do
    curl -fsSL --retry 3 --connect-timeout 20 --max-time 900 \
        -o "$tmp/$file" "https://github.com/BtbN/FFmpeg-Builds/releases/download/$tag/$file"
done
echo "$sha_linux  $tmp/$linux" | sha256sum -c -
echo "$sha_win  $tmp/$win" | sha256sum -c -

if gh release view "$release" -R "$repo" >/dev/null 2>&1; then
    gh release upload "$release" "$tmp/$linux" "$tmp/$win" -R "$repo" --clobber
else
    gh release create "$release" "$tmp/$linux" "$tmp/$win" -R "$repo" --prerelease \
        --title "FFmpeg $build (dependency mirror)" \
        --notes "Dependency mirror for the release workflow, not a game release.

These are the pinned LGPL shared FFmpeg builds used by EmotionalSense-Metro:
- FFmpeg $build (BtbN/FFmpeg-Builds $tag)
- linux64 and win64, lgpl-shared-8.1

Source: https://github.com/FFmpeg/FFmpeg (commit 945159fc5b)
License: LGPL-2.1-or-later; see THIRD_PARTY_NOTICES.md and licenses/FFmpeg-LGPL-2.1.txt in the repository."
fi
