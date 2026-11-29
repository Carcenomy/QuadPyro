/*
THE COMPUTER CODE CONTAINED HEREIN IS THE SOLE PROPERTY OF PARALLAX
SOFTWARE CORPORATION ("PARALLAX").  PARALLAX, IN DISTRIBUTING THE CODE TO
END-USERS, AND SUBJECT TO ALL OF THE TERMS AND CONDITIONS HEREIN, GRANTS A
ROYALTY-FREE, PERPETUAL LICENSE TO SUCH END-USERS FOR USE BY SUCH END-USERS
IN USING, DISPLAYING,  AND CREATING DERIVATIVE WORKS THEREOF, SO LONG AS
SUCH USE, DISPLAY OR CREATION IS FOR NON-COMMERCIAL, ROYALTY OR REVENUE
FREE PURPOSES.  IN NO EVENT SHALL THE END-USER USE THE COMPUTER CODE
CONTAINED HEREIN FOR REVENUE-BEARING PURPOSES.  THE END-USER UNDERSTANDS
AND AGREES TO THE TERMS HEREIN AND ACCEPTS THE SAME BY USE OF THIS FILE.
COPYRIGHT 1993-1998 PARALLAX SOFTWARE CORPORATION.  ALL RIGHTS RESERVED.
QuadPyro: derived from Parallax's Descent 1.5 source; see LICENSE.
*/
#ifndef QP_RENDER_H
#define QP_RENDER_H
#include "object.h"
/* Mine renderer (MAIN/RENDER.C render_mine): a render list grown out from the viewer's segment
   through visible portals, drawn back to front, each segment's sides then its objects. That is
   also the draw order the NV1 needs (no Z-buffer). */
typedef struct qrender_opts_s {
	double flash_scale;		/* static light scale while the reactor is destroyed (1 = normal) */
	int headlight;			/* add the viewer's headlight (LIGHTING.C) */
	int light_quirk;		/* 1: apply_light's every-other-vertex update for bright lights */
	int max_segs;
} qrender_opts;
extern int N_render_segs;
/* Seen from outside, the stand-in's render list (portals tested against the whole view, not narrowed
   per portal like RENDER.C) could wander deep into the mine through the tunnel mouth: cap it a little
   past the exit tunnel (level 1: 12 segments). */
#define QP_EXT_MINE_SEGS 20
void render_mine(sw_view *vw, int start_seg, const qrender_opts *o);
/* the render list alone (portal walk from start_seg, nearest first) and whether a side is drawn */
int render_list(const sw_view *vw, int start_seg, int max, const int **list);
int render_side_drawn(int seg, int side);
/* after render_list: the original's object lights (LIGHTING.C set_dynamic_light) for the listed
   segments' vertices; render_vertex_light reads them (0 for vertices outside the list) */
void render_list_light(void);
double render_vertex_light(int vn);
const qbitmap *side_bitmap(int t1, int t2, qbitmap *tmp);	/* TEXMERGE.C: base + overlay, cached */
#endif
