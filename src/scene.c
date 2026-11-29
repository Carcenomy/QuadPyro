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
/* QuadPyro: the end-of-level exterior (MAIN/ENDLEVEL.C, MAIN/TERRAIN.C; Parallax, non-commercial
   licence). Placement and data follow the original; drawing goes through the stand-in renderer. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include "scene.h"
#include "model.h"
#include "render.h"
#include "segs.h"

#define GRID_SCALE 40.0		/* i2f(2*20) */
#define HEIGHT_SCALE 1.0	/* f1_0 */
#define SATELLITE_DIST 1024.0
#define STATION_DIST 1024.0
static const vec3 sun = { 0x2e14 / 65536.0, 0xe8f5 / 65536.0, 0x5eb8 / 65536.0 };	/* TERRAIN.C light */

/* ---- terrain ---- */
static int H(const qscene *sc, int i, int j)
{
	/* the original reads past the array at the far edges (get_avg_light at i = grid_w-1); clamp */
	if (i < 0) i = 0; if (i > sc->grid_h - 1) i = sc->grid_h - 1;
	if (j < 0) j = 0; if (j > sc->grid_w - 1) j = sc->grid_w - 1;
	return sc->height[i * sc->grid_w + j];
}

static vec3 get_pnt(const qscene *sc, int i, int j)	/* terrain space: x = i, z = j, y = height */
{
	return v3(GRID_SCALE * i, H(sc, i, j) * HEIGHT_SCALE, GRID_SCALE * j);
}

static double get_face_light(vec3 p0, vec3 p1, vec3 p2)
{
	return -vdot(vnormal(p0, p1, p2), sun);
}

static double get_avg_light(const qscene *sc, int i, int j, int quirk)
{
	vec3 pp = get_pnt(sc, i, j), p[6];
	double sum = 0;
	int f;
	p[0] = get_pnt(sc, i - 1, j); p[1] = get_pnt(sc, i, j - 1); p[2] = get_pnt(sc, i + 1, j - 1);
	p[3] = get_pnt(sc, i + 1, j); p[4] = get_pnt(sc, i, j + 1); p[5] = get_pnt(sc, i - 1, j + 1);
	for (f = 0; f < 6; f++) sum += get_face_light(pp, p[f], p[(f + 1) % (quirk ? 5 : 6)]);
	return sum / 6;
}

static void build_light_table(qscene *sc, int quirk)
{
	int i, j;
	double l, lo = 1e30, hi = -1e30;
	sc->light = (double *)qp_alloc(sc->grid_w * sc->grid_h * sizeof(double));	/* row/column 0 stay 0 (unset in the original) */
	for (i = 1; i < sc->grid_h; i++)
		for (j = 1; j < sc->grid_w; j++) {
			l = get_avg_light(sc, i, j, quirk);
			if (l > hi) hi = l;
			if (l < lo) lo = l;
		}
	for (i = 1; i < sc->grid_h; i++)
		for (j = 1; j < sc->grid_w; j++) {
			l = get_avg_light(sc, i, j, quirk);
			sc->light[i * sc->grid_w + j] = hi == lo ? l : (l - lo) / (hi - lo) * (255.0 / 256.0);
		}
}

vec3 terrain_point(const qscene *sc, int i, int j)
{
	vec3 p = vscale_add(sc->start_point, sc->surface_orient.rvec, GRID_SCALE * i);
	p = vscale_add(p, sc->surface_orient.fvec, GRID_SCALE * j);
	return vscale_add(p, sc->surface_orient.uvec, H(sc, i, j) * HEIGHT_SCALE);
}

/* ---- loading ---- */
static char *next_line(char **pp)
{
	char *s = *pp, *e;
	if (!s || !*s) return NULL;
	e = strchr(s, '\n');
	if (e) { *e = 0; *pp = e + 1; } else *pp = s + strlen(s);
	return s;
}

int scene_load(qscene *sc, int level, const qscene_opts *o)
{
	char name[16], *text, *cur, *line, *p;
	int size, var = 0, i, s, lo = 255;
	ubyte *raw;
	double exit_h = 0, sat_h = 0, sat_p = 0, st_h = 0, st_p = 0;
	memset(sc, 0, sizeof(*sc));
	sc->satellite_size = 400;
	sprintf(name, "level%02d.txb", level);
	raw = hog_load(name, &size);
	if (!raw) return 0;
	text = txb_decode(raw, size);
	free(raw);
	for (cur = text; (line = next_line(&cur)) != NULL; ) {
		int a, b;
		if ((p = strchr(line, ';')) != NULL) *p = 0;
		for (p = line + strlen(line) - 1; p >= line && isspace((unsigned char)*p); *p-- = 0) ;
		for (p = line; isspace((unsigned char)*p); p++) ;
		if (!*p) continue;
		switch (var) {
		case 0: if (!iff_load(p, &sc->terrain_bm, 1)) return 0; break;
		case 1: if (!iff_load(p, &sc->height_bm, 0)) return 0; break;
		case 2: sscanf(p, "%d,%d", &sc->exit_bmx, &sc->exit_bmy); break;
		case 3: exit_h = atoi(p) / 360.0; break;
		case 4: if (!iff_load(p, &sc->satellite_bm, 1)) return 0; break;
		case 5: sscanf(p, "%d,%d", &a, &b); sat_h = a / 360.0; sat_p = -b / 360.0; break;
		case 6: sc->satellite_size = atoi(p); break;
		case 7: sscanf(p, "%d,%d", &a, &b); st_h = a / 360.0; st_p = -b / 360.0; break;
		}
		var++;
	}
	free(text);
	if (var != 8) { qp_log("scene: %s has %d entries, expected 8\n", name, var); return 0; }
	qp_log("scene: %s terrain %dx%d tex %dx%d planet %dx%d size %g exit %d,%d heading %g\n", name,
		sc->height_bm.w, sc->height_bm.h, sc->terrain_bm.w, sc->terrain_bm.h, sc->satellite_bm.w, sc->satellite_bm.h,
		sc->satellite_size, sc->exit_bmx, sc->exit_bmy, exit_h * 360);

	/* load_terrain: heights with the minimum subtracted */
	sc->grid_w = sc->height_bm.w; sc->grid_h = sc->height_bm.h;
	sc->height = (int *)qp_alloc(sc->grid_w * sc->grid_h * sizeof(int));
	for (i = 0; i < sc->grid_w * sc->grid_h; i++) if (sc->height_bm.data[i] < lo) lo = sc->height_bm.data[i];
	for (i = 0; i < sc->grid_w * sc->grid_h; i++) sc->height[i] = sc->height_bm.data[i] - lo;
	build_light_table(sc, o->light_quirk);

	/* find the exit: the side whose child is -2 */
	sc->exit_seg = -1;
	for (i = 0; i < Mine.num_segments && sc->exit_seg < 0; i++)
		for (s = 0; s < 6; s++)
			if (Mine.segments[i].children[s] == -2) { sc->exit_seg = i; sc->exit_side = s; break; }
	if (sc->exit_seg < 0) { qp_log("scene: no exit side in the mine\n"); return 0; }
	sc->mine_exit_point = segment_center(sc->exit_seg);
	sc->mine_exit_orient = segment_orient(sc->exit_seg);
	sc->mine_side_exit_point = side_center(sc->exit_seg, sc->exit_side);
	sc->mine_ground_exit_point = vscale_add(sc->mine_exit_point, sc->mine_exit_orient.uvec, -20.0);
	{	/* surface orientation, station, satellite */
		mat3 exit_orient = angles_2_matrix(0, 0, exit_h), eT = mtranspose(&exit_orient), tm;
		vec3 tv, dir;
		sc->surface_orient = mmul(&sc->mine_exit_orient, &eT);
		tm = angles_2_matrix(st_p, 0, st_h);
		dir = vunrotate(tm.fvec, &sc->surface_orient);
		sc->station_pos = vscale_add(sc->mine_exit_point, dir, STATION_DIST);
		tm = angles_2_matrix(sat_p, 0, sat_h);
		tv = vunrotate(tm.fvec, &sc->surface_orient);
		sc->satellite_pos = vscale_add(sc->mine_exit_point, tv, SATELLITE_DIST);
		tm = vector_2_matrix(tv, &sc->surface_orient.uvec, NULL);
		sc->satellite_upvec = vscale(tm.uvec, sc->satellite_size * 9 / 4);
	}
	/* render_terrain's start point: grid (org_i = exit_bmy, org_j = exit_bmx) at the ground exit */
	sc->start_point = vscale_add(sc->mine_ground_exit_point, sc->surface_orient.rvec, -sc->exit_bmy * GRID_SCALE);
	sc->start_point = vscale_add(sc->start_point, sc->surface_orient.fvec, -sc->exit_bmx * GRID_SCALE);
	/* generate_starfield */
	qp_srand(1);
	for (i = 0; i < MAX_STARS; i++) {
		double x = (double)((int)qp_rand() - 16383) * 16384.0 / 65536.0;
		double z = (double)((int)qp_rand() - 16383) * 16384.0 / 65536.0;
		double y = (double)(qp_rand() / 2) * 16384.0 / 65536.0;
		sc->stars[i] = v3(x, y, z);
	}
	qp_log("scene: exit segment %d side %d, exit point %.1f %.1f %.1f, satellite %.1f %.1f %.1f\n", sc->exit_seg, sc->exit_side,
		sc->mine_exit_point.x, sc->mine_exit_point.y, sc->mine_exit_point.z, sc->satellite_pos.x, sc->satellite_pos.y, sc->satellite_pos.z);
	return 1;
}

/* ---- drawing ---- */
static void draw_stars(sw_view *vw, const qscene *sc)
{
	int i, intensity = 31, col = 0;
	for (i = 0; i < MAX_STARS; i++) {
		vec3 d;
		if ((i & 63) == 0) { col = pal_closest(intensity * 2, intensity * 2, intensity * 2); intensity -= 3; }	/* BM_XRGB */
		d = vrotate(vunrotate(sc->stars[i], &sc->surface_orient), &vw->orient);	/* direction only */
		if (d.z > 0) sw_pixel_view(vw, d, col);
	}
}

/* g3_draw_rod_tmap (3D/ROD.ASM): a quad from bot to top, perpendicular to the view ray */
static void draw_rod_tmap(sw_view *vw, const qbitmap *bm, vec3 bot, double bw, vec3 top, double tw, double light)
{
	static const double uv[4][2] = { { 0x200 / 65536.0, 0x200 / 65536.0 }, { 0xfe00 / 65536.0, 0x200 / 65536.0 },
		{ 0xfe00 / 65536.0, 0xfe00 / 65536.0 }, { 0x200 / 65536.0, 0xfe00 / 65536.0 } };
	double ry = vw->sy / vw->sx;	/* matrix_scale y relative to x */
	vec3 delta = vsub(top, bot), n, ofs;
	sw_vert v[4];
	int i;
	delta.y /= ry;
	n = vnorm(vcross(vnorm(delta), vnorm(bot)));
	n.y *= ry;
	ofs = vscale(n, tw); ofs.z = 0;
	v[0].p = vadd(top, ofs); v[1].p = vsub(top, ofs);
	ofs = vscale(n, bw); ofs.z = 0;
	v[2].p = vsub(bot, ofs); v[3].p = vadd(bot, ofs);
	for (i = 0; i < 4; i++) { v[i].u = uv[i][0]; v[i].v = uv[i][1]; v[i].l = light; }
	sw_tmap_view(vw, v, 4, bm, 1);
}

typedef struct { double d; int i, j; } cellord;
static int cmp_far(const void *a, const void *b)
{
	double x = ((const cellord *)a)->d, y = ((const cellord *)b)->d;
	return x < y ? 1 : x > y ? -1 : 0;
}

static void draw_tri(sw_view *vw, const qscene *sc, const qscene_opts *o, vec3 p0, vec3 p1, vec3 p2, const double uvl[3][3])
{
	sw_vert v[3];
	int k;
	if (o->cull_terrain && vdot(vsub(vw->pos, p0), vnormal(p0, p1, p2)) <= 0) return;
	v[0].p = p0; v[1].p = p1; v[2].p = p2;
	for (k = 0; k < 3; k++) { v[k].u = uvl[k][0]; v[k].v = uvl[k][1]; v[k].l = uvl[k][2]; }
	sw_tmap(vw, v, 3, &sc->terrain_bm, 1);
}

/* The mine seen from outside is seen only through the exit opening: RENDER.C clips everything past a
   portal to the portal's screen rectangle (its render windows), so do the same with the exit side.
   Without it the tunnel's floor, which faces up, showed through the hill from above. */
static void render_mine_through_exit(sw_view *vw, const qscene *sc, const qrender_opts *mine)
{
	int k, ox = vw->vx, oy = vw->vy, ow = vw->vw, oh = vw->vh, x0, y0, x1, y1;
	double l = 1e30, r = -1e30, t = 1e30, b = -1e30;
	const qsegment *sg = &Mine.segments[sc->exit_seg];
	vec3 p0 = Mine.vertices[sg->verts[Side_to_verts[sc->exit_side][0]]];
	if (vdot(vsub(vw->pos, p0), vsub(sc->mine_side_exit_point, sc->mine_exit_point)) <= 0) {	/* behind the opening (outward = centre to exit side) */
		if (find_point_seg(vw->pos, sc->exit_seg) >= 0) render_mine(vw, sc->exit_seg, mine);	/* still in the tunnel: whole window */
		return;	/* otherwise up on the hill: the tunnel is hidden */
	}
	for (k = 0; k < 4; k++) {
		vec3 v = sw_to_view(vw, Mine.vertices[sg->verts[Side_to_verts[sc->exit_side][k]]]);
		double x, y;
		if (v.z <= vw->near_z) { l = ox; r = ox + ow; t = oy; b = oy + oh; break; }	/* straddles the eye: whole window */
		x = vw->cx + v.x * vw->sx / v.z; y = vw->cy - v.y * vw->sy / v.z;
		if (x < l) l = x;
		if (x > r) r = x;
		if (y < t) t = y;
		if (y > b) b = y;
	}
	x0 = (int)floor(l); y0 = (int)floor(t); x1 = (int)ceil(r); y1 = (int)ceil(b);
	if (x0 < ox) x0 = ox;
	if (y0 < oy) y0 = oy;
	if (x1 > ox + ow) x1 = ox + ow;
	if (y1 > oy + oh) y1 = oy + oh;
	if (x1 <= x0 || y1 <= y0) return;
	sw_set_window(vw, x0, y0, x1 - x0, y1 - y0);
	render_mine(vw, sc->exit_seg, mine);
	sw_set_window(vw, ox, oy, ow, oh);
}

static void render_terrain(sw_view *vw, const qscene *sc, const qscene_opts *o, const qrender_opts *mine)
{
	int i, j, n = 0, nc = (sc->grid_h - 1) * (sc->grid_w - 1), org_i = sc->exit_bmy, org_j = sc->exit_bmx, mine_tiles_drawn = 0;
	cellord *ord = (cellord *)qp_alloc(nc * sizeof(cellord));
#define LV(a, b) (sc->light[(a) * sc->grid_w + (b)])
	for (i = 0; i < sc->grid_h - 1; i++)
		for (j = 0; j < sc->grid_w - 1; j++) {
			vec3 c = vscale(vadd(terrain_point(sc, i, j), terrain_point(sc, i + 1, j + 1)), 0.5);
			ord[n].d = vmag(vsub(c, vw->pos)); ord[n].i = i; ord[n].j = j; n++;
		}
	qsort(ord, n, sizeof(cellord), cmp_far);	/* painter's: far cells first */
	for (n = 0; n < nc; n++) {
		double t1[3][3], t2[3][3];
		vec3 p0, p1, p2, p3;
		i = ord[n].i; j = ord[n].j;
		p0 = terrain_point(sc, i, j); p1 = terrain_point(sc, i, j + 1);
		p2 = terrain_point(sc, i + 1, j + 1); p3 = terrain_point(sc, i + 1, j);
		/* draw_cell: two triangles, u = i/4, v = j/4, per-vertex light */
		t1[0][0] = i / 4.0; t1[0][1] = j / 4.0; t1[0][2] = LV(i, j);
		t1[1][0] = i / 4.0; t1[1][1] = (j + 1) / 4.0; t1[1][2] = LV(i, j + 1);
		t1[2][0] = (i + 1) / 4.0; t1[2][1] = j / 4.0; t1[2][2] = LV(i + 1, j);
		draw_tri(vw, sc, o, p0, p1, p3, t1);
		t2[0][0] = i / 4.0; t2[0][1] = (j + 1) / 4.0; t2[0][2] = LV(i, j + 1);
		t2[1][0] = (i + 1) / 4.0; t2[1][1] = (j + 1) / 4.0; t2[1][2] = LV(i + 1, j + 1);
		t2[2][0] = (i + 1) / 4.0; t2[2][1] = j / 4.0; t2[2][2] = LV(i + 1, j);
		draw_tri(vw, sc, o, p1, p2, p3, t2);
		/* TERRAIN.C draw_cell: the tunnel goes into the hill at the exit point. Once the four cells
		   around it are drawn, render the mine from the exit segment; nearer cells then cover it */
		if (i == org_i && j == org_j) mine_tiles_drawn |= 1;
		if (i == org_i - 1 && j == org_j) mine_tiles_drawn |= 2;
		if (i == org_i && j == org_j - 1) mine_tiles_drawn |= 4;
		if (i == org_i - 1 && j == org_j - 1) mine_tiles_drawn |= 8;
		if (mine_tiles_drawn == 0xf) {
			if (mine) render_mine_through_exit(vw, sc, mine);
			mine_tiles_drawn = -1;
		}
	}
#undef LV
	free(ord);
}

void render_external_scene(sw_view *vw, qscene *sc, const qscene_opts *o, const qrender_opts *mine)
{
	sw_clear(vw, pal_closest(0, 0, 0));
	draw_stars(vw, sc);
	{	/* satellite */
		vec3 p = sw_to_view(vw, sc->satellite_pos);
		vec3 top = vadd(p, vrotate(sc->satellite_upvec, &vw->orient));
		if (p.z > 0) draw_rod_tmap(vw, &sc->satellite_bm, p, sc->satellite_size, top, sc->satellite_size, 1.0);
	}
	render_terrain(vw, sc, o, mine);
	{	/* draw_exit_model */
		vec3 pos = vscale_add(sc->mine_exit_point, sc->mine_exit_orient.fvec, 15.0);
		draw_polygon_model(vw, sc->mine_destroyed ? Pig.destroyed_exit_model : Pig.exit_model, pos, &sc->mine_exit_orient, 1.0);
	}
}

/* ---- mine (stand-in check, not the real portal renderer) ---- */
extern const qbitmap *side_bitmap(int t1, int t2, qbitmap *tmp);	/* render.c */

typedef struct { double d; int seg, side; } sideord;
static int cmp_side(const void *a, const void *b)
{
	double x = ((const sideord *)a)->d, y = ((const sideord *)b)->d;
	return x < y ? 1 : x > y ? -1 : 0;
}

void render_mine_brute(sw_view *vw, double radius)
{
	int s, sd, n = 0, k;
	sideord *ord = (sideord *)qp_alloc(Mine.num_segments * 6 * sizeof(sideord));
	for (s = 0; s < Mine.num_segments; s++) {
		const qsegment *sg = &Mine.segments[s];
		if (vmag(vsub(segment_center(s), vw->pos)) > radius) continue;
		for (sd = 0; sd < 6; sd++) {
			if (sg->children[sd] != -1 && sg->sides[sd].wall_num == -1) continue;	/* open or the exit */
			ord[n].d = vmag(vsub(side_center(s, sd), vw->pos)); ord[n].seg = s; ord[n].side = sd; n++;
		}
	}
	qsort(ord, n, sizeof(sideord), cmp_side);
	for (k = 0; k < n; k++) {
		const qsegment *sg = &Mine.segments[ord[k].seg];
		const qside *sdp = &sg->sides[ord[k].side];
		sw_vert v[4];
		qbitmap tmp;
		int i;
		for (i = 0; i < 4; i++) {
			v[i].p = Mine.vertices[sg->verts[Side_to_verts[ord[k].side][i]]];
			v[i].u = sdp->uvls[i].u; v[i].v = sdp->uvls[i].v; v[i].l = sdp->uvls[i].l;
		}
		if (!getenv("QP_NOCULL") && vdot(vsub(vw->pos, v[0].p), vnormal(v[0].p, v[1].p, v[2].p)) <= 0) continue;	/* back face */
		{	/* RENDER.C render_face: static light + the viewer's headlight (LIGHTING.C compute_headlight_light:
			   Beam_brightness 1/2, no beam cone, reach MAX_DIST 64, face light = facing * Face_reflectivity 1/2) */
			double face_light = -vdot(vw->orient.fvec, vnormal(v[0].p, v[1].p, v[2].p)) * 0.5;
			if (face_light < 0) face_light = 0;
			for (i = 0; i < 4; i++) {
				double dist = vmag(vsub(v[i].p, vw->pos));
				if (dist < 64.0) v[i].l += 0.5 * ((64.0 - dist) / 32.0) * (0.25 + face_light / 2);
				if (v[i].l > 1.0) v[i].l = 1.0;	/* MAX_LIGHT */
			}
		}
		if (getenv("QP_SIDELOG") && k >= n - 4) {
			const qbitmap *b = side_bitmap(sdp->tmap_num, sdp->tmap_num2, &tmp);
			qp_log("side %d/%d tmap %d/%d -> bitmap %d '%s' %dx%d first texel %d, uvl0 %.3f %.3f %.3f uvl2 %.3f %.3f %.3f dist %.1f\n",
				ord[k].seg, ord[k].side, sdp->tmap_num, sdp->tmap_num2, Pig.textures[sdp->tmap_num], pig_bitmap_name(Pig.textures[sdp->tmap_num]),
				b ? b->w : 0, b ? b->h : 0, b ? b->data[0] : -1, v[0].u, v[0].v, v[0].l, v[2].u, v[2].v, v[2].l, ord[k].d);
		}
		sw_tmap(vw, v, 4, side_bitmap(sdp->tmap_num, sdp->tmap_num2, &tmp), !getenv("QP_NOLIGHT"));
	}
	free(ord);
}
