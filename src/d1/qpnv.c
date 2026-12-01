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
int nv_frame;	/* 3D frames (qpface.c logs it; -nvshot counts it) */
int qp_nv_flips;	/* every flip, 3D or 2D-only (qpover.c: which buffer is the back one) */
extern int qp_face_on, qp_face_nosubmit;	/* qpface.c */
void qp_face_canvas_clip(void);
void qp_face_tri(const float (*p)[2], unsigned col);
void qp_face_flush(void);
extern int qp_face_occ;
void qp_face_set_waste(double px);
void qp_face_set_density(double d);
void qp_face_set_density_low(double d);
double qp_face_density(void);
static void shot_parse(const char *s);
void qp_overlay(void);	/* qpover.c */
extern int qp_over_on, qp_over_nosend, qp_over_opaque, qp_spr_off, qp_obj_on;
void qp_face_set_level_slack(double f);
extern int qp_face_curves, qp_obj_fast, qp_face_fastgrid, qp_face_prof, qp_interp_c, qp_over_flashwin, qp_sow_on;
extern int qp_model_flat_px, qp_model_small;
void qp_face_set_curve_deg(double d);
void qp_face_set_trim_tex(double n);
void qp_face_set_depth_ratio(double r);

static HWND nv_wnd;
int qp_nv_is_up(void) { return nv_up; }
static void nv_close(void) { if (nv_up) nvd_shutdown(); nv_up = 0; }
/* qpplat.c's crash handler: the NV1 must be closed on every exit path */
void qp_nv_crash_close(void) { nv_close(); }

void qp_over_invalidate(void);	/* qpover.c */
void qp_input_poll(void);	/* qpinput.c */
void key_handler_qp(unsigned char qp_sc);	/* BIOS/KEY.C: Parallax's int 9 handler, fed one byte at a time */
extern int qp_timedemo_on;	/* qptdemo.c */
static LRESULT CALLBACK nv_wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	switch (m) {
	case WM_SETCURSOR: SetCursor(NULL); return TRUE;
	case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP: {
		/* the PC keyboard's set-1 bytes, as the int 9 handler read them from port 0x60: an E0 prefix
		   for extended keys, then the scancode, | 0x80 on release; Windows' repeats are the typematic
		   repeats KEY.C already handles */
		unsigned sc = (unsigned)(l >> 16) & 0xff;
		int up = (m == WM_KEYUP || m == WM_SYSKEYUP);
		if (!sc) return 0;
		if (l & (1L << 24)) key_handler_qp(0xe0);
		key_handler_qp((unsigned char)(sc | (up ? 0x80 : 0)));
		return 0;	/* Alt / F10 must not open the window menu */
	}
	case WM_SYSCHAR: case WM_CHAR: return 0;
	case WM_SYSCOMMAND:
		if ((w & 0xfff0) == SC_KEYMENU || (w & 0xfff0) == SC_SCREENSAVE || (w & 0xfff0) == SC_MONITORPOWER) return 0;
		break;
	case WM_CLOSE: return 0;	/* the game quits through its own menu */
	case WM_ERASEBKGND: return 1;	/* never paint over the NV1's buffers */
	case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps); qp_over_invalidate(); return 0; }
	case WM_ACTIVATEAPP: qp_over_invalidate(); break;
	}
	return DefWindowProcA(h, m, w, l);
}

/* the game's window: the NV1 build's fullscreen popup; the SIM build a hidden one (DirectSound) */
HWND qp_main_window(void)
{
	WNDCLASSA wc;
	if (nv_wnd) return nv_wnd;
	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = nv_wndproc; wc.hInstance = GetModuleHandle(NULL); wc.lpszClassName = "QuadPyroD1";
	wc.hbrBackground = NULL;
	wc.hIcon = LoadIconA(wc.hInstance, MAKEINTRESOURCEA(1));	/* res/quadpyro.rc: taskbar, Alt-Tab */
	RegisterClassA(&wc);
#ifdef QP_NV1
	nv_wnd = CreateWindowA("QuadPyroD1", "QuadPyro Descent", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, NULL, NULL, wc.hInstance, NULL);
	if (!nv_wnd) qp_fatal("qpnv: no window\n");
	ShowCursor(FALSE);
	SetForegroundWindow(nv_wnd);
	SetFocus(nv_wnd);
#else
	nv_wnd = CreateWindowA("QuadPyroD1", "QuadPyro Descent (SIM)", WS_POPUP, 0, 0, 64, 48, NULL, NULL, wc.hInstance, NULL);
#endif
	return nv_wnd;
}

static void nv_open(void)
{
	int t;
	if (nv_up) return;
#ifdef QP_NV1
	qp_main_window();	/* the NV1 build: fullscreen 640x480 popup over the 640x480x16 desktop */
	if (!nvd_init(nv_wnd, 640, 480, 1, 0)) qp_fatal("qpnv: nvd_init (NV1) failed\n");
#else
	if (!nvd_init(NULL, 640, 480, 0, 0)) qp_fatal("qpnv: nvd_init failed\n");
#endif
	nv_up = 1;
	atexit(nv_close);
	if ((t = FindArg("-nvdump")) != 0 && Args[t + 1]) nv_dump = atoi(Args[t + 1]);
	if (FindArg("-nv2doff")) qp_over_on = 0;
	if (FindArg("-nv2dnosend")) qp_over_nosend = 1;
	if (FindArg("-nv2dopaque")) qp_over_opaque = 1;
	if (FindArg("-nv2dnew")) { extern int qp_over_old; qp_over_old = 0; }	/* 2D layer: ready ARGB1555 texels over the 3D, joined rows (no gain on Wub 180020) */
	if ((t = FindArg("-nv2dmap")) != 0 && Args[t + 1]) { extern int qp_over_map; qp_over_map = atoi(Args[t + 1]); }
	if (FindArg("-nvnosprite")) qp_spr_off = 1;
	if (FindArg("-nvobjflat")) qp_obj_on = 0;
	if (FindArg("-nvflatwalls")) qp_face_curves = 0;	/* no curved mine sides */
	if (FindArg("-nvflattris")) { extern int qp_face_tri_curves; qp_face_tri_curves = 0; }	/* triangulated sides as Parallax's two flat triangles */
	if (FindArg("-nvobjslow")) qp_obj_fast = 0;
	if (FindArg("-nvslowgrid")) qp_face_fastgrid = 0;
	if (FindArg("-nvfaceprof")) qp_face_prof = 1;
	if (FindArg("-nvinterpasm")) qp_interp_c = 0;
	if (FindArg("-nvnosow")) qp_sow_on = 0;	/* models as Parallax drew them (no DESCENT.SOW) */
	if (FindArg("-nv2dflashwin")) qp_over_flashwin = 1;
	if ((t = FindArg("-nvtrimtex")) != 0 && Args[t + 1]) qp_face_set_trim_tex(atof(Args[t + 1]));	/* trims must save this many texels */	/* flashes in the 3D window only */	/* Parallax's asm model interpreter (qpinterp.c: the C one) */	/* stage timings of the wall path (timedemo line) */	/* flat walls' grids evaluated point by point */	/* robots through the walls' full path */
	if ((t = FindArg("-nvcurvedeg")) != 0 && Args[t + 1]) qp_face_set_curve_deg(atof(Args[t + 1]));
	if ((t = FindArg("-nvshot")) != 0 && Args[t + 1]) shot_parse(Args[t + 1]);
	if (FindArg("-nvexpandtime")) nvd_expand_time = 1;
	nvd_old_loops = 1;	/* 163134 on Wub: the row loop was slower (expand 23.3 ms vs 17.8): the old loop again */
	if (FindArg("-nvnewloops")) nvd_old_loops = 0;	/* the row loop (stream_uv), for timing */
	if ((t = FindArg("-nvmodelflat")) != 0) qp_model_flat_px = Args[t + 1] && Args[t + 1][0] != '-' ? (!strcmp(Args[t + 1], "all") ? 1 << 30 : atoi(Args[t + 1])) : 24;
	if ((t = FindArg("-nvmodelsmall")) != 0) { qp_model_small = Args[t + 1] && Args[t + 1][0] != '-' ? atoi(Args[t + 1]) : 16; if (qp_model_small != 8 && qp_model_small != 16 && qp_model_small != 32) qp_model_small = 16; }
	if (FindArg("-nvlooptest")) nvd_loop_test = 1;	/* SIM: new texel loop checked against the old, every patch */	/* time the texel loops into RAM first (CPU share of streaming) */
	if (FindArg("-nvflat")) qp_face_on = 0;	/* faces through Parallax's clipper as flat fans (stage 1) */
	if (FindArg("-nvnosubmit")) qp_face_nosubmit = 1;
	if (FindArg("-nvocc")) qp_face_occ = 1;	/* record the frame, drop pieces covered by later faces */
	if ((t = FindArg("-nvdensity")) != 0 && Args[t + 1]) qp_face_set_density(atof(Args[t + 1]));	/* texels per screen px */
	if ((t = FindArg("-nvdensitylow")) != 0 && Args[t + 1]) qp_face_set_density_low(atof(Args[t + 1]));	/* adaptive floor (0.35) */
	if ((t = FindArg("-nvwaste")) != 0 && Args[t + 1]) qp_face_set_waste(atof(Args[t + 1]));	/* box-split threshold (px) */	/* all face work, nothing sent: the CPU cost alone */
	if ((t = FindArg("-nvlevel")) != 0 && Args[t + 1]) qp_face_set_level_slack(atof(Args[t + 1]));	/* rip level rule */
	if ((t = FindArg("-nvdepth")) != 0 && Args[t + 1]) qp_face_set_depth_ratio(atof(Args[t + 1]));	/* far/near depth before a split */
	nvd_begin_frame();
}

extern int qp_face_on;
void qp_face_newframe(void);
void qp_face_saw_3d(int *x, int *y, int *w, int *h);	/* qpface.c */
double qp_nv_texels, qp_nv_submit_cyc, qp_nv_fill;	/* whole run: texels; CPU cycles inside draw calls; clipped bounding fill (px) */	/* whole run: texels streamed */
long qp_nv_qp, qp_nv_bp, qp_nv_oor;	/* whole run: QTex / BTex patches, patches refused (out of range) */
double qp_nv_wait_total;	/* ms spent waiting on the card, whole run (qptdemo.c reports it) */

/* -nvshot N[,N...]: screenshots of those frames as shotNNNNN.bmp in the working directory (on Wub, the
   build folder on the share, so they come back with the logs). NV1: what the screen shows, read back
   through GDI after the flip has had time to happen (a few vblanks; the timing of that frame suffers).
   SIM: the simulator's frame. */
#define MAX_SHOTS 32
static int shots[MAX_SHOTS], nshots;
static void shot_parse(const char *s)
{
	while (*s && nshots < MAX_SHOTS) {
		shots[nshots++] = atoi(s);
		while (*s && *s != ',') s++;
		if (*s == ',') s++;
	}
}
static int shot_wanted(int f) { int i; for (i = 0; i < nshots; i++) if (shots[i] == f) return 1; return 0; }
static void shot(int f)
{
	char name[32];
	sprintf(name, "shot%05d.bmp", f);
#ifdef QP_NV1
	{
		HDC sdc, mdc;
		HBITMAP bmp, old;
		BITMAPINFO bi;
		void *bits = NULL;
		int w = 640, h = 480, ok = 0;
		Sleep(60);	/* the flip happens at the next vblank */
		memset(&bi, 0, sizeof(bi));
		bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = h;
		bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 24; bi.bmiHeader.biCompression = BI_RGB;
		sdc = GetDC(NULL);
		mdc = CreateCompatibleDC(sdc);
		bmp = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
		if (mdc && bmp && bits) {
			old = (HBITMAP)SelectObject(mdc, bmp);
			ok = BitBlt(mdc, 0, 0, w, h, sdc, 0, 0, SRCCOPY);
			GdiFlush();
			SelectObject(mdc, old);
		}
		if (ok) {
			FILE *fp = fopen(name, "wb");
			if (fp) {
				BITMAPFILEHEADER fh;
				int size = ((w * 3 + 3) & ~3) * h;
				memset(&fh, 0, sizeof(fh));
				fh.bfType = 0x4d42; fh.bfOffBits = sizeof(fh) + sizeof(bi.bmiHeader); fh.bfSize = fh.bfOffBits + size;
				fwrite(&fh, sizeof(fh), 1, fp); fwrite(&bi.bmiHeader, sizeof(bi.bmiHeader), 1, fp); fwrite(bits, size, 1, fp);
				fclose(fp);
			} else ok = 0;
		}
		fprintf(stderr, "qpnv: frame %d: screenshot %s %s (GDI screen copy)\n", f, name, ok ? "written" : "FAILED");
		if (bmp) DeleteObject(bmp);
		if (mdc) DeleteDC(mdc);
		ReleaseDC(NULL, sdc);
	}
#else
	nvd_write_bmp(name);
	fprintf(stderr, "qpnv: frame %d: screenshot %s written (simulator frame)\n", f, name);
#endif
}

static DWORD last_3d_flip, last_present;
static int in_pump, pump_spaced;	/* spaced pump calls since the last 3D flip */
static double pump_last_ms;
static double qp_ms(void)	/* QPC in ms (GetTickCount ticks in 55 ms steps on Win95) */
{
	static LARGE_INTEGER f;
	LARGE_INTEGER n;
	if (!f.QuadPart) QueryPerformanceFrequency(&f);
	QueryPerformanceCounter(&n);
	return (double)n.QuadPart * 1000.0 / (double)f.QuadPart;
}
static void pump_messages(void)
{
	MSG msg;
	while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);	/* no TranslateMessage: KEY.C makes its own characters */
}
/* Parallax's waiting loops (KEY.C's key_inkey / key_checkch / key_getch ..., the VGA retrace wait,
   the timer) call this: Windows messages (the keyboard) are taken, and while no 3D frame has been
   drawn for a while (title screens, menus, briefings, scores) the 320x200 screen is shown through the
   2D layer at up to ~35 Hz.
   Only once Parallax is really waiting: no 3D flip for 120 ms (QPC) AND the pump called at least 4
   times since, 10 ms or more apart. In flight the pump runs once a frame (ReadControls' key loop, just
   after the flip), so a slow frame (Wub 143610: a ~100 ms frame as a robot came into view) no longer
   counts as "no 3D": it used to present a 2D-only frame there, the 3D window black for one frame. */
void qp_pump(void)
{
	DWORD now;
	double ms;
	if (in_pump) return;
	in_pump = 1;
	ms = qp_ms();
	now = (DWORD)ms;
	if (ms - pump_last_ms >= 10.0) { pump_spaced++; pump_last_ms = ms; }
	if (!nv_up) nv_open();
	pump_messages();
	qp_input_poll();
	if (nv_up && now - last_3d_flip > 120 && pump_spaced >= 4 && now - last_present >= 28) {
		if (now - last_3d_flip < 2000 && last_present < last_3d_flip)	/* the first 2D screen after 3D (a menu opening; should never be mid-flight) */
			fprintf(stderr, "qpnv: frame %d: 2D-only screen %lu ms after the last 3D flip%s", nv_frame, (unsigned long)(now - last_3d_flip), "\n");
		last_present = now;
		qp_face_newframe();	/* no 3D this frame: the whole screen is 2D */
		qp_overlay();
		nvd_flip();
		qp_nv_flips++;
		nvd_begin_frame();
	}
	in_pump = 0;
}

/* GAME.C show_boxed_message ("Prepare for Descent...", "Pause", ...; d1patches.py): on DOS the box was
   on the VGA screen as soon as it was drawn. Here a 2D screen only reaches the NV1 when Parallax waits
   for a key (qp_pump), and a level load never does, so the box never showed: present it now. */
void qp_show_now(void)
{
	if (in_pump) return;
	if (!nv_up) nv_open();
	if (!nv_up || qp_screen_w != 320 || (qp_screen_h != 200 && qp_screen_h != 400)) return;	/* screens the 2D layer shows */
	qp_face_newframe();	/* no 3D in this present: the whole screen is 2D */
	qp_overlay();
	nvd_flip();
	qp_nv_flips++;
	nvd_begin_frame();
	last_present = (DWORD)qp_ms();
}

/* Save-game thumbnails (STATE.C, d1patches.py). Parallax renders the view into a 100x50 canvas
   (render_frame(0)); here render_frame draws on the NV1, so the canvas stayed as allocated (black with
   junk). render_frame(0) still runs (it marks segments visited for the automap, as on DOS), but what it
   recorded for the NV1 is dropped, and the canvas gets the last game frame instead: the 3D window as
   shown on screen when the save menu opened (cropped to the thumbnail's shape, box-averaged, matched to
   the game palette). It includes the HUD drawn over the 3D (reticle, messages); Parallax's had none. */
static int thumb_win[4];	/* the last flipped frame's 3D window on the 320x200 screen: x, y, w, h */
static unsigned char thumb[100 * 50];
static int thumb_ok;
int gr_find_closest_color(int r, int g, int b);	/* 2D/PALETTE.C: 6-bit components, the game palette */
void qp_face_discard(void);	/* qpface.c */
void qp_thumb_grab(void)
{
	double sx, sy, X0, Y0, W, H;
	int tx, ty;
	unsigned char *rgb = NULL;	/* 640x480, top-down, 3 bytes per pixel (B, G, R) */
	thumb_ok = 0;
	if (!nv_up || thumb_win[2] <= 0 || thumb_win[3] <= 0) return;
	sx = nvd_width() / 320.0; sy = nvd_height() / 200.0;
	X0 = thumb_win[0] * sx; Y0 = thumb_win[1] * sy; W = thumb_win[2] * sx; H = thumb_win[3] * sy;
	/* the load menu shows the 100x50 thumbnail on the 320x200 screen, so its shape is 100 : 60 */
	if (W * 60.0 > H * 100.0) { double nw = H * 100.0 / 60.0; X0 += (W - nw) / 2; W = nw; }
	else { double nh = W * 60.0 / 100.0; Y0 += (H - nh) / 2; H = nh; }
	rgb = (unsigned char *)malloc(640 * 480 * 3);
	if (!rgb) return;
#ifdef QP_NV1
	{	/* what the screen shows, through GDI (as -nvshot does) */
		HDC sdc, mdc;
		HBITMAP bmp, old;
		BITMAPINFO bi;
		void *bits = NULL;
		int ok = 0;
		Sleep(40);	/* the last flip happens at a vblank */
		memset(&bi, 0, sizeof(bi));
		bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = 640; bi.bmiHeader.biHeight = -480;	/* top-down */
		bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 24; bi.bmiHeader.biCompression = BI_RGB;
		sdc = GetDC(NULL);
		mdc = CreateCompatibleDC(sdc);
		bmp = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
		if (mdc && bmp && bits) {
			old = (HBITMAP)SelectObject(mdc, bmp);
			ok = BitBlt(mdc, 0, 0, 640, 480, sdc, 0, 0, SRCCOPY);
			GdiFlush();
			SelectObject(mdc, old);
			if (ok) memcpy(rgb, bits, 640 * 480 * 3);	/* 1920 bytes a row: no padding */
		}
		if (bmp) DeleteObject(bmp);
		if (mdc) DeleteDC(mdc);
		ReleaseDC(NULL, sdc);
		if (!ok) { free(rgb); fprintf(stderr, "qpnv: save thumbnail: screen copy failed\n"); return; }
	}
#else
	{	/* the simulator's frame (RGB555) */
		const u16 *f = nvd_sim_frame();
		int i;
		if (!f) { free(rgb); return; }
		for (i = 0; i < 640 * 480; i++) {
			unsigned c = f[i];
			rgb[i * 3] = (unsigned char)((c & 31) << 3); rgb[i * 3 + 1] = (unsigned char)(((c >> 5) & 31) << 3); rgb[i * 3 + 2] = (unsigned char)(((c >> 10) & 31) << 3);
		}
	}
#endif
	for (ty = 0; ty < 50; ty++)
		for (tx = 0; tx < 100; tx++) {
			int x0 = (int)(X0 + W * tx / 100), x1 = (int)(X0 + W * (tx + 1) / 100), y0 = (int)(Y0 + H * ty / 50), y1 = (int)(Y0 + H * (ty + 1) / 50), x, y;
			long r = 0, g = 0, b = 0, n = 0;
			if (x1 <= x0) x1 = x0 + 1;
			if (y1 <= y0) y1 = y0 + 1;
			for (y = y0; y < y1 && y < 480; y++)
				for (x = x0; x < x1 && x < 640; x++) {
					const unsigned char *p = rgb + (y * 640 + x) * 3;
					b += p[0]; g += p[1]; r += p[2]; n++;
				}
			if (!n) n = 1;
			thumb[ty * 100 + tx] = (unsigned char)gr_find_closest_color((int)(r / n) >> 2, (int)(g / n) >> 2, (int)(b / n) >> 2);
		}
	free(rgb);
	thumb_ok = 1;
}
/* after STATE.C's render_frame(0) into the thumbnail canvas */
void qp_thumb_put(unsigned char *dst)
{
	if (!nv_up) return;	/* software (NV1 not opened): render_frame drew the canvas itself */
	qp_face_discard();	/* the thumbnail render's recorded faces never reach the screen */
	if (thumb_ok) memcpy(dst, thumb, sizeof(thumb));
	else memset(dst, 0, sizeof(thumb));	/* no picture: black (index 0) */
}

/* frame split (GAME.C GameLoop, d1patches.py): qp_mark(b) charges the cycles since the last mark to
   bucket b: 0 after the sounds (physics, AI, the rest of the game loop), 1 before the render (player
   stats, palette, cloak), 2 game_render_frame (Parallax's render with our walls and models), 3
   calc_frame_time and ReadControls (the NV1 frame: overlay, flip; the timer), 4 digi_sync_sounds */
double qp_mark_cyc[5];
/* input to screen: the keyboard (window messages) and mouse / joystick (DirectInput) are taken in
   qp_nv_frame just before frame N's flip; GameLoop's ReadControls then reads them and object_move_all
   moves the ship, so the first frame to show them is the next one drawn, flip N+1. Latency = from that
   poll to the moment flip N+1 is seen on screen (nvdev.c stamps each flip's switch). A press waits on
   average half a frame for the poll before that (press_to_screen adds it). Window stats, in cycles. */
static double lat_poll_at[16], lat_sum, lat_max;
static long lat_want[16], lat_next = 1, lat_n;
static void lat_collect(void)
{
	while (lat_next <= nvd_flip_done_seq) {
		int i = (int)(lat_next & 15);
		if (lat_want[i] == lat_next && nvd_flip_seq - lat_next < 15) {
			double d = nvd_flip_done_at[i] - lat_poll_at[i];
			if (d > 0) { lat_sum += d; lat_n++; if (d > lat_max) lat_max = d; }
		}
		lat_want[i] = 0;
		lat_next++;
	}
}
static void lat_track(double polled)	/* after frame N's flip: its poll first shows in the next flip */
{
	long s = nvd_flip_seq + 1;
	lat_poll_at[s & 15] = polled; lat_want[s & 15] = s;
}

void qp_mark(int b)
{
	static double last;
	double t = nvd_rdtsc();
	nvd_poll_flip();
	if (b == 3) {	/* ReadControls has run: the input it used was taken at the last poll (its key loop pumps) */
		extern double qp_input_polled_at;
		long s = nvd_flip_seq + 1;
		if (lat_want[s & 15] == s && qp_input_polled_at > lat_poll_at[s & 15]) lat_poll_at[s & 15] = qp_input_polled_at;
	}
	if (last > 0 && b >= 0 && b < 5) qp_mark_cyc[b] += t - last;
	last = t;
}

/* drops: anything this frame that was meant to be drawn and was not: patches the device refused (a
   point outside the card's range, or a size it cannot take), wall / model pieces given up after the
   deepest split, sprites refused (unknown bitmap or off the card's range), tiny pieces with the
   resample arena full. Summed per profile window (qpdrop line); the first frames with drops are also
   saved as screenshots (up to 8, at least 2 s apart; -nvnodropshot: none) so we can see what went. */
extern long qp_face_dropped, qp_spr_refused, qp_face_arena_full;
static long dw_oor, dw_dropped, dw_spr, dw_arena, dw_frames, drop_shots = -1;
static void drop_check(long oor)
{
	static long l_dropped, l_spr, l_arena;
	static int last_shot = -1000;
	long d = qp_face_dropped - l_dropped, s = qp_spr_refused - l_spr, a = qp_face_arena_full - l_arena;
	l_dropped = qp_face_dropped; l_spr = qp_spr_refused; l_arena = qp_face_arena_full;
	if (!oor && !d && !s && !a) return;
	dw_oor += oor; dw_dropped += d; dw_spr += s; dw_arena += a; dw_frames++;
	if (drop_shots < 0) drop_shots = FindArg("-nvnodropshot") ? 0 : 8;
	if (drop_shots > 0 && nv_frame - last_shot > 70 && !qp_timedemo_on) {
		drop_shots--; last_shot = nv_frame;
		fprintf(stderr, "qpdrop: frame %d: refused_patches %ld face_pieces_dropped %ld sprites_refused %ld arena_full %ld -> screenshot \n", nv_frame, oor, d, s, a);
		shot(nv_frame);
	}
}

/* play profile: one line every ~2 s of 3D frames (d1err.log), per-frame averages over that window */
extern double qp_face_cyc, qp_ov_cyc, qp_spr_texels;	/* qpface.c, qpover.c */
extern long qp_spr_total, qp_obj_polys, qp_face_copied;
extern double qp_obj_cyc, qp_obj_sub_cyc;
extern int qp_dac_gen;
static void prof_frame(void)
{
	static LARGE_INTEGER fq, last, w0;
	static double cyc0;
	static double w_max, c_face, c_ov, c_sub, tex, fill, wait, spr;
	static long n, pq, pb, objs, sprn, flashes, base_cop;
	static double base_ocyc, base_osub;
	static int dac_last;
	static double base_face, base_ov, base_sub, base_tex, base_fill, base_wait, base_spr;
	static long base_pq, base_pb, base_obj, base_sprn;
	LARGE_INTEGER now;
	double dt;
	static int td_prof = -1;
	if (td_prof < 0) td_prof = FindArg("-nvprof") != 0;	/* -nvprof: the 2 s profile lines in a timedemo too (a recorded route) */
	if (qp_timedemo_on && !td_prof) return;
	if (!fq.QuadPart) { QueryPerformanceFrequency(&fq); QueryPerformanceCounter(&last); w0 = last; cyc0 = nvd_rdtsc(); return; }
	QueryPerformanceCounter(&now);
	dt = (double)(now.QuadPart - last.QuadPart) * 1000.0 / fq.QuadPart;
	last = now;
	if (dt > w_max) w_max = dt;
	n++;
	if (qp_dac_gen != dac_last) { flashes++; dac_last = qp_dac_gen; }
	if ((double)(now.QuadPart - w0.QuadPart) / fq.QuadPart >= 2.0) {
		double secs = (double)(now.QuadPart - w0.QuadPart) / fq.QuadPart, cyc = nvd_rdtsc(), mhz = (cyc - cyc0) / secs / 1e6;
		c_face = qp_face_cyc - base_face; c_ov = qp_ov_cyc - base_ov; c_sub = qp_nv_submit_cyc - base_sub;
		tex = qp_nv_texels - base_tex; fill = qp_nv_fill - base_fill; wait = qp_nv_wait_total - base_wait;
		pq = qp_nv_qp - base_pq; pb = qp_nv_bp - base_pb; objs = qp_obj_polys - base_obj; sprn = qp_spr_total - base_sprn;
		fprintf(stderr, "qpprof: frame %d fps %.1f worst_ms %.1f | per frame: walls+models_ms %.2f overlay_ms %.2f in_draw_calls_ms %.2f wait_ms %.2f texels %.0f qtex %.1f btex %.1f fill_px %.0f model_polys %.1f sprites %.1f palette_changes %ld robots_ms %.2f robots_draw_ms %.2f tex_copies %.1f density %.2f\n",
			nv_frame, n / secs, w_max, mhz > 0 ? c_face / (mhz * 1000.0) / n : 0.0, mhz > 0 ? c_ov / (mhz * 1000.0) / n : 0.0, mhz > 0 ? c_sub / (mhz * 1000.0) / n : 0.0,
			wait / n, tex / n, (double)pq / n, (double)pb / n, fill / n, (double)objs / n, (double)sprn / n, flashes,
			mhz > 0 ? (qp_obj_cyc - base_ocyc) / (mhz * 1000.0) / n : 0.0, mhz > 0 ? (qp_obj_sub_cyc - base_osub) / (mhz * 1000.0) / n : 0.0, (double)(qp_face_copied - base_cop) / n, qp_face_density());
		{	/* second line: the frame split and the FIFO (is the card behind the CPU while texels stream?) */
			static double bm[5], bfb, bex;
			static unsigned long bfr, bff, bfs, bdw;
			double k = mhz > 0 ? 1.0 / (mhz * 1000.0) / n : 0.0, fr = (double)(nvd_fifo_reads - bfr);
			int i;
			fprintf(stderr, "qpprof2: frame %d | per frame: game_ms %.2f prerender_ms %.2f render_ms %.2f frame_flip_ms %.2f sound_ms %.2f | fifo_reads %.1f fifo_full_pct %.1f fifo_free_avg %.1f fifo_spins %.1f tex_dwords %.0f expand_ms %.2f%s%s",
				nv_frame, (qp_mark_cyc[0] - bm[0]) * k, (qp_mark_cyc[1] - bm[1]) * k, (qp_mark_cyc[2] - bm[2]) * k, (qp_mark_cyc[3] - bm[3]) * k, (qp_mark_cyc[4] - bm[4]) * k,
				fr / n, fr > 0 ? 100.0 * (nvd_fifo_full - bff) / fr : 0.0, fr > 0 ? (nvd_fifo_bytes - bfb) / fr : 0.0, (double)(nvd_fifo_spins - bfs) / n, (double)(nvd_texdw - bdw) / n,
				(nvd_expand_cyc - bex) * k, nvd_expand_time ? " (expandtime on)" : "", "\n");
			for (i = 0; i < 5; i++) bm[i] = qp_mark_cyc[i];
			bfr = nvd_fifo_reads; bff = nvd_fifo_full; bfs = nvd_fifo_spins; bfb = nvd_fifo_bytes; bdw = nvd_texdw; bex = nvd_expand_cyc;
		}
		{	/* fourth line: where robot time goes (models through the C interpreter) */
			extern double qp_model_cyc, qp_model_rot_cyc, qp_obj_pre_cyc, qp_obj_setup_cyc, qp_obj_fastp_cyc, qp_obj_slow_cyc, qp_obj_cyc, qp_obj_sub_cyc;
			extern long qp_obj_fast_n, qp_obj_slow_n, qp_interp_polys, qp_obj_polys;
			static double b[8];
			static long bf, bs, bip, bop;
			double k = mhz > 0 ? 1.0 / (mhz * 1000.0) / n : 0.0;
			double v[8];
			int i;
			v[0] = qp_model_cyc; v[1] = qp_model_rot_cyc; v[2] = qp_obj_cyc; v[3] = qp_obj_pre_cyc; v[4] = qp_obj_setup_cyc; v[5] = qp_obj_fastp_cyc; v[6] = qp_obj_slow_cyc; v[7] = qp_obj_sub_cyc;
			fprintf(stderr, "qpprof4: frame %d | per frame: models_ms %.2f rotate_ms %.2f ours_ms %.2f (pre %.2f piece_setup %.2f fast %.2f slow %.2f, sending %.2f) parallax_ms %.2f | polys_drawn %.1f polys_to_us %.1f pieces_fast %.1f pieces_slow %.1f\n",
				nv_frame, (v[0] - b[0]) * k, (v[1] - b[1]) * k, (v[2] - b[2]) * k, (v[3] - b[3]) * k, (v[4] - b[4]) * k, (v[5] - b[5]) * k, (v[6] - b[6]) * k, (v[7] - b[7]) * k,
				((v[0] - b[0]) - (v[1] - b[1]) - (v[2] - b[2])) * k,
				(double)(qp_interp_polys - bip) / n, (double)(qp_obj_polys - bop) / n, (double)(qp_obj_fast_n - bf) / n, (double)(qp_obj_slow_n - bs) / n);
			for (i = 0; i < 8; i++) b[i] = v[i];
			bf = qp_obj_fast_n; bs = qp_obj_slow_n; bip = qp_interp_polys; bop = qp_obj_polys;
		}
		{	/* the MIDI player's wakes (qpsound.c): each one pauses the game */
			extern long qp_midi_wakes;
			static long bw;
			if (qp_midi_wakes != bw) fprintf(stderr, "qpmidi: frame %d | player wakes per second %.0f\n", nv_frame, (qp_midi_wakes - bw) / secs);
			bw = qp_midi_wakes;
		}
		if (dw_frames) {
			fprintf(stderr, "qpdrop: frame %d | window: frames_with_drops %ld refused_patches %ld face_pieces_dropped %ld sprites_refused %ld arena_full %ld\n", nv_frame, dw_frames, dw_oor, dw_dropped, dw_spr, dw_arena);
			dw_frames = dw_oor = dw_dropped = dw_spr = dw_arena = 0;
		}
		{	/* third line: input to screen (see lat_track) */
			double c2ms = mhz > 0 ? 1.0 / (mhz * 1000.0) : 0.0, avg = lat_n ? lat_sum / lat_n * c2ms : 0.0, fr_ms = secs * 1000.0 / n;
			fprintf(stderr, "qpprof3: frame %d | input to screen: poll_to_screen_ms avg %.1f max %.1f (frames %ld) press_to_screen_ms avg %.1f (+ half a frame: a press waits for the next poll) frame_ms %.1f\n",
				nv_frame, avg, lat_max * c2ms, lat_n, avg + 0.5 * fr_ms, fr_ms);
			lat_sum = lat_max = 0; lat_n = 0;
		}
		base_ocyc = qp_obj_cyc; base_osub = qp_obj_sub_cyc; base_cop = qp_face_copied;
		base_face = qp_face_cyc; base_ov = qp_ov_cyc; base_sub = qp_nv_submit_cyc; base_tex = qp_nv_texels; base_fill = qp_nv_fill; base_wait = qp_nv_wait_total;
		base_pq = qp_nv_qp; base_pb = qp_nv_bp; base_obj = qp_obj_polys; base_sprn = qp_spr_total;
		n = 0; w_max = 0; flashes = 0; w0 = now; cyc0 = cyc;
		(void)spr; (void)base_spr; (void)c_face; (void)c_ov; (void)c_sub;
	}
}

/* frame boundary (called once per game frame, from calc_frame_time via the timedemo hook) */
/* frame times, and adaptive texture density: on in play, off in timedemos (benches stay comparable) unless -nvadaptive;
   -nvfixeddensity: off. The frame time is flip to flip; a frame after a long gap (menus, loading) is
   not counted. */
void qp_face_density_adapt(double frame_ms);	/* qpface.c */
int qp_density_adaptive = -1;
long qp_frame_hist[800];	/* frames by time, half-ms bins (flip to flip, gaps over 400 ms left out) */
static void density_adapt(void)
{
	static LARGE_INTEGER fq, last;
	LARGE_INTEGER now;
	double ms;
	if (qp_density_adaptive < 0) qp_density_adaptive = !FindArg("-nvfixeddensity") && (!qp_timedemo_on || FindArg("-nvadaptive"));
	if (!fq.QuadPart) QueryPerformanceFrequency(&fq);
	QueryPerformanceCounter(&now);
	ms = last.QuadPart ? (double)(now.QuadPart - last.QuadPart) * 1000.0 / fq.QuadPart : 0;
	last = now;
	if (ms > 0 && ms < 400) {
		qp_frame_hist[(int)(ms * 2)]++;	/* half-ms bins: the timedemo's 1% low */
		if (qp_density_adaptive) qp_face_density_adapt(ms);
	}
}

void qp_nv_frame(void)
{
	double polled;
	if (!nv_up) { nv_open(); return; }
	lat_collect();
	pump_messages();
	qp_input_poll();
	polled = nvd_rdtsc();
	if (qp_timedemo_on && (GetAsyncKeyState(VK_ESCAPE) & 0x8000)) {	/* a timedemo: Esc aborts it */
		fprintf(stderr, "qpnv: Esc: aborted at frame %d\n", nv_frame);
		exit(2);	/* atexit: NvClose */
	}
	last_3d_flip = (DWORD)qp_ms(); pump_spaced = 0;
	qp_face_flush();	/* the recorded frame: occlusion, then everything in Parallax's order */
	qp_overlay();	/* cockpit, gauges, HUD over the 3D (qpover.c) */
	qp_face_saw_3d(&thumb_win[0], &thumb_win[1], &thumb_win[2], &thumb_win[3]);	/* where the 3D shows (save thumbnails) */
	nvd_flip();
	last_3d_flip = (DWORD)qp_ms(); pump_spaced = 0; pump_last_ms = qp_ms();	/* the flip itself, after a slow flush / overlay */
	lat_track(polled);
	qp_nv_flips++;
	if (nv_frame == nv_dump) {
		nvd_write_bmp("nvframe.bmp");
		fprintf(stderr, "qpnv: frame %d written to nvframe.bmp\n", nv_frame);
	}
	if (shot_wanted(nv_frame)) shot(nv_frame);
	nv_frame++;
	qp_nv_wait_total += nvd_wait_ms();
	prof_frame();
	qp_nv_qp += Nvd.qpatches; qp_nv_bp += Nvd.bpatches; qp_nv_texels += Nvd.texels; qp_nv_oor += Nvd.oor; qp_nv_submit_cyc += Nvd.submit_cyc; qp_nv_fill += Nvd.fillpx;
	drop_check(Nvd.oor);
	qp_face_newframe();	/* this frame's waits on the card (previous flip's vblank, queue) */
	nvd_begin_frame();	/* resets the device's per-frame wait */	density_adapt();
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

int qp_obj_poly(grs_bitmap *bm, int n, g3s_point **v);	/* qpface.c */
void qp_nv_tmap(grs_bitmap *bm, int n, g3s_point **v) { if (nv_up && qp_obj_poly(bm, n, v)) return; fan(bm, n, v, !(bm->bm_flags & BM_FLAG_NO_LIGHTING)); }
extern int Gr_scanline_darkening_level;	/* 2D/SCANLINE.C: below GR_FADE_LEVELS, OBJECT.C is drawing a cloaked object */
int qp_obj_darken(int n, g3s_point **v, int level);	/* qpface.c */
void qp_nv_flat(grs_bitmap *bm, int n, g3s_point **v)
{
	if (nv_up && Gr_scanline_darkening_level < GR_FADE_LEVELS && qp_obj_darken(n, v, Gr_scanline_darkening_level)) return;
	fan(bm, n, v, 1);
}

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
