#ifndef QP_RENDER_H
#define QP_RENDER_H
#include "object.h"
/* Mine renderer (MAIN/RENDER.C render_mine): a render list grown out from the viewer's segment
   through visible portals, drawn back to front, each segment's sides then its objects. That is
   also the draw order the NV1 needs (no Z-buffer). */
typedef struct {
	double flash_scale;		/* static light scale while the reactor is destroyed (1 = normal) */
	int headlight;			/* add the viewer's headlight (LIGHTING.C) */
	int light_quirk;		/* 1: apply_light's every-other-vertex update for bright lights */
	int max_segs;
} qrender_opts;
extern int N_render_segs;
void render_mine(sw_view *vw, int start_seg, const qrender_opts *o);
const qbitmap *side_bitmap(int t1, int t2, qbitmap *tmp);	/* TEXMERGE.C: base + overlay, cached */
#endif
