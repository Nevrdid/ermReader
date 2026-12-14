#!/bin/sh
# Exercise the release notice collector against a small source-tree fixture.
set -eu

REPO_ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT HUP INT TERM

FIXTURE=$TMP/repository
mkdir -p \
    "$FIXTURE/scripts" \
    "$FIXTURE/mupdf-build/mupdf-1.28.7-source/thirdparty/freetype" \
    "$FIXTURE/libarchive-build/libarchive-3.8.11" \
    "$FIXTURE/sdl2-build/SDL2-2.30.8"

cp "$REPO_ROOT/scripts/package-third-party-notices.sh" "$FIXTURE/scripts/"
printf 'application license fixture\n' > "$FIXTURE/LICENSE"
printf 'third-party inventory fixture\n' > "$FIXTURE/THIRD_PARTY.md"
printf 'MuPDF license fixture\n' > "$FIXTURE/mupdf-build/mupdf-1.28.7-source/COPYING"
printf 'FreeType nested license fixture\n' > "$FIXTURE/mupdf-build/mupdf-1.28.7-source/thirdparty/freetype/LICENSE"
printf 'libarchive license fixture\n' > "$FIXTURE/libarchive-build/libarchive-3.8.11/COPYING"
printf 'SDL2 license fixture\n' > "$FIXTURE/sdl2-build/SDL2-2.30.8/COPYING.txt"

sh "$FIXTURE/scripts/package-third-party-notices.sh" "$TMP/package"

test -s "$TMP/package/LICENSE"
test -s "$TMP/package/THIRD_PARTY.md"
test -s "$TMP/package/licenses/MuPDF/COPYING"
test -s "$TMP/package/licenses/MuPDF/thirdparty/freetype/LICENSE"
test -s "$TMP/package/licenses/libarchive/COPYING"
test -s "$TMP/package/licenses/SDL2/COPYING.txt"

cmp "$FIXTURE/LICENSE" "$TMP/package/LICENSE"
cmp "$FIXTURE/THIRD_PARTY.md" "$TMP/package/THIRD_PARTY.md"
cmp "$FIXTURE/mupdf-build/mupdf-1.28.7-source/thirdparty/freetype/LICENSE" \
    "$TMP/package/licenses/MuPDF/thirdparty/freetype/LICENSE"

echo "PASS: application and nested third-party license notices are packaged"
