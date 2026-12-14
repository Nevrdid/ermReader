/* Private SDL display/framebuffer ownership interface. */
#ifndef SDL_DISPLAY_H
#define SDL_DISPLAY_H
#include <stdbool.h>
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
int SDLDisplay_CreateFramebuffer(SDL_Renderer *renderer, int width, int height);
void SDLDisplay_DestroyFramebuffer(void);
SDL_Surface *SDLDisplay_DrawSurface(void);
SDL_Surface *SDLDisplay_OverlaySurface(void);
void SDLDisplay_SetOverlayVisible(bool visible);
bool SDLDisplay_OverlayVisible(void);
void SDLDisplay_Present(SDL_Renderer *renderer, int reader_rotation,
	int display_rotation, bool content_dirty, bool overlay_dirty);
#endif
