#ifndef SDL_PANELS_H
#define SDL_PANELS_H

#include <SDL.h>
#include "ermreader.h"

void SDLPanels_RenderMainMenu(SDL_Surface *display, int gui_font_size, int selection);
void SDLPanels_RenderOptionsPanel(SDL_Surface *display, ErmReader_RTD *rtd,
 int gui_font_size, int selection);

#endif
