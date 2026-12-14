/* SDL fallback text helpers used when the MuPDF UI rasterizer fails. */
#ifndef SDL_TEXT_H
#define SDL_TEXT_H
#if defined(__has_include)
# if __has_include(<SDL.h>)
#  include <SDL.h>
# elif __has_include(<SDL2/SDL.h>)
#  include <SDL2/SDL.h>
# else
#  error "SDL2 headers not found; check SDL2_CONFIG --cflags"
# endif
#else
# include <SDL.h>
#endif
void DrawStringBitmap(SDL_Surface *display, int x, int y, const char *str, Uint32 color);
void DrawUtf8Bitmap(SDL_Surface *display, int x, int y, int max_w, int line_h,
    const char *utf8, Uint8 r, Uint8 g, Uint8 b);
int FitUITextFontSize(const char *text, int available_width, int preferred_size, int minimum_size);
#endif
