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
#ifndef QP_MODEL_H
#define QP_MODEL_H
#include "sw.h"
/* draw_polygon_model (MAIN/POLYOBJ.C + 3D/INTERP.ASM); returns faces drawn */
int draw_polygon_model(sw_view *vw, int modelnum, vec3 pos, const mat3 *orient, double light);
/* the same walk (BSP order, facing tests, face light), handing each polygon to a renderer instead of
   the software rasteriser. Points are in view space. key identifies the face (model, bytecode offset). */
typedef struct {
	void (*flat)(void *ctx, const vec3 *p, int n, int colour);
	void (*tmap)(void *ctx, const sw_vert *v, int n, const qbitmap *bm, int key);
	void *ctx;
	int all;	/* 1: every polygon regardless of facing (preparing textures, nothing drawn) */
	/* optional: project each model point once as it is transformed (fills sw_vert sx, sy, oc) */
	void (*proj)(void *ctx, vec3 p, float *s, int *oc);
} model_emitter;
int draw_polygon_model_ex(sw_view *vw, int modelnum, vec3 pos, const mat3 *orient, double light, const model_emitter *em);
#endif
