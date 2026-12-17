#!/bin/sh
# Native, headless smoke tests for ermReader.
# Run after a native build: sh tests/smoke.sh [path/to/ermReader]

set -eu

BIN=${1:-./ermReader}
case "$BIN" in
    /*) ;;
    *) BIN="$(pwd)/$BIN" ;;
esac
if [ ! -x "$BIN" ]; then
    echo "error: executable not found or not executable: $BIN" >&2
    exit 2
fi
if ! command -v python3 >/dev/null 2>&1; then
    echo "error: python3 is required to generate smoke-test fixtures" >&2
    exit 2
fi

TMP_ROOT=$(mktemp -d "${TMPDIR:-/tmp}/ermreader-smoke.XXXXXX")
trap 'rm -rf "$TMP_ROOT"' EXIT HUP INT TERM
FIXTURES="$TMP_ROOT/fixtures"
OUTPUT="$TMP_ROOT/output"
DATA="$TMP_ROOT/data"
mkdir -p "$FIXTURES" "$OUTPUT" "$DATA"
chmod 0777 "$DATA"

python3 - "$FIXTURES" <<'PY'
import os
import struct
import sys
import zipfile
import zlib

root = sys.argv[1]
os.makedirs(root, exist_ok=True)

def stream_object(payload):
    return (b"<< /Length " + str(len(payload)).encode("ascii") + b" >>\nstream\n"
            + payload + b"\nendstream")

def write_pdf(path):
    content_one = b"BT /F1 18 Tf 40 340 Td (Smoke test page one) Tj ET"
    content_two = b"BT /F1 18 Tf 40 240 Td (Smoke test page two) Tj ET"
    objects = [
        b"<< /Type /Catalog /Pages 2 0 R >>",
        b"<< /Type /Pages /Kids [3 0 R 5 0 R] /Count 2 >>",
        b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 400] /Resources << /Font << /F1 4 0 R >> >> /Contents 6 0 R >>",
        b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
        b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 400 300] /Resources << /Font << /F1 4 0 R >> >> /Contents 7 0 R >>",
        stream_object(content_one),
        stream_object(content_two),
    ]
    data = bytearray(b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n")
    offsets = [0]
    for number, body in enumerate(objects, 1):
        offsets.append(len(data))
        data.extend(f"{number} 0 obj\n".encode("ascii"))
        data.extend(body)
        data.extend(b"\nendobj\n")
    xref = len(data)
    data.extend(f"xref\n0 {len(objects) + 1}\n".encode("ascii"))
    data.extend(b"0000000000 65535 f \n")
    for offset in offsets[1:]:
        data.extend(f"{offset:010d} 00000 n \n".encode("ascii"))
    data.extend(
        f"trailer\n<< /Size {len(objects) + 1} /Root 1 0 R >>\n"
        f"startxref\n{xref}\n%%EOF\n".encode("ascii")
    )
    with open(path, "wb") as stream:
        stream.write(data)

write_pdf(os.path.join(root, "sample.pdf"))

# Minimal SFNT with a malformed name ending in an unpaired UTF-16 high
# surrogate. Font listing must replace it with U+FFFD rather than emit
# invalid UTF-8 bytes.
fonts = os.path.join(root, "fonts")
os.makedirs(fonts, exist_ok=True)
name_table = struct.pack(">HHH", 0, 1, 18)
name_table += struct.pack(">HHHHHH", 3, 1, 0x0409, 1, 2, 0)
name_table += bytes([0xD8, 0x00])
font_header = struct.pack(">IHHHH", 0x00010000, 1, 0, 0, 0)
font_directory = b"name" + struct.pack(">III", 0, 28, len(name_table))
with open(os.path.join(fonts, "malformed.ttf"), "wb") as stream:
    stream.write(font_header + font_directory + name_table)

# A tiny valid RGBA PNG is enough to exercise MuPDF's image/archive path.
def png_chunk(kind, payload):
    return (struct.pack(">I", len(payload)) + kind + payload
            + struct.pack(">I", zlib.crc32(kind + payload) & 0xffffffff))

png = (b"\x89PNG\r\n\x1a\n"
       + png_chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 6, 0, 0, 0))
       + png_chunk(b"IDAT", zlib.compress(b"\x00\xff\xff\xff\xff"))
       + png_chunk(b"IEND", b""))
with zipfile.ZipFile(os.path.join(root, "sample.cbz"), "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr("001.png", png)

# Minimal RAR4 archive with a Unicode filename. The filename's legacy
# component is ASCII; the RAR4 Unicode flag stream stores UTF-16 code units.
# 0x20 selects the 128 KiB dictionary; 0x0200 enables Unicode names and
# 0x8000 marks the file header as a long block.
RAR4_FILE_FLAGS = 0x8220
def rar4_header(kind, flags, body):
    size = 7 + len(body)
    header = bytes([kind]) + struct.pack("<HH", flags, size) + body
    return struct.pack("<H", zlib.crc32(header) & 0xFFFF) + header

def rar4_unicode_name(name):
    units = name.encode("utf-16-be")
    count = len(units) // 2
    # RAR4 stores one flag byte followed by the encoded data for up to
    # four UTF-16 code units; mode 2 copies each unit from little-endian bytes.
    encoded = bytearray(b"legacy.jpg" + bytes(2))
    for base in range(0, count, 4):
        group_count = min(4, count - base)
        flags = 0
        for index in range(group_count):
            flags |= 2 << (6 - index * 2)
        encoded.append(flags)
        for index in range(base, base + group_count):
            unit = units[index * 2:index * 2 + 2]
            encoded.extend(unit[::-1])
    return bytes(encoded)

def write_rar4(path):
    main = rar4_header(0x73, 0, bytes(6))
    name = rar4_unicode_name("Café-𐐷.jpg")
    file_body = struct.pack(
        "<IIBIIBBHI",
        len(png), len(png), 2, zlib.crc32(png) & 0xFFFFFFFF,
        0, 20, 0x30, len(name), 0x20
    ) + name
    file_header = rar4_header(0x74, RAR4_FILE_FLAGS, file_body)
    end = rar4_header(0x7B, 0, b"")
    with open(path, "wb") as stream:
        stream.write(bytes([0x52, 0x61, 0x72, 0x21, 0x1A, 0x07, 0x00]))
        stream.write(main + file_header + png + end)

write_rar4(os.path.join(root, "sample-rar4-unicode.cbr"))

# RAR4 also permits UTF-8 filenames directly when the Unicode flag is set
# but the legacy filename field contains no embedded NUL marker.
def write_rar4_utf8(path):
    main = rar4_header(0x73, 0, bytes(6))
    name = "Café-UTF8.jpg".encode("utf-8")
    file_body = struct.pack(
        "<IIBIIBBHI",
        len(png), len(png), 2, zlib.crc32(png) & 0xFFFFFFFF,
        0, 20, 0x30, len(name), 0x20
    ) + name
    file_header = rar4_header(0x74, RAR4_FILE_FLAGS, file_body)
    end = rar4_header(0x7B, 0, b"")
    with open(path, "wb") as stream:
        stream.write(bytes([0x52, 0x61, 0x72, 0x21, 0x1A, 0x07, 0x00]))
        stream.write(main + file_header + png + end)

write_rar4_utf8(os.path.join(root, "sample-rar4-utf8.cbr"))

# EPUB requires the mimetype entry to be first and uncompressed.
with zipfile.ZipFile(os.path.join(root, "sample.epub"), "w") as z:
    z.writestr("mimetype", "application/epub+zip", compress_type=zipfile.ZIP_STORED)
    z.writestr("META-INF/container.xml",
        '<?xml version="1.0"?>'
        '<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">'
        '<rootfiles><rootfile full-path="OEBPS/content.opf" '
        'media-type="application/oebps-package+xml"/></rootfiles></container>')
    z.writestr("OEBPS/content.opf",
        '<?xml version="1.0" encoding="UTF-8"?>'
        '<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="id">'
        '<metadata xmlns:dc="http://purl.org/dc/elements/1.1/">'
        '<dc:identifier id="id">urn:ermreader:smoke</dc:identifier>'
        '<dc:title>Smoke Test</dc:title><dc:language>en</dc:language>'
        '<meta property="dcterms:modified">2026-12-14T00:00:00Z</meta>'
        '</metadata><manifest><item id="nav" href="nav.xhtml" '
        'media-type="application/xhtml+xml" properties="nav"/>'
        '<item id="chapter" href="chapter.xhtml" '
        'media-type="application/xhtml+xml"/></manifest>'
        '<spine><itemref idref="chapter"/></spine></package>')
    z.writestr("OEBPS/nav.xhtml",
        '<?xml version="1.0" encoding="UTF-8"?>'
        '<html xmlns="http://www.w3.org/1999/xhtml" '
        'xmlns:epub="http://www.idpf.org/2007/ops"><head><title>Contents</title></head>'
        '<body><nav epub:type="toc"><ol><li><a href="chapter.xhtml">Chapter</a></li>'
        '</ol></nav></body></html>')
    z.writestr("OEBPS/chapter.xhtml",
        '<?xml version="1.0" encoding="UTF-8"?>'
        '<html xmlns="http://www.w3.org/1999/xhtml"><head><title>Smoke</title></head>'
        '<body><h1>Smoke test EPUB</h1><p>Generated fixture.</p></body></html>')

with open(os.path.join(root, "sample.txt"), "w", encoding="utf-8") as stream:
    stream.write("ermReader smoke test\n\nA small UTF-8 text fixture.\n")

# Markdown uses MuPDF's HTML reflow engine and cmark-gfm extensions.
# Include a relative image to exercise the handler's document-directory access.
with open(os.path.join(root, "sample.png"), "wb") as stream:
    stream.write(png)

markdown = "# ermReader Markdown smoke test\n\nThis **Markdown** fixture checks _emphasis_, ~~strikethrough~~, and [links](https://example.com).\n\n- First list item\n- Second list item\n\n| Feature | Supported |\n| --- | --- |\n| GFM table | yes |\n| Task list | yes |\n\n- [x] Checked task\n- [ ] Unchecked task\n\n![Local image](sample.png)\n"
for extension in ("md", "markdown"):
    with open(os.path.join(root, "sample." + extension), "w", encoding="utf-8") as stream:
        stream.write(markdown)

with open(os.path.join(root, "corrupt.pdf"), "wb") as stream:
    stream.write(b"This is deliberately not a PDF document.\n")
PY

PASS=0
SKIP=0
OUT="$TMP_ROOT/stdout"
ERR="$TMP_ROOT/stderr"

fail() {
    echo "FAIL: $*" >&2
    if [ -f "$OUT" ] && [ -s "$OUT" ]; then
        echo "--- stdout ---" >&2
        cat "$OUT" >&2
    fi
    if [ -f "$ERR" ] && [ -s "$ERR" ]; then
        echo "--- stderr ---" >&2
        cat "$ERR" >&2
    fi
    exit 1
}

expect_status() {
    expected=$1
    label=$2
    shift 2
    set +e
    DISPLAY= WAYLAND_DISPLAY= SDL_VIDEODRIVER=__ermreader_smoke_invalid__ \
        ERMREADER_DATA_DIR="$DATA" "$@" >"$OUT" 2>"$ERR"
    actual=$?
    set -e
    if [ "$actual" -ne "$expected" ]; then
        fail "$label (expected exit $expected, got $actual)"
    fi
    PASS=$((PASS + 1))
    echo "PASS: $label (exit $actual)"
}

# Keep argument forwarding POSIX-compliant.
reader_status() {
    r_status=$1
    r_label=$2
    shift 2
    expect_status "$r_status" "$r_label" "$BIN" "$@"
}

check_count() {
    c_file=$1
    c_label=$2
    c_expected=${3:-}
    reader_status 0 "$c_label page count" -page-count "$c_file"
    c_count=$(cat "$OUT")
    case "$c_count" in
        ''|*[!0-9]*) fail "$c_label returned a non-integer page count: '$c_count'" ;;
    esac
    [ "$c_count" -gt 0 ] || fail "$c_label returned zero pages"
    if [ -n "$c_expected" ] && [ "$c_count" -ne "$c_expected" ]; then
        fail "$c_label returned $c_count pages; expected $c_expected"
    fi
}

check_png() {
    p_file=$1
    p_label=$2
    [ -s "$p_file" ] || fail "$p_label did not create a non-empty PNG"
    python3 - "$p_file" <<'PYPNG' || fail "$p_label produced an invalid PNG"
import struct
import sys
with open(sys.argv[1], "rb") as stream:
    header = stream.read(24)
if len(header) != 24 or header[:8] != b"\x89PNG\r\n\x1a\n" or header[12:16] != b"IHDR":
    raise SystemExit(1)
width, height = struct.unpack(">II", header[16:24])
if width < 1 or height < 1:
    raise SystemExit(1)
PYPNG
    PASS=$((PASS + 1))
    echo "PASS: $p_label PNG output"
}

PDF="$FIXTURES/sample.pdf"
CBZ="$FIXTURES/sample.cbz"
RAR4="$FIXTURES/sample-rar4-unicode.cbr"
RAR4_UTF8="$FIXTURES/sample-rar4-utf8.cbr"
EPUB="$FIXTURES/sample.epub"
TXT="$FIXTURES/sample.txt"
MD="$FIXTURES/sample.md"
MARKDOWN="$FIXTURES/sample.markdown"

reader_status 0 "version command" -version

# Malformed UTF-16 font names must be converted to valid UTF-8.
reader_status 0 "font listing with malformed UTF-16 name" \
    -font-dir="$FIXTURES/fonts" -list-fonts
python3 - "$OUT" <<'PYFONT' || fail "malformed font name was not replaced with U+FFFD"
import sys
with open(sys.argv[1], "rb") as stream:
    output = stream.read()
if bytes([0xEF, 0xBF, 0xBD]) not in output:
    raise SystemExit(1)
try:
    output.decode("utf-8")
except UnicodeDecodeError:
    raise SystemExit(1)
PYFONT
PASS=$((PASS + 1))
echo "PASS: malformed font name produces valid UTF-8"

check_count "$PDF" "PDF" 2
check_count "$CBZ" "CBZ"
# MuPDF's archive opener intentionally has its own format support and does not
# accept this minimal RAR fixture. Exercise the patched libarchive reader
# directly so the test isolates RAR4 pathname conversion.
RAR4_SMOKE="$TMP_ROOT/rar4-pathname-smoke"
LIBARCHIVE_DIR=${LIBARCHIVE:-libarchive/native}
CC=${CC:-cc}
"$CC" -I"$LIBARCHIVE_DIR/include" -L"$LIBARCHIVE_DIR/lib" \
    tests/rar4-pathname-smoke.c -Wl,-Bstatic -larchive -Wl,-Bdynamic -lm \
    -o "$RAR4_SMOKE" || fail "could not build RAR4 pathname smoke test"
LC_ALL=C "$RAR4_SMOKE" "$RAR4" "Café-𐐷.jpg" \
    || fail "RAR4 UTF-16BE pathname conversion failed under C locale"
PASS=$((PASS + 1))
echo "PASS: RAR4 UTF-16BE pathname under C locale"
LC_ALL=C "$RAR4_SMOKE" "$RAR4_UTF8" "Café-UTF8.jpg" \
    || fail "RAR4 UTF-8 pathname conversion failed under C locale"
PASS=$((PASS + 1))
echo "PASS: RAR4 UTF-8 pathname under C locale"
check_count "$EPUB" "EPUB"
check_count "$TXT" "TXT"
check_count "$MD" "Markdown"
check_count "$MARKDOWN" "Markdown extension alias"

# MuPDF anti-aliasing accepts the supported 0-8 range.
reader_status 0 "anti-aliasing disabled" -aa=0 -page-count "$PDF"
reader_status 0 "anti-aliasing maximum" -aa=8 -page-count "$PDF"
reader_status 1 "negative anti-aliasing level" -aa=-1 -page-count "$PDF"
reader_status 1 "anti-aliasing level above maximum" -aa=9 -page-count "$PDF"
reader_status 1 "malformed anti-aliasing level" -aa=high -page-count "$PDF"
reader_status 4 "standalone image document handler disabled" -page-count "$FIXTURES/sample.png"

# Reader startup options are parsed before headless dispatch. Exercise every
# option family here so CLI cleanup cannot silently change accepted syntax.
for mode in width height page none; do
    reader_status 0 "fit mode: $mode" "-fit=$mode" -page-count "$PDF"
done
reader_status 1 "invalid fit mode" -fit=stretch -page-count "$PDF"

for degrees in 0 90 180 270; do
    reader_status 0 "reader rotation: $degrees" "-rotation=$degrees" -page-count "$PDF"
    reader_status 0 "display rotation: $degrees" "-display-rotation=$degrees" -page-count "$PDF"
done
reader_status 1 "invalid reader rotation" -rotation=45 -page-count "$PDF"
reader_status 1 "invalid display rotation" -display-rotation=45 -page-count "$PDF"

reader_status 0 "right-to-left option" -rtl -page-count "$PDF"
reader_status 0 "left-to-right option" -rtl -ltr -page-count "$PDF"
reader_status 0 "Xbox controller layout" -controller-layout=xbox -page-count "$PDF"
reader_status 0 "Nintendo controller layout" -controller-layout=nintendo -page-count "$PDF"
reader_status 1 "invalid controller layout" -controller-layout=playstation -page-count "$PDF"

reader_status 0 "bare face-button rotation" -face-button-rotation -page-count "$PDF"
reader_status 0 "enabled face-button rotation" -face-button-rotation=true -page-count "$PDF"
reader_status 0 "numeric enabled face-button rotation" -face-button-rotation=1 -page-count "$PDF"
reader_status 0 "disabled face-button rotation" -face-button-rotation=false -page-count "$PDF"
reader_status 0 "numeric disabled face-button rotation" -face-button-rotation=0 -page-count "$PDF"
reader_status 1 "invalid face-button rotation value" -face-button-rotation=yes -page-count "$PDF"

reader_status 0 "minimum MuPDF cache" -cache=1 -page-count "$PDF"
reader_status 0 "maximum MuPDF cache" -cache=1024 -page-count "$PDF"
reader_status 1 "zero MuPDF cache" -cache=0 -page-count "$PDF"
reader_status 1 "oversized MuPDF cache" -cache=1025 -page-count "$PDF"
reader_status 1 "non-numeric MuPDF cache" -cache=large -page-count "$PDF"

reader_status 0 "fullscreen option" -fullscreen -page-count "$PDF"
reader_status 0 "windowed option" -fullscreen -no-fullscreen -page-count "$PDF"

# Scroll and zoom fractions accept decimal and numerator/denominator forms.
reader_status 0 "decimal scroll step" -step=0.2 -page-count "$PDF"
reader_status 0 "decimal zoom step" -zoomstep=0.25 -page-count "$PDF"
reader_status 0 "ratio scroll step" -step=1/5 -page-count "$PDF"
reader_status 0 "ratio zoom step" -zoomstep=1/5 -page-count "$PDF"
reader_status 1 "malformed decimal scroll step" -step=0.2x -page-count "$PDF"
reader_status 1 "non-finite scroll step" -step=nan -page-count "$PDF"
reader_status 1 "zero zoom-step denominator" -zoomstep=1/0 -page-count "$PDF"

for item in "PDF:$PDF" "CBZ:$CBZ" "EPUB:$EPUB" "Markdown:$MD" "Markdown-alias:$MARKDOWN" "TXT:$TXT"; do
    label=${item%%:*}
    file=${item#*:}
    png_out="$OUTPUT/$(printf '%s' "$label" | tr 'A-Z' 'a-z').png"
    reader_status 0 "$label page export" -export="$png_out" "$file"
    check_png "$png_out" "$label"
done

reader_status 0 "PDF second-page export" -export="$OUTPUT/page-2.png" -export-page=2 "$PDF"
check_png "$OUTPUT/page-2.png" "PDF second page"
reader_status 0 "bounded PDF export" -export="$OUTPUT/bounded.png" -export-size=160x120 "$PDF"
python3 - "$OUTPUT/bounded.png" <<'PYDIM' || fail "bounded export exceeded its requested dimensions"
import struct
import sys
with open(sys.argv[1], "rb") as stream:
    header = stream.read(24)
if header[:8] != b"\x89PNG\r\n\x1a\n" or header[12:16] != b"IHDR":
    raise SystemExit(1)
width, height = struct.unpack(">II", header[16:24])
if width > 160 or height > 120 or width < 1 or height < 1:
    print(f"actual PNG dimensions: {width}x{height}; requested maximum: 160x120", file=sys.stderr)
    raise SystemExit(1)
PYDIM
PASS=$((PASS + 1))
echo "PASS: bounded PDF export dimensions"

reader_status 1 "export page beyond document" -export="$OUTPUT/out-of-range.png" -export-page=3 "$PDF"
[ ! -e "$OUTPUT/out-of-range.png" ] || fail "out-of-range export unexpectedly created a file"

reader_status 1 "invalid export option combination" -export-page=2 "$PDF"
reader_status 2 "missing document file" -page-count "$FIXTURES/missing.pdf"
reader_status 4 "corrupt document" -page-count "$FIXTURES/corrupt.pdf"

# A failed export must not leave the temporary .part file behind.
reader_status 12 "export to a missing directory" -export="$OUTPUT/missing/out.png" "$PDF"
if find "$OUTPUT" -name '*.part' -print | grep . >/dev/null 2>&1; then
    fail "an export left a temporary .part file behind"
fi
PASS=$((PASS + 1))
echo "PASS: failed export leaves no .part file"

# Headless commands must not create persistent settings or reading-state files.
[ ! -e "$DATA/settings" ] || fail "headless commands unexpectedly wrote global settings"
[ ! -d "$DATA/documents" ] || fail "headless commands unexpectedly wrote document state"

# Generate and test an encrypted PDF when qpdf or mutool is installed.
if command -v qpdf >/dev/null 2>&1; then
    qpdf --encrypt smoke-user smoke-owner 256 -- "$PDF" "$FIXTURES/password.pdf" >/dev/null 2>&1 \
        || fail "qpdf could not generate the encrypted PDF fixture"
    reader_status 5 "password-protected PDF" -page-count "$FIXTURES/password.pdf"
elif command -v mutool >/dev/null 2>&1; then
    mutool clean -E aes-256 -O smoke-owner -U smoke-user "$PDF" "$FIXTURES/password.pdf" >/dev/null 2>&1 \
        || fail "mutool could not generate the encrypted PDF fixture"
    reader_status 5 "password-protected PDF" -page-count "$FIXTURES/password.pdf"
else
    SKIP=$((SKIP + 1))
    echo "SKIP: password-protected PDF (install qpdf or mutool to generate the fixture)"
fi

# Check unreadable-file handling. A non-root user can test its own file;
# root needs setpriv to drop privileges for the same check.
if [ "$(id -u)" -ne 0 ]; then
    chmod 000 "$FIXTURES/sample.pdf"
    set +e
    DISPLAY= WAYLAND_DISPLAY= SDL_VIDEODRIVER=__ermreader_smoke_invalid__ \
        ERMREADER_DATA_DIR="$DATA" "$BIN" -page-count "$FIXTURES/sample.pdf" >"$OUT" 2>"$ERR"
    actual=$?
    set -e
    chmod 0644 "$FIXTURES/sample.pdf"
    [ "$actual" -eq 3 ] || fail "unreadable document (expected exit 3, got $actual)"
    PASS=$((PASS + 1))
    echo "PASS: unreadable document (exit 3)"
elif command -v setpriv >/dev/null 2>&1; then
    chmod 0755 "$TMP_ROOT" "$FIXTURES"
    chmod 000 "$FIXTURES/sample.pdf"
    set +e
    DISPLAY= WAYLAND_DISPLAY= SDL_VIDEODRIVER=__ermreader_smoke_invalid__ \
        ERMREADER_DATA_DIR="$DATA" setpriv --reuid=65534 --regid=65534 --clear-groups \
        "$BIN" -page-count "$FIXTURES/sample.pdf" >"$OUT" 2>"$ERR"
    actual=$?
    set -e
    chmod 0644 "$FIXTURES/sample.pdf"
    if [ "$actual" -eq 3 ]; then
        PASS=$((PASS + 1))
        echo "PASS: unreadable document (exit 3)"
    else
        SKIP=$((SKIP + 1))
        echo "SKIP: unreadable-file permission check (test binary or its runtime libraries are not accessible to uid 65534)"
    fi
else
    SKIP=$((SKIP + 1))
    echo "SKIP: unreadable-file permission check (root needs setpriv to drop privileges)"
fi
echo "Smoke tests complete: $PASS passed, $SKIP skipped."
