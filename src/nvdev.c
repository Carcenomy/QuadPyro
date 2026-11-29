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
/* FIFO instrumentation (qpprof), whole run: free-count reads the texel loops make when their cached
   count runs out (reads), how many found the FIFO full (full: the card is behind the CPU), the bytes
   free they saw, and the extra polls while it stayed full (spins, ~0.33 us each); texel DWORDs sent.
   -nvexpandtime: each patch's texels first run through the same loops into RAM (no FIFO reads), timed
   as expand_cyc and left out of submit_cyc: the CPU's share of streaming, apart from the card's. */
unsigned long nvd_fifo_reads, nvd_fifo_full, nvd_fifo_spins, nvd_texdw;
double nvd_fifo_bytes, nvd_expand_cyc;
int nvd_expand_time;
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
/* ---- the stepped form's texel stream, per row the cheapest loop that gives the same texels ----
   Row light: the fade row is (la + lc y + (lb + ld y) x) >> 16, linear along the row, so when both
   ends of a row fall in one fade row every texel of the row does (most rows: light changes slowly)
   and the palette row is fixed for the row: no light arithmetic per texel. Row walk: dV == 0 (the row
   runs along the bitmap's rows) fixes the source row, dU == 0 fixes the column. Otherwise the general
   walk with the fixed palette row, and rows whose light crosses a fade row take the general loop.
   Built in both exes: the NV1 streams it into the FIFO window, the simulator (seq 1) into RAM, so
   -nvlooptest can check it texel for texel against the old loop. -nvoldloops: the old loop on the NV1. */
int nvd_old_loops, nvd_loop_test;
int nvd_obj_cache;	/* -nvobjcache (see hw_patch) */
unsigned long nvd_obj_skipped;
static unsigned long nvd_last_obj;
long nvd_rows_fixed_light, nvd_rows_light_varies, nvd_rows_along, nvd_rows_down, nvd_loop_mismatch;
static int g_dry;
#ifdef QP_NV1
static int nv_free(volatile NvSubchannel *subch);
#define FW2() do { if (avail < 4) { if (g_dry || seq) avail = 124; else { avail = nv_free((volatile NvSubchannel *)subch); nvd_fifo_reads++; nvd_fifo_bytes += avail; \
	if (avail < 4) { nvd_fifo_full++; do { avail = nv_free((volatile NvSubchannel *)subch); nvd_fifo_spins++; } while (avail < 4); } } } } while (0)
#else
#define FW2() do { if (avail < 4) avail = 124; } while (0)
#endif
#define CHUNK(BODY) while (n > 0) { int k, i; FW2(); k = avail >> 2; if (k > n) k = n; if (k > 27) k = 27; \
	for (i = 0; i < k; i++) { BODY } n -= k; avail -= k * 4; if (seq) color += k; }
#define CUTC(pr, a) ((a) == 255 ? 0u : (unsigned)((pr)[a] | 0x8000))
/* two texels (a, b) of the row and the walk on; per row kind */
#define F_ALONG unsigned a = rb[(U >> 16) & um]; unsigned b = rb[((U + dU) >> 16) & um]; U += dU2;
#define F_DOWN unsigned a = cb[((V >> 16) & vm) << sh]; unsigned b = cb[(((V + dV) >> 16) & vm) << sh]; V += dV2;
#define F_GEN unsigned a = bm[(((V >> 16) & vm) << sh) | ((U >> 16) & um)]; unsigned b = bm[((((V + dV) >> 16) & vm) << sh) | (((U + dU) >> 16) & um)]; U += dU2; V += dV2;
/* colour: fixed fade row pr */
#define C_FIX color[i] = cut ? (CUTC(pr, a) | (CUTC(pr, b) << 16)) : ((unsigned)pr[a] | ((unsigned)pr[b] << 16));
/* colour: fade row changing along the row: pr holds for texels before nb; a pair reaching nb takes each
   texel's own row (the old arithmetic) and the next run is found */
#define C_RUN if (x + 1 < nb) { C_FIX } else { const u16 *p0 = pal + (((l0 + st * x) >> 16) << 8), *p1 = pal + (((l0 + st * (x + 1)) >> 16) << 8); \
	color[i] = cut ? (CUTC(p0, a) | (CUTC(p1, b) << 16)) : ((unsigned)p0[a] | ((unsigned)p1[b] << 16)); \
	if (x + 2 < w) { int r = (l0 + st * (x + 2)) >> 16; pr = pal + (r << 8); nb = run_end(l0, st, r, w); } } x += 2;
static int run_end(int l0, int st, int r, int w)	/* first x past those in fade row r (l0 + st x in row r) */
{
	int x;
	if (st > 0) x = (int)((((__int64)(r + 1) << 16) - l0 + st - 1) / st);
	else if (st < 0) x = (int)(((__int64)l0 - ((__int64)r << 16) + 1 + (-st) - 1) / (-st));
	else return w;
	return x < w ? x : w;
}
static void stream_uv(void *subch, volatile unsigned *color, const nvtexref *t, int seq)
{
	int avail = 0, y, sh = t->sh, um = t->um, vm = t->vm, cut = t->cut, w = t->w;
	const u16 *pal = t->pal;
	const unsigned char *bm = t->uvtex;
	(void)subch;
	for (y = 0; y < t->h; y++) {
		int U = t->u0 + t->uy * y, V = t->v0 + t->vy * y, dU = t->ux + t->uxy * y, dV = t->vx + t->vxy * y;
		int l0 = t->la + t->lc * y, st = t->lb + t->ld * y;
		int n = w >> 1, r0 = l0 >> 16, r1 = (l0 + st * (w - 1)) >> 16, dU2 = dU << 1, dV2 = dV << 1, x = 0, nb;
		const u16 *pr = pal + (r0 << 8);
		const unsigned char *rb = bm + (((V >> 16) & vm) << sh), *cb = bm + ((U >> 16) & um);
		if (r0 == r1) {
			nvd_rows_fixed_light++;
			if (dV == 0) { nvd_rows_along++; CHUNK(F_ALONG C_FIX) }
			else if (dU == 0) { nvd_rows_down++; CHUNK(F_DOWN C_FIX) }
			else CHUNK(F_GEN C_FIX)
		} else {
			nvd_rows_light_varies++;
			nb = run_end(l0, st, r0, w);
			if (dV == 0) { nvd_rows_along++; CHUNK(F_ALONG C_RUN) }
			else if (dU == 0) { nvd_rows_down++; CHUNK(F_DOWN C_RUN) }
			else CHUNK(F_GEN C_RUN)
		}
	}
}

static u16 litbuf[256 * 256], litbuf2[256 * 256];
static void expand_lit(const nvtexref *t, u16 *d)
{
	int x, y;
	if (t->uvtex && !nvd_old_loops && !nvd_loop_test) { stream_uv(NULL, (volatile unsigned *)d, t, 1); return; }
	if (t->uvtex) {
		for (y = 0; y < t->h; y++) {
			int U = t->u0 + t->uy * y, V = t->v0 + t->vy * y, dU = t->ux + t->uxy * y, dV = t->vx + t->vxy * y;
			int l = t->la + t->lc * y, st = t->lb + t->ld * y;
			for (x = 0; x < t->w; x++, U += dU, V += dV, l += st) {
				int i = t->uvtex[(((V >> 16) & t->vm) << t->sh) | ((U >> 16) & t->um)];
				*d++ = (u16)(t->cut ? (i == 255 ? 0 : (t->pal[((l >> 16) << 8) + i] | 0x8000)) : t->pal[((l >> 16) << 8) + i]);
			}
		}
		return;
	}
	for (y = 0; y < t->h; y++) {
		const unsigned char *r = t->ix + y * t->ixpitch;
		const unsigned short *m = t->map ? t->map + y * t->ixpitch : NULL;
		int l = t->la + t->lc * y, st = t->lb + t->ld * y;
		for (x = 0; x < t->w; x++, r += t->sx, l += st) {
			int i = m ? t->ix[m[x * t->sx]] : *r;
			*d++ = (u16)(t->cut ? (i == 255 ? 0 : (t->pal[((l >> 16) << 8) + i] | 0x8000)) : t->pal[((l >> 16) << 8) + i]);
		}
	}
}

/* =============================== SIM ================================ */
static u16 *sim;

double nvd_sim_px;	/* SIM: textured pixels written (true fill, overdraw included) */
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
			nvd_sim_px++;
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
static volatile V032 drybuf[32];
#define FREE_WAIT() do { if (avail < 4) { if (g_dry) avail = 124; else { avail = nv_free(subch); nvd_fifo_reads++; nvd_fifo_bytes += avail; 	if (avail < 4) { nvd_fifo_full++; do { avail = nv_free(subch); nvd_fifo_spins++; } while (avail < 4); } } } } while (0)

/* ---- triple buffering (opt-in, -triple) ----
   NVLIB's double buffer is ITV(0) and ITV(1) on video switch VSW(0); the context ordinal selects the
   switch input shown from the next frame on (NVTR: "selects which of the inputs is connected to the
   output", an array of 56). Every drawing patch exists once per buffer. A third buffer is ITV(2) on
   switch input 2, plus a third copy of each chain we draw with, on names above NVLIB's (OBJNAMES.TXT:
   BTM/QTM <= 5, RECT <= 5, TRI <= 3, STENCIL <= 37, image cords <= 101, video cords <= 3).
   Buffers: vis (on screen), pend (flip requested, shown at the next vblank) and the one drawn, which
   is never either, so drawing never waits. A flip waits only if the previous one is still pending. */
extern int NvioCreateObject(U032 object, char *osname);
extern void NvioDestroyObject(U032 object);
#define NVNAME(cls, i) ((U032)(cls) + (((U032)(i) + 1) << 16))
#define T_ITV2 NVNAME(NV_IMAGE_TO_VIDEO, 2)
#define T_PCV4 NVNAME(NV_PATCHCORD_VIDEO, 4)
#define T_VSW0 NVNAME(NV_VIDEO_SWITCH, 0)
#define T_CO0 NVNAME(NV_CONTEXT_ORDINAL, 0)
#define T_CDTM253 NVNAME(NV_CONTEXT_DMA_TO_MEMORY, 253)
#define T_NCHAIN 6
#ifndef NV_OS_CANVAS_WINDOW
#define NV_OS_CANVAS_WINDOW "WND%u:"	/* NVWIN32.H */
#define NV_OS_MAX_NAME_LENGTH 32
#endif
static int triple_want, nbuf = 2, dbuf = 1, vis = 0, pend = -1;
static U032 o_btm[3], o_btma[3], o_qtm[3], o_qtma[3], o_rect[3], o_tri[3];
static U032 t_obj[T_NCHAIN], t_st[T_NCHAIN], t_pco[T_NCHAIN], t_pcs[T_NCHAIN];
static int t_made;	/* objects created so far, in creation order, for teardown */
static U032 t_list[T_NCHAIN * 4 + 2];

void nvd_set_triple(int on) { triple_want = on; }
int nvd_buffers(void) { return nbuf; }

static int cur_buf(void) { return nbuf == 3 ? dbuf : (int)dbpipe_hidden_buffer; }

static int t_create(U032 name, char *os)
{
	int r = NvioCreateObject(name, os);
	if (r == 0) t_list[t_made++] = name;
	else qp_log("nvdev: triple: creating object %08lx failed (%d)\n", (unsigned long)name, r);
	return r == 0;
}

static void triple_teardown(void)
{
	volatile NvSubchannel *s = &nvio.channel->subchannel[0];
	if (!t_made) return;
	if (timer_up) NVLIB_ReadTimer();
	nv_wait(s, 2 * 4);
	s->control.object = T_VSW0; nvd_last_obj = 0;
	s->videoSwitch.SetVideoInput[2] = NV_NULL_OBJECT;
	while (t_made > 0) {	/* reverse creation order, fenced like NVLIB's own teardown needs */
		if (timer_up) NVLIB_ReadTimer();
		NvioDestroyObject(t_list[--t_made]);
	}
}

static int triple_init(HWND hwnd)
{
	volatile NvSubchannel *s = &nvio.channel->subchannel[0];
	char os[NV_OS_MAX_NAME_LENGTH];
	int i, ok = 1;
	static const U032 cls[T_NCHAIN] = { NV_RENDER_TEXTURE_BILINEAR, NV_RENDER_TEXTURE_BILINEAR, NV_RENDER_TEXTURE_QUADRATIC,
		NV_RENDER_TEXTURE_QUADRATIC, NV_RENDER_SOLID_RECTANGLE, NV_RENDER_SOLID_TRIANGLE };
	static const int idx[T_NCHAIN] = { 6, 7, 6, 7, 6, 4 };	/* BTM, BTM alpha, QTM, QTM alpha, RECT, TRI */
	static const int fmt_alpha[T_NCHAIN] = { 0, 1, 0, 1, 0, 0 };
	for (i = 0; i < T_NCHAIN; i++) {
		t_obj[i] = NVNAME(cls[i], idx[i]);
		t_st[i] = NVNAME(NV_IMAGE_STENCIL, 40 + i);
		t_pco[i] = NVNAME(NV_PATCHCORD_IMAGE, 110 + 2 * i);
		t_pcs[i] = NVNAME(NV_PATCHCORD_IMAGE, 111 + 2 * i);
	}
	sprintf(os, NV_OS_CANVAS_WINDOW, (unsigned)hwnd);
	ok = ok && t_create(T_ITV2, os);
	ok = ok && t_create(T_PCV4, NULL);
	for (i = 0; ok && i < T_NCHAIN; i++)
		ok = t_create(t_obj[i], NULL) && t_create(t_pco[i], NULL) && t_create(t_st[i], NULL) && t_create(t_pcs[i], NULL);
	if (!ok) { triple_teardown(); return 0; }
	/* wire: object -> cord -> stencil(in 0; in 1 = the shared clip rectangle) -> cord -> ITV(2) */
	for (i = 0; i < T_NCHAIN; i++) {
		nv_wait(s, 9 * 4);
		s->control.object = t_obj[i]; nvd_last_obj = 0;
		s->renderSolidRectangle.SetImageOutput = t_pco[i];	/* 0x200 in every render class */
		if (cls[i] == NV_RENDER_TEXTURE_BILINEAR) s->renderTextureBilinear.SetColorFormat = fmt_alpha[i] ? ARGB1555 : RGB555;
		else if (cls[i] == NV_RENDER_TEXTURE_QUADRATIC) s->renderTextureQuadratic.SetColorFormat = fmt_alpha[i] ? ARGB1555 : RGB555;
		else if (cls[i] == NV_RENDER_SOLID_RECTANGLE) s->renderSolidRectangle.SetColorFormat = RGB555;
		else s->renderSolidTriangle.SetColorFormat = RGB555;
		s->control.object = t_st[i]; nvd_last_obj = 0;
		s->imageStencil.SetImageOutput = t_pcs[i];
		s->imageStencil.SetImageInput[0] = t_pco[i];
		s->imageStencil.SetImageInput[1] = NVNAME(NV_PATCHCORD_IMAGE, 0);	/* NVLIB_IBLACK(0)'s cord */
		s->control.object = T_ITV2; nvd_last_obj = 0;
		s->imageToVideo.SetImageInput[i] = t_pcs[i];
	}
	nv_wait(s, 6 * 4);
	s->control.object = T_ITV2; nvd_last_obj = 0;
	s->imageToVideo.SetVideoOutput = T_PCV4;
	s->control.object = T_VSW0; nvd_last_obj = 0;
	s->videoSwitch.SetVideoInput[2] = T_PCV4;
	s->videoSwitch.SetSwitchNotifyCtxDma[2] = T_CDTM253;
	if (timer_up) NVLIB_ReadTimer();	/* fence: let the card take the patch before it is used */
	o_btm[2] = t_obj[0]; o_btma[2] = t_obj[1]; o_qtm[2] = t_obj[2]; o_qtma[2] = t_obj[3]; o_rect[2] = t_obj[4]; o_tri[2] = t_obj[5];
	/* NVLIB keeps showing input 0 after init (hidden = 1) unless a flip is pending */
	while (BufferSwitched.status == NV_STATUS_IN_PROGRESS) ;
	vis = (int)dbpipe_hidden_buffer ^ 1; pend = -1;
	dbuf = vis == 0 ? 1 : 0;
	nbuf = 3;
	return 1;
}

static void triple_flip(void)
{
	volatile NvSubchannel *s = &nvio.channel->subchannel[0];
	if (pend >= 0) {	/* the previous flip is still waiting for its vblank: wait (the CPU is ahead) */
		if (BufferSwitched.status == NV_STATUS_IN_PROGRESS) {
			LARGE_INTEGER a, b, f;
			QueryPerformanceCounter(&a);
			while (BufferSwitched.status == NV_STATUS_IN_PROGRESS) ;
			QueryPerformanceCounter(&b); QueryPerformanceFrequency(&f);
			wait_ms += (double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)f.QuadPart;
		}
		vis = pend; pend = -1;
	}
	nv_wait(s, 4 * 4);
	BufferSwitched.status = NV_STATUS_IN_PROGRESS;
	s->control.object = T_VSW0; nvd_last_obj = 0;
	s->videoSwitch.SetSwitchNotify[vis] = NV_NOTIFY_WONT_SLEEP;
	s->control.object = T_CO0; nvd_last_obj = 0;
	s->contextOrdinal.SetOrdinal = (U032)dbuf;
	pend = dbuf;
	dbuf = 3 - vis - pend;	/* the one neither shown nor waiting */
}

/* before teardown: get input 0 or 1 back on screen, with a bounded wait */
static void triple_restore(void)
{
	volatile NvSubchannel *s = &nvio.channel->subchannel[0];
	DWORD t0 = GetTickCount();
	while (BufferSwitched.status == NV_STATUS_IN_PROGRESS && GetTickCount() - t0 < 200) ;
	if (pend >= 0) { vis = pend; pend = -1; }
	if (vis == 2) {
		nv_wait(s, 4 * 4);
		BufferSwitched.status = NV_STATUS_IN_PROGRESS;
		s->control.object = T_VSW0; nvd_last_obj = 0;
		s->videoSwitch.SetSwitchNotify[2] = NV_NOTIFY_WONT_SLEEP;
		s->control.object = T_CO0; nvd_last_obj = 0;
		s->contextOrdinal.SetOrdinal = 0;
		t0 = GetTickCount();
		while (BufferSwitched.status == NV_STATUS_IN_PROGRESS && GetTickCount() - t0 < 200) ;
		vis = 0;
	}
	BufferSwitched.status = NV_STATUS_DONE_OK;
	dbpipe_hidden_buffer = vis ^ 1;	/* NVLIB's view again */
	nbuf = 2;
}

static void hw_rect3(int x0, int y0, int x1, int y1, unsigned rgb555)
{
	volatile NvSubchannel *s = &nvio.channel->subchannel[0];
	nv_wait(s, 4 * 4);
	s->control.object = o_rect[dbuf]; nvd_last_obj = 0;
	s->renderSolidRectangle.Color = rgb555;
	s->renderSolidRectangle.Rectangle[0].y_x = ((U032)(y0 & 0xffff) << 16) | (U032)(x0 & 0xffff);
	s->renderSolidRectangle.Rectangle[0].height_width = ((U032)((y1 - y0) & 0xffff) << 16) | (U032)((x1 - x0) & 0xffff);
}

static void hw_tri3(const int *x, const int *y, unsigned rgb555)
{
	volatile NvSubchannel *s = &nvio.channel->subchannel[0];
	nv_wait(s, 5 * 4);
	s->control.object = o_tri[dbuf]; nvd_last_obj = 0;
	s->renderSolidTriangle.Color = rgb555;
	s->renderSolidTriangle.Triangle.y0_x0 = ((U032)(y[0] & 0xffff) << 16) | (U032)(x[0] & 0xffff);
	s->renderSolidTriangle.Triangle.y1_x1 = ((U032)(y[1] & 0xffff) << 16) | (U032)(x[1] & 0xffff);
	s->renderSolidTriangle.Triangle.y2_x2 = ((U032)(y[2] & 0xffff) << 16) | (U032)(x[2] & 0xffff);
}

void nvd_poll_flip(void);
static void wait_switch(void)
{
	if (nbuf == 3) return;	/* the buffer drawn is never the one shown or waiting */
	if (BufferSwitched.status == NV_STATUS_IN_PROGRESS) {
		LARGE_INTEGER a, b, f;
		QueryPerformanceCounter(&a);
		while (BufferSwitched.status == NV_STATUS_IN_PROGRESS) ;
		nvd_poll_flip();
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
			FREE_WAIT();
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

/* the mapped form: as nv_texels_lit, each index fetched through the face's texel map */
static void nv_texels_map(volatile NvSubchannel *subch, volatile V032 *color, const nvtexref *t)
{
	int avail = 0, y, sx = t->sx;
	const u16 *pal = t->pal;
	const unsigned char *bm = t->ix;
	for (y = 0; y < t->h; y++) {
		const unsigned short *r = t->map + y * t->ixpitch;
		int l = t->la + t->lc * y, st = t->lb + t->ld * y;
		int n = t->w >> 1;
		while (n > 0) {
			int k, i;
			FREE_WAIT();
			k = avail >> 2;
			if (k > n) k = n;
			if (k > 27) k = 27;
			if (t->cut)
				for (i = 0; i < k; i++) {
					int a = bm[r[0]], b = bm[r[sx]];
					U032 c0 = a == 255 ? 0 : (U032)(pal[((l >> 16) << 8) + a] | 0x8000);
					U032 c1 = b == 255 ? 0 : (U032)(pal[(((l + st) >> 16) << 8) + b] | 0x8000);
					color[i] = c0 | (c1 << 16);
					r += sx << 1; l += st << 1;
				}
			else
				for (i = 0; i < k; i++) {
					U032 c0 = pal[((l >> 16) << 8) + bm[r[0]]], c1 = pal[(((l + st) >> 16) << 8) + bm[r[sx]]];
					color[i] = c0 | (c1 << 16);
					r += sx << 1; l += st << 1;
				}
			n -= k; avail -= k * 4;
		}
	}
}

/* the stepped form: the affine walk through the source bitmap, two texels per DWORD */
static void nv_texels_uv(volatile NvSubchannel *subch, volatile V032 *color, const nvtexref *t)
{
	int avail = 0, y, sh = t->sh, um = t->um, vm = t->vm;
	const u16 *pal = t->pal;
	const unsigned char *bm = t->uvtex;
	for (y = 0; y < t->h; y++) {
		int U = t->u0 + t->uy * y, V = t->v0 + t->vy * y, dU = t->ux + t->uxy * y, dV = t->vx + t->vxy * y;
		int l = t->la + t->lc * y, st = t->lb + t->ld * y;
		int n = t->w >> 1;
		while (n > 0) {
			int k, i;
			FREE_WAIT();
			k = avail >> 2;
			if (k > n) k = n;
			if (k > 27) k = 27;
			if (t->cut)
				for (i = 0; i < k; i++) {
					int a = bm[(((V >> 16) & vm) << sh) | ((U >> 16) & um)], b;
					U032 c0, c1;
					U += dU; V += dV;
					b = bm[(((V >> 16) & vm) << sh) | ((U >> 16) & um)];
					U += dU; V += dV;
					c0 = a == 255 ? 0 : (U032)(pal[((l >> 16) << 8) + a] | 0x8000);
					c1 = b == 255 ? 0 : (U032)(pal[(((l + st) >> 16) << 8) + b] | 0x8000);
					color[i] = c0 | (c1 << 16);
					l += st << 1;
				}
			else
				for (i = 0; i < k; i++) {
					int a = bm[(((V >> 16) & vm) << sh) | ((U >> 16) & um)], b;
					U += dU; V += dV;
					b = bm[(((V >> 16) & vm) << sh) | ((U >> 16) & um)];
					U += dU; V += dV;
					color[i] = (U032)pal[((l >> 16) << 8) + a] | ((U032)pal[(((l + st) >> 16) << 8) + b] << 16);
					l += st << 1;
				}
			n -= k; avail -= k * 4;
		}
	}
}

static void nv_texels(volatile NvSubchannel *subch, volatile V032 *color, const nvtexref *t)
{
	if (t->uvtex) { if (nvd_old_loops) nv_texels_uv(subch, color, t); else stream_uv((void *)subch, (volatile unsigned *)color, t, 0); return; }
	if (t->map) { nv_texels_map(subch, color, t); return; }
	if (t->ix) { nv_texels_lit(subch, color, t); return; }
	{
	int avail = 0, y;
	int rowdw = t->w >> 1;
	for (y = 0; y < t->h; y++) {
		const U032 *p = (const U032 *)(t->p + y * t->pitch);
		int n = rowdw;
		while (n > 0) {
			int k, i;
			FREE_WAIT();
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

/* round to nearest: one FISTP (VC6's (int) and floor() each reload the FPU control word, ~50-100
   cycles a time on the P5; 18 of them per patch) */
#if defined(_MSC_VER) && defined(_M_IX86)
static __inline int rnd(float x)
{
	int i;
	__asm {
		fld x
		fistp i
	}
	return i;
}
#else
static int rnd(float x) { return (int)floor(x + 0.5f); }
#endif
static U032 pt12d4(float x, float y)
{
	int ix = rnd(x * 16.0f), iy = rnd(y * 16.0f);
	return ((U032)(iy & 0xFFFF) << 16) | (U032)(ix & 0xFFFF);
}
static U032 pt16(float x, float y)
{
	int ix = rnd(x), iy = rnd(y);
	if (ix < -16000) ix = -16000; if (ix > 16000) ix = 16000;
	if (iy < -16000) iy = -16000; if (iy > 16000) iy = 16000;
	return ((U032)(iy & 0xFFFF) << 16) | (U032)(ix & 0xFFFF);
}

/* -nvobjcache: a patch skips selecting its object when the subchannel already has it (NVLIB selects on
   every draw; PROGGUID: ~0.4 us a select from the chip's cache, a ~4 us driver interrupt otherwise).
   Every other select here, and each flip (NVLIB's own selects), forget the last one. */
static void hw_patch(const nvtexref *t, const float (*p)[2], int npts, int alpha)
{
	volatile NvSubchannel *subch = &nvio.channel->subchannel[0];
	int i, in12d4 = 1;
	nvd_texdw += (unsigned long)(t->w >> 1) * t->h;
	if (nvd_expand_time) {	/* the CPU side alone: the same loops into RAM */
		double c0 = nvd_rdtsc(), d;
		g_dry = 1; nv_texels(subch, drybuf, t); g_dry = 0;
		d = nvd_rdtsc() - c0;
		nvd_expand_cyc += d; Nvd.submit_cyc -= d;
	}
	for (i = 0; i < npts; i++)
		if (p[i][0] < -2040.0f || p[i][0] > 2040.0f || p[i][1] < -2040.0f || p[i][1] > 2040.0f) in12d4 = 0;	/* S12.4 range */
	wait_switch();
	if (npts == 9) {
		nv_wait(subch, 11 * 4);
		{ unsigned long o = (alpha ? o_qtma : o_qtm)[cur_buf()]; if (!nvd_obj_cache || o != nvd_last_obj) { subch->control.object = o; nvd_last_obj = o; } else nvd_obj_skipped++; }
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
		{ unsigned long o = (alpha ? o_btma : o_btm)[cur_buf()]; if (!nvd_obj_cache || o != nvd_last_obj) { subch->control.object = o; nvd_last_obj = o; } else nvd_obj_skipped++; }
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
	subch->control.object = OBJ_IBLACK0; nvd_last_obj = 0;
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
	{
		int b;
		for (b = 0; b < 2; b++) {
			o_btm[b] = OBJ_BTM(b); o_btma[b] = OBJ_BTM(2 + b); o_qtm[b] = OBJ_QTM(b); o_qtma[b] = OBJ_QTM(2 + b);
			o_rect[b] = NVNAME(NV_RENDER_SOLID_RECTANGLE, 2 + b); o_tri[b] = NVNAME(NV_RENDER_SOLID_TRIANGLE, b);
		}
	}
	hw_clip_set(0, 0, scr_w, scr_h);
	if (triple_want && !single) {
		if (triple_init(hwnd)) qp_log("nvdev: triple buffering on (ITV 2 on switch input 2)\n");
		else qp_log("nvdev: triple buffering unavailable, double-buffered\n");
	}
	return 1;
}

/* Teardown in reverse init order with a timer fence before each (NvioDestroyObject writes to the
   FIFO with no free check; quadbuild: DestroyDBPipe alone left Wub hard-locking the next NVLIB app). */
static void hw_shutdown(void)
{
	if (!up) return;
	if (nbuf == 3) triple_restore();
	triple_teardown();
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
#ifndef QP_NV1
void nvd_set_triple(int on) { (void)on; }
int nvd_buffers(void) { return 2; }
#endif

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
		if (nbuf == 3) hw_rect3(x0, y0, x1, y1, rgb555);
		else { wait_switch(); NVLIB_DrawRectangle((U032)rgb555, &r); }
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
		if (nbuf == 3) {
			int tx[3], ty[3];
			for (i = 0; i < 3; i++) { tx[i] = q[i].x; ty[i] = q[i].y; }
			hw_tri3(tx, ty, rgb555);
		} else { wait_switch(); NVLIB_DrawTriangle((U032)rgb555, q); }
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
		if (t->ix || t->uvtex) {
			e = *t; expand_lit(t, litbuf);
			if (nvd_loop_test && t->uvtex) {	/* -nvlooptest: the new loop must give the old loop's texels */
				int i, n = t->w * t->h;
				stream_uv(NULL, (volatile unsigned *)litbuf2, t, 1);
				for (i = 0; i < n; i++) if (litbuf[i] != litbuf2[i]) { nvd_loop_mismatch++; break; }
			}
			e.p = litbuf; e.pitch = t->w; e.ix = NULL; e.map = NULL; e.uvtex = NULL; t = &e;
		}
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
	if (use_hw) return nbuf == 2 && BufferSwitched.status == NV_STATUS_IN_PROGRESS;
#endif
	return sim_flip_pending;
}

/* flip timing (latency, qpnv.c): flips are numbered as issued; the moment each is seen complete (on
   screen from that vblank) is stamped in CPU cycles. Polled on every draw call, at the frame marks and
   when a wait for the switch ends, so the stamp is within one draw call of the real switch. The
   simulator shows a flip at once. Triple buffering: not tracked (stamped at the first poll). */
long nvd_flip_seq, nvd_flip_done_seq;
double nvd_flip_done_at[16];
static int flip_on_screen_pending(void)
{
#ifdef QP_NV1
	if (use_hw) return nbuf == 2 && BufferSwitched.status == NV_STATUS_IN_PROGRESS;
#endif
	return 0;
}
void nvd_poll_flip(void)
{
	if (nvd_flip_done_seq < nvd_flip_seq && !flip_on_screen_pending()) {
		nvd_flip_done_seq = nvd_flip_seq;
		nvd_flip_done_at[nvd_flip_done_seq & 15] = nvd_rdtsc();
	}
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
	nvd_poll_flip();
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
	nvd_poll_flip();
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
	nvd_poll_flip();
	Nvd.tris++;
	bbox_fill(p, 3);
	if ((c = queue_slot()) != NULL) { c->op = Q_TRI; memcpy(c->pts, p, 3 * 2 * sizeof(float)); c->rgb = rgb555; return; }
	draw_tri(p, rgb555);
}

void nvd_patch(const nvtexref *t, const float (*pts)[2], int npts, int alpha)
{
	qcmd *c;
	int k;
	nvd_poll_flip();
	if (t->w < 4 || t->w > 256 || (t->w & (t->w - 1)) || t->h < 4 || t->h > 256 || (t->h & (t->h - 1))) {
		/* the NV1's texture patches take power-of-two sizes only (4..256): refused here in both builds,
		   so the simulator fails as the card would (the title card's 24x24 patches drew garbage on Wub) */
		static int said;
		if (!said++) qp_log("nvdev: patch texture %dx%d refused (sizes must be powers of two, 4..256)\n", t->w, t->h);
		Nvd.oor++;
		return;
	}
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
	nvd_poll_flip();
#ifdef QP_NV1
	if (use_hw) {
		if (nbuf == 3) { triple_flip(); nvd_flip_seq++; return; }
		wait_switch();
		nvd_last_obj = 0;
		NVLIB_FlipDBPipe(FALSE);	/* don't spin here: the next frame's CPU work runs while the flip is pending */
		nvd_flip_seq++;
		return;
	}
#endif
	nvd_flip_seq++;
	nvd_poll_flip();	/* the simulator: on screen at once */
}
