/* Centered main-menu and options-panel rendering. */
#include <stdio.h>
#include <string.h>
#if defined(__has_include)
# if __has_include(<SDL.h>)
#  include <SDL.h>
# else
#  include <SDL2/SDL.h>
# endif
#else
# include <SDL.h>
#endif
#include "ermreader.h"
#include "document_backend.h"
#include "sdl_ui_text.h"
#include "sdl_panels.h"

static int PanelScale(int value, int gui_font_size)
{
 int size = gui_font_size > 0 ? gui_font_size : 21;
 return (value * size + 10) / 21;
}

static void PanelDrawUtf8Pixels(SDL_Surface *display, int gui_font_size, int x, int y, int max_w, int line_h, int font_size, const char *utf8, Uint8 r, Uint8 g, Uint8 b)
{
	int css_y = (y * 3 + 2) / 4;
	int css_line_h = (line_h * 3 + 2) / 4;
	int css_font_size = (PanelScale(font_size, gui_font_size) * 3 + 2) / 4;

	if (!utf8 || !*utf8 || max_w <= 0 || css_line_h < 6)
		return;
	SDLUI_QueueText(display, x, css_y, max_w, css_line_h, css_font_size,
		utf8, r, g, b);
}

static void PanelQueueTextWithRowHighlightPixels(SDL_Surface *display, int gui_font_size, int x, int y, int max_width, int line_height, int font_size, const char *text, Uint8 r, Uint8 g, Uint8 b, int highlight_x, int highlight_width, int highlight_height, Uint32 highlight_color)
{
	SDLUI_QueueTextWithRowHighlight(display, x, (y * 3 + 2) / 4,
		max_width, (PanelScale(line_height, gui_font_size) * 3 + 2) / 4,
		(PanelScale(font_size, gui_font_size) * 3 + 2) / 4, text, r, g, b,
		highlight_x, highlight_width, highlight_height, highlight_color);
}

void SDLPanels_RenderMainMenu(SDL_Surface *display, int gui_font_size, int selection)
{
	SDL_Rect panel, border;
	int panel_w = display->w < PanelScale(480, gui_font_size) ? display->w - PanelScale(24, gui_font_size) : PanelScale(420, gui_font_size);
	int panel_h = PanelScale(244, gui_font_size);
	int x = (display->w - panel_w) / 2;
	int y = (display->h - panel_h) / 2;
	int pad = PanelScale(24, gui_font_size), row_y = y + PanelScale(76, gui_font_size), row_gap = PanelScale(44, gui_font_size), i;
	const char *items[] = { "Options", "Help", "Exit" };
	Uint32 background = SDL_MapRGBA(display->format, 0x20, 0x20, 0x20, 0xF4);
	Uint32 outline = SDL_MapRGBA(display->format, 0x88, 0x88, 0x98, 0xFF);
	Uint32 selected = SDL_MapRGBA(display->format, 0x2E, 0x2E, 0x5E, 0xFF);

	panel.x = x; panel.y = y; panel.w = panel_w; panel.h = panel_h;
	SDL_FillRect(display, &panel, background);
	border = panel;
	border.h = PanelScale(2, gui_font_size); SDL_FillRect(display, &border, outline);
	border.y = y + panel_h - PanelScale(2, gui_font_size); SDL_FillRect(display, &border, outline);
	border = panel; border.w = PanelScale(2, gui_font_size); SDL_FillRect(display, &border, outline);
	border.x = x + panel_w - PanelScale(2, gui_font_size); SDL_FillRect(display, &border, outline);

	PanelDrawUtf8Pixels(display, gui_font_size, x + pad, y + PanelScale(20, gui_font_size), panel_w - 2 * pad,
		PanelScale(34, gui_font_size), 26, "Menu", 0xF0, 0xF0, 0xF0);
	for (i = 0; i < 3; i++)
	{
		int item_y = row_y + i * row_gap;
		if (i == selection)
			PanelQueueTextWithRowHighlightPixels(display, gui_font_size, x + pad, item_y,
				panel_w - 2 * pad, 30, 22, items[i], 0xFF, 0xFF, 0x00,
				x + PanelScale(12, gui_font_size), panel_w - PanelScale(24, gui_font_size), PanelScale(34, gui_font_size), selected);
		else
			PanelDrawUtf8Pixels(display, gui_font_size, x + pad, item_y, panel_w - 2 * pad,
				PanelScale(30, gui_font_size), 22, items[i], 0xD0, 0xD0, 0xD0);
	}
	PanelDrawUtf8Pixels(display, gui_font_size, x + pad, y + panel_h - PanelScale(30, gui_font_size),
		panel_w - 2 * pad, PanelScale(20, gui_font_size), 14, "A: select    B: close",
		0x90, 0x90, 0xA0);
}

void SDLPanels_RenderOptionsPanel(SDL_Surface *display, ErmReader_RTD *rtd, int gui_font_size, int selection)
{
	ErmReader_Document *doc = rtd->doc;
	SDL_Rect panel, border;
	int panel_w = display->w * 3 / 5;
	int panel_h = PanelScale(500, gui_font_size);
	int x, y;
	int pad = PanelScale(24, gui_font_size), row_y, row_gap = PanelScale(38, gui_font_size), i;
	Uint32 selected = SDL_MapRGBA(display->format, 0x2E, 0x2E, 0x5E, 0xFF);
	char row_text[9][96], gui_size[24], reading_font[128];
	const char *labels[9] = {
		"Night mode", "Reading direction", "Dual-page mode",
		"Cover-page offset", "Reading font family", "Page fit",
		"Controller layout", "Rotate face buttons", "GUI font size"
	};
	const char *values[9];

	if (panel_w < PanelScale(360, gui_font_size)) panel_w = display->w - PanelScale(24, gui_font_size);
	if (panel_w > PanelScale(560, gui_font_size)) panel_w = PanelScale(560, gui_font_size);
	if (panel_h > display->h - PanelScale(24, gui_font_size)) panel_h = display->h - PanelScale(24, gui_font_size);
	x = (display->w - panel_w) / 2;
	y = (display->h - panel_h) / 2;
	row_y = y + PanelScale(78, gui_font_size);

	snprintf(gui_size, sizeof(gui_size), "%d px", rtd->gui_font_size);
	values[8] = gui_size;
	snprintf(reading_font, sizeof(reading_font), "%s",
		db_is_reflowable(doc->doc)
			? (db_get_reading_font() ? db_get_reading_font() : "Default")
			: "Not available");
	values[4] = reading_font;
	values[0] = rtd->night ? "On" : "Off";
	values[1] = rtd->right_to_left ? "Right to left" : "Left to right";
	values[2] = rtd->side_by_side ? "On" : "Off";
	values[3] = rtd->cover_page_offset ? "On" : "Off";
	values[5] = doc->fit_method == HEIGHT ? "Height"
		: doc->fit_method == PAGE ? "Page" : "Width";
	values[6] = rtd->xbox_layout ? "Xbox" : "Nintendo";
	values[7] = rtd->face_buttons_rotate ? "On" : "Off";

	panel.x = x; panel.y = y; panel.w = panel_w; panel.h = panel_h;
	SDL_FillRect(display, &panel,
		SDL_MapRGBA(display->format, 0x30, 0x30, 0x30, 0xF4));
	border = panel;
	border.h = PanelScale(2, gui_font_size);
	SDL_FillRect(display, &border,
		SDL_MapRGBA(display->format, 0x88, 0x88, 0x98, 0xFF));
	border.y = y + panel_h - PanelScale(2, gui_font_size);
	SDL_FillRect(display, &border,
		SDL_MapRGBA(display->format, 0x88, 0x88, 0x98, 0xFF));

	PanelDrawUtf8Pixels(display, gui_font_size, x + pad, y + PanelScale(18, gui_font_size), panel_w - 2 * pad,
		PanelScale(34, gui_font_size), 26, "Options", 0xF0, 0xF0, 0xF0);
	for (i = 0; i < 9; i++) {
		int item_y = row_y + i * row_gap;
		int disabled = (i == 3 && !rtd->side_by_side)
			|| (i == 4 && !db_is_reflowable(doc->doc));
		Uint8 color = disabled ? 0x70 : 0xD8;
		snprintf(row_text[i], sizeof(row_text[i]), "%s: %s",
			labels[i], values[i]);
		if (i == selection)
			PanelQueueTextWithRowHighlightPixels(display, gui_font_size, x + pad, item_y,
				panel_w - 2 * pad, 28, 19, row_text[i], 0xFF, 0xFF, 0x00,
				x + PanelScale(12, gui_font_size), panel_w - PanelScale(24, gui_font_size), PanelScale(32, gui_font_size), selected);
		else
			PanelDrawUtf8Pixels(display, gui_font_size, x + pad, item_y, panel_w - 2 * pad,
				PanelScale(28, gui_font_size), PanelScale(19, gui_font_size), row_text[i], color, color, color);
	}
	PanelDrawUtf8Pixels(display, gui_font_size, x + pad, y + panel_h - PanelScale(34, gui_font_size),
		panel_w - 2 * pad, PanelScale(20, gui_font_size), 14,
		"Up/Down: choose   Left/Right or A: change   B: back",
		0x90, 0x90, 0xA0);
}
