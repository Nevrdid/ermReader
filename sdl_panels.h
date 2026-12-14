#ifndef SDL_PANELS_H
#define SDL_PANELS_H

#include <SDL.h>
#include "ermreader.h"

typedef struct {
	const char *title;
	int depth;
	int expandable;
	int expanded;
} SDLPanels_TOCRow;

typedef struct {
	const char *text;
	int section;
	int selected;
	int expanded;
} SDLPanels_HelpRow;

void SDLPanels_RenderTOC(SDL_Surface *display, int gui_font_size, int panel_width,
	const SDLPanels_TOCRow *rows, int count, int selection);
void SDLPanels_RenderHelp(SDL_Surface *display, int gui_font_size, int panel_width,
	const SDLPanels_HelpRow *rows, int count, int selection, int scroll);

void SDLPanels_RenderMainMenu(SDL_Surface *display, int gui_font_size, int selection);
void SDLPanels_RenderOptionsPanel(SDL_Surface *display, ErmReader_RTD *rtd,
 int gui_font_size, int selection);

#endif
