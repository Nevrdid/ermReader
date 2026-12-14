#!/bin/sh
set -eu
CC=${CC:-cc}
TMP=$(mktemp "${TMPDIR:-/tmp}/ermreader-controller-map.XXXXXX")
trap 'rm -f "$TMP"' EXIT HUP INT TERM
# SDL2_CFLAGS is intentionally split into compiler arguments.
# shellcheck disable=SC2086
"$CC" -Wall -Wextra -I. ${SDL2_CFLAGS:-} controller_mapping.c tests/controller_mapping.c -o "$TMP"
"$TMP"
