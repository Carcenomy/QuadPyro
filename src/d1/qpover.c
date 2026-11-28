/* qpover.c: the 2D layer and sprites on the NV1 (renderer bridge, stage 3).

   Sprites (explosions, powerups, blobs, fireballs): the 3D lib's g3_draw_bitmap ends in a call to
   scale_bitmap (DRAW.ASM, through the outward thunk, tools/d1math.py); that call comes here instead.
   Each sprite is one cutout patch drawn at once, so it keeps Parallax's painter's order among the
   walls and objects. Its texels come from a cache of ARGB1555 images per bitmap (powers of two, with
   reduced levels), picked by screen size at the walls' texel density; full bright, as scale_bitmap
   draws them.

   Cockpit, gauges, HUD, letterbox bars: Parallax still draws all of it into the 320x200 screen
   buffer, as on DOS. Just before render_frame, the render canvas is filled with index 255 (Descent's
   transparent colour; GAME.C patched), so in the finished screen the 3D window shows 255 wherever the
   3D world should show, and the cockpit's frame (copied around the hole by gr_ibitblt) and the HUD
   (drawn over the 3D canvas) are the other pixels. At each flip the screen is compared, in 16x8
   tiles, with what each NV1 buffer already holds:
     - tiles outside the 3D window are uploaded only when they changed (the cockpit once per buffer,
       a gauge when its value changes);
     - tiles over the 3D window that hold anything but 255 are drawn every frame as cutouts over the
       3D (cockpit corners, reticle, HUD text);
   neighbouring tiles of the same kind go as one patch (runs of 1, 2, 4, 8 or 16 tiles). */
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
#include "../nvdev.h"

extern int qp_screen_w, qp_screen_h;
extern unsigned char *qp_screen_base(void);
void *qp_alloc(size_t n);
extern int nv_frame, qp_nv_flips;	/* qpnv.c */
extern grs_canvas VR_render_sub_buffer[2];	/* GAME.C: where the 3D window sits on the screen */
void qp_canvas_origin(int *ox, int *oy);	/* qpface.c */
void qp_face_clip_canvas(void);	/* qpface.c: the device clip = the current canvas */
void qp_face_clip_none(void);	/* qpface.c: the device clip = the whole frame */
void qp_face_saw_3d(int *x, int *y, int *w, int *h);	/* qpface.c */

int qp_nv_is_up(void);	/* qpnv.c */
void scale_bitmap(grs_bitmap *bp, grs_point *vertbuf);	/* 2D/SCALE.C */
long qp_spr_total, qp_spr_refused, qp_ov_patches;	/* whole run */
double qp_spr_texels, qp_ov_texels;
int qp_over_nosend;	/* -nv2dnosend: all 2D-layer work, no patches sent (its CPU cost alone) */
int qp_over_opaque;	/* -nv2dopaque: tiles over the 3D sent as plain patches (wrong picture; timing the cutout class) */
int qp_over_on = 1;
int qp_spr_off;	/* -nvnosprite: sprites not drawn (timing) */	/* -nv2doff: no 2D layer (the 3D window and black, as before) */

static u16 Raw555[256];
static int pal_gen;	/* bumped when the palette changes: sprite images are rebuilt */
extern int qp_dac_gen;	/* qpplat.c: the emulated VGA DAC (loads, fades, flashes) */
const unsigned char *qp_dac(void);
static int dac_seen = -1;
static void palette_check(void)
{
	int c;
	const unsigned char *pal = qp_dac();
	if (pal_gen && dac_seen == qp_dac_gen) return;
	dac_seen = qp_dac_gen;
	for (c = 0; c < 256; c++)
		Raw555[c] = (u16)(((pal[c * 3] >> 1) << 10) | ((pal[c * 3 + 1] >> 1) << 5) | (pal[c * 3 + 2] >> 1));
	pal_gen++;
}

/* ======================= sprites ======================= */
#define SPRN 512
#define SPR_MAXL 7
typedef struct {
	grs_bitmap *bm;
	int gen, w, h, nl;	/* level 0 size (powers of two, 4..64), number of levels */
	u16 *lv[SPR_MAXL];	/* level i: (w >> i) x (h >> i), cutout ARGB1555 */
} spr;
static spr *Spr;
static ubyte rle_line[1024];
static int pow2_up(int n, int hi) { int p = 4; while (p < n && p < hi) p <<= 1; return p; }

static const spr *sprite_get(grs_bitmap *bm)
{
	unsigned h = (((unsigned)bm >> 4) * 2654435761u) >> 23;
	spr *s;
	int x, y, i, k, W, H;
	ubyte *src;
	if (!Spr) Spr = (spr *)qp_alloc(SPRN * sizeof(spr));
	for (k = 0; k < 4; k++) {
		s = &Spr[(h + k) & (SPRN - 1)];
		if (s->bm == bm && s->gen == pal_gen) return s;
		if (!s->bm) break;
	}
	if (k == 4) s = &Spr[h & (SPRN - 1)];
	for (i = 0; i < SPR_MAXL; i++) { free(s->lv[i]); s->lv[i] = NULL; }
	s->bm = NULL;
	if (!bm->bm_data || bm->bm_w < 1 || bm->bm_h < 1 || bm->bm_w > 1024) return NULL;
	W = pow2_up(bm->bm_w, 64); H = pow2_up(bm->bm_h, 64);
	s->lv[0] = (u16 *)qp_alloc(W * H * sizeof(u16));
	/* source rows: RLE bitmaps (int size, bm_h line lengths, lines) are decoded a line at a time */
	src = bm->bm_data + ((bm->bm_flags & BM_FLAG_RLE) ? 4 + bm->bm_h : 0);
	{
		int sy_prev = -1, ry = 0;
		ubyte *rlep = src;
		for (y = 0; y < H; y++) {
			int sy = y * bm->bm_h / H;
			const ubyte *row;
			if (bm->bm_flags & BM_FLAG_RLE) {
				while (ry < sy) { rlep += bm->bm_data[4 + ry]; ry++; }
				if (sy != sy_prev) { memset(rle_line, 255, sizeof(rle_line)); gr_rle_decode(rlep, rle_line); }
				row = rle_line;
			} else row = bm->bm_data + sy * bm->bm_rowsize;
			sy_prev = sy;
			for (x = 0; x < W; x++) {
				int c = row[x * bm->bm_w / W];
				s->lv[0][y * W + x] = (u16)(c == 255 ? 0 : (Raw555[c] | 0x8000));
			}
		}
	}
	s->w = W; s->h = H; s->nl = 1;
	for (i = 1; i < SPR_MAXL && (W >> i) >= 4 && (H >> i) >= 4; i++) {	/* reduced levels: the texel at each 2x2's centre */
		int w = W >> i, hh = H >> i;
		const u16 *p = s->lv[i - 1];
		s->lv[i] = (u16 *)qp_alloc(w * hh * sizeof(u16));
		for (y = 0; y < hh; y++)
			for (x = 0; x < w; x++) s->lv[i][y * w + x] = p[(2 * y + 1) * (w * 2) + 2 * x + 1];
		s->nl = i + 1;
	}
	s->bm = bm; s->gen = pal_gen;
	return s;
}

/* g3_draw_bitmap's scale_bitmap: v[0] = top left, v[2] = bottom right, canvas coordinates (fix) */
void qp_sprite(grs_bitmap *bm, grs_point *v)
{
	const spr *s;
	nvtexref r;
	float p[4][2];
	double sx, sy, x0, y0, x1, y1;
	int ox, oy, i;
	if (!qp_nv_is_up()) { scale_bitmap(bm, v); return; }	/* software (NV1 not opened yet) */
	if (qp_spr_off || v[2].x <= v[0].x || v[2].y <= v[0].y) return;
	palette_check();
	if ((s = sprite_get(bm)) == NULL) { qp_spr_refused++; return; }
	qp_canvas_origin(&ox, &oy);
	sx = nvd_width() / (double)(qp_screen_w ? qp_screen_w : 320); sy = nvd_height() / (double)(qp_screen_h ? qp_screen_h : 200);
	x0 = (v[0].x / 65536.0 + ox) * sx; y0 = (v[0].y / 65536.0 + oy) * sy;
	x1 = (v[2].x / 65536.0 + ox) * sx; y1 = (v[2].y / 65536.0 + oy) * sy;
	if (x0 < -2000 || y0 < -2000 || x1 > 2000 || y1 > 2000) { qp_spr_refused++; return; }	/* the card's coordinate range */
	for (i = 0; i + 1 < s->nl && (s->w >> (i + 1)) >= (x1 - x0) * 0.5 * 0.71 && (s->h >> (i + 1)) >= (y1 - y0) * 0.5 * 0.71; i++) ;	/* level: density 0.5, nearest */
	memset(&r, 0, sizeof(r));
	r.p = s->lv[i]; r.pitch = s->w >> i; r.w = s->w >> i; r.h = s->h >> i; r.copy = 1;	/* the cache may replace it before a queued draw */
	p[0][0] = (float)x0; p[0][1] = (float)y0;	/* TL */
	p[1][0] = (float)x0; p[1][1] = (float)y1;	/* BL */
	p[2][0] = (float)x1; p[2][1] = (float)y0;	/* TR */
	p[3][0] = (float)x1; p[3][1] = (float)y1;	/* BR */
	qp_face_clip_canvas();
	nvd_patch(&r, (const float (*)[2])p, 4, 1);
	qp_spr_total++; qp_spr_texels += (double)r.w * r.h;
}

/* GAME.C, just before render_frame: the render canvas starts as "3D shows here" */
void qp_render_canvas_key(void)
{
	grs_bitmap *b = &grd_curcanv->cv_bitmap;
	int y;
	if (!qp_over_on) return;
	for (y = 0; y < b->bm_h; y++) memset(b->bm_data + y * b->bm_rowsize, 255, b->bm_w);
}

/* ======================= the 2D layer ======================= */
#define TW 16
#define TH 8
#define NTX (320 / TW)
#define NTY (200 / TH)
/* the screen converted to cutout ARGB1555 (255 -> 0), redone per tile only when its bytes change;
   patches read their texels straight from it (it is not touched again before this frame's flip,
   which sends anything queued). Wub 180814: converting every tile over the 3D each frame cost ~2.6 ms. */
static u16 Conv[200][320];
static ubyte Src[200][320];	/* the bytes Conv was made from */
static ubyte all255[NTY][NTX];
static unsigned version[NTY][NTX], held[2][NTY][NTX];	/* held: the version each NV1 buffer shows (outside the 3D) */
static int conv_ok, conv_gen, last_win[4] = { -1, -1, -1, -1 };

static void draw_run(int tx, int ty, int n)
{
	nvtexref r;
	float p[4][2];
	double sx = nvd_width() / 320.0, sy = nvd_height() / 200.0;
	memset(&r, 0, sizeof(r));
	r.p = &Conv[ty * TH][tx * TW]; r.pitch = 320; r.w = n * TW; r.h = TH;
	p[0][0] = (float)(tx * TW * sx); p[0][1] = (float)(ty * TH * sy);
	p[1][0] = p[0][0]; p[1][1] = (float)((ty + 1) * TH * sy);
	p[2][0] = (float)((tx + n) * TW * sx); p[2][1] = p[0][1];
	p[3][0] = p[2][0]; p[3][1] = p[1][1];
	if (!qp_over_nosend) nvd_patch(&r, (const float (*)[2])p, 4, !qp_over_opaque);
	qp_ov_patches++; qp_ov_texels += (double)r.w * TH;
}

/* at the flip, after the 3D (qpnv.c) */
double qp_ov_cyc;	/* whole run: CPU cycles in qp_overlay (incl. sending) */
void qp_overlay(void)
{
	const ubyte *scr = qp_screen_base();
	int b = nvd_is_hw() ? (qp_nv_flips & 1) : 0, win[4] = { 0, 0, 0, 0 }, have3d = 0, tx, ty, k;
	double t0;
	if (!qp_over_on || !scr || qp_screen_w != 320 || qp_screen_h != 200) return;	/* game screen modes only (320x200) */
	t0 = nvd_rdtsc();
	palette_check();
	{
		int x, y, w, h;
		qp_face_saw_3d(&x, &y, &w, &h);
		if (w > 0) { win[0] = x; win[1] = y; win[2] = x + w; win[3] = y + h; have3d = 1; }
	}
	if (pal_gen != conv_gen || memcmp(win, last_win, sizeof(win))) {	/* everything again, to both buffers */
		conv_ok = 0; conv_gen = pal_gen; memcpy(last_win, win, sizeof(win));
		memset(held, 0xff, sizeof(held));
	}
	qp_face_clip_none();
	for (ty = 0; ty < NTY; ty++) {
		int kind[NTX], y0 = ty * TH;
		int rows_in = have3d && y0 < win[3] && y0 + TH > win[1];
		for (tx = 0; tx < NTX; tx++) {
			int x0 = tx * TW, y;
			const unsigned *p = (const unsigned *)(scr + y0 * 320 + x0);
			unsigned *s = (unsigned *)&Src[y0][x0];
			unsigned d = 0;
			if (conv_ok)
				for (y = 0; y < TH; y++, p += 320 / 4, s += 320 / 4) d |= (p[0] ^ s[0]) | (p[1] ^ s[1]) | (p[2] ^ s[2]) | (p[3] ^ s[3]);
			if (!conv_ok || d) {	/* changed: convert it again */
				unsigned a = 0xffffffffu;
				for (y = 0; y < TH; y++) {
					const ubyte *row = scr + (y0 + y) * 320 + x0;
					u16 *c = &Conv[y0 + y][x0];
					int x;
					memcpy(&Src[y0 + y][x0], row, TW);
					for (x = 0; x < TW; x += 4) a &= *(const unsigned *)(row + x);
					for (x = 0; x < TW; x++) c[x] = (u16)(row[x] == 255 ? 0 : (Raw555[row[x]] | 0x8000));
				}
				all255[ty][tx] = a == 0xffffffffu;
				version[ty][tx]++;
			}
			if (rows_in && x0 < win[2] && x0 + TW > win[0]) kind[tx] = !all255[ty][tx];	/* over the 3D: every frame unless all 3D */
			else kind[tx] = held[b][ty][tx] != version[ty][tx];	/* outside: when this buffer doesn't show it yet */
			held[b][ty][tx] = version[ty][tx];
		}
		for (tx = 0; tx < NTX; ) {	/* runs of 1, 2, 4, 8 or 16 tiles */
			int n = 1;
			if (!kind[tx]) { tx++; continue; }
			while (n < 16 && tx + n * 2 <= NTX) {
				for (k = n; k < n * 2 && kind[tx + k]; k++) ;
				if (k < n * 2) break;
				n *= 2;
			}
			draw_run(tx, ty, n);
			tx += n;
		}
	}
	conv_ok = 1;
	qp_ov_cyc += nvd_rdtsc() - t0;
}

/* everything again to both buffers (Windows painted over the window, ...) */
void qp_over_invalidate(void) { memset(held, 0xff, sizeof(held)); }

/* POLYOBJ.C draw_model_picture (briefing robots): its temporary canvas is copied to `dest` once drawn.
   Place it there (an off-screen canvas lands at its bm_x, bm_y), key it as 3D (255) so the copy
   leaves the window to the 3D, and clear that area of the NV1 frame to black, as the original
   cleared the canvas. */
void qp_canvas_origin_of(grs_canvas *cv, int *ox, int *oy);	/* qpface.c */
void qp_model_picture(grs_canvas *temp, grs_canvas *dest)
{
	int ox, oy, y;
	grs_bitmap *b = &temp->cv_bitmap;
	double sx, sy;
	qp_canvas_origin_of(dest, &ox, &oy);
	b->bm_x = (short)ox; b->bm_y = (short)oy;
	if (!qp_nv_is_up() || !qp_over_on) return;
	for (y = 0; y < b->bm_h; y++) memset(b->bm_data + y * b->bm_rowsize, 255, b->bm_w);
	sx = nvd_width() / 320.0; sy = nvd_height() / 200.0;
	qp_face_clip_none();
	nvd_rect((int)(ox * sx), (int)(oy * sy), (int)((ox + b->bm_w) * sx + 0.5), (int)((oy + b->bm_h) * sy + 0.5), 0);
}

/* ENDLEVEL.C render_external_scene's gr_clear_canvas(black) on the 3D canvas: what is drawn into the
   canvas after it (stars) stays 2D; the rest is the 3D's. Without NV1 or 2D layer: the original clear. */
void qp_clear_3d_canvas(void)
{
	grs_bitmap *b = &grd_curcanv->cv_bitmap;
	int ox, oy, y;
	double sx, sy;
	if (!qp_nv_is_up() || !qp_over_on) { gr_clear_canvas(BM_XRGB(0, 0, 0)); return; }
	for (y = 0; y < b->bm_h; y++) memset(b->bm_data + y * b->bm_rowsize, 255, b->bm_w);
	qp_canvas_origin(&ox, &oy);
	sx = nvd_width() / 320.0; sy = nvd_height() / 200.0;
	qp_face_clip_none();
	nvd_rect((int)(ox * sx), (int)(oy * sy), (int)((ox + b->bm_w) * sx + 0.5), (int)((oy + b->bm_h) * sy + 0.5), 0);
}
