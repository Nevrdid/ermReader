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

static void PanelDrawUtf8(SDL_Surface *display, int gui_font_size, int x, int y,
 int max_w, int line_h, int font_size, const char *utf8, Uint8 r, Uint8 g, Uint8 b)
{
 if (!utf8 || !*utf8 || max_w <= 0 || line_h < 6) return;
 SDLUI_QueueText(display, x, y, max_w, line_h,
  PanelScale(font_size, gui_font_size), utf8, r, g, b);
}

static void PanelQueueTextWithRowHighlight(SDL_Surface *display, int gui_font_size,
 int x, int y, int max_width, int line_height, int font_size,
 const char *text, Uint8 r, Uint8 g, Uint8 b, int highlight_x,
 int highlight_width, int highlight_height, Uint32 highlight_color)
{
 SDLUI_QueueTextWithRowHighlight(display, x, y, max_width,
  PanelScale(line_height, gui_font_size),
  PanelScale(font_size, gui_font_size), text, r, g, b,
  highlight_x, highlight_width, highlight_height, highlight_color);
}

static void PanelQueueTextWithRowHighlightPixels(SDL_Surface *display, int gui_font_size, int x, int y, int max_width, int line_height, int font_size, const char *text, Uint8 r, Uint8 g, Uint8 b, int highlight_x, int highlight_width, int highlight_height, Uint32 highlight_color)
{
	SDLUI_QueueTextWithRowHighlight(display, x, (y * 3 + 2) / 4,
		max_width, (PanelScale(line_height, gui_font_size) * 3 + 2) / 4,
		(PanelScale(font_size, gui_font_size) * 3 + 2) / 4, text, r, g, b,
		highlight_x, highlight_width, highlight_height, highlight_color);
}


static int PanelEstimateTextWidth(const char *text, int font_size)
{
	const unsigned char *p = (const unsigned char *)text;
	int width = 0;
	for (; p && *p; p++) {
		int units = 55;
		if (*p == ' ') units = 28;
		else if (strchr("ilI.,:;!'|", *p)) units = 25;
		else if (strchr("mwMW@%&", *p)) units = 85;
		else if (strchr("ABCDEFGHJKLMNOPQRSTUVWXYZ", *p)) units = 65;
		width += (font_size * units + 99) / 100;
	}
	return width;
}

static int PanelFitFont(const char *text, int width, int preferred, int minimum)
{
	int estimate;
	if (!text || width <= 0 || preferred <= 0) return preferred;
	estimate = PanelEstimateTextWidth(text, preferred);
	if (estimate <= width) return preferred;
	estimate = preferred * width / estimate;
	return estimate < minimum ? minimum : estimate;
}

static void PanelFill(SDL_Surface *display, SDL_Rect *rect, Uint8 r, Uint8 g, Uint8 b)
{
	SDL_FillRect(display, rect, SDL_MapRGBA(display->format, r, g, b, 0xFF));
}

static void PanelFooter(SDL_Surface *display, int gui_font_size, int x, int y,
	int width, const char *text)
{
	int font = PanelFitFont(text, (width * 3) / 4,
		PanelScale(14, gui_font_size), 8);
	SDLUI_QueueText(display, x, (y * 3 + 2) / 4, width,
		PanelScale(20, gui_font_size), font, text, 0xA0, 0xA0, 0xB0);
}


/* Navigation state belongs to the panel subsystem; the reader supplies
 * input events and remains responsible for the actions those selections trigger. */
static int g_menu_selection;
static int g_options_selection;
static int g_help_selection;
static int g_help_scroll;
static int g_help_sections[5];

void SDLPanels_ResetMainMenu(void) { g_menu_selection = 0; }
int SDLPanels_MainMenuSelection(void) { return g_menu_selection; }
void SDLPanels_StepMainMenu(int direction)
{
	g_menu_selection = (g_menu_selection + (direction > 0 ? 1 : 2)) % 3;
}
void SDLPanels_ResetOptions(void) { g_options_selection = 0; }
int SDLPanels_OptionsSelection(void) { return g_options_selection; }
void SDLPanels_StepOptions(int direction)
{
	g_options_selection = (g_options_selection + (direction > 0 ? 1 : 8)) % 9;
}
void SDLPanels_ResetHelp(void)
{
	int i;
	g_help_selection = 0;
	g_help_scroll = 0;
	for (i = 0; i < 5; i++) g_help_sections[i] = 0;
}
int SDLPanels_HelpSelection(void) { return g_help_selection; }
void SDLPanels_SetHelpSelection(int selection)
{
	g_help_selection = selection < 0 ? 0 : selection;
}
int SDLPanels_HelpScroll(void) { return g_help_scroll; }
void SDLPanels_SetHelpScroll(int scroll)
{
	g_help_scroll = scroll < 0 ? 0 : scroll;
}
int SDLPanels_HelpSectionOpen(int section)
{
	return section >= 0 && section < 5 ? g_help_sections[section] : 0;
}
void SDLPanels_SetHelpSectionOpen(int section, int open)
{
	if (section >= 0 && section < 5) g_help_sections[section] = open != 0;
}
int SDLPanels_HelpMaxScroll(int count, int height, int gui_font_size)
{
	int visible = (height - PanelScale(88, gui_font_size))
		/ PanelScale(36, gui_font_size);
	if (visible < 1) visible = 1;
	return count > visible ? count - visible : 0;
}
void SDLPanels_HelpStepSelection(int direction, int count, int height,
	int gui_font_size)
{
	int visible = (height - PanelScale(88, gui_font_size))
		/ PanelScale(36, gui_font_size);
	int anchor = ((height * 3 / 4) - PanelScale(80, gui_font_size))
		/ PanelScale(36, gui_font_size) + 1;
	int max_scroll;
	if (visible < 1) visible = 1;
	if (anchor < 1) anchor = 1;
	if (direction > 0 && g_help_selection < count - 1) g_help_selection++;
	else if (direction < 0 && g_help_selection > 0) g_help_selection--;
	max_scroll = count > visible ? count - visible : 0;
	if (g_help_selection < g_help_scroll) g_help_scroll = g_help_selection;
	else if (g_help_selection >= g_help_scroll + anchor)
		g_help_scroll = g_help_selection - anchor + 1;
	if (g_help_scroll > max_scroll) g_help_scroll = max_scroll;
}


void SDLPanels_RenderTOC(SDL_Surface *display, int gui_font_size, int panel_width,
	const SDLPanels_TOCRow *rows, int count, int selection)
{
	SDL_Rect panel;
	int extent = display->w * panel_width / 100;
	int pad = PanelScale(8, gui_font_size);
	int x = pad, y = pad, line_h = PanelScale(27, gui_font_size);
	int visual_h = (line_h * 4 + 2) / 3;
	int footer_h = PanelScale(40, gui_font_size);
	int max_lines, start = 0, i, indent_step = PanelScale(21, gui_font_size);
	const char *footer = "A: go  Y: find  B: back  L1/R1: width";
	panel.x = 0; panel.y = 0; panel.w = extent; panel.h = display->h;
	PanelFill(display, &panel, 0x30, 0x30, 0x30);
	PanelDrawUtf8(display, gui_font_size, x, y, extent - 2 * pad,
		line_h, 21, "Table of Contents", 0xE8, 0xE8, 0xE8);
	y += PanelScale(36, gui_font_size);
	if (visual_h < line_h) visual_h = line_h;
	max_lines = (display->h - footer_h - y) / visual_h;
	if (max_lines < 0) max_lines = 0;
	if (count <= 0) {
		PanelDrawUtf8(display, gui_font_size, x, y, extent - 2 * pad,
			line_h, 21, "No table of contents", 0xB8, 0xB8, 0xB8);
	} else {
		if (count > max_lines) {
			start = selection - (max_lines * 2 / 3);
			if (start < 0) start = 0;
			if (start + max_lines > count) start = count - max_lines;
		}
		for (i = start; i < count && i < start + max_lines; i++) {
			char row[1024];
			int indent = x + rows[i].depth * indent_step;
			int text_w = extent - indent - PanelScale(10, gui_font_size);
			int row_y = y + (i - start) * line_h;
			if (text_w < 8) text_w = 8;
			snprintf(row, sizeof(row), "%s    %s",
				rows[i].expandable ? (rows[i].expanded ? "-" : "+") : "",
				rows[i].title ? rows[i].title : "");
			if (i == selection)
				PanelQueueTextWithRowHighlight(display, gui_font_size,
					indent + 2, row_y, text_w, line_h, 21, row,
					0xFF, 0xFF, 0x00, 0, extent, visual_h,
					SDL_MapRGBA(display->format, 0x2E, 0x2E, 0x5E, 0xFF));
			else
				PanelDrawUtf8(display, gui_font_size, indent + 2,
					row_y, text_w, line_h, 21, row, 0xB8, 0xB8, 0xB8);
		}
	}
	PanelFooter(display, gui_font_size, x,
		display->h - PanelScale(36, gui_font_size), extent - 2 * pad, footer);
}

void SDLPanels_RenderHelp(SDL_Surface *display, int gui_font_size, int panel_width,
	const SDLPanels_HelpRow *rows, int count, int selection, int scroll)
{
	SDL_Rect panel;
	int extent = display->w * panel_width / 100;
	int x = display->w - extent + PanelScale(4, gui_font_size);
	int y = PanelScale(80, gui_font_size);
	int line_h = PanelScale(27, gui_font_size);
	int visual_h = PanelScale(36, gui_font_size);
	int footer_h = PanelScale(40, gui_font_size);
	int visible = (display->h - y - footer_h) / visual_h;
	int max_scroll, i;
	const char *footer = "D-pad: select/fold  L1/R1: width  B: back";
	panel.x = display->w - extent; panel.y = 0; panel.w = extent; panel.h = display->h;
	PanelFill(display, &panel, 0x30, 0x30, 0x30);
	PanelDrawUtf8(display, gui_font_size, x, PanelScale(8, gui_font_size),
		extent - PanelScale(8, gui_font_size), line_h, 21, "Controls",
		0xFF, 0xFF, 0xCC);
	if (visible < 1) visible = 1;
	max_scroll = count > visible ? count - visible : 0;
	if (scroll > max_scroll) scroll = max_scroll;
	for (i = 0; i < visible && scroll + i < count; i++) {
		const SDLPanels_HelpRow *row = &rows[scroll + i];
		int row_y = y + i * line_h;
		Uint8 red = row->section ? 0xFF : 0xD0;
		Uint8 green = row->section ? 0xFF : 0xD0;
		Uint8 blue = row->section ? 0xCC : 0xD0;
		if (scroll + i == selection)
			PanelQueueTextWithRowHighlight(display, gui_font_size, x,
				row_y, extent - PanelScale(8, gui_font_size), line_h, 21,
				row->text, 0xFF, 0xFF, 0x00, panel.x, extent, visual_h,
				SDL_MapRGBA(display->format, 0x2E, 0x2E, 0x5E, 0xFF));
		else
			PanelDrawUtf8(display, gui_font_size, x, row_y,
				extent - PanelScale(8, gui_font_size), line_h, 21,
				row->text, red, green, blue);
	}
	if (max_scroll > 0 && scroll < max_scroll)
		PanelDrawUtf8(display, gui_font_size,
			panel.x + extent - PanelScale(88, gui_font_size),
			display->h - footer_h - PanelScale(8, gui_font_size),
			PanelScale(80, gui_font_size), line_h, 21, "more", 0x80, 0x80, 0x90);
	PanelFooter(display, gui_font_size, x,
		display->h - PanelScale(36, gui_font_size),
		extent - PanelScale(8, gui_font_size), footer);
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
