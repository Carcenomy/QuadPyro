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
unsigned char *qp_screen_shown(void);	/* qpplat.c: the page gr_show_canvas put on show */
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
long qp_spr_clipped;	/* whole run: sprites drawn clipped to the window (close to the eye) */
void qp_face_window(int *o);	/* qpface.c */
double qp_spr_texels, qp_ov_texels;
int qp_over_nosend;	/* -nv2dnosend: all 2D-layer work, no patches sent (its CPU cost alone) */
int qp_over_opaque;	/* -nv2dopaque: tiles over the 3D sent as plain patches (wrong picture; timing the cutout class) */
int qp_over_on = 1;
int qp_over_map;	/* -nv2dmap F */
int qp_over_flashwin;	/* -nv2dflashwin: palette flashes in the 3D window only (static tiles keep the un-flashed
	   palette and are not resent); default: the whole screen flashes, as on DOS (the cockpit is resent on
	   frames where the palette changes: ~21k texels) */
int qp_spr_off;	/* -nvnosprite: sprites not drawn (timing) */	/* -nv2doff: no 2D layer (the 3D window and black, as before) */

/* Palettes, RGB555 from the emulated VGA DAC (qpplat.c): Raw555 = what the DAC shows now (fades and the
   damage / pickup flashes of gr_palette_step_up); Base555 = the same without those flashes. Sprites
   and tiles over the 3D colour with Raw555 while streaming (palette-index texels, nvdev's indexed
   form), so a palette change costs no image rebuild; static tiles use Base555, so a flash (a palette
   change every frame while it fades) does not resend the whole cockpit. Wub 191101 had sharp dips in
   fights: each flash step had re-converted and re-sent every tile and rebuilt every sprite image. */
static u16 Raw555[256], Base555[256];
static int pal_ok, base_gen_seen = -1;
extern int qp_dac_gen, qp_dac_base_gen;
const unsigned char *qp_dac(void);
const unsigned char *qp_dac_base(void);
static int dac_seen = -1;
static void palette_check(void)
{
	int c;
	if (!pal_ok || dac_seen != qp_dac_gen) {
		const unsigned char *pal = qp_dac();
		dac_seen = qp_dac_gen;
		for (c = 0; c < 256; c++)
			Raw555[c] = (u16)(((pal[c * 3] >> 1) << 10) | ((pal[c * 3 + 1] >> 1) << 5) | (pal[c * 3 + 2] >> 1));
	}
	if (!pal_ok || base_gen_seen != qp_dac_base_gen) {
		const unsigned char *pal = qp_dac_base();
		base_gen_seen = qp_dac_base_gen;
		for (c = 0; c < 256; c++)
			Base555[c] = (u16)(((pal[c * 3] >> 1) << 10) | ((pal[c * 3 + 1] >> 1) << 5) | (pal[c * 3 + 2] >> 1));
	}
	pal_ok = 1;
}

/* ======================= sprites ======================= */
#define SPRN 512
#define SPR_MAXL 7
typedef struct {
	grs_bitmap *bm;
	int w, h, nl;	/* level 0 size (powers of two, 4..64), number of levels */
	ubyte *lv[SPR_MAXL];	/* level i: (w >> i) x (h >> i) palette indices, 255 = see-through */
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
		if (s->bm == bm) return s;
		if (!s->bm) break;
	}
	if (k == 4) s = &Spr[h & (SPRN - 1)];
	for (i = 0; i < SPR_MAXL; i++) { free(s->lv[i]); s->lv[i] = NULL; }
	s->bm = NULL;
	if (!bm->bm_data || bm->bm_w < 1 || bm->bm_h < 1 || bm->bm_w > 1024) return NULL;
	W = pow2_up(bm->bm_w, 64); H = pow2_up(bm->bm_h, 64);
	s->lv[0] = (ubyte *)qp_alloc(W * H);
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
			for (x = 0; x < W; x++) s->lv[0][y * W + x] = row[x * bm->bm_w / W];
		}
	}
	s->w = W; s->h = H; s->nl = 1;
	for (i = 1; i < SPR_MAXL && (W >> i) >= 4 && (H >> i) >= 4; i++) {	/* reduced levels: the texel at each 2x2's centre */
		int w = W >> i, hh = H >> i;
		const ubyte *p = s->lv[i - 1];
		s->lv[i] = (ubyte *)qp_alloc(w * hh);
		for (y = 0; y < hh; y++)
			for (x = 0; x < w; x++) s->lv[i][y * w + x] = p[(2 * y + 1) * (w * 2) + 2 * x + 1];
		s->nl = i + 1;
	}
	s->bm = bm;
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
	qp_face_clip_canvas();
	{	/* clipped to the window, as Parallax's scale_bitmap clips: a sprite close to the eye runs far past
		   the screen (and the card's +-2040 px range); was refused, so near powerups / explosions vanished */
		int win[4];
		double vx0, vy0, vx1, vy1;
		qp_face_window(win);
		vx0 = x0 > win[0] ? x0 : win[0]; vy0 = y0 > win[1] ? y0 : win[1];
		vx1 = x1 < win[2] ? x1 : win[2]; vy1 = y1 < win[3] ? y1 : win[3];
		if (vx1 <= vx0 || vy1 <= vy0) return;	/* nothing of it in the window */
		if (vx0 > x0 + 0.5 || vy0 > y0 + 0.5 || vx1 < x1 - 0.5 || vy1 < y1 - 0.5) {
			/* the visible part: the stepped form walks that part of the level at a power-of-two size */
			double fu0 = (vx0 - x0) / (x1 - x0), fu1 = (vx1 - x0) / (x1 - x0), fv0 = (vy0 - y0) / (y1 - y0), fv1 = (vy1 - y0) / (y1 - y0), du, dv;
			int lw, lh, W, H, sh;
			for (i = 0; i + 1 < s->nl && (s->w >> (i + 1)) * (fu1 - fu0) >= (vx1 - vx0) * 0.5 * 0.71 && (s->h >> (i + 1)) * (fv1 - fv0) >= (vy1 - vy0) * 0.5 * 0.71; i++) ;
			lw = s->w >> i; lh = s->h >> i;
			W = pow2_up((int)ceil(lw * (fu1 - fu0)), 256); H = pow2_up((int)ceil(lh * (fv1 - fv0)), 256);
			for (sh = 0; (1 << sh) < lw; sh++) ;
			du = lw * (fu1 - fu0) / W; dv = lh * (fv1 - fv0) / H;
			memset(&r, 0, sizeof(r));
			r.w = W; r.h = H;
			r.uvtex = s->lv[i]; r.sh = sh; r.um = lw - 1; r.vm = lh - 1;
			r.u0 = (int)((fu0 * lw + 0.5 * du) * 65536.0); r.ux = (int)(du * 65536.0);
			r.v0 = (int)((fv0 * lh + 0.5 * dv) * 65536.0); r.vy = (int)(dv * 65536.0);
			r.pal = Raw555; r.cut = 1;	/* light 0: pal row 0 is Raw555 itself */
			x0 = vx0; y0 = vy0; x1 = vx1; y1 = vy1;
			qp_spr_clipped++;
		} else {
			for (i = 0; i + 1 < s->nl && (s->w >> (i + 1)) >= (x1 - x0) * 0.5 * 0.71 && (s->h >> (i + 1)) >= (y1 - y0) * 0.5 * 0.71; i++) ;	/* level: density 0.5, nearest */
			memset(&r, 0, sizeof(r));
			r.w = s->w >> i; r.h = s->h >> i;
			r.ix = s->lv[i]; r.ixpitch = r.w; r.sx = 1; r.pal = Raw555; r.cut = 1;	/* coloured while streaming */
		}
	}
	p[0][0] = (float)x0; p[0][1] = (float)y0;	/* TL */
	p[1][0] = (float)x0; p[1][1] = (float)y1;	/* BL */
	p[2][0] = (float)x1; p[2][1] = (float)y0;	/* TR */
	p[3][0] = (float)x1; p[3][1] = (float)y1;	/* BR */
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
#define NTY (400 / TH)	/* room for 320x400 (the automap); the rows in use: nty */
static int nty = 200 / TH, last_h;	/* tile rows of the screen on show (200 or 400 px) */
/* Src: the screen's bytes as last seen, per tile (copied when a tile changes); patches stream their
   texels straight from it as palette indices (255 see-through), so nothing is converted. It is not
   touched again before this frame's flip, which sends anything queued. */
static ubyte Src[400][320];
static ubyte all255[NTY][NTX];
static unsigned version[NTY][NTX], held[2][NTY][NTX];	/* held: the version each NV1 buffer shows (outside the 3D) */
static int src_ok, last_win[4] = { -1, -1, -1, -1 }, base_sent = -1;

/* Tiles over the 3D are drawn every frame (the 3D covers them each time), so their texels are kept
   ready: Conv holds them as ARGB1555 (255 -> transparent), rebuilt only when a tile or the palette
   changes, and streams as a plain copy. Wub 171251: the layer was 5.7 ms a frame, most of it these
   tiles' texels coloured through the palette while streaming (that loop is CPU-bound). -nv2dold: as before. */
static u16 Conv[400][320];
static unsigned conv_ver[NTY][NTX];
static int conv_gen[NTY][NTX];
int qp_over_old = 1;	/* Wub 180020: no gain (24.40 vs 24.59 fps; the layer is card-bound, texel intake + fill), so off by default; -nv2dnew turns it on */
static void conv_tile(int tx, int ty)
{
	int x, y;
	if (conv_ver[ty][tx] == version[ty][tx] && conv_gen[ty][tx] == dac_seen) return;
	for (y = 0; y < TH; y++) {
		const ubyte *s = &Src[ty * TH + y][tx * TW];
		u16 *d = &Conv[ty * TH + y][tx * TW];
		for (x = 0; x < TW; x++) d[x] = s[x] == 255 ? 0 : (u16)(Raw555[s[x]] | 0x8000);
	}
	conv_ver[ty][tx] = version[ty][tx]; conv_gen[ty][tx] = dac_seen;
}
/* n tiles across, m tile rows down (powers of two); kind 1: over the 3D (cutout), 2: outside */
static void draw_run(int tx, int ty, int n, int m, int kind, const u16 *pal)
{
	nvtexref r;
	float p[4][2];
	double sx = nvd_width() / 320.0, sy = nvd_height() / (double)(nty * TH);
	int alpha = !qp_over_opaque, i, j;
	memset(&r, 0, sizeof(r));
	r.w = n * TW; r.h = m * TH;
	if (kind == 1 && !qp_over_old && !qp_over_opaque) {
		for (j = 0; j < m; j++) for (i = 0; i < n; i++) conv_tile(tx + i, ty + j);
		r.p = &Conv[ty * TH][tx * TW]; r.pitch = 320;
	} else {
		r.ix = &Src[ty * TH][tx * TW]; r.ixpitch = 320; r.sx = 1; r.pal = pal; r.cut = alpha;
	}
	p[0][0] = (float)(tx * TW * sx); p[0][1] = (float)(ty * TH * sy);
	p[1][0] = p[0][0]; p[1][1] = (float)((ty + m) * TH * sy);
	p[2][0] = (float)((tx + n) * TW * sx); p[2][1] = p[0][1];
	p[3][0] = p[2][0]; p[3][1] = p[1][1];
	if (!qp_over_nosend) nvd_patch(&r, (const float (*)[2])p, 4, alpha);
	qp_ov_patches++; qp_ov_texels += (double)r.w * r.h;
}

/* at the flip, after the 3D (qpnv.c) */
double qp_ov_cyc;	/* whole run: CPU cycles in qp_overlay (incl. sending) */
void qp_overlay(void)
{
	const ubyte *scr = qp_screen_shown();
	int b = nvd_is_hw() ? (qp_nv_flips & 1) : 0, win[4] = { 0, 0, 0, 0 }, have3d = 0, tx, ty, k;
	double t0;
	if (!qp_over_on || !scr || qp_screen_w != 320 || (qp_screen_h != 200 && qp_screen_h != 400)) return;	/* game modes (320x200) and the automap (320x400) */
	if (qp_screen_h != last_h) {	/* a mode change (automap in or out): everything again */
		last_h = qp_screen_h; nty = qp_screen_h / TH;
		src_ok = 0; memset(held, 0xff, sizeof(held)); memset(conv_ver, 0xff, sizeof(conv_ver));
	}
	t0 = nvd_rdtsc();
	palette_check();
	{
		int x, y, w, h;
		qp_face_saw_3d(&x, &y, &w, &h);
		if (w > 0) { win[0] = x; win[1] = y; win[2] = x + w; win[3] = y + h; have3d = 1; }
	}
	if (memcmp(win, last_win, sizeof(win))) { memcpy(last_win, win, sizeof(win)); memset(held, 0xff, sizeof(held)); }
	{	/* a palette change shows everywhere (a load, fade or flash); -nv2dflashwin: loads and fades only */
		int g = qp_over_flashwin ? qp_dac_base_gen : qp_dac_gen;
		if (base_sent != g) { base_sent = g; memset(held, 0xff, sizeof(held)); }
	}	/* a load or fade: everything again */
	qp_face_clip_none();
	{
	static int K[NTY][NTX];
	for (ty = 0; ty < nty; ty++) {
		int *kind = K[ty], y0 = ty * TH;
		int rows_in = have3d && y0 < win[3] && y0 + TH > win[1];
		for (tx = 0; tx < NTX; tx++) {
			int x0 = tx * TW, y;
			const unsigned *p = (const unsigned *)(scr + y0 * 320 + x0);
			unsigned *s = (unsigned *)&Src[y0][x0];
			unsigned d = 0;
			if (src_ok)
				for (y = 0; y < TH; y++, p += 320 / 4, s += 320 / 4) d |= (p[0] ^ s[0]) | (p[1] ^ s[1]) | (p[2] ^ s[2]) | (p[3] ^ s[3]);
			if (!src_ok || d) {	/* changed: copy it */
				unsigned a = 0xffffffffu;
				p = (const unsigned *)(scr + y0 * 320 + x0);
				s = (unsigned *)&Src[y0][x0];
				for (y = 0; y < TH; y++, p += 320 / 4, s += 320 / 4) {
					s[0] = p[0]; s[1] = p[1]; s[2] = p[2]; s[3] = p[3];
					a &= p[0] & p[1] & p[2] & p[3];
				}
				all255[ty][tx] = a == 0xffffffffu;
				version[ty][tx]++;
			}
			if (rows_in && x0 < win[2] && x0 + TW > win[0]) kind[tx] = all255[ty][tx] ? 0 : 1;	/* over the 3D: every frame unless all 3D */
			else kind[tx] = held[b][ty][tx] != version[ty][tx] ? 2 : 0;	/* outside: when this buffer doesn't show it yet */
			held[b][ty][tx] = version[ty][tx];
		}
	}
	/* runs of one kind across (1/2/4/8/16 tiles); the same run in the rows below joins it (2 or 4 rows):
	   fewer patches (-nv2dold: rows one by one) */
	for (ty = 0; ty < nty; ty++) {
		int *kind = K[ty];
		for (tx = 0; tx < NTX; ) {
			int n = 1, m = 1, kd = kind[tx], j, i;
			if (!kd) { tx++; continue; }
			while (n < 16 && tx + n * 2 <= NTX) {
				for (k = n; k < n * 2 && kind[tx + k] == kd; k++) ;
				if (k < n * 2) break;
				n *= 2;
			}
			if (!qp_over_old)
				while (m < 4 && ty + m * 2 <= nty) {	/* rows ty+m .. ty+2m-1 hold this same run */
					int ok = 1;
					for (j = m; j < m * 2 && ok; j++) {
						for (i = 0; i < n && ok; i++) ok = K[ty + j][tx + i] == kd;
					}
					if (!ok) break;
					m *= 2;
				}
			for (j = 1; j < m; j++) for (i = 0; i < n; i++) K[ty + j][tx + i] = 0;	/* taken */
			draw_run(tx, ty, n, m, kd, kd == 1 || !qp_over_flashwin ? Raw555 : Base555);
			tx += n;
		}
	}
	}
	src_ok = 1;
	if (qp_over_map && nv_frame == qp_over_map) {	/* -nv2dmap F: the tile map at frame F (. 3D only, # opaque over the 3D, + cutout over the 3D, o outside) */
		fprintf(stderr, "qpover: frame %d tile map (window %d,%d-%d,%d):\n", nv_frame, win[0], win[1], win[2], win[3]);
		for (ty = 0; ty < nty; ty++) {
			char line[NTX + 1];
			for (tx = 0; tx < NTX; tx++) {
				int x0 = tx * TW, y0 = ty * TH, y, x, any255 = 0, in = have3d && y0 < win[3] && y0 + TH > win[1] && x0 < win[2] && x0 + TW > win[0];
				for (y = 0; y < TH; y++) for (x = 0; x < TW; x++) any255 |= Src[y0 + y][x0 + x] == 255;
				line[tx] = !in ? 'o' : all255[ty][tx] ? '.' : any255 ? '+' : '#';
			}
			line[NTX] = 0;
			fprintf(stderr, "  %s\n", line);
		}
		{	/* texels over the 3D this frame: as sent (16x8 tiles), per-tile bounding boxes (powers of two), 8x4 and 4x4 tiles */
			long now = 0, bb = 0, t84 = 0, t44 = 0;
			int x, y;
			for (ty = 0; ty < nty; ty++) for (tx = 0; tx < NTX; tx++) {
				int x0 = tx * TW, y0 = ty * TH, in = have3d && y0 < win[3] && y0 + TH > win[1] && x0 < win[2] && x0 + TW > win[0];
				int mx0 = 99, mx1 = -1, my0 = 99, my1 = -1, w, h, a, c;
				if (!in || all255[ty][tx]) continue;
				now += TW * TH;
				for (y = 0; y < TH; y++) for (x = 0; x < TW; x++) if (Src[y0 + y][x0 + x] != 255) { if (x < mx0) mx0 = x; if (x > mx1) mx1 = x; if (y < my0) my0 = y; if (y > my1) my1 = y; }
				for (w = 2; w < mx1 - mx0 + 1; w <<= 1) ;
				for (h = 2; h < my1 - my0 + 1; h <<= 1) ;
				bb += w * h;
				for (a = 0; a < 2; a++) for (c = 0; c < 2; c++) {
					int any = 0;
					for (y = 0; y < 4; y++) for (x = 0; x < 8; x++) if (Src[y0 + c * 4 + y][x0 + a * 8 + x] != 255) any = 1;
					if (any) t84 += 32;
				}
				for (a = 0; a < 4; a++) for (c = 0; c < 2; c++) {
					int any = 0;
					for (y = 0; y < 4; y++) for (x = 0; x < 4; x++) if (Src[y0 + c * 4 + y][x0 + a * 4 + x] != 255) any = 1;
					if (any) t44 += 16;
				}
			}
			fprintf(stderr, "qpover: texels over the 3D: 16x8 tiles %ld, tile bounding boxes %ld, 8x4 tiles %ld, 4x4 tiles %ld\n", now, bb, t84, t44);
		}
	}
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
