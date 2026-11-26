/* QuadPyro native renderer (NV1). See nr.h.

   What the NV1 is good at, and what this does with it (numbers: notes/nv1-notes.md, Wub):
   - The native primitive is a textured quadratic patch: 9 screen points through which the patch
     passes, texture mapped by the quadratic. So every surface here is a 3x3 grid of world points
     (a Lagrange quadratic surface): mine sides, terrain, model faces. Perspective comes from
     projecting all 9 points (a quadratic approximates 1/z well while depth varies little across the
     patch); curvature is free in the same breath, so:
       - mine panels meeting at under curve_deg are curved to blend (edge midpoints from a smooth
         curve through the neighbouring panels' edges), which rounds off the exit tunnel's incline;
       - terrain patches cover 2x2 cells, and their 9 points are exactly the heightfield's vertices.
   - There is no texture memory: every patch streams its texels every frame (~0.108 us each, CPU
     busy throughout). Texels are the budget. So:
       - a patch's texel count follows its size on screen, separately along each axis (rip-maps),
         at `density` texels per pixel;
       - patches are split only along the axis whose depth varies too much, and pieces wholly outside
         the view are dropped before a texel moves;
       - light is static (user decision 2026-11-25) and baked into the stored texels once.
   - Fill (~13.8 ns/px) runs on the card after the call returns, overlapping our CPU work for the next
     patch, so geometry is computed and submitted patch by patch (no frame-wide list).
   - Anything outside the clip rectangle costs no fill. The cockpit frame and the letterbox bars are
     drawn into both buffers once; after that only the 3D window (clipped) and the cockpit tiles
     overlapping it are redrawn.
   - No Z-buffer: painter's order everywhere (render list back to front, sides of a convex segment
     in any order, objects after their segment's sides, terrain patches far to near, model BSP). */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "nr.h"
#include "nvdev.h"
#include "ntex.h"
#include "segs.h"
#include "render.h"
#include "model.h"

nr_stats Nrs;
const char *const Nr_prof_names[NR_P_N] = { "frame", "list", "light", "sides", "relight", "levels", "models", "mbake",
	"sprites", "terrain", "sky", "cockpit", "mpieces", "split", "leaf", "cull" };
/* CPU profile: cycles charged to the current section, minus time spent inside draw calls */
static int pcur;
static double plast, psub;
static void pswitch(int k)
{
	double c = nvd_rdtsc();
	Nrs.prof[pcur] += (c - plast) - (Nvd.submit_cyc - psub);
	plast = c; psub = Nvd.submit_cyc; pcur = k;
}
static int ppush(int k) { int o = pcur; pswitch(k); return o; }
static void pstart(void) { pcur = NR_P_FRAME; plast = nvd_rdtsc(); psub = Nvd.submit_cyc; }
static sw_view cam;	/* camera + 3D window (only the projection fields; no pixels) */
static const nr_opts *O;
#define NEAR_Z 0.25
#define MAX_DEPTH 6

static double now_ms(void)
{
#ifdef _WIN32
	static LARGE_INTEGER f;
	LARGE_INTEGER c;
	if (!f.QuadPart) QueryPerformanceFrequency(&f);
	QueryPerformanceCounter(&c);
	return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
#else
	return 0;
#endif
}

void nr_defaults(nr_opts *o)
{
	o->density = 0.5;
	o->depth_ratio = 1.5;
	o->grow = 0.5;
	o->flat_px = 0.4;
	o->curves = 1;
	o->curve_deg = 20.0;
	o->cull_terrain = 1;
	o->sky_clear = 1;
	o->streamlight = 1;
}

/* ======================= quadratic patches ======================= */
static void basis(double s, double b[3])
{
	b[0] = 2.0 * (s - 0.5) * (s - 1.0);
	b[1] = -4.0 * s * (s - 1.0);
	b[2] = 2.0 * s * (s - 0.5);
}

static vec3 eval9(const vec3 *g, double s, double t)
{
	double bs[3], bt[3];
	vec3 r = { 0, 0, 0 };
	int c, w;
	basis(s, bs); basis(t, bt);
	for (c = 0; c < 3; c++)
		for (w = 0; w < 3; w++) {
			double k = bs[c] * bt[w];
			r.x += k * g[c * 3 + w].x; r.y += k * g[c * 3 + w].y; r.z += k * g[c * 3 + w].z;
		}
	return r;
}

/* outside one view plane: left, right, top, bottom (3D window + margin), near */
static int outcode(vec3 v)
{
	const double m = 4.0;
	int c = 0;
	if (v.x * cam.sx + (cam.cx - (cam.vx - m)) * v.z < 0) c |= 1;
	if (-v.x * cam.sx + ((cam.vx + cam.vw + m) - cam.cx) * v.z < 0) c |= 2;
	if ((cam.cy - (cam.vy - m)) * v.z - v.y * cam.sy < 0) c |= 4;
	if (v.y * cam.sy + ((cam.vy + cam.vh + m) - cam.cy) * v.z < 0) c |= 8;
	if (v.z < NEAR_Z) c |= 16;
	return c;
}

static void project(vec3 v, float *out)
{
	double iz = 1.0 / (v.z < NEAR_Z ? NEAR_Z : v.z);	/* one divide per point */
	out[0] = (float)(cam.cx + v.x * cam.sx * iz);
	out[1] = (float)(cam.cy - v.y * cam.sy * iz);
}

static double dist2(const float *a, const float *b)
{
	double dx = a[0] - b[0], dy = a[1] - b[1];
	return sqrt(dx * dx + dy * dy);
}

static int near_bilinear(const float *m, const float *a, const float *b, double lim)
{
	double dx = 2.0 * m[0] - a[0] - b[0], dy = 2.0 * m[1] - a[1] - b[1];
	return dx * dx + dy * dy <= 4.0 * lim * lim;
}

/* texels kept along an axis: the largest reduction that still gives `want` texels, at least 4 */
static int pick_level(int n, double want, int maxl)
{
	int i = 0;
	while (i < maxl && (n >> (i + 1)) >= 4 && (double)(n >> (i + 1)) >= want) i++;
	return i;
}

static void grow_points(float (*p)[2], int n, double g)
{
	float c[2];
	int k;
	if (g <= 0) return;
	if (n == 9) { c[0] = p[4][0]; c[1] = p[4][1]; }
	else { c[0] = (p[0][0] + p[1][0] + p[2][0] + p[3][0]) * 0.25f; c[1] = (p[0][1] + p[1][1] + p[2][1] + p[3][1]) * 0.25f; }
	for (k = 0; k < n; k++) {
		double dx, dy, l;
		if (n == 9 && k == 4) continue;
		dx = p[k][0] - c[0]; dy = p[k][1] - c[1]; l = sqrt(dx * dx + dy * dy);
		if (l > 1e-3) { p[k][0] += (float)(dx / l * g); p[k][1] += (float)(dy / l * g); }
	}
}

/* fade rows padded one each side (bilinear light rounding never indexes outside the table) */
static u16 FadePad[34][256];

/* Region [s0,s1] x [t0,t1] of tx at reduction (li, lj), as a texture reference: lit while streaming
   (palette indices + light plane) when the texture carries an index image, else stored texels. */
static void tex_ref(ntex *tx, double s0, double s1, double t0, double t1, int li, int lj, nvtexref *ref)
{
	int ns = (int)((s1 - s0) * tx->w + 0.5), nt = (int)((t1 - t0) * tx->h + 0.5);
	memset(ref, 0, sizeof(*ref));
	ref->w = ns >> li; ref->h = nt >> lj;
	if (O->streamlight && tx->idx) {
		int sxs = 1 << li, sys = 1 << lj, x0 = (int)(s0 * tx->w + 0.5), y0 = (int)(t0 * tx->h + 0.5);
		ref->ix = tx->idx + (y0 + (sys >> 1)) * tx->idx_w + x0 + (sxs >> 1);
		ref->ixpitch = tx->idx_w * sys; ref->sx = sxs;
		ref->cut = tx->alpha;
		if (tx->nolight) ref->pal = Raw555;
		else if (tx->lkey[0] == tx->lkey[1] && tx->lkey[1] == tx->lkey[2] && tx->lkey[2] == tx->lkey[3]) {
			ref->pal = FadePad[1];	/* one light over the region (model faces, evenly lit walls) */
			ref->la = tx->lkey[0] * 16384;
		} else {	/* L(s,t) = k0 + (k1-k0) s + (k3-k0) t + D s t at texel centres, in 16.16 rows */
			double k0 = tx->lkey[0] * 16384.0, k1 = tx->lkey[1] * 16384.0, k2 = tx->lkey[2] * 16384.0, k3 = tx->lkey[3] * 16384.0;
			double D = k0 - k1 + k2 - k3, sB = (s1 - s0) / ref->w, tB = (t1 - t0) / ref->h, sA = s0 + 0.5 * sB, tA = t0 + 0.5 * tB;
			ref->pal = FadePad[1];
			ref->la = (int)floor(k0 + (k1 - k0) * sA + (k3 - k0) * tA + D * sA * tA + 0.5);
			ref->lb = (int)floor(((k1 - k0) + D * tA) * sB + 0.5);
			ref->lc = (int)floor(((k3 - k0) + D * sA) * tB + 0.5);
			ref->ld = (int)floor(D * sB * tB + 0.5);
		}
		return;
	}
	{ int pl = ppush(NR_P_LEVEL); ref->p = ntex_level(tx, li, lj); pswitch(pl); }
	ref->pitch = tx->w >> li;
	ref->p += (int)(t0 * (tx->h >> lj) + 0.5) * ref->pitch + (int)(s0 * (tx->w >> li) + 0.5);
}

/* Draw one patch: g = 9 view-space points (col along s / texture x, row along t / texture y),
   covering [s0,s1] x [t0,t1] of texture tx (base level).
   A piece is drawn only when it lies wholly in front of the near plane and its points are within
   the card's coordinate range (SCR_LIM: the NV1 rasterises 12-bit coordinates; beyond that they
   wrap and a piece lands across the screen as a shard). Otherwise it is split further, below 4
   texels too (tiny regions are resampled into a 4-texel strip), and dropped at MAX_FORCE_DEPTH. */
#define SCR_LIM 2000.0f
#define MAX_FORCE_DEPTH 10
static u16 tiny[256 * 256];

/* face: +1 / -1 = which way the grid's quadrant normals vnormal(p00, p01, p10) face the viewer
   (single-sided surface: pieces wholly turned away are dropped, at every subdivision level);
   0 = two-sided */
static int backfacing(const vec3 *g, int face)
{
	int c, r;
	if (!face) return 0;
	for (c = 0; c < 2; c++)
		for (r = 0; r < 2; r++) {
			vec3 p0 = g[c * 3 + r], p1 = g[c * 3 + r + 1], p3 = g[(c + 1) * 3 + r], n = vcross(vsub(p1, p0), vsub(p3, p1));
			if (-vdot(p0, n) * face > 0) return 0;
		}
	return 1;
}

static int out_of_range(const float (*p)[2], int n)
{
	int k;
	for (k = 0; k < n; k++)
		if (p[k][0] < -SCR_LIM || p[k][0] > SCR_LIM || p[k][1] < -SCR_LIM || p[k][1] > SCR_LIM) return 1;
	return 0;
}

static void emit(const vec3 *g, ntex *tx, double s0, double s1, double t0, double t1, int depth, int face)
{
	int k, c, r, and_code = 0x1f, any_near = 0, ns, nt, split_s = 0, split_t = 0, projected = 0, ppc = ppush(NR_P_CULL);
	double rs = 1, rt = 1;
	float p[9][2];
	for (k = 0; k < 9; k++) {
		int oc = outcode(g[k]);
		and_code &= oc;
		if (oc & 16) any_near = 1;
	}
	if (and_code || backfacing(g, face)) { Nrs.culled++; pswitch(ppc); return; }
	ns = (int)((s1 - s0) * tx->w + 0.5);
	nt = (int)((t1 - t0) * tx->h + 0.5);
	if (!any_near && depth < MAX_DEPTH) {	/* perspective: split the axis along which depth varies too much */
		for (r = 0; r < 3; r++) {
			double lo = 1e30, hi = 0;
			for (c = 0; c < 3; c++) { double z = g[c * 3 + r].z; if (z < lo) lo = z; if (z > hi) hi = z; }
			if (hi / lo > rs) rs = hi / lo;
		}
		for (c = 0; c < 3; c++) {
			double lo = 1e30, hi = 0;
			for (r = 0; r < 3; r++) { double z = g[c * 3 + r].z; if (z < lo) lo = z; if (z > hi) hi = z; }
			if (hi / lo > rt) rt = hi / lo;
		}
		split_s = rs > O->depth_ratio && ns >= 8;
		split_t = rt > O->depth_ratio && nt >= 8;
	}
	if (!split_s && !split_t) {	/* leaf candidate: must be in front and in range */
		int bad = any_near;
		if (!bad) {
			for (k = 0; k < 9; k++) project(g[k], p[k]);
			projected = 1;
			bad = out_of_range((const float (*)[2])p, 9);
		}
		if (bad) {
			if (depth >= MAX_FORCE_DEPTH) { Nrs.dropped++; pswitch(ppc); return; }
			split_s = split_t = 1;
			Nrs.forced++;
		}
	}
	pswitch(ppc);
	if (split_s || split_t) {
		int na = split_s ? 2 : 1, nb = split_t ? 2 : 1, a, b, order[4], nch = 0;
		vec3 e[5][5], ch[4][9];
		double cz[4], cs0[4], cs1[4], ct0[4], ct1[4];
		int pp = ppush(NR_P_SPLIT);
		Nrs.splits++;
		for (a = 0; a <= 2 * na; a++)
			for (b = 0; b <= 2 * nb; b++) e[a][b] = eval9(g, (double)a / (2 * na), (double)b / (2 * nb));
		for (a = 0; a < na; a++)
			for (b = 0; b < nb; b++) {
				double z = 0;
				for (c = 0; c < 3; c++)
					for (r = 0; r < 3; r++) { ch[nch][c * 3 + r] = e[a * 2 + c][b * 2 + r]; z += e[a * 2 + c][b * 2 + r].z; }
				cz[nch] = z;
				cs0[nch] = s0 + (s1 - s0) * a / na; cs1[nch] = s0 + (s1 - s0) * (a + 1) / na;
				ct0[nch] = t0 + (t1 - t0) * b / nb; ct1[nch] = t0 + (t1 - t0) * (b + 1) / nb;
				order[nch] = nch; nch++;
			}
		for (a = 0; a < nch; a++)	/* far first */
			for (b = a + 1; b < nch; b++)
				if (cz[order[b]] > cz[order[a]]) { int t = order[a]; order[a] = order[b]; order[b] = t; }
		pswitch(pp);
		for (a = 0; a < nch; a++) {
			int i = order[a];
			emit(ch[i], tx, cs0[i], cs1[i], ct0[i], ct1[i], depth + 1, face);
		}
		return;
	}
	{
		float q[4][2];
		double ls = 0, lt = 0, fs = (s1 - s0) * tx->w, ft = (t1 - t0) * tx->h;
		int li, lj, flat;
		nvtexref ref = { 0 };
		int pp = ppush(NR_P_LEAF);
		if (!projected) for (k = 0; k < 9; k++) project(g[k], p[k]);
		for (r = 0; r < 3; r++) { double l = dist2(p[r], p[3 + r]) + dist2(p[3 + r], p[6 + r]); if (l > ls) ls = l; }
		for (c = 0; c < 3; c++) { double l = dist2(p[c * 3], p[c * 3 + 1]) + dist2(p[c * 3 + 1], p[c * 3 + 2]); if (l > lt) lt = l; }
		if (fs < 3.5 || ft < 3.5) {	/* under 4 texels along an axis (forced splits): resample the region */
			int TW = fs < 3.5 ? 4 : (ns >= 256 ? 256 : ns), TH = ft < 3.5 ? 4 : (nt >= 256 ? 256 : nt), x, y;
			const u16 *base;
			{ int pl = ppush(NR_P_LEVEL); base = ntex_level(tx, 0, 0); pswitch(pl); }
			for (y = 0; y < TH; y++) {
				int sy = (int)floor(t0 * tx->h + (y + 0.5) * ft / TH) & (tx->h - 1);
				for (x = 0; x < TW; x++) {
					int sx = (int)floor(s0 * tx->w + (x + 0.5) * fs / TW) & (tx->w - 1);
					tiny[y * TW + x] = base[sy * tx->w + sx];
				}
			}
			ref.p = tiny; ref.pitch = TW; ref.w = TW; ref.h = TH; ref.copy = 1;
		} else {
			li = pick_level(ns, ls * O->density, tx->lw - 2);
			lj = pick_level(nt, lt * O->density, tx->lh - 2);
			tex_ref(tx, s0, s1, t0, t1, li, lj, &ref);
		}
		flat = near_bilinear(p[3], p[0], p[6], O->flat_px) && near_bilinear(p[5], p[2], p[8], O->flat_px) &&
			near_bilinear(p[1], p[0], p[2], O->flat_px) && near_bilinear(p[7], p[6], p[8], O->flat_px);
		if (flat) {	/* centre against the corners' average */
			float m[2];
			m[0] = (p[0][0] + p[2][0] + p[6][0] + p[8][0]) * 0.25f; m[1] = (p[0][1] + p[2][1] + p[6][1] + p[8][1]) * 0.25f;
			flat = near_bilinear(p[4], m, m, O->flat_px);
		}
		if (flat) {
			q[0][0] = p[0][0]; q[0][1] = p[0][1];	/* TL */
			q[1][0] = p[2][0]; q[1][1] = p[2][1];	/* BL */
			q[2][0] = p[6][0]; q[2][1] = p[6][1];	/* TR */
			q[3][0] = p[8][0]; q[3][1] = p[8][1];	/* BR */
			grow_points(q, 4, O->grow);
			nvd_patch(&ref, (const float (*)[2])q, 4, tx->alpha);
		} else {
			grow_points(p, 9, O->grow);
			nvd_patch(&ref, (const float (*)[2])p, 9, tx->alpha);
		}
		pswitch(pp);
	}
}

static void emit_world(const vec3 *gw, ntex *tx, int face)
{
	vec3 g[9];
	int k;
	for (k = 0; k < 9; k++) g[k] = sw_to_view(&cam, gw[k]);
	emit(g, tx, 0, 1, 0, 1, 0, face);
}

/* ======================= mine ======================= */
typedef struct {
	vec3 g[9];	/* world grid */
	ntex *tex;	/* lit texels */
	ubyte *idx;	/* unlit palette indices, same size */
	int face, alpha, nolight, dead;
	int vn[4], key[4];	/* corner vertices, this frame's corner light (quarter fade rows) */
	unsigned cur, *lkey;	/* key[] packed; per level: the key it was lit with */
	double sl[4];	/* static corner light */
} nside;
static nside *Sides;
static int nsides;
static int *adj, *nadj;	/* vertex adjacency, up to ADJ per vertex */
#define ADJ 24

static void add_adj(int a, int b)
{
	int k;
	for (k = 0; k < nadj[a]; k++) if (adj[a * ADJ + k] == b) return;
	if (nadj[a] < ADJ) adj[a * ADJ + nadj[a]++] = b;
}

/* Midpoint of edge A-B on a smooth curve: where the edge continues straight on (within curve_deg)
   through a neighbouring edge at either end, the curve leaves A / B along the direction through the
   neighbours (Catmull-Rom style tangents scaled by |AB|); else the end is free (parabola), and with
   both ends free the edge is straight. Symmetric in A and B, so both sides of an edge agree. */
static vec3 edge_mid(int A, int B)
{
	vec3 a = Mine.vertices[A], b = Mine.vertices[B], ab = vsub(b, a), ta, tb, m;
	double len = vmag(ab), cmin = cos(O->curve_deg * 3.14159265358979 / 180.0), best;
	int k, haveA = 0, haveB = 0;
	if (!O->curves || len < 1e-6) return vscale(vadd(a, b), 0.5);
	ab = vscale(ab, 1.0 / len);
	best = cmin;
	for (k = 0; k < nadj[A]; k++) {	/* Z - A - B */
		int z = adj[A * ADJ + k];
		vec3 dz;
		double cs;
		if (z == B) continue;
		dz = vsub(a, Mine.vertices[z]);
		if (vmag(dz) < 1e-6) continue;
		cs = vdot(vnorm(dz), ab);
		if (cs >= best) { best = cs; ta = vnorm(vsub(b, Mine.vertices[z])); haveA = 1; }
	}
	best = cmin;
	for (k = 0; k < nadj[B]; k++) {	/* A - B - C */
		int cc = adj[B * ADJ + k];
		vec3 dc;
		double cs;
		if (cc == A) continue;
		dc = vsub(Mine.vertices[cc], b);
		if (vmag(dc) < 1e-6) continue;
		cs = vdot(vnorm(dc), ab);
		if (cs >= best) { best = cs; tb = vnorm(vsub(Mine.vertices[cc], a)); haveB = 1; }
	}
	if (!haveA && !haveB) return vscale(vadd(a, b), 0.5);
	if (haveA) ta = vscale(ta, len);
	if (haveB) tb = vscale(tb, len);
	if (!haveA) ta = vsub(vscale(vsub(b, a), 2.0), tb);	/* parabola: tA + tB = 2 (B - A) */
	if (!haveB) tb = vsub(vscale(vsub(b, a), 2.0), ta);
	m = vscale(vadd(a, b), 0.5);
	return vadd(m, vscale(vsub(ta, tb), 0.125));	/* Hermite at 1/2 */
}

static void build_side_grids(void)
{
	int sg, s, k;
	nsides = Mine.num_segments * 6;
	Sides = (nside *)qp_alloc(nsides * sizeof(nside));
	memset(Sides, 0, nsides * sizeof(nside));
	adj = (int *)qp_alloc(Mine.num_vertices * ADJ * sizeof(int));
	nadj = (int *)qp_alloc(Mine.num_vertices * sizeof(int));
	memset(nadj, 0, Mine.num_vertices * sizeof(int));
	for (sg = 0; sg < Mine.num_segments; sg++)
		for (s = 0; s < 6; s++)
			for (k = 0; k < 4; k++) {
				int a = Mine.segments[sg].verts[Side_to_verts[s][k]], b = Mine.segments[sg].verts[Side_to_verts[s][(k + 1) & 3]];
				if (a == b) continue;
				add_adj(a, b); add_adj(b, a);
			}
	for (sg = 0; sg < Mine.num_segments; sg++)
		for (s = 0; s < 6; s++) {
			nside *ns = &Sides[sg * 6 + s];
			int v[4];
			vec3 *g = ns->g;
			for (k = 0; k < 4; k++) v[k] = Mine.segments[sg].verts[Side_to_verts[s][k]];
			/* corner k: 0 (s0,t0) 1 (s1,t0) 2 (s1,t1) 3 (s0,t1); grid index col * 3 + row */
			g[0] = Mine.vertices[v[0]]; g[6] = Mine.vertices[v[1]]; g[8] = Mine.vertices[v[2]]; g[2] = Mine.vertices[v[3]];
			g[3] = edge_mid(v[0], v[1]); g[5] = edge_mid(v[3], v[2]);
			g[1] = edge_mid(v[0], v[3]); g[7] = edge_mid(v[1], v[2]);
			g[4] = vsub(vscale(vadd(vadd(g[3], g[5]), vadd(g[1], g[7])), 0.5), vscale(vadd(vadd(g[0], g[6]), vadd(g[8], g[2])), 0.25));
			{	/* the grid's winding against the side's normal (into the segment = toward a viewer who sees it) */
				vec3 n = vcross(vsub(g[1], g[0]), vsub(g[3], g[1]));
				ns->face = vdot(n, side_normal(sg, s)) > 0 ? 1 : -1;
			}
		}
}

static double uvdist(const quvl *a, const quvl *b, int tw, int th)
{
	double du = (b->u - a->u) * tw, dv = (b->v - a->v) * th;
	return sqrt(du * du + dv * dv);
}

static const u16 *side_level(void *user, int i, int j);

/* Once per side: the source texels it shows, resampled to a power-of-two image of palette indices
   at the source's texel density (255 = see-through, cutouts only), and its corners' vertices and
   static light. Lighting it is then one fade-table lookup per texel (side_level). */
static int prepare_side(nside *ns, int seg, int s)
{
	const qside *sd = &Mine.segments[seg].sides[s];
	qbitmap tmp;
	const qbitmap *bm = side_bitmap(sd->tmap_num, sd->tmap_num2, &tmp);
	const quvl *q = sd->uvls;
	int W, H, x, y, k;
	double l1, l2;
	if (!bm) return 0;
	ns->alpha = (bm->flags & BM_FLAG_TRANSPARENT) != 0;
	ns->nolight = (bm->flags & BM_FLAG_NO_LIGHTING) != 0;
	l1 = uvdist(&q[0], &q[1], bm->w, bm->h); l2 = uvdist(&q[3], &q[2], bm->w, bm->h);
	W = pow2_at_least(l1 > l2 ? l1 : l2, 4, 256);
	l1 = uvdist(&q[0], &q[3], bm->w, bm->h); l2 = uvdist(&q[1], &q[2], bm->w, bm->h);
	H = pow2_at_least(l1 > l2 ? l1 : l2, 4, 256);
	ns->idx = (ubyte *)qp_alloc(W * H);
	Ntex_bytes += (double)W * H;
	if (!(bm->w & (bm->w - 1)) && !(bm->h & (bm->h - 1))) {	/* power-of-two source (all mine textures): 16.16 stepping */
		int mw = bm->w - 1, mh = bm->h - 1;
		for (y = 0; y < H; y++) {
			double tt = (y + 0.5) / H, h0 = 0.5 / W;
			double ul = (1 - tt) * q[0].u + tt * q[3].u, ur = (1 - tt) * q[1].u + tt * q[2].u;
			double vl = (1 - tt) * q[0].v + tt * q[3].v, vr = (1 - tt) * q[1].v + tt * q[2].v;
			int U = (int)floor((ul + (ur - ul) * h0) * bm->w * 65536.0), V = (int)floor((vl + (vr - vl) * h0) * bm->h * 65536.0);
			int dU = (int)floor((ur - ul) * bm->w * 65536.0 / W), dV = (int)floor((vr - vl) * bm->h * 65536.0 / W);
			ubyte *d = ns->idx + y * W;
			for (x = 0; x < W; x++, U += dU, V += dV) *d++ = bm->data[((V >> 16) & mh) * bm->w + ((U >> 16) & mw)];
		}
	} else for (y = 0; y < H; y++) {
		double tt = (y + 0.5) / H;
		for (x = 0; x < W; x++) {
			double ss = (x + 0.5) / W, w0 = (1 - ss) * (1 - tt), w1 = ss * (1 - tt), w2 = ss * tt, w3 = (1 - ss) * tt;
			double u = w0 * q[0].u + w1 * q[1].u + w2 * q[2].u + w3 * q[3].u;
			double v = w0 * q[0].v + w1 * q[1].v + w2 * q[2].v + w3 * q[3].v;
			int tu = (int)floor(u * bm->w), tv = (int)floor(v * bm->h);
			tu %= bm->w; if (tu < 0) tu += bm->w;
			tv %= bm->h; if (tv < 0) tv += bm->h;
			ns->idx[y * W + x] = bm->data[tv * bm->w + tu];
		}
	}
	ns->tex = ntex_new_lazy(W, H, ns->alpha);	/* lit levels only if something asks for them */
	ns->tex->level = side_level; ns->tex->user = ns;
	ns->tex->idx = ns->idx; ns->tex->idx_w = W; ns->tex->lkey = ns->key; ns->tex->nolight = ns->nolight;
	ns->lkey = (unsigned *)qp_alloc(NTEX_MAXL * NTEX_MAXL * sizeof(unsigned));
	for (k = 0; k < 4; k++) {
		ns->vn[k] = Mine.segments[seg].verts[Side_to_verts[s][k]];
		ns->sl[k] = q[k].l;
	}
	return 1;
}

/* Light one level of a side, point-sampled from its palette-index image (Descent's own renderer
   never filters either): corner light in quarter fade rows (key, 0..127) interpolated bilinearly
   across the side like the original's per-vertex light, floored to a fade row per texel. Only the
   level a patch streams is lit, and only when the side's light has changed since. Integer only. */
static const u16 *side_level(void *user, int i, int j)
{
	nside *ns = (nside *)user;
	ntex *t = ns->tex;
	int W = t->w >> i, H = t->h >> j, x, y, sx = 1 << i, sy = 1 << j, srcw = t->w;
	u16 *d, am = (u16)(ns->alpha ? 0x8000 : 0);
	int pp;
	double t0;
	if (t->rip[i][j] && ns->lkey[i * NTEX_MAXL + j] == ns->cur) return t->rip[i][j];
	pp = ppush(NR_P_RELIGHT);
	t0 = now_ms();
	if (!t->rip[i][j]) { t->rip[i][j] = (u16 *)qp_alloc((size_t)W * H * sizeof(u16)); Ntex_bytes += (double)W * H * 2; }
	d = t->rip[i][j];
	for (y = 0; y < H; y++) {
		const ubyte *ix = ns->idx + (y * sy + (sy >> 1)) * srcw + (sx >> 1);
		int ty = ((2 * y + 1) << 15) / H;	/* (y + 0.5) / H in 0.16 */
		int left = ns->key[0] * 16384 + (ns->key[3] - ns->key[0]) * (ty >> 2);	/* fade rows in 16.16 */
		int right = ns->key[1] * 16384 + (ns->key[2] - ns->key[1]) * (ty >> 2);
		int step = (right - left) / W, l = left + step / 2;
		if (ns->nolight)
			for (x = 0; x < W; x++, ix += sx) *d++ = (u16)((ns->alpha && *ix == 255) ? 0 : (Raw555[*ix] | am));
		else if (!ns->alpha)
			for (x = 0; x < W; x++, ix += sx, l += step) *d++ = Fade555[l >> 16][*ix];	/* keys 0..127: rows 0..31 */
		else
			for (x = 0; x < W; x++, ix += sx, l += step) *d++ = (u16)(*ix == 255 ? 0 : (Fade555[l >> 16][*ix] | am));
	}
	ns->lkey[i * NTEX_MAXL + j] = ns->cur;
	Nrs.bakes++; Nrs.bake_ms += now_ms() - t0;
	pswitch(pp);
	return t->rip[i][j];
}

static void draw_side_x(int seg, int s)
{
	nside *ns = &Sides[seg * 6 + s];
	vec3 n = side_normal(seg, s);
	int k;
	if (vdot(vsub(cam.pos, ns->g[0]), n) <= 0) return;	/* back face (planar test, like the original) */
	if (ns->dead) return;
	if (!ns->tex) {	/* not prepared at load (the dry run missed it): counted as a bake */
		double t0 = now_ms();
		if (!prepare_side(ns, seg, s)) { ns->dead = 1; return; }
		Nrs.bakes++; Nrs.bake_ms += now_ms() - t0;
		qp_log("nr: side %d/%d prepared on first sight\n", seg, s);
	}
	for (k = 0; k < 4; k++) {	/* MAX_LIGHT 1.0 */
		double l = ns->nolight ? 1.0 : ns->sl[k] + render_vertex_light(ns->vn[k]);	/* level light + the original's object lights */
		ns->key[k] = l >= 1.0 ? 127 : l <= 0 ? 0 : (int)(l * 128.0);
	}
	ns->cur = (unsigned)ns->key[0] | ((unsigned)ns->key[1] << 7) | ((unsigned)ns->key[2] << 14) | ((unsigned)ns->key[3] << 21);
	Nrs.sides++;
	emit_world(ns->g, ns->tex, ns->face);
}
static void draw_side(int seg, int s)
{
	int pp = ppush(NR_P_SIDE);
	draw_side_x(seg, s);
	pswitch(pp);
}

static void draw_object(const qobj *o, double light);
static const qobj *Skip_obj;	/* the ship the camera rides (not drawn; shown only in lookback) */

typedef struct { double d; int i; } ord_t;
static int cmp_far(const void *a, const void *b)
{
	double x = ((const ord_t *)a)->d, y = ((const ord_t *)b)->d;
	return x < y ? 1 : x > y ? -1 : 0;
}

static void draw_mine(int start, int max)
{
	const int *list;
	int pp = ppush(NR_P_LIST), n = render_list(&cam, start, max, &list), i, s, k;
	pswitch(NR_P_LIGHT);
	render_list_light();
	pswitch(pp);
	for (i = n - 1; i >= 0; i--) {	/* back to front */
		int seg = list[i], m = 0;
		ord_t ord[MAX_OBJECTS];
		for (s = 0; s < 6; s++)
			if (render_side_drawn(seg, s)) draw_side(seg, s);
		for (k = 0; k < MAX_OBJECTS; k++)
			if (Objects[k].type != OBJ_NONE && Objects[k].type != OBJ_CAMERA && Objects[k].segnum == seg) {
				ord[m].d = vmag(vsub(Objects[k].pos, cam.pos)); ord[m].i = k; m++;
			}
		qsort(ord, m, sizeof(ord_t), cmp_far);
		for (k = 0; k < m; k++) {
			const qobj *ob = &Objects[ord[k].i];
			double l = Mine.segments[seg].static_light;
			{	/* compute_object_light, roughly: plus the segment's dynamic light */
				int v;
				double sum = 0;
				for (v = 0; v < 8; v++) sum += render_vertex_light(Mine.segments[seg].verts[v]);
				l += sum / 8;
			}
			if (ob == Skip_obj || (ob->type == OBJ_PLAYER && vmag(vsub(ob->pos, cam.pos)) < 1.0)) continue;	/* the viewer's own ship */
			draw_object(ob, l > 1 ? 1 : l);
		}
	}
}

/* ======================= models ======================= */
/* A model face piece: its source texels as palette indices (made once), lit per level on demand
   with the face's current light row. Descent lights model faces by how squarely they face the
   viewer, so rows change as the camera moves: only the level being streamed is relit. */
typedef struct {
	int key, piece, w, h, alpha, nolight, row;
	int lkey[4];	/* row as corner keys (quarter rows) for lighting while streaming */
	ubyte *idx;
	ntex *t;
	unsigned char lrow[NTEX_MAXL * NTEX_MAXL];	/* row each level was lit with, 255 = never */
} mface;
#define MFACES 4096
static mface mfaces[MFACES];
typedef struct { double light; } mctx_n;

static const u16 *mface_level(void *user, int i, int j)
{
	mface *mf = (mface *)user;
	ntex *t = mf->t;
	int W = t->w >> i, H = t->h >> j, x, y, sx = 1 << i, sy = 1 << j, pp;
	u16 *d, am = (u16)(mf->alpha ? 0x8000 : 0);
	const u16 *fade = mf->nolight ? Raw555 : Fade555[mf->row];
	double t0;
	if (t->rip[i][j] && mf->lrow[i * NTEX_MAXL + j] == mf->row) return t->rip[i][j];
	pp = ppush(NR_P_RELIGHT);
	t0 = now_ms();
	if (!t->rip[i][j]) { t->rip[i][j] = (u16 *)qp_alloc((size_t)W * H * sizeof(u16)); Ntex_bytes += (double)W * H * 2; }
	d = t->rip[i][j];
	for (y = 0; y < H; y++) {
		const ubyte *ix = mf->idx + (y * sy + (sy >> 1)) * t->w + (sx >> 1);
		if (mf->alpha)
			for (x = 0; x < W; x++, ix += sx) *d++ = (u16)(*ix == 255 ? 0 : (fade[*ix] | am));
		else
			for (x = 0; x < W; x++, ix += sx) *d++ = fade[*ix];
	}
	mf->lrow[i * NTEX_MAXL + j] = (unsigned char)mf->row;
	Nrs.bakes++; Nrs.bake_ms += now_ms() - t0;
	pswitch(pp);
	return t->rip[i][j];
}

/* the piece's texels (uv bilinear over its corners, point-sampled from the bitmap), once */
static void bake_piece(mface *mf, const sw_vert *a, const sw_vert *b, const sw_vert *c, const sw_vert *d, const qbitmap *bm, int W, int H)
{
	int x, y;
	if (!mf->idx || mf->w * mf->h < W * H) { if (mf->idx) Ntex_bytes -= (double)mf->w * mf->h; free(mf->idx); mf->idx = (ubyte *)qp_alloc(W * H); Ntex_bytes += (double)W * H; }
	mf->alpha = (bm->flags & BM_FLAG_TRANSPARENT) != 0;
	mf->nolight = (bm->flags & BM_FLAG_NO_LIGHTING) != 0;
	for (y = 0; y < H; y++) {
		double tt = (y + 0.5) / H;
		for (x = 0; x < W; x++) {
			double ss = (x + 0.5) / W, w0 = (1 - ss) * (1 - tt), w1 = ss * (1 - tt), w2 = ss * tt, w3 = (1 - ss) * tt;
			double u = w0 * a->u + w1 * b->u + w2 * c->u + w3 * d->u, v = w0 * a->v + w1 * b->v + w2 * c->v + w3 * d->v;
			int tu = (int)floor(u * bm->w), tv = (int)floor(v * bm->h);
			tu %= bm->w; if (tu < 0) tu += bm->w;
			tv %= bm->h; if (tv < 0) tv += bm->h;
			mf->idx[y * W + x] = bm->data[tv * bm->w + tu];
		}
	}
	if (mf->t) ntex_free(mf->t);
	mf->t = ntex_new_lazy(W, H, mf->alpha);
	mf->t->level = mface_level; mf->t->user = mf;
	mf->t->idx = mf->idx; mf->t->idx_w = W; mf->t->lkey = mf->lkey; mf->t->nolight = mf->nolight;
	memset(mf->lrow, 255, sizeof(mf->lrow));
	mf->w = W; mf->h = H;
}

/* one quad (or triangle: d == c) of a model face, corners a (s0,t0) b (s1,t0) c (s1,t1) d (s0,t1) */
static mface *mface_get(const sw_vert *a, const sw_vert *b, const sw_vert *c, const sw_vert *d, const qbitmap *bm, int key, int piece)
{
	double us, ut;
	int W, H, k, slot;
	mface *mf;
	slot = (int)(((unsigned)key * 2654435761u + (unsigned)piece * 40503u) % MFACES);
	for (k = 0; k < 8; k++) {	/* linear probe; a miss takes a free slot, else the home slot */
		mf = &mfaces[(slot + k) % MFACES];
		if (mf->t && mf->key == key && mf->piece == piece) return mf;	/* size is fixed per piece */
	}
	{	/* miss: baked once per face piece at the source's texel density (max 64) */
		double t0 = now_ms();
		us = sqrt((b->u - a->u) * (b->u - a->u) * bm->w * bm->w + (b->v - a->v) * (b->v - a->v) * bm->h * bm->h);
		ut = sqrt((d->u - a->u) * (d->u - a->u) * bm->w * bm->w + (d->v - a->v) * (d->v - a->v) * bm->h * bm->h);
		W = pow2_at_least(us, 4, 64);
		H = pow2_at_least(ut, 4, 64);
		for (k = 0; k < 8 && mfaces[(slot + k) % MFACES].t; k++) ;
		mf = &mfaces[(slot + (k < 8 ? k : 0)) % MFACES];
		{ int pp = ppush(NR_P_MBAKE); bake_piece(mf, a, b, c, d, bm, W, H); pswitch(pp); }
		mf->key = key; mf->piece = piece;
		Nrs.bakes++; Nrs.bake_ms += now_ms() - t0;
	}
	return mf;
}

static void model_piece(const sw_vert *a, const sw_vert *b, const sw_vert *c, const sw_vert *d, const qbitmap *bm, int key, int piece)
{
	const sw_vert *cv[4];
	vec3 g[9];
	float p[4][2];
	double ls, lt;
	int W, H, row, k;
	mface *mf;
	cv[0] = a; cv[1] = b; cv[2] = c; cv[3] = d;
	for (k = 0; k < 4; k++) if (cv[k]->p.z <= NEAR_Z) return;
	for (k = 0; k < 4; k++) { p[k][0] = cv[k]->sx; p[k][1] = cv[k]->sy; }	/* projected once per point by the walk */
	if ((a->oc & b->oc & c->oc & d->oc) != 0) { Nrs.culled++; return; }
	{
		double l2;
		ls = dist2(p[0], p[1]); l2 = dist2(p[3], p[2]); if (l2 > ls) ls = l2;
		lt = dist2(p[0], p[3]); l2 = dist2(p[1], p[2]); if (l2 > lt) lt = l2;
	}
	mf = mface_get(a, b, c, d, bm, key, piece);
	row = (int)(a->l * 32.0);
	if (row < 0) row = 0; else if (row > 31) row = 31;
	W = mf->w; H = mf->h;
	mf->row = row;
	mf->lkey[0] = mf->lkey[1] = mf->lkey[2] = mf->lkey[3] = row * 4;
	Nrs.model_pieces++;
	{	/* depth nearly constant across the piece (all but big near faces): a BTex from the corners */
		double zmin = a->p.z, zmax = a->p.z;
		for (k = 1; k < 4; k++) { if (cv[k]->p.z < zmin) zmin = cv[k]->p.z; if (cv[k]->p.z > zmax) zmax = cv[k]->p.z; }
		if (zmax < zmin * 1.15 && !out_of_range((const float (*)[2])p, 4)) {
			float q[4][2];
			nvtexref ref = { 0 };
			int li = pick_level(W, ls * O->density, mf->t->lw - 2), lj = pick_level(H, lt * O->density, mf->t->lh - 2);
			tex_ref(mf->t, 0, 1, 0, 1, li, lj, &ref);
			q[0][0] = p[0][0]; q[0][1] = p[0][1];	/* TL = a (s0, t0) */
			q[1][0] = p[3][0]; q[1][1] = p[3][1];	/* BL = d (s0, t1) */
			q[2][0] = p[1][0]; q[2][1] = p[1][1];	/* TR = b (s1, t0) */
			q[3][0] = p[2][0]; q[3][1] = p[2][1];	/* BR = c (s1, t1) */
			grow_points(q, 4, O->grow);
			nvd_patch(&ref, (const float (*)[2])q, 4, mf->t->alpha);
			return;
		}
	}
	/* bilinear in 3D, projected at 9 points: perspective for big near faces, flat ones go as BTex */
	for (k = 0; k < 9; k++) {
		double s = (k / 3) * 0.5, t = (k % 3) * 0.5;
		g[k] = vadd(vadd(vscale(a->p, (1 - s) * (1 - t)), vscale(b->p, s * (1 - t))), vadd(vscale(c->p, s * t), vscale(d->p, (1 - s) * t)));
	}
	emit(g, mf->t, 0, 1, 0, 1, MAX_DEPTH, 0);	/* no splits: models are small and never cross the near plane here */
}

static void m_tmap(void *ctx, const sw_vert *v, int n, const qbitmap *bm, int key)
{
	int i, piece = 0, pp;
	(void)ctx;
	if (!bm || n < 3) return;
	pp = ppush(NR_P_MPIECE);
	if (n == 3) { model_piece(&v[0], &v[1], &v[2], &v[2], bm, key, 0); pswitch(pp); return; }
	for (i = 1; i + 2 < n; i += 2, piece++) model_piece(&v[0], &v[i], &v[i + 1], &v[i + 2], bm, key, piece);
	if (i + 1 < n) model_piece(&v[0], &v[i], &v[i + 1], &v[i + 1], bm, key, piece);
	pswitch(pp);
}

static void m_flat(void *ctx, const vec3 *p, int n, int colour)
{
	float s[32][2], t[3][2];
	int i;
	(void)ctx;
	if (n < 3 || n > 32) return;
	for (i = 0; i < n; i++) { if (p[i].z <= NEAR_Z) return; project(p[i], s[i]); }
	for (i = 1; i + 1 < n; i++) {
		t[0][0] = s[0][0]; t[0][1] = s[0][1];
		t[1][0] = s[i][0]; t[1][1] = s[i][1];
		t[2][0] = s[i + 1][0]; t[2][1] = s[i + 1][1];
		nvd_tri((const float (*)[2])t, Raw555[colour & 255]);
	}
}

static void m_prebake(void *ctx, const sw_vert *v, int n, const qbitmap *bm, int key)
{
	int i, piece = 0;
	(void)ctx;
	if (!bm || n < 3) return;
	if (n == 3) { mface_get(&v[0], &v[1], &v[2], &v[2], bm, key, 0); return; }
	for (i = 1; i + 2 < n; i += 2, piece++) mface_get(&v[0], &v[i], &v[i + 1], &v[i + 2], bm, key, piece);
	if (i + 1 < n) mface_get(&v[0], &v[i], &v[i + 1], &v[i + 1], bm, key, piece);
}
static void m_noflat(void *ctx, const vec3 *p, int n, int colour) { (void)ctx; (void)p; (void)n; (void)colour; }

/* every textured face of a model baked now (load time), not on first sight mid-sequence */
static void prebake_model(int model)
{
	model_emitter em;
	mat3 id;
	memset(&id, 0, sizeof(id));
	id.rvec.x = id.uvec.y = id.fvec.z = 1;
	em.flat = m_noflat; em.tmap = m_prebake; em.ctx = NULL; em.all = 1; em.proj = NULL;
	if (model >= 0) draw_polygon_model_ex(&cam, model, v3(0, 0, 10), &id, 1.0, &em);
}

/* a sphere wholly behind the near plane or outside a side of the view (with the window margin) */
static int sphere_outside(vec3 c, double r)
{
	const double m = 4.0;
	double kl = cam.cx - (cam.vx - m), kr = (cam.vx + cam.vw + m) - cam.cx, kt = cam.cy - (cam.vy - m), kb = (cam.vy + cam.vh + m) - cam.cy;
	if (c.z + r < NEAR_Z) return 1;
	if (c.x * cam.sx + kl * c.z < -r * sqrt(cam.sx * cam.sx + kl * kl)) return 1;
	if (-c.x * cam.sx + kr * c.z < -r * sqrt(cam.sx * cam.sx + kr * kr)) return 1;
	if (kt * c.z - c.y * cam.sy < -r * sqrt(cam.sy * cam.sy + kt * kt)) return 1;
	if (c.y * cam.sy + kb * c.z < -r * sqrt(cam.sy * cam.sy + kb * kb)) return 1;
	return 0;
}

static void m_proj(void *ctx, vec3 p, float *s, int *oc) { (void)ctx; project(p, s); *oc = outcode(p); }

static void draw_model_x(int model, vec3 pos, const mat3 *orient, double light)
{
	model_emitter em;
	mctx_n mc;
	if (model < 0 || model >= Pig.n_polymodels) return;
	if (sphere_outside(sw_to_view(&cam, pos), Pig.models[model].rad)) { Nrs.culled++; return; }
	mc.light = light;
	em.flat = m_flat; em.tmap = m_tmap; em.ctx = &mc; em.all = 0; em.proj = m_proj;
	draw_polygon_model_ex(&cam, model, pos, orient, light, &em);
}
static void draw_model(int model, vec3 pos, const mat3 *orient, double light)
{
	int pp = ppush(NR_P_MODEL);
	draw_model_x(model, pos, orient, light);
	pswitch(pp);
}

/* ======================= sprites ======================= */
static void draw_sprite_x(vec3 p, double w, double h, const qbitmap *bm)	/* view space, half sizes */
{
	ntex *t = ntex_of_bitmap(bm);
	vec3 g[9];
	int k;
	if (!t) return;
	for (k = 0; k < 9; k++) g[k] = v3(p.x + (k / 3 - 1) * w, p.y - (k % 3 - 1) * h, p.z);	/* col along x, row down */
	Nrs.sprites++;
	emit(g, t, 0, 1, 0, 1, MAX_DEPTH, 0);	/* a flat quad: BTex, split only if near or out of range */
}
static void draw_sprite(vec3 p, double w, double h, const qbitmap *bm)
{
	int pp = ppush(NR_P_SPRITE);
	draw_sprite_x(p, w, h, bm);
	pswitch(pp);
}

static double anim_time;
static void draw_object(const qobj *o, double light)
{
	const qvclip *vc;
	const qbitmap *bm;
	vec3 p;
	int f;
	if (o->type == OBJ_PLAYER || (o->type == OBJ_LEVEL && o->model >= 0)) { draw_model(o->model, o->pos, &o->orient, light); return; }
	if (o->vclip < 0 || o->vclip >= VCLIP_MAXNUM) return;
	vc = &Pig.vclips[o->vclip];
	if (vc->num_frames <= 0) return;
	if (o->type == OBJ_FIREBALL) {
		int nf = vc->num_frames;
		f = nf - (int)((nf - 1) * o->lifeleft / vc->play_time) - 1;
		if (f >= nf) f = nf - 1;
		if (f < 0) return;
	} else if (o->type == OBJ_LEVEL)
		f = vc->frame_time > 0 ? (int)(anim_time / vc->frame_time) % vc->num_frames : 0;
	else return;
	bm = pig_bitmap(vc->frames[f]);
	if (!bm) return;
	p = sw_to_view(&cam, o->pos);
	if (bm->w > bm->h) draw_sprite(p, o->size, o->size * bm->h / bm->w, bm);
	else draw_sprite(p, o->size * bm->w / bm->h, o->size, bm);
}

/* ======================= terrain ======================= */
#define GRID_SCALE 40.0
typedef struct { vec3 g[9]; vec3 centre; ntex *tex; int i0, j0, exit_cell; } tpatch;
static tpatch *TP;
static int ntp;

static int starts(int ncells, int align, int *out)
{
	int n = 0, x;
	if (ncells < 2) { out[0] = 0; return 1; }
	for (x = align & 1; x + 2 <= ncells; x += 2) out[n++] = x;
	if (n == 0 || out[0] > 0) { memmove(out + 1, out, n * sizeof(int)); out[0] = 0; n++; }	/* edge overlap */
	if (out[n - 1] + 2 < ncells) out[n++] = ncells - 2;
	return n;
}

static double LV(const qscene *sc, int i, int j)
{
	if (i < 0) i = 0; if (i > sc->grid_h - 1) i = sc->grid_h - 1;
	if (j < 0) j = 0; if (j > sc->grid_w - 1) j = sc->grid_w - 1;
	return sc->light[i * sc->grid_w + j];
}

static void build_terrain(qscene *sc)
{
	int si[512], sj[512], ni, nj, a, b, x, y, c, r;
	const qbitmap *tb = &sc->terrain_bm;
	int W = pow2_at_least(2.0 * tb->w / 4.0, 4, 256), H = pow2_at_least(2.0 * tb->h / 4.0, 4, 256);
	if (sc->grid_h - 1 > 1000 || sc->grid_w - 1 > 1000) return;
	ni = starts(sc->grid_h - 1, sc->exit_bmy, si);
	nj = starts(sc->grid_w - 1, sc->exit_bmx, sj);
	TP = (tpatch *)qp_alloc(ni * nj * sizeof(tpatch));
	ntp = 0;
	for (a = 0; a < ni; a++)
		for (b = 0; b < nj; b++) {
			tpatch *tp = &TP[ntp++];
			int i0 = si[a], j0 = sj[b];
			tp->i0 = i0; tp->j0 = j0;
			for (c = 0; c < 3; c++)
				for (r = 0; r < 3; r++) tp->g[c * 3 + r] = terrain_point(sc, i0 + c, j0 + r);
			tp->centre = tp->g[4];
			/* the exit vertex (exit_bmy, exit_bmx) is a patch corner: these four patches hold its four cells */
			tp->exit_cell = (i0 == sc->exit_bmy || i0 + 2 == sc->exit_bmy) && (j0 == sc->exit_bmx || j0 + 2 == sc->exit_bmx);
			tp->tex = ntex_new(W, H, 0);
			for (y = 0; y < H; y++)
				for (x = 0; x < W; x++) {
					double fi = i0 + 2.0 * (x + 0.5) / W, fj = j0 + 2.0 * (y + 0.5) / H;	/* s along i (texture x), t along j */
					int ci = (int)floor(fi), cj = (int)floor(fj), tu, tv, row;
					double fx = fi - ci, fy = fj - cj, l;
					l = (1 - fx) * (1 - fy) * LV(sc, ci, cj) + fx * (1 - fy) * LV(sc, ci + 1, cj) + fx * fy * LV(sc, ci + 1, cj + 1) + (1 - fx) * fy * LV(sc, ci, cj + 1);
					tu = (int)floor(fi / 4.0 * tb->w) % tb->w; if (tu < 0) tu += tb->w;
					tv = (int)floor(fj / 4.0 * tb->h) % tb->h; if (tv < 0) tv += tb->h;
					row = (int)(l * 32.0);
					if (row < 0) row = 0; else if (row > 31) row = 31;
					tp->tex->rip[0][0][y * W + x] = Fade555[row][tb->data[tv * tb->w + tu]];
				}
		}
	qp_log("nr: terrain %dx%d vertices -> %d patches (%dx%d texels each)\n", sc->grid_w, sc->grid_h, ntp, W, H);
}

static int terrain_backfacing(const tpatch *tp)
{
	int c, r;
	for (c = 0; c < 2; c++)
		for (r = 0; r < 2; r++) {
			vec3 p0 = tp->g[c * 3 + r], p1 = tp->g[c * 3 + r + 1], p3 = tp->g[(c + 1) * 3 + r];
			if (vdot(vsub(cam.pos, p0), vnormal(p0, p1, p3)) > 0) return 0;
		}
	return 1;
}

static void mine_through_exit(qscene *sc);

static void draw_terrain_x(qscene *sc, int with_mine)
{
	ord_t *ord = (ord_t *)malloc(ntp * sizeof(ord_t));
	int k, exit_left = 0;
	if (!ord) return;
	for (k = 0; k < ntp; k++) { ord[k].d = vmag(vsub(TP[k].centre, cam.pos)); ord[k].i = k; if (TP[k].exit_cell) exit_left++; }
	qsort(ord, ntp, sizeof(ord_t), cmp_far);
	for (k = 0; k < ntp; k++) {
		tpatch *tp = &TP[ord[k].i];
		if (!(O->cull_terrain && terrain_backfacing(tp))) { Nrs.terrain_patches++; emit_world(tp->g, tp->tex, O->cull_terrain ? 1 : 0); }
		if (tp->exit_cell && --exit_left == 0 && with_mine) mine_through_exit(sc);	/* TERRAIN.C draw_cell: the tunnel, then nearer ground over it */
	}
	free(ord);
}
static void draw_terrain(qscene *sc, int with_mine)
{
	int pp = ppush(NR_P_TERRAIN);
	draw_terrain_x(sc, with_mine);
	pswitch(pp);
}

/* RENDER.C clips everything past a portal to the portal's screen rectangle: the mine seen from
   outside is seen only through the exit opening */
static void mine_through_exit(qscene *sc)
{
	int k, ox = cam.vx, oy = cam.vy, ow = cam.vw, oh = cam.vh, x0, y0, x1, y1;
	double l = 1e30, r = -1e30, t = 1e30, b = -1e30;
	const qsegment *sg = &Mine.segments[sc->exit_seg];
	vec3 p0 = Mine.vertices[sg->verts[Side_to_verts[sc->exit_side][0]]];
	if (vdot(vsub(cam.pos, p0), vsub(sc->mine_side_exit_point, sc->mine_exit_point)) <= 0) {
		if (find_point_seg(cam.pos, sc->exit_seg) >= 0) draw_mine(sc->exit_seg, QP_EXT_MINE_SEGS);
		return;
	}
	for (k = 0; k < 4; k++) {
		vec3 v = sw_to_view(&cam, Mine.vertices[sg->verts[Side_to_verts[sc->exit_side][k]]]);
		double x, y;
		if (v.z <= NEAR_Z) { l = ox; r = ox + ow; t = oy; b = oy + oh; break; }
		x = cam.cx + v.x * cam.sx / v.z; y = cam.cy - v.y * cam.sy / v.z;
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
	sw_set_window(&cam, x0, y0, x1 - x0, y1 - y0);
	nvd_clip(x0, y0, x1, y1);
	draw_mine(sc->exit_seg, QP_EXT_MINE_SEGS);
	sw_set_window(&cam, ox, oy, ow, oh);
	nvd_clip(ox, oy, ox + ow, oy + oh);
}

/* ======================= sky ======================= */
static u16 star_col[MAX_STARS];
static vec3 star_dir[MAX_STARS];	/* world directions (fixed: computed at init) */

static void draw_stars_x(const qscene *sc)
{
	int i, sz = nvd_width() / 320;
	if (sz < 1) sz = 1;
	for (i = 0; i < MAX_STARS; i++) {
		vec3 d = vrotate(star_dir[i], &cam.orient);
		float p[2];
		int x, y;
		if (d.z <= 0) continue;
		p[0] = (float)(cam.cx + d.x * cam.sx / d.z); p[1] = (float)(cam.cy - d.y * cam.sy / d.z);
		x = (int)floor(p[0]); y = (int)floor(p[1]);
		if (x < cam.vx || y < cam.vy || x >= cam.vx + cam.vw || y >= cam.vy + cam.vh) continue;
		Nrs.stars++;
		nvd_rect(x, y, x + sz, y + sz, star_col[i]);
	}
}
static void draw_stars(const qscene *sc)
{
	int pp = ppush(NR_P_SKY);
	draw_stars_x(sc);
	pswitch(pp);
}

/* g3_draw_rod_tmap: a quad from bot to top, perpendicular to the view ray (the planet) */
static void draw_rod_x(const qbitmap *bm, vec3 bot, double bw, vec3 top, double tw)
{
	double ry = cam.sy / cam.sx;
	vec3 delta = vsub(top, bot), n, ofs, v[4];
	ntex *t = ntex_of_bitmap(bm);
	if (!t) return;
	delta.y /= ry;
	n = vnorm(vcross(vnorm(delta), vnorm(bot)));
	n.y *= ry;
	ofs = vscale(n, tw); ofs.z = 0;
	v[0] = vadd(top, ofs); v[1] = vsub(top, ofs);
	ofs = vscale(n, bw); ofs.z = 0;
	v[2] = vsub(bot, ofs); v[3] = vadd(bot, ofs);
	{	/* corners TL v0, TR v1, BR v2, BL v3: a flat 3x3 grid through emit */
		vec3 g[9];
		int k;
		for (k = 0; k < 9; k++) {
			double sx = (k / 3) * 0.5, ty = (k % 3) * 0.5;
			g[k] = vadd(vadd(vscale(v[0], (1 - sx) * (1 - ty)), vscale(v[1], sx * (1 - ty))), vadd(vscale(v[2], sx * ty), vscale(v[3], (1 - sx) * ty)));
		}
		Nrs.sprites++;
		emit(g, t, 0, 1, 0, 1, MAX_DEPTH, 0);
	}
}
static void draw_rod(const qbitmap *bm, vec3 bot, double bw, vec3 top, double tw)
{
	int pp = ppush(NR_P_SKY);
	draw_rod_x(bm, bot, bw, top, tw);
	pswitch(pp);
}

/* ======================= cockpit ======================= */
typedef struct { int x0, y0, x1, y1, over_hole; ntex *t; } ctile;
static ctile ct[128];
static int nct, hole[4], have_cockpit;

static void build_cockpit(void)
{
	const qbitmap *bm;
	int W = nvd_width(), H = nvd_height(), x, y, hx0, hy0, hx1 = -1, hy1 = -1;
	if (Pig.num_cockpits <= 0 || !(bm = pig_bitmap(Pig.cockpit_bitmaps[0]))) return;
	hx0 = bm->w; hy0 = bm->h;
	for (y = 0; y < bm->h; y++)
		for (x = 0; x < bm->w; x++)
			if (bm->data[y * bm->w + x] == 255) {
				if (x < hx0) hx0 = x;
				if (x > hx1) hx1 = x;
				if (y < hy0) hy0 = y;
				if (y > hy1) hy1 = y;
			}
	if (hx1 < 0) return;
	/* the 3D window: the hole's bounding box, as endseq_render / GAME.C init_cockpit */
	hole[0] = hx0 * W / bm->w; hole[1] = hy0 * H / bm->h;
	hole[2] = hole[0] + (hx1 - hx0 + 1) * W / bm->w; hole[3] = hole[1] + (hy1 - hy0 + 1) * H / bm->h;
	for (y = 0; y < bm->h; ) {
		int th = 32;
		while (th > 4 && y + th > bm->h) th >>= 1;
		if (y + th > bm->h) break;
		for (x = 0; x + 32 <= bm->w && nct < 128; x += 32) {
			int xx, yy, opaque = 0, clear = 0;
			ctile *c = &ct[nct];
			for (yy = 0; yy < th; yy++)
				for (xx = 0; xx < 32; xx++) { if (bm->data[(y + yy) * bm->w + x + xx] == 255) clear++; else opaque++; }
			if (!opaque) continue;
			c->t = ntex_new(32, th, clear > 0);
			for (yy = 0; yy < th; yy++)
				for (xx = 0; xx < 32; xx++) {
					int col = bm->data[(y + yy) * bm->w + x + xx];
					c->t->rip[0][0][yy * 32 + xx] = col == 255 ? 0 : (u16)(Raw555[col] | (clear ? 0x8000 : 0));
				}
			c->x0 = x * W / bm->w; c->y0 = y * H / bm->h; c->x1 = (x + 32) * W / bm->w; c->y1 = (y + th) * H / bm->h;
			c->over_hole = c->x1 > hole[0] - 2 && c->x0 < hole[2] + 2 && c->y1 > hole[1] - 2 && c->y0 < hole[3] + 2;
			nct++;
		}
		y += th;
	}
	have_cockpit = 1;
	for (x = 0, y = 0; y < nct; y++) x += ct[y].over_hole;
	qp_log("nr: cockpit %dx%d -> %d tiles drawn (%d over the 3D window), hole %d,%d-%d,%d\n", bm->w, bm->h, nct,
		x, hole[0], hole[1], hole[2], hole[3]);
}

static void draw_cockpit_x(int all)
{
	int i;
	for (i = 0; i < nct; i++) {
		ctile *c = &ct[i];
		nvtexref ref = { 0 };
		float q[4][2];
		if (!all && !c->over_hole) continue;
		ref.p = c->t->rip[0][0]; ref.pitch = c->t->w; ref.w = c->t->w; ref.h = c->t->h;
		q[0][0] = (float)c->x0; q[0][1] = (float)c->y0;	/* TL */
		q[1][0] = (float)c->x0; q[1][1] = (float)c->y1;	/* BL */
		q[2][0] = (float)c->x1; q[2][1] = (float)c->y0;	/* TR */
		q[3][0] = (float)c->x1; q[3][1] = (float)c->y1;	/* BR */
		nvd_patch(&ref, (const float (*)[2])q, 4, c->t->alpha);
	}
}
static void draw_cockpit(int all)
{
	int pp = ppush(NR_P_COCKPIT);
	draw_cockpit_x(all);
	pswitch(pp);
}

/* ======================= frame ======================= */
static void set_camera(vec3 eye, const mat3 *view, int x, int y, int w, int h);

/* After endseq_start: play the whole sequence once without drawing, recording every segment a render
   list reaches (full window: a superset of the cockpit / letterbox / exit-opening windows), prepare
   only those segments' walls, then restart the sequence (endseq_start clears all state and reseeds,
   so the real run is identical). Keeps memory to what is shown: Wub has 32 MB. Walls the dry run
   missed would still be prepared on first sight. */
void nr_prepare_sequence(qscene *sc, const qendseq_opts *eo, double dt)
{
	double t0 = now_ms(), b0 = Ntex_bytes;
	unsigned char *seen = (unsigned char *)qp_alloc(Mine.num_segments);
	int frames = 0, segs = 0, n = 0, sg, sd, k;
	for (;;) {
		qendview ev;
		const int *list;
		int start, max = 0, cnt;
		endseq_view(&ev, eo);
		set_camera(ev.eye, &ev.view, 0, 0, nvd_width(), nvd_height());
		start = find_point_seg(ev.eye, ev.viewer_seg >= 0 ? ev.viewer_seg : sc->exit_seg);
		if (ev.state >= EL_OUTSIDE) {	/* in the tunnel still, or the mine through the exit */
			if (start < 0) start = sc->exit_seg;
			max = QP_EXT_MINE_SEGS;
		}
		if (start >= 0) {
			cnt = render_list(&cam, start, max, &list);
			for (k = 0; k < cnt; k++) seen[list[k]] = 1;
		}
		frames++;
		if (!endseq_frame(sc, dt) || frames > 60 * 60 * 5) break;
	}
	for (sg = 0; sg < Mine.num_segments; sg++) {
		if (!seen[sg]) continue;
		segs++;
		for (sd = 0; sd < 6; sd++)
			if (render_side_drawn(sg, sd)) {
				nside *ns = &Sides[sg * 6 + sd];
				if (!ns->tex && !ns->dead) { if (prepare_side(ns, sg, sd)) n++; else ns->dead = 1; }
			}
	}
	free(seen);
	endseq_start(sc);
	qp_log("nr: dry run %d frames: %d segments seen, %d sides prepared (%.0f KB) in %.0f ms\n", frames, segs, n, (Ntex_bytes - b0) / 1024, now_ms() - t0);
	nr_prepare_objects();
}

/* after endseq_start (the player's ship and the sequence's objects exist from then on): their models'
   faces prepared now, not on first sight at the cockpit -> exterior changeover */
void nr_prepare_objects(void)
{
	double t0 = now_ms();
	int k, n = 0;
	for (k = 0; k < MAX_OBJECTS; k++)
		if (Objects[k].type != OBJ_NONE && Objects[k].model >= 0) { prebake_model(Objects[k].model); n++; }
	qp_log("nr: %d object models prepared in %.0f ms\n", n, now_ms() - t0);
}

int nr_init(qscene *sc, const nr_opts *o)
{
	int i, intensity = 31;
	unsigned col = 0;
	O = o;
	ntex_init_palette();
	memcpy(FadePad[0], Fade555[0], sizeof(FadePad[0]));
	memcpy(FadePad[1], Fade555, sizeof(Fade555));
	memcpy(FadePad[33], Fade555[31], sizeof(FadePad[33]));
	build_side_grids();
	build_terrain(sc);
	build_cockpit();
	for (i = 0; i < MAX_STARS; i++) {
		if ((i & 63) == 0) { col = Raw555[pal_closest(intensity * 2, intensity * 2, intensity * 2)]; intensity -= 3; }
		star_col[i] = (u16)col;
		star_dir[i] = vunrotate(sc->stars[i], &sc->surface_orient);
	}
	{	/* models and explosion frames: everything the sequence will show, prepared at load */
		double t0 = now_ms();
		int k, f, vcl[2];
		cam.w = nvd_width(); cam.h = nvd_height(); cam.near_z = NEAR_Z;
		sw_set_window(&cam, 0, 0, cam.w, cam.h);
		{ mat3 id; memset(&id, 0, sizeof(id)); id.rvec.x = id.uvec.y = id.fvec.z = 1; sw_set_camera(&cam, v3(0, 0, 0), &id, 1.0); }
		prebake_model(Pig.exit_model);
		prebake_model(Pig.destroyed_exit_model);
		vcl[0] = 2; vcl[1] = 58;	/* endseq.c: VCLIP_SMALL_EXPLOSION, VCLIP_BIG_PLAYER_EXPLOSION */
		for (k = 0; k < 2; k++)
			for (f = 0; f < Pig.vclips[vcl[k]].num_frames; f++) {
				const qbitmap *bm = pig_bitmap(Pig.vclips[vcl[k]].frames[f]);
				ntex *t = bm ? ntex_of_bitmap(bm) : NULL;
				int i, j;
				if (t) for (i = 0; i <= t->lw - 2; i++) for (j = 0; j <= t->lh - 2; j++) ntex_level(t, i, j);
			}
		qp_log("nr: models and explosions prepared in %.0f ms\n", now_ms() - t0);
	}
	qp_log("nr: init, %d sides, textures %.0f KB\n", nsides, Ntex_bytes / 1024);
	return 1;
}

static void set_camera(vec3 eye, const mat3 *view, int x, int y, int w, int h)
{
	memset(&cam, 0, sizeof(cam));
	cam.w = nvd_width(); cam.h = nvd_height();
	cam.near_z = NEAR_Z;
	sw_set_window(&cam, x, y, w, h);
	sw_set_camera(&cam, eye, view, 1.0);
}

/* The exit opening's screen box (clamped to the window); 0 if it is off screen */
static int exit_box(const qscene *sc, int *bx)
{
	const qsegment *sg = &Mine.segments[sc->exit_seg];
	double l = 1e30, r = -1e30, t = 1e30, b = -1e30;
	int k;
	for (k = 0; k < 4; k++) {
		vec3 v = sw_to_view(&cam, Mine.vertices[sg->verts[Side_to_verts[sc->exit_side][k]]]);
		double x, y;
		if (v.z <= NEAR_Z) { l = cam.vx; r = cam.vx + cam.vw; t = cam.vy; b = cam.vy + cam.vh; break; }
		x = cam.cx + v.x * cam.sx / v.z; y = cam.cy - v.y * cam.sy / v.z;
		if (x < l) l = x;
		if (x > r) r = x;
		if (y < t) t = y;
		if (y > b) b = y;
	}
	bx[0] = (int)floor(l); bx[1] = (int)floor(t); bx[2] = (int)ceil(r); bx[3] = (int)ceil(b);
	if (bx[0] < cam.vx) bx[0] = cam.vx;
	if (bx[1] < cam.vy) bx[1] = cam.vy;
	if (bx[2] > cam.vx + cam.vw) bx[2] = cam.vx + cam.vw;
	if (bx[3] > cam.vy + cam.vh) bx[3] = cam.vy + cam.vh;
	return bx[2] > bx[0] && bx[3] > bx[1];
}

/* Outside states. With the camera still in the tunnel (lookback / early outside), the outside is seen
   only through the exit opening: draw the outside clipped to the opening's screen box (fill and
   frustum both shrink to it), then the tunnel over the whole window. The original draws the hill
   and then the mine from the exit cells with per-triangle back-face culling; our hill patches are
   2x2 cells and only culled whole, so their back sides would land on top of the tunnel. */
static void draw_outside(qscene *sc, const qobj *ext_expl, const qobj *player)
{
	int ox = cam.vx, oy = cam.vy, ow = cam.vw, oh = cam.vh, inside = 0, inside_seg = -1, bx[4];
	{
		const qsegment *sg = &Mine.segments[sc->exit_seg];
		vec3 p0 = Mine.vertices[sg->verts[Side_to_verts[sc->exit_side][0]]];
		if (vdot(vsub(cam.pos, p0), vsub(sc->mine_side_exit_point, sc->mine_exit_point)) <= 0 &&
			(inside_seg = find_point_seg(cam.pos, sc->exit_seg)) >= 0) inside = 1;
	}
	if (inside) {
		if (!exit_box(sc, bx)) {	/* opening off screen: just the tunnel */
			draw_mine(inside_seg, QP_EXT_MINE_SEGS);
			if (player) draw_object(player, 1.0);
			return;
		}
		sw_set_window(&cam, bx[0], bx[1], bx[2] - bx[0], bx[3] - bx[1]);
		nvd_clip(bx[0], bx[1], bx[2], bx[3]);
	}
	if (O->sky_clear) nvd_rect(cam.vx, cam.vy, cam.vx + cam.vw, cam.vy + cam.vh, 0);
	draw_stars(sc);
	{	/* satellite */
		vec3 p = sw_to_view(&cam, sc->satellite_pos);
		vec3 top = vadd(p, vrotate(sc->satellite_upvec, &cam.orient));
		if (p.z > 0) draw_rod(&sc->satellite_bm, p, sc->satellite_size, top, sc->satellite_size);
	}
	draw_terrain(sc, !inside);
	{	/* draw_exit_model */
		vec3 pos = vscale_add(sc->mine_exit_point, sc->mine_exit_orient.fvec, 15.0);
		draw_model(sc->mine_destroyed ? Pig.destroyed_exit_model : Pig.exit_model, pos, &sc->mine_exit_orient, 1.0);
	}
	if (ext_expl) draw_object(ext_expl, 1.0);
	if (inside) {	/* then the tunnel over the whole window: its walls cover everything outside the opening */
		sw_set_window(&cam, ox, oy, ow, oh);
		nvd_clip(ox, oy, ox + ow, oy + oh);
		draw_mine(inside_seg, QP_EXT_MINE_SEGS);
	}
	if (player) draw_object(player, 1.0);
}

void nr_frame(qscene *sc, const qendseq_opts *eo, const nr_opts *o)
{
	static int last_mode = -1, mode_frames;
	qendview ev;
	int W = nvd_width(), H = nvd_height(), mode;
	O = o;
	memset(&Nrs, 0, sizeof(Nrs));
	endseq_view(&ev, eo);
	Skip_obj = ev.state != EL_LOOKBACK ? ev.viewer : NULL;	/* lookback: the camera sits ahead of the ship, facing it */
	anim_time = endseq_time();
	nvd_begin_frame();
	pstart();
	mode = ev.mode;
	if (mode == CM_FULL_COCKPIT && !have_cockpit) mode = CM_FULL_SCREEN;
	if (mode != last_mode) { last_mode = mode; mode_frames = 0; }
	nvd_noclip();
	if (mode == CM_FULL_COCKPIT) set_camera(ev.eye, &ev.view, hole[0], hole[1], hole[2] - hole[0], hole[3] - hole[1]);
	else if (mode == CM_LETTERBOX) {
		int h = 140 * H / 200;	/* LETTERBOX_HEIGHT */
		if (mode_frames < 2) nvd_rect(0, 0, W, H, 0);	/* bars: once per buffer */
		set_camera(ev.eye, &ev.view, 0, (H - h) / 2, W, h);
	} else
		set_camera(ev.eye, &ev.view, 0, 0, W, H);
	nvd_clip(cam.vx, cam.vy, cam.vx + cam.vw, cam.vy + cam.vh);
	if (ev.state < EL_OUTSIDE) {
		int start = find_point_seg(ev.eye, ev.viewer_seg);
		draw_mine(start >= 0 ? start : ev.viewer_seg, 0);
	} else
		draw_outside(sc, ev.ext_expl, ev.player);
	nvd_noclip();
	if (mode == CM_FULL_COCKPIT) draw_cockpit(mode_frames < 2);
	mode_frames++;
	pswitch(NR_P_FRAME);
	nvd_flip();
}

void nr_frame_free(qscene *sc, vec3 eye, const mat3 *view, int outside, const nr_opts *o)
{
	O = o;
	memset(&Nrs, 0, sizeof(Nrs));
	nvd_begin_frame();
	nvd_noclip();
	set_camera(eye, view, 0, 0, nvd_width(), nvd_height());
	nvd_rect(0, 0, nvd_width(), nvd_height(), 0);
	nvd_clip(cam.vx, cam.vy, cam.vx + cam.vw, cam.vy + cam.vh);
	if (outside) draw_outside(sc, NULL, NULL);
	else {
		int s = find_point_seg(eye, sc->exit_seg);
		if (s >= 0) draw_mine(s, 0);
	}
	nvd_noclip();
	nvd_flip();
}
