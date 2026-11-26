/* QuadPyro native renderer: textures in RAM. See ntex.h. */
#include <stdlib.h>
#include <string.h>
#include "ntex.h"

u16 Fade555[32][256];
u16 Raw555[256];
double Ntex_bytes;

static u16 rgb555(unsigned rgb)	/* 0x00RRGGBB */
{
	return (u16)((((rgb >> 19) & 31) << 10) | (((rgb >> 11) & 31) << 5) | ((rgb >> 3) & 31));
}

void ntex_init_palette(void)
{
	int r, c;
	for (c = 0; c < 256; c++) Raw555[c] = rgb555(qp_rgb[c]);
	for (r = 0; r < 32; r++)
		for (c = 0; c < 256; c++) Fade555[r][c] = rgb555(qp_rgb[qp_fade[r * 256 + c]]);
}

int ilog2(int n) { int l = 0; while ((1 << l) < n) l++; return l; }

int pow2_at_least(double n, int lo, int hi)
{
	int p = lo;
	while (p < hi && p < n - 1e-6) p <<= 1;
	return p;
}

ntex *ntex_new(int w, int h, int alpha)
{
	ntex *t = (ntex *)qp_alloc(sizeof(ntex));
	memset(t, 0, sizeof(*t));
	t->w = w; t->h = h; t->lw = ilog2(w); t->lh = ilog2(h); t->alpha = alpha;
	t->rip[0][0] = (u16 *)qp_alloc((size_t)w * h * sizeof(u16));
	Ntex_bytes += (double)w * h * 2;
	return t;
}

ntex *ntex_new_lazy(int w, int h, int alpha)
{
	ntex *t = (ntex *)qp_alloc(sizeof(ntex));
	memset(t, 0, sizeof(*t));
	t->w = w; t->h = h; t->lw = ilog2(w); t->lh = ilog2(h); t->alpha = alpha;
	return t;
}

void ntex_free(ntex *t)
{
	int i, j;
	if (!t) return;
	for (i = 0; i < NTEX_MAXL; i++)
		for (j = 0; j < NTEX_MAXL; j++)
			if (t->rip[i][j]) { Ntex_bytes -= (double)(t->w >> i) * (t->h >> j) * 2; free(t->rip[i][j]); }
	free(t);
}

/* box filter of 2^i x 2^j base texels; cutouts: opaque if at least half the texels are */
void ntex_dirty(ntex *t)
{
	int i, j;
	for (i = 0; i < 9; i++)
		for (j = 0; j < 9; j++)
			if ((i || j) && t->rip[i][j]) { Ntex_bytes -= (double)(t->w >> i) * (t->h >> j) * 2; free(t->rip[i][j]); t->rip[i][j] = NULL; }
}

const u16 *ntex_level(ntex *t, int i, int j)
{
	int w, h, x, y, bx = 1 << i, by = 1 << j;
	u16 *d;
	const u16 *s = t->rip[0][0];
	if (i < 0) i = 0;
	if (j < 0) j = 0;
	if (i > t->lw - 2 && t->lw >= 2) i = t->lw - 2;
	if (j > t->lh - 2 && t->lh >= 2) j = t->lh - 2;
	if (t->level) return t->level(t->user, i, j);
	if (t->rip[i][j]) return t->rip[i][j];
	bx = 1 << i; by = 1 << j;
	w = t->w >> i; h = t->h >> j;
	d = (u16 *)qp_alloc((size_t)w * h * sizeof(u16));
	Ntex_bytes += (double)w * h * 2;
	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++) {
			int r = 0, g = 0, b = 0, n = 0, a = 0, xx, yy;
			for (yy = 0; yy < by; yy++)
				for (xx = 0; xx < bx; xx++) {
					u16 c = s[(y * by + yy) * t->w + x * bx + xx];
					if (t->alpha && !(c & 0x8000)) continue;
					r += (c >> 10) & 31; g += (c >> 5) & 31; b += c & 31; n++;
				}
			a = n * 2 >= bx * by;
			if (!n) { d[y * w + x] = 0; continue; }
			d[y * w + x] = (u16)(((r / n) << 10) | ((g / n) << 5) | (b / n) | (t->alpha && a ? 0x8000 : 0));
			if (t->alpha && !a) d[y * w + x] &= 0x7fff;
		}
	t->rip[i][j] = d;
	return d;
}

/* ---- whole bitmaps ---- */
typedef struct { const ubyte *key; ntex *t; } bmcache;
static bmcache bmc[512];
int Ntex_bm_made;	/* bitmaps converted (a count that grows during a sequence = the cache is thrashing) */

ntex *ntex_of_bitmap(const qbitmap *bm)
{
	unsigned slot;
	int w, h, x, y, alpha;
	ntex *t;
	if (!bm || !bm->data) return NULL;
	{	/* 8-way probe: two bitmaps hashing alike must not evict each other every frame */
		unsigned home = (unsigned)(((size_t)bm->data >> 4) * 2654435761u) >> 23, k;
		slot = home;
		for (k = 0; k < 8; k++) {
			unsigned s2 = (home + k) & 511;
			if (bmc[s2].key == bm->data) return bmc[s2].t;
			if (!bmc[s2].key && slot == home && bmc[home].key) slot = s2;	/* first free slot */
		}
		if (!bmc[home].key) slot = home;
	}
	Ntex_bm_made++;
	alpha = (bm->flags & (BM_FLAG_TRANSPARENT | BM_FLAG_SUPER_TRANSPARENT)) != 0;
	if (!alpha) {	/* sprites are drawn masked even without the flag (gr_bitmapm): look for 255 */
		for (x = 0; x < bm->w * bm->h; x++) if (bm->data[x] == 255) { alpha = 1; break; }
	}
	w = pow2_at_least(bm->w, 4, 256); h = pow2_at_least(bm->h, 4, 256);
	t = ntex_new(w, h, alpha);
	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++) {
			int c = bm->data[(y * bm->h / h) * bm->w + x * bm->w / w];
			t->rip[0][0][y * w + x] = (alpha && c == 255) ? 0 : (u16)(Raw555[c] | (alpha ? 0x8000 : 0));
		}
	if (bmc[slot].t) ntex_free(bmc[slot].t);
	bmc[slot].key = bm->data; bmc[slot].t = t;
	return t;
}
