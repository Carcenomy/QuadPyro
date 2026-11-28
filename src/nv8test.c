/* nv8test.c: does the NV1 draw 8-bit indexed textures on an 8 bpp desktop, and how fast?
   NVIDIA's QUADTEX sample (ENABLE.C): "If output frame buffer has a resolution of 8 bits per pixel,
   only 8-bit indexed color formats are acceptable, and the patch can't use blend operations."
   NVLIB streams its RGB8i format (NV_COLOR_FORMAT_LE_Y8_P4) four texels per DWORD, against two for
   RGB555; NVLIB's double-buffer pipe shows the picture through a hardware colormap (NVLIB_VCMAP).

     nv8test        8 bpp: 640x480x8 desktop, RGB8i textures, palette through NVLIB's colormap
     nv8test 16     16 bpp reference: 640x480x16, RGB555 textures (the format QuadPyro uses now)

   Each run: (1) a test pattern held for a few seconds per phase, for the eye (8 bpp: phase A the
   colormap alone, phase B also a Windows palette); (2) raw timings: texel streaming (big texture on
   a small patch) and fill (tiny texture on a big patch), BTex and QTex. Results in nv8test.log.
   The display mode is restored and the NV1 closed on every exit path (atexit + crash filter).
   Raw numbers only; anything that fails is reported as unsupported, not a crash. */
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <nvlib.h>

/* NVLIB internals (NVIO.H, DBPIPE.H, NAMES.H with NVLIB_HLC = NVLIB_CHAN = 0), as nvdev.c uses them */
typedef struct { int init_flag; int fmt; volatile NvChannel *channel; } nvio_head;
extern nvio_head nvio;
extern V032 nvlHWColorMap[256];
void NVLIB_SetHWColorMap(V032 ColorMap[256]);	/* HWCMAP.C (not in NVLIB.H) */
#define OBJ_VCMAP0 ((U032)NV_VIDEO_COLORMAP + (1UL << 16))

static FILE *lg;
static int bpp = 8, mode_set, nv_up, timer_up, btex_up, qtex_up, rect_up;
static HWND wnd;
static HPALETTE hpal;

static void say(const char *fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	if (lg) { vfprintf(lg, fmt, a); fflush(lg); }
	va_end(a);
}

static void nv_close(void)
{
	if (nv_up) {
		if (timer_up) NVLIB_ReadTimer();
		if (rect_up) { NVLIB_DestroyRectangle(); rect_up = 0; }
		if (qtex_up) { if (timer_up) NVLIB_ReadTimer(); NVLIB_DestroyQTexQuad(); qtex_up = 0; }
		if (btex_up) { if (timer_up) NVLIB_ReadTimer(); NVLIB_DestroyBTexQuad(); btex_up = 0; }
		if (timer_up) { NVLIB_ReadTimer(); NVLIB_DestroyTimer(); timer_up = 0; }
		NVLIB_DestroyDBPipe();	/* -> NvClose() */
		nv_up = 0;
		say("NV1 closed\n");
	}
	if (hpal && wnd) { HDC dc = GetDC(wnd); SetSystemPaletteUse(dc, SYSPAL_STATIC); ReleaseDC(wnd, dc); DeleteObject(hpal); hpal = NULL; }
	if (mode_set) { ChangeDisplaySettings(NULL, 0); mode_set = 0; say("display mode restored\n"); }
}
static LONG WINAPI crash(EXCEPTION_POINTERS *ep)
{
	say("CRASH code %08lx at %p\n", ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress);
	nv_close();
	return EXCEPTION_EXECUTE_HANDLER;
}
static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	if (m == WM_SETCURSOR) { SetCursor(NULL); return TRUE; }
	return DefWindowProcA(h, m, w, l);
}
static void pump(void)
{
	MSG msg;
	while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
	if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) { say("Esc: aborted\n"); exit(2); }
}
static double now(void)
{
	static LARGE_INTEGER f;
	LARGE_INTEGER c;
	if (!f.QuadPart) QueryPerformanceFrequency(&f);
	QueryPerformanceCounter(&c);
	return (double)c.QuadPart / (double)f.QuadPart;
}

/* ---- textures: 8 bpp = one palette index per byte (4 per DWORD); 16 bpp = RGB555 (2 per DWORD) ---- */
static const unsigned pal_rgb[9] = { 0x000000, 0xff0000, 0x00ff00, 0x0000ff, 0xffffff, 0xffff00, 0x00ffff, 0xff00ff, 0x808080 };
static unsigned pal(int i)	/* the test palette, 0x00RRGGBB */
{
	if (i < 9) return pal_rgb[i];
	if (i >= 16) { int g = (i - 16) * 255 / 239; return ((unsigned)g << 16) | ((unsigned)g << 8) | (unsigned)g; }	/* 16..255: grey ramp */
	return 0x400000;
}
static unsigned rgb555(unsigned c) { return ((c >> 19) & 31) << 10 | ((c >> 11) & 31) << 5 | ((c >> 3) & 31); }
static U032 tex[256 * 256];	/* big enough for 256x256 at either depth */
/* fill tex (w x h texels, row-major) from an index function */
static void make_tex(int w, int h, int (*idx)(int x, int y, int w, int h))
{
	int x, y;
	unsigned char *b = (unsigned char *)tex;
	unsigned short *s = (unsigned short *)tex;
	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++) {
			int i = idx(x, y, w, h);
			if (bpp == 8) b[y * w + x] = (unsigned char)i;
			else s[y * w + x] = (unsigned short)rgb555(pal(i));
		}
}
static int bars(int x, int y, int w, int h) { (void)y; (void)h; return 1 + x * 8 / w; }	/* 8 bars: red green blue white yellow cyan magenta grey */
static int ramp(int x, int y, int w, int h) { (void)y; (void)h; return 16 + x * 239 / (w - 1); }	/* dark to light grey */
static int noise(int x, int y, int w, int h) { (void)w; (void)h; return (x * 7 + y * 13) & 255; }
static int lg2(int n) { int l = 0; while ((1 << l) < n) l++; return l; }

static void btex(int w, int h, int x0, int y0, int x1, int y1)	/* texture tex (w x h) on [x0,x1) x [y0,y1) */
{
	Nvu1Pt16 p[4];
	p[0].x = (S016)x0; p[0].y = (S016)y0;	/* TL */
	p[1].x = (S016)x0; p[1].y = (S016)y1;	/* BL */
	p[2].x = (S016)x1; p[2].y = (S016)y0;	/* TR */
	p[3].x = (S016)x1; p[3].y = (S016)y1;	/* BR */
	NVLIB_DrawBTexQuad(tex, lg2(w), lg2(h), p);
}
static void qtex(int w, int h, int x0, int y0, int x1, int y1)	/* the same as a flat 3x3 quadratic patch */
{
	Nvu1Pt16 p[9];
	int c, r;
	for (c = 0; c < 3; c++)
		for (r = 0; r < 3; r++) {
			p[c * 3 + r].x = (S016)(x0 + (x1 - x0) * c / 2);
			p[c * 3 + r].y = (S016)(y0 + (y1 - y0) * r / 2);
		}
	NVLIB_DrawQTexQuad(tex, lg2(w), lg2(h), p);
}
static void rect(int x, int y, int w, int h, int i)
{
	NvuRect16 r;
	r.x = (S016)x; r.y = (S016)y; r.w = (U016)w; r.h = (U016)h;
	NVLIB_DrawRectangle(bpp == 8 ? (U032)i : (U032)rgb555(pal(i)), &r);
}

/* the colormap: NVLIB_SetHWColorMap copies and marks dirty only sizeof(pointer) bytes (Ascent's notes;
   HWCMAP.C memcpy(..., sizeof(ColorMap))), so fill nvlHWColorMap ourselves and mark all 1024 bytes */
static void load_colormap(void)
{
	volatile NvSubchannel *s;
	V032 m[256];
	int i;
	for (i = 0; i < 256; i++) m[i] = pal(i);
	NVLIB_SetHWColorMap(m);
	memcpy(nvlHWColorMap, m, sizeof(m));
	s = &nvio.channel->subchannel[0];
	while ((*(volatile U016 *)&s->control.free) < 3 * 4) ;
	s->control.object = OBJ_VCMAP0;
	s->videoColormap.ColormapDirtyStart = 0;
	s->videoColormap.ColormapDirtyLength = sizeof(nvlHWColorMap);
}
/* the same colours as a Windows palette, realised in our window (8 bpp phase B) */
static void windows_palette(void)
{
	struct { WORD ver, n; PALETTEENTRY e[256]; } lp;
	HDC dc = GetDC(wnd);
	int i;
	lp.ver = 0x300; lp.n = 256;
	for (i = 0; i < 256; i++) {
		unsigned c = pal(i);
		lp.e[i].peRed = (BYTE)(c >> 16); lp.e[i].peGreen = (BYTE)(c >> 8); lp.e[i].peBlue = (BYTE)c; lp.e[i].peFlags = PC_NOCOLLAPSE;
	}
	SetSystemPaletteUse(dc, SYSPAL_NOSTATIC);
	hpal = CreatePalette((LOGPALETTE *)&lp);
	SelectPalette(dc, hpal, FALSE);
	say("Windows palette realised: %u entries\n", RealizePalette(dc));
	ReleaseDC(wnd, dc);
}

static void pattern(const char *phase, double secs)
{
	double t0 = now();
	int frames = 0;
	say("pattern %s: shown %.0f s. Expected: black background; top: 8 bars left to right red, green, blue, white, "
		"yellow, cyan, magenta, grey (BTex, 1:1); middle: the same bars as a QTex patch, 2x wide; bottom: a grey ramp, "
		"dark to light (BTex). Small squares top-left: rectangles in red, green, blue.\n", phase, secs);
	while (now() - t0 < secs) {
		pump();
		rect(0, 0, 640, 480, 0);
		rect(8, 8, 16, 16, 1); rect(28, 8, 16, 16, 2); rect(48, 8, 16, 16, 3);
		make_tex(64, 64, bars); btex(64, 64, 64, 40, 64 + 256, 40 + 128);
		make_tex(64, 64, bars); qtex(64, 64, 64, 190, 64 + 512, 190 + 100);
		make_tex(256, 4, ramp); btex(256, 4, 64, 320, 64 + 512, 320 + 64);
		NVLIB_FlipDBPipe(TRUE);
		frames++;
	}
	say("pattern %s: %d frames drawn\n", phase, frames);
}

/* raw timings: n draws of a w x h texture on a dw x dh patch, fenced */
static void timing(const char *what, int q, int w, int h, int dw, int dh, int n)
{
	double t0, t1, dwords = (double)w * h / (bpp == 8 ? 4 : 2);
	int i;
	make_tex(w, h, noise);
	rect(0, 0, 640, 480, 0);
	NVLIB_ReadTimer();
	t0 = now();
	for (i = 0; i < n; i++) {
		int x = 16 + (i * 37) % (624 - dw > 1 ? 624 - dw : 1), y = 16 + (i * 53) % (464 - dh > 1 ? 464 - dh : 1);
		if (q) qtex(w, h, x, y, x + dw, y + dh); else btex(w, h, x, y, x + dw, y + dh);
	}
	NVLIB_ReadTimer();	/* fence: the card has finished */
	t1 = now();
	say("timing bpp=%d %s %s tex=%dx%d dest=%dx%d draws=%d total_ms=%.2f us_per_draw=%.2f us_per_dword=%.4f us_per_texel=%.4f ns_per_dest_px=%.2f\n",
		bpp, q ? "qtex" : "btex", what, w, h, dw, dh, n, (t1 - t0) * 1000, (t1 - t0) * 1e6 / n,
		(t1 - t0) * 1e6 / (n * dwords), (t1 - t0) * 1e6 / ((double)n * w * h), (t1 - t0) * 1e9 / ((double)n * dw * dh));
	NVLIB_FlipDBPipe(TRUE);
	pump();
}

int main(int argc, char **argv)
{
	DEVMODE dm;
	WNDCLASSA wc;
	LONG r;
	char host[64];
	DWORD hl = sizeof(host);
	SYSTEMTIME st;
	if (argc > 1 && atoi(argv[1]) == 16) bpp = 16;
	lg = fopen("nv8test.log", "a");
	if (!GetComputerNameA(host, &hl)) strcpy(host, "UNKNOWN");
	GetLocalTime(&st);
	say("==== nv8test host=%s build=%s %s run=%04d-%02d-%02d %02d:%02d:%02d bpp=%d (%s)\n", host, __DATE__, __TIME__,
		st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, bpp, bpp == 8 ? "RGB8i textures" : "RGB555 textures");
	SetUnhandledExceptionFilter(crash);
	atexit(nv_close);

	{	/* Win95 changes colour depth only with a restart (ChangeDisplaySettings -> DISP_CHANGE_RESTART):
		   if the desktop is already at this depth, only the resolution is set */
		HDC sdc = GetDC(NULL);
		int cur = GetDeviceCaps(sdc, BITSPIXEL), cw = GetDeviceCaps(sdc, HORZRES), ch = GetDeviceCaps(sdc, VERTRES);
		ReleaseDC(NULL, sdc);
		say("desktop now %dx%dx%d\n", cw, ch, cur);
		if (cur != bpp) {
			memset(&dm, 0, sizeof(dm));
			dm.dmSize = sizeof(dm);
			dm.dmPelsWidth = 640; dm.dmPelsHeight = 480; dm.dmBitsPerPel = bpp;
			dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
			r = ChangeDisplaySettings(&dm, CDS_FULLSCREEN);
			if (r != DISP_CHANGE_SUCCESSFUL) {
				say("640x480x%d: unsupported from a %d bpp desktop (ChangeDisplaySettings %ld%s)\n", bpp, cur, r,
					r == DISP_CHANGE_RESTART ? " = needs a restart: set the desktop to this colour depth and run again" : "");
				return 1;
			}
			mode_set = 1;
		} else if (cw != 640 || ch != 480) {
			memset(&dm, 0, sizeof(dm));
			dm.dmSize = sizeof(dm);
			dm.dmPelsWidth = 640; dm.dmPelsHeight = 480;
			dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
			r = ChangeDisplaySettings(&dm, CDS_FULLSCREEN);
			if (r != DISP_CHANGE_SUCCESSFUL) { say("640x480 at %d bpp: unsupported (ChangeDisplaySettings %ld)\n", bpp, r); return 1; }
			mode_set = 1;
		}
		say("display 640x480x%d %s\n", bpp, mode_set ? "set" : "(desktop as it is)");
	}

	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = wndproc; wc.hInstance = GetModuleHandle(NULL); wc.lpszClassName = "nv8test";
	wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
	RegisterClassA(&wc);
	wnd = CreateWindowA("nv8test", "nv8test", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, NULL, NULL, wc.hInstance, NULL);
	if (!wnd) { say("no window\n"); return 1; }
	ShowCursor(FALSE);
	pump();

	if (!NVLIB_InitDBPipe((int)wnd)) { say("NVLIB_InitDBPipe: unsupported at %d bpp\n", bpp); return 1; }
	nv_up = 1;
	timer_up = NVLIB_InitTimer() ? 1 : 0;
	btex_up = NVLIB_InitBTexQuad(bpp == 8 ? RGB8i : RGB555) ? 1 : 0;
	qtex_up = NVLIB_InitQTexQuad(bpp == 8 ? RGB8i : RGB555) ? 1 : 0;
	if (qtex_up) NVLIB_InitDivLUT();
	rect_up = NVLIB_InitRectangle(bpp == 8 ? RGB8s : RGB555) ? 1 : 0;
	say("NVLIB up: timer %d btex %d qtex %d rect %d\n", timer_up, btex_up, qtex_up, rect_up);
	if (!timer_up || !btex_up || !qtex_up || !rect_up) { say("a required object is unsupported at %d bpp\n", bpp); return 1; }

	if (bpp == 8) {
		load_colormap();
		pattern("A (NVLIB colormap only)", 6);
		windows_palette();
		load_colormap();
		pattern("B (NVLIB colormap + Windows palette)", 6);
	} else
		pattern("16bpp reference", 6);

	timing("stream", 0, 256, 256, 16, 16, 40);
	timing("stream", 1, 256, 256, 16, 16, 40);
	timing("stream", 0, 64, 64, 16, 16, 400);
	timing("stream", 1, 64, 64, 16, 16, 400);
	timing("fill", 0, 4, 4, 256, 256, 300);
	timing("fill", 1, 4, 4, 256, 256, 300);
	timing("wall-like", 0, 64, 64, 128, 128, 400);
	timing("wall-like", 1, 64, 64, 128, 128, 400);
	say("done\n");
	return 0;	/* atexit: NV1 closed, display mode restored */
}
