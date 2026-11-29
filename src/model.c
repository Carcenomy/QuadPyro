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
/* QuadPyro: polygon model interpreter (3D/INTERP.ASM, Parallax; non-commercial licence).
   Walks the model bytecode with the same rules as the original: SORTNORM picks back-then-front
   by which side of the plane the eye is on, polygons are drawn only when facing the eye, and a
   textured face's light is (1/4 + 3/4 * facing) * model light, from the view direction. */
#include <stdlib.h>
#include <string.h>
#include "model.h"

#define MAX_POINTS 1000
static vec3 pts_view[MAX_POINTS];	/* points in view space */
static vec3 pts_model[MAX_POINTS];	/* and in model space (for facing tests) */
static float pts_scr[MAX_POINTS][2];	/* and on screen, with outcodes (compiled walk, emitter.proj) */
static int pts_oc[MAX_POINTS];
static int flatcol_init[MAX_POLYGON_MODELS];

typedef struct {
	sw_view *vw;
	const qpolymodel *pm;
	vec3 pos; mat3 orient;		/* model placement */
	vec3 eye_m, fwd_m;		/* eye position and view forward in model space */
	vec3 mr, mu, mf, mt;		/* model space -> view space in one step: rows and translation */
	double light;
	int faces;
	int modelnum;
	const model_emitter *em;
} mctx;

static int rd16(const ubyte *p) { return p[0] | (p[1] << 8); }
static int rd32(const ubyte *p) { return (int)(p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24)); }
static vec3 rdv(const ubyte *p) { return v3(FIX2D(rd32(p)), FIX2D(rd32(p + 4)), FIX2D(rd32(p + 8))); }

static void defpoints(mctx *c, const ubyte *src, int start, int n, vec3 off)
{
	int i;
	for (i = 0; i < n && start + i < MAX_POINTS; i++) {
		vec3 m = vadd(rdv(src + i * 12), off);
		pts_model[start + i] = m;
		pts_view[start + i] = v3(vdot(c->mr, m) + c->mt.x, vdot(c->mu, m) + c->mt.y, vdot(c->mf, m) + c->mt.z);
	}
}

static int facing(const mctx *c, vec3 pnt, vec3 norm, vec3 off)
{
	return vdot(vsub(c->eye_m, vadd(pnt, off)), norm) > 0.0;
}

static void walk(mctx *c, const ubyte *d, int o, vec3 off, int depth)
{
	if (depth > 32) return;
	for (;;) {
		int op = rd16(d + o), n = rd16(d + o + 2);
		switch (op) {
		case 0: return;
		case 1: defpoints(c, d + o + 4, 0, n, off); o += 4 + n * 12; break;
		case 7: defpoints(c, d + o + 8, rd16(d + o + 4), n, off); o += 8 + n * 12; break;
		case 2: {	/* FLATPOLY */
			if (facing(c, rdv(d + o + 4), rdv(d + o + 16), off)) {
				vec3 p[32];
				int i;
				for (i = 0; i < n && i < 32; i++) p[i] = pts_view[rd16(d + o + 30 + i * 2)];
				if (c->em) c->em->flat(c->em->ctx, p, n, rd16(d + o + 28));
				else sw_flat_view(c->vw, p, n, rd16(d + o + 28));
				c->faces++;
			}
			o += 30 + ((n & ~1) + 1) * 2;
			break;
		}
		case 3: {	/* TMAPPOLY */
			const ubyte *uvl = d + o + 30 + ((n & ~1) + 1) * 2;
			if ((c->em && c->em->all) || facing(c, rdv(d + o + 4), rdv(d + o + 16), off)) {
				sw_vert v[32];
				double l = -vdot(c->fwd_m, rdv(d + o + 16));
				int i;
				l = (0.25 + l * 0.75) * c->light;
				for (i = 0; i < n && i < 32; i++) {
					v[i].p = pts_view[rd16(d + o + 30 + i * 2)];
					v[i].u = FIX2D(rd32(uvl + i * 12));
					v[i].v = FIX2D(rd32(uvl + i * 12 + 4));
					v[i].l = l;
					if (c->em && c->em->proj) { float s[2]; c->em->proj(c->em->ctx, v[i].p, s, &v[i].oc); v[i].sx = s[0]; v[i].sy = s[1]; }
				}
				if (c->em) c->em->tmap(c->em->ctx, v, n, model_texture(c->pm, rd16(d + o + 28)), (c->modelnum << 20) ^ o);
				else sw_tmap_view(c->vw, v, n, model_texture(c->pm, rd16(d + o + 28)), 1);
				c->faces++;
			}
			o += 30 + ((n & ~1) + 1) * 2 + n * 12;
			break;
		}
		case 4: {	/* SORTNORM: normal @4, point @16, front @28, back @30 */
			int front = rd16(d + o + 28), back = rd16(d + o + 30);
			if (facing(c, rdv(d + o + 16), rdv(d + o + 4), off)) {
				walk(c, d, o + back, off, depth + 1);
				walk(c, d, o + front, off, depth + 1);
			} else {
				walk(c, d, o + front, off, depth + 1);
				walk(c, d, o + back, off, depth + 1);
			}
			o += 32;	/* then carry on after the SORTNORM (INTERP.ASM: lea ebp,32[ebp]; next) */
			break;
		}
		case 5: o += 36; break;	/* RODBM: not used by the exit or ship models */
		case 6:	/* SUBCALL: translate by the submodel offset (animation angles are zero here) */
			walk(c, d, o + rd16(d + o + 16), vadd(off, rdv(d + o + 4)), depth + 1);
			o += 20;
			break;
		case 8: o += 4; break;	/* GLOW: ignored without glow values, as in the original exit draw */
		default:
			qp_log("model: bad opcode %d at %d\n", op, o);
			return;
		}
	}
}

/* g3_init_polygon_model: flat colours are stored as 15-bit RGB and turned into palette indices */
static void init_flat_colours(qpolymodel *pm, ubyte *d, int o, int depth)
{
	if (depth > 32) return;
	for (;;) {
		int op = rd16(d + o), n = rd16(d + o + 2);
		switch (op) {
		case 0: return;
		case 1: o += 4 + n * 12; break;
		case 7: o += 8 + n * 12; break;
		case 2: {
			int rgb = rd16(d + o + 28), c = pal_closest(((rgb >> 10) & 31) * 2, ((rgb >> 5) & 31) * 2, (rgb & 31) * 2);
			d[o + 28] = (ubyte)c; d[o + 29] = 0;
			o += 30 + ((n & ~1) + 1) * 2;
			break;
		}
		case 3: o += 30 + ((n & ~1) + 1) * 2 + n * 12; break;
		case 4: init_flat_colours(pm, d, o + rd16(d + o + 28), depth + 1); init_flat_colours(pm, d, o + rd16(d + o + 30), depth + 1); o += 32; break;
		case 5: o += 36; break;
		case 6: init_flat_colours(pm, d, o + rd16(d + o + 16), depth + 1); o += 20; break;
		case 8: o += 4; break;
		default: return;
		}
	}
}

int draw_polygon_model(sw_view *vw, int modelnum, vec3 pos, const mat3 *orient, double light)
{
	return draw_polygon_model_ex(vw, modelnum, pos, orient, light, NULL);
}

/* ---- compiled models ----
   The bytecode decoded once into native data (doubles, index arrays, texture pointers), keeping
   its tree: a list per bytecode run, SORTNORM / SUBCALL pointing at child lists. Walked with exactly
   the rules of walk() above (which stays as the reference): same order, same facing tests, same face
   light, same keys. */
enum { C_END, C_DEFP, C_FLAT, C_TMAP, C_SORT, C_SUB };
typedef struct cop {
	int op, n, start, colour, key;
	vec3 pnt, norm;			/* FLAT / TMAP / SORTNORM: plane point and normal; SUBCALL: offset in pnt */
	vec3 *pts;			/* DEFPOINTS */
	unsigned short *idx;		/* FLAT / TMAP: point indices */
	double *uv;			/* TMAP: u, v per vertex */
	const qbitmap *bm;		/* TMAP */
	struct cop *a, *b;		/* SORTNORM: front, back; SUBCALL: child in a */
} cop;
static cop *compiled[MAX_POLYGON_MODELS];

static cop *compile_list(const qpolymodel *pm, const ubyte *d, int o, int depth)
{
	cop *list = NULL;
	int n = 0, cap = 0;
	for (;;) {
		int op, cnt;
		cop *c;
		if (n == cap) { cap = cap ? cap * 2 : 8; list = (cop *)realloc(list, cap * sizeof(cop)); }
		c = &list[n];
		memset(c, 0, sizeof(*c));
		if (depth > 32) { c->op = C_END; return list; }
		op = rd16(d + o); cnt = rd16(d + o + 2);
		switch (op) {
		case 0: c->op = C_END; return list;
		case 1: case 7: {
			int i, base = op == 1 ? o + 4 : o + 8;
			c->op = C_DEFP; c->n = cnt; c->start = op == 1 ? 0 : rd16(d + o + 4);
			c->pts = (vec3 *)qp_alloc(cnt * sizeof(vec3));
			for (i = 0; i < cnt; i++) c->pts[i] = rdv(d + base + i * 12);
			o = base + cnt * 12;
			break;
		}
		case 2: case 3: {
			int i;
			c->op = op == 2 ? C_FLAT : C_TMAP; c->n = cnt < 32 ? cnt : 32;
			c->pnt = rdv(d + o + 4); c->norm = rdv(d + o + 16);
			c->idx = (unsigned short *)qp_alloc(c->n * sizeof(unsigned short));
			for (i = 0; i < c->n; i++) c->idx[i] = (unsigned short)rd16(d + o + 30 + i * 2);
			if (op == 2) {
				c->colour = rd16(d + o + 28);
				o += 30 + ((cnt & ~1) + 1) * 2;
			} else {
				const ubyte *uvl = d + o + 30 + ((cnt & ~1) + 1) * 2;
				c->uv = (double *)qp_alloc(c->n * 2 * sizeof(double));
				for (i = 0; i < c->n; i++) { c->uv[i * 2] = FIX2D(rd32(uvl + i * 12)); c->uv[i * 2 + 1] = FIX2D(rd32(uvl + i * 12 + 4)); }
				c->bm = model_texture(pm, rd16(d + o + 28));
				c->key = o;
				o += 30 + ((cnt & ~1) + 1) * 2 + cnt * 12;
			}
			break;
		}
		case 4:
			c->op = C_SORT; c->norm = rdv(d + o + 4); c->pnt = rdv(d + o + 16);
			c->a = compile_list(pm, d, o + rd16(d + o + 28), depth + 1);
			c->b = compile_list(pm, d, o + rd16(d + o + 30), depth + 1);
			o += 32;
			break;
		case 5: n--; o += 36; break;	/* RODBM: not used by the exit or ship models */
		case 6:
			c->op = C_SUB; c->pnt = rdv(d + o + 4);
			c->a = compile_list(pm, d, o + rd16(d + o + 16), depth + 1);
			o += 20;
			break;
		case 8: n--; o += 4; break;	/* GLOW */
		default:
			qp_log("model: bad opcode %d at %d\n", op, o);
			c->op = C_END; return list;
		}
		n++;
	}
}

static void walk_compiled(mctx *c, const cop *k, vec3 off, int depth)
{
	if (depth > 32) return;
	for (;; k++) {
		switch (k->op) {
		case C_END: return;
		case C_DEFP: {
			int i;
			int proj = c->em && c->em->proj != NULL;
			for (i = 0; i < k->n && k->start + i < MAX_POINTS; i++) {
				vec3 m = vadd(k->pts[i], off);
				int j = k->start + i;
				pts_view[j] = v3(vdot(c->mr, m) + c->mt.x, vdot(c->mu, m) + c->mt.y, vdot(c->mf, m) + c->mt.z);
				if (proj) c->em->proj(c->em->ctx, pts_view[j], pts_scr[j], &pts_oc[j]);
			}
			break;
		}
		case C_FLAT:
			if (facing(c, k->pnt, k->norm, off)) {
				vec3 p[32];
				int i;
				for (i = 0; i < k->n; i++) p[i] = pts_view[k->idx[i]];
				if (c->em) c->em->flat(c->em->ctx, p, k->n, k->colour);
				else sw_flat_view(c->vw, p, k->n, k->colour);
				c->faces++;
			}
			break;
		case C_TMAP:
			if ((c->em && c->em->all) || facing(c, k->pnt, k->norm, off)) {
				sw_vert v[32];
				double l = -vdot(c->fwd_m, k->norm);
				int i;
				l = (0.25 + l * 0.75) * c->light;
				for (i = 0; i < k->n; i++) {
					int j = k->idx[i];
					v[i].p = pts_view[j];
					v[i].sx = pts_scr[j][0]; v[i].sy = pts_scr[j][1]; v[i].oc = pts_oc[j];
					v[i].u = k->uv[i * 2]; v[i].v = k->uv[i * 2 + 1];
					v[i].l = l;
				}
				if (c->em) c->em->tmap(c->em->ctx, v, k->n, k->bm, (c->modelnum << 20) ^ k->key);
				else sw_tmap_view(c->vw, v, k->n, k->bm, 1);
				c->faces++;
			}
			break;
		case C_SORT:
			if (facing(c, k->pnt, k->norm, off)) {
				walk_compiled(c, k->b, off, depth + 1);
				walk_compiled(c, k->a, off, depth + 1);
			} else {
				walk_compiled(c, k->a, off, depth + 1);
				walk_compiled(c, k->b, off, depth + 1);
			}
			break;
		case C_SUB:
			walk_compiled(c, k->a, vadd(off, k->pnt), depth + 1);
			break;
		}
	}
}

int draw_polygon_model_ex(sw_view *vw, int modelnum, vec3 pos, const mat3 *orient, double light, const model_emitter *em)
{
	mctx c;
	qpolymodel *pm;
	if (modelnum < 0 || modelnum >= Pig.n_polymodels) return 0;
	pm = &Pig.models[modelnum];
	if (!flatcol_init[modelnum]) { flatcol_init[modelnum] = 1; init_flat_colours(pm, pm->data, 0, 0); }
	memset(&c, 0, sizeof(c));
	c.vw = vw; c.pm = pm; c.pos = pos; c.orient = *orient; c.light = light; c.modelnum = modelnum; c.em = em;
	c.eye_m = vrotate(vsub(vw->pos, pos), orient);
	c.fwd_m = vrotate(vw->orient.fvec, orient);
	/* view = R_view (pos + O^T m - eye): rows R_view's axes taken into model space */
	c.mr = vrotate(vw->orient.rvec, orient); c.mu = vrotate(vw->orient.uvec, orient); c.mf = vrotate(vw->orient.fvec, orient);
	c.mt = sw_to_view(vw, pos);
	if (getenv("QP_MODEL_BYTECODE")) { walk(&c, pm->data, 0, v3(0, 0, 0), 0); return c.faces; }	/* reference path */
	if (!compiled[modelnum]) compiled[modelnum] = compile_list(pm, pm->data, 0, 0);	/* after init_flat_colours */
	walk_compiled(&c, compiled[modelnum], v3(0, 0, 0), 0);
	return c.faces;
}
