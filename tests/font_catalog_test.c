/* Focused tests for external font catalogue symlink handling. */
#define _XOPEN_SOURCE 700
#include "font_catalog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <limits.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static int fail(const char *message)
{
    fprintf(stderr, "font catalogue test: %s\n", message);
    return 1;
}

int main(int argc, char **argv)
{
    char root[] = "/tmp/ermreader-font-catalog.XXXXXX";
    char linked_font[PATH_MAX] = {0}, broken_font[PATH_MAX] = {0};
    char directory_loop[PATH_MAX] = {0}, missing_target[PATH_MAX] = {0};
    char *directory;
    const char *family, *path;
    int result = 1;

    if (argc != 2)
        return fail("expected path to a readable TTF or OTF fixture");

    directory = mkdtemp(root);
    if (!directory)
        return fail("could not create temporary directory");

    if (snprintf(linked_font, sizeof(linked_font), "%s/linked.TTF", directory)
            >= (int)sizeof(linked_font)
        || snprintf(broken_font, sizeof(broken_font), "%s/broken.ttf", directory)
            >= (int)sizeof(broken_font)
        || snprintf(directory_loop, sizeof(directory_loop), "%s/loop", directory)
            >= (int)sizeof(directory_loop)
        || snprintf(missing_target, sizeof(missing_target), "%s/missing-target.ttf", directory)
            >= (int)sizeof(missing_target)) {
        fail("temporary path is too long");
        goto done;
    }

    if (symlink(argv[1], linked_font)) {
        fail("could not create font-file symlink");
        goto done;
    }
    if (symlink("missing-target.ttf", broken_font)) {
        fail("could not create broken-font symlink");
        goto done;
    }
    if (symlink(directory, directory_loop)) {
        fail("could not create directory-loop symlink");
        goto done;
    }

    if (ermreader_font_catalog_scan(directory)) {
        fail("catalogue scan failed");
        goto done;
    }
    if (ermreader_font_catalog_count() != 1) {
        fail("expected exactly one face; broken links and directory symlinks must be skipped");
        goto done;
    }

    family = ermreader_font_catalog_family(0);
    path = ermreader_font_catalog_path(0);
    if (!family || !*family) {
        fail("font metadata was not read through the symlink");
        goto done;
    }
    if (!path || strcmp(path, linked_font)) {
        fail("catalogue did not preserve the configured symlink path");
        goto done;
    }

    printf("PASS: font catalogue follows readable font-file symlinks without traversing directory symlinks\n");
    result = 0;

done:
    ermreader_font_catalog_scan(NULL);
    if (directory_loop[0]) unlink(directory_loop);
    if (broken_font[0]) unlink(broken_font);
    if (linked_font[0]) unlink(linked_font);
    rmdir(directory);
    return result;
}
