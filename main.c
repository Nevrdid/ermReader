/* ermReader - the document reader
 * Copyright (C) 2009 Florian Tobias Schandinat
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 3.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/* This Green-derived file retains its original GPL-3.0 terms.
 * The combined ermReader application is distributed under AGPL-3.0-only;
 * see LICENSE and README.md. The original copyright notice is preserved.
 * ermReader modifications and adaptation: 2026; distributed as part of
 * the AGPL-3.0-only application. Original Green attribution is retained.
 */

#include <stdlib.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ermreader.h"

#ifndef ERMREADER_VERSION
#define ERMREADER_VERSION "unknown"
#endif


static const char *help_text =
"Usage:\n"
"    ermReader [<options>] <document file>\n"
"\n"
"The following options are available:\n"
"    -fit=<mode>                 initial fit: none, width, height or page\n"
"    -step=<fraction>            scroll step as a fraction (decimal or N/D; default: 0.2)\n"
"    -zoomstep=<fraction>        zoom increment as a fraction (decimal or N/D; default: 1/5)\n"
"    -rotation=<degrees>         initial reader rotation: 0, 90, 180 or 270\n"
"    -display-rotation=<degrees> rotate the complete display: 0, 90, 180 or 270\n"
"    -rtl                        start in right-to-left reading order\n"
"    -ltr                        start in left-to-right reading order\n"
"    -controller-layout=<mode>   face buttons: xbox (default) or nintendo\n"
"    -face-button-rotation[=bool]     rotate face-button actions with the reader (default: false; bare option means true)\n"
"    -fullscreen                 to startup in fullscreen mode\n"
"    -no-fullscreen              to startup in window mode\n"
"    -cache=<MB>                 MuPDF store size in MiB (default: 32)\n"
"    -aa=<0..8>                  MuPDF anti-aliasing level (default: 8)\n"
"    -font=<name|file>           reading font family, built-in alias, or TTF/OTF path\n"
"    -font-dir=<directory>       external font library (default: <data directory>/fonts)\n"
"    -list-fonts                 list built-in and discovered reading fonts\n"
"    -export=<file.png>          render one page to a PNG and exit (no display needed)\n"
"    -export-page=<N>            page to export, 1-based (default: 1)\n"
"    -export-size=<W>x<H>        fit the page inside this box (default: 320x320)\n"
"    -page-count                 print the number of pages and exit (no display needed)\n"
"    -help                       shows this help\n"
"    -version                    displays version information\n"
"\n"
"Environment variables:\n"
"    ERMREADER_DATA_DIR           application settings and reading-state directory\n"
"    ERMREADER_USER_CSS           optional HTML/EPUB/Markdown/TXT stylesheet (including @font-face rules)\n"
"    ERMREADER_FONT_DIR           external font library (overridden by -font-dir)\n"
"    SDL_RENDER_DRIVER            preferred SDL renderer backend (SDL default if unset)\n"
"    SDL_RENDER_VSYNC             request VSync: 1 to enable, 0 to disable\n"
"\n"
"Use the README for build and usage documentation.\n";


static void PrintHelp(void)
{
	puts( help_text );
	return;
}

static void PrintVersion(void)
{
	printf( "ermReader - the document reader\nversion: %s\nlicense: GNU AGPL-3.0-only\n", ERMREADER_VERSION );
	return;
}

static double ReadFraction(const char *str)
{
	double	numerator, denominator, result;
	char	*end;

	errno = 0;
	numerator = strtod( str, &end );
	if (end == str || errno == ERANGE || !isfinite( numerator ))
		return 0;
	if (!*end)
		return numerator;
	if (*end != '/')
		return 0;

	str = end + 1;
	errno = 0;
	denominator = strtod( str, &end );
	if (end == str || *end || errno == ERANGE || !isfinite( denominator )
		|| denominator == 0)
		return 0;

	result = numerator / denominator;
	return isfinite( result ) ? result : 0;
}

static int OpenExitCode( db_open_result result )
{
	switch (result)
	{
		case DB_OPEN_NOT_FOUND: return ERMREADER_EXIT_FILE_NOT_FOUND;
		case DB_OPEN_NOT_READABLE: return ERMREADER_EXIT_FILE_UNREADABLE;
		case DB_OPEN_INVALID_DOCUMENT:
		case DB_OPEN_NOT_REGULAR: return ERMREADER_EXIT_INVALID_DOCUMENT;
		case DB_OPEN_PASSWORD_REQUIRED: return ERMREADER_EXIT_PASSWORD_REQUIRED;
		case DB_OPEN_INVALID_ARGUMENT:
		case DB_OPEN_NO_MEMORY:
		case DB_OPEN_BACKEND_ERROR:
		case DB_OPEN_IO_ERROR:
		default: return ERMREADER_EXIT_OPEN_ERROR;
	}
}

/* Headless: print the number of pages on stdout and exit. No SDL, settings,
 * or reading state are touched. */
static int PrintPageCount( const char *document )
{
	db_doc *doc = NULL;
	char message[512], log_message[1024];
	db_open_result result = db_open( document, &doc, message, sizeof( message ) );

	if (result != DB_OPEN_OK)
	{
		snprintf( log_message, sizeof( log_message ), "Cannot open '%s': %s",
			document, message[0] ? message : "unknown error" );
		ErmReader_LogMessage( log_message );
		fprintf( stderr, "ermReader: %s\n", log_message );
		return OpenExitCode( result );
	}
	{
		int count = db_count_pages(doc);
		if (count < 0) {
			snprintf(log_message, sizeof(log_message), "Cannot count pages in '%s': %s",
				document, db_error_message(doc));
			db_close(doc);
			ErmReader_LogMessage(log_message);
			fprintf(stderr, "ermReader: %s\n", log_message);
			return ERMREADER_EXIT_OPEN_ERROR;
		}
		printf("%d\n", count);
	}
	db_close( doc );
	return 0;
}

/* Headless mode: render one page to an image file. No SDL, settings, or
 * reading state are touched. `page` is 1-based. */
static int ExportImage( const char *document, const char *out, int page, int max_w, int max_h )
{
	db_doc *doc = NULL;
	char message[512], log_message[1024];
	db_open_result result = db_open( document, &doc, message, sizeof( message ) );
	int rc;

	if (result != DB_OPEN_OK)
	{
		snprintf( log_message, sizeof( log_message ), "Cannot open '%s': %s",
			document, message[0] ? message : "unknown error" );
		rc = OpenExitCode( result );
	}
	else if (db_count_pages(doc) < 0)
	{
		snprintf(log_message, sizeof(log_message), "Cannot count pages in '%s': %s",
			document, db_error_message(doc));
		rc = ERMREADER_EXIT_OPEN_ERROR;
	}
	else if (page > db_page_count(doc))
	{
		snprintf(log_message, sizeof(log_message), "'%s' has %d page(s); page %d was requested",
			document, db_page_count(doc), page);
		rc = ERMREADER_EXIT_USAGE;
	}
	else
	{
		int r = db_export_image( doc, page - 1, max_w, max_h, out );
		if (r == DB_EXPORT_OK)
		{
			db_close( doc );
			return 0;
		}
		snprintf( log_message, sizeof( log_message ), "Cannot export page %d of '%s' to '%s': %s",
			page, document, out, db_error_message( doc ) );
		rc = r == DB_EXPORT_WRITE_FAILED ? ERMREADER_EXIT_EXPORT : ERMREADER_EXIT_RENDER;
	}
	if (doc)
		db_close( doc );
	ErmReader_LogMessage( log_message );
	fprintf( stderr, "ermReader: %s\n", log_message );
	return rc;
}

enum { CLI_PARSE_CONTINUE = -1 };

typedef struct {
    bool page_count_only;
    bool list_fonts;
    bool export_options_set;
    bool headless_options_present;
    const char *reading_font;
    const char *font_dir;
    const char *export_path;
    const char *document_file;
    size_t mupdf_store_bytes;
    int aa_level;
    int export_page;
    int export_width;
    int export_height;
} StartupOptions;

static void InitializeReaderDefaults(ErmReader_RTD *rtd)
{
    memset(rtd, 0, sizeof(*rtd));
    rtd->c_background.r = 0xFF;
    rtd->c_background.g = 0xFF;
    rtd->c_background.b = 0xFF;
    rtd->c_background.a = 0xFF;
    rtd->fit_method = WIDTH;
    rtd->step = 0.2;
    rtd->zoomstep = 1.2;
    rtd->toc_panel_width = 60;
    rtd->help_panel_width = 60;
    rtd->gui_font_size = 21;
    rtd->reading_font_size = 12;
    rtd->xbox_layout = true;
}

static void InitializeStartupOptions(StartupOptions *options)
{
    memset(options, 0, sizeof(*options));
    options->mupdf_store_bytes = 32u << 20;
    options->aa_level = 8;
    options->export_page = 1;
    options->export_width = 320;
    options->export_height = 320;
}

/* Settings are intentionally skipped for headless commands. Keep this
 * pre-scan separate from parsing: it preserves the existing startup order. */
static bool HasHeadlessOptions(int argc, char *argv[])
{
    int i;

    for (i = 1; i < argc; i++) {
        const char *arg;

        if (argv[i][0] != '-')
            continue;
        arg = argv[i][1] == '-' ? &argv[i][2] : &argv[i][1];
        if (!strncmp(arg, "export=", 7)
            || !strncmp(arg, "export-page=", 12)
            || !strncmp(arg, "export-size=", 12)
            || !strcmp(arg, "page-count")
            || !strcmp(arg, "list-fonts"))
            return true;
    }
    return false;
}

static int ParseCommandLine(int argc, char *argv[],
                            ErmReader_RTD *rtd, StartupOptions *options)
{
    int i;

    for (i = 1; i < argc; i++) {
        char *opt;
        int err = 0;

        if (argv[i][0] != '-')
            continue;
        opt = argv[i][1] == '-' ? &argv[i][2] : &argv[i][1];

        if (!strcmp(opt, "h") || !strcmp(opt, "help")) {
            PrintHelp();
            return 0;
        } else if (!strcmp(opt, "v") || !strcmp(opt, "version")) {
            PrintVersion();
            return 0;
        } else if (!strncmp(opt, "fit=", 4)) {
            opt += 4;
            if (!strcmp(opt, "width"))
                rtd->fit_method = WIDTH;
            else if (!strcmp(opt, "height"))
                rtd->fit_method = HEIGHT;
            else if (!strcmp(opt, "page"))
                rtd->fit_method = PAGE;
            else if (!strcmp(opt, "none"))
                rtd->fit_method = NATURAL;
            else
                err = 1;
        } else if (!strncmp(opt, "rotation=", 9)) {
            opt += 9;
            if (!strcmp(opt, "0"))
                rtd->startup_rotation = 0;
            else if (!strcmp(opt, "90"))
                rtd->startup_rotation = 1;
            else if (!strcmp(opt, "180"))
                rtd->startup_rotation = 2;
            else if (!strcmp(opt, "270"))
                rtd->startup_rotation = 3;
            else
                err = 1;
            if (!err)
                rtd->startup_rotation_set = true;
        } else if (!strncmp(opt, "display-rotation=", 17)) {
            opt += 17;
            if (!strcmp(opt, "0"))
                rtd->display_rotation = 0;
            else if (!strcmp(opt, "90"))
                rtd->display_rotation = 1;
            else if (!strcmp(opt, "180"))
                rtd->display_rotation = 2;
            else if (!strcmp(opt, "270"))
                rtd->display_rotation = 3;
            else
                err = 1;
        } else if (!strcmp(opt, "rtl")) {
            rtd->right_to_left = true;
        } else if (!strcmp(opt, "ltr")) {
            rtd->right_to_left = false;
        } else if (!strncmp(opt, "face-button-rotation", 20)
                   && (opt[20] == '\0' || opt[20] == '=')) {
            const char *value = opt[20] == '=' ? opt + 21 : "true";
            if (!strcmp(value, "true") || !strcmp(value, "1"))
                rtd->face_buttons_rotate = true;
            else if (!strcmp(value, "false") || !strcmp(value, "0"))
                rtd->face_buttons_rotate = false;
            else
                err = 1;
        } else if (!strncmp(opt, "controller-layout=", 18)) {
            opt += 18;
            if (!strcmp(opt, "nintendo"))
                rtd->xbox_layout = false;
            else if (!strcmp(opt, "xbox"))
                rtd->xbox_layout = true;
            else
                err = 1;
        } else if (!strncmp(opt, "step=", 5)) {
            opt += 5;
            rtd->step = ReadFraction(opt);
            if (rtd->step <= 0 || rtd->step > 1)
                err = 1;
        } else if (!strncmp(opt, "zoomstep=", 9)) {
            opt += 9;
            rtd->zoomstep = ReadFraction(opt);
            if (rtd->zoomstep <= 0)
                err = 1;
            rtd->zoomstep += 1;
        } else if (!strncmp(opt, "aa=", 3)) {
            char *end;
            long level;
            opt += 3;
            errno = 0;
            level = strtol(opt, &end, 10);
            if (end == opt || *end || errno == ERANGE || level < 0 || level > 8)
                err = 1;
            else
                options->aa_level = (int)level;
        } else if (!strncmp(opt, "cache=", 6)) {
            char *end;
            unsigned long mb;
            opt += 6;
            mb = strtoul(opt, &end, 10);
            if (*end || mb < 1 || mb > 1024)
                err = 1;
            else
                options->mupdf_store_bytes = (size_t)mb << 20;
        } else if (!strcmp(opt, "page-count")) {
            options->page_count_only = true;
        } else if (!strcmp(opt, "list-fonts")) {
            options->list_fonts = true;
        } else if (!strncmp(opt, "font-dir=", 9)) {
            opt += 9;
            if (!*opt)
                err = 1;
            else
                options->font_dir = opt;
        } else if (!strncmp(opt, "font=", 5)) {
            opt += 5;
            if (!*opt)
                err = 1;
            else
                options->reading_font = opt;
        } else if (!strncmp(opt, "export=", 7)) {
            opt += 7;
            if (!*opt)
                err = 1;
            else
                options->export_path = opt;
        } else if (!strncmp(opt, "export-page=", 12)) {
            char *end;
            long page;
            opt += 12;
            page = strtol(opt, &end, 10);
            if (end == opt || *end || page < 1 || page > 1000000)
                err = 1;
            else
                options->export_page = (int)page;
            options->export_options_set = true;
        } else if (!strncmp(opt, "export-size=", 12)) {
            int width, height;
            char tail;
            opt += 12;
            if (sscanf(opt, "%dx%d%c", &width, &height, &tail) != 2
                || width < 16 || height < 16 || width > 4096 || height > 4096) {
                err = 1;
            } else {
                options->export_width = width;
                options->export_height = height;
            }
            options->export_options_set = true;
        } else if (!strcmp(opt, "fullscreen")) {
            rtd->flags |= ERMREADER_FULLSCREEN;
        } else if (!strcmp(opt, "no-fullscreen")) {
            rtd->flags &= ~ERMREADER_FULLSCREEN;
        } else {
            err = 1;
        }

        if (err) {
            fprintf(stderr, "ermReader: invalid option or value: %s\n", argv[i]);
            PrintHelp();
            return ERMREADER_EXIT_USAGE;
        }
    }

    return CLI_PARSE_CONTINUE; /* Parsing completed; startup should continue. */
}

static int ConfigureFontOptions(const StartupOptions *options, bool *finished)
{
    *finished = false;
    if (!options->list_fonts && !options->reading_font)
        return 0;

    if (db_configure_font_dir(options->font_dir)) {
        const char *bad_dir = options->font_dir
            ? options->font_dir : getenv("ERMREADER_FONT_DIR");
        fprintf(stderr, "ermReader: cannot use font directory: %s\n",
                bad_dir ? bad_dir : "<data directory>/fonts");
        return ERMREADER_EXIT_USAGE;
    }

    if (options->list_fonts) {
        if (db_scan_font_catalog()) {
            fprintf(stderr, "ermReader: cannot scan the font directory.\n");
            return ERMREADER_EXIT_USAGE;
        }
        db_print_fonts();
        *finished = true;
        return 0;
    }

    return 0;
}

static int FindDocumentArgument(int argc, char *argv[],
                                const char **document_file)
{
    int i, count = 0;

    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '-')
            continue;
        *document_file = argv[i];
        count++;
    }

    if (count != 1) {
        fprintf(stderr, "ermReader: please provide exactly one document file.\n\n");
        PrintHelp();
        return ERMREADER_EXIT_USAGE;
    }
    return 0;
}

static int ValidateHeadlessOptions(const StartupOptions *options)
{
    if (options->page_count_only && options->export_path) {
        fprintf(stderr, "ermReader: -page-count cannot be combined with -export.\n");
        return ERMREADER_EXIT_USAGE;
    }
    if (!options->export_path && options->export_options_set) {
        fprintf(stderr, "ermReader: -export-page and -export-size need -export=<file>.\n");
        return ERMREADER_EXIT_USAGE;
    }
    return 0;
}

int main(int argc, char *argv[])
{
    ErmReader_RTD rtd;
    StartupOptions options;
    int result;
    bool font_listing_finished;

    InitializeReaderDefaults(&rtd);
    InitializeStartupOptions(&options);

    options.headless_options_present = HasHeadlessOptions(argc, argv);
    if (!options.headless_options_present)
        ErmReader_LoadSettings(&rtd);

    result = ParseCommandLine(argc, argv, &rtd, &options);
    if (result != CLI_PARSE_CONTINUE)
        return result;

    result = ConfigureFontOptions(&options, &font_listing_finished);
    if (result)
        return result;
    if (font_listing_finished)
        return 0;

    result = FindDocumentArgument(argc, argv, &options.document_file);
    if (result)
        return result;

    result = ValidateHeadlessOptions(&options);
    if (result)
        return result;

    if (db_configure_font(options.reading_font
            ? options.reading_font
            : (rtd.reading_font[0] ? rtd.reading_font : NULL))) {
        const char *font = options.reading_font
            ? options.reading_font : rtd.reading_font;
        fprintf(stderr, "ermReader: invalid or unreadable font: %s\n",
                font);
        return ERMREADER_EXIT_USAGE;
    }

    db_configure(options.mupdf_store_bytes, options.aa_level);

    if (options.page_count_only)
        return PrintPageCount(options.document_file);
    if (options.export_path)
        return ExportImage(options.document_file, options.export_path,
                           options.export_page,
                           options.export_width, options.export_height);

    {
        char open_error[512];
        db_open_result open_result = ErmReader_Open(
            &rtd, options.document_file, open_error, sizeof(open_error));

        if (open_result != DB_OPEN_OK) {
            char log_message[1024];
            int exit_code = OpenExitCode(open_result);

            snprintf(log_message, sizeof(log_message), "Cannot open '%s': %s",
                     options.document_file,
                     open_error[0] ? open_error : "unknown error");
            ErmReader_LogMessage(log_message);
            fprintf(stderr, "ermReader: %s\n", log_message);
            return exit_code;
        }
    }

    return ErmReader_SDL_Main(&rtd);
}
