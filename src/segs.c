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
/* QuadPyro: segment geometry. Derived from the Parallax source (non-commercial licence). */
#include <stdlib.h>
#include "segs.h"

const int Side_opposite[6] = { WRIGHT, WBOTTOM, WLEFT, WTOP, WFRONT, WBACK };	/* MAIN/MGLOBAL.C */

static vec3 V(int seg, int side, int k) { return Mine.vertices[Mine.segments[seg].verts[Side_to_verts[side][k]]]; }

/* average of the side's two triangle normals (the original keeps normals[0] and [1] per side) */
vec3 side_normal(int seg, int side)
{
	vec3 a = V(seg, side, 0), b = V(seg, side, 1), c = V(seg, side, 2), d = V(seg, side, 3);
	return vnorm(vadd(vnormal(a, b, c), vnormal(a, c, d)));
}

int find_connect_side(int seg0, int seg1)
{
	int i;
	for (i = 6; i--; ) if (Mine.segments[seg0].children[i] == seg1) return i;
	return -1;
}

/* get_seg_masks: each side is two triangles split on the 0-2 diagonal. If the side bends inward
   (vertex 3 lies inside triangle 0-1-2's plane) the point must be inside at least one triangle
   plane, otherwise inside both. A small tolerance keeps points on a shared side in both segments. */
int point_in_seg(vec3 p, int seg)
{
	int s;
	const double eps = -0.01;
	if (seg < 0 || seg >= Mine.num_segments) return 0;
	for (s = 0; s < 6; s++) {
		vec3 a = V(seg, s, 0), b = V(seg, s, 1), c = V(seg, s, 2), d = V(seg, s, 3);
		vec3 n0 = vnormal(a, b, c), n1 = vnormal(a, c, d);
		double d0 = vdot(vsub(p, a), n0), d1 = vdot(vsub(p, a), n1);
		int bends_in = vdot(vsub(d, a), n0) > 0;
		if (bends_in) { if (d0 < eps && d1 < eps) return 0; }
		else if (d0 < eps || d1 < eps) return 0;
	}
	return 1;
}

int find_point_seg(vec3 p, int start)
{
	int i, s;
	if (point_in_seg(p, start)) return start;
	if (start >= 0 && start < Mine.num_segments)
		for (s = 0; s < 6; s++) {
			int c = Mine.segments[start].children[s];
			if (c >= 0 && point_in_seg(p, c)) return c;
		}
	for (i = 0; i < Mine.num_segments; i++) if (point_in_seg(p, i)) return i;
	return -1;
}

int ray_hit_wall(vec3 p0, vec3 p1, int startseg, vec3 *hit, int *hitseg)
{
	int seg = startseg, steps, s;
	vec3 dir = vsub(p1, p0);
	double tcur = 0.0;
	for (steps = 0; steps < 64 && seg >= 0; steps++) {
		const qsegment *sg = &Mine.segments[seg];
		int best = -1;
		double tbest = 1e30;
		for (s = 0; s < 6; s++) {	/* nearest side plane the ray leaves through */
			vec3 n = side_normal(seg, s), c = V(seg, s, 0);
			double den = vdot(dir, n), t;
			if (den >= 0) continue;	/* moving inward or parallel */
			t = vdot(vsub(c, p0), n) / den;
			if (t >= tcur - 1e-9 && t < tbest) { tbest = t; best = s; }
		}
		if (best < 0 || tbest >= 1.0) return 0;	/* reached p1 inside */
		if (sg->children[best] < 0 || sg->sides[best].wall_num != -1) {
			*hit = vscale_add(p0, dir, tbest); *hitseg = seg;
			return 1;
		}
		tcur = tbest;
		seg = sg->children[best];
	}
	return 0;
}
