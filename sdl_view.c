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
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <limits.h>
#include <stdint.h>
#if defined(__has_include)
# if __has_include(<SDL.h>)
#  include <SDL.h>
#  include <SDL_gamecontroller.h>
# elif __has_include(<SDL2/SDL.h>)
#  include <SDL2/SDL.h>
#  include <SDL2/SDL_gamecontroller.h>
# else
#  error "SDL2 headers not found; check SDL2_CONFIG --cflags"
# endif
#else
# include <SDL.h>
# include <SDL_gamecontroller.h>
#endif
#include "ermreader.h"
#include "sdl_ui_text.h"
#include "sdl_view.h"

void DrawString(SDL_Surface *display, int x, int y, const char *str, Uint32 color);

static Uint8 *DstPixel(SDL_Surface *d, int lx, int ly)
{
	return (Uint8 *)d->pixels + ly * d->pitch + lx * d->format->BytesPerPixel;
}

/* Continuous document-space vertical scrolling. Page geometry and bounded
 * raster strips are cached separately from the screen-sized viewport buffer. */
typedef struct {
	int page_w, page_h;
	int spread_w, spread_h;
	int x_in_spread, y_in_spread;
	double scale;
	double document_y;
} ContinuousPageGeometry;

static ContinuousPageGeometry *g_continuous_pages = NULL;
static int g_continuous_page_count = 0;
static double g_continuous_document_height = 0.0;
static double g_continuous_scroll_y = 0.0;
static bool g_continuous_scroll_initialized = false;
static int g_continuous_anchor_page = -1;
static int g_continuous_view_w = 0, g_continuous_view_h = 0;
static int g_continuous_rotation = -1;
static int g_continuous_fit_method = -1;
static double g_continuous_finescale = -1.0;
static int g_continuous_spread_mode = -1;
static int g_continuous_cover_offset = -1, g_continuous_rtl = -1;
static int g_continuous_reading_font_size = -1;
static char g_continuous_reading_font[128] = "";

static void InvalidateContinuousRasterCache(void);
static void FreeContinuousRasterCache(void);
static void EnsureContinuousScrollPosition(ErmReader_RTD *rtd, SDL_Surface *display);
static void SyncContinuousDocumentPosition(ErmReader_RTD *rtd, SDL_Surface *display);
static int FirstContinuousPageAfterY(double y);

/* Spread order follows reading direction. The optional cover offset leaves
 * page 1 unpaired, then groups pages 2-3, 4-5, and so on. */
static int LogicalSpreadOrderReversed(ErmReader_RTD *rtd)
{
    return rtd->right_to_left;
}

/* Shoulder navigation follows the D-pad's rotated direction:
 * physical left becomes logical down at 90 degrees and logical up at
 * 270 degrees. RTL/LTR affects only the unrotated/half-turned page order. */
static int LogicalShoulderPageDelta(ErmReader_RTD *rtd, int left, int count)
{
	int rotation = rtd->doc->rotation & 3;
	int delta = left ? -count : count;

	/* Match physical D-pad left/right after the orientation transform. */
	if (rotation == 1 || rotation == 2)
		delta = -delta;
	if ((rotation == 0 || rotation == 2) && rtd->right_to_left)
		delta = -delta;
	return delta;
}

static double LogicalPDFPageScaleForPage(ErmReader_RTD *rtd,
    SDL_Surface *display, int page);

static double LogicalPDFPageScale(ErmReader_RTD *rtd, SDL_Surface *display)
{
    return LogicalPDFPageScaleForPage(rtd, display, rtd->doc->page_cur);
}

static int GetLogicalSpreadMetricsForPage(ErmReader_RTD *rtd,
    SDL_Surface *display, int page, double *scale, int *lp, int *rp,
    int *lw, int *lh, int *rw, int *rh);
int SDLView_GetLogicalSpreadMetrics(ErmReader_RTD *rtd, SDL_Surface *display,
    double *scale, int *lp, int *rp, int *lw, int *lh, int *rw, int *rh);

#define LOGICAL_SPREAD_DIMENSION_TOLERANCE 24

/* A page without a compatible fixed neighbour occupies one virtual spread
 * slot. Fit it as though an equal-sized partner occupied the other slot. */
static double LogicalPDFPageScaleForPage(ErmReader_RTD *rtd,
    SDL_Surface *display, int page)
{
    ErmReader_Document *doc = rtd->doc;
    double page_w, page_h, fit_w, fit_h, base_scale;
    int lp, rp, lw, lh, rw, rh;

    if (rtd->side_by_side && doc->page_count > 0) {
        if (GetLogicalSpreadMetricsForPage(rtd, display, page,
            &base_scale, &lp, &rp,
            &lw, &lh, &rw, &rh))
            return base_scale;
        ErmReader_PageSize(doc, page, &page_w, &page_h);
        if (!isfinite(page_w) || !isfinite(page_h) || page_w <= 0 || page_h <= 0)
            return ErmReader_FitLogical(doc, display->w, display->h) * doc->finescale;
        fit_w = page_w * 2.0;
        fit_h = page_h;
        switch (doc->fit_method) {
            case NATURAL: base_scale = 1.0; break;
            case WIDTH: base_scale = display->w / fit_w; break;
            case HEIGHT: base_scale = display->h / fit_h; break;
            case PAGE:
            default:
                base_scale = display->w / fit_w;
                if (display->h / fit_h < base_scale) base_scale = display->h / fit_h;
                break;
        }
        return base_scale * doc->finescale;
    }
    return ErmReader_FitLogical(doc, display->w, display->h) * doc->finescale;
}

int SDLView_LogicalSpreadPageTurn(ErmReader_RTD *rtd, SDL_Surface *display, int page_delta);

/* Pan horizontally in logical page coordinates. Once the requested
 * edge is already reached, move to the adjacent page while retaining the
 * vertical position within the page. Rotation is handled by
 * MapControllerButton; RTL only changes which document page is adjacent. */
/* Shared horizontal viewport mechanics for single pages and spreads. */
static int ViewGuiScale(ErmReader_RTD *rtd, int value)
{
	int size = rtd->gui_font_size >= 14 && rtd->gui_font_size <= 30
		? rtd->gui_font_size : 21;
	return (value * size + 10) / 21;
}

static int HorizontalScrollAtEdge(ErmReader_RTD *rtd, int offset, int maximum, int direction)
{
	int tolerance = ViewGuiScale(rtd, 3);
	if (tolerance < 1) tolerance = 1;
	return (direction < 0 && offset <= tolerance)
		|| (direction > 0 && maximum - offset <= tolerance);
}

static int ScrollHorizontalByStep(ErmReader_RTD *rtd, SDL_Surface *display,
	int old_x, int max_x, int direction)
{
	int step, proposed_x;
	if (max_x <= 0)
		return 0;
	step = (int)(display->w * rtd->step);
	if (step < 1) step = 1;
	proposed_x = old_x + direction * step;
	rtd->doc->xoffset = proposed_x < 0 ? 0
		: (proposed_x > max_x ? max_x : proposed_x);
	return rtd->doc->xoffset != old_x;
}

int SDLView_ScrollLogicalPDFPage(ErmReader_RTD *rtd, SDL_Surface *display, Uint8 button)
{
	ErmReader_Document *doc = rtd->doc;
	double scale, local_y;
	int page_w, page_h, max_x, dx = 0, old_x;
	int target_page, target_max_y, page_delta;

	switch (button) {
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT: dx = -1; break;
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: dx = 1; break;
		default: return 0;
	}
	EnsureContinuousScrollPosition(rtd, display);
	scale = LogicalPDFPageScale(rtd, display);
	if (db_device_size(doc->doc, doc->page_cur, (float)scale, &page_w, &page_h))
		return 0;

	max_x = page_w > display->w ? page_w - display->w : 0;
	old_x = doc->xoffset;
	if (old_x < 0) old_x = 0;
	else if (old_x > max_x) old_x = max_x;
	doc->xoffset = old_x;

	if (HorizontalScrollAtEdge(rtd, old_x, max_x, dx)) {
		page_delta = rtd->right_to_left ? -dx : dx;
		target_page = doc->page_cur + page_delta;
		if (target_page < 0 || target_page >= doc->page_count
			|| target_page >= g_continuous_page_count)
			return 0;

		local_y = g_continuous_scroll_y
			- g_continuous_pages[doc->page_cur].document_y;
		if (local_y < 0.0) local_y = 0.0;
		scale = g_continuous_pages[target_page].scale;
		if (db_device_size(doc->doc, target_page, (float)scale,
			&page_w, &page_h))
			return 0;
		target_max_y = page_h > display->h ? page_h - display->h : 0;
		if (local_y > target_max_y) local_y = target_max_y;

		if (!ErmReader_GotoPage(doc, target_page, true))
			return 0;
		doc->xoffset = dx < 0
			? (page_w > display->w ? page_w - display->w : 0) : 0;
		doc->yoffset = (int)(local_y + 0.5);
		g_continuous_scroll_y =
			g_continuous_pages[target_page].document_y + local_y;
		g_continuous_scroll_initialized = true;
		SyncContinuousDocumentPosition(rtd, display);
		return 1;
	}

	return ScrollHorizontalByStep(rtd, display, old_x, max_x, dx);
}

/* Draw a subtle outline around every page currently visible in the
 * continuous document viewport. This stays on the UI layer, never in the
 * cached document strips, and also makes vertical page boundaries visible. */
int SDLView_PageBordersVisible(bool reader_normal)
{
	return reader_normal && g_continuous_pages
		&& g_continuous_page_count > 0;
}

void SDLView_RenderPageBorders(SDL_Surface *display, ErmReader_RTD *rtd,
	int gui_font_size, bool reader_normal)
{
	ErmReader_Document *doc = rtd->doc;
	double viewport_bottom;
	int first, page;
	int size = gui_font_size > 0 ? gui_font_size : 21;
	int thickness = (6 * size + 10) / 21;
	Uint32 color = SDL_MapRGBA(display->format,
		rtd->night ? 0xE8 : 0x28,
		rtd->night ? 0xE8 : 0x28,
		rtd->night ? 0xE8 : 0x28, 128);

	if (!SDLView_PageBordersVisible(reader_normal))
		return;
	if (thickness < 1) thickness = 1;
	viewport_bottom = g_continuous_scroll_y + display->h;
	first = FirstContinuousPageAfterY(g_continuous_scroll_y);
	for (page = first; page < doc->page_count && page < g_continuous_page_count; page++)
	{
		ContinuousPageGeometry *g = &g_continuous_pages[page];
		double page_top = g->document_y + g->y_in_spread;
		int max_x, xoffset, spread_x, x, y, w, h;

		if (g->document_y >= viewport_bottom)
			break;
		if (page_top + g->page_h <= g_continuous_scroll_y
			|| page_top >= viewport_bottom)
			continue;

		max_x = g->spread_w > display->w ? g->spread_w - display->w : 0;
		xoffset = doc->xoffset;
		if (xoffset < 0) xoffset = 0;
		if (xoffset > max_x) xoffset = max_x;
		spread_x = g->spread_w < display->w
			? (display->w - g->spread_w) / 2 : -xoffset;
		x = spread_x + g->x_in_spread;
		y = (int)(page_top - g_continuous_scroll_y + 0.5);
		w = g->page_w;
		h = g->page_h;
		if (w <= 0 || h <= 0)
			continue;

		SDL_FillRect(display, &(SDL_Rect){x, y, w, thickness}, color);
		SDL_FillRect(display, &(SDL_Rect){x, y + h - thickness, w, thickness}, color);
		SDL_FillRect(display, &(SDL_Rect){x, y, thickness, h}, color);
		SDL_FillRect(display, &(SDL_Rect){x + w - thickness, y, thickness, h}, color);
	}
}

/* Zoom a logical single page around the viewport centre. */
int SDLView_ZoomLogicalPDFPage(ErmReader_RTD *rtd, SDL_Surface *display, double factor)
{
	ErmReader_Document *doc = rtd->doc;
	double base_scale, old_scale, new_scale, center_x, center_y;
	double old_page_x, old_page_y, new_fs = doc->finescale * factor;
	int old_page_w, old_page_h, new_page_w, new_page_h, max_x, max_y;
	int old_x = doc->xoffset, old_y = doc->yoffset;

	if (new_fs < 0.05) new_fs = 0.05;
	if (new_fs > 20.0) new_fs = 20.0;
	if (new_fs == doc->finescale) return 0;
	base_scale = LogicalPDFPageScale(rtd, display) / doc->finescale;
	old_scale = base_scale * doc->finescale;
	new_scale = base_scale * new_fs;
	if (old_scale <= 0.0 || new_scale <= 0.0
		|| db_device_size(doc->doc, doc->page_cur, (float)old_scale,  &old_page_w, &old_page_h)
		|| db_device_size(doc->doc, doc->page_cur, (float)new_scale,  &new_page_w, &new_page_h))
		return 0;

	old_page_x = old_page_w < display->w ? (display->w - old_page_w) / 2.0 : -old_x;
	old_page_y = old_page_h < display->h ? (display->h - old_page_h) / 2.0 : -old_y;
	center_x = (display->w / 2.0 - old_page_x) / old_scale;
	center_y = (display->h / 2.0 - old_page_y) / old_scale;

	doc->finescale = new_fs;
	max_x = new_page_w > display->w ? new_page_w - display->w : 0;
	max_y = new_page_h > display->h ? new_page_h - display->h : 0;
	doc->xoffset = (int)(center_x * new_scale - display->w / 2.0 + 0.5);
	doc->yoffset = (int)(center_y * new_scale - display->h / 2.0 + 0.5);
	if (doc->xoffset < 0) doc->xoffset = 0;
	else if (doc->xoffset > max_x) doc->xoffset = max_x;
	if (doc->yoffset < 0) doc->yoffset = 0;
	else if (doc->yoffset > max_y) doc->yoffset = max_y;

	return 1;
}
/* Logical-coordinate facing-page geometry. The stack preference is kept
 * unchanged across reader rotations: horizontal remains side-by-side and
 * pages remain side-by-side from the user's viewing orientation. */
static void RenderPageWarning(SDL_Surface *display, ErmReader_Document *doc,
	int page, int x1, int y1, int x2)
{
	if (!db_page_has_warnings(doc->doc, page))
		return;
	if (x2 - x1 >= 18)
	{
		SDL_Rect marker = { x2 - 18, y1 + 4, 14, 14 };
		SDL_FillRect(display, &marker, SDL_MapRGB(display->format, 0xD0, 0x90, 0x20));
		DrawString(display, marker.x + 3, marker.y + 1, "!",
			SDL_MapRGB(display->format, 0x00, 0x00, 0x00));
	}
	if (db_take_page_warning(doc->doc, page))
	{
		char message[256];
		snprintf(message, sizeof(message),
			"Page %d contains content that MuPDF could not fully interpret", page + 1);
		ErmReader_LogMessage(message);
		fprintf(stderr, "ermReader: %s\n", message);
	}
}

static int GetLogicalSpreadMetricsForPage(ErmReader_RTD *rtd,
    SDL_Surface *display, int page, double *scale, int *lp, int *rp,
    int *lw, int *lh, int *rw, int *rh)
{
    ErmReader_Document *doc = rtd->doc;
    double lpage_w, lpage_h, rpage_w, rpage_h, fit_w, fit_h;
    double base_scale;
    int check_lw, check_lh, check_rw, check_rh;
    if (!rtd->side_by_side || doc->page_count < 2) return 0;
    /* Pairing slots are fixed. The cover-offset mode leaves page zero
     * alone, then pairs (1,2), (3,4), and so on. A mismatch splits its slot;
     * it never shifts either page into another pair. */
    if (rtd->cover_page_offset && page == 0)
        return 0;
    {
        int first = rtd->cover_page_offset
            ? 1 + ((page - 1) / 2) * 2
            : (page / 2) * 2;
        *lp = first;
        *rp = first + 1;
    }
    if (*lp < 0 || *rp < 0 || *lp >= doc->page_count || *rp >= doc->page_count)
        return 0;
    /* RTL reverses the visual left/right order. */
    if (LogicalSpreadOrderReversed(rtd)) {
        int page = *lp; *lp = *rp; *rp = page;
    }
    ErmReader_PageSize(doc, *lp, &lpage_w, &lpage_h);
    ErmReader_PageSize(doc, *rp, &rpage_w, &rpage_h);
    fit_w = lpage_w + rpage_w;
    fit_h = lpage_h > rpage_h ? lpage_h : rpage_h;
    if (fit_w <= 0 || fit_h <= 0) return 0;
    switch (doc->fit_method) {
        case NATURAL: base_scale = 1.0; break;
        case WIDTH: base_scale = display->w / fit_w; break;
        case HEIGHT: base_scale = display->h / fit_h; break;
        case PAGE:
        default:
            base_scale = display->w / fit_w;
            if (display->h / fit_h < base_scale) base_scale = display->h / fit_h;
            break;
    }
    /* Pairing is based on the unzoomed fit geometry, so zooming cannot make
     * pages unexpectedly join or split. Compare the stacked-axis dimensions
     * in rendered pixels, allowing modest differences in page-box dimensions. */
    if (db_device_size(doc->doc, *lp, (float)base_scale, &check_lw, &check_lh)
        || db_device_size(doc->doc, *rp, (float)base_scale, &check_rw, &check_rh))
        return 0;
    if (abs(check_lh - check_rh) > LOGICAL_SPREAD_DIMENSION_TOLERANCE)
        return 0;

    *scale = base_scale * doc->finescale;
    if (db_device_size(doc->doc, *lp, (float)*scale, lw, lh)
        || db_device_size(doc->doc, *rp, (float)*scale, rw, rh))
        return 0;
    return 1;
}

int SDLView_GetLogicalSpreadMetrics(ErmReader_RTD *rtd, SDL_Surface *display,
    double *scale, int *lp, int *rp, int *lw, int *lh, int *rw, int *rh)
{
    return GetLogicalSpreadMetricsForPage(rtd, display, rtd->doc->page_cur,
        scale, lp, rp, lw, lh, rw, rh);
}

/* Position a newly selected page/spread at the requested entry corner.
 * page_delta is the actual document-page movement, after rotation-aware
 * shoulder mapping has been applied:
 *   LTR: next enters top-left, previous enters top-right.
 *   RTL: next enters top-right, previous enters top-left.
 * The same helper is used by L1/R1 and L2/R2 navigation. */
int SDLView_SetPageEntryPosition(ErmReader_RTD *rtd, SDL_Surface *display,
    int page_delta)
{
    ErmReader_Document *doc = rtd->doc;
    int lp, rp, lw, lh, rw, rh, spread_w, spread_h;
    int lx, ly, rx, ry, target_x, target_y, target_w;
    int max_x, max_y, choose_left, enter_right;
    double scale;

    if (!page_delta)
        return 0;

    /* The page-index direction is reversed for RTL documents. Keep the
     * entry corner tied to reading progression after rotation-aware mapping. */
    enter_right = rtd->right_to_left ? page_delta > 0 : page_delta < 0;
    doc->xoffset = doc->yoffset = 0;

    if (!SDLView_GetLogicalSpreadMetrics(rtd, display, &scale, &lp, &rp,
        &lw, &lh, &rw, &rh))
    {
        int page_w, page_h;
        scale = LogicalPDFPageScale(rtd, display);
        if (!db_device_size(doc->doc, doc->page_cur, (float)scale,
            &page_w, &page_h))
        {
            max_x = page_w > display->w ? page_w - display->w : 0;
            max_y = page_h > display->h ? page_h - display->h : 0;
            doc->xoffset = enter_right ? max_x : 0;
            doc->yoffset = 0;
            if (doc->xoffset > max_x) doc->xoffset = max_x;
            if (doc->yoffset > max_y) doc->yoffset = max_y;
        }
        return 1;
    }

    spread_w = lw + rw;
    spread_h = lh > rh ? lh : rh;
    lx = 0;
    ly = (spread_h - lh) / 2;
    rx = lw;
    ry = (spread_h - rh) / 2;
    choose_left = !enter_right;

    if (choose_left)
    {
        target_x = lx;
        target_y = ly;
        target_w = lw;
    }
    else
    {
        target_x = rx;
        target_y = ry;
        target_w = rw;
    }

    max_x = spread_w > display->w ? spread_w - display->w : 0;
    max_y = spread_h > display->h ? spread_h - display->h : 0;
    doc->xoffset = enter_right ? target_x + target_w - display->w : target_x;
    doc->yoffset = target_y;
    if (doc->xoffset < 0) doc->xoffset = 0;
    else if (doc->xoffset > max_x) doc->xoffset = max_x;
    if (doc->yoffset < 0) doc->yoffset = 0;
    else if (doc->yoffset > max_y) doc->yoffset = max_y;
    return 1;
}

int SDLView_LogicalSpreadPageTurn(ErmReader_RTD *rtd, SDL_Surface *display,
    int page_delta)
{
    ErmReader_Document *doc = rtd->doc;
    int current_start = doc->page_cur;
    int current_end = doc->page_cur;
    int lp, rp, lw, lh, rw, rh, target_page;
    double scale;

    if (!page_delta)
        return 0;
    if (SDLView_GetLogicalSpreadMetrics(rtd, display, &scale, &lp, &rp,
        &lw, &lh, &rw, &rh))
    {
        current_start = lp < rp ? lp : rp;
        current_end = lp > rp ? lp : rp;
    }
    target_page = page_delta > 0 ? current_end + 1 : current_start - 1;
    if (target_page < 0 || target_page >= doc->page_count
        || !ErmReader_GotoPage(doc, target_page, true))
        return 0;
    return SDLView_SetPageEntryPosition(rtd, display, page_delta);
}

int SDLView_ScrollLogicalPDFSpread(ErmReader_RTD *rtd, SDL_Surface *display, Uint8 button)
{
    ErmReader_Document *doc = rtd->doc;
    int lp, rp, lw, lh, rw, rh, spread_w, max_x;
    int dx = 0, old_x;
    int current_start, current_end, page_delta, target_page, target_max_y;
    double scale, local_y;

    switch (button) {
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: dx = -1; break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: dx = 1; break;
        default: return 0;
    }
    EnsureContinuousScrollPosition(rtd, display);
    if (!SDLView_GetLogicalSpreadMetrics(rtd, display, &scale, &lp, &rp,
        &lw, &lh, &rw, &rh))
        /* Incompatible fixed-layout pairs are separate virtual stops. */
        return SDLView_ScrollLogicalPDFPage(rtd, display, button);

    spread_w = lw + rw;
    max_x = spread_w > display->w ? spread_w - display->w : 0;
    old_x = doc->xoffset < 0 ? 0 : (doc->xoffset > max_x ? max_x : doc->xoffset);
    doc->xoffset = old_x;

	if (HorizontalScrollAtEdge(rtd, old_x, max_x, dx)) {
        current_start = lp < rp ? lp : rp;
        current_end = lp > rp ? lp : rp;
        page_delta = rtd->right_to_left ? -dx : dx;
        target_page = page_delta > 0 ? current_end + 1 : current_start - 1;
        if (target_page < 0 || target_page >= doc->page_count
            || target_page >= g_continuous_page_count)
            return 0;

        local_y = g_continuous_scroll_y
            - g_continuous_pages[current_start].document_y;
        if (local_y < 0.0)
            local_y = 0.0;
        target_max_y = g_continuous_pages[target_page].spread_h > display->h
            ? g_continuous_pages[target_page].spread_h - display->h : 0;
        if (local_y > target_max_y)
            local_y = target_max_y;

        if (!ErmReader_GotoPage(doc, target_page, true))
            return 0;
        max_x = g_continuous_pages[target_page].spread_w > display->w
            ? g_continuous_pages[target_page].spread_w - display->w : 0;
        doc->xoffset = dx < 0 ? max_x : 0;
        doc->yoffset = (int)(local_y + 0.5);
        g_continuous_scroll_y =
            g_continuous_pages[target_page].document_y + local_y;
        g_continuous_scroll_initialized = true;
        SyncContinuousDocumentPosition(rtd, display);
        return 1;
    }

    return ScrollHorizontalByStep(rtd, display, old_x, max_x, dx);
}

int SDLView_ZoomLogicalPDFSpread(ErmReader_RTD *rtd, SDL_Surface *display, double factor)
{
    ErmReader_Document *doc = rtd->doc;
    int lp, rp, lw, lh, rw, rh, old_w, old_h, new_w, new_h, max_x, max_y;
    double scale, old_scale, old_fs = doc->finescale, anchor_x, anchor_y;
    int old_x = doc->xoffset, old_y = doc->yoffset;
    if (!SDLView_GetLogicalSpreadMetrics(rtd, display, &old_scale, &lp, &rp,
        &lw, &lh, &rw, &rh))
        return SDLView_ZoomLogicalPDFPage(rtd, display, factor);
    old_w = lw + rw;
    old_h = lh > rh ? lh : rh;
    anchor_x = old_x + display->w / 2.0
        - (old_w < display->w ? (display->w - old_w) / 2.0 : 0);
    anchor_y = old_y + display->h / 2.0
        - (old_h < display->h ? (display->h - old_h) / 2.0 : 0);
    doc->finescale *= factor;
    if (doc->finescale < 0.05) doc->finescale = 0.05;
    if (doc->finescale > 20.0) doc->finescale = 20.0;
    if (doc->finescale == old_fs) return 0;
    if (!SDLView_GetLogicalSpreadMetrics(rtd, display, &scale, &lp, &rp,
        &lw, &lh, &rw, &rh)) {
        doc->finescale = old_fs; return 0;
    }
    /* The anchor is measured in old spread pixels; convert it to the new
     * scale before deriving offsets, otherwise zoom shifts the viewed point. */
    anchor_x *= scale / old_scale;
    anchor_y *= scale / old_scale;
    new_w = lw + rw;
    new_h = lh > rh ? lh : rh;
    doc->xoffset = (int)(anchor_x - display->w / 2.0
        + (new_w < display->w ? (display->w - new_w) / 2.0 : 0) + 0.5);
    doc->yoffset = (int)(anchor_y - display->h / 2.0
        + (new_h < display->h ? (display->h - new_h) / 2.0 : 0) + 0.5);
    max_x = new_w > display->w ? new_w - display->w : 0;
    max_y = new_h > display->h ? new_h - display->h : 0;
    if (doc->xoffset < 0) doc->xoffset = 0;
    else if (doc->xoffset > max_x) doc->xoffset = max_x;
    if (doc->yoffset < 0) doc->yoffset = 0;
    else if (doc->yoffset > max_y) doc->yoffset = max_y;
    return 1;
}

/* Render an unmodified page crop into the logical document framebuffer. */
static int RenderLogicalPageRegion(ErmReader_RTD *rtd, SDL_Surface *display,
    int page, int page_w, int page_h, double scale,
    int local_x, int local_y, int width, int height, int dst_x, int dst_y)
{
    (void)page_w;
    (void)page_h;
    return db_render(rtd->doc->doc, page, (float)scale, rtd->night,
        local_x, local_y, width, height, DB_FMT_XRGB8888,
        DstPixel(display, dst_x, dst_y), display->pitch);
}

static void RenderLogicalSpreadPage(ErmReader_RTD *rtd, SDL_Surface *display,
    int page, int px, int py, int pw, int ph, double scale, int *failed_page,
    bool *rendered_content)
{
    int x1 = px < 0 ? 0 : px, y1 = py < 0 ? 0 : py;
    int x2 = px + pw > display->w ? display->w : px + pw;
    int y2 = py + ph > display->h ? display->h : py + ph;
    const char *error;
    if (x1 >= x2 || y1 >= y2) return;
    {
        int result = RenderLogicalPageRegion(rtd, display, page, pw, ph, scale,
            x1 - px, y1 - py, x2 - x1, y2 - y1, x1, y1);
        if (result == 0) {
            *rendered_content = true;
            RenderPageWarning(display, rtd->doc, page, x1, y1, x2);
            return;
        }
        error = result == -2 ? SDL_GetError() : db_error_message(rtd->doc->doc);
    }
    if (error) {
        SDL_Rect failed = { x1, y1, x2 - x1, y2 - y1 };
        SDL_FillRect(display, &failed, SDL_MapRGB(display->format, 0x28, 0x18, 0x18));
        SDL_SetClipRect(display, &failed);
        DrawString(display, x1 + 8, y1 + 8, "Page cannot be rendered",
            SDL_MapRGB(display->format, 0xFF, 0x80, 0x80));
        DrawString(display, x1 + 8, y1 + 30, error,
            SDL_MapRGB(display->format, 0xE0, 0xE0, 0xE0));
        SDL_SetClipRect(display, NULL);
        fprintf(stderr, "ermReader: logical spread rendering failed on page %d: %s\n",
            page + 1, error);
        if (*failed_page < 0) *failed_page = page;
    }
}

/* Build one continuous-layout group using the same spread-pairing decision
 * as shoulder navigation and page indicators. An incompatible pair becomes
 * two individual virtual slots, each using the dual-page slot scale. */
static int GetContinuousGroup(ErmReader_RTD *rtd, SDL_Surface *display,
	int page, int pages[2], int widths[2], int heights[2],
	int *count, int *spread_w, int *spread_h, double *scale)
{
	ErmReader_Document *doc = rtd->doc;
	int lp, rp, lw, lh, rw, rh;
	int result = 0;

	if (rtd->side_by_side && doc->page_count > 1
		&& GetLogicalSpreadMetricsForPage(rtd, display, page, scale,
			&lp, &rp, &lw, &lh, &rw, &rh))
	{
		pages[0] = lp; pages[1] = rp;
		widths[0] = lw; widths[1] = rw;
		heights[0] = lh; heights[1] = rh;
		*count = 2;
		*spread_w = lw + rw;
		*spread_h = lh > rh ? lh : rh;
		result = 1;
	}
	else
	{
		int w, h;
		*scale = LogicalPDFPageScaleForPage(rtd, display, page);
		if (db_device_size(doc->doc, page, (float)*scale, &w, &h))
		{
			/* Keep a failed page in the document flow. Its normal render path
			 * will show the page-error placeholder, but geometry must not make
			 * one malformed page prevent every other page from being read. */
			double page_w, page_h;
			ErmReader_PageSize(doc, page, &page_w, &page_h);
			w = (int)ceil(page_w * *scale);
			h = (int)ceil(page_h * *scale);
			if (w < 1) w = 1;
			if (h < 1) h = 1;
		}
		pages[0] = page; pages[1] = -1;
		widths[0] = w; heights[0] = h;
		widths[1] = heights[1] = 0;
		*count = 1;
		*spread_w = w; *spread_h = h;
		result = 1;
	}
	return result;
}

static void InvalidateContinuousGeometry(void)
{
	InvalidateContinuousRasterCache();
	free(g_continuous_pages);
	g_continuous_pages = NULL;
	g_continuous_page_count = 0;
	g_continuous_document_height = 0.0;
	g_continuous_scroll_initialized = false;
	g_continuous_anchor_page = -1;
}

static int EnsureContinuousGeometry(ErmReader_RTD *rtd, SDL_Surface *display)
{
	ErmReader_Document *doc = rtd->doc;
	int page, count, pages[2], widths[2], heights[2], spread_w, spread_h;
	double scale, y = 0.0;
	int changed = !g_continuous_pages
		|| g_continuous_page_count != doc->page_count
		|| g_continuous_view_w != display->w || g_continuous_view_h != display->h
		|| g_continuous_rotation != doc->rotation
		|| g_continuous_fit_method != (int)doc->fit_method
		|| g_continuous_finescale != doc->finescale
		|| g_continuous_spread_mode != rtd->side_by_side
		|| g_continuous_cover_offset != rtd->cover_page_offset
		|| g_continuous_rtl != rtd->right_to_left
		|| g_continuous_reading_font_size != rtd->reading_font_size
		|| strcmp(g_continuous_reading_font, rtd->reading_font) != 0;

	if (!changed)
		return 0;
	InvalidateContinuousGeometry();
	if (doc->page_count <= 0)
		return -1;
	g_continuous_pages = (ContinuousPageGeometry *)calloc(
		(size_t)doc->page_count, sizeof(*g_continuous_pages));
	if (!g_continuous_pages)
		return -1;

	for (page = 0; page < doc->page_count; )
	{
		int i, next_page;
		if (!GetContinuousGroup(rtd, display, page, pages, widths, heights,
			&count, &spread_w, &spread_h, &scale))
		{
			free(g_continuous_pages);
			g_continuous_pages = NULL;
			return -1;
		}
		for (i = 0; i < count; i++)
		{
			ContinuousPageGeometry *g = &g_continuous_pages[pages[i]];
			g->page_w = widths[i];
			g->page_h = heights[i];
			g->spread_w = spread_w;
			g->spread_h = spread_h;
			g->scale = scale;
			g->document_y = y;
			if (count == 1)
			{
				g->x_in_spread = 0;
				g->y_in_spread = 0;
			}
			else
			{
				g->x_in_spread = i == 0 ? 0 : widths[0];
				g->y_in_spread = (spread_h - heights[i]) / 2;
			}
		}
		next_page = page + 1;
		if (count == 2)
			next_page = (pages[0] > pages[1] ? pages[0] : pages[1]) + 1;
		y += spread_h;
		if (next_page < doc->page_count)
			y += 12; /* A small, consistent gutter between pages/spreads. */
		page = next_page;
	}
	g_continuous_page_count = doc->page_count;
	g_continuous_document_height = y;
	g_continuous_view_w = display->w;
	g_continuous_view_h = display->h;
	g_continuous_rotation = doc->rotation;
	g_continuous_fit_method = (int)doc->fit_method;
	g_continuous_finescale = doc->finescale;
	g_continuous_spread_mode = rtd->side_by_side;
	g_continuous_cover_offset = rtd->cover_page_offset;
	g_continuous_rtl = rtd->right_to_left;
	g_continuous_reading_font_size = rtd->reading_font_size;
	snprintf(g_continuous_reading_font, sizeof(g_continuous_reading_font),
		"%s", rtd->reading_font);
	g_continuous_scroll_initialized = false;
	return 0;
}

static double ContinuousMaximumScroll(SDL_Surface *display)
{
	double max_y = g_continuous_document_height - display->h;
	return max_y > 0.0 ? max_y : 0.0;
}

/* Geometry is stored in document-page order. Every page in a spread shares
 * its document_y and spread_h, so the group-end key is monotonic and can be
 * searched without walking every page on each scroll/render. */
static int FirstContinuousPageAfterY(double y)
{
	int lo = 0, hi = g_continuous_page_count;
	while (lo < hi)
	{
		int mid = lo + (hi - lo) / 2;
		ContinuousPageGeometry *g = &g_continuous_pages[mid];
		if (g->document_y + g->spread_h <= y)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo;
}

static void SyncContinuousDocumentPosition(ErmReader_RTD *rtd, SDL_Surface *display)
{
	ErmReader_Document *doc = rtd->doc;
	int page, active_page = doc->page_count - 1;
	int first;
	double local_y = 0.0;

	if (g_continuous_scroll_y < 0.0)
		g_continuous_scroll_y = 0.0;
	if (g_continuous_scroll_y > ContinuousMaximumScroll(display))
		g_continuous_scroll_y = ContinuousMaximumScroll(display);

	first = FirstContinuousPageAfterY(g_continuous_scroll_y);
	if (first < g_continuous_page_count)
	{
		double group_y = g_continuous_pages[first].document_y;
		for (page = first; page < g_continuous_page_count
			&& g_continuous_pages[page].document_y == group_y; page++)
		{
			ContinuousPageGeometry *g = &g_continuous_pages[page];
			double top = g->document_y + g->y_in_spread;
			if (g_continuous_scroll_y < top + g->page_h)
			{
				active_page = page;
				local_y = g_continuous_scroll_y > g->document_y
					? g_continuous_scroll_y - g->document_y : 0.0;
				break;
			}
		}
	}
	/* A horizontal pair occupies one navigation stop; keep its document
	 * order anchor stable even when RTL reverses its visual left/right order. */
	if (rtd->side_by_side && active_page > 0)
	{
		ContinuousPageGeometry *g = &g_continuous_pages[active_page];
		if (g->document_y == g_continuous_pages[active_page - 1].document_y
			&& g->y_in_spread == g_continuous_pages[active_page - 1].y_in_spread)
			active_page--;
	}
	doc->page_cur = active_page;
	doc->yoffset = local_y > INT_MAX ? INT_MAX : (int)(local_y + 0.5);
	g_continuous_anchor_page = doc->page_cur;
}

static void EnsureContinuousScrollPosition(ErmReader_RTD *rtd, SDL_Surface *display)
{
	ErmReader_Document *doc = rtd->doc;
	if (EnsureContinuousGeometry(rtd, display))
		return;
	if (!g_continuous_scroll_initialized
		|| g_continuous_anchor_page != doc->page_cur)
	{
		int page = doc->page_cur;
		if (page < 0) page = 0;
		if (page >= doc->page_count) page = doc->page_count - 1;
		g_continuous_scroll_y = g_continuous_pages[page].document_y
			+ doc->yoffset;
		g_continuous_scroll_initialized = true;
	}
	if (g_continuous_scroll_y > ContinuousMaximumScroll(display))
		g_continuous_scroll_y = ContinuousMaximumScroll(display);
	SyncContinuousDocumentPosition(rtd, display);
}

int SDLView_ContinuousScrollBy(ErmReader_RTD *rtd, SDL_Surface *display, int direction)
{
	double old_y, step;
	EnsureContinuousScrollPosition(rtd, display);
	if (!g_continuous_pages || !direction)
		return 0;
	old_y = g_continuous_scroll_y;
	step = display->h * rtd->step;
	if (step < 1.0) step = 1.0;
	g_continuous_scroll_y += direction * step;
	if (g_continuous_scroll_y < 0.0)
		g_continuous_scroll_y = 0.0;
	if (g_continuous_scroll_y > ContinuousMaximumScroll(display))
		g_continuous_scroll_y = ContinuousMaximumScroll(display);
	if (g_continuous_scroll_y == old_y)
		return 0;
	SyncContinuousDocumentPosition(rtd, display);
	return 1;
}

#define CONTINUOUS_RASTER_STRIP_HEIGHT 64
#define CONTINUOUS_RASTER_CACHE_LIMIT (5u * 1024u * 1024u)

static SDL_Surface *g_continuous_strip_cache = NULL;
static SDL_Surface *g_continuous_strip_scratch = NULL;
static int *g_continuous_strip_tags = NULL;
static int g_continuous_strip_count = 0;
static int g_continuous_cache_xoffset = -1;
static int g_continuous_cache_night = -1;

static void InvalidateContinuousRasterCache(void)
{
	int i;
	for (i = 0; i < g_continuous_strip_count; i++)
		g_continuous_strip_tags[i] = -1;
	g_continuous_cache_xoffset = -1;
	g_continuous_cache_night = -1;
}

static void FreeContinuousRasterCache(void)
{
	if (g_continuous_strip_cache) SDL_FreeSurface(g_continuous_strip_cache);
	if (g_continuous_strip_scratch) SDL_FreeSurface(g_continuous_strip_scratch);
	free(g_continuous_strip_tags);
	g_continuous_strip_cache = NULL;
	g_continuous_strip_scratch = NULL;
	g_continuous_strip_tags = NULL;
	g_continuous_strip_count = 0;
	g_continuous_cache_xoffset = -1;
	g_continuous_cache_night = -1;
}

/* Keep enough full-width strips for one viewport plus one spare strip.
 * The 5 MiB budget covers both pixel buffers and the strip tags; if it would
 * be exceeded, rendering falls back to the uncached path. */
static int EnsureContinuousRasterCache(SDL_Surface *display)
{
	int count = (display->h + CONTINUOUS_RASTER_STRIP_HEIGHT - 1)
		/ CONTINUOUS_RASTER_STRIP_HEIGHT + 1;
	int cache_h = count * CONTINUOUS_RASTER_STRIP_HEIGHT;
	size_t bytes = (size_t)display->w
		* (size_t)(cache_h + CONTINUOUS_RASTER_STRIP_HEIGHT) * 4u
		+ (size_t)count * sizeof(*g_continuous_strip_tags);
	if (bytes > CONTINUOUS_RASTER_CACHE_LIMIT)
	{
		FreeContinuousRasterCache();
		return 0;
	}
	if (g_continuous_strip_cache
		&& g_continuous_strip_cache->w == display->w
		&& g_continuous_strip_count == count)
		return 1;
	FreeContinuousRasterCache();
	g_continuous_strip_cache = SDL_CreateRGBSurfaceWithFormat(0,
		display->w, cache_h, 32, SDL_PIXELFORMAT_XRGB8888);
	g_continuous_strip_scratch = SDL_CreateRGBSurfaceWithFormat(0,
		display->w, CONTINUOUS_RASTER_STRIP_HEIGHT, 32,
		SDL_PIXELFORMAT_XRGB8888);
	g_continuous_strip_tags = (int *)malloc((size_t)count * sizeof(int));
	if (!g_continuous_strip_cache || !g_continuous_strip_scratch
		|| !g_continuous_strip_tags)
	{
		FreeContinuousRasterCache();
		return 0;
	}
	g_continuous_strip_count = count;
	InvalidateContinuousRasterCache();
	return 1;
}

/* Render the pages intersecting one vertical document-space interval.
 * Cached strips and the uncached viewport share this placement path; only
 * their target surface and vertical origin differ. Returns the number of
 * intersecting pages considered, preserving the uncached startup fallback. */
static int RenderContinuousPageInterval(ErmReader_RTD *rtd,
	SDL_Surface *target, double origin_y, double interval_bottom,
	int *failed_page, bool *rendered_content)
{
	ErmReader_Document *doc = rtd->doc;
	int page, rendered = 0;
	int first = FirstContinuousPageAfterY(origin_y);

	for (page = first; page < doc->page_count; page++)
	{
		ContinuousPageGeometry *g = &g_continuous_pages[page];
		double top = g->document_y + g->y_in_spread;
		int xoffset = doc->xoffset, max_x, spread_x, px, py;

		if (g->document_y >= interval_bottom)
			break;
		if (top + g->page_h <= origin_y || top >= interval_bottom)
			continue;

		max_x = g->spread_w > target->w ? g->spread_w - target->w : 0;
		if (xoffset < 0) xoffset = 0;
		if (xoffset > max_x) xoffset = max_x;
		spread_x = g->spread_w < target->w
			? (target->w - g->spread_w) / 2 : -xoffset;
		px = spread_x + g->x_in_spread;
		py = (int)(top - origin_y + 0.5);
		RenderLogicalSpreadPage(rtd, target, page, px, py,
			g->page_w, g->page_h, g->scale, failed_page, rendered_content);
		rendered++;
	}
	return rendered;
}

static int RenderContinuousRasterStrip(ErmReader_RTD *rtd, SDL_Surface *display,
	int strip_index, int *failed_page, bool *rendered_content)
{
	int slot = strip_index % g_continuous_strip_count;
	int slot_y = slot * CONTINUOUS_RASTER_STRIP_HEIGHT;
	double strip_top = (double)strip_index * CONTINUOUS_RASTER_STRIP_HEIGHT;
	double strip_bottom = strip_top + CONTINUOUS_RASTER_STRIP_HEIGHT;
	Uint32 background = SDL_MapRGB(g_continuous_strip_scratch->format,
		rtd->night ? 0x00 : rtd->c_background.r,
		rtd->night ? 0x00 : rtd->c_background.g,
		rtd->night ? 0x00 : rtd->c_background.b);
	SDL_Rect dst = { 0, slot_y, display->w, CONTINUOUS_RASTER_STRIP_HEIGHT };

	SDL_FillRect(g_continuous_strip_scratch, NULL, background);
	RenderContinuousPageInterval(rtd, g_continuous_strip_scratch,
		strip_top, strip_bottom, failed_page, rendered_content);
	if (SDL_BlitSurface(g_continuous_strip_scratch, NULL,
		g_continuous_strip_cache, &dst) != 0)
		return 0;
	g_continuous_strip_tags[slot] = strip_index;
	return 1;
}

static int RenderContinuousDocumentUncached(ErmReader_RTD *rtd,
	SDL_Surface *display, int *failed_page, bool *rendered_content)
{
	Uint32 background = SDL_MapRGB(display->format,
		rtd->night ? 0x00 : rtd->c_background.r,
		rtd->night ? 0x00 : rtd->c_background.g,
		rtd->night ? 0x00 : rtd->c_background.b);
	int rendered;

	SDL_FillRect(display, NULL, background);
	rendered = RenderContinuousPageInterval(rtd, display,
		g_continuous_scroll_y, g_continuous_scroll_y + display->h,
		failed_page, rendered_content);
	if (rendered)
		*rendered_content = true;
	return 0;
}

int SDLView_RenderDocument(ErmReader_RTD *rtd, SDL_Surface *display,
	int *failed_page, bool *rendered_content)
{
	int first_strip, last_strip, strip;
	EnsureContinuousScrollPosition(rtd, display);
	if (!g_continuous_pages)
		return -1;
	if (!EnsureContinuousRasterCache(display))
		return RenderContinuousDocumentUncached(rtd, display, failed_page, rendered_content);
	if (g_continuous_cache_xoffset != rtd->doc->xoffset
		|| g_continuous_cache_night != rtd->night)
	{
		InvalidateContinuousRasterCache();
		g_continuous_cache_xoffset = rtd->doc->xoffset;
		g_continuous_cache_night = rtd->night;
	}
	first_strip = (int)(g_continuous_scroll_y
		/ CONTINUOUS_RASTER_STRIP_HEIGHT);
	last_strip = (int)((g_continuous_scroll_y + display->h - 1)
		/ CONTINUOUS_RASTER_STRIP_HEIGHT);
	for (strip = first_strip; strip <= last_strip; strip++)
	{
		int slot = strip % g_continuous_strip_count;
		int slot_y = slot * CONTINUOUS_RASTER_STRIP_HEIGHT;
		int source_y = (int)(strip * CONTINUOUS_RASTER_STRIP_HEIGHT
			- g_continuous_scroll_y + 0.5);
		int dest_y = source_y < 0 ? 0 : source_y;
		int src_y = source_y < 0 ? -source_y : 0;
		int copy_h = CONTINUOUS_RASTER_STRIP_HEIGHT - src_y;
		SDL_Rect src, dst;
		if (g_continuous_strip_tags[slot] != strip
			&& !RenderContinuousRasterStrip(rtd, display, strip, failed_page, rendered_content))
		{
			FreeContinuousRasterCache();
			return RenderContinuousDocumentUncached(rtd, display, failed_page, rendered_content);
		}
		if (dest_y + copy_h > display->h) copy_h = display->h - dest_y;
		if (copy_h <= 0) continue;
		src.x = 0; src.y = slot_y + src_y;
		src.w = display->w; src.h = copy_h;
		dst.x = 0; dst.y = dest_y; dst.w = display->w; dst.h = copy_h;
		if (SDL_BlitSurface(g_continuous_strip_cache, &src, display, &dst) != 0)
		{
			FreeContinuousRasterCache();
			return RenderContinuousDocumentUncached(rtd, display, failed_page, rendered_content);
		}
	}
	*rendered_content = true;
	return 0;
}


void SDLView_InvalidateGeometry(void)
{
	InvalidateContinuousGeometry();
}

void SDLView_FreeRasterCache(void)
{
	FreeContinuousRasterCache();
}

void SDLView_Shutdown(void)
{
	InvalidateContinuousGeometry();
	FreeContinuousRasterCache();
}
