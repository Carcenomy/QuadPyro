/* qpnv.c: Parallax's game on the QuadPyro NV1 device (src/nvdev.c). First stage: geometry check.
   Each polygon the 3D lib hands the TEXMAP seam (already projected and clipped by Parallax's code)
   is drawn as a flat-shaded triangle fan in the bitmap's average colour scaled by the vertex light,
   into a 640x480 frame (SIM backend on any PC; the NV1 itself with /DQP_NV1). Textured patches come
   next (the full-speed path intercepts g3_draw_tmap before clipping; see docs/port-plan.md).
   -nvdump N writes frame N of a timedemo to nvframe.bmp. */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include "qpcompat.h"
#include "gr.h"
#include "3d.h"
#pragma pack(push, 8)	/* nvdev.c is built with default packing; Parallax code with /Zp1 */
#include "../nvdev.h"
#pragma pack(pop)

int FindArg(char *s);
extern char *Args[];
extern int qp_screen_w, qp_screen_h;
extern unsigned char *qp_screen_base(void);

/* nvdev.c's helpers (src/util.c is not linked: its qp_rand would replace Watcom's) */
void qp_log(const char *fmt, ...) { va_list a; va_start(a, fmt); vfprintf(stderr, fmt, a); va_end(a); }
void qp_fatal(const char *fmt, ...) { va_list a; va_start(a, fmt); vfprintf(stderr, fmt, a); va_end(a); exit(1); }
void *qp_alloc(size_t n) { void *p = calloc(1, n ? n : 1); if (!p) qp_fatal("qpnv: out of memory (%u)\n", (unsigned)n); return p; }

static int nv_up, nv_frame, nv_dump = -1;

static void nv_close(void) { if (nv_up) nvd_shutdown(); nv_up = 0; }

static void nv_open(void)
{
	int t;
	if (nv_up) return;
	if (!nvd_init(NULL, 640, 480, 0, 0)) qp_fatal("qpnv: nvd_init failed\n");
	nv_up = 1;
	atexit(nv_close);
	if ((t = FindArg("-nvdump")) != 0 && Args[t + 1]) nv_dump = atoi(Args[t + 1]);
	nvd_begin_frame();
}

/* frame boundary (called once per game frame, from calc_frame_time via the timedemo hook) */
void qp_nv_frame(void)
{
	if (!nv_up) { nv_open(); return; }
	nvd_flip();
	if (nv_frame == nv_dump) {
		nvd_write_bmp("nvframe.bmp");
		fprintf(stderr, "qpnv: frame %d written to nvframe.bmp\n", nv_frame);
	}
	nv_frame++;
	nvd_begin_frame();
}

/* average colour of a bitmap (palette, 6-bit) -> cached per bitmap */
#define AVG_N 1024
static struct { grs_bitmap *bm; int r, g, b; } avg[AVG_N];
static void bitmap_avg(grs_bitmap *bm, int *r, int *g, int *b)
{
	unsigned h = ((unsigned)bm >> 4) & (AVG_N - 1);
	if (avg[h].bm != bm) {
		long sr = 0, sg = 0, sb = 0, n = 0;
		int x, y;
		if (!(bm->bm_flags & BM_FLAG_RLE) && bm->bm_data)
			for (y = 0; y < bm->bm_h; y += 2)
				for (x = 0; x < bm->bm_w; x += 2) {
					int c = bm->bm_data[y * bm->bm_rowsize + x];
					if (c == 255) continue;
					sr += gr_palette[c * 3]; sg += gr_palette[c * 3 + 1]; sb += gr_palette[c * 3 + 2]; n++;
				}
		if (!n) { sr = sg = sb = 32; n = 1; }
		avg[h].bm = bm; avg[h].r = (int)(sr / n); avg[h].g = (int)(sg / n); avg[h].b = (int)(sb / n);
	}
	*r = avg[h].r; *g = avg[h].g; *b = avg[h].b;
}

/* canvas coordinates (fix) -> 640x480 */
static void to_screen(const g3s_point *p, float *out)
{
	unsigned char *base = qp_screen_base();
	int off = (int)(grd_curcanv->cv_bitmap.bm_data - base), ox = 0, oy = 0;
	if (base && off >= 0 && off < qp_screen_w * qp_screen_h && grd_curcanv->cv_bitmap.bm_rowsize == qp_screen_w) {
		ox = off % qp_screen_w; oy = off / qp_screen_w;
	}
	out[0] = (float)((p->p3_sx / 65536.0 + ox) * 640.0 / (qp_screen_w ? qp_screen_w : 320));
	out[1] = (float)((p->p3_sy / 65536.0 + oy) * 480.0 / (qp_screen_h ? qp_screen_h : 200));
}

static void fan(grs_bitmap *bm, int n, g3s_point **v, int lit)
{
	int r, g, b, k;
	long l = 0;
	float tri[3][2];
	if (!nv_up || n < 3) return;
	bitmap_avg(bm, &r, &g, &b);
	if (lit) {
		for (k = 0; k < n; k++) l += v[k]->p3_l;
		l /= n;
		if (l < 0) l = 0;
		if (l > 65536) l = 65536;
		r = (int)(r * l >> 16); g = (int)(g * l >> 16); b = (int)(b * l >> 16);
	}
	to_screen(v[0], tri[0]);
	for (k = 1; k + 1 < n; k++) {
		to_screen(v[k], tri[1]);
		to_screen(v[k + 1], tri[2]);
		nvd_tri((const float (*)[2])tri, (unsigned)(((r >> 1) << 10) | ((g >> 1) << 5) | (b >> 1)));
	}
}

void qp_nv_tmap(grs_bitmap *bm, int n, g3s_point **v) { fan(bm, n, v, !(bm->bm_flags & BM_FLAG_NO_LIGHTING)); }
void qp_nv_flat(grs_bitmap *bm, int n, g3s_point **v) { fan(bm, n, v, 1); }

/* gr_upoly_tmap: flat polygon in the canvas colour; vert = nverts (x, y) fix pairs, canvas space */
void qp_nv_upoly(int n, int *vert)
{
	g3s_point pt[16], *pp[16];
	grs_bitmap fake;
	int k, c = grd_curcanv->cv_color & 255;
	if (!nv_up || n < 3 || n > 16) return;
	for (k = 0; k < n; k++) { pt[k].p3_sx = vert[k * 2]; pt[k].p3_sy = vert[k * 2 + 1]; pt[k].p3_l = 65536; pp[k] = &pt[k]; }
	{
		int r = gr_palette[c * 3], g = gr_palette[c * 3 + 1], b = gr_palette[c * 3 + 2];
		float tri[3][2];
		(void)fake;
		to_screen(pp[0], tri[0]);
		for (k = 1; k + 1 < n; k++) {
			to_screen(pp[k], tri[1]);
			to_screen(pp[k + 1], tri[2]);
			nvd_tri((const float (*)[2])tri, (unsigned)(((r >> 1) << 10) | ((g >> 1) << 5) | (b >> 1)));
		}
	}
}
