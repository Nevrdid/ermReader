#!/usr/bin/env python3
"""Apply ermReader's locale-independent RAR4 pathname fix to libarchive."""
from pathlib import Path
import sys

if len(sys.argv) != 2:
    raise SystemExit("usage: patch-libarchive-rar4-utf8.py LIBARCHIVE_SOURCE_DIR")

source = Path(sys.argv[1]) / "libarchive" / "archive_read_support_format_rar.c"
text = source.read_text(encoding="utf-8")

include_marker = "#include <limits.h>\n"
if "#include <stdint.h>" not in text:
    if include_marker not in text:
        raise SystemExit("unsupported libarchive RAR4 source: include marker not found")
    text = text.replace(include_marker, include_marker + "#include <stdint.h>\n", 1)

unused_member = "  struct archive_string_conv *sconv_utf16be;\n"
text = text.replace(unused_member, "", 1)
text = text.replace("  struct archive_string_conv *sconv_utf8;\n", "", 1)

helper = r'''static int
rar_utf16be_to_utf8(const unsigned char *src, size_t src_len, char **result)
{
  size_t i, out_len = 0, capacity;
  char *out;

  *result = NULL;
  if ((src_len & 1) != 0 || src_len > (SIZE_MAX - 1) / 2)
    return (-1);

  capacity = src_len * 2 + 1;
  out = malloc(capacity);
  if (out == NULL)
    return (-2);

  for (i = 0; i < src_len; i += 2)
  {
    uint32_t cp = ((uint32_t)src[i] << 8) | src[i + 1];

    if (cp >= 0xD800 && cp <= 0xDBFF)
    {
      uint32_t low;
      if (i + 3 >= src_len)
      {
        free(out);
        return (-1);
      }
      low = ((uint32_t)src[i + 2] << 8) | src[i + 3];
      if (low < 0xDC00 || low > 0xDFFF)
      {
        free(out);
        return (-1);
      }
      cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
      i += 2;
    }
    else if (cp >= 0xDC00 && cp <= 0xDFFF)
    {
      free(out);
      return (-1);
    }

    if (cp == '\\')
      cp = '/';

    if (cp <= 0x7F)
      out[out_len++] = (char)cp;
    else if (cp <= 0x7FF)
    {
      out[out_len++] = (char)(0xC0 | (cp >> 6));
      out[out_len++] = (char)(0x80 | (cp & 0x3F));
    }
    else if (cp <= 0xFFFF)
    {
      out[out_len++] = (char)(0xE0 | (cp >> 12));
      out[out_len++] = (char)(0x80 | ((cp >> 6) & 0x3F));
      out[out_len++] = (char)(0x80 | (cp & 0x3F));
    }
    else
    {
      out[out_len++] = (char)(0xF0 | (cp >> 18));
      out[out_len++] = (char)(0x80 | ((cp >> 12) & 0x3F));
      out[out_len++] = (char)(0x80 | ((cp >> 6) & 0x3F));
      out[out_len++] = (char)(0x80 | (cp & 0x3F));
    }
  }

  out[out_len] = '\0';
  *result = out;
  return (0);
}

'''

marker = "static int\nread_header(struct archive_read *a, struct archive_entry *entry,\n            char head_type)\n{"
if marker not in text:
    if "rar_utf16be_to_utf8(" in text:
        raise SystemExit("RAR4 UTF-8 helper exists, but its insertion point is unknown")
    raise SystemExit("unsupported libarchive RAR4 source: read_header marker not found")
if "rar_utf16be_to_utf8(" not in text:
    text = text.replace(marker, helper + marker, 1)

decl = "  char *newptr;\n  size_t newsize;\n"
if "int filename_is_utf16be = 0;" not in text:
    if text.count(decl) != 1:
        raise SystemExit("unsupported libarchive RAR4 source: local declaration marker mismatch")
    text = text.replace(
        decl,
        decl + "  int filename_is_utf16be = 0;\n  int filename_is_utf8 = 0;\n",
        1,
    )
elif "int filename_is_utf8 = 0;" not in text:
    text = text.replace(
        "  int filename_is_utf16be = 0;\n",
        "  int filename_is_utf16be = 0;\n  int filename_is_utf8 = 0;\n",
        1,
    )

old_unicode = '''      /* Decoded unicode form is UTF-16BE, so we have to update a string
       * conversion object for it. */
      if (rar->sconv_utf16be == NULL) {
        rar->sconv_utf16be = archive_string_conversion_from_charset(
           &a->archive, "UTF-16BE", 1);
        if (rar->sconv_utf16be == NULL)
          return (ARCHIVE_FATAL);
      }
      fn_sconv = rar->sconv_utf16be;

      strp = filename;
      while (memcmp(strp, "\\x00\\x00", 2))
      {
        if (!memcmp(strp, "\\x00\\\\", 2))
          *(strp + 1) = '/';
        strp += 2;
      }
'''
new_unicode = '''      /*
       * filename_size includes the first byte of the UTF-16 terminator.
       * Keep the decoded UTF-16BE bytes intact for split-volume matching;
       * convert to UTF-8 only when assigning the archive entry pathname.
       */
      filename_is_utf16be = 1;
'''
if old_unicode in text:
    text = text.replace(old_unicode, new_unicode, 1)
elif "filename_is_utf16be = 1;" not in text:
    raise SystemExit("unsupported libarchive RAR4 source: UTF-16BE conversion block mismatch")

old_utf8 = '''      /*
       * If FHD_UNICODE is set but no unicode data, this file name form
       * is UTF-8, so we have to update a string conversion object for
       * it accordingly.
       */
      if (rar->sconv_utf8 == NULL) {
        rar->sconv_utf8 = archive_string_conversion_from_charset(
           &a->archive, "UTF-8", 1);
        if (rar->sconv_utf8 == NULL)
          return (ARCHIVE_FATAL);
      }
      fn_sconv = rar->sconv_utf8;
'''
new_utf8 = '''      /*
       * If FHD_UNICODE is set but no unicode data, the filename is already
       * UTF-8. Keep it out of the locale-dependent conversion path.
       */
      filename_is_utf8 = 1;
'''
if old_utf8 in text:
    text = text.replace(old_utf8, new_utf8, 1)
elif "filename_is_utf8 = 1;" not in text:
    raise SystemExit("unsupported libarchive RAR4 source: UTF-8 filename branch mismatch")

old_path = "  if (archive_entry_copy_pathname_l(entry, filename, filename_size, fn_sconv))\n"
new_path = '''  if (filename_is_utf16be)
  {
    char *utf8_filename = NULL;
    int conversion_result = rar_utf16be_to_utf8(
        (const unsigned char *)filename, filename_size - 1, &utf8_filename);

    if (conversion_result != 0)
    {
      if (conversion_result == -2)
      {
        archive_set_error(&a->archive, ENOMEM,
                          "Can't allocate memory for UTF-8 pathname");
        return (ARCHIVE_FATAL);
      }
      archive_set_error(&a->archive, ARCHIVE_ERRNO_FILE_FORMAT,
                        "Invalid UTF-16BE pathname in RAR file");
      return (ARCHIVE_WARN);
    }
    archive_entry_set_pathname_utf8(entry, utf8_filename);
    free(utf8_filename);
  }
  else if (filename_is_utf8)
    archive_entry_set_pathname_utf8(entry, filename);
  else if (archive_entry_copy_pathname_l(entry, filename, filename_size, fn_sconv))
'''
if old_path in text:
    text = text.replace(old_path, new_path, 1)
elif "rar_utf16be_to_utf8(" not in text[text.find("archive_entry_update_pathname_utf8")-500:]:
    raise SystemExit("unsupported libarchive RAR4 source: pathname assignment marker mismatch")

source.write_text(text, encoding="utf-8")
print("Applied locale-independent RAR4 UTF-8 pathname fix.")
