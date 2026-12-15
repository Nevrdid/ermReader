/* MuPDF-backed SDL UI text queue, raster cache, and compositing. */
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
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
#include "document_backend.h"
#include "sdl_ui_text.h"

typedef struct {
	SDL_Surface *surface;
	db_text_item item;
	char *owned_text;
	int background_padding_left, background_padding_right;
	int background_y_offset, background_height;
	Uint32 background_color;
	int highlight_x, highlight_width, highlight_height;
	Uint32 highlight_color;
} PendingUIText;

static PendingUIText *g_pending_ui_text;
static int g_pending_ui_text_count;
static int g_pending_ui_text_capacity;



void SDLUI_QueueText(SDL_Surface *display, int x, int y, int max_width,
	int line_height, int font_size, const char *text, Uint8 r, Uint8 g, Uint8 b)
{
	SDL_Rect clip;
	PendingUIText *grown;
	char *copy;
	int right, bottom;

	if (!display || !text || !*text || line_height <= 0)
		return;
	SDL_GetClipRect(display, &clip);
	right = clip.x + clip.w;
	bottom = clip.y + clip.h;
	if (x < clip.x || y < clip.y || x >= right || y >= bottom)
		return;
	if (max_width <= 0 || max_width > right - x)
		max_width = right - x;
	if (line_height > bottom - y)
		line_height = bottom - y;
	if (max_width <= 0 || line_height <= 0)
		return;
	copy = strdup(text);
	if (!copy)
		return;
	if (g_pending_ui_text_count == g_pending_ui_text_capacity) {
		int capacity = g_pending_ui_text_capacity
			? g_pending_ui_text_capacity * 2 : 32;
		grown = realloc(g_pending_ui_text,
			(size_t)capacity * sizeof(*grown));
		if (!grown) {
			free(copy);
			return;
		}
		g_pending_ui_text = grown;
		g_pending_ui_text_capacity = capacity;
	}
	{
		PendingUIText *pending = &g_pending_ui_text[g_pending_ui_text_count++];
		pending->surface = display;
		pending->owned_text = copy;
		pending->item.text = copy;
		pending->item.x = x;
		pending->item.y = y;
		pending->item.max_width = max_width;
		pending->item.line_height = line_height;
		pending->item.font_size = font_size;
		pending->item.r = r;
		pending->item.g = g;
		pending->item.b = b;
		pending->background_padding_left = 0;
		pending->background_padding_right = 0;
		pending->background_y_offset = 0;
		pending->background_height = 0;
		pending->background_color = 0;
		pending->highlight_x = pending->highlight_width = pending->highlight_height = 0;
		pending->highlight_color = 0;
	}
}

void SDLUI_DrawString(SDL_Surface *display, int gui_font_size,
	int x, int y, const char *str, Uint32 color)
{
	SDL_Rect pixel_clip, css_clip;
	Uint8 r, g, b;
	int css_y, css_line_height, css_font_size;
	int size = gui_font_size > 0 ? gui_font_size : 21;

	if (!display || !str || !*str || x < 0 || x >= display->w)
		return;
	if (size < 14 || size > 30) size = 21;
	SDL_GetRGB(color, display->format, &r, &g, &b);
	SDL_GetClipRect(display, &pixel_clip);
	/* Queued text uses CSS-space Y coordinates; scale the active SDL clip too. */
	css_clip = pixel_clip;
	css_clip.y = (pixel_clip.y * 3 + 2) / 4;
	css_clip.h = (pixel_clip.h * 3 + 2) / 4;
	SDL_SetClipRect(display, &css_clip);
	css_y = (y * 3 + 2) / 4;
	css_line_height = (((18 * size + 10) / 21) * 3 + 2) / 4;
	css_font_size = (((14 * size + 10) / 21) * 3 + 2) / 4;
	SDLUI_QueueText(display, x, css_y, display->w - x, css_line_height,
		css_font_size, str, r, g, b);
	SDL_SetClipRect(display, &pixel_clip);
}

void SDLUI_QueueTextWithBackground(SDL_Surface *display, int x, int y,
	int max_width, int line_height, int font_size, const char *text,
	Uint8 r, Uint8 g, Uint8 b, int pad_left, int pad_right,
	int y_offset, int box_height, Uint32 background_color)
{
	int before = g_pending_ui_text_count;

	SDLUI_QueueText(display, x, y, max_width, line_height, font_size,
		text, r, g, b);
	if (g_pending_ui_text_count > before) {
		PendingUIText *pending = &g_pending_ui_text[g_pending_ui_text_count - 1];
		pending->background_padding_left = pad_left;
		pending->background_padding_right = pad_right;
		pending->background_y_offset = y_offset;
		pending->background_height = box_height;
		pending->background_color = background_color;
	}
}

/* TOC and Help share this glyph-measured row-highlight path. */
void SDLUI_QueueTextWithRowHighlight(SDL_Surface *display, int x, int y,
	int max_width, int line_height, int font_size, const char *text,
	Uint8 r, Uint8 g, Uint8 b, int highlight_x, int highlight_width,
	int highlight_height, Uint32 highlight_color)
{
	int before = g_pending_ui_text_count;

	SDLUI_QueueText(display, x, y, max_width, line_height, font_size,
		text, r, g, b);
	if (g_pending_ui_text_count > before) {
		PendingUIText *pending = &g_pending_ui_text[g_pending_ui_text_count - 1];
		pending->highlight_x = highlight_x;
		pending->highlight_width = highlight_width;
		pending->highlight_height = highlight_height;
		pending->highlight_color = highlight_color;
	} else if (display && highlight_width > 0 && highlight_height > 0) {
		/* Preserve the selected-row background if the text queue cannot grow. */
		SDL_Rect box = {
			highlight_x, (y * 4 + 2) / 3,
			highlight_width, highlight_height
		};
		SDL_FillRect(display, &box, highlight_color);
	}
}

static SDL_Surface *g_cached_ui_surface;
static unsigned long long g_cached_ui_hash;
static int g_cached_ui_width, g_cached_ui_height, g_cached_ui_count;

static unsigned long long UIHashBytes(unsigned long long hash, const void *data, size_t length)
{
	const unsigned char *p = (const unsigned char *)data;
	size_t i;
	for (i = 0; i < length; i++) { hash ^= p[i]; hash *= 1099511628211ULL; }
	return hash;
}

static unsigned long long UIHashItems(const db_text_item *items, int count, int width, int height)
{
	unsigned long long hash = 1469598103934665603ULL;
	int i;
	hash = UIHashBytes(hash, &width, sizeof(width));
	hash = UIHashBytes(hash, &height, sizeof(height));
	hash = UIHashBytes(hash, &count, sizeof(count));
	for (i = 0; i < count; i++) {
		const db_text_item *item = &items[i];
		hash = UIHashBytes(hash, &item->x, sizeof(item->x));
		hash = UIHashBytes(hash, &item->y, sizeof(item->y));
		hash = UIHashBytes(hash, &item->max_width, sizeof(item->max_width));
		hash = UIHashBytes(hash, &item->line_height, sizeof(item->line_height));
		hash = UIHashBytes(hash, &item->font_size, sizeof(item->font_size));
		hash = UIHashBytes(hash, &item->r, sizeof(item->r));
		hash = UIHashBytes(hash, &item->g, sizeof(item->g));
		hash = UIHashBytes(hash, &item->b, sizeof(item->b));
		if (item->text) hash = UIHashBytes(hash, item->text, strlen(item->text) + 1);
	}
	return hash;
}

void SDLUI_FlushText(SDL_Surface *display, db_doc *doc)
{
	db_text_item *items = NULL;
	unsigned char *rgba = NULL;
	SDL_Surface *source = NULL, *rendered = NULL;
	int count = 0, i, out = 0, stride = 0, result = -1;
	int text_width;
	unsigned long long hash = 0;

	if (!display || !g_pending_ui_text_count) return;
	text_width = display->w;
	for (i = 0; i < g_pending_ui_text_count; i++)
		if (g_pending_ui_text[i].surface == display) count++;
	if (!count) return;
	items = malloc((size_t)count * sizeof(*items));
	if (items) {
		int n = 0;
		for (i = 0; i < g_pending_ui_text_count; i++)
			if (g_pending_ui_text[i].surface == display) items[n++] = g_pending_ui_text[i].item;
		hash = UIHashItems(items, count, text_width, display->h);
		if (g_cached_ui_surface && g_cached_ui_width == text_width
			&& g_cached_ui_height == display->h && g_cached_ui_count == count
			&& g_cached_ui_hash == hash) {
			rendered = g_cached_ui_surface;
			result = 0;
		} else {
			result = db_render_ui_text(doc, text_width, display->h,
				items, count, &rgba, &stride);
			if (result == 0 && rgba) {
				source = SDL_CreateRGBSurfaceWithFormat(0, text_width,
					display->h, 32, SDL_PIXELFORMAT_RGBA32);
				if (!source) result = -1;
				else {
					int y;
					for (y = 0; y < display->h; y++)
						memcpy((Uint8 *)source->pixels + y * source->pitch,
							rgba + y * stride, (size_t)text_width * 4u);
					if (SDL_SetSurfaceBlendMode(source, SDL_BLENDMODE_BLEND) != 0)
						result = -1;
					else {
						rendered = source;
						if ((size_t)text_width * (size_t)display->h * 4u
							<= 4u * 1024u * 1024u) {
							SDL_FreeSurface(g_cached_ui_surface);
							g_cached_ui_surface = source;
							source = NULL;
							g_cached_ui_width = text_width;
							g_cached_ui_height = display->h;
							g_cached_ui_count = count;
							g_cached_ui_hash = hash;
							rendered = g_cached_ui_surface;
						}
					}
				}
			}
		}
	}
	if (result == 0 && rendered) {
		/* Measure the visible glyph bounds from MuPDF's own RGBA output.
		 * This follows the selected font and size without a second render. */
		for (i = 0; i < g_pending_ui_text_count; i++) {
			PendingUIText *pending = &g_pending_ui_text[i];
			db_text_item *item = &pending->item;
			SDL_Rect box;
			int x, y, top = rendered->h, bottom = -1, rightmost = -1;
			int line_top, line_bottom;

			if (pending->surface != display
				|| (pending->background_height <= 0
					&& pending->highlight_height <= 0))
				continue;

			line_top = (item->y * 4 + 2) / 3;
			line_bottom = line_top + (item->line_height * 4 + 2) / 3;
			if (line_top < 0)
				line_top = 0;
			if (line_bottom > rendered->h)
				line_bottom = rendered->h;

			for (y = line_top; y < line_bottom; y++) {
				for (x = item->x; x < item->x + item->max_width
					&& x < rendered->w; x++) {
					Uint32 pixel;
					Uint8 rr, gg, bb, aa;

					if (x < 0)
						continue;
					memcpy(&pixel, (Uint8 *)rendered->pixels
						+ y * rendered->pitch
						+ x * rendered->format->BytesPerPixel,
						rendered->format->BytesPerPixel);
					SDL_GetRGBA(pixel, rendered->format, &rr, &gg, &bb, &aa);
					if (aa > 8) {
						if (x > rightmost) rightmost = x;
						if (y < top) top = y;
						if (y > bottom) bottom = y;
					}
				}
			}
			if (rightmost < item->x)
				continue;

			if (pending->background_height > 0) {
				box.x = item->x - pending->background_padding_left;
				box.y = line_top + pending->background_y_offset;
				box.w = rightmost - item->x + 1
					+ pending->background_padding_left
					+ pending->background_padding_right;
				box.h = pending->background_height;
				if (box.x < 0) {
					box.w += box.x;
					box.x = 0;
				}
				if (box.y < 0) {
					box.h += box.y;
					box.y = 0;
				}
				if (box.x + box.w > display->w)
					box.w = display->w - box.x;
				if (box.y + box.h > display->h)
					box.h = display->h - box.y;
				if (box.w > 0 && box.h > 0)
					SDL_FillRect(display, &box, pending->background_color);
			}

			if (pending->highlight_height > 0 && bottom >= top) {
				int ink_height = bottom - top + 1;

				box.x = pending->highlight_x;
				box.y = top - (pending->highlight_height - ink_height) / 2;
				box.w = pending->highlight_width;
				box.h = pending->highlight_height;
				if (box.x < 0) {
					box.w += box.x;
					box.x = 0;
				}
				if (box.y < 0) {
					box.h += box.y;
					box.y = 0;
				}
				if (box.x + box.w > display->w)
					box.w = display->w - box.x;
				if (box.y + box.h > display->h)
					box.h = display->h - box.y;
				if (box.w > 0 && box.h > 0)
					SDL_FillRect(display, &box, pending->highlight_color);
			}
		}
		SDL_BlitSurface(rendered, NULL, display, NULL);
	} else {
		for (i = 0; i < g_pending_ui_text_count; i++) {
			PendingUIText *pending = &g_pending_ui_text[i];
			if (pending->surface == display) {
				if (pending->background_height > 0) {
					SDL_Rect box = {
						pending->item.x - pending->background_padding_left,
						(pending->item.y * 4 + 2) / 3
							+ pending->background_y_offset,
						pending->item.max_width + pending->background_padding_left
							+ pending->background_padding_right,
						pending->background_height
					};
					SDL_FillRect(display, &box, pending->background_color);
				}
				if (pending->highlight_height > 0) {
					SDL_Rect box = {
						pending->highlight_x, (pending->item.y * 4 + 2) / 3,
						pending->highlight_width, pending->highlight_height
					};
					SDL_FillRect(display, &box, pending->highlight_color);
				}
			}
		}
	}
	SDL_FreeSurface(source);
	free(rgba);
	free(items);
	for (i = 0; i < g_pending_ui_text_count; i++) {
		if (g_pending_ui_text[i].surface == display) {
			free(g_pending_ui_text[i].owned_text);
			continue;
		}
		if (out != i) g_pending_ui_text[out] = g_pending_ui_text[i];
		out++;
	}
	g_pending_ui_text_count = out;
}

void SDLUI_Shutdown(void)
{
	int i;
	for (i = 0; i < g_pending_ui_text_count; i++)
		free(g_pending_ui_text[i].owned_text);
	free(g_pending_ui_text);
	g_pending_ui_text = NULL;
	g_pending_ui_text_count = 0;
	g_pending_ui_text_capacity = 0;
	SDL_FreeSurface(g_cached_ui_surface);
	g_cached_ui_surface = NULL;
	g_cached_ui_hash = 0;
	g_cached_ui_width = g_cached_ui_height = g_cached_ui_count = 0;
}
