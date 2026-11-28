/* qpface.c: mine faces as NV1 texture patches (renderer bridge, stage 2).
   RENDER.C's render_face (patched, tools/d1patches.py) calls qp_face just where Parallax would call
   g3_draw_tmap: after its own backface test and with this frame's per-vertex light (static, flashing,
   dynamic, headlight), so everything RENDER.C decides is unchanged. Instead of Parallax's clip +
   scanline mapper, the whole face is drawn as NV1 texture patches:
     - per face, a texel map: for each texel of a power-of-two image at the source density, where it
       comes from in the 64x64 bitmap (from the face's uv; a triangle is the quad whose last two
       corners coincide), rebuilt only when the uv changes; and a copy of the bitmap, refreshed when
       the texture's current frame changes (animations cost a 4 KB copy). The device fetches each
       texel through the map while streaming;
     - each frame the face, a planar quad of Parallax's rotated points, is carried as its 4 view-space
       corners: culled against RENDER.C's portal window for this segment (what NTMAP.C clipped to),
       split where depth varies too much (the quadratic patch through 9 projected points stands in
       for perspective), where the near plane cuts it, or where it hangs mostly outside the window;
       each piece streams the rip level its screen size needs, lit while streaming from the four
       corner lights (Parallax's per-vertex light, through gr_fade_table).
   Returns 0 to let Parallax's path draw the face (not handled). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "qpcompat.h"
#include "gr.h"
#include "3d.h"
#include "rle.h"
#pragma pack(push, 8)
#include "../nvdev.h"
#pragma pack(pop)

extern int qp_screen_w, qp_screen_h;
extern unsigned char *qp_screen_base(void);
extern ubyte gr_fade_table[];
void *qp_alloc(size_t n);
extern int nv_frame;	/* qpnv.c */
extern int Window_clip_left, Window_clip_top, Window_clip_right, Window_clip_bot;	/* RENDER.C */
extern struct { unsigned short index; } Textures[];	/* PIGGY.C: bitmap_index per texture (current animation frame) */

int qp_face_on = 1;	/* -nvflat: 0 (faces go through Parallax's clipper to the flat fans) */
int qp_face_nosubmit;	/* -nvnosubmit: all face work, nothing sent (CPU cost alone) */
double qp_face_want, qp_face_cyc, qp_face_bbox;	/* texels asked for; CPU cycles in qp_face (incl. draw calls); unclipped patch bounding area */
long qp_face_total, qp_face_built, qp_face_copied, qp_face_dropped, qp_face_trims, qp_face_tiny;	/* whole run */
long qp_face_emits, qp_face_splits, qp_face_culled;

/* round to nearest: one FISTP (VC6's (int) / floor() reload the FPU control word: slow on the P5) */
#if defined(_MSC_VER) && defined(_M_IX86)
static __inline int rnd(double x)
{
	int i;
	__asm {
		fld x
		fistp i
	}
	return i;
}
#else
static int rnd(double x) { return (int)floor(x + 0.5); }
#endif

/* ---- palette: gr_fade_table rows in RGB555, padded one row each side ---- */
static u16 FadePad[34][256], Raw555[256];
static ubyte pal_seen[768];
static int pal_ok;
static void palette_check(void)
{
	int r, c;
	if (pal_ok && !memcmp(pal_seen, gr_palette, 768)) return;
	memcpy(pal_seen, gr_palette, 768);
	for (c = 0; c < 256; c++)
		Raw555[c] = (u16)(((gr_palette[c * 3] >> 1) << 10) | ((gr_palette[c * 3 + 1] >> 1) << 5) | (gr_palette[c * 3 + 2] >> 1));
	for (r = 0; r < 32; r++)
		for (c = 0; c < 256; c++) FadePad[r + 1][c] = Raw555[gr_fade_table[r * 256 + c]];
	memcpy(FadePad[0], FadePad[1], sizeof(FadePad[0]));
	memcpy(FadePad[33], FadePad[32], sizeof(FadePad[0]));
	pal_ok = 1;
}

/* ---- per face: texel map + bitmap copy ---- */
#define MAX_SEG 900
typedef struct {
	int nv, tw, th;	/* source bitmap size the map indexes (powers of two, <= 64) */
	fix u[4], v[4];
	unsigned short *map;
	int W, H, cap;
	unsigned key;	/* current frame(s) of tmap1 / tmap2 + overlay orientation */
	ubyte tex[64 * 64];
	int alpha, nolight;
} fface;
static fface *Faces;

static int pow2_at_least(double n, int lo, int hi)
{
	int p = lo;
	while (p < hi && p < n - 1e-6) p <<= 1;
	return p;
}
static double uvd(fix u0, fix v0, fix u1, fix v1, int w, int h)
{
	double du = (u1 - u0) / 65536.0 * w, dv = (v1 - v0) / 65536.0 * h;
	return sqrt(du * du + dv * dv);
}

static fface *face_get(int slot, int nv, const g3s_uvl *uv, int tmap1, int tmap2, grs_bitmap *bm)
{
	fface *f = &Faces[slot];
	fix u[4], v[4];
	int k, x, y;
	unsigned key = ((unsigned)Textures[tmap1].index << 16) ^ (tmap2 ? ((unsigned)Textures[tmap2 & 0x3fff].index | ((unsigned)tmap2 & 0xc000)) : 0) ^ 0x80000000u;
	for (k = 0; k < 4; k++) { int j = k < nv ? k : nv - 1; u[k] = uv[j].u; v[k] = uv[j].v; }
	if (f->key != key || !f->map) {	/* new texture frame: copy the bitmap (expanded) */
		if (bm->bm_flags & BM_FLAG_RLE) bm = rle_expand_texture(bm);
		if (!bm->bm_data || bm->bm_w > 64 || bm->bm_h > 64 || (bm->bm_w & (bm->bm_w - 1)) || (bm->bm_h & (bm->bm_h - 1))) return NULL;
		for (y = 0; y < bm->bm_h; y++) memcpy(f->tex + y * bm->bm_w, bm->bm_data + y * bm->bm_rowsize, bm->bm_w);
		if (f->tw != bm->bm_w || f->th != bm->bm_h) { f->tw = bm->bm_w; f->th = bm->bm_h; f->nv = 0; }	/* map indexes by size */
		f->alpha = (bm->bm_flags & BM_FLAG_TRANSPARENT) != 0;
		f->nolight = (bm->bm_flags & BM_FLAG_NO_LIGHTING) != 0;
		f->key = key;
		qp_face_copied++;
	}
	if (!f->map || f->nv != nv || memcmp(f->u, u, sizeof(u)) || memcmp(f->v, v, sizeof(v))) {	/* new uv: the texel map */
		int W, H, mw = f->tw - 1, mh = f->th - 1, sh = f->tw == 64 ? 6 : f->tw == 32 ? 5 : f->tw == 16 ? 4 : f->tw == 8 ? 3 : f->tw == 4 ? 2 : f->tw == 2 ? 1 : 0;
		double a = uvd(u[0], v[0], u[1], v[1], f->tw, f->th), b = uvd(u[3], v[3], u[2], v[2], f->tw, f->th);
		W = pow2_at_least(a > b ? a : b, 4, 256);
		a = uvd(u[0], v[0], u[3], v[3], f->tw, f->th); b = uvd(u[1], v[1], u[2], v[2], f->tw, f->th);
		H = pow2_at_least(a > b ? a : b, 4, 256);
		if (W * H > f->cap) { free(f->map); f->map = (unsigned short *)qp_alloc(W * H * sizeof(unsigned short)); f->cap = W * H; }
		f->W = W; f->H = H;
		/* corners 0 (s0,t0) 1 (s1,t0) 2 (s1,t1) 3 (s0,t1); u, v in texture widths (fix) -> texels 16.16 */
		for (y = 0; y < H; y++) {
			double tt = (y + 0.5) / H, h0 = 0.5 / W;
			double ul = (1 - tt) * u[0] + tt * u[3], ur = (1 - tt) * u[1] + tt * u[2];
			double vl = (1 - tt) * v[0] + tt * v[3], vr = (1 - tt) * v[1] + tt * v[2];
			int U = (int)floor((ul + (ur - ul) * h0) * f->tw), V = (int)floor((vl + (vr - vl) * h0) * f->th);
			int dU = (int)floor((ur - ul) * f->tw / W), dV = (int)floor((vr - vl) * f->th / W);
			unsigned short *d = f->map + y * W;
			for (x = 0; x < W; x++, U += dU, V += dV) *d++ = (unsigned short)((((V >> 16) & mh) << sh) + ((U >> 16) & mw));
		}
		f->nv = nv;
		memcpy(f->u, u, sizeof(u)); memcpy(f->v, v, sizeof(v));
		qp_face_built++;
	}
	return f;
}

/* ---- view ---- */
typedef struct { double x, y, z; } v3;
static double cw2, ch2, scx, scy, offx, offy;	/* canvas half sizes (px), canvas -> 640x480 */
static int clip_set, cx0, cy0, cx1, cy1;
#define NEAR_Z (1.0 / 16)
#define MAX_DEPTH 6
#define MAX_FORCE_DEPTH 10
#define DENSITY 0.5	/* texels per screen pixel along each axis: Descent's 320x200 detail at 640x480 */
static double depth_ratio = 1.5;	/* -nvdepth R */
#define GROW 0.5
#define FLAT_PX 0.4
void qp_face_set_depth_ratio(double r) { if (r > 1.0) depth_ratio = r; }

/* the current clip on the device (cached; the device's clip resets every frame) */
static void set_clip(int x0, int y0, int x1, int y1)
{
	if (clip_set && x0 == cx0 && y0 == cy0 && x1 == cx1 && y1 == cy1) return;
	nvd_clip(x0, y0, x1, y1);
	cx0 = x0; cy0 = y0; cx1 = x1; cy1 = y1; clip_set = 1;
}

/* where the current canvas lands on the game screen (320x200 px): a canvas inside the screen buffer
   by its address; an off-screen render buffer (cockpit, letterbox / death view) by its sub-canvas
   position, which is where GAME.C copies it (gr_bm_ubitblt to bm_x, bm_y; the cockpit's
   gr_ibitblt copies the whole buffer at 0,0, where its sub-canvas sits) */
void qp_canvas_origin(int *ox, int *oy)
{
	unsigned char *base = qp_screen_base();
	grs_bitmap *b = &grd_curcanv->cv_bitmap;
	int off = (int)(b->bm_data - base);
	if (base && off >= 0 && off < qp_screen_w * qp_screen_h && b->bm_rowsize == qp_screen_w) { *ox = off % qp_screen_w; *oy = off / qp_screen_w; }
	else { *ox = b->bm_x; *oy = b->bm_y; }
}

/* canvas -> 640x480 mapping for the current canvas; clip to the canvas rectangle in canvas px
   (inclusive), or the whole canvas when l > r */
static double wl, wt, wr, wb;	/* window in canvas px, edges (exclusive right / bottom) */
static int clear_left, cleared_frame = -1;
static void view_setup(int l, int t, int r, int bt)
{
	grs_bitmap *b = &grd_curcanv->cv_bitmap;
	int ox = 0, oy = 0;
	double sw = qp_screen_w ? qp_screen_w : 320, sh = qp_screen_h ? qp_screen_h : 200;
	qp_canvas_origin(&ox, &oy);
	cw2 = b->bm_w * 0.5; ch2 = b->bm_h * 0.5;
	{	/* note each new 3D canvas geometry (cockpit, full screen, letterbox / death view) */
		static int lw = -1, lh, lx, ly, lrs;
		if (b->bm_w != lw || b->bm_h != lh || ox != lx || oy != ly || b->bm_rowsize != lrs) {
			lw = b->bm_w; lh = b->bm_h; lx = ox; ly = oy; lrs = b->bm_rowsize;
			fprintf(stderr, "qpface: frame %d: 3D canvas %dx%d at %d,%d (rowsize %d)\n", nv_frame, lw, lh, ox, oy, lrs);
			clear_left = 4;	/* every flip buffer, plus one */
		}
	}
	scx = nvd_width() / sw; scy = nvd_height() / sh;
	offx = ox; offy = oy;
	if (clear_left > 0 && cleared_frame != nv_frame) {	/* until the 2D overlay: black outside the new 3D window */
		int X0 = rnd(ox * scx), Y0 = rnd(oy * scy);
		int X1 = rnd((ox + b->bm_w) * scx), Y1 = rnd((oy + b->bm_h) * scy), W = nvd_width(), H = nvd_height();
		cleared_frame = nv_frame; clear_left--;
		set_clip(0, 0, W, H);
		nvd_rect(0, 0, W, Y0, 0);
		nvd_rect(0, Y1, W, H, 0);
		nvd_rect(0, Y0, X0, Y1, 0);
		nvd_rect(X1, Y0, W, Y1, 0);
	}
	if (l > r || t > bt) { l = 0; t = 0; r = b->bm_w - 1; bt = b->bm_h - 1; }
	if (l < 0) l = 0;
	if (t < 0) t = 0;
	if (r > b->bm_w - 1) r = b->bm_w - 1;
	if (bt > b->bm_h - 1) bt = b->bm_h - 1;
	wl = l; wt = t; wr = r + 1; wb = bt + 1;
	set_clip(rnd((ox + wl) * scx), rnd((oy + wt) * scy), rnd((ox + wr) * scx), rnd((oy + wb) * scy));
}
void qp_face_newframe(void) { clip_set = 0; }
/* qpnv.c draws Parallax-clipped polygons (objects) in the whole canvas */
void qp_face_canvas_clip(void) { view_setup(1, 1, 0, 0); }

/* outside the window (canvas px, 1 px margin) in view space: x_canvas = cw2 + x cw2 / z, y_canvas = ch2 - y ch2 / z */
static int outcode(const v3 *p)
{
	const double m = 1.0;
	int c = 0;
	if (p->x * cw2 + (cw2 - wl + m) * p->z < 0) c |= 1;
	if ((wr + m - cw2) * p->z - p->x * cw2 < 0) c |= 2;
	if ((ch2 - wt + m) * p->z - p->y * ch2 < 0) c |= 4;
	if (p->y * ch2 + (wb + m - ch2) * p->z < 0) c |= 8;
	if (p->z < NEAR_Z) c |= 16;
	return c;
}
static void project(const v3 *p, float *o)	/* g3_project_point, then the canvas onto the 640x480 frame */
{
	double iz = 1.0 / (p->z < NEAR_Z ? NEAR_Z : p->z);
	o[0] = (float)((cw2 + p->x * cw2 * iz + offx) * scx);
	o[1] = (float)((ch2 - p->y * ch2 * iz + offy) * scy);
}
static void mid(v3 *r, const v3 *a, const v3 *b) { r->x = (a->x + b->x) * 0.5; r->y = (a->y + b->y) * 0.5; r->z = (a->z + b->z) * 0.5; }
/* screen length without a square root: max + 0.375 min (within ~7%) */
static double len2d(const float *a, const float *b)
{
	double dx = a[0] - b[0], dy = a[1] - b[1];
	if (dx < 0) dx = -dx;
	if (dy < 0) dy = -dy;
	return dx > dy ? dx + 0.375 * dy : dy + 0.375 * dx;
}
static int near_bilinear(const float *m, const float *a, const float *b, double lim)
{
	double dx = 2.0 * m[0] - a[0] - b[0], dy = 2.0 * m[1] - a[1] - b[1];
	return dx * dx + dy * dy <= 4.0 * lim * lim;
}
static double level_slack = 1.0;	/* -nvlevel F: take the next level down while it keeps >= want * F texels */
void qp_face_set_level_slack(double f) { level_slack = f; }
static int pick_level(int n, double want)
{
	int i = 0;
	while ((n >> (i + 1)) >= 4 && (double)(n >> (i + 1)) >= want * level_slack) i++;
	return i;
}
static void grow_points(float (*p)[2], int n, double g)
{
	float c[2];
	int k;
	if (n == 9) { c[0] = p[4][0]; c[1] = p[4][1]; }
	else { c[0] = (p[0][0] + p[1][0] + p[2][0] + p[3][0]) * 0.25f; c[1] = (p[0][1] + p[1][1] + p[2][1] + p[3][1]) * 0.25f; }
	for (k = 0; k < n; k++) {
		double l;
		if (n == 9 && k == 4) continue;
		l = len2d(p[k], c);
		if (l > 1e-3) { double f = g / l; p[k][0] += (float)((p[k][0] - c[0]) * f); p[k][1] += (float)((p[k][1] - c[1]) * f); }
	}
}

/* ---- one face being drawn ---- */
static const fface *F;
static double K[4];	/* corner light, fade rows in 16.16 (TL, TR, BR, BL = corners 0..3) */
static u16 tiny[256 * 4 * 2];

static void lit_ref(double s0, double s1, double t0, double t1, int li, int lj, nvtexref *r)
{
	int ns = rnd((s1 - s0) * F->W), nt = rnd((t1 - t0) * F->H);
	int sxs = 1 << li, sys = 1 << lj, x0 = rnd(s0 * F->W), y0 = rnd(t0 * F->H);
	memset(r, 0, sizeof(*r));
	r->w = ns >> li; r->h = nt >> lj;
	r->ix = F->tex;
	r->map = F->map + (y0 + (sys >> 1)) * F->W + x0 + (sxs >> 1);
	r->ixpitch = F->W * sys; r->sx = sxs;
	r->cut = F->alpha;
	if (F->nolight) { r->pal = Raw555; return; }
	r->pal = FadePad[1];
	{	/* L(s,t) = k0 + (k1-k0) s + (k3-k0) t + D s t at texel centres */
		double D = K[0] - K[1] + K[2] - K[3], sB = (s1 - s0) / r->w, tB = (t1 - t0) / r->h, sA = s0 + 0.5 * sB, tA = t0 + 0.5 * tB;
		r->la = rnd(K[0] + (K[1] - K[0]) * sA + (K[3] - K[0]) * tA + D * sA * tA);
		r->lb = rnd(((K[1] - K[0]) + D * tA) * sB);
		r->lc = rnd(((K[3] - K[0]) + D * sA) * tB);
		r->ld = rnd(D * sB * tB);
	}
}

/* under 4 texels along an axis: resample the region (lit) into a 4-wide strip, copied if queued */
static void tiny_ref(double s0, double s1, double t0, double t1, nvtexref *r)
{
	double fs = (s1 - s0) * F->W, ft = (t1 - t0) * F->H;
	int TW = fs < 3.5 ? 4 : (fs > 256 ? 256 : pow2_at_least(fs, 4, 256)), TH = ft < 3.5 ? 4 : (ft > 256 ? 256 : pow2_at_least(ft, 4, 256)), x, y;
	if (TW * TH > (int)(sizeof(tiny) / sizeof(tiny[0]))) { if (TW > TH) TW = sizeof(tiny) / sizeof(tiny[0]) / TH; else TH = sizeof(tiny) / sizeof(tiny[0]) / TW; }
	for (y = 0; y < TH; y++) {
		double t = t0 + (y + 0.5) * (t1 - t0) / TH;
		int sy = (int)floor(t * F->H) & (F->H - 1);
		for (x = 0; x < TW; x++) {
			double s = s0 + (x + 0.5) * (s1 - s0) / TW, l;
			int sx = (int)floor(s * F->W) & (F->W - 1), i = F->tex[F->map[sy * F->W + sx]], row;
			u16 c;
			l = K[0] * (1 - s) * (1 - t) + K[1] * s * (1 - t) + K[2] * s * t + K[3] * (1 - s) * t;
			row = (int)(l / 65536.0);
			if (row < 0) row = 0;
			if (row > 31) row = 31;
			c = F->nolight ? Raw555[i] : FadePad[row + 1][i];
			tiny[y * TW + x] = (u16)(F->alpha ? (i == 255 ? 0 : (c | 0x8000)) : c);
		}
	}
	memset(r, 0, sizeof(*r));
	r->p = tiny; r->pitch = TW; r->w = TW; r->h = TH; r->copy = 1;
}

static void submit(const nvtexref *ref, const float (*p)[2], int n, int alpha)
{
	float x0 = p[0][0], x1 = p[0][0], y0 = p[0][1], y1 = p[0][1];
	int k;
	for (k = 1; k < n; k++) {
		if (p[k][0] < x0) x0 = p[k][0];
		if (p[k][0] > x1) x1 = p[k][0];
		if (p[k][1] < y0) y0 = p[k][1];
		if (p[k][1] > y1) y1 = p[k][1];
	}
	qp_face_bbox += (double)(x1 - x0) * (y1 - y0);
	if (!qp_face_nosubmit) nvd_patch(ref, p, n, alpha);
}

static double ratio(double a, double b) { return a > b ? a / b : b / a; }

/* c: the piece's 4 view-space corners, 0 (s0,t0) 1 (s1,t0) 2 (s1,t1) 3 (s0,t1). The face is planar, so
   the piece lies inside its corners' hull (culling on corners is exact), depth is linear along each
   edge (the ratio along an axis is largest on the edges), and splitting is averaging corners. */
static void emit(const v3 *c, double s0, double s1, double t0, double t1, int depth)
{
	int k, and_code = 0x1f, any_near = 0, ns, nt, split_s = 0, split_t = 0, projected = 0;
	float p[9][2];
	v3 g[9];
	qp_face_emits++;
	for (k = 0; k < 4; k++) {
		int oc = outcode(&c[k]);
		and_code &= oc;
		if (oc & 16) any_near = 1;
	}
	if (and_code) { qp_face_culled++; return; }
	ns = rnd((s1 - s0) * F->W);
	nt = rnd((t1 - t0) * F->H);
	if (!any_near && depth < MAX_DEPTH) {	/* perspective: split the axis along which depth varies too much */
		double rs = ratio(c[0].z, c[1].z), rt = ratio(c[0].z, c[3].z), q;
		q = ratio(c[3].z, c[2].z); if (q > rs) rs = q;
		q = ratio(c[1].z, c[2].z); if (q > rt) rt = q;
		split_s = rs > depth_ratio && ns >= 8;
		split_t = rt > depth_ratio && nt >= 8;
	}
	if (!split_s && !split_t) {	/* leaf candidate: must be in front and inside the card's coordinate range */
		int bad = any_near;
		if (!bad) {	/* grid index col * 3 + row: col along s, row along t */
			g[0] = c[0]; g[6] = c[1]; g[8] = c[2]; g[2] = c[3];
			mid(&g[3], &c[0], &c[1]); mid(&g[5], &c[3], &c[2]); mid(&g[1], &c[0], &c[3]); mid(&g[7], &c[1], &c[2]);
			mid(&g[4], &g[3], &g[5]);
			for (k = 0; k < 9; k++) project(&g[k], p[k]);
			projected = 1;
			for (k = 0; k < 9 && !bad; k++)
				if (p[k][0] < -2000.0f || p[k][0] > 2000.0f || p[k][1] < -2000.0f || p[k][1] > 2000.0f) bad = 1;
		}
		if (bad) {
			if (depth >= MAX_FORCE_DEPTH) { qp_face_dropped++; return; }
			split_s = split_t = 1;
		} else if (depth < MAX_DEPTH && (ns >= 8 || nt >= 8)) {	/* mostly outside the window: trim */
			double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9, ix, iy;
			for (k = 0; k < 9; k++) {
				if (p[k][0] < x0) x0 = p[k][0];
				if (p[k][0] > x1) x1 = p[k][0];
				if (p[k][1] < y0) y0 = p[k][1];
				if (p[k][1] > y1) y1 = p[k][1];
			}
			ix = (x1 < cx1 ? x1 : cx1) - (x0 > cx0 ? x0 : cx0);
			iy = (y1 < cy1 ? y1 : cy1) - (y0 > cy0 ? y0 : cy0);
			if (ix < 0) ix = 0;
			if (iy < 0) iy = 0;
			if ((x1 - x0) * (y1 - y0) > 2.0 * ix * iy + 64.0) {
				double es = len2d(p[0], p[6]) + len2d(p[2], p[8]), et = len2d(p[0], p[2]) + len2d(p[6], p[8]);
				if ((es >= et && ns >= 8) || nt < 8) split_s = 1; else split_t = 1;
				qp_face_trims++;
			}
		}
	}
	if (split_s || split_t) {
		v3 ch[4][4], m01, m32, m03, m12, mc;
		double cz[4], cs0[4], cs1[4], ct0[4], ct1[4], sm = (s0 + s1) * 0.5, tm = (t0 + t1) * 0.5;
		int nch, a, b, order[4];
		qp_face_splits++;
		if (split_s && split_t) {
			mid(&m01, &c[0], &c[1]); mid(&m32, &c[3], &c[2]); mid(&m03, &c[0], &c[3]); mid(&m12, &c[1], &c[2]); mid(&mc, &m01, &m32);
			ch[0][0] = c[0]; ch[0][1] = m01; ch[0][2] = mc; ch[0][3] = m03; cs0[0] = s0; cs1[0] = sm; ct0[0] = t0; ct1[0] = tm;
			ch[1][0] = m01; ch[1][1] = c[1]; ch[1][2] = m12; ch[1][3] = mc; cs0[1] = sm; cs1[1] = s1; ct0[1] = t0; ct1[1] = tm;
			ch[2][0] = mc; ch[2][1] = m12; ch[2][2] = c[2]; ch[2][3] = m32; cs0[2] = sm; cs1[2] = s1; ct0[2] = tm; ct1[2] = t1;
			ch[3][0] = m03; ch[3][1] = mc; ch[3][2] = m32; ch[3][3] = c[3]; cs0[3] = s0; cs1[3] = sm; ct0[3] = tm; ct1[3] = t1;
			nch = 4;
		} else if (split_s) {
			mid(&m01, &c[0], &c[1]); mid(&m32, &c[3], &c[2]);
			ch[0][0] = c[0]; ch[0][1] = m01; ch[0][2] = m32; ch[0][3] = c[3]; cs0[0] = s0; cs1[0] = sm; ct0[0] = t0; ct1[0] = t1;
			ch[1][0] = m01; ch[1][1] = c[1]; ch[1][2] = c[2]; ch[1][3] = m32; cs0[1] = sm; cs1[1] = s1; ct0[1] = t0; ct1[1] = t1;
			nch = 2;
		} else {
			mid(&m03, &c[0], &c[3]); mid(&m12, &c[1], &c[2]);
			ch[0][0] = c[0]; ch[0][1] = c[1]; ch[0][2] = m12; ch[0][3] = m03; cs0[0] = s0; cs1[0] = s1; ct0[0] = t0; ct1[0] = tm;
			ch[1][0] = m03; ch[1][1] = m12; ch[1][2] = c[2]; ch[1][3] = c[3]; cs0[1] = s0; cs1[1] = s1; ct0[1] = tm; ct1[1] = t1;
			nch = 2;
		}
		for (a = 0; a < nch; a++) { cz[a] = ch[a][0].z + ch[a][1].z + ch[a][2].z + ch[a][3].z; order[a] = a; }
		for (a = 0; a < nch; a++)	/* far first */
			for (b = a + 1; b < nch; b++)
				if (cz[order[b]] > cz[order[a]]) { int t = order[a]; order[a] = order[b]; order[b] = t; }
		for (a = 0; a < nch; a++) {
			int i = order[a];
			emit(ch[i], cs0[i], cs1[i], ct0[i], ct1[i], depth + 1);
		}
		return;
	}
	{
		float q[4][2];
		double ls, lt, fs = (s1 - s0) * F->W, ft = (t1 - t0) * F->H, l;
		int flat;
		nvtexref ref;
		(void)projected;
		/* screen length along s (over each row) and t (over each column), longest */
		ls = len2d(p[0], p[3]) + len2d(p[3], p[6]);
		l = len2d(p[2], p[5]) + len2d(p[5], p[8]); if (l > ls) ls = l;
		lt = len2d(p[0], p[1]) + len2d(p[1], p[2]);
		l = len2d(p[6], p[7]) + len2d(p[7], p[8]); if (l > lt) lt = l;
		{	/* texels the screen size asks for (before rounding to a level) */
			double ws = ls * DENSITY, wt2 = lt * DENSITY;
			qp_face_want += (ws < ns ? ws : ns) * (wt2 < nt ? wt2 : nt);
		}
		if (fs < 3.5 || ft < 3.5) { tiny_ref(s0, s1, t0, t1, &ref); qp_face_tiny++; }
		else lit_ref(s0, s1, t0, t1, pick_level(ns, ls * DENSITY), pick_level(nt, lt * DENSITY), &ref);
		flat = near_bilinear(p[3], p[0], p[6], FLAT_PX) && near_bilinear(p[5], p[2], p[8], FLAT_PX) &&
			near_bilinear(p[1], p[0], p[2], FLAT_PX) && near_bilinear(p[7], p[6], p[8], FLAT_PX);
		if (flat) {
			float m[2];
			m[0] = (p[0][0] + p[2][0] + p[6][0] + p[8][0]) * 0.25f; m[1] = (p[0][1] + p[2][1] + p[6][1] + p[8][1]) * 0.25f;
			flat = near_bilinear(p[4], m, m, FLAT_PX);
		}
		if (flat) {
			q[0][0] = p[0][0]; q[0][1] = p[0][1];	/* TL */
			q[1][0] = p[2][0]; q[1][1] = p[2][1];	/* BL */
			q[2][0] = p[6][0]; q[2][1] = p[6][1];	/* TR */
			q[3][0] = p[8][0]; q[3][1] = p[8][1];	/* BR */
			grow_points(q, 4, GROW);
			submit(&ref, (const float (*)[2])q, 4, F->alpha);
		} else {
			grow_points(p, 9, GROW);
			submit(&ref, (const float (*)[2])p, 9, F->alpha);
		}
	}
}

/* slot: 0 = the side as one quad, 1 / 2 = its first / second triangle */
int qp_face(int seg, int side, int slot, int nv, g3s_point **pl, const g3s_uvl *uvl_static, const g3s_uvl *uvl_lit,
	int tmap1, int tmap2, grs_bitmap *bm)
{
	const fface *f;
	v3 c[4];
	int k;
	double t0 = nvd_rdtsc();
	if (!qp_face_on || (nv != 3 && nv != 4) || seg < 0 || seg >= MAX_SEG) return 0;
	if (!Faces) Faces = (fface *)qp_alloc(MAX_SEG * 18 * sizeof(fface));
	palette_check();
	f = face_get((seg * 6 + side) * 3 + slot, nv, uvl_static, tmap1, tmap2, bm);	/* uvl_static's u,v = uvl_lit's (render_face copies them) */
	if (!f) return 0;
	view_setup(Window_clip_left, Window_clip_top, Window_clip_right, Window_clip_bot);	/* RENDER.C: this segment's portal window, as NTMAP.C clipped to */
	for (k = 0; k < 4; k++) {
		int j = k < nv ? k : nv - 1;
		fix l = uvl_lit[j].l;
		if (l < 0) l = 0;
		if (l > 0xffff) l = 0xffff;
		K[k] = l * 32.0;	/* fade row (0..31) in 16.16 */
		c[k].x = pl[j]->x / 65536.0; c[k].y = pl[j]->y / 65536.0; c[k].z = pl[j]->z / 65536.0;
	}
	F = f;
	emit(c, 0, 1, 0, 1, 0);
	qp_face_total++;
	qp_face_cyc += nvd_rdtsc() - t0;
	return 1;
}
