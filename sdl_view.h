#ifndef SDL_VIEW_H
#define SDL_VIEW_H

#include <stdbool.h>
#include <SDL.h>
#include "ermreader.h"

int SDLView_ScrollLogicalPDFPage(ErmReader_RTD *rtd, SDL_Surface *display, Uint8 button);
int SDLView_ScrollLogicalPDFSpread(ErmReader_RTD *rtd, SDL_Surface *display, Uint8 button);
int SDLView_ZoomLogicalPDFPage(ErmReader_RTD *rtd, SDL_Surface *display, double factor);
int SDLView_ZoomLogicalPDFSpread(ErmReader_RTD *rtd, SDL_Surface *display, double factor);
int SDLView_LogicalSpreadPageTurn(ErmReader_RTD *rtd, SDL_Surface *display, int page_delta);
int SDLView_SetPageEntryPosition(ErmReader_RTD *rtd, SDL_Surface *display, int page_delta);
int SDLView_ContinuousScrollBy(ErmReader_RTD *rtd, SDL_Surface *display, int direction);
int SDLView_GetLogicalSpreadMetrics(ErmReader_RTD *rtd, SDL_Surface *display,
    double *scale, int *lp, int *rp, int *lw, int *lh, int *rw, int *rh);
int SDLView_PageBordersVisible(bool reader_normal);
void SDLView_RenderPageBorders(SDL_Surface *display, ErmReader_RTD *rtd,
    int gui_font_size, bool reader_normal);
int SDLView_RenderDocument(ErmReader_RTD *rtd, SDL_Surface *display,
    int *failed_page, bool *rendered_content);
void SDLView_InvalidateGeometry(void);
void SDLView_FreeRasterCache(void);
void SDLView_Shutdown(void);

#endif
