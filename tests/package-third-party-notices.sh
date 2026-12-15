#!/bin/sh
# Exercise the release notice collector against a small source-tree fixture.
set -eu

REPO_ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT HUP INT TERM

FIXTURE=$TMP/repository
MUPDF=$FIXTURE/mupdf-build/mupdf-1.28.7-source
mkdir -p \
    "$FIXTURE/scripts" \
    "$MUPDF/thirdparty/freetype" \
    "$MUPDF/thirdparty/curl" \
    "$MUPDF/thirdparty/extract" \
    "$MUPDF/thirdparty/freeglut" \
    "$MUPDF/thirdparty/leptonica" \
    "$MUPDF/thirdparty/mujs" \
    "$MUPDF/thirdparty/tesseract" \
    "$MUPDF/thirdparty/zint" \
    "$MUPDF/thirdparty/zxing-cpp" \
    "$FIXTURE/libarchive-build/libarchive-3.8.11" \
    "$FIXTURE/sdl2-build/SDL2-2.30.8"

cp "$REPO_ROOT/scripts/package-third-party-notices.sh" "$FIXTURE/scripts/"
printf 'application license fixture\n' > "$FIXTURE/LICENSE"
printf 'third-party inventory fixture\n' > "$FIXTURE/THIRD_PARTY.md"
printf 'MuPDF license fixture\n' > "$MUPDF/COPYING"
printf 'FreeType nested license fixture\n' > "$MUPDF/thirdparty/freetype/LICENSE"
for component in curl extract freeglut leptonica mujs tesseract zint zxing-cpp; do
    printf '%s optional license fixture\n' "$component" > "$MUPDF/thirdparty/$component/LICENSE"
done
printf 'Tesseract optional notice fixture\n' > "$MUPDF/thirdparty/tesseract.txt"
printf 'libarchive license fixture\n' > "$FIXTURE/libarchive-build/libarchive-3.8.11/COPYING"
printf 'SDL2 license fixture\n' > "$FIXTURE/sdl2-build/SDL2-2.30.8/COPYING.txt"

sh "$FIXTURE/scripts/package-third-party-notices.sh" "$TMP/package"

test -s "$TMP/package/LICENSE"
test -s "$TMP/package/THIRD_PARTY.md"
test -s "$TMP/package/licenses/MuPDF/COPYING"
test -s "$TMP/package/licenses/MuPDF/thirdparty/freetype/LICENSE"
test -s "$TMP/package/licenses/libarchive/COPYING"
test -s "$TMP/package/licenses/SDL2/COPYING.txt"

for component in curl extract freeglut leptonica mujs tesseract zint zxing-cpp; do
    if [ -e "$TMP/package/licenses/MuPDF/thirdparty/$component" ]; then
        echo "Unexpected disabled component notices packaged: $component" >&2
        exit 1
    fi
done
test ! -e "$TMP/package/licenses/MuPDF/thirdparty/tesseract.txt"

cmp "$FIXTURE/LICENSE" "$TMP/package/LICENSE"
cmp "$FIXTURE/THIRD_PARTY.md" "$TMP/package/THIRD_PARTY.md"
cmp "$MUPDF/thirdparty/freetype/LICENSE" \
    "$TMP/package/licenses/MuPDF/thirdparty/freetype/LICENSE"

echo "PASS: enabled-component notices are packaged and disabled MuPDF notices are omitted"
