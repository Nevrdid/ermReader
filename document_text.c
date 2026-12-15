/* Unicode UI text rasterization through MuPDF's HTML/CSS engine. */
#define _XOPEN_SOURCE 700
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <mupdf/fitz.h>
#include "document_backend_internal.h"

/* ---- Unicode UI text rendering ----
 * Use the same MuPDF HTML/CSS text pipeline as EPUB/Markdown/TXT reflow. This keeps
 * font selection, glyph fallback, HarfBuzz shaping and bidi handling in one
 * place instead of maintaining a second, ASCII-only UI font path. */
typedef struct {
	char *data;
	size_t length, capacity;
} ui_html_builder;

static int ui_html_appendf(ui_html_builder *b, const char *format, ...)
{
	va_list ap, copy;
	int needed;
	size_t required;
	char *grown;

	va_start(ap, format);
	va_copy(copy, ap);
	needed = vsnprintf(NULL, 0, format, copy);
	va_end(copy);
	if (needed < 0) {
		va_end(ap);
		return -1;
	}
	required = b->length + (size_t)needed + 1;
	if (required > b->capacity) {
		size_t capacity = b->capacity ? b->capacity : 1024;
		while (capacity < required) {
			if (capacity > 4u * 1024u * 1024u / 2u) {
				capacity = 4u * 1024u * 1024u;
				break;
			}
			capacity *= 2;
		}
		if (capacity < required) {
			va_end(ap);
			return -1;
		}
		grown = realloc(b->data, capacity);
		if (!grown) {
			va_end(ap);
			return -1;
		}
		b->data = grown;
		b->capacity = capacity;
	}
	vsnprintf(b->data + b->length, b->capacity - b->length, format, ap);
	va_end(ap);
	b->length += (size_t)needed;
	return 0;
}

static int ui_html_append_escaped(ui_html_builder *b, const char *text,
	int max_width, int font_size)
{
	const unsigned char *p = (const unsigned char *)text, *start = p;
	(void)max_width;
	(void)font_size;
	while (*p) {
		const char *replacement = NULL;
		if (*p == ' ') replacement = "&#160;";
		else if (*p == '&') replacement = "&amp;";
		else if (*p == '<') replacement = "&lt;";
		else if (*p == '>') replacement = "&gt;";
		else if (*p == '"') replacement = "&quot;";
		else if (*p == 39) replacement = "&#39;";
		else if (*p == '\r' || *p == '\n' || *p == '\t') {
			if (p > start && ui_html_appendf(b, "%.*s", (int)(p - start), start)) return -1;
			if (ui_html_appendf(b, " ")) return -1;
			p++; start = p; continue;
		}
		if (replacement) {
			if (p > start && ui_html_appendf(b, "%.*s", (int)(p - start), start)) return -1;
			if (ui_html_appendf(b, "%s", replacement)) return -1;
			p++; start = p;
		} else p++;
	}
	if (p > start && ui_html_appendf(b, "%.*s", (int)(p - start), start)) return -1;
	return 0;
}

int db_render_ui_text(db_doc *d, int width, int height,
	const db_text_item *items, int count, unsigned char **rgba, int *stride)
{
	fz_context *ctx;
	fz_buffer *buffer = NULL;
	fz_document *html_doc = NULL;
	fz_page *page = NULL;
	fz_pixmap *pix = NULL;
	fz_device *dev = NULL;
	ui_html_builder html = { 0 };
	unsigned char *out = NULL, *samples;
	int sample_stride, components, i, y, ok = 1;

	if (rgba) *rgba = NULL;
	if (stride) *stride = 0;
	if (!d || !rgba || !stride || width <= 0 || height <= 0
		|| count < 0 || (count > 0 && !items))
		return -1;
	if (!count)
		return 0;

	ctx = db_ui_context() ? db_ui_context() : d->ctx;
	if (ui_html_appendf(&html,
		"<!doctype html><html><head><meta charset=\"utf-8\"><style>"
		"@page{margin:0;}html,body{margin:0;padding:0;width:100%%;height:100%%;"
		"background-color:transparent;}body{display:block;font-family:sans-serif;}"
		"</style></head><body style=\"width:%dpx;height:%dpx;\">",
		width, height))
		goto memory_error;

	{
		int cursor_y = 0;
		for (i = 0; i < count; i++) {
			const db_text_item *item = &items[i];
			/* The HTML page is laid out at 0.75 points per output pixel,
			 * then rendered at 4/3. Scale horizontal positions and widths into
			 * that CSS coordinate space just as the page dimensions are scaled. */
			int x = (item->x * 3 + 2) / 4;
			int y = item->y;
			int max_width = (item->max_width * 3 + 2) / 4;
			int line_height = item->line_height > 0 ? item->line_height : 16;
			int font_size = item->font_size > 0 ? item->font_size : 14;
			int margin_top;

			if (!item->text || !*item->text || max_width <= 0)
				continue;
			if (item->x >= width || y >= height)
				continue;
			if (max_width > width - x)
				max_width = width - x;
			if (max_width <= 0)
				continue;
			/* MuPDF's CSS subset supports block flow and margins, not absolute
			 * positioning. Negative top margins preserve overlapping UI rows. */
			margin_top = y - cursor_y;
			if (ui_html_appendf(&html,
				"<div style=\"display:block;margin-top:%dpx;margin-left:%dpx;"
				"margin-right:0;margin-bottom:0;padding:0;width:%dpx;height:%dpx;"
				"white-space:nowrap;font-family:inherit;font-size:%dpx;"
				"line-height:%dpx;color:#%02X%02X%02X;\">",
				margin_top, x, max_width, line_height, font_size,
				line_height, item->r, item->g, item->b)
				|| ui_html_append_escaped(&html, item->text, max_width, font_size)
				|| ui_html_appendf(&html, "</div>"))
				goto memory_error;
			if (y + line_height > cursor_y)
				cursor_y = y + line_height;
		}
	}
	if (ui_html_appendf(&html, "</body></html>"))
		goto memory_error;

	fz_var(buffer);
	fz_var(html_doc);
	fz_var(page);
	fz_var(pix);
	fz_var(dev);
	fz_var(out);
	fz_try(ctx)
	{
		buffer = fz_new_buffer_from_copied_data(ctx,
			(const unsigned char *)html.data, html.length);
		html_doc = fz_open_document_with_buffer(ctx, "text/html", buffer);
		/* CSS pixels are 0.75 MuPDF points; scale back to one output pixel. */
		fz_layout_document(ctx, html_doc, width * 0.75f, height * 0.75f, 12.0f);
		if (fz_count_pages(ctx, html_doc) < 1)
			fz_throw(ctx, FZ_ERROR_GENERIC, "MuPDF produced no UI text page");
		page = fz_load_page(ctx, html_doc, 0);
		pix = fz_new_pixmap_with_bbox(ctx, fz_device_rgb(ctx),
			fz_make_irect(0, 0, width, height), NULL, 1);
		/* Clear every component, including alpha, to zero. The _with_value
		 * variant forces alpha to 255 and creates an opaque black canvas. */
		fz_clear_pixmap(ctx, pix);
		dev = fz_new_draw_device(ctx, fz_identity, pix);
		fz_run_page(ctx, page, dev, fz_scale(4.0f / 3.0f, 4.0f / 3.0f), NULL);
		fz_close_device(ctx, dev);
		samples = fz_pixmap_samples(ctx, pix);
		sample_stride = fz_pixmap_stride(ctx, pix);
		components = fz_pixmap_components(ctx, pix);
		if (components != 4 || sample_stride < width * 4)
			fz_throw(ctx, FZ_ERROR_GENERIC, "unexpected MuPDF UI text pixmap format");
		out = malloc((size_t)width * (size_t)height * 4u);
		if (!out)
			fz_throw(ctx, FZ_ERROR_GENERIC, "out of memory copying UI text");
		for (y = 0; y < height; y++)
			memcpy(out + (size_t)y * (size_t)width * 4u,
				samples + (size_t)y * (size_t)sample_stride,
				(size_t)width * 4u);
		/* MuPDF's HTML renderer does not guarantee per-block clipping for
		 * nowrap text. Clip each line in the raster output using the exact
		 * framebuffer width supplied by the caller, independent of font metrics. */
		for (i = 0; i < count; i++) {
			int right = items[i].x + items[i].max_width;
			int top = (items[i].y * 4 + 2) / 3;
			int bottom = top + (items[i].line_height * 4 + 2) / 3;
			int row;
			if (right < 0) right = 0;
			if (right > width) right = width;
			if (top < 0) top = 0;
			if (bottom > height) bottom = height;
			if (right >= width || bottom <= top) continue;
			for (row = top; row < bottom; row++)
				memset(out + ((size_t)row * (size_t)width + (size_t)right) * 4u,
					0, (size_t)(width - right) * 4u);
		}


	}
	fz_always(ctx)
	{
		fz_drop_device(ctx, dev);
		fz_drop_pixmap(ctx, pix);
		fz_drop_page(ctx, page);
		fz_drop_document(ctx, html_doc);
		fz_drop_buffer(ctx, buffer);
	}
	fz_catch(ctx)
	{
		db_set_error(d, fz_caught_message(ctx));
		free(out);
		out = NULL;
		ok = 0;
	}
	free(html.data);
	if (!ok)
		return -1;
	*rgba = out;
	*stride = width * 4;
	return 0;

memory_error:
	free(html.data);
	db_set_error(d, "out of memory building UI text");
	return -1;
}


