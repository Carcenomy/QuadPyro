/* QuadPyro: software stand-in renderer (any PC; the NV1 backend replaces it on Wub).
   Painter's order like the NV1 (no Z-buffer): the scene code orders the draws.
   Texturing follows Descent's software look: palette texels, per-vertex light through the
   34-level fade table, perspective-correct u/v. */
#ifndef QP_SW_H
#define QP_SW_H

#include "data.h"

typedef struct {
	int w, h;
	unsigned *pix;		/* 0x00RRGGBB, w*h */
	double sx, sy;		/* projection scale x, y (pixels at z = 1) */
	vec3 pos;		/* eye */
	mat3 orient;		/* view orientation */
	double near_z;
	/* stats for the current frame */
	int polys, polys_drawn, pixels;
} sw_view;

typedef struct { vec3 p; double u, v, l; } sw_vert;	/* world-space vertex; u, v in texture widths; l 0..1 */

void sw_init(sw_view *vw, int w, int h);
void sw_set_camera(sw_view *vw, vec3 pos, const mat3 *orient, double zoom);	/* zoom 1 = Descent default */
void sw_clear(sw_view *vw, unsigned rgb);
vec3 sw_to_view(const sw_view *vw, vec3 p);
/* textured polygon, world space. lit = 0 draws full bright (BM_FLAG_NO_LIGHTING too). */
void sw_tmap(sw_view *vw, const sw_vert *v, int n, const qbitmap *bm, int lit);
/* the same in view space (already rotated): models and rods use this */
void sw_tmap_view(sw_view *vw, const sw_vert *v, int n, const qbitmap *bm, int lit);
void sw_flat_view(sw_view *vw, const vec3 *p, int n, int colour);
void sw_pixel_view(sw_view *vw, vec3 p, int colour);
int sw_write_bmp(const sw_view *vw, const char *path);

#endif
