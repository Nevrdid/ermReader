#!/bin/sh
# Compile and run the external-font symlink regression test on the native host.
set -eu

CC=${CC:-cc}
FONT=$(find /usr/share/fonts -type f \( -iname '*.ttf' -o -iname '*.otf' \) -print -quit 2>/dev/null || true)
if [ -z "$FONT" ]; then
    echo "SKIP: font catalogue symlink test (no system TTF/OTF fixture under /usr/share/fonts)"
    exit 0
fi

TMP_DIR=$(mktemp -d "${TMPDIR:-/tmp}/ermreader-font-test.XXXXXX")
trap 'rm -rf "$TMP_DIR"' EXIT HUP INT TERM

$CC -std=c11 -Wall -Wextra -I. tests/font_catalog_test.c font_catalog.c -o "$TMP_DIR/font_catalog_test"
"$TMP_DIR/font_catalog_test" "$FONT"
