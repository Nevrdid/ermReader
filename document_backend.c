/* ermReader MuPDF document backend.
 * SPDX-License-Identifier: AGPL-3.0-only
 * This backend is part of the combined ermReader application; see LICENSE.
 * ermReader backend/interface additions: Copyright (C) 2026 ermReader contributors.
 */
/* document_backend.c - see document_backend.h. */
#define _XOPEN_SOURCE 700
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <strings.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>
#include <mupdf/fitz.h>
#include "document_backend.h"
#include "document_backend_internal.h"
#include "font_catalog.h"
#include "ermreader.h"


static fz_context *g_ctx;
static fz_context *g_ui_ctx;

fz_context *db_ui_context(void)
{
    return g_ui_ctx;
}
static int   g_refs;
static size_t g_store = 32u << 20;
static int   g_aa = 8;
static char *g_reading_font;
static char *g_font_dir;
static int g_font_catalog_scanned;

static void load_user_css(fz_context *ctx);
static int alloc_page_metadata(int count, unsigned char **errors,
	unsigned char **warnings, fz_rect **bounds, unsigned char **bounds_valid);
static void free_page_metadata(unsigned char **errors,
	unsigned char **warnings, fz_rect **bounds, unsigned char **bounds_valid);

static double db_monotonic_seconds(void)
{
	struct timespec ts;
	if (clock_gettime(CLOCK_MONOTONIC, &ts))
		return 0.0;
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1000000000.0;
}

static int scan_font_catalog(void)
{
    int result = ermreader_font_catalog_scan(g_font_dir);
    if (result == 0)
        g_font_catalog_scanned = 1;
    return result;
}

static const char *builtin_css_family(const char *font)
{
    if (!font) return NULL;
    if (!strcmp(font, "serif") || !strcasecmp(font, "Charis SIL")) return "serif";
    if (!strcmp(font, "sans-serif") || !strcasecmp(font, "Helvetica")) return "sans-serif";
    if (!strcmp(font, "monospace") || !strcasecmp(font, "Courier")) return "monospace";
    return NULL;
}
int db_configure_font_dir(const char *directory)
{
    const char *chosen = directory, *env = getenv("ERMREADER_FONT_DIR");
    char fallback[4096];
    struct stat st;

    if (!chosen || !*chosen) {
        if (env && *env)
            chosen = env;
        else {
            const char *data = ErmReader_GetDataDirectory();
            if (!data) {
                free(g_font_dir);
                g_font_dir = NULL;
                g_font_catalog_scanned = 0;
                return 0;
            }
            if (snprintf(fallback, sizeof(fallback), "%s/fonts", data)
                >= (int)sizeof(fallback))
                return -1;
            chosen = fallback;
            if (mkdir(chosen, 0700) && errno != EEXIST) {
                fprintf(stderr, "ermReader: warning: cannot create default font directory '%s': %s\n",
                    chosen, strerror(errno));
                free(g_font_dir);
                g_font_dir = NULL;
                g_font_catalog_scanned = 0;
                return 0;
            }
        }
    }
    if (stat(chosen, &st) || !S_ISDIR(st.st_mode) || access(chosen, R_OK | X_OK))
        return -1;
    {
        char *resolved = realpath(chosen, NULL);
        if (!resolved)
            return -1;
        if (!g_font_dir || strcmp(g_font_dir, resolved))
            g_font_catalog_scanned = 0;
        free(g_font_dir);
        g_font_dir = resolved;
    }
    return 0;
}

int db_scan_font_catalog(void)
{
    return scan_font_catalog();
}
void db_print_fonts(void)
{
    size_t i, j;
    puts("Built-in reading fonts:");
    puts("  serif       Charis SIL (SIL International)");
    puts("  sans-serif  Helvetica (Base-14; URW Nimbus Sans equivalent)");
    puts("  monospace   Courier (Base-14; URW Nimbus Mono PS equivalent)");
    puts("");
    puts("External font families:");
    for (i = 0; i < ermreader_font_catalog_count(); i++) {
        const char *family = ermreader_font_catalog_family(i);
        int seen = 0, styles[4] = {0,0,0,0};
        for (j = 0; j < i; j++)
            if (!strcasecmp(ermreader_font_catalog_family(j), family)) { seen = 1; break; }
        if (seen) continue;
        for (j = 0; j < ermreader_font_catalog_count(); j++) {
            int bold, italic;
            if (strcasecmp(ermreader_font_catalog_family(j), family)) continue;
            bold = ermreader_font_catalog_weight(j) >= 600;
            italic = ermreader_font_catalog_italic(j);
            styles[(bold ? 1 : 0) + (italic ? 2 : 0)] = 1;
        }
        printf("  %s\n    Styles:", family);
        if (styles[0]) printf(" Regular");
        if (styles[1]) printf("%sBold", styles[0] ? "," : " ");
        if (styles[2]) printf("%sItalic", (styles[0] || styles[1]) ? "," : " ");
        if (styles[3]) printf("%sBold Italic", (styles[0] || styles[1] || styles[2]) ? "," : " ");
        putchar('\n');
    }
    if (!ermreader_font_catalog_count()) puts("  (none found)");
    puts("");
    puts("Select a built-in alias or family name with -font=<name>.");
    puts("A specific file can also be selected with -font=/path/to/font.ttf");
    if (g_font_dir) printf("Font directory: %s\n", g_font_dir);
    else puts("Font directory: unavailable; built-in fonts remain available");
}

int db_configure_font(const char *font)
{
    char *copy = NULL;

    if (font && *font) {
        struct stat st;
        if (builtin_css_family(font)) {
            copy = strdup(font);
        } else {
            copy = realpath(font, NULL);
            if (copy) {
                if (stat(copy, &st) || !S_ISREG(st.st_mode) || access(copy, R_OK)) {
                    free(copy);
                    return -1;
                }
            } else {
                if (!g_font_dir && db_configure_font_dir(NULL))
                    return -1;
                if ((!g_font_catalog_scanned && scan_font_catalog())
                    || !ermreader_font_catalog_has_family(font))
                    return -1;
                copy = strdup(font);
            }
        }
        if (!copy)
            return -1;
    }
    free(g_reading_font);
    g_reading_font = copy;
    /* The live context uses the same stylesheet path as initial setup. */
    if (g_ctx)
        load_user_css(g_ctx);
    return 0;
}

const char *db_get_reading_font(void)
{
	return g_reading_font;
}

int db_cycle_reading_font(int direction)
{
	static const char *builtins[] = { "serif", "sans-serif", "monospace" };
	const char **families;
	size_t count = 3, i, j;
	int current = 0;
	if (!g_font_catalog_scanned) {
        if (!g_font_dir)
            (void)db_configure_font_dir(NULL);
        if (g_font_dir && scan_font_catalog())
            return -1;
        g_font_catalog_scanned = 1;
    }
	families = malloc((ermreader_font_catalog_count() + 3) * sizeof(*families));
	if (!families)
		return -1;
	for (i = 0; i < 3; i++)
		families[i] = builtins[i];
	for (i = 0; i < ermreader_font_catalog_count(); i++) {
		const char *name = ermreader_font_catalog_family(i);
		for (j = 0; j < count; j++)
			if (!strcasecmp(name, families[j]))
				break;
		if (j == count)
			families[count++] = name;
	}
	if (g_reading_font) {
		for (i = 0; i < count; i++)
			if (!strcasecmp(g_reading_font, families[i])) {
				current = (int)i;
				break;
			}
	}
	current = (current + (direction < 0 ? (int)count - 1 : 1)) % (int)count;
	i = (size_t)current;
	{
		int result = db_configure_font(families[i]);
		free(families);
		return result;
	}
}

/* Convert an absolute filesystem path to a file URI suitable for CSS. */
static char *font_file_uri(const char *path)
{
	static const char hex[] = "0123456789ABCDEF";
	size_t i, n = strlen(path), out = 0;
	char *uri = malloc(7 + n * 3 + 1);

	if (!uri)
		return NULL;
	memcpy(uri, "file://", 7);
	out = 7;
	for (i = 0; i < n; ++i)
	{
		unsigned char ch = (unsigned char)path[i];
		if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')
			|| (ch >= '0' && ch <= '9') || ch == '/' || ch == '-'
			|| ch == '_' || ch == '.' || ch == '~')
			uri[out++] = (char)ch;
		else
		{
			uri[out++] = '%';
			uri[out++] = hex[ch >> 4];
			uri[out++] = hex[ch & 15];
		}
	}
	uri[out] = 0;
	return uri;
}

/* Optional user CSS is combined with the selected reading font. The selected
 * family is appended with !important so it takes precedence over publication
 * styling; MuPDF still supplies glyph fallback for characters it lacks. */
static char *build_user_css(void)
{
	const char *path = getenv("ERMREADER_USER_CSS");
	FILE *file = NULL;
	long length = 0;
	char *user_css = NULL, *font_css = NULL, *combined = NULL, *uri = NULL;
	size_t font_len = 0, total = 0;

	if (path && *path)
	{
		file = fopen(path, "rb");
		if (!file)
			fprintf(stderr, "ermReader: cannot open user CSS '%s': %s\n", path, strerror(errno));
		else if (fseek(file, 0, SEEK_END) || (length = ftell(file)) < 0 || length > (1 << 20))
			fprintf(stderr, "ermReader: ignoring invalid or oversized user CSS '%s'\n", path);
		else
		{
			rewind(file);
			user_css = malloc((size_t)length + 1);
			if (user_css && fread(user_css, 1, (size_t)length, file) == (size_t)length)
				user_css[length] = 0;
			else
			{
				fprintf(stderr, "ermReader: cannot read user CSS '%s'\n", path);
				free(user_css);
				user_css = NULL;
				length = 0;
			}
		}
		if (file)
			fclose(file);
	}
	if (g_reading_font)
	{
		if (builtin_css_family(g_reading_font))
		{
			font_len = strlen(g_reading_font) + 64;
			font_css = malloc(font_len);
			if (font_css)
				snprintf(font_css, font_len,
					"\n* { font-family: \"%s\" !important; }\n", builtin_css_family(g_reading_font));
		}
        else
        {
            size_t fi, cap = 1024, used = 0;
            int found = 0;
            font_css = malloc(cap);
            if (font_css) font_css[0] = 0;
            for (fi = 0; font_css && fi < ermreader_font_catalog_count(); fi++) {
                char *face_uri;
                char rule[8192];
                int nr;
                if (strcasecmp(ermreader_font_catalog_family(fi), g_reading_font))
                    continue;
                face_uri = font_file_uri(ermreader_font_catalog_path(fi));
                if (!face_uri)
                    continue;
                /* Use an internal CSS family alias: font metadata must never be
                 * interpolated as CSS syntax. Multiple faces retain their styles. */
                nr = snprintf(rule, sizeof(rule),
                    "@font-face { font-family: \"ermReaderSelected\"; src: url(\"%s\"); font-weight: %d; font-style: %s; }\n",
                    face_uri, ermreader_font_catalog_weight(fi),
                    ermreader_font_catalog_italic(fi) ? "italic" : "normal");
                free(face_uri);
                if (nr <= 0 || (size_t)nr >= sizeof(rule))
                    continue;
                if (used + (size_t)nr + 96 > cap) {
                    size_t next = cap * 2 + (size_t)nr + 96;
                    char *grown = realloc(font_css, next);
                    if (!grown) { free(font_css); font_css = NULL; break; }
                    font_css = grown;
                    cap = next;
                }
                memcpy(font_css + used, rule, (size_t)nr);
                used += (size_t)nr;
                font_css[used] = 0;
                found = 1;
            }
            if (font_css && found) {
                const char *selection = "* { font-family: \"ermReaderSelected\" !important; }\n";
                size_t length = strlen(selection);
                if (used + length + 1 > cap) {
                    char *grown = realloc(font_css, used + length + 1);
                    if (grown) { font_css = grown; cap = used + length + 1; }
                    else { free(font_css); font_css = NULL; }
                }
                if (font_css) {
                    memcpy(font_css + used, selection, length + 1);
                    used += length;
                }
            } else if (font_css) {
                /* A direct file path is not present in the catalogue. */
                uri = font_file_uri(g_reading_font);
                if (uri) {
                    char rule[8192];
                    int nr = snprintf(rule, sizeof(rule),
                        "@font-face { font-family: \"ermReaderSelected\"; src: url(\"%s\"); font-weight: normal; font-style: normal; }\n"
                        "* { font-family: \"ermReaderSelected\" !important; }\n", uri);
                    if (nr > 0 && (size_t)nr < sizeof(rule)) {
                        if (used + (size_t)nr + 1 > cap) {
                            char *grown = realloc(font_css, used + (size_t)nr + 1);
                            if (grown) { font_css = grown; cap = used + (size_t)nr + 1; }
                            else { free(font_css); font_css = NULL; }
                        }
                        if (font_css) {
                            memcpy(font_css + used, rule, (size_t)nr + 1);
                            used += (size_t)nr;
                        }
                    }
                }
            }
        }
		if (!font_css)
			fprintf(stderr, "ermReader: could not construct selected font stylesheet\n");
	}
	if (user_css || font_css)
	{
		total = (user_css ? (size_t)length : 0) + (font_css ? strlen(font_css) : 0) + 2;
		combined = malloc(total);
		if (combined)
		{
			size_t used = 0;
			if (user_css)
			{
				memcpy(combined, user_css, (size_t)length);
				used = (size_t)length;
			}
			if (font_css)
			{
				if (used)
					combined[used++] = '\n';
				memcpy(combined + used, font_css, strlen(font_css));
				used += strlen(font_css);
			}
			combined[used] = 0;

		}
		else
			fprintf(stderr, "ermReader: out of memory combining user CSS and reading font\n");
	}
	free(user_css);
	free(font_css);
	free(uri);
	return combined;
}

static void load_user_css(fz_context *ctx)
{
	char *css = build_user_css();
	fz_try(ctx)
		fz_set_user_css(ctx, css);
	fz_catch(ctx)
		fprintf(stderr, "ermReader: cannot apply user/reading font CSS: %s\n", fz_caught_message(ctx));
	free(css);
}

void db_configure(size_t store_bytes, int aa_bits)
{
	if (store_bytes)
		g_store = store_bytes;
	if (aa_bits >= 0 && aa_bits <= 8)
		g_aa = aa_bits;
}

static fz_context *ctx_acquire(void)
{
	if (!g_ctx)
	{
		fz_context *c = fz_new_context(NULL, NULL, g_store);
		fz_context *ui;
		if (!c) return NULL;
		fz_try(c)
		{
			fz_register_document_handlers(c);
			fz_set_aa_level(c, g_aa);
			load_user_css(c);
		}
		fz_catch(c)
		{
			fz_drop_context(c);
			return NULL;
		}
		/* Treat -cache as the combined store budget. Reserve one eighth for
		 * UI text and leave the remaining seven eighths for document work. */
		{
			size_t ui_store = g_store / 8;
			if (ui_store < (1u << 20))
				ui_store = 1u << 20;
			ui = fz_new_context(NULL, NULL, ui_store);
		}
		if (!ui) {
			fz_drop_context(c);
			return NULL;
		}
		fz_try(ui)
		{
			fz_register_document_handlers(ui);
			fz_set_aa_level(ui, g_aa);
		}
		fz_catch(ui)
		{
			fz_drop_context(ui);
			fz_drop_context(c);
			return NULL;
		}
		g_ctx = c;
		g_ui_ctx = ui;
	}
	g_refs++;
	return g_ctx;
}

static void ctx_release(void)
{
	if (--g_refs <= 0 && g_ctx)
	{
		fz_drop_context(g_ctx);
		g_ctx = NULL;
		if (g_ui_ctx) fz_drop_context(g_ui_ctx);
		g_ui_ctx = NULL;
		g_refs = 0;
	}
}

static int uri_hex_digit(unsigned char c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

static char *uri_to_path(const char *u)
{
	size_t n = strlen(u), i, o = 0;
	char *r = malloc(n + 1);
	if (!r)
		return NULL;
	if (!strncmp(u, "file://", 7))
		u += 7;
	else if (!strncmp(u, "file:", 5))
		u += 5;
	else {
		memcpy(r, u, n + 1);
		return r;
	}
	n = strlen(u);
	for (i = 0; i < n; i++) {
		if (u[i] == '%' && i + 2 < n) {
			int hi = uri_hex_digit((unsigned char)u[i + 1]);
			int lo = uri_hex_digit((unsigned char)u[i + 2]);
			if (hi >= 0 && lo >= 0) {
				int value = (hi << 4) | lo;
				if (value == 0) {
					free(r);
					return NULL;
				}
				r[o++] = (char)value;
				i += 2;
				continue;
			}
		}
		r[o++] = u[i];
	}
	r[o] = 0;
	return r;
}

static void copy_message(char *out, size_t size, const char *message)
{
	if (out && size)
		snprintf(out, size, "%s", message ? message : "unspecified error");
}

db_open_result db_open(const char *path, db_doc **out, char *message, size_t message_size)
{
	db_doc *d;
	char *p;
	fz_context *ctx;
	struct stat st;
	int saved_errno;
	int password_required = 0;
	int tracking_alloc_failed = 0;

	if (out)
		*out = NULL;
	if (message && message_size)
		message[0] = 0;
	if (!path || !out)
	{
		copy_message(message, message_size, "invalid document path");
		return DB_OPEN_INVALID_ARGUMENT;
	}
	p = uri_to_path(path);
	if (!p)
	{
		copy_message(message, message_size, "out of memory while resolving document path");
		return DB_OPEN_NO_MEMORY;
	}
	if (stat(p, &st))
	{
		saved_errno = errno;
		copy_message(message, message_size, strerror(saved_errno));
		free(p);
		if (saved_errno == ENOENT || saved_errno == ENOTDIR)
			return DB_OPEN_NOT_FOUND;
		if (saved_errno == EACCES || saved_errno == EPERM)
			return DB_OPEN_NOT_READABLE;
		return DB_OPEN_IO_ERROR;
	}
	if (!S_ISREG(st.st_mode))
	{
		copy_message(message, message_size, "path is not a regular file");
		free(p);
		return DB_OPEN_NOT_REGULAR;
	}
	if (access(p, R_OK))
	{
		saved_errno = errno;
		copy_message(message, message_size, strerror(saved_errno));
		free(p);
		if (saved_errno == EACCES || saved_errno == EPERM)
			return DB_OPEN_NOT_READABLE;
		if (saved_errno == ENOENT || saved_errno == ENOTDIR)
			return DB_OPEN_NOT_FOUND;
		return DB_OPEN_IO_ERROR;
	}
	ctx = ctx_acquire();
	if (!ctx)
	{
		copy_message(message, message_size, "could not initialise MuPDF");
		free(p);
		return DB_OPEN_BACKEND_ERROR;
	}
	d = calloc(1, sizeof(*d));
	if (!d)
	{
		copy_message(message, message_size, "out of memory allocating document");
		free(p);
		ctx_release();
		return DB_OPEN_NO_MEMORY;
	}
	d->ctx = ctx;
	d->list_page = -1;
	for (int i = 0; i < DB_DISPLAY_LIST_CACHE_SIZE; i++)
		d->list_cache_page[i] = -1;
	fz_var(password_required);
	fz_var(tracking_alloc_failed);
	fz_try(ctx)
	{
		d->doc = fz_open_document(ctx, p);
		if (fz_needs_password(ctx, d->doc))
		{
			password_required = 1;
			fz_throw(ctx, FZ_ERROR_GENERIC, "document requires a password");
		}
		d->reflowable = fz_is_document_reflowable(ctx, d->doc);
		/* Reflowable documents are laid out only after the reader knows its
		 * real viewport. CLI callers request an explicit count separately. */
		if (!d->reflowable) {
			d->page_count = fz_count_pages(ctx, d->doc);
			if (d->page_count <= 0)
				fz_throw(ctx, FZ_ERROR_GENERIC, "document has no pages");
			if (alloc_page_metadata(d->page_count, &d->page_errors,
				&d->page_warning_reported, &d->page_bounds,
				&d->page_bounds_valid))
			{
				tracking_alloc_failed = 1;
				fz_throw(ctx, FZ_ERROR_GENERIC, "out of memory tracking per-page metadata");
			}
		}
	}
	fz_catch(ctx)
	{
		copy_message(message, message_size, fz_caught_message(ctx));
		if (d->doc)
			fz_drop_document(ctx, d->doc);
		free_page_metadata(&d->page_errors, &d->page_warning_reported,
			&d->page_bounds, &d->page_bounds_valid);
		free(d->applied_style_css);
		free(d);
		free(p);
		ctx_release();
		if (password_required)
			return DB_OPEN_PASSWORD_REQUIRED;
		if (tracking_alloc_failed)
			return DB_OPEN_NO_MEMORY;
		return DB_OPEN_INVALID_DOCUMENT;
	}
	free(p);
	*out = d;
	return DB_OPEN_OK;
}

int db_page_has_warnings(db_doc *d, int page)
{
	return d && page >= 0 && page < d->page_count && d->page_errors[page];
}

int db_take_page_warning(db_doc *d, int page)
{
	if (!db_page_has_warnings(d, page) || d->page_warning_reported[page])
		return 0;
	d->page_warning_reported[page] = 1;
	return 1;
}

const char *db_error_message(db_doc *d)
{
	return d && d->last_error[0] ? d->last_error : "unspecified MuPDF rendering error";
}

void db_set_error(db_doc *d, const char *message)
{
	if (d)
		snprintf(d->last_error, sizeof(d->last_error), "%s",
			message ? message : "unspecified MuPDF error");
}

static void drop_list(db_doc *d)
{
	int i;

	for (i = 0; i < DB_DISPLAY_LIST_CACHE_SIZE; i++) {
		if (d->list_cache[i])
			fz_drop_display_list(d->ctx, d->list_cache[i]);
		d->list_cache[i] = NULL;
		d->list_cache_page[i] = -1;
		d->list_cache_used[i] = 0;
	}
	d->list = NULL;
	d->list_page = -1;
	d->list_cache_clock = 0;
}

void db_close(db_doc *d)
{
	if (!d)
		return;
	drop_list(d);
	fz_drop_document(d->ctx, d->doc);
	free_page_metadata(&d->page_errors, &d->page_warning_reported,
		&d->page_bounds, &d->page_bounds_valid);
	free(d->applied_style_css);
	free(d);
	ctx_release();
}

/* Keep the four per-page metadata arrays under one ownership contract. */
static void free_page_metadata(unsigned char **errors,
	unsigned char **warnings, fz_rect **bounds, unsigned char **bounds_valid)
{
	free(*errors);
	free(*warnings);
	free(*bounds);
	free(*bounds_valid);
	*errors = NULL;
	*warnings = NULL;
	*bounds = NULL;
	*bounds_valid = NULL;
}

/* Allocate per-page metadata transactionally; leave every output NULL on failure. */
static int alloc_page_metadata(int count, unsigned char **errors,
	unsigned char **warnings, fz_rect **bounds, unsigned char **bounds_valid)
{
	*errors = calloc((size_t)count, 1);
	*warnings = calloc((size_t)count, 1);
	*bounds = calloc((size_t)count, sizeof(**bounds));
	*bounds_valid = calloc((size_t)count, 1);
	if (*errors && *warnings && *bounds && *bounds_valid)
		return 0;

	free_page_metadata(errors, warnings, bounds, bounds_valid);
	return -1;
}

int db_page_count(db_doc *d)
{
	return d ? d->page_count : 0;
}

/* Explicitly paginate and count a reflowable document for headless commands.
 * The reader instead calls db_layout() with its actual viewport dimensions. */
int db_count_pages(db_doc *d)
{
	fz_context *ctx;
	unsigned char *errors = NULL, *warnings = NULL, *bounds_valid = NULL;
	fz_rect *bounds = NULL;
	int count = 0, ok = 1;

	if (!d)
		return -1;
	if (d->page_count > 0)
		return d->page_count;

	ctx = d->ctx;
	fz_var(count);
	fz_var(errors);
	fz_var(warnings);
	fz_var(bounds);
	fz_var(bounds_valid);
	fz_try(ctx)
	{
		if (d->reflowable)
			fz_layout_document(ctx, d->doc, 595, 842, 12);
		count = fz_count_pages(ctx, d->doc);
		if (count <= 0)
			fz_throw(ctx, FZ_ERROR_GENERIC, "document has no pages");
		if (alloc_page_metadata(count, &errors, &warnings, &bounds,
			&bounds_valid))
			fz_throw(ctx, FZ_ERROR_GENERIC, "out of memory tracking per-page metadata");
	}
	fz_catch(ctx)
	{
		db_set_error(d, fz_caught_message(ctx));
		ok = 0;
	}
	if (!ok)
	{
		free_page_metadata(&errors, &warnings, &bounds, &bounds_valid);
		return -1;
	}
	d->page_count = count;
	d->page_errors = errors;
	d->page_warning_reported = warnings;
	d->page_bounds = bounds;
	d->page_bounds_valid = bounds_valid;
	d->last_error[0] = 0;
	return count;
}

int db_is_reflowable(db_doc *d)
{
	return d ? d->reflowable : 0;
}

/* Re-layout reflowable documents for the current logical viewport. The
 * bookmark preserves the reader's position across pagination changes.
 * Fixed-layout documents (PDF, images, etc.) are deliberately unchanged. */
int db_layout(db_doc *d, int *page, float width, float height, float em)
{
	fz_context *ctx;
	fz_bookmark bookmark = 0;
	fz_location old_location, location;
	unsigned char *errors = NULL, *warnings = NULL, *bounds_valid = NULL;
	fz_rect *bounds = NULL;
	char *style_css = NULL;
	int old_page, old_chapter_pages = 0;
	int new_count = 0, new_page = 0, ok = 1;
	int debug_timing = getenv("ERMREADER_DEBUG_LAYOUT") != NULL;
	double timing_start = 0.0, timing_bookmark = 0.0;
	double timing_css = 0.0, timing_style = 0.0, timing_layout = 0.0;
	double timing_count = 0.0, timing_metadata = 0.0, timing_restore = 0.0;

	if (!d || !page || !isfinite(width) || !isfinite(height) || !isfinite(em)
		|| width <= 0 || height <= 0 || em <= 0)
		return -1;
	if (!d->reflowable)
		return 0;

	ctx = d->ctx;
	if (debug_timing)
		timing_start = db_monotonic_seconds();
	old_page = *page;
	if (old_page < 0) old_page = 0;
	if (d->page_count > 0 && old_page >= d->page_count)
		old_page = d->page_count - 1;
	/* Any cached display list and page geometry belong to the old layout. */
	drop_list(d);
	fz_var(bookmark);
	fz_var(old_location);
	fz_var(location);
	fz_var(new_count);
	fz_var(new_page);
	fz_var(errors);
	fz_var(warnings);
	fz_var(bounds);
	fz_var(bounds_valid);
	fz_var(style_css);
	fz_try(ctx)
	{
		old_location = fz_make_location(-1, -1);
		if (d->page_count > 0) {
			/* A layout switch changes pagination. Reusing the bookmark from
			 * the last user-selected page avoids snapping to each new page's
			 * start and progressively drifting through the chapter. */
			if (d->reflow_bookmark_valid
				&& old_page == d->reflow_bookmark_page) {
				old_location = d->reflow_location;
				old_chapter_pages = d->reflow_chapter_pages;
				bookmark = d->reflow_bookmark;
			} else {
				old_location = fz_location_from_page_number(ctx, d->doc, old_page);
				if (old_location.chapter >= 0) {
					old_chapter_pages = fz_count_chapter_pages(ctx, d->doc, old_location.chapter);
					bookmark = fz_make_bookmark(ctx, d->doc, old_location);
					d->reflow_location = old_location;
					d->reflow_chapter_pages = old_chapter_pages;
					d->reflow_bookmark = bookmark;
					d->reflow_bookmark_page = old_page;
					d->reflow_bookmark_valid = 1;
				}
			}
		}
		if (debug_timing)
			timing_bookmark = db_monotonic_seconds();
		/* MuPDF's EPUB style callback invalidates parsed chapter data. Only
		 * apply the stylesheet when its effective contents actually change;
		 * viewport, rotation, spread and font-size relayouts should reuse the
		 * already parsed chapters. The bookmark was made before any style change. */
		style_css = build_user_css();
		if (debug_timing)
			timing_css = db_monotonic_seconds();
		if (!d->style_applied
			|| (!!style_css != !!d->applied_style_css)
			|| (style_css && strcmp(style_css, d->applied_style_css))) {
			fz_style_document(ctx, d->doc, 1, style_css);
			free(d->applied_style_css);
			d->applied_style_css = style_css ? strdup(style_css) : NULL;
			if (style_css && !d->applied_style_css)
				fz_throw(ctx, FZ_ERROR_GENERIC, "out of memory caching EPUB stylesheet");
			d->style_applied = 1;
		}
		if (debug_timing)
			timing_style = db_monotonic_seconds();
		fz_layout_document(ctx, d->doc, width, height, em);
		if (debug_timing)
			timing_layout = db_monotonic_seconds();
		new_count = fz_count_pages(ctx, d->doc);
		if (debug_timing)
			timing_count = db_monotonic_seconds();
		if (new_count <= 0)
			fz_throw(ctx, FZ_ERROR_GENERIC, "reflowable document has no pages");
		if (alloc_page_metadata(new_count, &errors, &warnings, &bounds,
			&bounds_valid))
			fz_throw(ctx, FZ_ERROR_GENERIC, "out of memory updating layout metadata");
		if (debug_timing)
			timing_metadata = db_monotonic_seconds();
		new_page = 0;
		if (old_location.chapter >= 0) {
			location = fz_lookup_bookmark(ctx, d->doc, bookmark);
			new_page = fz_page_number_from_location(ctx, d->doc, location);
		}
		/* EPUB bookmarks point into parsed HTML flow nodes. A stylesheet
		 * change discards those nodes, so the bookmark cannot be resolved
		 * against the rebuilt chapter HTML. Preserve the same chapter and
		 * relative position within it as a stable fallback. */
		if (new_page < 0 && old_location.chapter >= 0) {
			int chapters = fz_count_chapters(ctx, d->doc);
			int chapter = old_location.chapter;
			if (chapter >= chapters)
				chapter = chapters - 1;
			if (chapter >= 0) {
				int chapter_pages = fz_count_chapter_pages(ctx, d->doc, chapter);
				if (chapter_pages > 0) {
					int chapter_page = 0;
					if (old_chapter_pages > 1 && chapter_pages > 1)
						chapter_page = (int)(((double)old_location.page
							/ (old_chapter_pages - 1)) * (chapter_pages - 1) + 0.5);
					if (chapter_page >= chapter_pages)
						chapter_page = chapter_pages - 1;
					location = fz_make_location(chapter, chapter_page);
					new_page = fz_page_number_from_location(ctx, d->doc, location);
				}
			}
		}
		if (debug_timing)
			timing_restore = db_monotonic_seconds();
	}
	fz_catch(ctx)
	{
		db_set_error(d, fz_caught_message(ctx));
		ok = 0;
	}
	if (debug_timing) {
		double finished = db_monotonic_seconds();
		fprintf(stderr,
			"ermReader layout timing: ok=%d old_page=%d new_pages=%d "
			"viewport=%.0fx%.0f em=%.2f bookmark=%.2fms css=%.2fms "
			"style=%.2fms layout=%.2fms count=%.2fms metadata=%.2fms "
			"restore=%.2fms total=%.2fms\n",
			ok, old_page, new_count, width, height, em,
			timing_bookmark ? (timing_bookmark - timing_start) * 1000.0 : -1.0,
			timing_css && timing_bookmark ? (timing_css - timing_bookmark) * 1000.0 : -1.0,
			timing_style && timing_css ? (timing_style - timing_css) * 1000.0 : -1.0,
			timing_layout && timing_style ? (timing_layout - timing_style) * 1000.0 : -1.0,
			timing_count && timing_layout ? (timing_count - timing_layout) * 1000.0 : -1.0,
			timing_metadata && timing_count ? (timing_metadata - timing_count) * 1000.0 : -1.0,
			timing_restore && timing_metadata ? (timing_restore - timing_metadata) * 1000.0 : -1.0,
			(finished - timing_start) * 1000.0);
	}
	free(style_css);
	style_css = NULL;
	if (!ok)
	{
		free_page_metadata(&errors, &warnings, &bounds, &bounds_valid);
		return -1;
	}

	free_page_metadata(&d->page_errors, &d->page_warning_reported,
		&d->page_bounds, &d->page_bounds_valid);
	d->page_errors = errors;
	d->page_warning_reported = warnings;
	d->page_bounds = bounds;
	d->page_bounds_valid = bounds_valid;
	d->page_count = new_count;
	if (new_page < 0) new_page = 0;
	if (new_page >= new_count) new_page = new_count - 1;
	*page = new_page;
	if (d->reflow_bookmark_valid)
		d->reflow_bookmark_page = new_page;
	d->last_error[0] = 0;
	return new_count;
}

static int ensure_bounds(db_doc *d, int pageno, fz_page **loaded_page)
{
	fz_context *ctx = d->ctx;
	fz_page *page = NULL;
	fz_rect bounds;
	int ok = 1;

	if (loaded_page)
		*loaded_page = NULL;
	if (pageno < 0 || pageno >= d->page_count)
	{
		db_set_error(d, "page index is out of range");
		return -1;
	}
	if (d->page_bounds_valid[pageno])
	{
		d->bounds = d->page_bounds[pageno];
		return 0;
	}
	fz_var(page);
	fz_var(bounds);
	fz_try(ctx)
	{
		page = fz_load_page(ctx, d->doc, pageno);
		bounds = fz_bound_page(ctx, page);
		if (!isfinite(bounds.x0) || !isfinite(bounds.y0)
			|| !isfinite(bounds.x1) || !isfinite(bounds.y1)
			|| bounds.x1 <= bounds.x0 || bounds.y1 <= bounds.y0)
			fz_throw(ctx, FZ_ERROR_GENERIC, "page has empty or invalid bounds");
		/* A caller building the display list can reuse this page object. */
		if (loaded_page) {
			*loaded_page = page;
			page = NULL;
		}
	}
	fz_always(ctx)
	{
		if (page) fz_drop_page(ctx, page);
	}
	fz_catch(ctx)
	{
		db_set_error(d, fz_caught_message(ctx));
		ok = 0;
	}
	if (!ok)
		return -1;
	d->page_bounds[pageno] = bounds;
	d->page_bounds_valid[pageno] = 1;
	d->bounds = bounds;
	d->last_error[0] = 0;
	return 0;
}

static int ensure_page(db_doc *d, int pageno)
{
	fz_context *ctx = d->ctx;
	fz_page *page = NULL;
	fz_display_list *list = NULL;
	fz_device *dev = NULL;
	fz_cookie cookie = { 0 };
	unsigned long long oldest;
	int i, slot = -1, ok = 1;

	if (pageno < 0 || pageno >= d->page_count)
	{
		db_set_error(d, "page index is out of range");
		return -1;
	}
	if (d->list && d->list_page == pageno)
		return 0;

	/* Reuse either cached spread page before loading page geometry. */
	for (i = 0; i < DB_DISPLAY_LIST_CACHE_SIZE; i++) {
		if (d->list_cache[i] && d->list_cache_page[i] == pageno) {
			d->list = d->list_cache[i];
			d->list_page = pageno;
			d->list_cache_used[i] = ++d->list_cache_clock;
			return 0;
		}
	}

	/* On a bounds-cache miss, keep the loaded page for display-list creation. */
	if (ensure_bounds(d, pageno, &page))
		return -1;

	/* Prefer an empty slot; otherwise replace the least recently used page. */
	oldest = 0;
	for (i = 0; i < DB_DISPLAY_LIST_CACHE_SIZE; i++) {
		if (!d->list_cache[i]) {
			slot = i;
			break;
		}
		if (slot < 0 || d->list_cache_used[i] < oldest) {
			slot = i;
			oldest = d->list_cache_used[i];
		}
	}

	fz_var(page);
	fz_var(list);
	fz_var(dev);
	fz_try(ctx)
	{
		if (!page)
			page = fz_load_page(ctx, d->doc, pageno);
		list = fz_new_display_list(ctx, d->bounds);
		dev = fz_new_list_device(ctx, list);
		fz_run_page(ctx, page, dev, fz_identity, &cookie);
		fz_close_device(ctx, dev);
		if (cookie.errors > 0)
			d->page_errors[pageno] = 1;
	}
	fz_always(ctx)
	{
		if (dev) fz_drop_device(ctx, dev);
		if (page) fz_drop_page(ctx, page);
	}
	fz_catch(ctx)
	{
		db_set_error(d, fz_caught_message(ctx));
		ok = 0;
	}
	if (!ok) {
		if (list) fz_drop_display_list(ctx, list);
		return -1;
	}

	/* Publish only a fully built list; a failed page must not evict a good one. */
	if (d->list_cache[slot])
		fz_drop_display_list(ctx, d->list_cache[slot]);
	d->list_cache[slot] = list;
	d->list_cache_page[slot] = pageno;
	d->list_cache_used[slot] = ++d->list_cache_clock;
	d->list = list;
	d->list_page = pageno;
	d->last_error[0] = 0;
	return 0;
}

int db_page_size(db_doc *d, int page, float *w, float *h)
{
	if (!d || ensure_bounds(d, page, NULL))
		return -1;
	*w = d->bounds.x1 - d->bounds.x0;
	*h = d->bounds.y1 - d->bounds.y0;
	return 0;
}

/* Convert unrotated page coordinates to device pixels. Presentation
 * rotation and mirroring belong to the SDL logical-frame pipeline. */
static fz_matrix make_ctm(db_doc *d, float scale, int *W, int *H)
{
	float pw = d->bounds.x1 - d->bounds.x0;
	float ph = d->bounds.y1 - d->bounds.y0;
	fz_matrix m = fz_translate(-d->bounds.x0, -d->bounds.y0);
	fz_rect r;
	float fw, fh;

	m = fz_concat(m, fz_scale(scale, scale));
	r = fz_transform_rect(fz_make_rect(0, 0, pw, ph), m);
	m = fz_concat(m, fz_translate(-r.x0, -r.y0));
	fw = r.x1 - r.x0;
	fh = r.y1 - r.y0;
	*W = (int)ceilf(fw);
	*H = (int)ceilf(fh);
	if (*W < 1) *W = 1;
	if (*H < 1) *H = 1;
	return m;
}

int db_device_size(db_doc *d, int page, float scale, int *w, int *h)
{
	if (!d || ensure_bounds(d, page, NULL))
		return -1;
	(void)make_ctm(d, scale, w, h);
	return 0;
}


int db_render(db_doc *d, int page, float scale, int night,
              int x, int y, int w, int h, db_format fmt, void *dst, int pitch)
{
	fz_context *ctx;
	fz_matrix ctm;
	fz_pixmap *pix = NULL;
	fz_device *dev = NULL;
	uint8_t *buf;
	int bpitch, W, H, ok = 1;
	fz_cookie cookie = { 0 };

	if (!d)
		return -1;
	d->last_error[0] = 0;
	if (!dst || w <= 0 || h <= 0)
	{
		db_set_error(d, "invalid render target or dimensions");
		return -1;
	}
	if (ensure_page(d, page))
		return -1;
	/* A display-list cache hit does not load page geometry. Restore the
	 * requested page's bounds before building its render transform. */
	if (ensure_bounds(d, page, NULL))
		return -1;
	ctx = d->ctx;
	ctm = make_ctm(d, scale, &W, &H);
	if (x < 0 || y < 0 || x + w > W || y + h > H)
	{
		db_set_error(d, "render rectangle is outside the page bounds");
		return -1;
	}
	ctm = fz_concat(ctm, fz_translate((float)-x, (float)-y));

	if (fmt != DB_FMT_XRGB8888
		|| ((uintptr_t)dst & 3) || (pitch & 3) || pitch < w * 4)
	{
		db_set_error(d, "invalid XRGB8888 destination format, alignment or pitch");
		return -1;
	}
	buf = dst;
	bpitch = pitch;

	fz_var(pix);
	fz_var(dev);
	fz_try(ctx)
	{
		/* BGR + alpha = bytes B,G,R,A = little-endian 0xAARRGGBB */
		pix = fz_new_pixmap_with_data(ctx, fz_device_bgr(ctx), w, h, NULL, 1, bpitch, buf);
		fz_clear_pixmap_with_value(ctx, pix, 0xff);	/* opaque white paper */
		dev = fz_new_draw_device(ctx, fz_identity, pix);
		fz_run_display_list(ctx, d->list, dev, ctm, fz_make_rect(0, 0, (float)w, (float)h), &cookie);
		if (cookie.errors > 0) d->page_errors[page] = 1;
		fz_close_device(ctx, dev);
		if (night)
			fz_invert_pixmap(ctx, pix);
	}
	fz_always(ctx)
	{
		fz_drop_device(ctx, dev);
		fz_drop_pixmap(ctx, pix);
	}
	fz_catch(ctx)
	{
		db_set_error(d, fz_caught_message(ctx));
		ok = 0;
	}
	if (!ok)
		return -1;
	return 0;
}


int db_export_image(db_doc *d, int page, int max_w, int max_h, const char *path)
{
	fz_context *ctx;
	fz_matrix ctm;
	fz_pixmap *pix = NULL;
	fz_device *dev = NULL;
	fz_cookie cookie = { 0 };
	char part[4096 + 16];
	float sx, sy, scale;
	int W, H, ok = 1, rendered = 0;
	int saved_errno;

	if (!d)
		return DB_EXPORT_RENDER_FAILED;
	d->last_error[0] = 0;
	if (!path || !*path || max_w <= 0 || max_h <= 0
		|| snprintf(part, sizeof(part), "%s.part", path) >= (int)sizeof(part))
	{
		db_set_error(d, "invalid export path or size");
		return DB_EXPORT_RENDER_FAILED;
	}
	/* Remove an abandoned temporary file from an earlier interrupted export. */
	unlink(part);
	if (ensure_page(d, page))
		return DB_EXPORT_RENDER_FAILED;
	/* As in db_render, a cache hit may leave bounds set to another page. */
	if (ensure_bounds(d, page, NULL))
		return DB_EXPORT_RENDER_FAILED;
	ctx = d->ctx;
	sx = (float)max_w / (d->bounds.x1 - d->bounds.x0);
	sy = (float)max_h / (d->bounds.y1 - d->bounds.y0);
	scale = sx < sy ? sx : sy;
	ctm = make_ctm(d, scale, &W, &H);
	/* Floating-point rounding can make an exact limiting dimension land
	 * just above the requested bound, which ceilf() then rounds up by a
	 * pixel. Step the scale down until the integer pixmap fits. */
	while (W > max_w || H > max_h)
	{
		scale = nextafterf(scale, 0.0f);
		ctm = make_ctm(d, scale, &W, &H);
	}
	fz_var(pix);
	fz_var(dev);
	fz_var(ok);
	fz_var(rendered);
	fz_try(ctx)
	{
		/* RGB without alpha: PNG output does not use db_render's BGR scratch format. */
		pix = fz_new_pixmap(ctx, fz_device_rgb(ctx), W, H, NULL, 0);
		fz_clear_pixmap_with_value(ctx, pix, 0xff);	/* opaque white paper */
		dev = fz_new_draw_device(ctx, fz_identity, pix);
		fz_run_display_list(ctx, d->list, dev, ctm,
			fz_make_rect(0, 0, (float)W, (float)H), &cookie);
		fz_close_device(ctx, dev);
		if (cookie.errors > 0)
			d->page_errors[page] = 1;	/* a partial thumbnail is still useful */
		rendered = 1;
		fz_save_pixmap_as_png(ctx, pix, part);
	}
	fz_always(ctx)
	{
		fz_drop_device(ctx, dev);
		fz_drop_pixmap(ctx, pix);
	}
	fz_catch(ctx)
	{
		db_set_error(d, fz_caught_message(ctx));
		ok = 0;
	}
	if (!ok)
	{
		unlink(part);
		return rendered ? DB_EXPORT_WRITE_FAILED : DB_EXPORT_RENDER_FAILED;
	}
	if (rename(part, path))
	{
		saved_errno = errno;
		db_set_error(d, strerror(saved_errno));
		unlink(part);
		return DB_EXPORT_WRITE_FAILED;
	}
	return DB_EXPORT_OK;
}


