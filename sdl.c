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
/* SDL2 installations differ on whether the SDL2 directory itself is
 * part of the include path. Support both layouts without source changes. */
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
#include "controller_mapping.h"
#include "sdl_ui_text.h"
#include "sdl_display.h"
#include "sdl_panels.h"
#include "sdl_view.h"

#ifndef ERMREADER_VERSION
#define ERMREADER_VERSION "unknown"
#endif

#define FLAG_QUIT	0x0001
#define FLAG_RENDER	0x0002
#define FLAG_OVERLAY	0x0004

/* SDL's mapped Back control is the reader's hold-to-use hotkey. */
#define READER_HOTKEY_BUTTON SDL_CONTROLLER_BUTTON_BACK

typedef enum
{
	NORMAL, TOC, HELP, MAIN_MENU, OPTIONS
} RState;

static RState	g_state = NORMAL;
static RState g_help_return_state = NORMAL;
static void CloseCurrentFile(ErmReader_RTD *rtd, unsigned short *flags);

static bool	g_toc_active = false;
/* The active SDL video backend is stable for the lifetime of the SDL session. */
static bool	g_miyoo_backend = false;

/* Tap the reader hotkey for the TOC; hold it for reader shortcuts. */
static bool	g_hotkey_button_held = false;
static bool	g_hotkey_chord_used = false;
/* Face-button zoom repeats while held; a short press still zooms once. */
static int	g_zoom_button = -1;
static bool	g_zoom_repeated = false;
static Uint32	g_zoom_next = 0;
#define ZOOM_REPEAT_DELAY_MS	300
#define ZOOM_REPEAT_RATE_MS	100
/* L2/R2 are optional trigger-axis bindings. */
static bool	g_l2_held = false;
static bool	g_r2_held = false;

/* Physical display mounting correction, independent of document rotation. */
static int	g_display_rotation = 0;

/* Hold D-pad to repeat reading scroll or TOC/help navigation. */
static int	g_list_nav_dir = 0;
static int	g_list_nav_button = -1;
static Uint32	g_list_nav_next = 0;
#define LIST_NAV_DELAY_MS	300
#define LIST_NAV_RATE_MS	100
#define PAGE_INDICATOR_DURATION_MS	1200
#define ACTION_OVERLAY_DURATION_MS	1400
static int	g_page_indicator_page = -1;
static Uint32	g_page_indicator_until = 0;
static int	g_page_indicator_pending = 0;
static char	g_action_message[80] = "";
static Uint32	g_action_message_until = 0;
/* SDL presents the logical content framebuffer with one final transform. */
static int	g_reader_rotation = 0;

static bool	g_help_active = false;
static int g_gui_font_size = 21;

static bool	g_has_presented_frame = false;
static bool	g_rendered_content_this_frame = false;

static const char *HelpLineText(ErmReader_RTD *rtd, int line, char *buffer, size_t size);
static int LogicalShoulderPageDelta(ErmReader_RTD *rtd, int left, int count);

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


static const char	*g_help_lines[] = {
	"Game controller controls",
	"",
	"D-pad          Scroll / navigate; hold to repeat",
	"", /* Generated from the active physical face-button mapping. */
	"", /* Generated from the active physical face-button mapping. */
	"", /* Generated from rotation and reading direction. */
	"", /* Generated from rotation and reading direction. */
	"Start          Open main menu",
	"Select         Open table of contents",
	"", /* Generated from the active physical face-button mapping. */
	"Guide          Exit / dismiss overlay (optional)",
	"",
	"Combo shortcuts (Hotkey: Select)",
	"",
	"Hotkey+Up      Increase reading font size",
	"Hotkey+Down    Decrease reading font size",
	"Hotkey+Left    Rotate page clockwise",
	"Hotkey+Right   Rotate page counter-clockwise",
	"", /* Generated from the active physical face-button mapping. */
	"", /* Generated from the active physical face-button mapping. */
	"Hotkey+L1      Toggle single / dual-page mode",
	"Hotkey+R1      Toggle right-to-left manga reading",
	"",
	"Reading behaviour",
	"",
	"Hold D-pad to repeat scrolling",
	"Default scroll step: 20% of viewport",
	"Page/spread number appears briefly after navigation",
	"Dual-page mode pairs consecutive pages with similar dimensions",
	"Cover offset: page 1 alone, then 2-3, 4-5, etc.",
	"Rotate the reader to match the handheld orientation",
	"",
	"Optional controls",
	"",
	"Layout: -controller-layout=nintendo|xbox",
	"Rotate face buttons: -face-button-rotation (default: off)",
	"L2 / R2        Page jumps (if supported)",
	"",
	"About ermReader",
	"Version " ERMREADER_VERSION,
	"License: AGPL-3.0-only",
};
#define HELP_LINE_COUNT	((int)(sizeof( g_help_lines ) / sizeof( g_help_lines[0] )))
#define HELP_LINE_CYCLE_FIT 3
#define HELP_LINE_ZOOM 4
#define HELP_LINE_SHOULDER_NAVIGATION 5
#define HELP_LINE_SHOULDER_JUMP 6
#define HELP_LINE_EXIT 9
#define HELP_LINE_HOTKEY_NIGHT_MODE 18
#define HELP_LINE_HOTKEY_COVER_OFFSET 19
#define HELP_LINE_HOTKEY_FONT_SIZE_INCREASE 14
#define HELP_LINE_HOTKEY_FONT_SIZE_DECREASE 15
static bool g_help_reflowable_document = false;

static int HelpSectionForLine(int line)
{
	const char *title = g_help_lines[line];
	if (!strcmp(title, "Game controller controls")) return 0;
	if (!strcmp(title, "Combo shortcuts (Hotkey: Select)")) return 1;
	if (!strcmp(title, "Reading behaviour")) return 2;
	if (!strcmp(title, "Optional controls")) return 3;
	if (!strcmp(title, "About ermReader")) return 4;
	return -1;
}

static int HelpLineIsVisible(int line)
{
	int i, section = -1;
	/* Reading-font size shortcuts are meaningful only for reflowable documents. */
	if (!g_help_reflowable_document
		&& (line == HELP_LINE_HOTKEY_FONT_SIZE_INCREASE
			|| line == HELP_LINE_HOTKEY_FONT_SIZE_DECREASE))
		return 0;
	for (i = line; i >= 0; i--)
	{
		section = HelpSectionForLine(i);
		if (section >= 0)
			break;
	}
	return section < 0 || SDLPanels_HelpSectionOpen(section) || HelpSectionForLine(line) >= 0;
}

static int HelpVisibleLineCount(void)
{
	int i, count = 0;
	for (i = 0; i < HELP_LINE_COUNT; i++)
		if (HelpLineIsVisible(i))
			count++;
	return count;
}

static int HelpLineAtVisibleIndex(int index)
{
	int i, visible = 0;
	for (i = 0; i < HELP_LINE_COUNT; i++)
	{
		if (!HelpLineIsVisible(i))
			continue;
		if (visible++ == index)
			return i;
	}
	return -1;
}

static SDL_Surface *DrawSurface(void);

/* Combined-spread geometry: offsets are device pixels from the spread's
 * leading top-left corner, allowing either page to move across the viewport. */

static void RenderHelpContent(SDL_Surface *display, ErmReader_RTD *rtd);

static void RenderHelp(SDL_Surface *display, ErmReader_RTD *rtd)
{
	if (g_help_active)
		RenderHelpContent(display, rtd);
}

/* ---- SDL2 display ----
 * PDF drawing goes into framebuffer, an off-screen XRGB8888 surface. Overlay drawing
 * stays on a separate ARGB layer. Present() uploads only layers dirtied by the
 * current invalidation; display_rotation rotates both layers together. */
static SDL_Window	*g_window = NULL;
static SDL_Renderer	*g_renderer = NULL;
static SDL_Surface *DrawSurface(void) { return SDLDisplay_DrawSurface(); }
static void DestroyFramebuffer(void) { SDLDisplay_DestroyFramebuffer(); }
/* Reader keeps responsibility for releasing the continuous raster cache. */
static int CreateFramebuffer(int w, int h)
{
	SDL_Surface *old = SDLDisplay_DrawSurface();
	if (old && (old->w != w || old->h != h)) SDLView_FreeRasterCache();
	return SDLDisplay_CreateFramebuffer(g_renderer, w, h);
}
static void Present(bool content_dirty, bool overlay_dirty)
{
	SDLDisplay_Present(g_renderer, g_reader_rotation, g_display_rotation,
		content_dirty, overlay_dirty);
}

/* Logical-PDF UI is kept on its own layer. Both layers receive the same final rotation. */

static void AdjustPanelWidth(ErmReader_RTD *rtd, bool help, int direction, unsigned short *flags)
{
	int *width = help ? &rtd->help_panel_width : &rtd->toc_panel_width;
	if (*width < 20 || *width > 100) *width = 60;
	*width += direction * 10;
	if (*width < 20) *width = 20;
	if (*width > 100) *width = 100;
	ErmReader_SaveSettings(rtd);
	*flags |= FLAG_OVERLAY;
}

static void RenderTOC(SDL_Surface *display, ErmReader_RTD *rtd)
{ if(g_toc_active) SDLPanels_RenderTOC(display,g_gui_font_size,rtd->toc_panel_width); }

static void	ListNavStop( void )
{
	g_list_nav_dir = 0;
	g_list_nav_button = -1;
	g_list_nav_next = 0;
}

static void	ListNavStart( Uint8 button )
{
	if (button == SDL_CONTROLLER_BUTTON_DPAD_UP || button == SDL_CONTROLLER_BUTTON_DPAD_LEFT)
		g_list_nav_dir = -1;
	else if (button == SDL_CONTROLLER_BUTTON_DPAD_DOWN || button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT)
		g_list_nav_dir = 1;
	else
		return;
	g_list_nav_button = button;
	g_list_nav_next = SDL_GetTicks() + LIST_NAV_DELAY_MS;
}

static void ShowActionMessage(const char *message);

static int ApplyHeldZoom(ErmReader_RTD *rtd, SDL_Surface *display, Uint8 button)
{
	int zoomed = 0;
	char message[32];

	if (button == SDL_CONTROLLER_BUTTON_X)
	{
		if (rtd->side_by_side && rtd->doc->page_count > 1)
			zoomed = SDLView_ZoomLogicalPDFSpread(rtd, display, rtd->zoomstep);
		else
			zoomed = SDLView_ZoomLogicalPDFPage(rtd, display, rtd->zoomstep);
	}
	else if (button == SDL_CONTROLLER_BUTTON_Y)
	{
		if (rtd->side_by_side && rtd->doc->page_count > 1)
			zoomed = SDLView_ZoomLogicalPDFSpread(rtd, display, 1.0 / rtd->zoomstep);
		else
			zoomed = SDLView_ZoomLogicalPDFPage(rtd, display, 1.0 / rtd->zoomstep);
	}
	if (zoomed)
	{
		snprintf(message, sizeof(message), "Zoom: %d%%",
			(int)(rtd->doc->finescale * 100.0 + 0.5));
		ShowActionMessage(message);
	}
	return zoomed;
}

static void StopHeldZoom(void){
	g_zoom_button = -1;
	g_zoom_repeated = false;
	g_zoom_next = 0;
}

static int IsDpadButton(Uint8 button)
{
	return button == SDL_CONTROLLER_BUTTON_DPAD_UP || button == SDL_CONTROLLER_BUTTON_DPAD_DOWN
		|| button == SDL_CONTROLLER_BUTTON_DPAD_LEFT || button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
}

/* SDL button mapping is implemented and tested in controller_mapping.c. */
static Uint8 MapControllerButton(ErmReader_RTD *rtd, Uint8 button)
{
	return (Uint8)ermreader_map_controller_button(button, rtd->doc->rotation,
		rtd->xbox_layout, rtd->face_buttons_rotate, g_hotkey_button_held);
}

/* The Miyoo Mini SDL2 fork exposes a placeholder "MMiyoo Joystick"
 * (its joystick update callback is empty). Its mmiyoo video backend instead
 * reports the handheld controls as keyboard events. Translate those events
 * into SDL's positional GameController buttons so the reader can reuse its
 * existing input handling and controller-layout/rotation logic.
 *
 * Firmware/backend key assignments:
 *   D-pad: arrows; A: Space; B: LCtrl; X: LShift; Y: LAlt
 *   L1: E; R1: T; L2: Tab; R2: Backspace
 *   Select: RCtrl; Start: Return; Menu: Home
 *
 * The face-button translation is positional: Miyoo A is east (SDL B),
 * B is south (SDL A), X is north (SDL Y), and Y is west (SDL X).
 */
static int TranslateMiyooKeyboardEvent(SDL_Event *event)
{
	SDL_Keycode key;
	Uint8 button;
	bool pressed;

	if (!g_miyoo_backend)
		return 0;
	if (event->type != SDL_KEYDOWN && event->type != SDL_KEYUP)
		return 0;

	pressed = event->type == SDL_KEYDOWN;
	if (pressed && event->key.repeat)
		return 1;

	key = event->key.keysym.sym;
	switch (key)
	{
		case SDLK_UP: button = SDL_CONTROLLER_BUTTON_DPAD_UP; break;
		case SDLK_DOWN: button = SDL_CONTROLLER_BUTTON_DPAD_DOWN; break;
		case SDLK_LEFT: button = SDL_CONTROLLER_BUTTON_DPAD_LEFT; break;
		case SDLK_RIGHT: button = SDL_CONTROLLER_BUTTON_DPAD_RIGHT; break;

		/* Convert physical Miyoo face positions to SDL's standard positions. */
		case SDLK_SPACE: button = SDL_CONTROLLER_BUTTON_B; break; /* Miyoo A: east */
		case SDLK_LCTRL: button = SDL_CONTROLLER_BUTTON_A; break; /* Miyoo B: south */
		case SDLK_LSHIFT: button = SDL_CONTROLLER_BUTTON_Y; break; /* Miyoo X: north */
		case SDLK_LALT: button = SDL_CONTROLLER_BUTTON_X; break; /* Miyoo Y: west */

		case SDLK_e: button = SDL_CONTROLLER_BUTTON_LEFTSHOULDER; break;
		case SDLK_t: button = SDL_CONTROLLER_BUTTON_RIGHTSHOULDER; break;
		case SDLK_RCTRL: button = SDL_CONTROLLER_BUTTON_BACK; break;
		case SDLK_RETURN: button = SDL_CONTROLLER_BUTTON_START; break;
		case SDLK_HOME: button = SDL_CONTROLLER_BUTTON_GUIDE; break;

		/* L2/R2 are handled by the existing trigger-axis navigation path. */
		case SDLK_TAB:
			event->type = SDL_CONTROLLERAXISMOTION;
			event->caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERLEFT;
			event->caxis.value = pressed ? 32767 : 0;
			return 0;
		case SDLK_BACKSPACE:
			event->type = SDL_CONTROLLERAXISMOTION;
			event->caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
			event->caxis.value = pressed ? 32767 : 0;
			return 0;
		default:
			return 0;
	}

	event->type = pressed ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
	event->cbutton.button = button;
	return 0;
}

/* Help labels describe the physical face buttons that reach each logical
 * action after applying the user's controller layout and rotation settings. */
static const char *HelpPhysicalFaceButton(ErmReader_RTD *rtd, int logical_button)
{
	int physical = ermreader_physical_button_for_logical(logical_button,
		rtd->doc->rotation, rtd->xbox_layout, rtd->face_buttons_rotate);

	physical = ermreader_physical_button_label(physical, rtd->xbox_layout);
	switch (physical)
	{
		case SDL_CONTROLLER_BUTTON_A: return "A";
		case SDL_CONTROLLER_BUTTON_B: return "B";
		case SDL_CONTROLLER_BUTTON_X: return "X";
		case SDL_CONTROLLER_BUTTON_Y: return "Y";
		default: return "?";
	}
}

static const char *HelpLineText(ErmReader_RTD *rtd, int line, char *buffer, size_t size)
{
	const char *a = HelpPhysicalFaceButton(rtd, SDL_CONTROLLER_BUTTON_A);
	const char *b = HelpPhysicalFaceButton(rtd, SDL_CONTROLLER_BUTTON_B);
	const char *x = HelpPhysicalFaceButton(rtd, SDL_CONTROLLER_BUTTON_X);
	const char *y = HelpPhysicalFaceButton(rtd, SDL_CONTROLLER_BUTTON_Y);

	switch (line)
	{
		case HELP_LINE_CYCLE_FIT:
			snprintf(buffer, size, "%-14s Cycle fit: width / height / page; select TOC entry", a);
			return buffer;
		case HELP_LINE_ZOOM:
		{
			char zoom_buttons[8];
			/* Logical Y zooms out; logical X zooms in. */
			snprintf(zoom_buttons, sizeof(zoom_buttons), "%s / %s", y, x);
			snprintf(buffer, size, "%-14s Zoom out / zoom in", zoom_buttons);
			return buffer;
		}
		case HELP_LINE_SHOULDER_NAVIGATION:
		{
			int left_delta = LogicalShoulderPageDelta(rtd, 1, 1);
			int right_delta = LogicalShoulderPageDelta(rtd, 0, 1);
			snprintf(buffer, size, "L1 / R1        %s / %s in reading order",
				left_delta < 0 ? "Previous" : "Next",
				right_delta < 0 ? "Previous" : "Next");
			return buffer;
		}
		case HELP_LINE_SHOULDER_JUMP:
		{
			int left_delta = LogicalShoulderPageDelta(rtd, 1, 10);
			int right_delta = LogicalShoulderPageDelta(rtd, 0, 10);
			snprintf(buffer, size, "L2 / R2        Jump %+d / %+d pages",
				left_delta, right_delta);
			return buffer;
		}
		case HELP_LINE_EXIT:
			snprintf(buffer, size, "%-14s Exit reader / close menu or panel", b);
			return buffer;
		case HELP_LINE_HOTKEY_NIGHT_MODE:
			snprintf(buffer, size, "Hotkey+%-7s Toggle night mode", b);
			return buffer;
		case HELP_LINE_HOTKEY_COVER_OFFSET:
			snprintf(buffer, size, "Hotkey+%-7s Toggle cover-page offset", x);
			return buffer;
		default:
			return g_help_lines[line];
	}
}

/* Input has already been rotated into logical overlay coordinates. */
static int TOCSelectDirection(Uint8 button)
{
	if (button == SDL_CONTROLLER_BUTTON_DPAD_UP) return -1;
	if (button == SDL_CONTROLLER_BUTTON_DPAD_DOWN) return 1;
	return 0;
}

static int TOCHierarchyDirection(Uint8 button)
{
	if (button == SDL_CONTROLLER_BUTTON_DPAD_LEFT) return -1;
	if (button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) return 1;
	return 0;
}

static void TOCListNavStart(Uint8 button, int dir)
{
	if (!dir) return;
	g_list_nav_dir = dir;
	g_list_nav_button = button;
	g_list_nav_next = SDL_GetTicks() + LIST_NAV_DELAY_MS;
}

static RState TOCInput(ErmReader_RTD *rtd, Uint8 button, unsigned short *flags)
{
	int dir;
		switch (button)
	{
		case SDL_CONTROLLER_BUTTON_B:
		case SDL_CONTROLLER_BUTTON_START:
			ListNavStop(); g_toc_active = false; *flags |= FLAG_OVERLAY; return NORMAL;
		case SDL_CONTROLLER_BUTTON_A:
			if(SDLPanels_TOCCount()>0){int page=SDLPanels_TOCSelectedPage(rtd->doc->doc);if(page>=0&&ErmReader_GotoPage(rtd->doc,page,true)){*flags|=FLAG_RENDER;ListNavStop();g_toc_active=false;return NORMAL;}}
			break;
		case SDL_CONTROLLER_BUTTON_Y:
			SDLPanels_TOCSyncToPage(rtd->doc->doc,rtd->doc->page_cur);
			*flags |= FLAG_OVERLAY;
			break;
		case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
			AdjustPanelWidth(rtd, false, -1, flags);
			break;
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
			AdjustPanelWidth(rtd, false, 1, flags);
			break;
		default:
			dir = TOCSelectDirection(button);
			if (dir)
			{
				int old_sel = SDLPanels_TOCSelection();
				SDLPanels_TOCStepSelection(dir);
				if (SDLPanels_TOCSelection() != old_sel)
				{
					TOCListNavStart(button, dir);
					*flags |= FLAG_OVERLAY;
				}
				else
					ListNavStop();
				break;
			}
			dir = TOCHierarchyDirection(button);
			if(dir && SDLPanels_TOCHierarchy(dir)) *flags |= FLAG_OVERLAY;
			break;
	}
	return TOC;
}

static void ShowActionMessage(const char *message){
	snprintf(g_action_message, sizeof(g_action_message), "%s", message);
	g_action_message_until = SDL_GetTicks() + ACTION_OVERLAY_DURATION_MS;
}

static void RenderActionMessage(SDL_Surface *display)
{
	int text_chars = 0, old_box_w;
	SDL_Rect box;
	const unsigned char *p;
	Uint32 bg = SDL_MapRGB(display->format, 0x30, 0x30, 0x30);

	for (p = (const unsigned char *)g_action_message; *p; p++)
		if ((*p & 0xC0) != 0x80) text_chars++;
	old_box_w = text_chars * 12 + 24;
	box.x = (display->w - old_box_w) / 2;
	if (box.x < 8) box.x = 8;
	box.y = display->h - 28 - 8;
	SDLUI_QueueTextWithBackground(display, box.x + 12,
		(box.y + 3) * 3 / 4, display->w - box.x - 20, 18, 15,
		g_action_message, 0xF0, 0xF0, 0xF0, 12, 12, -3, 28, bg);
}

static void RenderLogicalPageIndicator(SDL_Surface *display, ErmReader_RTD *rtd,
	ErmReader_Document *doc)
{
	char label[64];
	int first = doc->page_cur, last = first, old_box_w;
	SDL_Rect box;
	Uint32 bg = SDL_MapRGB(display->format, 0x30, 0x30, 0x30);
	if (rtd->side_by_side && doc->page_count > 1) {
		int lp, rp, lw, lh, rw, rh;
		double scale;
		if (SDLView_GetLogicalSpreadMetrics(rtd, display, &scale,
			&lp, &rp, &lw, &lh, &rw, &rh)) {
			first = lp < rp ? lp : rp;
			last = lp > rp ? lp : rp;
		}
	}
	if (last < doc->page_count && last != first)
		snprintf(label, sizeof(label), "%d-%d / %d", first + 1, last + 1, doc->page_count);
	else
		snprintf(label, sizeof(label), "%d / %d", first + 1, doc->page_count);
	old_box_w = (int)strlen(label) * 12 + 16;
	/* Preserve the previous left edge and padding; the right edge is
	 * determined later from the actual MuPDF-rendered glyph pixels. */
	box.x = (display->w - old_box_w) / 2;
	box.y = 8;
	SDLUI_QueueTextWithBackground(display, box.x + 8,
		(box.y + 2) * 3 / 4, display->w - box.x - 8, 18, 15,
		label, 0xF0, 0xF0, 0xF0, 8, 8, -2, 24, bg);
}

/* Reflowable formats such as EPUB must be paginated for the current
 * logical display size. MuPDF dimensions and font size are expressed in points. */
static int LayoutDocumentForViewport(ErmReader_RTD *rtd, SDL_Surface *display)
{
	ErmReader_Document *doc;
	float layout_w, layout_h;
	int page, count;

	if (!display)
		return 0;
	doc = rtd->doc;
	layout_w = display->w * 0.75f;
	layout_h = display->h * 0.75f;
	/* In a horizontal spread, each EPUB page uses half the viewport width. */
	if (rtd->side_by_side)
		layout_w *= 0.5f;
	page = doc->page_cur;
	count = db_layout(doc->doc, &page, layout_w, layout_h,
		(float)(rtd->reading_font_size >= 8 && rtd->reading_font_size <= 32
			? rtd->reading_font_size : 12));
	if (count < 0)
	{
		fprintf(stderr, "ermReader: document layout failed: %s\n",
			db_error_message(doc->doc));
		return -1;
	}
	if (count > 0)
	{
		/* Version-4 progress is mapped against the actual viewport pagination,
		 * not the temporary A4 layout used while opening a reflowable document. */
		if (doc->has_restore_progress) {
			page = count > 1
				? (int)(doc->restore_progress * (count - 1) + 0.5)
				: 0;
			doc->has_restore_progress = false;
		}
		doc->page_count = count;
		doc->page_cur = page;
		doc->xoffset = 0;
		doc->yoffset = 0;
		SDLView_InvalidateGeometry();

		/* Reflowable destinations change page number after pagination changes.
		 * Rebuild only an already-created TOC and preserve its visibility. */
		if (SDLPanels_TOCIsLoaded()) {
			bool was = g_toc_active;
			SDLPanels_TOCLoad(rtd->doc->doc);
			g_toc_active = was;
		}
	}
	return 0;
}

static int	Render( ErmReader_RTD *rtd, int *failed_page, bool render_content, bool render_overlay )
{
	ErmReader_Document *doc = rtd->doc;
	SDL_Surface *display;
	int rotation;

	*failed_page = -1;
	g_rendered_content_this_frame = false;
	display = DrawSurface();
	if (!display)
		return -1;

	if (render_content)
	{
		rotation = doc->rotation & 3;
		if (rotation != g_reader_rotation)
		{
			int ow, oh, logical_w, logical_h;
			if (SDL_GetRendererOutputSize(g_renderer, &ow, &oh) != 0)
			{
				fprintf(stderr, "ermReader: cannot query renderer size during rotation: %s\n",
					SDL_GetError());
				*failed_page = doc->page_cur;
				return -1;
			}
			logical_w = ((rotation + g_display_rotation) & 1) ? oh : ow;
			logical_h = ((rotation + g_display_rotation) & 1) ? ow : oh;
			/* A half-turn changes orientation, not the logical framebuffer size. */
			if (logical_w != display->w || logical_h != display->h)
			{
				if (CreateFramebuffer(logical_w, logical_h) != 0)
				{
					fprintf(stderr, "ermReader: logical framebuffer allocation failed during rotation: %s\n",
						SDL_GetError());
					*failed_page = doc->page_cur;
					return -2; /* Fatal: the display cannot follow the requested rotation. */
				}
				display = DrawSurface();
			}
			g_reader_rotation = rotation;
			if (LayoutDocumentForViewport(rtd, display))
			{
				*failed_page = doc->page_cur;
				return -1;
			}
		}
		if (SDLView_RenderDocument(rtd, display, failed_page, &g_rendered_content_this_frame))
		{
			if (*failed_page < 0)
			{
				SDL_Rect failed = { 0, 0, display->w, display->h };
				*failed_page = doc->page_cur;
				SDL_FillRect(display, &failed,
					SDL_MapRGB(display->format, 0x28, 0x18, 0x18));
				SDLUI_DrawString(display, g_gui_font_size, 8, 8, "Document layout failed",
					SDL_MapRGB(display->format, 0xFF, 0x80, 0x80));
				g_rendered_content_this_frame = true;
				fprintf(stderr, "ermReader: cannot build continuous document geometry\n");
			}
		}
	}

	if (render_content)
		SDLUI_FlushText(display, doc->doc);

	if (render_content && g_page_indicator_pending)
	{
		g_page_indicator_until = SDL_GetTicks() + PAGE_INDICATOR_DURATION_MS;
		g_page_indicator_pending = 0;
	}
	if (render_overlay && SDLDisplay_OverlaySurface())
	{
		bool page_indicator_visible = g_state == NORMAL
			&& g_page_indicator_until
			&& !SDL_TICKS_PASSED(SDL_GetTicks(), g_page_indicator_until);
		bool page_borders_visible = SDLView_PageBordersVisible(g_state == NORMAL);
		bool action_message_visible = g_state == NORMAL && g_action_message[0]
			&& g_action_message_until
			&& !SDL_TICKS_PASSED(SDL_GetTicks(), g_action_message_until);
		SDLDisplay_SetOverlayVisible(g_toc_active || g_help_active
			|| g_state == MAIN_MENU || g_state == OPTIONS
			|| page_indicator_visible || action_message_visible
			|| page_borders_visible);
		/* An empty overlay needs no surface clear, text composition, upload,
		 * or second texture copy. Its stale texture is simply not presented. */
		if (SDLDisplay_OverlayVisible())
		{
			SDL_FillRect(SDLDisplay_OverlaySurface(), NULL,
				SDL_MapRGBA(SDLDisplay_OverlaySurface()->format, 0, 0, 0, 0));
			RenderTOC(SDLDisplay_OverlaySurface(), rtd);
			RenderHelp(SDLDisplay_OverlaySurface(), rtd);
			if (g_state == MAIN_MENU)
				SDLPanels_RenderMainMenu(SDLDisplay_OverlaySurface(), g_gui_font_size, SDLPanels_MainMenuSelection());
			else if (g_state == OPTIONS)
				SDLPanels_RenderOptionsPanel(SDLDisplay_OverlaySurface(), rtd, g_gui_font_size, SDLPanels_OptionsSelection());
			if (page_indicator_visible)
				RenderLogicalPageIndicator(SDLDisplay_OverlaySurface(), rtd, rtd->doc);
			if (action_message_visible)
				RenderActionMessage(SDLDisplay_OverlaySurface());
			if (page_borders_visible)
				SDLView_RenderPageBorders(SDLDisplay_OverlaySurface(), rtd, g_gui_font_size, g_state == NORMAL);
			SDLUI_FlushText(SDLDisplay_OverlaySurface(), doc->doc);
		}
	}
	Present(render_content, render_overlay);
	return *failed_page >= 0 ? -1 : 0;
}

static void	CloseCurrentFile( ErmReader_RTD *rtd, unsigned short *flags )
{
	/* Keep this cleanup boundary idempotent even if the document was already closed. */
	if (ErmReader_IsDocValid( rtd))
		ErmReader_Close( rtd );

	/* There is exactly one document: closing it exits the reader. */
	*flags |= FLAG_QUIT;
	*flags &= ~FLAG_RENDER;
}

static void SkipPages(ErmReader_Document *doc, ErmReader_RTD *rtd, int delta,
    unsigned short *flags)
{
    int page = doc->page_cur + delta;

    if (page < 0) page = 0;
    else if (page >= doc->page_count) page = doc->page_count - 1;
    if (page == doc->page_cur || !ErmReader_GotoPage(doc, page, false))
        return;

    (void)SDLView_SetPageEntryPosition(rtd, DrawSurface(), delta);
    *flags |= FLAG_RENDER;
}

static void HelpStepSelection(int dir, int height)
{
	SDLPanels_HelpStepSelection(dir, HelpVisibleLineCount(), height, g_gui_font_size);
}

/* Input has already been rotated into logical overlay coordinates. */
static int HelpScrollDirection(Uint8 button)
{
	if (button == SDL_CONTROLLER_BUTTON_DPAD_UP) return -1;
	if (button == SDL_CONTROLLER_BUTTON_DPAD_DOWN) return 1;
	return 0;
}

static void HelpListNavStart(Uint8 button, int dir)
{
	if (!dir) return;
	g_list_nav_dir = dir;
	g_list_nav_button = button;
	g_list_nav_next = SDL_GetTicks() + LIST_NAV_DELAY_MS;
}

static int HelpMaxScrollForHeight(int height)
{
	return SDLPanels_HelpMaxScroll(HelpVisibleLineCount(), height, g_gui_font_size);
}

static RState	OpenHelpPanel( unsigned short *flags )
{
	StopHeldZoom();
	if (g_help_active)
	{
		ListNavStop();
		g_help_active = false;
		*flags |= FLAG_OVERLAY;
		return g_help_return_state;
	}

	g_toc_active = false;
	ListNavStop();
	g_help_active = true;
	SDLPanels_ResetHelp();
	*flags |= FLAG_OVERLAY;
	return HELP;
}

static void RenderHelpContent(SDL_Surface *display, ErmReader_RTD *rtd)
{
	SDLPanels_HelpRow rows[HELP_LINE_COUNT];
	char text[HELP_LINE_COUNT][256];
	int count = 0, i;
	if (!g_help_active) return;
	for (i = 0; i < HELP_LINE_COUNT; i++) {
		int section;
		char source_text[256];
		const char *line;
		if (!HelpLineIsVisible(i)) continue;
		line = HelpLineText(rtd, i, source_text, sizeof(source_text));
		section = HelpSectionForLine(i);
		if (section >= 0)
			snprintf(text[count], sizeof(text[count]), "%s %s",
				SDLPanels_HelpSectionOpen(section) ? "-" : "+", line);
		else
			snprintf(text[count], sizeof(text[count]), "%s", line);
		rows[count].text = text[count];
		rows[count].section = section >= 0;
		count++;
	}
	SDLPanels_RenderHelp(display, g_gui_font_size, rtd->help_panel_width,
		rows, count, SDLPanels_HelpSelection(), SDLPanels_HelpScroll());
}

static RState MainMenuInput(ErmReader_RTD *rtd, Uint8 button, unsigned short *flags)
{
	switch (button)
	{
		case SDL_CONTROLLER_BUTTON_B:
			ListNavStop(); *flags |= FLAG_OVERLAY; return NORMAL;
		case SDL_CONTROLLER_BUTTON_DPAD_UP:
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
			SDLPanels_StepMainMenu(-1);
			*flags |= FLAG_OVERLAY; break;
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
			SDLPanels_StepMainMenu(1);
			*flags |= FLAG_OVERLAY; break;
		case SDL_CONTROLLER_BUTTON_A:
			ListNavStop();
			if (SDLPanels_MainMenuSelection() == 0) { *flags |= FLAG_OVERLAY; return OPTIONS; }
			if (SDLPanels_MainMenuSelection() == 1) {
				g_help_return_state = MAIN_MENU;
				return OpenHelpPanel(flags);
			}
			CloseCurrentFile(rtd, flags);
			return NORMAL;
		default: break;
	}
	return MAIN_MENU;
}

static RState OptionsInput(ErmReader_RTD *rtd, Uint8 button, unsigned short *flags)
{
	ErmReader_Document *doc = rtd->doc;
	SDL_Surface *display = DrawSurface();
	int direction = 0;

	if (button == SDL_CONTROLLER_BUTTON_B || button == SDL_CONTROLLER_BUTTON_START)
	{
		ListNavStop();
		*flags |= FLAG_OVERLAY;
		return MAIN_MENU;
	}
	if (button == SDL_CONTROLLER_BUTTON_DPAD_UP) {
		SDLPanels_StepOptions(-1);
		*flags |= FLAG_OVERLAY;
		return OPTIONS;
	}
	if (button == SDL_CONTROLLER_BUTTON_DPAD_DOWN) {
		SDLPanels_StepOptions(1);
		*flags |= FLAG_OVERLAY;
		return OPTIONS;
	}
	if (button == SDL_CONTROLLER_BUTTON_DPAD_LEFT)
		direction = -1;
	else if (button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT
		|| button == SDL_CONTROLLER_BUTTON_A)
		direction = 1;
	else
		return OPTIONS;

	switch (SDLPanels_OptionsSelection())
	{
		case 0:
			rtd->night = !rtd->night;
			break;
		case 1:
			/* Changing reading direction affects progression, not the current
			 * viewport. Keep the same page and pan position. */
			rtd->right_to_left = !rtd->right_to_left;
			break;
		case 2:
			rtd->side_by_side = !rtd->side_by_side;
			doc->xoffset = doc->yoffset = 0;
			if (LayoutDocumentForViewport(rtd, display))
				*flags |= FLAG_QUIT;
			break;
		case 3:
			if (!rtd->side_by_side) break;
			rtd->cover_page_offset = !rtd->cover_page_offset;
			doc->xoffset = doc->yoffset = 0;
			break;
		case 4:
			if (!db_is_reflowable(doc->doc)) break;
			if (db_cycle_reading_font(direction) == 0) {
				const char *family = db_get_reading_font();
				if (family)
					snprintf(rtd->reading_font, sizeof(rtd->reading_font), "%s", family);
				if (LayoutDocumentForViewport(rtd, display))
					*flags |= FLAG_QUIT;
			}
			break;
		case 5:
			if (direction > 0)
				doc->fit_method = doc->fit_method == WIDTH ? HEIGHT
					: doc->fit_method == HEIGHT ? PAGE : WIDTH;
			else
				doc->fit_method = doc->fit_method == WIDTH ? PAGE
					: doc->fit_method == PAGE ? HEIGHT : WIDTH;
			rtd->fit_method = doc->fit_method;
			doc->finescale = 1;
			doc->xoffset = doc->yoffset = 0;
			break;
		case 6:
			rtd->xbox_layout = !rtd->xbox_layout;
			break;
		case 7:
			rtd->face_buttons_rotate = !rtd->face_buttons_rotate;
			break;
		case 8:
			rtd->gui_font_size += direction * 2;
			if (rtd->gui_font_size < 14) rtd->gui_font_size = 14;
			if (rtd->gui_font_size > 30) rtd->gui_font_size = 30;
			g_gui_font_size = rtd->gui_font_size;
			break;
		default:
			break;
	}
	ErmReader_SaveSettings(rtd);
	if (SDLPanels_OptionsSelection() == 5)
		ErmReader_SaveDocumentState(doc);
	if (SDLPanels_OptionsSelection() <= 5)
		*flags |= FLAG_RENDER;
	else
		*flags |= FLAG_OVERLAY;
	return OPTIONS;
}

static RState HelpInput(ErmReader_RTD *rtd, Uint8 button, unsigned short *flags)
{
	int dir;
	int source_line = HelpLineAtVisibleIndex(SDLPanels_HelpSelection());
	int section = source_line >= 0 ? HelpSectionForLine(source_line) : -1;
	switch (button)
	{
		case SDL_CONTROLLER_BUTTON_B:
		case SDL_CONTROLLER_BUTTON_START:
			ListNavStop();
			g_help_active = false;
			*flags |= FLAG_OVERLAY;
			return g_help_return_state;
		case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
			AdjustPanelWidth(rtd, true, 1, flags);
			break;
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
			AdjustPanelWidth(rtd, true, -1, flags);
			break;
		default:
			dir = HelpScrollDirection(button);
			if (dir)
			{
				HelpStepSelection(dir, DrawSurface()->h);
				HelpListNavStart(button, dir);
				*flags |= FLAG_OVERLAY;
			}
			else if (section >= 0
				&& (button == SDL_CONTROLLER_BUTTON_DPAD_LEFT
					|| button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT))
			{
				bool open = button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
				if (SDLPanels_HelpSectionOpen(section) != open)
				{
					SDLPanels_SetHelpSectionOpen(section, open);
					if (!open)
					{
						int i;
						for (i = 0; i < SDLPanels_HelpSelection(); i++)
							if (HelpSectionForLine(HelpLineAtVisibleIndex(i)) == section)
								SDLPanels_SetHelpSelection(i);
					}
					if (SDLPanels_HelpScroll() > HelpMaxScrollForHeight(DrawSurface()->h))
						SDLPanels_SetHelpScroll(HelpMaxScrollForHeight(DrawSurface()->h));
					*flags |= FLAG_OVERLAY;
				}
			}
			break;
	}
	return HELP;
}

static RState	OpenTOCPanel( ErmReader_RTD *rtd, unsigned short *flags )
{
	ListNavStop();
	/* Opening an overlay must cancel any pending held-zoom repeat. */
	StopHeldZoom();
	/* Select tap toggles the TOC. */
	if (g_toc_active)
	{
		g_toc_active = false;
		*flags |= FLAG_OVERLAY;
		return NORMAL;
	}

	g_help_active = false;
	SDLPanels_TOCEnsureLoaded(rtd->doc->doc);
	SDLPanels_TOCReset();
	g_toc_active = true;
	*flags |= FLAG_OVERLAY;
	return TOC;
}

static RState NormalInput(ErmReader_RTD *rtd, Uint8 button, unsigned short *flags)
{
	ErmReader_Document *doc = rtd->doc;
	SDL_Surface *display = DrawSurface();

	switch (button)
	{
		case SDL_CONTROLLER_BUTTON_DPAD_UP:
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
			if (SDLView_ContinuousScrollBy(rtd, display,
				button == SDL_CONTROLLER_BUTTON_DPAD_UP ? -1 : 1))
				*flags |= FLAG_RENDER;
			break;
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
			if (rtd->side_by_side && doc->page_count > 1)
			{
				if (SDLView_ScrollLogicalPDFSpread(rtd, display, button))
					*flags |= FLAG_RENDER;
			}
			else if (SDLView_ScrollLogicalPDFPage(rtd, display, button))
				*flags |= FLAG_RENDER;
			break;
		case SDL_CONTROLLER_BUTTON_A:
			doc->fit_method = doc->fit_method == WIDTH ? HEIGHT
				: doc->fit_method == HEIGHT ? PAGE : WIDTH;
			rtd->fit_method = doc->fit_method;
			ErmReader_SaveSettings(rtd);
			doc->finescale = 1;
			doc->xoffset = doc->yoffset = 0;
			ShowActionMessage(doc->fit_method == WIDTH ? "Fit: width"
				: doc->fit_method == HEIGHT ? "Fit: height" : "Fit: page");
			*flags |= FLAG_RENDER;
			break;
		case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
		{
			int page_delta = LogicalShoulderPageDelta(rtd, button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER, 1);
			if (rtd->side_by_side && doc->page_count > 1)
			{
				if (SDLView_LogicalSpreadPageTurn(rtd, display, page_delta))
					*flags |= FLAG_RENDER;
			}
			else if (page_delta && ErmReader_GotoPage(doc,
				doc->page_cur + page_delta, true))
			{
				(void)SDLView_SetPageEntryPosition(rtd, display, page_delta);
				*flags |= FLAG_RENDER;
			}
			break;
		}
		case SDL_CONTROLLER_BUTTON_START:
			StopHeldZoom();
			SDLPanels_ResetMainMenu();
			*flags |= FLAG_RENDER;
			return MAIN_MENU;
		default:
			break;
	}
	return NORMAL;
}

/* Apply hotkey+button shortcuts directly from controller input. */
static void HotkeyChord(ErmReader_RTD *rtd, Uint8 button, unsigned short *flags)
{
	ErmReader_Document *doc = rtd->doc;
	SDL_Surface *display = DrawSurface();

	switch (button)
	{
		case SDL_CONTROLLER_BUTTON_B:
			rtd->night = !rtd->night;
			ShowActionMessage(rtd->night ? "Night mode ON" : "Night mode OFF");
			ErmReader_SaveSettings(rtd);
			*flags |= FLAG_RENDER;
			break;
		case SDL_CONTROLLER_BUTTON_X:
			rtd->cover_page_offset = !rtd->cover_page_offset;
			doc->xoffset = doc->yoffset = 0;
			ShowActionMessage(rtd->cover_page_offset
				? "Cover-page offset ON" : "Cover-page offset OFF");
			ErmReader_SaveSettings(rtd);
			*flags |= FLAG_RENDER;
			break;
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
			if (button == SDL_CONTROLLER_BUTTON_DPAD_LEFT)
				ErmReader_RotateRight(doc);
			else
				ErmReader_RotateLeft(doc);
			doc->xoffset = doc->yoffset = 0;
			if (LayoutDocumentForViewport(rtd, display))
				*flags |= FLAG_QUIT;
			else {
				ErmReader_SaveDocumentState(doc);
				ShowActionMessage((button == SDL_CONTROLLER_BUTTON_DPAD_LEFT)
					? "Rotation: clockwise" : "Rotation: counter-clockwise");
				*flags |= FLAG_RENDER;
			}
			break;
		case SDL_CONTROLLER_BUTTON_DPAD_UP:
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
			if (db_is_reflowable(doc->doc))
			{
				int delta = button == SDL_CONTROLLER_BUTTON_DPAD_UP ? 1 : -1;
				rtd->reading_font_size += delta;
				if (rtd->reading_font_size < 8) rtd->reading_font_size = 8;
				if (rtd->reading_font_size > 32) rtd->reading_font_size = 32;
				if (LayoutDocumentForViewport(rtd, display))
					*flags |= FLAG_QUIT;
				*flags |= FLAG_RENDER;
				{
					char message[96];
					snprintf(message, sizeof(message), "Font size: %d pt", rtd->reading_font_size);
					ShowActionMessage(message);
				}
				ErmReader_SaveSettings(rtd);
			}
			break;
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
			rtd->right_to_left = !rtd->right_to_left;
			ShowActionMessage(rtd->right_to_left ? "Manga mode" : "Regular mode");
			/* Reading direction changes page ordering, not the current viewport.
			 * Keep the user's pan position when toggling RTL/LTR. */
			ErmReader_SaveSettings(rtd);
			*flags |= FLAG_RENDER;
			break;
		case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
			rtd->side_by_side = !rtd->side_by_side;
			ShowActionMessage(rtd->side_by_side
				? "Dual-page mode" : "Single-page mode");
			doc->xoffset = doc->yoffset = 0;
			if (LayoutDocumentForViewport(rtd, display))
				*flags |= FLAG_QUIT;
			ErmReader_SaveSettings(rtd);
			*flags |= FLAG_RENDER;
			break;
		default:
			break;
	}
}
/* Print diagnostics only when SDL startup fails. Keep this compatible with
 * older SDL2 releases used by handheld firmware (including early 2.0.x).
 * SDL_GetVideoDriver enumerates drivers compiled into the loaded SDL library
 * and does not require successful video initialization. */
static void LogSDLInitFailure(const char *error)
{
	SDL_version compiled, linked;
	int i, driver_count;

	SDL_VERSION(&compiled);
	SDL_GetVersion(&linked);

	fprintf(stderr, "SDL initialization diagnostics:\n");
	fprintf(stderr, "  Compile-time SDL: %u.%u.%u\n",
		compiled.major, compiled.minor, compiled.patch);
	fprintf(stderr, "  Runtime SDL:      %u.%u.%u\n",
		linked.major, linked.minor, linked.patch);
	fprintf(stderr, "  Available video drivers:");

	driver_count = SDL_GetNumVideoDrivers();
	if (driver_count <= 0)
		fprintf(stderr, " (none)\n");
	else
	{
		fprintf(stderr, "\n");
		for (i = 0; i < driver_count; i++)
		{
			const char *name = SDL_GetVideoDriver(i);
			fprintf(stderr, "    %d: %s\n", i, name ? name : "(unknown)");
		}
	}

	fprintf(stderr, "  Active video driver: %s\n",
		SDL_GetCurrentVideoDriver()
			? SDL_GetCurrentVideoDriver() : "(not initialized)");
	fprintf(stderr, "  SDL_Init error: %s\n",
		error && *error ? error : "(no SDL error reported)");
}

static SDL_GameController *OpenFirstController( void )
{
	int i;

	for (i = 0; i < SDL_NumJoysticks(); i++)
	{
		SDL_GameController *controller;

		if (!SDL_IsGameController( i ))
			continue;

		controller = SDL_GameControllerOpen( i );
		if (controller)
			return controller;
	}

	return NULL;
}

static bool DocumentStateEqual( const ErmReader_Document *a, const ErmReader_Document *b )
{
	return a->page_cur == b->page_cur && a->xoffset == b->xoffset
		&& a->yoffset == b->yoffset && a->rotation == b->rotation
		&& a->fit_method == b->fit_method
		&& a->finescale == b->finescale;
}

/* Release reader-owned caches and SDL objects while SDL is still active.
 * Keep this as the single teardown path for both partial setup and normal exit. */
static void ShutdownReaderSession(void)
{
	SDLUI_Shutdown();

	SDLPanels_TOCClear();

	SDLView_Shutdown();

	DestroyFramebuffer();
	if (g_renderer) {
		SDL_DestroyRenderer(g_renderer);
		g_renderer = NULL;
	}
	if (g_window) {
		SDL_DestroyWindow(g_window);
		g_window = NULL;
	}
	g_miyoo_backend = false;
	SDL_Quit();
}

int	ErmReader_SDL_Main( ErmReader_RTD *rtd )
{
	SDL_GameController	*controller = NULL;
	SDL_Surface	*display;
	SDL_Event	event;
	unsigned short	flags = FLAG_RENDER;
	unsigned char	event_count;
	ErmReader_Document state_snapshot;
	bool state_dirty = false;
	Uint32 state_save_at = 0;
	int exit_status = 0;

	/* The interactive reader is entered only after a successful document open. */
	if (!rtd || !rtd->doc || !rtd->doc->doc)
	{
		fprintf(stderr, "ermReader: interactive reader requires an open document\n");
		return ERMREADER_EXIT_OPEN_ERROR;
	}

	g_help_reflowable_document = db_is_reflowable(rtd->doc->doc);
	g_gui_font_size = rtd->gui_font_size >= 14 && rtd->gui_font_size <= 30
		? rtd->gui_font_size : 21;

	if (SDL_Init( SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER ))
	{
		char sdl_error[512];
		snprintf(sdl_error, sizeof(sdl_error), "%s", SDL_GetError());
		fprintf(stderr, "SDL_Init failed: %s\n", sdl_error);
		LogSDLInitFailure(sdl_error);
		ShutdownReaderSession();
		return ERMREADER_EXIT_SDL_INIT;
	}

	/* Cache the video backend once; input events are processed continuously. */
	{
		const char *video_driver = SDL_GetCurrentVideoDriver();
		g_miyoo_backend = video_driver && strcmp(video_driver, "mmiyoo") == 0;
	}

	/* Open the first recognized SDL GameController at startup. */
	SDL_GameControllerEventState( SDL_ENABLE );
	controller = OpenFirstController();

	/* SDL2: window + renderer, drawing goes into an off-screen XRGB8888 framebuffer (see Present) */
	{
		Uint32	wflags = SDL_WINDOW_RESIZABLE;
		int	ww, wh, ow, oh;
		SDL_DisplayMode dm;

		g_display_rotation = rtd->display_rotation & 3;
		g_reader_rotation = rtd->doc->rotation & 3;
		if (rtd->flags & ERMREADER_FULLSCREEN)
			wflags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
		if (SDL_GetDesktopDisplayMode( 0, &dm ) == 0)
		{
			ww = dm.w;
			wh = dm.h;
		}
		else
		{
			ww = 640;
			wh = 480;
		}

		/* SDL reads SDL_RENDER_DRIVER and SDL_RENDER_VSYNC from the process
		 * environment as hints. Do not set either here: launchers must be able
		 * to choose per-device defaults. Read them back for diagnostics before
		 * SDL_CreateRenderer consumes them. */
		{
			const char *renderer_hint = SDL_GetHint( SDL_HINT_RENDER_DRIVER );
			const char *vsync_hint = SDL_GetHint( SDL_HINT_RENDER_VSYNC );
			fprintf( stderr, "SDL renderer preference: %s\n",
				 renderer_hint && *renderer_hint ? renderer_hint : "(SDL default)" );
			fprintf( stderr, "SDL VSync preference: %s\n",
				 vsync_hint && *vsync_hint
					? (SDL_GetHintBoolean( SDL_HINT_RENDER_VSYNC, SDL_FALSE ) ? "on" : "off")
					: "(SDL default: off)" );
		}
		SDL_SetHint( SDL_HINT_RENDER_SCALE_QUALITY, "0" );
		g_window = SDL_CreateWindow( "ermReader - the document reader", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, ww, wh, wflags );
		g_renderer = g_window ? SDL_CreateRenderer( g_window, -1, 0 ) : NULL;
		if (g_renderer)
		{
			SDL_RendererInfo info;
			const char *video_driver = SDL_GetCurrentVideoDriver();
			fprintf( stderr, "SDL video driver: %s\n", video_driver ? video_driver : "(none)" );
			if (SDL_GetRendererInfo( g_renderer, &info ) == 0)
			{
				fprintf( stderr, "SDL renderer: %s (flags=0x%08x, max texture=%dx%d)\n",
					info.name ? info.name : "(unknown)", info.flags, info.max_texture_width, info.max_texture_height );
				fprintf( stderr, "SDL VSync active: %s\n",
					(info.flags & SDL_RENDERER_PRESENTVSYNC) ? "yes" : "no" );
			}
			else
				fprintf( stderr, "SDL_GetRendererInfo failed: %s\n", SDL_GetError() );
		}
		if (!g_window || !g_renderer || SDL_GetRendererOutputSize( g_renderer, &ow, &oh ) ||
			CreateFramebuffer(((g_reader_rotation + g_display_rotation) & 1) ? oh : ow,
			((g_reader_rotation + g_display_rotation) & 1) ? ow : oh))
		{
			fprintf( stderr, "SDL display setup failed: %s\n", SDL_GetError() );
			if (controller) SDL_GameControllerClose( controller );
			ShutdownReaderSession();
			return ERMREADER_EXIT_DISPLAY;
		}
		display = DrawSurface();
	}

	if (LayoutDocumentForViewport(rtd, display))
	{
		fprintf(stderr, "ermReader: initial document layout failed\n");
		if (controller) SDL_GameControllerClose(controller);
		ShutdownReaderSession();
		return ERMREADER_EXIT_RENDER;
	}

	state_snapshot = *rtd->doc;
	g_page_indicator_page = rtd->doc->page_cur;

	do
	{
		if ((flags & FLAG_QUIT))
			break;
		if (!DocumentStateEqual( &state_snapshot, rtd->doc ))
		{
			state_snapshot = *rtd->doc;
			state_dirty = true;
			state_save_at = SDL_GetTicks() + 750;
		}
		/* Check deadlines on every loop, not only when the event queue becomes
		 * idle. Continuous SDL input must not starve state saving or navigation. */
		if (state_dirty && SDL_TICKS_PASSED( SDL_GetTicks(), state_save_at ))
		{
			ErmReader_SaveDocumentState( rtd->doc );
			state_dirty = false;
		}
		if (g_zoom_button >= 0 && !g_hotkey_button_held
			&& g_state == NORMAL && SDL_TICKS_PASSED(SDL_GetTicks(), g_zoom_next))
		{
			if (ApplyHeldZoom(rtd, display, (Uint8)g_zoom_button))
				flags |= FLAG_RENDER;
			g_zoom_repeated = true;
			g_zoom_next = SDL_GetTicks() + ZOOM_REPEAT_RATE_MS;
		}
		if (g_list_nav_dir && SDL_TICKS_PASSED(SDL_GetTicks(), g_list_nav_next))
		{
			if (g_state == NORMAL)
			{
				g_state = NormalInput(rtd, (Uint8)g_list_nav_button, &flags);
				flags |= FLAG_OVERLAY;
			}
			else if (g_state == TOC)
			{
				SDLPanels_TOCStepSelection(g_list_nav_dir);
				flags |= FLAG_OVERLAY;
			}
			else if (g_state == HELP)
			{
				HelpStepSelection(g_list_nav_dir, display->h);
				flags |= FLAG_OVERLAY;
			}
			else if (g_state == MAIN_MENU)
			{
				SDLPanels_StepMainMenu(g_list_nav_dir);
				flags |= FLAG_OVERLAY;
			}
			else if (g_state == OPTIONS)
			{
				SDLPanels_StepOptions(g_list_nav_dir);
				flags |= FLAG_OVERLAY;
			}
			g_list_nav_next = SDL_GetTicks() + LIST_NAV_RATE_MS;
		}
		if (g_page_indicator_until && SDL_TICKS_PASSED(SDL_GetTicks(), g_page_indicator_until))		{
			g_page_indicator_until = 0;
			if (g_state == NORMAL) flags |= FLAG_OVERLAY;
		}
		if (g_action_message_until && SDL_TICKS_PASSED(SDL_GetTicks(), g_action_message_until))
		{
			g_action_message_until = 0;
			g_action_message[0] = '\0';
			if (g_state == NORMAL) flags |= FLAG_OVERLAY;
		}
		if (rtd->doc->page_cur != g_page_indicator_page)
		{
			g_page_indicator_page = rtd->doc->page_cur;
			g_page_indicator_pending = 1;
			flags |= FLAG_RENDER;
		}
		if (flags & (FLAG_RENDER | FLAG_OVERLAY))
		{
			bool render_content = (flags & FLAG_RENDER) != 0;
			bool render_overlay = render_content || (flags & FLAG_OVERLAY) != 0;
			int failed_page = rtd->doc->page_cur;
			int render_result = Render(rtd, &failed_page, render_content, render_overlay);
			if (render_result)
			{
				if (render_result == -2)
				{
					exit_status = ERMREADER_EXIT_RESIZE;
					flags |= FLAG_QUIT;
					continue;
				}
				if (!g_has_presented_frame && !g_rendered_content_this_frame)
				{
					if (rtd->side_by_side && rtd->doc->page_count > 1)
					{
						int lp, rp, lw, lh, rw, rh, group_end;
						double scale;
						group_end = rtd->doc->page_cur;
						if (SDLView_GetLogicalSpreadMetrics(rtd, DrawSurface(), &scale,
							&lp, &rp, &lw, &lh, &rw, &rh))
							group_end = lp > rp ? lp : rp;
						if (failed_page > group_end) group_end = failed_page;
						if (group_end + 1 < rtd->doc->page_count)
							rtd->doc->page_cur = group_end + 1;
						else if (group_end > 0)
							rtd->doc->page_cur = group_end - 1;
					}
					else if (failed_page + 1 < rtd->doc->page_count) rtd->doc->page_cur = failed_page + 1;
					else if (failed_page > 0) rtd->doc->page_cur = failed_page - 1;
					ErmReader_SaveDocumentState(rtd->doc);
					exit_status = ERMREADER_EXIT_RENDER;
					flags |= FLAG_QUIT;
					continue;
				}
				fprintf(stderr, "ermReader: page %d is incomplete; showing an error placeholder.\n", failed_page + 1);
			}
			/* Render may recreate the logical framebuffer after a reader rotation. */
			display = DrawSurface();
			g_has_presented_frame = true;
			flags &= (unsigned short)~(FLAG_RENDER | FLAG_OVERLAY);
		}

		event_count = 0;
		{
			Uint32 now = SDL_GetTicks();
			int timeout = -1;
			if (g_list_nav_dir)
				timeout = SDL_TICKS_PASSED(now, g_list_nav_next) ? 0 : (int)(g_list_nav_next - now);
			if (g_zoom_button >= 0 && !g_hotkey_button_held && g_state == NORMAL)
			{
				int remaining = SDL_TICKS_PASSED(now, g_zoom_next) ? 0 : (int)(g_zoom_next - now);
				if (timeout < 0 || remaining < timeout) timeout = remaining;
			}
			if (state_dirty)
			{
				int remaining = SDL_TICKS_PASSED(now, state_save_at) ? 0 : (int)(state_save_at - now);
				if (timeout < 0 || remaining < timeout) timeout = remaining;
			}
			if (g_page_indicator_until)
			{
				int remaining = SDL_TICKS_PASSED(now, g_page_indicator_until) ? 0 : (int)(g_page_indicator_until - now);
				if (timeout < 0 || remaining < timeout) timeout = remaining;
			}
			if (g_action_message_until)
			{
				int remaining = SDL_TICKS_PASSED(now, g_action_message_until) ? 0 : (int)(g_action_message_until - now);
				if (timeout < 0 || remaining < timeout) timeout = remaining;
			}
			if (timeout >= 0)
			{
				if (!SDL_WaitEventTimeout(&event, timeout)) continue;
			}
			else if (!SDL_WaitEvent(&event))
		{
				fprintf( stderr, "ermReader: SDL event wait failed: %s\n", SDL_GetError() );
				exit_status = ERMREADER_EXIT_EVENT;
				flags |= FLAG_QUIT;
				continue;
			}
		}

		do
		{
			if (TranslateMiyooKeyboardEvent(&event))
				event.type = SDL_USEREVENT; /* Ignore SDL key-repeat events. */
			switch (event.type)
			{
				case SDL_QUIT: flags |= FLAG_QUIT; break;
				case SDL_CONTROLLERBUTTONDOWN:
				{
					Uint8 button = MapControllerButton(rtd, event.cbutton.button);
					if (button == READER_HOTKEY_BUTTON)
					{
						ListNavStop();
						StopHeldZoom();
						g_hotkey_button_held = true; g_hotkey_chord_used = false;
						break;
					}
					if (button == SDL_CONTROLLER_BUTTON_START)
					{
						if (g_hotkey_button_held) g_hotkey_chord_used = true;
						else if (g_state == NORMAL)
						{
							ListNavStop();
							StopHeldZoom();
							SDLPanels_ResetMainMenu();
							g_state = MAIN_MENU;
							flags |= FLAG_OVERLAY;
						}
						else if (g_state == MAIN_MENU)
						{
							ListNavStop();
							g_state = NORMAL;
							flags |= FLAG_OVERLAY;
						}
						else if (g_state == OPTIONS)
						{
							ListNavStop();
							g_state = MAIN_MENU;
							flags |= FLAG_OVERLAY;
						}
						else if (g_state == TOC) g_state = TOCInput(rtd, button, &flags);
						else if (g_state == HELP) g_state = HelpInput(rtd, button, &flags);
						break;
					}
					if (button == SDL_CONTROLLER_BUTTON_GUIDE)
					{
						StopHeldZoom();
						if (g_state != NORMAL || g_toc_active || g_help_active)
						{ ListNavStop(); g_state = NORMAL; g_toc_active = g_help_active = false; flags |= FLAG_OVERLAY; }
						else CloseCurrentFile( rtd, &flags );
						break;
					}
					if (button == SDL_CONTROLLER_BUTTON_B && !g_hotkey_button_held && g_state == NORMAL)
					{
						ListNavStop();
						flags |= FLAG_QUIT;
						break;
					}
					if (g_hotkey_button_held)
					{
						if (button == SDL_CONTROLLER_BUTTON_B || button == SDL_CONTROLLER_BUTTON_X
							|| button == SDL_CONTROLLER_BUTTON_Y || button == SDL_CONTROLLER_BUTTON_DPAD_UP
							|| button == SDL_CONTROLLER_BUTTON_DPAD_DOWN
							|| button == SDL_CONTROLLER_BUTTON_DPAD_LEFT || button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT
							|| button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER || button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)
						{
							/* The held hotkey owns this input; cancel any pending normal repeat. */
							ListNavStop();
							StopHeldZoom();
							g_hotkey_chord_used = true;
							if (g_state == NORMAL) HotkeyChord( rtd, button, &flags );
							else if (g_state == TOC) g_state = TOCInput( rtd, button, &flags );
							else if (g_state == HELP) g_state = HelpInput( rtd, button, &flags );
							else if (g_state == MAIN_MENU) g_state = MainMenuInput(rtd, button, &flags);
							else if (g_state == OPTIONS) g_state = OptionsInput(rtd, button, &flags);
						}
						else if (g_state == TOC) g_state = TOCInput( rtd, button, &flags );
						else if (g_state == HELP) g_state = HelpInput( rtd, button, &flags );
						else if (g_state == MAIN_MENU) g_state = MainMenuInput(rtd, button, &flags);
						else if (g_state == OPTIONS) g_state = OptionsInput(rtd, button, &flags);
						break;
					}
					if ((button == SDL_CONTROLLER_BUTTON_X || button == SDL_CONTROLLER_BUTTON_Y)
						&& g_state == NORMAL)
					{
						g_zoom_button = button;
						g_zoom_repeated = false;
						g_zoom_next = SDL_GetTicks() + ZOOM_REPEAT_DELAY_MS;
					}
					else if (g_state == TOC) g_state = TOCInput( rtd, button, &flags );
					else if (g_state == HELP) g_state = HelpInput( rtd, button, &flags );
					else if (g_state == MAIN_MENU)
					{
						g_state = MainMenuInput(rtd, button, &flags);
						if (IsDpadButton(button) && g_state == MAIN_MENU) ListNavStart(button);
					}
					else if (g_state == OPTIONS)
					{
						g_state = OptionsInput(rtd, button, &flags);
						if ((button == SDL_CONTROLLER_BUTTON_DPAD_UP
							|| button == SDL_CONTROLLER_BUTTON_DPAD_DOWN)
							&& g_state == OPTIONS) ListNavStart(button);
					}
					else if (g_state == NORMAL)
					{
						g_state = NormalInput( rtd, button, &flags );
						if (IsDpadButton(button)) ListNavStart(button);
					}
					break;
				}
						case SDL_CONTROLLERBUTTONUP:
				{
					Uint8 button = MapControllerButton(rtd, event.cbutton.button);
					if (button == READER_HOTKEY_BUTTON)
					{
						g_hotkey_button_held = false;
						if (!g_hotkey_chord_used)
						{
							g_state = OpenTOCPanel( rtd, &flags );
						}
						g_hotkey_chord_used = false;
					}
					else if (button == g_list_nav_button)
						ListNavStop();
					else if ((button == SDL_CONTROLLER_BUTTON_X || button == SDL_CONTROLLER_BUTTON_Y)
						&& button == g_zoom_button)
					{
						if (!g_zoom_repeated && g_state == NORMAL
							&& ApplyHeldZoom(rtd, display, button))
							flags |= FLAG_RENDER;
						StopHeldZoom();
					}
					break;
				}
				case SDL_CONTROLLERAXISMOTION:
					if (event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)
					{
						bool left = event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT;
						bool *held = left ? &g_l2_held : &g_r2_held;
						bool down = event.caxis.value > 16000;
						if (down && !*held && !g_hotkey_button_held && g_state == NORMAL)
						{
							int delta = LogicalShoulderPageDelta(rtd, left, 10);
							SkipPages(rtd->doc, rtd, delta, &flags);
						}
						*held = down;
					}
					break;
				case SDL_WINDOWEVENT:
					if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED)
					{
						int ow, oh, logical_w, logical_h;
						SDL_GetRendererOutputSize(g_renderer, &ow, &oh);
						logical_w = ((g_reader_rotation + g_display_rotation) & 1) ? oh : ow;
						logical_h = ((g_reader_rotation + g_display_rotation) & 1) ? ow : oh;
						if (logical_w != display->w || logical_h != display->h)
						{
							if (CreateFramebuffer(logical_w, logical_h))
							{
								fprintf( stderr, "ermReader: resize failed: %s\n", SDL_GetError() );
								exit_status = ERMREADER_EXIT_RESIZE;
								flags |= FLAG_QUIT;
								break;
							}
							display = DrawSurface();
							if (LayoutDocumentForViewport(rtd, display))
							{
								exit_status = ERMREADER_EXIT_RENDER;
								flags |= FLAG_QUIT;
								break;
							}

						}
						flags |= FLAG_RENDER;
					}
					else if (event.window.event == SDL_WINDOWEVENT_EXPOSED || event.window.event == SDL_WINDOWEVENT_RESTORED)
						flags |= FLAG_RENDER;
					break;
				default:
					/* Unrelated SDL events are ignored. */
					break;
			}

			event_count++;

		}	while (event_count && SDL_PollEvent( &event ));

	}	while (!(flags&FLAG_QUIT));

	ErmReader_SaveAllLastPages( rtd );
	if (controller) SDL_GameControllerClose( controller );
	ShutdownReaderSession();

	return exit_status;
}
