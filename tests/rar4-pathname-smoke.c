#include <archive.h>
#include <archive_entry.h>

#include <stdio.h>
#include <string.h>

int
main(int argc, char **argv)
{
  struct archive *a;
  struct archive_entry *entry;
  const char *pathname;
  int result;

  if (argc != 3) {
    fprintf(stderr, "usage: %s ARCHIVE EXPECTED_UTF8_PATHNAME\n", argv[0]);
    return 2;
  }

  a = archive_read_new();
  if (a == NULL) {
    fprintf(stderr, "cannot allocate archive reader\n");
    return 2;
  }

  archive_read_support_format_rar(a);
  result = archive_read_open_filename(a, argv[1], 10240);
  if (result != ARCHIVE_OK) {
    fprintf(stderr, "cannot open RAR archive: %s\n",
            archive_error_string(a) ? archive_error_string(a) : "unknown error");
    archive_read_free(a);
    return 1;
  }

  result = archive_read_next_header(a, &entry);
  if (result != ARCHIVE_OK) {
    fprintf(stderr, "cannot read RAR header (status %d): %s\n", result,
            archive_error_string(a) ? archive_error_string(a) : "unknown error");
    archive_read_free(a);
    return 1;
  }

  pathname = archive_entry_pathname_utf8(entry);
  if (pathname == NULL || strcmp(pathname, argv[2]) != 0) {
    fprintf(stderr, "unexpected UTF-8 pathname: %s\n",
            pathname ? pathname : "(null)");
    archive_read_free(a);
    return 1;
  }

  archive_read_free(a);
  return 0;
}
