/* QuadPyro native renderer: the device. See nvdev.h.
   NV1 part: NVLIB (NVIDIA copyright, NVLIB 1.50) objects; the submit loops follow NVLIB's QTMQ.C /
   BTMQ.C / BTMQALPH.C sequence (same objects, same methods) with the fixes measured on Wub:
   16-bit FIFO free reads (VC6 turns `free & 0x7f` into a 44x slower byte read), 12.4 control
   points, texels written to consecutive Color[] slots straight from the caller's texture rows.
   Every exit path must reach nvd_shutdown() (NvClose), or Wub needs a reboot. */
#ifdef QP_NV1
#include <windows.h>
#include <signal.h>
#include <nvlib.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "nvdev.h"
#include "qp.h"

nvd_stats Nvd;
static int scr_w, scr_h, use_hw;
static int clip_x0, clip_y0, clip_x1, clip_y1;	/* current clip, exclusive (as recorded) */
static int dclip_x0, dclip_y0, dclip_x1, dclip_y1;	/* the clip the simulator draws with (as replayed) */
static double wait_ms;

#if defined(_MSC_VER) && defined(_M_IX86)
#pragma warning(disable: 4035)	/* no return value: RDTSC leaves it in edx:eax */
static unsigned __int64 rdtsc64(void) { __asm _emit 0x0f __asm _emit 0x31 }
#pragma warning(default: 4035)
double nvd_rdtsc(void) { return (double)(__int64)rdtsc64(); }
#else
double nvd_rdtsc(void) { return 0; }
#endif

int nvd_is_hw(void) { return use_hw; }
int nvd_width(void) { return scr_w; }
int nvd_height(void) { return scr_h; }
double nvd_wait_ms(void) { return wait_ms; }

static void bbox_fill(const float (*p)[2], int n)
{
	float x0 = p[0][0], x1 = p[0][0], y0 = p[0][1], y1 = p[0][1];
	int i;
	for (i = 1; i < n; i++) {
		if (p[i][0] < x0) x0 = p[i][0];
		if (p[i][0] > x1) x1 = p[i][0];
		if (p[i][1] < y0) y0 = p[i][1];
		if (p[i][1] > y1) y1 = p[i][1];
	}
	if (x0 < clip_x0) x0 = (float)clip_x0;
	if (y0 < clip_y0) y0 = (float)clip_y0;
	if (x1 > clip_x1) x1 = (float)clip_x1;
	if (y1 > clip_y1) y1 = (float)clip_y1;
	if (x1 > x0 && y1 > y0) Nvd.fillpx += (double)(x1 - x0) * (y1 - y0);
}

/* the indexed + lit form expanded to RGB555 (the simulator draws from this; same arithmetic as the
   NV1's streaming loop) */
static u16 litbuf[256 * 256];
static void expand_lit(const nvtexref *t, u16 *d)
{
	int x, y;
	for (y = 0; y < t->h; y++) {
		const unsigned char *r = t->ix + y * t->ixpitch;
		int l = t->la + t->lc * y, st = t->lb + t->ld * y;
		for (x = 0; x < t->w; x++, r += t->sx, l += st) {
			int i = *r;
			*d++ = (u16)(t->cut ? (i == 255 ? 0 : (t->pal[((l >> 16) << 8) + i] | 0x8000)) : t->pal[((l >> 16) << 8) + i]);
		}
	}
}

/* =============================== SIM ================================ */
static u16 *sim;

static void sim_tri(const double *x, const double *y, const double *u, const double *v, const nvtexref *t, int alpha, int solid)
{
	int minx, maxx, miny, maxy, px, py, k;
	double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
	if (fabs(area) < 1e-9) return;
	minx = maxx = (int)floor(x[0]); miny = maxy = (int)floor(y[0]);
	for (k = 1; k < 3; k++) {
		if (x[k] < minx) minx = (int)floor(x[k]);
		if (x[k] > maxx) maxx = (int)ceil(x[k]);
		if (y[k] < miny) miny = (int)floor(y[k]);
		if (y[k] > maxy) maxy = (int)ceil(y[k]);
	}
	if (minx < dclip_x0) minx = dclip_x0;
	if (miny < dclip_y0) miny = dclip_y0;
	if (maxx > dclip_x1 - 1) maxx = dclip_x1 - 1;
	if (maxy > dclip_y1 - 1) maxy = dclip_y1 - 1;
	for (py = miny; py <= maxy; py++)
		for (px = minx; px <= maxx; px++) {
			double cx = px + 0.5, cy = py + 0.5, w0, w1, w2;
			int iu, iv;
			u16 c;
			w0 = ((x[1] - cx) * (y[2] - cy) - (x[2] - cx) * (y[1] - cy)) / area;
			w1 = ((x[2] - cx) * (y[0] - cy) - (x[0] - cx) * (y[2] - cy)) / area;
			w2 = 1.0 - w0 - w1;
			if (w0 < -1e-6 || w1 < -1e-6 || w2 < -1e-6) continue;
			if (solid) { sim[py * scr_w + px] = (u16)solid; continue; }
			iu = (int)((w0 * u[0] + w1 * u[1] + w2 * u[2]) * t->w);
			iv = (int)((w0 * v[0] + w1 * v[1] + w2 * v[2]) * t->h);
			if (iu < 0) iu = 0;
			if (iu >= t->w) iu = t->w - 1;
			if (iv < 0) iv = 0;
			if (iv >= t->h) iv = t->h - 1;
			c = t->p[iv * t->pitch + iu];
			if (alpha && !(c & 0x8000)) continue;
			sim[py * scr_w + px] = (u16)(c & 0x7fff);
		}
}

static void basis(double s, double b[3])
{
	b[0] = 2.0 * (s - 0.5) * (s - 1.0);
	b[1] = -4.0 * s * (s - 1.0);
	b[2] = 2.0 * s * (s - 0.5);
}

static void sim_patch(const nvtexref *t, const float (*p)[2], int npts, int alpha)
{
	int N = 8, a, b, k;
	if (npts == 4) N = 4;
	for (a = 0; a < N; a++)
		for (b = 0; b < N; b++) {
			static const int du[4] = { 0, 1, 1, 0 }, dv[4] = { 0, 0, 1, 1 };
			double qx[4], qy[4], qu[4], qv[4], tx[3], ty[3], tu[3], tv[3];
			for (k = 0; k < 4; k++) {
				double s = (double)(a + du[k]) / N, r = (double)(b + dv[k]) / N;
				qu[k] = s; qv[k] = r;
				if (npts == 9) {
					double bu[3], bv[3];
					int c, w;
					basis(s, bu); basis(r, bv);
					qx[k] = qy[k] = 0;
					for (c = 0; c < 3; c++)
						for (w = 0; w < 3; w++) { qx[k] += bu[c] * bv[w] * p[c * 3 + w][0]; qy[k] += bu[c] * bv[w] * p[c * 3 + w][1]; }
				} else {	/* bilinear: 0 TL (s0 t0), 1 BL (s0 t1), 2 TR (s1 t0), 3 BR (s1 t1) */
					qx[k] = (1 - s) * (1 - r) * p[0][0] + (1 - s) * r * p[1][0] + s * (1 - r) * p[2][0] + s * r * p[3][0];
					qy[k] = (1 - s) * (1 - r) * p[0][1] + (1 - s) * r * p[1][1] + s * (1 - r) * p[2][1] + s * r * p[3][1];
				}
			}
			tx[0] = qx[0]; ty[0] = qy[0]; tu[0] = qu[0]; tv[0] = qv[0];
			tx[1] = qx[1]; ty[1] = qy[1]; tu[1] = qu[1]; tv[1] = qv[1];
			tx[2] = qx[2]; ty[2] = qy[2]; tu[2] = qu[2]; tv[2] = qv[2];
			sim_tri(tx, ty, tu, tv, t, alpha, 0);
			tx[1] = qx[2]; ty[1] = qy[2]; tu[1] = qu[2]; tv[1] = qv[2];
			tx[2] = qx[3]; ty[2] = qy[3]; tu[2] = qu[3]; tv[2] = qv[3];
			sim_tri(tx, ty, tu, tv, t, alpha, 0);
		}
}

const u16 *nvd_sim_frame(void) { return sim; }

int nvd_write_bmp(const char *path)
{
	FILE *f;
	unsigned char hdr[54];
	int rowbytes = scr_w * 3, pad = (4 - rowbytes % 4) % 4, size = (rowbytes + pad) * scr_h, x, y;
	if (!sim || !(f = fopen(path, "wb"))) return 0;
	memset(hdr, 0, sizeof(hdr));
	hdr[0] = 'B'; hdr[1] = 'M';
	*(int *)(hdr + 2) = 54 + size; *(int *)(hdr + 10) = 54; *(int *)(hdr + 14) = 40;
	*(int *)(hdr + 18) = scr_w; *(int *)(hdr + 22) = scr_h;
	*(short *)(hdr + 26) = 1; *(short *)(hdr + 28) = 24; *(int *)(hdr + 34) = size;
	fwrite(hdr, 1, 54, f);
	for (y = scr_h - 1; y >= 0; y--) {
		for (x = 0; x < scr_w; x++) {
			unsigned c = sim[y * scr_w + x];
			unsigned char bgr[3];
			bgr[0] = (unsigned char)((c & 31) * 255 / 31);
			bgr[1] = (unsigned char)(((c >> 5) & 31) * 255 / 31);
			bgr[2] = (unsigned char)(((c >> 10) & 31) * 255 / 31);
			fwrite(bgr, 1, 3, f);
		}
		for (x = 0; x < pad; x++) fputc(0, f);
	}
	fclose(f);
	return 1;
}

/* =============================== NV1 ================================ */
#ifdef QP_NV1
/* NVLIB internals (NVIO.H, DBPIPE.H, NAMES.H with NVLIB_HLC = NVLIB_CHAN = 0), as quadbuild uses them */
typedef struct { int init_flag; int fmt; volatile NvChannel *channel; } nvio_head;
extern nvio_head nvio;
extern U032 dbpipe_hidden_buffer;
extern NvNotification BufferSwitched;
#define OBJ_BTM(i) ((U032)NV_RENDER_TEXTURE_BILINEAR + (((U032)(i) + 1) << 16))
#define OBJ_QTM(i) ((U032)NV_RENDER_TEXTURE_QUADRATIC + (((U032)(i) + 1) << 16))
#define OBJ_IBLACK0 ((U032)NV_IMAGE_BLACK_RECTANGLE + (1UL << 16))

static int up, timer_up, qtex_up, btexa_up, qtexa_up, rect_up, tri_up;
static LPTOP_LEVEL_EXCEPTION_FILTER prevfilter;
static int hw_clip[4] = { -1, -1, -1, -1 };

static LONG WINAPI crashfilter(EXCEPTION_POINTERS *ep)
{
	qp_log("nvdev: exception 0x%08x -> emergency shutdown\n", ep && ep->ExceptionRecord ? (unsigned)ep->ExceptionRecord->ExceptionCode : 0);
	nvd_shutdown();
	return prevfilter ? prevfilter(ep) : EXCEPTION_CONTINUE_SEARCH;
}
static void abortsignal(int sig) { (void)sig; qp_log("nvdev: SIGABRT -> emergency shutdown\n"); nvd_shutdown(); }
static void atexit_shutdown(void) { nvd_shutdown(); }

/* FIFO free bytes, read 16 bits wide like NVLIB (U016 free at +0x10) */
static int nv_free(volatile NvSubchannel *subch)
{
	int v;
	__asm {
		mov ecx, subch
		movzx eax, word ptr [ecx + 10h]
		mov v, eax
	}
	return v & 0x7f;
}

static void nv_wait(volatile NvSubchannel *subch, int bytes) { while (nv_free(subch) < bytes) ; }

static void wait_switch(void)
{
	if (BufferSwitched.status == NV_STATUS_IN_PROGRESS) {
		LARGE_INTEGER a, b, f;
		QueryPerformanceCounter(&a);
		while (BufferSwitched.status == NV_STATUS_IN_PROGRESS) ;
		QueryPerformanceCounter(&b); QueryPerformanceFrequency(&f);
		wait_ms += (double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)f.QuadPart;
	}
}

/* texels: h rows of w texels (w even), two per DWORD, into the class's Color[0..31] window */
/* Light while streaming: each DWORD (two texels) is looked up just before it is written, so the
   lookups run while the previous write drains over PCI. Bursts as in nv_texels. */
static void nv_texels_lit(volatile NvSubchannel *subch, volatile V032 *color, const nvtexref *t)
{
	int avail = 0, y, sx = t->sx;
	const u16 *pal = t->pal;
	for (y = 0; y < t->h; y++) {
		const unsigned char *r = t->ix + y * t->ixpitch;
		int l = t->la + t->lc * y, st = t->lb + t->ld * y;
		int n = t->w >> 1;
		while (n > 0) {
			int k, i;
			if (avail < 4) { do avail = nv_free(subch); while (avail < 4); }
			k = avail >> 2;
			if (k > n) k = n;
			if (k > 27) k = 27;
			if (t->cut)
				for (i = 0; i < k; i++) {
					int a = r[0], b = r[sx];
					U032 c0 = a == 255 ? 0 : (U032)(pal[((l >> 16) << 8) + a] | 0x8000);
					U032 c1 = b == 255 ? 0 : (U032)(pal[(((l + st) >> 16) << 8) + b] | 0x8000);
					color[i] = c0 | (c1 << 16);
					r += sx << 1; l += st << 1;
				}
			else
				for (i = 0; i < k; i++) {
					U032 c0 = pal[((l >> 16) << 8) + r[0]], c1 = pal[(((l + st) >> 16) << 8) + r[sx]];
					color[i] = c0 | (c1 << 16);
					r += sx << 1; l += st << 1;
				}
			n -= k; avail -= k * 4;
		}
	}
}

static void nv_texels(volatile NvSubchannel *subch, volatile V032 *color, const nvtexref *t)
{
	if (t->ix) { nv_texels_lit(subch, color, t); return; }
	{
	int avail = 0, y;
	int rowdw = t->w >> 1;
	for (y = 0; y < t->h; y++) {
		const U032 *p = (const U032 *)(t->p + y * t->pitch);
		int n = rowdw;
		while (n > 0) {
			int k, i;
			if (avail < 4) { do avail = nv_free(subch); while (avail < 4); }
			k = avail >> 2;
			if (k > n) k = n;
			if (k > 27) k = 27;	/* windows 28..31 measured 2-9% slower (nearly empty FIFO waits) */
			for (i = 0; i < k; i++) color[i] = p[i];
			p += k; n -= k; avail -= k * 4;
		}
	}
	}
}

static int code_of(int n)
{
	int c = 0;
	while ((1 << c) < n) c++;
	return c;	/* NVLIB_WH4 .. NVLIB_WH256 are log2 (NV32.H NV_xTM_SUBDIVIDE) */
}

static U032 pt12d4(float x, float y)
{
	int ix = (int)floor(x * 16.0f + 0.5f), iy = (int)floor(y * 16.0f + 0.5f);
	return ((U032)(iy & 0xFFFF) << 16) | (U032)(ix & 0xFFFF);
}
static U032 pt16(float x, float y)
{
	int ix = (int)floor(x + 0.5f), iy = (int)floor(y + 0.5f);
	if (ix < -16000) ix = -16000; if (ix > 16000) ix = 16000;
	if (iy < -16000) iy = -16000; if (iy > 16000) iy = 16000;
	return ((U032)(iy & 0xFFFF) << 16) | (U032)(ix & 0xFFFF);
}

static void hw_patch(const nvtexref *t, const float (*p)[2], int npts, int alpha)
{
	volatile NvSubchannel *subch = &nvio.channel->subchannel[0];
	int i, in12d4 = 1;
	for (i = 0; i < npts; i++)
		if (p[i][0] < -2040.0f || p[i][0] > 2040.0f || p[i][1] < -2040.0f || p[i][1] > 2040.0f) in12d4 = 0;	/* S12.4 range */
	wait_switch();
	if (npts == 9) {
		nv_wait(subch, 11 * 4);
		subch->control.object = OBJ_QTM(dbpipe_hidden_buffer + (alpha ? 2 : 0));
		subch->renderTextureQuadratic.SubdivideIn = ((U032)code_of(t->w) << 4) | (U032)code_of(t->h) | NV_QTM_NO_GAP_FILLING;
		if (in12d4) {
			volatile V032 *cp = &subch->renderTextureQuadratic.ControlPointOut12d4.y0_x0;
			for (i = 0; i < 9; i++) cp[i] = pt12d4(p[i][0], p[i][1]);
		} else {
			volatile V032 *cp = &subch->renderTextureQuadratic.ControlPointOut.y0_x0;
			for (i = 0; i < 9; i++) cp[i] = pt16(p[i][0], p[i][1]);
		}
		nv_texels(subch, subch->renderTextureQuadratic.Color, t);
	} else {
		nv_wait(subch, 6 * 4);
		subch->control.object = OBJ_BTM(dbpipe_hidden_buffer + (alpha ? 2 : 0));
		subch->renderTextureBilinear.SubdivideIn = ((U032)code_of(t->w) << 4) | (U032)code_of(t->h) | NV_BTM_NO_GAP_FILLING;
		if (in12d4) {
			volatile V032 *cp = &subch->renderTextureBilinear.ControlPointOut12d4.y0_x0;
			for (i = 0; i < 4; i++) cp[i] = pt12d4(p[i][0], p[i][1]);
		} else {
			volatile V032 *cp = &subch->renderTextureBilinear.ControlPointOut.y0_x0;
			for (i = 0; i < 4; i++) cp[i] = pt16(p[i][0], p[i][1]);
		}
		nv_texels(subch, subch->renderTextureBilinear.Color, t);
	}
}

static void hw_clip_set(int x, int y, int w, int h)
{
	volatile NvSubchannel *subch;
	if (!up || !nvio.channel) return;
	if (x == hw_clip[0] && y == hw_clip[1] && w == hw_clip[2] && h == hw_clip[3]) return;
	subch = &nvio.channel->subchannel[0];
	wait_switch();
	nv_wait(subch, 3 * 4);
	subch->control.object = OBJ_IBLACK0;
	subch->imageBlackRectangle.SetRectangle.y_x = ((U032)(y & 0xffff) << 16) | (U032)(x & 0xffff);
	subch->imageBlackRectangle.SetRectangle.height_width = ((U032)(h & 0xffff) << 16) | (U032)(w & 0xffff);
	hw_clip[0] = x; hw_clip[1] = y; hw_clip[2] = w; hw_clip[3] = h;
	Nvd.clips++;
}

static int hw_init(HWND hwnd, int single)
{
	static int hooks;
	if (!NVLIB_InitDBPipe((int)hwnd)) { qp_log("nvdev: NVLIB_InitDBPipe failed (NV1 present? desktop 640x480x16?)\n"); return 0; }
	if (!NVLIB_InitBTexQuad(RGB555)) { qp_log("nvdev: InitBTexQuad failed\n"); NVLIB_DestroyDBPipe(); return 0; }
	timer_up = NVLIB_InitTimer() ? 1 : 0;
	qtex_up = NVLIB_InitQTexQuad(RGB555) ? 1 : 0;
	if (qtex_up) NVLIB_InitDivLUT();
	btexa_up = NVLIB_InitBTexQuadA(ARGB1555) ? 1 : 0;
	qtexa_up = (qtex_up && NVLIB_InitQTexQuadA(ARGB1555)) ? 1 : 0;
	rect_up = NVLIB_InitRectangle(RGB555) ? 1 : 0;
	tri_up = NVLIB_InitTriangle(RGB555) ? 1 : 0;
	qp_log("nvdev: NV1 up: timer %d qtex %d btexa %d qtexa %d rect %d tri %d\n", timer_up, qtex_up, btexa_up, qtexa_up, rect_up, tri_up);
	up = 1;
	if (single) NVLIB_DisableDB(TRUE);
	prevfilter = SetUnhandledExceptionFilter(crashfilter);
	if (!hooks) { signal(SIGABRT, abortsignal); atexit(atexit_shutdown); hooks = 1; }
	if (!qtex_up || !btexa_up || !qtexa_up || !rect_up || !tri_up) {
		qp_log("nvdev: a required NV1 object failed to init\n");
		nvd_shutdown();
		return 0;
	}
	hw_clip_set(0, 0, scr_w, scr_h);
	return 1;
}

/* Teardown in reverse init order with a timer fence before each (NvioDestroyObject writes to the
   FIFO with no free check; quadbuild: DestroyDBPipe alone left Wub hard-locking the next NVLIB app). */
static void hw_shutdown(void)
{
	if (!up) return;
	hw_clip_set(0, 0, 4096, 4096);	/* NVLIB's "off" */
	up = 0;
	SetUnhandledExceptionFilter(prevfilter);
#define FENCE() do { if (timer_up) NVLIB_ReadTimer(); } while (0)
	if (tri_up) { FENCE(); NVLIB_DestroyTriangle(); tri_up = 0; }
	if (rect_up) { FENCE(); NVLIB_DestroyRectangle(); rect_up = 0; }
	if (qtexa_up) { FENCE(); NVLIB_DestroyQTexQuadA(); qtexa_up = 0; }
	if (btexa_up) { FENCE(); NVLIB_DestroyBTexQuadA(); btexa_up = 0; }
	if (qtex_up) { FENCE(); NVLIB_DestroyQTexQuad(); qtex_up = 0; }
	FENCE(); NVLIB_DestroyBTexQuad();
	if (timer_up) { NVLIB_ReadTimer(); NVLIB_DestroyTimer(); timer_up = 0; }
#undef FENCE
	NVLIB_DestroyDBPipe();	/* -> NvClose() */
	qp_log("nvdev: NV1 shut down, channel closed\n");
}
#endif /* QP_NV1 */

/* =============================== common ================================ */
int nvd_init(void *hwnd, int w, int h, int hw, int single)
{
	scr_w = w; scr_h = h;
	clip_x0 = 0; clip_y0 = 0; clip_x1 = w; clip_y1 = h;
	dclip_x0 = 0; dclip_y0 = 0; dclip_x1 = w; dclip_y1 = h;
	use_hw = 0;
	if (hw) {
#ifdef QP_NV1
		if (!hw_init((HWND)hwnd, single)) return 0;
		use_hw = 1;
		return 1;
#else
		(void)hwnd; (void)single;
		qp_log("nvdev: this exe was built without QP_NV1\n");
		return 0;
#endif
	}
	sim = (u16 *)qp_alloc((size_t)w * h * sizeof(u16));
	memset(sim, 0, (size_t)w * h * sizeof(u16));
	return 1;
}

void nvd_shutdown(void)
{
#ifdef QP_NV1
	if (use_hw) hw_shutdown();
#endif
}

/* ---- drawing (immediate) ---- */
static void draw_clip(int x0, int y0, int x1, int y1)
{
	dclip_x0 = x0; dclip_y0 = y0; dclip_x1 = x1; dclip_y1 = y1;
#ifdef QP_NV1
	if (use_hw) { double c0 = nvd_rdtsc(); hw_clip_set(x0, y0, x1 - x0, y1 - y0); Nvd.submit_cyc += nvd_rdtsc() - c0; }
#endif
}

static void draw_rect(int x0, int y0, int x1, int y1, unsigned rgb555)	/* already clipped */
{
	double c0 = nvd_rdtsc();
#ifdef QP_NV1
	if (use_hw) {
		NvuRect16 r;
		r.x = (S016)x0; r.y = (S016)y0; r.w = (U016)(x1 - x0); r.h = (U016)(y1 - y0);
		wait_switch();
		NVLIB_DrawRectangle((U032)rgb555, &r);
		Nvd.submit_cyc += nvd_rdtsc() - c0;
		return;
	}
#endif
	{
		int y, x;
		for (y = y0; y < y1; y++)
			for (x = x0; x < x1; x++) sim[y * scr_w + x] = (u16)rgb555;
	}
	Nvd.submit_cyc += nvd_rdtsc() - c0;
}

static void draw_tri(const float p[3][2], unsigned rgb555)
{
	double c0 = nvd_rdtsc();
#ifdef QP_NV1
	if (use_hw) {
		Nvu1Pt16 q[3];
		int i;
		for (i = 0; i < 3; i++) {
			int x = (int)floor(p[i][0] + 0.5f), y = (int)floor(p[i][1] + 0.5f);
			if (x < -16000) x = -16000; if (x > 16000) x = 16000;
			if (y < -16000) y = -16000; if (y > 16000) y = 16000;
			q[i].x = (S016)x; q[i].y = (S016)y;
		}
		wait_switch();
		NVLIB_DrawTriangle((U032)rgb555, q);
		Nvd.submit_cyc += nvd_rdtsc() - c0;
		return;
	}
#endif
	{
		double x[3], y[3], u[3] = { 0, 0, 0 }, v[3] = { 0, 0, 0 };
		int i;
		for (i = 0; i < 3; i++) { x[i] = p[i][0]; y[i] = p[i][1]; }
		sim_tri(x, y, u, v, NULL, 0, (int)(rgb555 & 0x7fff) | 0x10000);
	}
	Nvd.submit_cyc += nvd_rdtsc() - c0;
}

static void draw_patch(const nvtexref *t, const float (*pts)[2], int npts, int alpha)
{
	double c0 = nvd_rdtsc();
#ifdef QP_NV1
	if (use_hw) { hw_patch(t, pts, npts, alpha); Nvd.submit_cyc += nvd_rdtsc() - c0; return; }
#endif
	{	/* the sim's drawing counts as time in draw calls too, so the CPU split matches the NV1 run's */
		nvtexref e;
		if (t->ix) { e = *t; expand_lit(t, litbuf); e.p = litbuf; e.pitch = t->w; e.ix = NULL; t = &e; }
		sim_patch(t, pts, npts, alpha);
	}
	Nvd.submit_cyc += nvd_rdtsc() - c0;
}

/* ---- deferred submission ----
   After a flip the back buffer stays on screen until the next vertical blank, and drawing into it
   has to wait. Instead of idling, draw calls are recorded while the flip is pending and replayed
   the moment it completes (polled on every call). From then on the frame draws immediately, so the
   card's fill keeps overlapping the CPU work between draws. Texels a caller reuses (copy = 1) are
   copied into the queue. The simulator has no pending flip: with mode 2 it records the whole frame
   and replays it at the flip (a check that replay draws exactly the same). */
enum { Q_CLIP, Q_RECT, Q_TRI, Q_PATCH };
typedef struct {
	int op, npts, alpha, a, b, c, d;
	unsigned rgb;
	float pts[9][2];
	nvtexref t;
} qcmd;
#define QMAX 8192
#define QTEXMAX (512 * 1024)
static qcmd *qbuf;
static u16 *qtex;
static int qn, qtexn, queuing, queue_mode = 1;
static int sim_flip_pending;

void nvd_set_queue(int mode) { queue_mode = mode; }

static int flip_pending(void)
{
#ifdef QP_NV1
	if (use_hw) return BufferSwitched.status == NV_STATUS_IN_PROGRESS;
#endif
	return sim_flip_pending;
}

static void flush_queue(void)
{
	int i;
	queuing = 0;
	for (i = 0; i < qn; i++) {
		qcmd *c = &qbuf[i];
		switch (c->op) {
		case Q_CLIP: draw_clip(c->a, c->b, c->c, c->d); break;
		case Q_RECT: draw_rect(c->a, c->b, c->c, c->d, c->rgb); break;
		case Q_TRI: draw_tri((const float (*)[2])c->pts, c->rgb); break;
		case Q_PATCH: draw_patch(&c->t, (const float (*)[2])c->pts, c->npts, c->alpha); break;
		}
	}
	Nvd.queued += qn;
	qn = qtexn = 0;
}

/* a slot to record into, or NULL: draw now (queue off, flip done, or queue full) */
static qcmd *queue_slot(void)
{
	if (!queuing) return NULL;
	if (queue_mode == 1 && !flip_pending()) { flush_queue(); return NULL; }
	if (qn >= QMAX) { flush_queue(); return NULL; }
	return &qbuf[qn++];
}

void nvd_begin_frame(void)
{
	memset(&Nvd, 0, sizeof(Nvd));
	wait_ms = 0;
	if (!qbuf) { qbuf = (qcmd *)qp_alloc(QMAX * sizeof(qcmd)); qtex = (u16 *)qp_alloc(QTEXMAX * sizeof(u16)); }
	qn = qtexn = 0;
	if (!use_hw && queue_mode == 2) sim_flip_pending = 1;
	queuing = queue_mode && flip_pending();
}

void nvd_clip(int x0, int y0, int x1, int y1)
{
	qcmd *c;
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > scr_w) x1 = scr_w;
	if (y1 > scr_h) y1 = scr_h;
	if (x1 <= x0 || y1 <= y0) { x0 = y0 = 0; x1 = y1 = 1; }	/* nothing visible: a 1-px box */
	clip_x0 = x0; clip_y0 = y0; clip_x1 = x1; clip_y1 = y1;
	if ((c = queue_slot()) != NULL) { c->op = Q_CLIP; c->a = x0; c->b = y0; c->c = x1; c->d = y1; return; }
	draw_clip(x0, y0, x1, y1);
}
void nvd_noclip(void) { nvd_clip(0, 0, scr_w, scr_h); }

void nvd_rect(int x0, int y0, int x1, int y1, unsigned rgb555)
{
	qcmd *c;
	if (x0 < clip_x0) x0 = clip_x0;
	if (y0 < clip_y0) y0 = clip_y0;
	if (x1 > clip_x1) x1 = clip_x1;
	if (y1 > clip_y1) y1 = clip_y1;
	if (x1 <= x0 || y1 <= y0) return;
	Nvd.rects++;
	Nvd.fillpx += (double)(x1 - x0) * (y1 - y0);
	if ((c = queue_slot()) != NULL) { c->op = Q_RECT; c->a = x0; c->b = y0; c->c = x1; c->d = y1; c->rgb = rgb555; return; }
	draw_rect(x0, y0, x1, y1, rgb555);
}

void nvd_tri(const float p[3][2], unsigned rgb555)
{
	qcmd *c;
	Nvd.tris++;
	bbox_fill(p, 3);
	if ((c = queue_slot()) != NULL) { c->op = Q_TRI; memcpy(c->pts, p, 3 * 2 * sizeof(float)); c->rgb = rgb555; return; }
	draw_tri(p, rgb555);
}

void nvd_patch(const nvtexref *t, const float (*pts)[2], int npts, int alpha)
{
	qcmd *c;
	int k;
	for (k = 0; k < npts; k++)	/* the S12.4 range: the rasteriser's coordinates are 12-bit, larger ones wrap */
		if (pts[k][0] < -2040.0f || pts[k][0] > 2040.0f || pts[k][1] < -2040.0f || pts[k][1] > 2040.0f) { Nvd.oor++; return; }
	if (npts == 9) Nvd.qpatches++; else Nvd.bpatches++;
	if (alpha) Nvd.apatches++;
	Nvd.texels += (double)t->w * t->h;
	bbox_fill(pts, npts);
	if ((c = queue_slot()) != NULL) {
		c->op = Q_PATCH; c->npts = npts; c->alpha = alpha; c->t = *t;
		memcpy(c->pts, pts, npts * 2 * sizeof(float));
		if (t->copy) {	/* the caller reuses this buffer: keep a copy */
			int y;
			if (qtexn + t->w * t->h > QTEXMAX) { qn--; flush_queue(); draw_patch(t, pts, npts, alpha); return; }
			for (y = 0; y < t->h; y++) memcpy(qtex + qtexn + y * t->w, t->p + y * t->pitch, t->w * sizeof(u16));
			c->t.p = qtex + qtexn; c->t.pitch = t->w; c->t.copy = 0;
			qtexn += t->w * t->h;
		}
		return;
	}
	draw_patch(t, pts, npts, alpha);
}

void nvd_flip(void)
{
	if (queuing) flush_queue();	/* recorded before the last flip completed: send it now */
	sim_flip_pending = 0;
#ifdef QP_NV1
	if (use_hw) {
		wait_switch();
		NVLIB_FlipDBPipe(FALSE);	/* don't spin here: the next frame's CPU work runs while the flip is pending */
		return;
	}
#endif
}
