/* SDL logical framebuffer, transparent overlay, and final presentation. */
#include "sdl_display.h"

static SDL_Texture *g_texture;
static SDL_Surface *g_fb;
static SDL_Surface *g_overlay_fb;
static SDL_Texture *g_overlay_texture;
static bool g_overlay_visible;

SDL_Surface *SDLDisplay_DrawSurface(void)
{
	return g_fb;
}

SDL_Surface *SDLDisplay_OverlaySurface(void)
{
	return g_overlay_fb;
}

void SDLDisplay_SetOverlayVisible(bool visible)
{
	g_overlay_visible = visible;
}

bool SDLDisplay_OverlayVisible(void)
{
	return g_overlay_visible;
}

void SDLDisplay_DestroyFramebuffer(void)
{
	if (g_texture)
		SDL_DestroyTexture(g_texture);
	if (g_fb)
		SDL_FreeSurface(g_fb);
	if (g_overlay_texture)
		SDL_DestroyTexture(g_overlay_texture);
	if (g_overlay_fb)
		SDL_FreeSurface(g_overlay_fb);

	g_texture = NULL;
	g_fb = NULL;
	g_overlay_texture = NULL;
	g_overlay_fb = NULL;
	g_overlay_visible = false;
}

/* Keep the current resource set alive until every replacement is ready. */
int SDLDisplay_CreateFramebuffer(SDL_Renderer *renderer, int width, int height)
{
	SDL_Surface *fb = NULL, *overlay_fb = NULL;
	SDL_Texture *texture = NULL, *overlay_texture = NULL;

	fb = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32,
		SDL_PIXELFORMAT_XRGB8888);
	if (!fb)
		goto fail;

	texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888,
		SDL_TEXTUREACCESS_STREAMING, width, height);
	if (!texture)
		goto fail;

	overlay_fb = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32,
		SDL_PIXELFORMAT_ARGB8888);
	if (!overlay_fb)
		goto fail;

	overlay_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
		SDL_TEXTUREACCESS_STREAMING, width, height);
	if (!overlay_texture
		|| SDL_SetTextureBlendMode(overlay_texture, SDL_BLENDMODE_BLEND) != 0)
		goto fail;

	/* Commit the complete replacement only after all allocations succeed. */
	SDLDisplay_DestroyFramebuffer();
	g_fb = fb;
	g_texture = texture;
	g_overlay_fb = overlay_fb;
	g_overlay_texture = overlay_texture;
	return 0;

fail:
	if (overlay_texture)
		SDL_DestroyTexture(overlay_texture);
	if (overlay_fb)
		SDL_FreeSurface(overlay_fb);
	if (texture)
		SDL_DestroyTexture(texture);
	if (fb)
		SDL_FreeSurface(fb);
	return -1;
}

void SDLDisplay_Present(SDL_Renderer *renderer, int reader_rotation,
	int display_rotation, bool content_dirty, bool overlay_dirty)
{
	int output_width, output_height;
	SDL_Rect destination;
	double angle = (double)(((reader_rotation + display_rotation) & 3) * 90);

	if (!g_fb || !g_texture)
		return;

	if (content_dirty)
		SDL_UpdateTexture(g_texture, NULL, g_fb->pixels, g_fb->pitch);

	SDL_RenderClear(renderer);
	if (SDL_GetRendererOutputSize(renderer, &output_width, &output_height) == 0)
	{
		destination.w = g_fb->w;
		destination.h = g_fb->h;
		destination.x = (output_width - destination.w) / 2;
		destination.y = (output_height - destination.h) / 2;
		SDL_RenderCopyEx(renderer, g_texture, NULL, &destination, angle, NULL,
			SDL_FLIP_NONE);

		/* The transparent UI layer follows the same final reader/display rotation. */
		if (overlay_dirty && g_overlay_visible && g_overlay_fb && g_overlay_texture)
			SDL_UpdateTexture(g_overlay_texture, NULL, g_overlay_fb->pixels,
				g_overlay_fb->pitch);
		if (g_overlay_visible && g_overlay_texture)
			SDL_RenderCopyEx(renderer, g_overlay_texture, NULL, &destination,
				angle, NULL, SDL_FLIP_NONE);
	}
	SDL_RenderPresent(renderer);
}
