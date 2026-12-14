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
} SDLPanels_HelpRow;

void SDLPanels_RenderTOC(SDL_Surface *display, int gui_font_size, int panel_width,
	const SDLPanels_TOCRow *rows, int count, int selection);
void SDLPanels_RenderHelp(SDL_Surface *display, int gui_font_size, int panel_width,
	const SDLPanels_HelpRow *rows, int count, int selection, int scroll);

void SDLPanels_RenderMainMenu(SDL_Surface *display, int gui_font_size, int selection);
void SDLPanels_RenderOptionsPanel(SDL_Surface *display, ErmReader_RTD *rtd,
 int gui_font_size, int selection);

/* Panel-owned navigation and presentation state. */
void SDLPanels_ResetMainMenu(void);
int SDLPanels_MainMenuSelection(void);
void SDLPanels_StepMainMenu(int direction);
void SDLPanels_ResetOptions(void);
int SDLPanels_OptionsSelection(void);
void SDLPanels_StepOptions(int direction);
void SDLPanels_ResetHelp(void);
int SDLPanels_HelpSelection(void);
void SDLPanels_SetHelpSelection(int selection);
int SDLPanels_HelpScroll(void);
void SDLPanels_SetHelpScroll(int scroll);
int SDLPanels_HelpSectionOpen(int section);
void SDLPanels_SetHelpSectionOpen(int section, int open);
void SDLPanels_HelpStepSelection(int direction, int count, int height,
	int gui_font_size);
int SDLPanels_HelpMaxScroll(int count, int height, int gui_font_size);

#endif
