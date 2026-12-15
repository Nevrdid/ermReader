#!/bin/sh
# Collect the application and upstream license notices for a binary package.
set -eu

if [ "$#" -ne 1 ]; then
    echo "Usage: $0 <package-directory>" >&2
    exit 2
fi

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
REPO_ROOT=$(CDPATH= cd -- "$SCRIPT_DIR/.." && pwd)
PACKAGE_DIR=$1
case "$PACKAGE_DIR" in
    /*) ;;
    *) PACKAGE_DIR=$REPO_ROOT/$PACKAGE_DIR ;;
esac

NOTICE_DIR=$PACKAGE_DIR/licenses
mkdir -p "$NOTICE_DIR"

# Keep the application's own license and the human-readable dependency
# inventory at the package root so they are easy to find.
cp "$REPO_ROOT/LICENSE" "$PACKAGE_DIR/LICENSE"
cp "$REPO_ROOT/THIRD_PARTY.md" "$PACKAGE_DIR/THIRD_PARTY.md"

# Find notices for code that is part of this build. The pinned MuPDF source
# archive also contains optional components that ermReader explicitly leaves
# disabled; their notices belong with the source archive, not this binary.
find_mupdf_notice_files() {
    find . \
        \( -type d \( \
            -path './thirdparty/curl' -o \
            -path './thirdparty/extract' -o \
            -path './thirdparty/freeglut' -o \
            -path './thirdparty/leptonica' -o \
            -path './thirdparty/mujs' -o \
            -path './thirdparty/tesseract' -o \
            -path './thirdparty/zint' -o \
            -path './thirdparty/zxing-cpp' \
        \) -prune \) -o \
        \( -type f ! -path './thirdparty/tesseract.txt' \( \
            -iname 'copying*' -o \
            -iname 'license*' -o \
            -iname 'licence*' -o \
            -iname 'notice*' -o \
            -iname 'copyright*' \
        \) -print \)
}

copy_component_notices() {
    component=$1
    source_dir=$2

    if [ ! -d "$source_dir" ]; then
        echo "Missing $component source tree: $source_dir" >&2
        exit 1
    fi

    destination=$NOTICE_DIR/$component
    mkdir -p "$destination"

    # Preserve the upstream directory structure and every conventional
    # license/notice file for the components included in the build.
    if [ "$component" = "MuPDF" ]; then
        count=$(cd "$source_dir" && find_mupdf_notice_files | wc -l)
    else
        count=$(find "$source_dir" -type f \( \
            -iname 'copying*' -o \
            -iname 'license*' -o \
            -iname 'licence*' -o \
            -iname 'notice*' -o \
            -iname 'copyright*' \) -print | wc -l)
    fi

    if [ "$count" -eq 0 ]; then
        echo "No license or notice files found for $component in $source_dir" >&2
        exit 1
    fi

    (
        cd "$source_dir"
        if [ "$component" = "MuPDF" ]; then
            find_mupdf_notice_files
        else
            find . -type f \( \
                -iname 'copying*' -o \
                -iname 'license*' -o \
                -iname 'licence*' -o \
                -iname 'notice*' -o \
                -iname 'copyright*' \) -print
        fi | while IFS= read -r file; do
            mkdir -p "$destination/$(dirname "$file")"
            cp "$file" "$destination/$file"
        done
    )

    echo "$component: copied $count license/notice files"
}

copy_component_notices "MuPDF" "$REPO_ROOT/mupdf-build/mupdf-1.28.7-source"
copy_component_notices "libarchive" "$REPO_ROOT/libarchive-build/libarchive-3.8.11"
copy_component_notices "SDL2" "$REPO_ROOT/sdl2-build/SDL2-2.30.8"

test -s "$PACKAGE_DIR/LICENSE"
test -s "$PACKAGE_DIR/THIRD_PARTY.md"
test -d "$NOTICE_DIR/MuPDF"
test -d "$NOTICE_DIR/libarchive"
test -d "$NOTICE_DIR/SDL2"

echo "Application and third-party notices staged in $PACKAGE_DIR"
