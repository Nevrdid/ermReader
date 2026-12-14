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
    # license/notice file, including notices nested in bundled subprojects.
    count=$(find "$source_dir" -type f \\( \
        -iname 'copying*' -o \
        -iname 'license*' -o \
        -iname 'licence*' -o \
        -iname 'notice*' -o \
        -iname 'copyright*' \\) -print | wc -l)

    if [ "$count" -eq 0 ]; then
        echo "No license or notice files found for $component in $source_dir" >&2
        exit 1
    fi

    (
        cd "$source_dir"
        find . -type f \\( \
            -iname 'copying*' -o \
            -iname 'license*' -o \
            -iname 'licence*' -o \
            -iname 'notice*' -o \
            -iname 'copyright*' \\) \
            -exec sh -c '
                destination=$1
                shift
                for file do
                    mkdir -p "$destination/$(dirname "$file")"
                    cp "$file" "$destination/$file"
                done
            ' sh "$destination" {} +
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
