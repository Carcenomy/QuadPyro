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
#ifndef QP_SCENE_H
#define QP_SCENE_H
#include "sw.h"

#define MAX_STARS 500
typedef struct {
	/* from the level's .txb (MAIN/ENDLEVEL.C load_endlevel_data) */
	qbitmap terrain_bm, satellite_bm, height_bm;
	int exit_bmx, exit_bmy;
	double exit_heading;			/* turns */
	vec3 satellite_pos, satellite_upvec, station_pos;
	double satellite_size;
	/* terrain (MAIN/TERRAIN.C) */
	int grid_w, grid_h;
	int *height;				/* HEIGHT(i,j) = height[i * grid_w + j], min subtracted */
	double *light;				/* 0..1 */
	vec3 start_point;
	/* placement */
	int exit_seg, exit_side;
	vec3 mine_exit_point, mine_side_exit_point, mine_ground_exit_point;
	mat3 mine_exit_orient, surface_orient;
	vec3 stars[MAX_STARS];
	int mine_destroyed;
} qscene;

typedef struct {
	int light_quirk;			/* 1: TERRAIN.C's (f+1)%5 averaging (one face counted twice) */
	int cull_terrain;			/* back-face cull terrain triangles */
} qscene_opts;

int scene_load(qscene *sc, int level, const qscene_opts *o);
vec3 terrain_point(const qscene *sc, int i, int j);
/* mine: if not NULL, the tunnel is drawn into the terrain as TERRAIN.C draw_cell does (render_mine from
   the exit segment once the four cells around the exit point are down, nearer cells over it) */
struct qrender_opts_s;
void render_external_scene(sw_view *vw, qscene *sc, const qscene_opts *o, const struct qrender_opts_s *mine);
void render_mine_brute(sw_view *vw, double radius);	/* stand-in check: all solid sides within radius, far to near */

#endif
