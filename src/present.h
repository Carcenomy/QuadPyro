/* QuadPyro: putting the 8-bit software frame on screen (bench and viewer).
   DirectDraw exclusive fullscreen first (quadbuild's ddpresent.c lessons: only enumerated modes,
   8-bit palettised at the frame size, integer scaling, direct writes without vsync), GDI otherwise. */
#ifndef QP_PRESENT_H
#define QP_PRESENT_H
#include <windows.h>
#include "sw.h"

/* want_dd 0: GDI only. Returns 1 for DirectDraw, 0 for GDI. qp_present_desc() names the path and
   mode for logs ("ddraw 320x200x8 x1", "gdi 640x480 window"). Details: ddraw.log. */
int qp_present_init(HWND hwnd, int w, int h, int want_dd);
void qp_present(HWND hwnd, const sw_view *vw);
void qp_present_shutdown(void);
const char *qp_present_desc(void);
/* GDI: stretch the frame into dc's rectangle (also used by the viewer's WM_PAINT) */
void qp_gdi_blit(HDC dc, int x, int y, int w, int h, const sw_view *vw);

#endif
