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
	walk(&c, pm->data, 0, v3(0, 0, 0), 0);
	return c.faces;
}
