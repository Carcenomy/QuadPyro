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
#include "segment.h"
#include "object.h"	/* Viewer (curved triangulated sides) */
#include "lighting.h"	/* MAX_LIGHT, Dynamic_light */
extern int Current_level_num, Highest_vertex_index;	/* GAMESEQ.C, GAMESEG.C */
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
/* -nvfaceprof: lap timer through the wall path; each lap charges the time since the last to a stage:
   0 face setup, 1 cull + perspective test + grid, 2 visible box + trim tests, 3 split children,
   4 texture/light reference + shape test, 5 the draw call */
int qp_face_prof;
double qp_fp[6], fp_last;
#define LAP(i) do { if (qp_face_prof) { double t_ = nvd_rdtsc(); qp_fp[i] += t_ - fp_last; fp_last = t_; } } while (0)
long qp_face_evicted;	/* whole run: texture copies replaced (cache full) */
long qp_face_total, qp_face_built, qp_face_copied, qp_face_dropped, qp_face_trims, qp_face_tiny;	/* whole run */
long qp_face_emits, qp_face_splits, qp_face_culled;
long qp_face_arena_full, qp_face_near_pinned;	/* + slivers at the near plane drawn pinned (were dropped) */	/* whole run: tiny pieces not drawn (this frame's resample arena full) */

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
static int pal_ok, pal_gen_seen;
extern int qp_dac_gen;	/* qpplat.c: the emulated VGA DAC (loads, fades, flashes) */
const unsigned char *qp_dac(void);
static void palette_check(void)
{
	int r, c;
	const unsigned char *pal = qp_dac();
	if (pal_ok && pal_gen_seen == qp_dac_gen) return;
	pal_gen_seen = qp_dac_gen;
	for (c = 0; c < 256; c++)
		Raw555[c] = (u16)(((pal[c * 3] >> 1) << 10) | ((pal[c * 3 + 1] >> 1) << 5) | (pal[c * 3 + 2] >> 1));
	for (r = 0; r < 32; r++)
		for (c = 0; c < 256; c++) FadePad[r + 1][c] = Raw555[gr_fade_table[r * 256 + c]];
	memcpy(FadePad[0], FadePad[1], sizeof(FadePad[0]));
	memcpy(FadePad[33], FadePad[32], sizeof(FadePad[0]));
	pal_ok = 1;
}

/* ---- textures: one copy per texture frame, shared by every face showing it ----
   (keyed by the current frame of tmap1 / tmap2 and the overlay orientation; an animation step is a
   new key, i.e. one 4 KB copy for all the faces that show it) */
#define TCN 512
typedef struct {
	unsigned key;
	int tw, th, sh, alpha, nolight, used;	/* used: tc_frame when last asked for */
	ubyte tex[64 * 64];
} tcopy;
static tcopy *TC;
static int tc_frame;
#define TC_PROBE 16
static tcopy *tex_get(unsigned key, grs_bitmap *bm)
{
	unsigned h = (key * 2654435761u) >> 23;	/* 9 bits */
	int k, y;
	tcopy *t;
	if (!TC) TC = (tcopy *)qp_alloc(TCN * sizeof(tcopy));
	for (k = 0; k < TC_PROBE; k++) {
		t = &TC[(h + k) & (TCN - 1)];
		if (t->key == key) { t->used = tc_frame; return t; }
		if (!t->key) break;
	}
	if (k == TC_PROBE) {	/* full run: replace the one used longest ago (was: always the first, so two textures
		   hashing alike evicted each other every frame once the table filled over a long level) */
		tcopy *o = &TC[h & (TCN - 1)];
		for (k = 1; k < TC_PROBE; k++) { t = &TC[(h + k) & (TCN - 1)]; if (t->used - o->used < 0) o = t; }
		t = o;
		qp_face_evicted++;
	}
	t->used = tc_frame;
	if (bm->bm_flags & BM_FLAG_RLE) bm = rle_expand_texture(bm);
	if (!bm->bm_data || bm->bm_w > 64 || bm->bm_h > 64 || bm->bm_w < 2 || bm->bm_h < 2 || (bm->bm_w & (bm->bm_w - 1)) || (bm->bm_h & (bm->bm_h - 1))) return NULL;
	for (y = 0; y < bm->bm_h; y++) memcpy(t->tex + y * bm->bm_w, bm->bm_data + y * bm->bm_rowsize, bm->bm_w);
	t->tw = bm->bm_w; t->th = bm->bm_h;
	for (t->sh = 0; (1 << t->sh) < t->tw; t->sh++) ;
	t->alpha = (bm->bm_flags & BM_FLAG_TRANSPARENT) != 0;
	t->nolight = (bm->bm_flags & BM_FLAG_NO_LIGHTING) != 0;
	t->key = key;
	qp_face_copied++;
	return t;
}

/* ---- per face: its uv corners and texel resolution ---- */
#define MAX_SEG 900
typedef struct {
	int nv;
	fix u[4], v[4];
	int W, H;	/* texels along s and t at the source density (powers of two, 4..256) */
	unsigned key;
	const tcopy *t;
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
	int k;
	unsigned key = ((unsigned)Textures[tmap1].index << 16) ^ (tmap2 ? ((unsigned)Textures[tmap2 & 0x3fff].index | ((unsigned)tmap2 & 0xc000)) : 0) ^ 0x80000000u;
	for (k = 0; k < 4; k++) { int j = k < nv ? k : nv - 1; u[k] = uv[j].u; v[k] = uv[j].v; }
	if (!f->t || f->key != key || f->t->key != key) {
		f->t = tex_get(key, bm);
		if (!f->t) return NULL;
		f->key = key;
		f->nv = 0;	/* size may differ: recompute W, H */
	}
	if (f->nv != nv || memcmp(f->u, u, sizeof(u)) || memcmp(f->v, v, sizeof(v))) {
		int tw = f->t->tw, th = f->t->th;
		double a = uvd(u[0], v[0], u[1], v[1], tw, th), b = uvd(u[3], v[3], u[2], v[2], tw, th);
		f->W = pow2_at_least(a > b ? a : b, 4, 256);
		a = uvd(u[0], v[0], u[3], v[3], tw, th); b = uvd(u[1], v[1], u[2], v[2], tw, th);
		f->H = pow2_at_least(a > b ? a : b, 4, 256);
		f->nv = nv;
		memcpy(f->u, u, sizeof(u)); memcpy(f->v, v, sizeof(v));
		qp_face_built++;
	}
	return f;
}

/* ---- view ---- */
typedef struct { double x, y, z; } v3;
static void project(const v3 *p, float *o);
static double cw2, ch2, scx, scy, offx, offy;	/* canvas half sizes (px), canvas -> 640x480 */
static int clip_set, dcl[4];	/* the device clip (cached) */
static int cx0, cy0, cx1, cy1;	/* the current window on screen (px, exclusive) */
#define NEAR_Z (1.0 / 16)
#define MAX_DEPTH 6
#define MAX_FORCE_DEPTH 10
static double DENSITY = 0.5, DENSITY_TOP = 0.5, DENSITY_LOW = 0.35;	/* -nvdensity D: texels per screen pixel along each axis (0.5: Descent's 320x200 detail at 640x480) */
void qp_face_set_density(double d) { if (d > 0.05) DENSITY = DENSITY_TOP = d; }
/* adaptive density (qpnv.c, per frame): down fast while frames are slow, back up slowly, between
   DENSITY_LOW and the set density; level picks step by powers of two, so the slow climb keeps the
   detail from flickering between levels */
double qp_face_density_sum; long qp_face_density_n;
void qp_face_set_density_low(double d) { if (d > 0.05) DENSITY_LOW = d; }
double qp_face_density(void) { return DENSITY; }
void qp_face_density_adapt(double frame_ms)
{
	double low = DENSITY_LOW < DENSITY_TOP ? DENSITY_LOW : DENSITY_TOP;
	if (frame_ms > 45.0) DENSITY -= frame_ms > 70.0 ? 0.05 : 0.02;	/* under 22 fps: down */
	else if (frame_ms < 35.0) DENSITY += 0.002;	/* over 28 fps: back up, ~1.5 s from floor to top at 30 fps */
	if (DENSITY < low) DENSITY = low;
	if (DENSITY > DENSITY_TOP) DENSITY = DENSITY_TOP;
	qp_face_density_sum += DENSITY; qp_face_density_n++;
}
static double depth_ratio = 1.5;	/* -nvdepth R */
#define GROW 0.5
#define FLAT_PX 0.4
void qp_face_set_depth_ratio(double r) { if (r > 1.0) depth_ratio = r; }

/* the current clip on the device (cached; the device's clip resets every frame) */
static void set_clip(int x0, int y0, int x1, int y1)
{
	if (clip_set && x0 == dcl[0] && y0 == dcl[1] && x1 == dcl[2] && y1 == dcl[3]) return;
	nvd_clip(x0, y0, x1, y1);
	dcl[0] = x0; dcl[1] = y0; dcl[2] = x1; dcl[3] = y1; clip_set = 1;
}

/* where the current canvas lands on the game screen (320x200 px): a canvas inside the screen buffer
   by its address; an off-screen render buffer (cockpit, letterbox / death view) by its sub-canvas
   position, which is where GAME.C copies it (gr_bm_ubitblt to bm_x, bm_y). The cockpits' gr_ibitblt
   copies the buffer from its 0,0 onto the hole, whose top left is the hole's (minx, miny) on screen
   (init_cockpit, d1patches.py: qp_cockpit_hole). The full cockpit's hole starts at 0,0; the rear view
   cockpit's lower down, where the 3D was drawn at 0,0 (the top half), the hole showing old buffers. */
extern grs_canvas VR_render_sub_buffer[2];	/* GAME.C */
static int hole_x, hole_y;
void qp_cockpit_hole(int x, int y) { hole_x = x; hole_y = y; }
void qp_canvas_origin_of(grs_canvas *cv, int *ox, int *oy)
{
	unsigned char *base = qp_screen_base();
	grs_bitmap *b = &cv->cv_bitmap;
	int off = (int)(b->bm_data - base);
	if (base && off >= 0 && off < qp_screen_w * qp_screen_h && b->bm_rowsize == qp_screen_w) { *ox = off % qp_screen_w; *oy = off / qp_screen_w; }
	else {
		*ox = b->bm_x; *oy = b->bm_y;
		if (b->bm_data == VR_render_sub_buffer[0].cv_bitmap.bm_data) { *ox += hole_x; *oy += hole_y; }	/* through gr_ibitblt */
	}
}
void qp_canvas_origin(int *ox, int *oy) { qp_canvas_origin_of(grd_curcanv, ox, oy); }

/* canvas -> 640x480 mapping for the current canvas; clip to the canvas rectangle in canvas px
   (inclusive), or the whole canvas when l > r */
static double wl, wt, wr, wb;	/* window in canvas px, edges (exclusive right / bottom) */
static int clear_left, cleared_frame = -1, clear_req, clr[4];
static int saw3d[4];
extern int qp_over_on;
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
	saw3d[0] = ox; saw3d[1] = oy; saw3d[2] = b->bm_w; saw3d[3] = b->bm_h;
	if (qp_over_on) clear_left = 0;	/* the 2D layer uploads what is outside the 3D window */
	if (clear_left > 0 && cleared_frame != nv_frame) {	/* until the 2D overlay: black outside the new 3D window (at the flush) */
		clr[0] = rnd(ox * scx); clr[1] = rnd(oy * scy); clr[2] = rnd((ox + b->bm_w) * scx); clr[3] = rnd((oy + b->bm_h) * scy);
		cleared_frame = nv_frame; clear_left--; clear_req = 1;
	}
	if (l > r || t > bt) { l = 0; t = 0; r = b->bm_w - 1; bt = b->bm_h - 1; }
	if (l < 0) l = 0;
	if (t < 0) t = 0;
	if (r > b->bm_w - 1) r = b->bm_w - 1;
	if (bt > b->bm_h - 1) bt = b->bm_h - 1;
	wl = l; wt = t; wr = r + 1; wb = bt + 1;
	cx0 = rnd((ox + wl) * scx); cy0 = rnd((oy + wt) * scy); cx1 = rnd((ox + wr) * scx); cy1 = rnd((oy + wb) * scy);
	if (cx0 < 0) cx0 = 0;
	if (cy0 < 0) cy0 = 0;
	if (cx1 > nvd_width()) cx1 = nvd_width();
	if (cy1 > nvd_height()) cy1 = nvd_height();
}
void qp_face_newframe(void) { clip_set = 0; saw3d[2] = 0; tc_frame++; }


/* ======== the recorded frame ========
   Faces and Parallax-clipped polygons (objects, through qpnv.c) are recorded in Parallax's order.
   At the flip (qp_face_flush) the faces are cut into patches nearest first, against a coarse map of
   the screen already covered by opaque faces drawn after them (painter's order: what comes later is
   on top), so pieces wholly hidden are never sent and pieces partly hidden are clipped to what
   shows; then everything is sent in Parallax's order. The picture is the same. */
typedef struct {
	v3 c[4];
	double K[4];
	const fface *f;
	double cw2, ch2, offx, offy, scx, scy, wl, wt, wr, wb;
	int clip[4];
	int leaf0, nleaf;
} rface;
typedef struct { float p[3][2]; unsigned col; int clip[4]; } rtri;
typedef struct { nvtexref ref; float p[9][2]; int n, alpha; int clip[4]; } rleaf;
#define MAXREC 4096
#define MAXFACE 1024
#define MAXTRI 4096
#define MAXLEAF 4096
#define ARENA (128 * 1024)
static struct { int kind, i; } Rec[MAXREC];	/* kind 0 face, 1 triangle */
static rface RF[MAXFACE];
static rtri RT[MAXTRI];
static rleaf RL[MAXLEAF];
static u16 Arena[ARENA];
static int nrec, nrf, nrt, nrl, narena;
static int tri_clip[4];
int qp_face_occ;	/* -nvocc: record the frame and drop pieces covered by faces drawn later (Wub: ~3% fewer texels,
			   and sending everything at the end loses the fill / CPU overlap); 0: draw as Parallax hands faces over */
long qp_face_hidden, qp_face_hidden_faces;	/* whole run: pieces / whole faces not sent (covered) */
double qp_face_clipped_px;	/* whole run: bounding area removed by clipping pieces to what shows */
void qp_face_flush(void);

/* the 2D layer (qpover.c); saw3d: this frame's 3D canvas on the 320x200 screen (x, y, w, h; w 0: none) */
void qp_face_saw_3d(int *x, int *y, int *w, int *h) { *x = saw3d[0]; *y = saw3d[1]; *w = saw3d[2]; *h = saw3d[3]; }
void qp_face_clip_canvas(void)	/* sprites: draw in the whole current canvas, in order */
{
	if (qp_face_occ) qp_face_flush();
	view_setup(1, 1, 0, 0);
	set_clip(cx0, cy0, cx1, cy1);
}
void qp_face_clip_none(void) { set_clip(0, 0, nvd_width(), nvd_height()); }
/* RENDER.C's portal clear (Clear_window 2): black over each portal into a segment past the render
   list, in canvas px (inclusive), drawn before the segments as DOS drew it, so walls drawn after cover
   it. Into the canvas (gr_rect) it went to the 2D layer, which lies over the 3D: a near terminal
   portal blacked out the whole 3D window for a frame (Wub 151809 capture, 23.9 s). */
int qp_nv_is_up(void);
long qp_portal_clears;
void qp_portal_clear(int l, int t, int r, int b)
{
	if (!qp_nv_is_up() || !qp_face_on) { gr_rect(l, t, r, b); return; }
	if (qp_face_occ) return;	/* recorded frames: no clear (the faces cover it) */
	view_setup(l, t, r, b);
	if (cx1 <= cx0 || cy1 <= cy0) return;
	set_clip(cx0, cy0, cx1, cy1);
	nvd_rect(cx0, cy0, cx1, cy1, 0);
	qp_portal_clears++;
	{	/* the big ones (these were the black frames): logged, a few */
		static int said;
		grs_bitmap *bm = &grd_curcanv->cv_bitmap;
		double share = (double)(r - l + 1) * (b - t + 1) / ((double)bm->bm_w * bm->bm_h);
		if (share > 0.5 && said < 6) { said++; fprintf(stderr, "qpface: frame %d: portal clear over %.0f%% of the 3D window (now under the walls)\n", nv_frame, share * 100.0); }
	}
}
void qp_face_window(int *o) { o[0] = cx0; o[1] = cy0; o[2] = cx1; o[3] = cy1; }	/* the current window (screen px, exclusive) */

/* qpnv.c draws Parallax-clipped polygons (objects) in the whole canvas */
void qp_face_canvas_clip(void)
{
	view_setup(1, 1, 0, 0);
	tri_clip[0] = cx0; tri_clip[1] = cy0; tri_clip[2] = cx1; tri_clip[3] = cy1;
}
void qp_face_tri(const float (*p)[2], unsigned col)
{
	rtri *t;
	if (!qp_face_occ) { set_clip(tri_clip[0], tri_clip[1], tri_clip[2], tri_clip[3]); nvd_tri(p, col); return; }
	if (nrt >= MAXTRI || nrec >= MAXREC) qp_face_flush();
	t = &RT[nrt];
	memcpy(t->p, p, sizeof(t->p)); t->col = col; memcpy(t->clip, tri_clip, sizeof(t->clip));
	Rec[nrec].kind = 1; Rec[nrec].i = nrt++; nrec++;
}

/* ---- coverage: 8x8-pixel blocks of the 640x480 frame, a bit per block ---- */
#define CB 8
#define CW (640 / CB)
#define CH (480 / CB)
static unsigned Cov[CH][(CW + 31) / 32];
static int covered(int bx, int by) { return (Cov[by][bx >> 5] >> (bx & 31)) & 1; }
/* blocks touching [x0,x1) x [y0,y1) (screen px, within the frame): all covered -> 0; else 1 and the
   bounding box of the uncovered ones (in px) */
static int uncovered_box(int x0, int y0, int x1, int y1, int *o)
{
	int bx0 = x0 / CB, by0 = y0 / CB, bx1 = (x1 - 1) / CB, by1 = (y1 - 1) / CB, bx, by, ux0 = CW, uy0 = CH, ux1 = -1, uy1 = -1;
	if (x1 <= x0 || y1 <= y0) return 0;
	if (!qp_face_occ) { o[0] = x0; o[1] = y0; o[2] = x1; o[3] = y1; return 1; }	/* the map is empty without
		   -nvocc, so the scan's answer is the box itself: up to ~3000 block tests per piece saved */
	for (by = by0; by <= by1; by++)
		for (bx = bx0; bx <= bx1; bx++)
			if (!covered(bx, by)) {
				if (bx < ux0) ux0 = bx;
				if (bx > ux1) ux1 = bx;
				if (by < uy0) uy0 = by;
				if (by > uy1) uy1 = by;
			}
	if (ux1 < 0) return 0;
	o[0] = ux0 * CB; o[1] = uy0 * CB; o[2] = (ux1 + 1) * CB; o[3] = (uy1 + 1) * CB;
	if (o[0] < x0) o[0] = x0;
	if (o[1] < y0) o[1] = y0;
	if (o[2] > x1) o[2] = x1;
	if (o[3] > y1) o[3] = y1;
	return 1;
}
/* x range of a convex polygon on row y; 0 if the row misses it */
static int span_at(const float (*q)[2], int n, double y, double *l, double *r)
{
	int k, hit = 0;
	*l = 1e9; *r = -1e9;
	for (k = 0; k < n; k++) {
		const float *a = q[k], *b = q[(k + 1) % n];
		double ya = a[1], yb = b[1], x;
		if ((y < ya && y < yb) || (y > ya && y > yb)) continue;
		x = ya == yb ? a[0] : a[0] + (b[0] - a[0]) * (y - ya) / (yb - ya);
		if (ya == yb) { if (b[0] < *l) *l = b[0]; if (b[0] > *r) *r = b[0]; }
		if (x < *l) *l = x;
		if (x > *r) *r = x;
		hit = 1;
	}
	return hit;
}
/* mark the blocks wholly inside the face (clipped to the near plane) and inside its clip rectangle */
static void cover_face(const rface *rf)
{
	v3 in[8], out[8];
	float q[8][2];
	int n = 4, m = 0, k, by, bx;
	for (k = 0; k < 4; k++) in[k] = rf->c[k];
	for (k = 0; k < n; k++) {	/* Sutherland-Hodgman against z >= NEAR_Z */
		const v3 *a = &in[k], *b = &in[(k + 1) % n];
		int ia = a->z >= NEAR_Z, ib = b->z >= NEAR_Z;
		if (ia) out[m++] = *a;
		if (ia != ib) {
			double t = (NEAR_Z - a->z) / (b->z - a->z);
			out[m].x = a->x + (b->x - a->x) * t; out[m].y = a->y + (b->y - a->y) * t; out[m].z = NEAR_Z; m++;
		}
	}
	if (m < 3) return;
	for (k = 0; k < m; k++) project(&out[k], q[k]);
	for (by = rf->clip[1] / CB; by < CH && by * CB < rf->clip[3]; by++) {
		double ya = by * CB, yb = ya + CB, l0, r0, l1, r1, L, R;
		if (ya < rf->clip[1] || yb > rf->clip[3]) continue;
		if (!span_at((const float (*)[2])q, m, ya, &l0, &r0) || !span_at((const float (*)[2])q, m, yb, &l1, &r1)) continue;
		L = l0 > l1 ? l0 : l1; R = r0 < r1 ? r0 : r1;	/* convex: the band's inner span is at its ends */
		if (L < rf->clip[0]) L = rf->clip[0];
		if (R > rf->clip[2]) R = rf->clip[2];
		for (bx = (int)ceil(L / CB); (bx + 1) * CB <= R && bx < CW; bx++)
			if (bx >= 0) Cov[by][bx >> 5] |= 1u << (bx & 31);
	}
}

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

/* ---- the face being emitted as a 3x3 grid in view space (index col * 3 + row; col along s, row
   along t), the quadratic surface through it: the NV1's QTex patch passes through its 9 points the
   same way (Lagrange basis), so a leaf is that surface's own sub-grid. Flat faces: the bilinear
   grid of their corners, where this reproduces the linear subdivision exactly. ---- */
static v3 M[9];
/* the surface in power form, PPK[s power][t power][x y z], made when first needed for a curved M: the
   Lagrange basis 2s^2-3s+1, -4s^2+4s, 2s^2-s multiplied out (Wub 230327: the grid stage was 7 ms a
   frame; this is 8 multiply-adds a coordinate instead of ~50 operations) */
static double PK[3][3][3];
static int Kok;
static int M_flat;
static void make_K(void)
{
	int d, i, l;
	for (d = 0; d < 3; d++) {
		double A[3][3];	/* A[i][l]: column i (s) as a polynomial in t */
		for (i = 0; i < 3; i++) {
			const double *m0 = &M[i * 3 + 0].x, *m1 = &M[i * 3 + 1].x, *m2 = &M[i * 3 + 2].x;
			A[i][0] = m0[d];
			A[i][1] = -3.0 * m0[d] + 4.0 * m1[d] - m2[d];
			A[i][2] = 2.0 * m0[d] - 4.0 * m1[d] + 2.0 * m2[d];
		}
		for (l = 0; l < 3; l++) {
			PK[0][l][d] = A[0][l];
			PK[1][l][d] = -3.0 * A[0][l] + 4.0 * A[1][l] - A[2][l];
			PK[2][l][d] = 2.0 * A[0][l] - 4.0 * A[1][l] + 2.0 * A[2][l];
		}
	}
	Kok = 1;
}	/* M is the bilinear grid of its corners (set_flat_M): evalM is bilinear and a piece's
	   projected grid follows from its projected corners (emit) */
int qp_face_fastgrid = 1;	/* -nvslowgrid: 0 */
long qp_face_fast_leaves;
static void set_flat_M(const v3 *c)
{
	M_flat = 1; Kok = 0;
	M[0] = c[0]; M[6] = c[1]; M[8] = c[2]; M[2] = c[3];
	mid(&M[3], &c[0], &c[1]); mid(&M[5], &c[3], &c[2]); mid(&M[1], &c[0], &c[3]); mid(&M[7], &c[1], &c[2]);
	mid(&M[4], &M[3], &M[5]);
}
static void lag(double s, double *b) { b[0] = 2.0 * (s - 0.5) * (s - 1.0); b[1] = -4.0 * s * (s - 1.0); b[2] = 2.0 * s * (s - 0.5); }
static void evalM(double s, double t, v3 *o)
{
	double bs[3], bt[3];
	int i, j;
	if (M_flat) {	/* bilinear: the same values, 4 terms */
		double a = (1 - s) * (1 - t), b = s * (1 - t), c = s * t, d = (1 - s) * t;
		o->x = a * M[0].x + b * M[6].x + c * M[8].x + d * M[2].x;
		o->y = a * M[0].y + b * M[6].y + c * M[8].y + d * M[2].y;
		o->z = a * M[0].z + b * M[6].z + c * M[8].z + d * M[2].z;
		return;
	}
	if (!Kok) make_K();
	(void)bs; (void)bt; (void)i; (void)j;
	{
		double q0x = PK[0][0][0] + t * (PK[0][1][0] + t * PK[0][2][0]), q1x = PK[1][0][0] + t * (PK[1][1][0] + t * PK[1][2][0]), q2x = PK[2][0][0] + t * (PK[2][1][0] + t * PK[2][2][0]);
		double q0y = PK[0][0][1] + t * (PK[0][1][1] + t * PK[0][2][1]), q1y = PK[1][0][1] + t * (PK[1][1][1] + t * PK[1][2][1]), q2y = PK[2][0][1] + t * (PK[2][1][1] + t * PK[2][2][1]);
		double q0z = PK[0][0][2] + t * (PK[0][1][2] + t * PK[0][2][2]), q1z = PK[1][0][2] + t * (PK[1][1][2] + t * PK[1][2][2]), q2z = PK[2][0][2] + t * (PK[2][1][2] + t * PK[2][2][2]);
		o->x = q0x + s * (q1x + s * q2x); o->y = q0y + s * (q1y + s * q2y); o->z = q0z + s * (q1z + s * q2z);
	}
}
/* the 3x3 grid over [s0,s1] x [t0,t1] (index col * 3 + row): the t polynomials once per row */
static void grid9(double s0, double s1, double t0, double t1, v3 *g)
{
	double sv[3], tv[3];
	int r, c;
	if (M_flat) {
		for (c = 0; c < 3; c++) for (r = 0; r < 3; r++) evalM(s0 + (s1 - s0) * c * 0.5, t0 + (t1 - t0) * r * 0.5, &g[c * 3 + r]);
		return;
	}
	if (!Kok) make_K();
	sv[0] = s0; sv[1] = (s0 + s1) * 0.5; sv[2] = s1; tv[0] = t0; tv[1] = (t0 + t1) * 0.5; tv[2] = t1;
	for (r = 0; r < 3; r++) {
		double t = tv[r], q[3][3];
		int k, d;
		for (k = 0; k < 3; k++) for (d = 0; d < 3; d++) q[k][d] = PK[k][0][d] + t * (PK[k][1][d] + t * PK[k][2][d]);
		for (c = 0; c < 3; c++) {
			double S = sv[c];
			g[c * 3 + r].x = q[0][0] + S * (q[1][0] + S * q[2][0]);
			g[c * 3 + r].y = q[0][1] + S * (q[1][1] + S * q[2][1]);
			g[c * 3 + r].z = q[0][2] + S * (q[1][2] + S * q[2][2]);
		}
	}
}

/* ---- curved mine sides (the old native renderer's, src/nr.c): where two panels meet at under
   curve_deg the edge between them bends onto a smooth curve through the neighbouring edges (Hermite
   midpoint, tangents through the neighbours; symmetric, so both sides of an edge agree). Straight
   runs and real corners stay as they are. Visual only: collision is Parallax's flat sides. ---- */
int qp_face_curves = 1;	/* -nvflatwalls: 0 */
static double curve_deg = 30.0;	/* -nvcurvedeg D. L1: the round room by the energy centre turns 22-26 deg a panel; real corners are 41-46 */
void qp_face_set_curve_deg(double d) { if (d >= 0 && d < 90) curve_deg = d; }
long qp_face_curved, qp_face_curve_mismatch, qp_face_curve_flat;	/* + curved sides drawn flat (bend under half a pixel) */	/* whole run: curved sides drawn; sides whose corners were not in side order */
#define ADJ 24
static int *Adj, *NAdj, adj_level = -1, adj_nseg = -1, adj_nvert;
typedef struct { double x, y, z; } d3;
static d3 *EdgeMid;	/* per side (seg * 6 + side) * 4 edges: 01, 32, 03, 12 */
static unsigned char *EdgeOk;
static d3 vtx(int v) { d3 r; r.x = Vertices[v].x / 65536.0; r.y = Vertices[v].y / 65536.0; r.z = Vertices[v].z / 65536.0; return r; }
static d3 dsub(d3 a, d3 b) { d3 r; r.x = a.x - b.x; r.y = a.y - b.y; r.z = a.z - b.z; return r; }
static d3 dadd(d3 a, d3 b) { d3 r; r.x = a.x + b.x; r.y = a.y + b.y; r.z = a.z + b.z; return r; }
static d3 dsc(d3 a, double k) { d3 r; r.x = a.x * k; r.y = a.y * k; r.z = a.z * k; return r; }
static double ddot(d3 a, d3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static double dmag(d3 a) { return sqrt(ddot(a, a)); }
static d3 dnorm(d3 a) { double m = dmag(a); return m > 1e-9 ? dsc(a, 1.0 / m) : a; }
static void add_adj(int a, int b)
{
	int k;
	for (k = 0; k < NAdj[a]; k++) if (Adj[a * ADJ + k] == b) return;
	if (NAdj[a] < ADJ) Adj[a * ADJ + NAdj[a]++] = b;
}
static int curves_ready(void)
{
	int sg, sd, k;
	if (Adj && adj_level == Current_level_num && adj_nseg == Num_segments) return 1;
	if (Num_segments < 1 || Num_segments > MAX_SEG || Highest_vertex_index < 1) return 0;
	free(Adj); free(NAdj); free(EdgeMid); free(EdgeOk);
	adj_nvert = Highest_vertex_index + 1;
	Adj = (int *)qp_alloc(adj_nvert * ADJ * sizeof(int));
	NAdj = (int *)qp_alloc(adj_nvert * sizeof(int));
	EdgeMid = (d3 *)qp_alloc(MAX_SEG * 6 * 4 * sizeof(d3));
	EdgeOk = (unsigned char *)qp_alloc(MAX_SEG * 6);
	for (sg = 0; sg < Num_segments; sg++)
		for (sd = 0; sd < 6; sd++)
			for (k = 0; k < 4; k++) {
				int a = Segments[sg].verts[Side_to_verts[sd][k]], b = Segments[sg].verts[Side_to_verts[sd][(k + 1) & 3]];
				if (a == b || a < 0 || b < 0 || a >= adj_nvert || b >= adj_nvert) continue;
				add_adj(a, b); add_adj(b, a);
			}
	adj_level = Current_level_num; adj_nseg = Num_segments;
	return 1;
}
static d3 edge_mid(int A, int B)
{
	d3 a = vtx(A), b = vtx(B), ab = dsub(b, a), ta, tb, m;
	double len = dmag(ab), cmin = cos(curve_deg * 3.14159265358979 / 180.0), best;
	int k, haveA = 0, haveB = 0;
	m = dsc(dadd(a, b), 0.5);
	if (len < 1e-6) return m;
	ab = dsc(ab, 1.0 / len);
	best = cmin;
	for (k = 0; k < NAdj[A]; k++) {	/* Z - A - B */
		int z = Adj[A * ADJ + k];
		d3 dz;
		double cs;
		if (z == B) continue;
		dz = dsub(a, vtx(z));
		if (dmag(dz) < 1e-6) continue;
		cs = ddot(dnorm(dz), ab);
		if (cs >= best) { best = cs; ta = dnorm(dsub(b, vtx(z))); haveA = 1; }
	}
	best = cmin;
	for (k = 0; k < NAdj[B]; k++) {	/* A - B - C */
		int cc = Adj[B * ADJ + k];
		d3 dc;
		double cs;
		if (cc == A) continue;
		dc = dsub(vtx(cc), b);
		if (dmag(dc) < 1e-6) continue;
		cs = ddot(dnorm(dc), ab);
		if (cs >= best) { best = cs; tb = dnorm(dsub(vtx(cc), a)); haveB = 1; }
	}
	if (!haveA && !haveB) return m;
	if (haveA) ta = dsc(ta, len);
	if (haveB) tb = dsc(tb, len);
	if (!haveA) ta = dsub(dsc(dsub(b, a), 2.0), tb);	/* parabola: tA + tB = 2 (B - A) */
	if (!haveB) tb = dsub(dsc(dsub(b, a), 2.0), ta);
	return dadd(m, dsc(dsub(ta, tb), 0.125));	/* Hermite at 1/2 */
}
static void to_view(d3 w, v3 *o)
{
	g3s_point pt;
	vms_vector v;
	v.x = (fix)floor(w.x * 65536.0 + 0.5); v.y = (fix)floor(w.y * 65536.0 + 0.5); v.z = (fix)floor(w.z * 65536.0 + 0.5);
	g3_rotate_point(&pt, &v);
	o->x = pt.x / 65536.0; o->y = pt.y / 65536.0; o->z = pt.z / 65536.0;
}
/* the side's grid: corners as Parallax rotated them, edge midpoints on the curves; 0 = flat */
static int curved_M(int seg, int side, const v3 *c)
{
	int k, v[4], idx = seg * 6 + side, bent = 0;
	d3 *em;
	if (!qp_face_curves || !curves_ready() || seg < 0 || seg >= Num_segments) return 0;
	for (k = 0; k < 4; k++) { v[k] = Segments[seg].verts[Side_to_verts[side][k]]; if (v[k] < 0 || v[k] >= adj_nvert) return 0; }
	em = &EdgeMid[idx * 4];
	if (!EdgeOk[idx]) {
		em[0] = edge_mid(v[0], v[1]); em[1] = edge_mid(v[3], v[2]); em[2] = edge_mid(v[0], v[3]); em[3] = edge_mid(v[1], v[2]);
		EdgeOk[idx] = 1;
		{	/* flat after all (every edge midpoint on its chord): mark 2 */
			d3 c0 = vtx(v[0]), c1 = vtx(v[1]), c2 = vtx(v[2]), c3 = vtx(v[3]);
			double e = dmag(dsub(em[0], dsc(dadd(c0, c1), 0.5))) + dmag(dsub(em[1], dsc(dadd(c3, c2), 0.5)))
				+ dmag(dsub(em[2], dsc(dadd(c0, c3), 0.5))) + dmag(dsub(em[3], dsc(dadd(c1, c2), 0.5)));
			if (e < 0.01) EdgeOk[idx] = 2;
		}
	}
	if (EdgeOk[idx] == 2 || EdgeOk[idx] == 4) return 0;
	if (EdgeOk[idx] == 1) {	/* once per side: the corners we are handed must be its vertices in Side_to_verts order */
		v3 a, b;
		to_view(vtx(v[0]), &a); to_view(vtx(v[2]), &b);
		if (fabs(a.x - c[0].x) + fabs(a.y - c[0].y) + fabs(a.z - c[0].z) > 0.05
		 || fabs(b.x - c[2].x) + fabs(b.y - c[2].y) + fabs(b.z - c[2].z) > 0.05) { qp_face_curve_mismatch++; EdgeOk[idx] = 4; return 0; }
		EdgeOk[idx] = 3;
	}
	M_flat = 0; Kok = 0;
	M[0] = c[0]; M[6] = c[1]; M[8] = c[2]; M[2] = c[3];
	to_view(em[0], &M[3]); to_view(em[1], &M[5]); to_view(em[2], &M[1]); to_view(em[3], &M[7]);
	for (k = 0; k < 1; k++) {	/* centre: the edges' midpoints doubled minus the corners (bilinear-consistent) */
		M[4].x = (M[1].x + M[3].x + M[5].x + M[7].x) * 0.5 - (M[0].x + M[2].x + M[6].x + M[8].x) * 0.25;
		M[4].y = (M[1].y + M[3].y + M[5].y + M[7].y) * 0.5 - (M[0].y + M[2].y + M[6].y + M[8].y) * 0.25;
		M[4].z = (M[1].z + M[3].z + M[5].z + M[7].z) * 0.5 - (M[0].z + M[2].z + M[6].z + M[8].z) * 0.25;
	}
	{	/* the bend on screen: each edge midpoint's distance from its chord's (the centre's is at most
		   twice the largest), over the nearest corner's depth; under half a pixel the side is drawn flat
		   (the fast grid; Wub 230327: the grid stage, mostly curved sides, was 7 ms a frame) */
		double dev = 0, zmin = c[0].z, f = cw2 * scx > ch2 * scy ? cw2 * scx : ch2 * scy, e;
		static const int EM[4][3] = { { 3, 0, 6 }, { 5, 2, 8 }, { 1, 0, 2 }, { 7, 6, 8 } };
		for (k = 1; k < 4; k++) if (c[k].z < zmin) zmin = c[k].z;
		for (k = 0; k < 4; k++) {
			const v3 *m = &M[EM[k][0]], *a = &M[EM[k][1]], *b = &M[EM[k][2]];
			double dx = m->x - (a->x + b->x) * 0.5, dy = m->y - (a->y + b->y) * 0.5, dz = m->z - (a->z + b->z) * 0.5;
			e = dx * dx + dy * dy + dz * dz;
			if (e > dev) dev = e;
		}
		dev = 2.0 * sqrt(dev);
		if (zmin > NEAR_Z && dev * f < 0.5 * zmin) { qp_face_curve_flat++; return 0; }
	}
	bent = 1;
	qp_face_curved++;
	return bent;
}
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
static double level_slack = 0.71;	/* nearest level (Wub 20261128-163230: 1.0 = 19.1 fps, 0.71 = 21.7 fps) */	/* -nvlevel F: take the next level down while it keeps >= want * F texels */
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

/* the bilinear uv of the face at (s, t), in 16.16 source texels: U = A + B s + C t + D s t */
static void uv_coef(const fix *u, int tw, double *A, double *B, double *C, double *D)
{
	*A = (double)u[0] * tw; *B = (double)(u[1] - u[0]) * tw; *C = (double)(u[3] - u[0]) * tw; *D = (double)(u[0] - u[1] + u[2] - u[3]) * tw;
}

static void lit_ref(double s0, double s1, double t0, double t1, int li, int lj, nvtexref *r)
{
	int ns = rnd((s1 - s0) * F->W), nt = rnd((t1 - t0) * F->H);
	double sB, tB, sA, tA, A, B, C, D;
	const tcopy *tc = F->t;
	memset(r, 0, sizeof(*r));
	r->w = ns >> li; r->h = nt >> lj;
	sB = (s1 - s0) / r->w; tB = (t1 - t0) / r->h; sA = s0 + 0.5 * sB; tA = t0 + 0.5 * tB;	/* texel centres */
	r->uvtex = tc->tex; r->sh = tc->sh; r->um = tc->tw - 1; r->vm = tc->th - 1;
	uv_coef(F->u, tc->tw, &A, &B, &C, &D);
	r->u0 = rnd(A + C * tA + (B + D * tA) * sA); r->uy = rnd(tB * (C + D * sA)); r->ux = rnd((B + D * tA) * sB); r->uxy = rnd(D * tB * sB);
	uv_coef(F->v, tc->th, &A, &B, &C, &D);
	r->v0 = rnd(A + C * tA + (B + D * tA) * sA); r->vy = rnd(tB * (C + D * sA)); r->vx = rnd((B + D * tA) * sB); r->vxy = rnd(D * tB * sB);
	r->cut = tc->alpha;
	if (tc->nolight) { r->pal = Raw555; return; }
	r->pal = FadePad[1];
	{	/* L(s,t) = k0 + (k1-k0) s + (k3-k0) t + D s t at texel centres */
		double L = K[0] - K[1] + K[2] - K[3];
		r->la = rnd(K[0] + (K[1] - K[0]) * sA + (K[3] - K[0]) * tA + L * sA * tA);
		r->lb = rnd(((K[1] - K[0]) + L * tA) * sB);
		r->lc = rnd(((K[3] - K[0]) + L * sA) * tB);
		r->ld = rnd(L * sB * tB);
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
		for (x = 0; x < TW; x++) {
			double s = s0 + (x + 0.5) * (s1 - s0) / TW, l, uu, vv;
			const tcopy *tc = F->t;
			int i, row;
			u16 c;
			uu = ((1 - s) * (1 - t) * F->u[0] + s * (1 - t) * F->u[1] + s * t * F->u[2] + (1 - s) * t * F->u[3]) / 65536.0 * tc->tw;
			vv = ((1 - s) * (1 - t) * F->v[0] + s * (1 - t) * F->v[1] + s * t * F->v[2] + (1 - s) * t * F->v[3]) / 65536.0 * tc->th;
			i = tc->tex[(((int)floor(vv) & (tc->th - 1)) << tc->sh) | ((int)floor(uu) & (tc->tw - 1))];
			l = K[0] * (1 - s) * (1 - t) + K[1] * s * (1 - t) + K[2] * s * t + K[3] * (1 - s) * t;
			row = (int)(l / 65536.0);
			if (row < 0) row = 0;
			if (row > 31) row = 31;
			c = F->t->nolight ? Raw555[i] : FadePad[row + 1][i];
			tiny[y * TW + x] = (u16)(F->t->alpha ? (i == 255 ? 0 : (c | 0x8000)) : c);
		}
	}
	memset(r, 0, sizeof(*r));
	if (narena + TW * TH > ARENA) { r->w = 0; qp_face_arena_full++; return; }	/* full: the piece is dropped */
	memcpy(Arena + narena, tiny, TW * TH * sizeof(u16));
	r->p = Arena + narena; r->pitch = TW; r->w = TW; r->h = TH; r->copy = 1;
	narena += TW * TH;
}

static int lclip[4];	/* the leaf being emitted: its clip (the part of the window it may show in) */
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
	if (qp_face_nosubmit || ref->w <= 0) return;
	if (!qp_face_occ) { set_clip(lclip[0], lclip[1], lclip[2], lclip[3]); nvd_patch(ref, p, n, alpha); return; }
	if (nrl >= MAXLEAF) return;
	{
		rleaf *L = &RL[nrl++];
		L->ref = *ref; memcpy(L->p, p, n * 2 * sizeof(float)); L->n = n; L->alpha = alpha; memcpy(L->clip, lclip, sizeof(L->clip));
	}
}

/* a trim (split of a piece mostly outside the window) costs ~2 more pieces of CPU work (Wub 230327:
   ~25-35 us) and saves streaming the texels of the part that does not show (0.107 us each): only when
   the texels it saves (estimated from the piece's screen size and level) exceed trim_tex */
static double trim_tex = 300.0;	/* -nvtrimtex N (0: trim whenever mostly outside, as before) */
void qp_face_set_trim_tex(double n) { trim_tex = n >= 0 ? n : 0; }
long qp_face_trims_skipped;
static int trim_pays(const float (*p)[2], int ns, int nt, double shown, double box)
{
	double ls = len2d(p[0], p[6]), lt = len2d(p[0], p[2]), l, ws, wt;
	if (trim_tex <= 0) return 1;
	l = len2d(p[2], p[8]); if (l > ls) ls = l;
	l = len2d(p[6], p[8]); if (l > lt) lt = l;
	ws = ls * DENSITY; if (ws > ns) ws = ns;
	wt = lt * DENSITY; if (wt > nt) wt = nt;
	if (ws * wt * (1.0 - shown / box) > trim_tex) return 1;
	qp_face_trims_skipped++;
	return 0;
}
static double ratio(double a, double b) { return a > b ? a / b : b / a; }
static double split_waste = 3000.0;	/* -nvwaste PX: bounding-box px a split must save (0: no box splits) */
void qp_face_set_waste(double px) { split_waste = px > 0 ? px : 1e18; }
long qp_face_boxsplits;
/* bounding box (clipped to cl) of grid points k0..k1-1; rows: bit mask of rows (k % 3) taken, 1 = all */
static double box_area(const float (*p)[2], int k0, int k1, int rows, const int *cl)
{
	double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
	int k;
	for (k = k0; k < k1; k++) {
		if (rows != 1 && !((rows >> (k % 3)) & 1)) continue;
		if (p[k][0] < x0) x0 = p[k][0];
		if (p[k][0] > x1) x1 = p[k][0];
		if (p[k][1] < y0) y0 = p[k][1];
		if (p[k][1] > y1) y1 = p[k][1];
	}
	if (x0 < cl[0]) x0 = cl[0];
	if (y0 < cl[1]) y0 = cl[1];
	if (x1 > cl[2]) x1 = cl[2];
	if (y1 > cl[3]) y1 = cl[3];
	return x1 > x0 && y1 > y0 ? (x1 - x0) * (y1 - y0) : 0;
}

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
		if (bad && depth >= MAX_FORCE_DEPTH) {	/* the last split of a piece through the near plane: a sliver at
			   the eye. Drawn with the corners behind pinned to the near plane (project() clamps z) if that
			   lands in the card's range, not dropped (Wub 151809 / 155455: holes flying into walls) */
			grid9(s0, s1, t0, t1, g);
			for (k = 0; k < 9; k++) project(&g[k], p[k]);
			projected = 1; bad = 0;
			for (k = 0; k < 9 && !bad; k++)
				if (p[k][0] < -2000.0f || p[k][0] > 2000.0f || p[k][1] < -2000.0f || p[k][1] > 2000.0f) bad = 1;
			if (!bad) qp_face_near_pinned++;
		}
		if (!bad && !projected && M_flat && qp_face_fastgrid) {
			/* flat: the grid's points are bilinear midpoints of the corners, and under perspective the
			   projection of a point a fraction w along A..B in view space is (pA zA (1-w) + pB zB w) /
			   (zA (1-w) + zB w): exact from the 4 projected corners (the screen map is affine after
			   the divide), no 9-point evaluation */
			static const int G[4] = { 0, 6, 8, 2 };	/* corner k -> grid index */
			double z0 = c[0].z, z1 = c[1].z, z2 = c[2].z, z3 = c[3].z, w;
			for (k = 0; k < 4; k++) project(&c[k], p[G[k]]);
			w = 1.0 / (z0 + z1); p[3][0] = (float)((p[0][0] * z0 + p[6][0] * z1) * w); p[3][1] = (float)((p[0][1] * z0 + p[6][1] * z1) * w);
			w = 1.0 / (z3 + z2); p[5][0] = (float)((p[2][0] * z3 + p[8][0] * z2) * w); p[5][1] = (float)((p[2][1] * z3 + p[8][1] * z2) * w);
			w = 1.0 / (z0 + z3); p[1][0] = (float)((p[0][0] * z0 + p[2][0] * z3) * w); p[1][1] = (float)((p[0][1] * z0 + p[2][1] * z3) * w);
			w = 1.0 / (z1 + z2); p[7][0] = (float)((p[6][0] * z1 + p[8][0] * z2) * w); p[7][1] = (float)((p[6][1] * z1 + p[8][1] * z2) * w);
			w = 1.0 / (z0 + z1 + z2 + z3);
			p[4][0] = (float)((p[0][0] * z0 + p[6][0] * z1 + p[8][0] * z2 + p[2][0] * z3) * w);
			p[4][1] = (float)((p[0][1] * z0 + p[6][1] * z1 + p[8][1] * z2 + p[2][1] * z3) * w);
			projected = 1;
			qp_face_fast_leaves++;
			for (k = 0; k < 9 && !bad; k++)
				if (p[k][0] < -2000.0f || p[k][0] > 2000.0f || p[k][1] < -2000.0f || p[k][1] > 2000.0f) bad = 1;
		} else if (!bad && !projected) {	/* grid index col * 3 + row: col along s, row along t */
			grid9(s0, s1, t0, t1, g);	/* the face's surface over this leaf's (s, t) range */
			for (k = 0; k < 9; k++) project(&g[k], p[k]);
			projected = 1;
			for (k = 0; k < 9 && !bad; k++)
				if (p[k][0] < -2000.0f || p[k][0] > 2000.0f || p[k][1] < -2000.0f || p[k][1] > 2000.0f) bad = 1;
		}
		LAP(1);
		if (bad) {
			if (depth >= MAX_FORCE_DEPTH) { qp_face_dropped++; return; }
			split_s = split_t = 1;
		} else {	/* what of it can show: inside the window and not covered by faces drawn after it */
			double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9, ix, iy;
			int bx0, by0, bx1, by1, ub[4];
			for (k = 0; k < 9; k++) {
				if (p[k][0] < x0) x0 = p[k][0];
				if (p[k][0] > x1) x1 = p[k][0];
				if (p[k][1] < y0) y0 = p[k][1];
				if (p[k][1] > y1) y1 = p[k][1];
			}
			bx0 = (int)floor(x0 - GROW - 1); by0 = (int)floor(y0 - GROW - 1); bx1 = (int)ceil(x1 + GROW + 1); by1 = (int)ceil(y1 + GROW + 1);
			if (bx0 < cx0) bx0 = cx0;
			if (by0 < cy0) by0 = cy0;
			if (bx1 > cx1) bx1 = cx1;
			if (by1 > cy1) by1 = cy1;
			if (bx1 <= bx0 || by1 <= by0) { qp_face_culled++; return; }
			if (!uncovered_box(bx0, by0, bx1, by1, ub)) { qp_face_hidden++; return; }
			qp_face_clipped_px += (double)(bx1 - bx0) * (by1 - by0) - (double)(ub[2] - ub[0]) * (ub[3] - ub[1]);
			lclip[0] = ub[0]; lclip[1] = ub[1]; lclip[2] = ub[2]; lclip[3] = ub[3];
			ix = ub[2] - ub[0]; iy = ub[3] - ub[1];
			if (depth < MAX_DEPTH && (ns >= 8 || nt >= 8) && (x1 - x0) * (y1 - y0) > 2.0 * ix * iy + 64.0 && trim_pays(p, ns, nt, ix * iy, (x1 - x0) * (y1 - y0))) {	/* mostly hidden or outside: trim */
				double es = len2d(p[0], p[6]) + len2d(p[2], p[8]), et = len2d(p[0], p[2]) + len2d(p[6], p[8]);
				if ((es >= et && ns >= 8) || nt < 8) split_s = 1; else split_t = 1;
				qp_face_trims++;
			} else if (depth < MAX_DEPTH + 2 && (ns >= 8 || nt >= 8)) {
				/* the NV1 fills a patch's bounding box (notes: fill tracks bounding extent): a trapezoid or
				   a slanted piece wastes much of it. ~16.5 ns/px against 5-19 us per extra patch, so cut it
				   where the two halves' boxes save enough */
				double ab = ix * iy, at = 0.5 * fabs((p[6][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[2][0] - p[0][0]) * (p[6][1] - p[0][1]))
					+ 0.5 * fabs((p[6][0] - p[8][0]) * (p[2][1] - p[8][1]) - (p[2][0] - p[8][0]) * (p[6][1] - p[8][1]));
				if (ab - at > split_waste) {
					double as = 1e18, a_t = 1e18;
					if (ns >= 8) as = box_area(p, 0, 6, 1, ub) + box_area(p, 3, 9, 1, ub);	/* columns 0-1 | 1-2 */
					if (nt >= 8) a_t = box_area(p, 0, 9, 0x3, ub) + box_area(p, 0, 9, 0x6, ub);	/* rows 0-1 | 1-2 */
					if (as < a_t && ab - as > split_waste * 0.5) { split_s = 1; qp_face_boxsplits++; }
					else if (a_t <= as && ab - a_t > split_waste * 0.5) { split_t = 1; qp_face_boxsplits++; }
				}
			}
		}
	}
	LAP(projected ? 2 : 1);	/* box and trim tests ran only for projected pieces */
	if (split_s || split_t) {
		v3 ch[4][4];
		double cz[4], cs0[4], cs1[4], ct0[4], ct1[4], sm = (s0 + s1) * 0.5, tm = (t0 + t1) * 0.5;
		int nch, a, b, order[4];
		qp_face_splits++;
		if (split_s && split_t) {
			cs0[0] = s0; cs1[0] = sm; ct0[0] = t0; ct1[0] = tm;
			cs0[1] = sm; cs1[1] = s1; ct0[1] = t0; ct1[1] = tm;
			cs0[2] = sm; cs1[2] = s1; ct0[2] = tm; ct1[2] = t1;
			cs0[3] = s0; cs1[3] = sm; ct0[3] = tm; ct1[3] = t1;
			nch = 4;
		} else if (split_s) {
			cs0[0] = s0; cs1[0] = sm; ct0[0] = t0; ct1[0] = t1;
			cs0[1] = sm; cs1[1] = s1; ct0[1] = t0; ct1[1] = t1;
			nch = 2;
		} else {
			cs0[0] = s0; cs1[0] = s1; ct0[0] = t0; ct1[0] = tm;
			cs0[1] = s0; cs1[1] = s1; ct0[1] = tm; ct1[1] = t1;
			nch = 2;
		}
		if (projected && !M_flat) {	/* the grid this piece just evaluated holds every child corner */
#define GI(sv, tv) (((sv) == s0 ? 0 : (sv) == s1 ? 2 : 1) * 3 + ((tv) == t0 ? 0 : (tv) == t1 ? 2 : 1))
			for (a = 0; a < nch; a++) {
				ch[a][0] = g[GI(cs0[a], ct0[a])]; ch[a][1] = g[GI(cs1[a], ct0[a])];
				ch[a][2] = g[GI(cs1[a], ct1[a])]; ch[a][3] = g[GI(cs0[a], ct1[a])];
			}
#undef GI
		} else
			for (a = 0; a < nch; a++) {	/* corners on the face's surface (flat faces: the old midpoints) */
				evalM(cs0[a], ct0[a], &ch[a][0]); evalM(cs1[a], ct0[a], &ch[a][1]);
				evalM(cs1[a], ct1[a], &ch[a][2]); evalM(cs0[a], ct1[a], &ch[a][3]);
			}
		for (a = 0; a < nch; a++) { cz[a] = ch[a][0].z + ch[a][1].z + ch[a][2].z + ch[a][3].z; order[a] = a; }
		for (a = 0; a < nch; a++)	/* far first */
			for (b = a + 1; b < nch; b++)
				if (cz[order[b]] > cz[order[a]]) { int t = order[a]; order[a] = order[b]; order[b] = t; }
		LAP(3);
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
			LAP(4);
			submit(&ref, (const float (*)[2])q, 4, F->t->alpha);
		} else {
			grow_points(p, 9, GROW);
			LAP(4);
			submit(&ref, (const float (*)[2])p, 9, F->t->alpha);
		}
		LAP(5);
	}
}

/* ---- curved triangulated sides. A side whose corners are not in one plane is two triangles in
   Parallax's mine (SIDE_IS_TRI_02 / TRI_13; GAMESEG.C), unless render_side detriangulates it for this
   view; those came here as triangles and stayed flat, so a round room (L7's sphere) was half curved
   (its planar or detriangulated sides) and half flat. When the side curves (curved_M) and render_side
   is about to draw both its triangles, the first call draws the whole side as its curved quad and the
   second is skipped. Which triangles render_side draws is unchanged: the second's test is Parallax's own
   (the same fixed-point sums, read only). The missing corner is lit as render_face lights it. ---- */
extern vms_vector Viewer_eye;	/* RENDER.C */
extern fix flash_scale, Face_reflectivity;	/* RENDER.C */
extern g3s_point Segment_points[];	/* RENDER.C */
extern fix Dynamic_light[];	/* LIGHTING.C */
extern int Fuelcen_control_center_destroyed;	/* FUELCEN.C */
extern object *Viewer;
fix compute_headlight_light(vms_vector *point, fix face_light);	/* LIGHTING.C */
static int tri_skip = -1;	/* seg * 6 + side whose second triangle is already drawn */
long qp_face_tri_curved;	/* whole run: triangulated sides drawn as one curved quad */
int qp_face_tri_curves = 1;	/* -nvflattris: 0 */
static int tri_pair_curved(int seg, int sdn, const g3s_uvl *uvl_lit, int tmap1, int tmap2, grs_bitmap *bm)
{
	segment *sp = &Segments[seg];
	side *sd = &sp->sides[sdn];
	int t13 = sd->type == SIDE_IS_TRI_13, miss = t13 ? 0 : 3, k, v[4];
	vms_vector tvec, *n2 = &sd->normals[t13 ? 0 : 1];	/* the second triangle's normal */
	const fface *f;
	v3 c[4];
	fix l[4];
	if (sd->type != SIDE_IS_TRI_02 && !t13) return 0;
	vm_vec_normalized_dir(&tvec, &Viewer_eye, &Vertices[sp->verts[Side_to_verts[sdn][t13 ? 1 : 0]]]);	/* as render_side */
	if (vm_vec_dot(&tvec, n2) < 0) return 0;	/* render_side won't draw the second: leave it as it is */
	for (k = 0; k < 4; k++) v[k] = sp->verts[Side_to_verts[sdn][k]];
	for (k = 0; k < 3; k++) l[t13 ? k + 1 : k] = uvl_lit[k].l;	/* the first triangle: TRI_02 0,1,2; TRI_13 1,2,3 */
	{	/* the missing corner, lit as render_face lights the second triangle's */
		fix face_light = fixmul(-vm_vec_dot(&Viewer->orient.fvec, n2), Face_reflectivity), lm = sd->uvls[miss].l;
		if (Fuelcen_control_center_destroyed) lm = fixmul(flash_scale, lm);
		lm += Dynamic_light[v[miss]];
		lm += compute_headlight_light(&Segment_points[v[miss]].p3_vec, face_light);
		if (lm > MAX_LIGHT) lm = MAX_LIGHT;
		l[miss] = lm;
	}
	f = face_get((seg * 6 + sdn) * 3, 4, (const g3s_uvl *)sd->uvls, tmap1, tmap2, bm);	/* the quad's slot */
	if (!f) return 0;
	view_setup(Window_clip_left, Window_clip_top, Window_clip_right, Window_clip_bot);
	for (k = 0; k < 4; k++) {
		g3s_point *pt = &Segment_points[v[k]];
		fix lk = l[k];
		if (lk < 0) lk = 0;
		if (lk > 0xffff) lk = 0xffff;
		K[k] = lk * 32.0;
		c[k].x = pt->x / 65536.0; c[k].y = pt->y / 65536.0; c[k].z = pt->z / 65536.0;
	}
	if (!curved_M(seg, sdn, c)) return 0;	/* flat enough: Parallax's two triangles */
	if (clear_req) {
		int W = nvd_width(), H = nvd_height();
		set_clip(0, 0, W, H);
		nvd_rect(0, 0, W, clr[1], 0);
		nvd_rect(0, clr[3], W, H, 0);
		nvd_rect(0, clr[1], clr[0], clr[3], 0);
		nvd_rect(clr[2], clr[1], W, clr[3], 0);
		clear_req = 0;
	}
	F = f;
	emit(c, 0, 1, 0, 1, 0);
	qp_face_total++; qp_face_tri_curved++;
	tri_skip = seg * 6 + sdn;
	return 1;
}

/* slot: 0 = the side as one quad, 1 / 2 = its first / second triangle */
int qp_face(int seg, int side, int slot, int nv, g3s_point **pl, const g3s_uvl *uvl_static, const g3s_uvl *uvl_lit,
	int tmap1, int tmap2, grs_bitmap *bm)
{
	const fface *f;
	v3 c[4];
	int k;
	double t0 = nvd_rdtsc();
	fp_last = t0;
	if (!qp_face_on || (nv != 3 && nv != 4) || seg < 0 || seg >= MAX_SEG) return 0;
	if (!Faces) Faces = (fface *)qp_alloc(MAX_SEG * 18 * sizeof(fface));
	palette_check();
	{	/* curved triangulated sides (above) */
		int skip = slot == 2 && tri_skip == seg * 6 + side;
		tri_skip = -1;
		if (skip) return 1;	/* drawn with the first triangle */
		if (slot == 1 && nv == 3 && qp_face_curves && qp_face_tri_curves && !qp_face_occ && tri_pair_curved(seg, side, uvl_lit, tmap1, tmap2, bm)) {
			qp_face_cyc += nvd_rdtsc() - t0;
			return 1;
		}
	}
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
	if (!qp_face_occ) {	/* draw now (view_setup has set the window, clip and mapping) */
		if (clear_req) {
			int W = nvd_width(), H = nvd_height();
			set_clip(0, 0, W, H);
			nvd_rect(0, 0, W, clr[1], 0);
			nvd_rect(0, clr[3], W, H, 0);
			nvd_rect(0, clr[1], clr[0], clr[3], 0);
			nvd_rect(clr[2], clr[1], W, clr[3], 0);
			clear_req = 0;
		}
		F = f;
		if (!(nv == 4 && slot == 0 && curved_M(seg, side, c))) set_flat_M(c);
		LAP(0);
		emit(c, 0, 1, 0, 1, 0);
		LAP(0);
		qp_face_total++;
		qp_face_cyc += nvd_rdtsc() - t0;
		return 1;
	}
	{
		rface *rf;
		if (nrf >= MAXFACE || nrec >= MAXREC) qp_face_flush();
		rf = &RF[nrf];
		memcpy(rf->c, c, sizeof(c)); memcpy(rf->K, K, sizeof(K)); rf->f = f;
		rf->cw2 = cw2; rf->ch2 = ch2; rf->offx = offx; rf->offy = offy; rf->scx = scx; rf->scy = scy;
		rf->wl = wl; rf->wt = wt; rf->wr = wr; rf->wb = wb;
		rf->clip[0] = cx0; rf->clip[1] = cy0; rf->clip[2] = cx1; rf->clip[3] = cy1;
		Rec[nrec].kind = 0; Rec[nrec].i = nrf++; nrec++;
	}
	qp_face_total++;
	qp_face_cyc += nvd_rdtsc() - t0;
	return 1;
}

/* the frame: faces cut nearest first against what is already covered, then all sent in order */
void qp_face_flush(void)
{
	int i, j;
	double t0 = nvd_rdtsc();
	narena = 0;
	if (!qp_face_occ) return;
	memset(Cov, 0, sizeof(Cov));
	nrl = 0;
	for (i = nrec - 1; i >= 0; i--) {
		rface *rf;
		if (Rec[i].kind != 0) continue;
		rf = &RF[Rec[i].i];
		cw2 = rf->cw2; ch2 = rf->ch2; offx = rf->offx; offy = rf->offy; scx = rf->scx; scy = rf->scy;
		wl = rf->wl; wt = rf->wt; wr = rf->wr; wb = rf->wb;
		cx0 = rf->clip[0]; cy0 = rf->clip[1]; cx1 = rf->clip[2]; cy1 = rf->clip[3];
		memcpy(K, rf->K, sizeof(K)); F = rf->f;
		rf->leaf0 = nrl;
		set_flat_M(rf->c);
		emit(rf->c, 0, 1, 0, 1, 0);
		rf->nleaf = nrl - rf->leaf0;
		if (!rf->nleaf) qp_face_hidden_faces++;
		if (qp_face_occ && !F->t->alpha) cover_face(rf);
	}
	if (clear_req) {
		int W = nvd_width(), H = nvd_height();
		set_clip(0, 0, W, H);
		nvd_rect(0, 0, W, clr[1], 0);
		nvd_rect(0, clr[3], W, H, 0);
		nvd_rect(0, clr[1], clr[0], clr[3], 0);
		nvd_rect(clr[2], clr[1], W, clr[3], 0);
		clear_req = 0;
	}
	for (i = 0; i < nrec; i++) {
		if (Rec[i].kind == 0) {
			rface *rf = &RF[Rec[i].i];
			for (j = rf->leaf0; j < rf->leaf0 + rf->nleaf; j++) {
				rleaf *L = &RL[j];
				set_clip(L->clip[0], L->clip[1], L->clip[2], L->clip[3]);
				nvd_patch(&L->ref, (const float (*)[2])L->p, L->n, L->alpha);
			}
		} else {
			rtri *t = &RT[Rec[i].i];
			set_clip(t->clip[0], t->clip[1], t->clip[2], t->clip[3]);
			nvd_tri((const float (*)[2])t->p, t->col);
		}
	}
	nrec = nrf = nrt = nrl = narena = 0;
	qp_face_cyc += nvd_rdtsc() - t0;
}
/* drop what was recorded and not yet sent (qpnv.c: the save-game thumbnail's render_frame) */
void qp_face_discard(void) { nrec = nrf = nrt = nrl = narena = 0; }

/* ======== textured objects (robots, the player ship, hostages, reactor, ...) ========
   Parallax's polygon models reach draw_tmap through the 3D lib's clipper: a convex polygon in canvas
   coordinates with u, v and light per vertex (INTERP.C lights the model's points). Each polygon is cut
   into quads (v0, vk, vk+1, vk+2) and at most one triangle; a quad is one bilinear patch with its own
   uv and light at the corners, a triangle a patch with two corners on one point (the texture is then
   affine over the triangle, as Parallax's linear tmapper draws small polygons). Texels come from the
   walls' shared texture copies and the stepped uv form, at the walls' density; lit from the fade table
   while streaming. -nvobjflat: the flat-shaded fans as before. */
int qp_obj_on = 1;
long qp_obj_polys, qp_obj_patches, qp_obj_refused, qp_obj_q, qp_obj_b;
double qp_obj_texels, qp_obj_cyc, qp_obj_sub_cyc, qp_obj_tx, qp_obj_fill;	/* robots: CPU (incl. draw calls), draw calls, texels, fill */
double qp_obj_pre_cyc, qp_obj_setup_cyc, qp_obj_fastp_cyc, qp_obj_slow_cyc;	/* robot path stages (qpprof4) */
long qp_obj_slow_n;
static fface ObjF;

/* Robot pieces are mostly small: project the 4 corners only and, when perspective moves no edge or
   diagonal midpoint by more than FLAT_PX (a point at depth za..zb: off by L |zb - za| / (2 (za + zb))
   on screen), send the 4-point patch at once, clipped to the 3D window. That is what emit() ends with
   for such a piece, without its 9-point surface, the trims or a clip change per piece (Wub 194300:
   ~120 us CPU a robot polygon). 0 = not taken (emit() does it). */
int qp_obj_fast = 1;	/* -nvobjslow: 0 */
long qp_obj_fast_n;
static int obj_fast(const v3 *cv)
{
	float p[4][2], q[4][2];
	double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9, ls, lt, l;
	int k, and_code = 0x1f;
	nvtexref ref;
	static const int E[6][2] = { { 0, 1 }, { 3, 2 }, { 0, 3 }, { 1, 2 }, { 0, 2 }, { 1, 3 } };
	if (!qp_obj_fast) return 0;
	for (k = 0; k < 4; k++) { int oc = outcode(&cv[k]); if (oc & 16) return 0; and_code &= oc; }
	if (and_code) { qp_face_culled++; qp_face_emits++; return 1; }
	for (k = 0; k < 4; k++) {
		project(&cv[k], p[k]);
		if (p[k][0] < -2000.0f || p[k][0] > 2000.0f || p[k][1] < -2000.0f || p[k][1] > 2000.0f) return 0;
		if (p[k][0] < x0) x0 = p[k][0];
		if (p[k][0] > x1) x1 = p[k][0];
		if (p[k][1] < y0) y0 = p[k][1];
		if (p[k][1] > y1) y1 = p[k][1];
	}
	for (k = 0; k < 6; k++) {
		double za = cv[E[k][0]].z, zb = cv[E[k][1]].z;
		if (len2d(p[E[k][0]], p[E[k][1]]) * fabs(zb - za) > FLAT_PX * 2.0 * (za + zb)) return 0;
	}
	if (x1 + GROW + 1 <= cx0 || x0 - GROW - 1 >= cx1 || y1 + GROW + 1 <= cy0 || y0 - GROW - 1 >= cy1) { qp_face_culled++; qp_face_emits++; return 1; }
	ls = len2d(p[0], p[1]); l = len2d(p[3], p[2]); if (l > ls) ls = l;
	lt = len2d(p[0], p[3]); l = len2d(p[1], p[2]); if (l > lt) lt = l;
	{
		double ws = ls * DENSITY, wt2 = lt * DENSITY;
		qp_face_want += (ws < F->W ? ws : F->W) * (wt2 < F->H ? wt2 : F->H);
	}
	lit_ref(0, 1, 0, 1, pick_level(F->W, ls * DENSITY), pick_level(F->H, lt * DENSITY), &ref);
	q[0][0] = p[0][0]; q[0][1] = p[0][1];	/* TL (s0,t0) */
	q[1][0] = p[3][0]; q[1][1] = p[3][1];	/* BL (s0,t1) */
	q[2][0] = p[1][0]; q[2][1] = p[1][1];	/* TR (s1,t0) */
	q[3][0] = p[2][0]; q[3][1] = p[2][1];	/* BR (s1,t1) */
	grow_points(q, 4, GROW);
	lclip[0] = tri_clip[0]; lclip[1] = tri_clip[1]; lclip[2] = tri_clip[2]; lclip[3] = tri_clip[3];
	submit(&ref, (const float (*)[2])q, 4, F->t->alpha);
	qp_face_emits++; qp_obj_fast_n++;
	return 1;
}

static void obj_piece(const g3s_point *a, const g3s_point *b, const g3s_point *c, const g3s_point *d)
{
	/* the walls' path (emit): split where depth varies (perspective; the exit scene's terrain cells
	   run to the horizon), levels by screen size, the window trimmed. View-space corners: Parallax's
	   clipper interpolates x, y, z for the points it adds. */
	const g3s_point *q[4];
	v3 cv[4];
	double su, sv, lu, lv, piece_t0 = nvd_rdtsc();
	int k;
	q[0] = a; q[1] = b; q[2] = c; q[3] = d;	/* TL, TR, BR, BL */
	for (k = 0; k < 4; k++) {
		fix l = q[k]->p3_l;
		if (l < 0) l = 0;
		if (l > 0xffff) l = 0xffff;
		K[k] = l * 32.0;
		ObjF.u[k] = q[k]->p3_u; ObjF.v[k] = q[k]->p3_v;
		cv[k].x = q[k]->x / 65536.0; cv[k].y = q[k]->y / 65536.0; cv[k].z = q[k]->z / 65536.0;
	}
	su = uvd(ObjF.u[0], ObjF.v[0], ObjF.u[1], ObjF.v[1], ObjF.t->tw, ObjF.t->th); lu = uvd(ObjF.u[3], ObjF.v[3], ObjF.u[2], ObjF.v[2], ObjF.t->tw, ObjF.t->th);
	sv = uvd(ObjF.u[0], ObjF.v[0], ObjF.u[3], ObjF.v[3], ObjF.t->tw, ObjF.t->th); lv = uvd(ObjF.u[1], ObjF.v[1], ObjF.u[2], ObjF.v[2], ObjF.t->tw, ObjF.t->th);
	ObjF.W = pow2_at_least(su > lu ? su : lu, 4, 256);
	ObjF.H = pow2_at_least(sv > lv ? sv : lv, 4, 256);
	F = &ObjF;
	{
		long e0 = qp_face_emits;
		double t1 = nvd_rdtsc(), t2;
		qp_obj_setup_cyc += t1 - piece_t0;
		if (!obj_fast(cv)) {
			t2 = nvd_rdtsc(); qp_obj_fastp_cyc += t2 - t1;
			set_flat_M(cv); memcpy(lclip, tri_clip, sizeof(lclip)); emit(cv, 0, 1, 0, 1, 0);
			qp_obj_slow_cyc += nvd_rdtsc() - t2; qp_obj_slow_n++;
		} else qp_obj_fastp_cyc += nvd_rdtsc() - t1;
		qp_obj_patches += qp_face_emits - e0;	/* pieces considered (splits included) */
	}
}

/* a DESCENT.SOW rounded face (qpinterp.c), unclipped: corners pl[0..3] as rotated by the interpreter,
   the rest of its 9-point surface in gp (grid indices 1 3 4 5 7), a light per corner (16.16, as uvl l).
   emit() clips, splits for perspective and handles the near plane itself, so the face stays round at
   the screen edges (Parallax's clipper would cut it into a flat polygon). 1 = drawn here. */
long qp_obj_curved_n;
static int obj_curved(const tcopy *tc, g3s_point **pl, const g3s_uvl *uvl, const g3s_point *gp, const fix *light);
int qp_obj_curved(grs_bitmap *bm, g3s_point **pl, const g3s_uvl *uvl, const g3s_point *gp, const fix *light)
{
	const tcopy *tc;
	if (!qp_obj_on || qp_face_occ || !bm) return 0;
	palette_check();
	tc = tex_get((((unsigned)bm) >> 1 & 0x7fffffffu) | 1u, bm);
	if (!tc) { qp_obj_refused++; return 0; }
	return obj_curved(tc, pl, uvl, gp, light);
}
/* a flat-coloured polygon (a model's muzzle) drawn as a curved patch: a 4x4 texture of its palette
   colour, unlit (Parallax draws flat model polygons in their colour as is) */
int qp_obj_curved_flat(int color, g3s_point **pl, const g3s_point *gp)
{
	static tcopy *Flat[256];
	static const g3s_uvl uv0[4];
	static const fix l0[4];
	tcopy *t;
	if (!qp_obj_on || qp_face_occ || color < 0 || color > 255) return 0;
	palette_check();
	if (!(t = Flat[color])) {
		t = Flat[color] = (tcopy *)qp_alloc(sizeof(tcopy));
		memset(t->tex, color, 16);
		t->tw = t->th = 4; t->sh = 2; t->alpha = 0; t->nolight = 1; t->key = 0x7f000000u | (unsigned)color;
	}
	return obj_curved(t, pl, uv0, gp, l0);
}
static int obj_curved(const tcopy *tc, g3s_point **pl, const g3s_uvl *uvl, const g3s_point *gp, const fix *light)
{
	static const int GI[5] = { 1, 3, 4, 5, 7 };
	v3 cv[4];
	double su, sv, lu, lv, t0;
	int k;
	t0 = nvd_rdtsc();
	ObjF.t = tc;
	qp_face_canvas_clip();
	memcpy(lclip, tri_clip, sizeof(lclip));
	set_clip(lclip[0], lclip[1], lclip[2], lclip[3]);
	for (k = 0; k < 4; k++) {
		fix l = light[k];
		if (l < 0) l = 0;
		if (l > 0xffff) l = 0xffff;
		K[k] = l * 32.0;
		ObjF.u[k] = uvl[k].u; ObjF.v[k] = uvl[k].v;
		cv[k].x = pl[k]->x / 65536.0; cv[k].y = pl[k]->y / 65536.0; cv[k].z = pl[k]->z / 65536.0;
	}
	su = uvd(ObjF.u[0], ObjF.v[0], ObjF.u[1], ObjF.v[1], ObjF.t->tw, ObjF.t->th); lu = uvd(ObjF.u[3], ObjF.v[3], ObjF.u[2], ObjF.v[2], ObjF.t->tw, ObjF.t->th);
	sv = uvd(ObjF.u[0], ObjF.v[0], ObjF.u[3], ObjF.v[3], ObjF.t->tw, ObjF.t->th); lv = uvd(ObjF.u[1], ObjF.v[1], ObjF.u[2], ObjF.v[2], ObjF.t->tw, ObjF.t->th);
	ObjF.W = pow2_at_least(su > lu ? su : lu, 4, 256);
	ObjF.H = pow2_at_least(sv > lv ? sv : lv, 4, 256);
	F = &ObjF;
	M_flat = 0; Kok = 0;
	M[0] = cv[0]; M[6] = cv[1]; M[8] = cv[2]; M[2] = cv[3];
	for (k = 0; k < 5; k++) { M[GI[k]].x = gp[k].x / 65536.0; M[GI[k]].y = gp[k].y / 65536.0; M[GI[k]].z = gp[k].z / 65536.0; }
	emit(cv, 0, 1, 0, 1, 0);
	qp_obj_curved_n++; qp_obj_polys++;
	qp_face_cyc += nvd_rdtsc() - t0;
	qp_obj_cyc += nvd_rdtsc() - t0;
	return 1;
}

/* qpnv.c's draw_tmap for objects: 1 = drawn here, 0 = not (the caller draws the flat fan) */
int qp_obj_poly(grs_bitmap *bm, int n, g3s_point **v)
{
	double t0;
	int k;
	if (!qp_obj_on || qp_face_occ || n < 3 || !bm) return 0;
	t0 = nvd_rdtsc();
	{
	double s0 = Nvd.submit_cyc, x0 = Nvd.texels, f0 = Nvd.fillpx;
	int q0 = Nvd.qpatches, b0 = Nvd.bpatches;
	palette_check();
	ObjF.t = tex_get((((unsigned)bm) >> 1 & 0x7fffffffu) | 1u, bm);	/* walls' keys all have bit 31 set */
	if (!ObjF.t) { qp_obj_refused++; return 0; }
	qp_face_canvas_clip();
	memcpy(lclip, tri_clip, sizeof(lclip));
	set_clip(lclip[0], lclip[1], lclip[2], lclip[3]);
	qp_obj_pre_cyc += nvd_rdtsc() - t0;
	for (k = 1; k + 2 < n; k += 2) obj_piece(v[0], v[k], v[k + 1], v[k + 2]);
	if (k + 1 < n) obj_piece(v[0], v[k], v[k + 1], v[k + 1]);
	qp_obj_polys++;
	qp_obj_sub_cyc += Nvd.submit_cyc - s0; qp_obj_tx += Nvd.texels - x0; qp_obj_fill += Nvd.fillpx - f0;
	qp_obj_q += Nvd.qpatches - q0; qp_obj_b += Nvd.bpatches - b0;
	}
	qp_face_cyc += nvd_rdtsc() - t0;
	qp_obj_cyc += nvd_rdtsc() - t0;
	return 1;
}

/* ======== cloaked objects ========
   OBJECT.C draws a cloaked object with the special flat drawer and Gr_scanline_darkening_level set:
   on DOS every pixel under the model is darkened to that fade row (a faint dark shimmer; level 28 of
   32 for a fully cloaked robot). Blending runs in software on Wub, so here the model is a black
   screen door instead: an ordered-dither cutout with (32 - level) / 32 of its pixels black, ~2 px dots. */
static u16 *Door[GR_FADE_LEVELS];
static const u16 *door_tex(int level)
{
	static const unsigned char bayer[8][8] = {
		{ 0, 32, 8, 40, 2, 34, 10, 42 }, { 48, 16, 56, 24, 50, 18, 58, 26 }, { 12, 44, 4, 36, 14, 46, 6, 38 }, { 60, 28, 52, 20, 62, 30, 54, 22 },
		{ 3, 35, 11, 43, 1, 33, 9, 41 }, { 51, 19, 59, 27, 49, 17, 57, 25 }, { 15, 47, 7, 39, 13, 45, 5, 37 }, { 63, 31, 55, 23, 61, 29, 53, 21 } };
	int x, y, on;
	if (level < 0) level = 0;
	if (level >= GR_FADE_LEVELS) level = GR_FADE_LEVELS - 1;
	if (Door[level]) return Door[level];
	on = (32 - level) * 2;	/* of 64 */
	if (on < 0) on = 0;
	Door[level] = (u16 *)qp_alloc(64 * 64 * sizeof(u16));
	for (y = 0; y < 64; y++)
		for (x = 0; x < 64; x++) Door[level][y * 64 + x] = (u16)(bayer[y & 7][x & 7] < on ? 0x8000 : 0);
	return Door[level];
}
static void door_piece(const g3s_point *a, const g3s_point *b, const g3s_point *c, const g3s_point *d, int level)
{
	const g3s_point *q[4];
	float p[4][2], s[4][2];
	nvtexref r;
	int k, W, H;
	q[0] = a; q[1] = b; q[2] = c; q[3] = d;	/* TL, TR, BR, BL */
	for (k = 0; k < 4; k++) {
		s[k][0] = (float)((q[k]->p3_sx / 65536.0 + offx) * scx);
		s[k][1] = (float)((q[k]->p3_sy / 65536.0 + offy) * scy);
	}
	{
		double ws = len2d(s[0], s[1]), w2 = len2d(s[3], s[2]), wt = len2d(s[0], s[3]), t2 = len2d(s[1], s[2]);
		W = pow2_at_least((ws > w2 ? ws : w2) * 0.5, 4, 64);
		H = pow2_at_least((wt > t2 ? wt : t2) * 0.5, 4, 64);
	}
	memset(&r, 0, sizeof(r));
	r.p = door_tex(level); r.pitch = 64; r.w = W; r.h = H;
	p[0][0] = s[0][0]; p[0][1] = s[0][1];	/* device order: TL, BL, TR, BR */
	p[1][0] = s[3][0]; p[1][1] = s[3][1];
	p[2][0] = s[1][0]; p[2][1] = s[1][1];
	p[3][0] = s[2][0]; p[3][1] = s[2][1];
	submit(&r, (const float (*)[2])p, 4, 1);
	qp_obj_patches++; qp_obj_texels += (double)W * H;
}
long qp_obj_cloaked;
/* qpnv.c's flat drawer while Gr_scanline_darkening_level < GR_FADE_LEVELS: 1 = drawn here */
int qp_obj_darken(int n, g3s_point **v, int level)
{
	int k;
	if (qp_face_occ || n < 3) return 0;
	qp_face_canvas_clip();
	memcpy(lclip, tri_clip, sizeof(lclip));
	set_clip(lclip[0], lclip[1], lclip[2], lclip[3]);
	for (k = 1; k + 2 < n; k += 2) door_piece(v[0], v[k], v[k + 1], v[k + 2], level);
	if (k + 1 < n) door_piece(v[0], v[k], v[k + 1], v[k + 1], level);
	qp_obj_cloaked++;
	return 1;
}
