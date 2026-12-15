/* Private shared state for document backend translation units. */
#ifndef DOCUMENT_BACKEND_INTERNAL_H
#define DOCUMENT_BACKEND_INTERNAL_H
#include <mupdf/fitz.h>
#include "document_backend.h"
#define DB_DISPLAY_LIST_CACHE_SIZE 2
struct db_doc {
	fz_context	*ctx;
	fz_document	*doc;
	int		page_count;
	int		reflowable;
	char		last_error[256];
	unsigned char	*page_errors;
	unsigned char	*page_warning_reported;
	fz_rect		*page_bounds;
	unsigned char	*page_bounds_valid;
	/* A two-page LRU keeps both sides of a spread reusable. The active
	 * pointer aliases one cache entry and owns no separate reference. */
	fz_display_list	*list;
	int		list_page;
	fz_display_list	*list_cache[DB_DISPLAY_LIST_CACHE_SIZE];
	int		list_cache_page[DB_DISPLAY_LIST_CACHE_SIZE];
	unsigned long long list_cache_used[DB_DISPLAY_LIST_CACHE_SIZE];
	unsigned long long list_cache_clock;
	fz_rect		bounds;		/* page bounds (may not start at 0,0) */
	/* Keep the same reflow anchor across layout-only changes. Re-capture it
	 * only after the reader moves to a different page. */
	fz_bookmark	reflow_bookmark;
	fz_location	reflow_location;
	int		reflow_bookmark_page;
	int		reflow_chapter_pages;
	int		reflow_bookmark_valid;
	/* Avoid invalidating EPUB chapter caches when layout geometry changes but
	 * the effective user stylesheet remains identical. */
	char		*applied_style_css;
	int		style_applied;
};
void db_set_error(db_doc *d, const char *message);
fz_context *db_ui_context(void);
#endif
