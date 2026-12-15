/* Private SDL UI text queue interface. */
#ifndef SDL_UI_TEXT_H
#define SDL_UI_TEXT_H
#include <SDL.h>
#include "document_backend.h"
void SDLUI_QueueText(SDL_Surface *display, int x, int y, int max_width,
	int line_height, int font_size, const char *text, Uint8 r, Uint8 g, Uint8 b);
void SDLUI_DrawString(SDL_Surface *display, int gui_font_size,
	int x, int y, const char *str, Uint32 color);
void SDLUI_QueueTextWithBackground(SDL_Surface *display, int x, int y,
	int max_width, int line_height, int font_size, const char *text,
	Uint8 r, Uint8 g, Uint8 b, int pad_left, int pad_right,
	int y_offset, int box_height, Uint32 background_color);
void SDLUI_QueueTextWithRowHighlight(SDL_Surface *display, int x, int y,
	int max_width, int line_height, int font_size, const char *text,
	Uint8 r, Uint8 g, Uint8 b, int highlight_x, int highlight_width,
	int highlight_height, Uint32 highlight_color);
void SDLUI_FlushText(SDL_Surface *display, db_doc *doc);
void SDLUI_Shutdown(void);
#endif
