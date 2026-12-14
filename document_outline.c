/* Document outline loading and destination resolution. */
#define _XOPEN_SOURCE 700
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <mupdf/fitz.h>
#include "document_backend_internal.h"

/* ---- outline ---- */

typedef struct { db_outline_item *v; int n, cap; } vec_t;

static int vec_push(vec_t *v, const db_outline_item *it)
{
	if (v->n == v->cap)
	{
		int nc;
		db_outline_item *nv;

		/* Keep the signed item count and allocation-size multiplication valid. */
		if (v->cap > INT_MAX / 2)
			return -1;
		nc = v->cap ? v->cap * 2 : 64;
		if ((size_t)nc > SIZE_MAX / sizeof(*nv))
			return -1;
		nv = realloc(v->v, sizeof(*nv) * (size_t)nc);
		if (!nv)
			return -1;
		v->v = nv;
		v->cap = nc;
	}
	v->v[v->n++] = *it;
	return 0;
}

static int resolve_page(db_doc *d, const char *uri)
{
	fz_context *ctx = d->ctx;
	int pg = -1;
	float fx, fy;

	if (!uri)
		return -1;
	fz_try(ctx)
	{
		fz_location loc = fz_resolve_link(ctx, d->doc, uri, &fx, &fy);
		pg = fz_page_number_from_location(ctx, d->doc, loc);
	}
	fz_catch(ctx)
		pg = -1;
	return pg;
}

int db_outline_resolve_page(db_doc *d, const char *uri)
{
	if (!d || !uri)
		return -1;
	return resolve_page(d, uri);
}

#define DB_OUTLINE_MAX_DEPTH 128

static int walk(fz_outline *o, int level, vec_t *v)
{
	for (; o; o = o->next)
	{
		db_outline_item it;
		it.title = strdup(o->title ? o->title : "");
		it.uri = o->uri ? strdup(o->uri) : NULL;
		it.level = level;
		if (!it.title || (o->uri && !it.uri) || vec_push(v, &it))
		{
			free(it.title);
			free(it.uri);
			return -1;
		}
		/* Ignore descendants beyond this limit rather than recurse without bound
		 * on a malformed or pathologically deep document outline. */
		if (o->down && level + 1 < DB_OUTLINE_MAX_DEPTH
			&& walk(o->down, level + 1, v))
			return -1;
	}
	return 0;
}

int db_outline_load(db_doc *d, db_outline_item **items)
{
	fz_context *ctx;
	fz_outline *o = NULL;
	vec_t v = { NULL, 0, 0 };
	int ok = 1;

	if (!items)
		return 0;
	*items = NULL;
	if (!d)
		return 0;
	ctx = d->ctx;
	fz_var(o);
	fz_try(ctx)
		o = fz_load_outline(ctx, d->doc);
	fz_catch(ctx)
		ok = 0;
	if (!ok || !o)
		return 0;
	if (walk(o, 0, &v))
	{
		db_outline_free(v.v, v.n);
		fz_drop_outline(ctx, o);
		return 0;
	}
	fz_drop_outline(ctx, o);
	*items = v.v;
	return v.n;
}

void db_outline_free(db_outline_item *items, int count)
{
	int i;
	for (i = 0; i < count; i++)
	{
		free(items[i].title);
		free(items[i].uri);
	}
	free(items);
}
