/* SDL fallback text helpers used when the MuPDF UI rasterizer fails. */
#ifndef SDL_TEXT_H
#define SDL_TEXT_H
#include <SDL.h>
void DrawStringBitmap(SDL_Surface *display, int x, int y, const char *str, Uint32 color);
void DrawUtf8Bitmap(SDL_Surface *display, int x, int y, int max_w, int line_h,
    const char *utf8, Uint8 r, Uint8 g, Uint8 b);
int FitUITextFontSize(const char *text, int available_width, int preferred_size, int minimum_size);
#endif
