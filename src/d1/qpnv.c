/* qpnv.c: Parallax's game on the QuadPyro NV1 device (src/nvdev.c). First stage: geometry check.
   Each polygon the 3D lib hands the TEXMAP seam (already projected and clipped by Parallax's code)
   is drawn as a flat-shaded triangle fan in the bitmap's average colour scaled by the vertex light,
   into a 640x480 frame (SIM backend on any PC; the NV1 itself with /DQP_NV1). Textured patches come
   next (the full-speed path intercepts g3_draw_tmap before clipping; see docs/port-plan.md).
   -nvdump N writes frame N of a timedemo to nvframe.bmp. */
#define WIN32_LEAN_AND_MEAN	/* dlgs.h #defines scr1, a parameter name in VECMAT.H */
#include <windows.h>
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

static int nv_up, nv_dump = -1;
int nv_frame;	/* qpface.c logs it */
extern int qp_face_on, qp_face_nosubmit;	/* qpface.c */
void qp_face_canvas_clip(void);
void qp_face_tri(const float (*p)[2], unsigned col);
void qp_face_flush(void);
extern int qp_face_occ;
void qp_face_set_waste(double px);
void qp_face_set_density(double d);
void qp_face_set_level_slack(double f);
void qp_face_set_depth_ratio(double r);

static HWND nv_wnd;
static void nv_close(void) { if (nv_up) nvd_shutdown(); nv_up = 0; }
/* qpplat.c's crash handler: the NV1 must be closed on every exit path */
void qp_nv_crash_close(void) { nv_close(); }

static LRESULT CALLBACK nv_wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	if (m == WM_SETCURSOR) { SetCursor(NULL); return TRUE; }
	return DefWindowProcA(h, m, w, l);
}

static void nv_open(void)
{
	int t;
	if (nv_up) return;
#ifdef QP_NV1
	{	/* the NV1 build: fullscreen 640x480 popup over the 640x480x16 desktop */
		WNDCLASSA wc;
		memset(&wc, 0, sizeof(wc));
		wc.lpfnWndProc = nv_wndproc; wc.hInstance = GetModuleHandle(NULL); wc.lpszClassName = "QuadPyroD1";
		wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
		RegisterClassA(&wc);
		nv_wnd = CreateWindowA("QuadPyroD1", "QuadPyro Descent", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, NULL, NULL, wc.hInstance, NULL);
		if (!nv_wnd) qp_fatal("qpnv: no window\n");
		ShowCursor(FALSE);
		SetFocus(nv_wnd);
	}
	if (!nvd_init(nv_wnd, 640, 480, 1, 0)) qp_fatal("qpnv: nvd_init (NV1) failed\n");
#else
	(void)nv_wndproc;
	if (!nvd_init(NULL, 640, 480, 0, 0)) qp_fatal("qpnv: nvd_init failed\n");
#endif
	nv_up = 1;
	atexit(nv_close);
	if ((t = FindArg("-nvdump")) != 0 && Args[t + 1]) nv_dump = atoi(Args[t + 1]);
	if (FindArg("-nvflat")) qp_face_on = 0;	/* faces through Parallax's clipper as flat fans (stage 1) */
	if (FindArg("-nvnosubmit")) qp_face_nosubmit = 1;
	if (FindArg("-nvocc")) qp_face_occ = 1;	/* record the frame, drop pieces covered by later faces */
	if ((t = FindArg("-nvdensity")) != 0 && Args[t + 1]) qp_face_set_density(atof(Args[t + 1]));	/* texels per screen px */
	if ((t = FindArg("-nvwaste")) != 0 && Args[t + 1]) qp_face_set_waste(atof(Args[t + 1]));	/* box-split threshold (px) */	/* all face work, nothing sent: the CPU cost alone */
	if ((t = FindArg("-nvlevel")) != 0 && Args[t + 1]) qp_face_set_level_slack(atof(Args[t + 1]));	/* rip level rule */
	if ((t = FindArg("-nvdepth")) != 0 && Args[t + 1]) qp_face_set_depth_ratio(atof(Args[t + 1]));	/* far/near depth before a split */
	nvd_begin_frame();
}

extern int qp_face_on;
void qp_face_newframe(void);
double qp_nv_texels, qp_nv_submit_cyc, qp_nv_fill;	/* whole run: texels; CPU cycles inside draw calls; clipped bounding fill (px) */	/* whole run: texels streamed */
long qp_nv_qp, qp_nv_bp, qp_nv_oor;	/* whole run: QTex / BTex patches, patches refused (out of range) */
double qp_nv_wait_total;	/* ms spent waiting on the card, whole run (qptdemo.c reports it) */

/* frame boundary (called once per game frame, from calc_frame_time via the timedemo hook) */
void qp_nv_frame(void)
{
	if (!nv_up) { nv_open(); return; }
	{
		MSG msg;
		while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
		if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) {	/* until the DirectInput feed: Esc aborts */
			fprintf(stderr, "qpnv: Esc: aborted at frame %d\n", nv_frame);
			exit(2);	/* atexit: NvClose */
		}
	}
	qp_face_flush();	/* the recorded frame: occlusion, then everything in Parallax's order */
	nvd_flip();
	if (nv_frame == nv_dump) {
		nvd_write_bmp("nvframe.bmp");
		fprintf(stderr, "qpnv: frame %d written to nvframe.bmp\n", nv_frame);
	}
	nv_frame++;
	qp_nv_wait_total += nvd_wait_ms();
	qp_nv_qp += Nvd.qpatches; qp_nv_bp += Nvd.bpatches; qp_nv_texels += Nvd.texels; qp_nv_oor += Nvd.oor; qp_nv_submit_cyc += Nvd.submit_cyc; qp_nv_fill += Nvd.fillpx;
	qp_face_newframe();	/* this frame's waits on the card (previous flip's vblank, queue) */
	nvd_begin_frame();	/* resets the device's per-frame wait */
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
void qp_canvas_origin(int *ox, int *oy);	/* qpface.c */
static void to_screen(const g3s_point *p, float *out)
{
	int ox, oy;
	qp_canvas_origin(&ox, &oy);
	out[0] = (float)((p->p3_sx / 65536.0 + ox) * 640.0 / (qp_screen_w ? qp_screen_w : 320));
	out[1] = (float)((p->p3_sy / 65536.0 + oy) * 480.0 / (qp_screen_h ? qp_screen_h : 200));
}

static void fan(grs_bitmap *bm, int n, g3s_point **v, int lit)
{
	int r, g, b, k;
	long l = 0;
	float tri[3][2];
	if (!nv_up || n < 3) return;
	qp_face_canvas_clip();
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
		qp_face_tri((const float (*)[2])tri, (unsigned)(((r >> 1) << 10) | ((g >> 1) << 5) | (b >> 1)));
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
	qp_face_canvas_clip();
	for (k = 0; k < n; k++) { pt[k].p3_sx = vert[k * 2]; pt[k].p3_sy = vert[k * 2 + 1]; pt[k].p3_l = 65536; pp[k] = &pt[k]; }
	{
		int r = gr_palette[c * 3], g = gr_palette[c * 3 + 1], b = gr_palette[c * 3 + 2];
		float tri[3][2];
		(void)fake;
		to_screen(pp[0], tri[0]);
		for (k = 1; k + 1 < n; k++) {
			to_screen(pp[k], tri[1]);
			to_screen(pp[k + 1], tri[2]);
			qp_face_tri((const float (*)[2])tri, (unsigned)(((r >> 1) << 10) | ((g >> 1) << 5) | (b >> 1)));
		}
	}
}
