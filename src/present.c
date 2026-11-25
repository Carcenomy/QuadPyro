/* QuadPyro present path: see present.h. C89 / VC6, DX5 headers, IDirectDraw v1 only (DX3+ runtime).
   Mode order for a frame of w x h (each only if the runtime enumerates it):
     1. w x h x 8          palettised, 1:1 (320x200 is mode 13h-class on Win95 with ALLOWMODEX)
     2. 640x480 x 8        largest integer scale that fits, centred
     3. 640x480 x 16       integer scale + RGB565/555 table
   A mode that sets but whose primary surface fails moves on to the next. Single primary surface,
   written directly under Lock (tears, no vsync), like quadbuild's default, so timedemos compare
   with GDI. ddraw.log records caps, enumerated modes, every attempt with its HRESULT, and the result. */
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <ddraw.h>
#include "present.h"

static LPDIRECTDRAW dd = NULL;
static LPDIRECTDRAWSURFACE prim = NULL;
static LPDIRECTDRAWPALETTE ddpal = NULL;
static HWND ddwnd = NULL;
static int use_dd = 0, modew, modeh, modebpp, scale = 1, offx, offy, fmt565 = 1, lost = 0;
static unsigned short tab16[256];
static char desc[96] = "none";
static FILE *lg = NULL;
#define MAXMODES 96
static struct { int w, h, bpp; } modes[MAXMODES];
static int nmodes = 0;
static struct { BITMAPINFOHEADER h; RGBQUAD pal[256]; } gdibi;
static int gdibi_ready = 0;

static void L(const char *fmt, ...)
{
	va_list va;
	if (!lg) lg = fopen("ddraw.log", "w");
	if (!lg) return;
	va_start(va, fmt);
	vfprintf(lg, fmt, va);
	va_end(va);
	fputc('\n', lg);
	fflush(lg);
}

const char *qp_present_desc(void) { return desc; }

void qp_gdi_blit(HDC dc, int x, int y, int w, int h, const sw_view *vw)
{
	if (!gdibi_ready) {
		int i;
		memset(&gdibi, 0, sizeof(gdibi));
		gdibi.h.biSize = sizeof(BITMAPINFOHEADER);
		gdibi.h.biPlanes = 1; gdibi.h.biBitCount = 8; gdibi.h.biCompression = BI_RGB; gdibi.h.biClrUsed = 256;
		for (i = 0; i < 256; i++) {
			gdibi.pal[i].rgbRed = (BYTE)(qp_rgb[i] >> 16); gdibi.pal[i].rgbGreen = (BYTE)(qp_rgb[i] >> 8); gdibi.pal[i].rgbBlue = (BYTE)qp_rgb[i];
		}
		gdibi_ready = 1;
	}
	gdibi.h.biWidth = vw->w; gdibi.h.biHeight = -vw->h;
	StretchDIBits(dc, x, y, w, h, 0, 0, vw->w, vw->h, vw->pix, (BITMAPINFO *)&gdibi, DIB_RGB_COLORS, SRCCOPY);
}

static HRESULT WINAPI enum_cb(LPDDSURFACEDESC sd, LPVOID ctx)
{
	(void)ctx;
	if (nmodes < MAXMODES) {
		modes[nmodes].w = (int)sd->dwWidth; modes[nmodes].h = (int)sd->dwHeight;
		modes[nmodes].bpp = (int)sd->ddpfPixelFormat.dwRGBBitCount;
		nmodes++;
	}
	return DDENUMRET_OK;
}
static int listed(int w, int h, int bpp)
{
	int i;
	for (i = 0; i < nmodes; i++) if (modes[i].w == w && modes[i].h == h && modes[i].bpp == bpp) return 1;
	return 0;
}

static void release_surfaces(void)
{
	if (ddpal) { IDirectDrawPalette_Release(ddpal); ddpal = NULL; }
	if (prim) { IDirectDrawSurface_Release(prim); prim = NULL; }
}

static int try_mode(int w, int h, int bpp, int fw, int fh)
{
	DDSURFACEDESC sd;
	HRESULT hr;
	if (!listed(w, h, bpp)) { L("mode %dx%dx%d: not enumerated, skipped", w, h, bpp); return 0; }
	hr = IDirectDraw_SetDisplayMode(dd, w, h, bpp);
	L("SetDisplayMode %dx%dx%d -> 0x%08lx", w, h, bpp, (unsigned long)hr);
	if (hr != DD_OK) return 0;
	memset(&sd, 0, sizeof(sd));
	sd.dwSize = sizeof(sd);
	sd.dwFlags = DDSD_CAPS;
	sd.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
	hr = IDirectDraw_CreateSurface(dd, &sd, &prim, NULL);
	L("  CreateSurface primary -> 0x%08lx", (unsigned long)hr);
	if (hr != DD_OK) { prim = NULL; return 0; }
	memset(&sd, 0, sizeof(sd));
	sd.dwSize = sizeof(sd);
	IDirectDrawSurface_GetSurfaceDesc(prim, &sd);
	L("  primary %dx%d pitch %d bpp %d masks %06lx %06lx %06lx", (int)sd.dwWidth, (int)sd.dwHeight, (int)sd.lPitch,
		(int)sd.ddpfPixelFormat.dwRGBBitCount, sd.ddpfPixelFormat.dwRBitMask, sd.ddpfPixelFormat.dwGBitMask, sd.ddpfPixelFormat.dwBBitMask);
	modew = w; modeh = h; modebpp = bpp;
	scale = 1;
	while (fw * (scale + 1) <= w && fh * (scale + 1) <= h) scale++;
	if (fw * scale > w || fh * scale > h) { L("  frame %dx%d does not fit", fw, fh); release_surfaces(); return 0; }
	offx = (w - fw * scale) / 2; offy = (h - fh * scale) / 2;
	if (bpp == 8) {
		PALETTEENTRY pe[256];
		int i;
		for (i = 0; i < 256; i++) {
			pe[i].peRed = (BYTE)(qp_rgb[i] >> 16); pe[i].peGreen = (BYTE)(qp_rgb[i] >> 8); pe[i].peBlue = (BYTE)qp_rgb[i]; pe[i].peFlags = 0;
		}
		hr = IDirectDraw_CreatePalette(dd, DDPCAPS_8BIT | DDPCAPS_ALLOW256, pe, &ddpal, NULL);
		L("  CreatePalette -> 0x%08lx", (unsigned long)hr);
		if (hr != DD_OK) { ddpal = NULL; release_surfaces(); return 0; }
		hr = IDirectDrawSurface_SetPalette(prim, ddpal);
		L("  SetPalette -> 0x%08lx", (unsigned long)hr);
		if (hr != DD_OK) { release_surfaces(); return 0; }
	} else if (bpp == 16) {
		int i;
		fmt565 = sd.ddpfPixelFormat.dwGBitMask == 0x07E0;
		for (i = 0; i < 256; i++) {
			unsigned r = (qp_rgb[i] >> 16) & 255, g = (qp_rgb[i] >> 8) & 255, b = qp_rgb[i] & 255;
			tab16[i] = (unsigned short)(fmt565 ? ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3) : ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3));
		}
	} else { release_surfaces(); return 0; }
	{	/* clear the whole screen once (borders stay black) */
		DDBLTFX fx;
		memset(&fx, 0, sizeof(fx));
		fx.dwSize = sizeof(fx);
		fx.dwFillColor = 0;
		IDirectDrawSurface_Blt(prim, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
	}
	sprintf(desc, "ddraw %dx%dx%d x%d%s", w, h, bpp, scale, bpp == 16 ? (fmt565 ? " rgb565" : " rgb555") : "");
	L("OK: %s, frame %dx%d at %d,%d", desc, fw, fh, offx, offy);
	return 1;
}

int qp_present_init(HWND hwnd, int w, int h, int want_dd)
{
	HRESULT hr;
	use_dd = 0;
	sprintf(desc, "gdi %dx%d stretched to 640x480 window", w, h);
	ddwnd = hwnd;
	if (!want_dd) { L("DirectDraw not requested: %s", desc); return 0; }
	hr = DirectDrawCreate(NULL, &dd, NULL);
	L("---- DirectDrawCreate -> 0x%08lx", (unsigned long)hr);
	if (hr != DD_OK) { dd = NULL; L("fallback: %s", desc); return 0; }
	hr = IDirectDraw_SetCooperativeLevel(dd, hwnd, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN | DDSCL_ALLOWMODEX);
	L("SetCooperativeLevel EXCLUSIVE|FULLSCREEN|ALLOWMODEX -> 0x%08lx", (unsigned long)hr);
	if (hr != DD_OK) { IDirectDraw_Release(dd); dd = NULL; L("fallback: %s", desc); return 0; }
	nmodes = 0;
	IDirectDraw_EnumDisplayModes(dd, 0, NULL, NULL, enum_cb);
	{
		int i;
		char line[1024] = "";
		for (i = 0; i < nmodes && strlen(line) < sizeof(line) - 24; i++)
			sprintf(line + strlen(line), " %dx%dx%d", modes[i].w, modes[i].h, modes[i].bpp);
		L("enumerated %d modes:%s", nmodes, line);
	}
	if (try_mode(w, h, 8, w, h) || try_mode(640, 480, 8, w, h) || try_mode(640, 480, 16, w, h)) { use_dd = 1; return 1; }
	IDirectDraw_RestoreDisplayMode(dd);
	IDirectDraw_SetCooperativeLevel(dd, hwnd, DDSCL_NORMAL);
	IDirectDraw_Release(dd); dd = NULL;
	sprintf(desc, "gdi %dx%d stretched to 640x480 window (ddraw failed)", w, h);
	L("fallback: %s", desc);
	return 0;
}

void qp_present(HWND hwnd, const sw_view *vw)
{
	DDSURFACEDESC sd;
	HRESULT hr;
	int y, x, s;
	if (!use_dd) {
		HDC dc = GetDC(hwnd);
		qp_gdi_blit(dc, 0, 0, 640, 480, vw);
		GdiFlush();
		ReleaseDC(hwnd, dc);
		return;
	}
	if (IDirectDrawSurface_IsLost(prim) == DDERR_SURFACELOST) {
		lost++;
		if (IDirectDrawSurface_Restore(prim) != DD_OK) return;
	}
	memset(&sd, 0, sizeof(sd));
	sd.dwSize = sizeof(sd);
	hr = IDirectDrawSurface_Lock(prim, NULL, &sd, DDLOCK_WAIT | DDLOCK_WRITEONLY, NULL);
	if (hr != DD_OK) { if (hr == DDERR_SURFACELOST) { lost++; IDirectDrawSurface_Restore(prim); } return; }
	s = scale;
	for (y = 0; y < vw->h; y++) {
		const ubyte *src = vw->pix + y * vw->w;
		int k;
		for (k = 0; k < s; k++) {
			ubyte *row = (ubyte *)sd.lpSurface + (offy + y * s + k) * sd.lPitch;
			if (modebpp == 8) {
				ubyte *d = row + offx;
				if (s == 1) memcpy(d, src, vw->w);
				else for (x = 0; x < vw->w; x++) { int j; for (j = 0; j < s; j++) *d++ = src[x]; }
			} else {
				unsigned short *d = (unsigned short *)row + offx;
				for (x = 0; x < vw->w; x++) { int j; unsigned short c = tab16[src[x]]; for (j = 0; j < s; j++) *d++ = c; }
			}
		}
	}
	IDirectDrawSurface_Unlock(prim, NULL);
}

void qp_present_shutdown(void)
{
	if (dd) {
		release_surfaces();
		IDirectDraw_RestoreDisplayMode(dd);
		if (ddwnd) IDirectDraw_SetCooperativeLevel(dd, ddwnd, DDSCL_NORMAL);	/* order as quadbuild: some drivers hang otherwise */
		L("shutdown (%d surface losses)", lost);
		IDirectDraw_Release(dd);
		dd = NULL;
	}
	use_dd = 0;
	if (lg) { fclose(lg); lg = NULL; }
}
