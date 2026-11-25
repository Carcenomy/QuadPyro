/* QuadPyro: software stand-in renderer. See sw.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sw.h"

#define MAXV 32

void sw_init(sw_view *vw, int w, int h)
{
	memset(vw, 0, sizeof(*vw));
	vw->w = w; vw->h = h;
	vw->pix = (unsigned *)qp_alloc(w * h * sizeof(unsigned));
	vw->near_z = 0.25;
	vw->orient.rvec = v3(1, 0, 0); vw->orient.uvec = v3(0, 1, 0); vw->orient.fvec = v3(0, 0, 1);
	sw_set_window(vw, 0, 0, w, h);
}

void sw_set_window(sw_view *vw, int x, int y, int w, int h)
{
	vw->vx = x; vw->vy = y; vw->vw = w; vw->vh = h;
}

/* 3D/SETUP.ASM g3_start_frame: screen aspect sc_aspect = (sc_w * 3) / (sc_h * 4) (2D/GR.C), then
   s = sc_aspect * canvas_h / canvas_w; Window_scale = (s, 1) if s <= 1 else (1, 1/s); a point
   projects to canvas centre + x * Window_scale.x * (canvas_w / 2) / z. For a full 4:3 frame that is
   90 degrees vertically and ~106 across. */
void sw_set_camera(sw_view *vw, vec3 pos, const mat3 *orient, double zoom)
{
	double sc_aspect = (vw->w * 3.0) / (vw->h * 4.0), s = sc_aspect * vw->vh / vw->vw, wx = 1, wy = 1;
	if (s <= 1.0) wx = s; else wy = 1.0 / s;
	vw->pos = pos; vw->orient = *orient;
	vw->cx = vw->vx + vw->vw * 0.5; vw->cy = vw->vy + vw->vh * 0.5;
	vw->sx = vw->vw * 0.5 * wx * zoom;
	vw->sy = vw->vh * 0.5 * wy * zoom;
	vw->polys = vw->polys_drawn = vw->pixels = 0;
	vw->tpolys = vw->tverts = vw->tvaried = 0; vw->tex_needed = 0;
}

void sw_clear(sw_view *vw, unsigned rgb)
{
	int i, n = vw->w * vw->h;
	for (i = 0; i < n; i++) vw->pix[i] = rgb;
}

vec3 sw_to_view(const sw_view *vw, vec3 p) { return vrotate(vsub(p, vw->pos), &vw->orient); }

/* screen-space vertex: x, y, then 1/z, u/z, v/z, l */
typedef struct { double x, y, iz, uz, vz, l; } svert;

static int clip_near(const sw_vert *in, int n, sw_vert *out, double nz)
{
	int i, m = 0;
	for (i = 0; i < n; i++) {
		const sw_vert *a = &in[i], *b = &in[(i + 1) % n];
		int ain = a->p.z >= nz, bin = b->p.z >= nz;
		if (ain) out[m++] = *a;
		if (ain != bin && m < MAXV) {
			double t = (nz - a->p.z) / (b->p.z - a->p.z);
			sw_vert *o = &out[m++];
			o->p = vadd(a->p, vscale(vsub(b->p, a->p), t));
			o->u = a->u + (b->u - a->u) * t;
			o->v = a->v + (b->v - a->v) * t;
			o->l = a->l + (b->l - a->l) * t;
		}
		if (m >= MAXV - 1) break;
	}
	return m;
}

/* Convex polygon scan conversion. Pixel (x, y) is sampled at its centre (x + 0.5, y + 0.5). */
static void raster(sw_view *vw, const svert *s, int n, const qbitmap *bm, int lit, int colour)
{
	double miny = 1e30, maxy = -1e30;
	int i, y, y0, y1, tw = bm ? bm->w : 1, th = bm ? bm->h : 1;
	int transparent = bm && (bm->flags & BM_FLAG_TRANSPARENT);	/* TEXMAP: only colour 255 is skipped (254 is resolved by TEXMERGE) */
	for (i = 0; i < n; i++) { if (s[i].y < miny) miny = s[i].y; if (s[i].y > maxy) maxy = s[i].y; }
	y0 = (int)ceil(miny - 0.5); y1 = (int)ceil(maxy - 0.5) - 1;
	if (y0 < vw->vy) y0 = vw->vy;
	if (y1 > vw->vy + vw->vh - 1) y1 = vw->vy + vw->vh - 1;
	for (y = y0; y <= y1; y++) {
		double yc = y + 0.5;
		svert L, R;
		int have = 0, x, x0, x1;
		for (i = 0; i < n; i++) {
			const svert *a = &s[i], *b = &s[(i + 1) % n];
			double t;
			svert e;
			if ((a->y <= yc) == (b->y <= yc)) continue;
			t = (yc - a->y) / (b->y - a->y);
			e.x = a->x + (b->x - a->x) * t;
			e.iz = a->iz + (b->iz - a->iz) * t;
			e.uz = a->uz + (b->uz - a->uz) * t;
			e.vz = a->vz + (b->vz - a->vz) * t;
			e.l = a->l + (b->l - a->l) * t;
			if (!have) { L = R = e; have = 1; }
			else if (e.x < L.x) L = e;
			else if (e.x > R.x) R = e;
		}
		if (!have || R.x <= L.x) continue;
		x0 = (int)ceil(L.x - 0.5); x1 = (int)ceil(R.x - 0.5) - 1;
		if (x0 < vw->vx) x0 = vw->vx;
		if (x1 > vw->vx + vw->vw - 1) x1 = vw->vx + vw->vw - 1;
		{
			double dx = R.x - L.x;
			double diz = (R.iz - L.iz) / dx, duz = (R.uz - L.uz) / dx, dvz = (R.vz - L.vz) / dx, dl = (R.l - L.l) / dx;
			double off = x0 + 0.5 - L.x;
			double iz = L.iz + diz * off, uz = L.uz + duz * off, vz = L.vz + dvz * off, l = L.l + dl * off;
			unsigned *dst = vw->pix + y * vw->w;
			for (x = x0; x <= x1; x++, iz += diz, uz += duz, vz += dvz, l += dl) {
				int c;
				if (bm) {
					double z = 1.0 / iz;
					int tu = (int)floor(uz * z * tw), tv = (int)floor(vz * z * th), row;
					tu %= tw; if (tu < 0) tu += tw;
					tv %= th; if (tv < 0) tv += th;
					c = bm->data[tv * tw + tu];
					if (transparent && c == 255) continue;
					if (lit) {
						row = (int)(l * 32.0);	/* NUM_LIGHTING_LEVELS; fade row 31 ~ full, 0 black */
						if (row < 0) row = 0; else if (row > 31) row = 31;
						c = qp_fade[row * 256 + c];
					}
				} else
					c = colour;
				dst[x] = qp_rgb[c];
				vw->pixels++;
			}
		}
	}
}

static void draw_view(sw_view *vw, const sw_vert *v, int n, const qbitmap *bm, int lit, int colour)
{
	sw_vert c[MAXV];
	svert s[MAXV];
	int i, m;
	vw->polys++;
	if (n < 3 || n > MAXV - 2) return;
	m = clip_near(v, n, c, vw->near_z);
	if (m < 3) return;
	for (i = 0; i < m; i++) {
		double iz = 1.0 / c[i].p.z;
		s[i].x = vw->cx + c[i].p.x * vw->sx * iz;
		s[i].y = vw->cy - c[i].p.y * vw->sy * iz;
		s[i].iz = iz; s[i].uz = c[i].u * iz; s[i].vz = c[i].v * iz; s[i].l = c[i].l;
	}
	vw->polys_drawn++;
	if (bm && (bm->flags & BM_FLAG_NO_LIGHTING)) lit = 0;
	if (bm) {	/* NV1 workload counters */
		double x0 = 1e30, x1 = -1e30, y0 = 1e30, y1 = -1e30, lmin = 1e30, lmax = -1e30, area;
		for (i = 0; i < m; i++) {
			if (s[i].x < x0) x0 = s[i].x; if (s[i].x > x1) x1 = s[i].x;
			if (s[i].y < y0) y0 = s[i].y; if (s[i].y > y1) y1 = s[i].y;
			if (s[i].l < lmin) lmin = s[i].l; if (s[i].l > lmax) lmax = s[i].l;
		}
		if (x0 < vw->vx) x0 = vw->vx; if (x1 > vw->vx + vw->vw) x1 = vw->vx + vw->vw;
		if (y0 < vw->vy) y0 = vw->vy; if (y1 > vw->vy + vw->vh) y1 = vw->vy + vw->vh;
		area = (x1 > x0 && y1 > y0) ? (x1 - x0) * (y1 - y0) : 0;
		if (area > 0) {
			vw->tpolys++; vw->tverts += m;
			vw->tex_needed += area < bm->w * bm->h ? area : bm->w * bm->h;
			if (lit && (int)(lmax * 32) != (int)(lmin * 32)) vw->tvaried++;
		}
	}
	raster(vw, s, m, bm, lit, colour);
}

void sw_tmap_view(sw_view *vw, const sw_vert *v, int n, const qbitmap *bm, int lit)
{
	if (bm) draw_view(vw, v, n, bm, lit, 0);
}

void sw_tmap(sw_view *vw, const sw_vert *v, int n, const qbitmap *bm, int lit)
{
	sw_vert t[MAXV];
	int i;
	if (n > MAXV) return;
	for (i = 0; i < n; i++) { t[i] = v[i]; t[i].p = sw_to_view(vw, v[i].p); }
	sw_tmap_view(vw, t, n, bm, lit);
}

void sw_flat_view(sw_view *vw, const vec3 *p, int n, int colour)
{
	sw_vert t[MAXV];
	int i;
	if (n > MAXV) return;
	for (i = 0; i < n; i++) { t[i].p = p[i]; t[i].u = t[i].v = 0; t[i].l = 1; }
	draw_view(vw, t, n, NULL, 0, colour);
}

void sw_pixel_view(sw_view *vw, vec3 p, int colour)
{
	int x, y;
	if (p.z <= vw->near_z) return;
	x = (int)floor(vw->cx + p.x * vw->sx / p.z);
	y = (int)floor(vw->cy - p.y * vw->sy / p.z);
	if (x < vw->vx || y < vw->vy || x >= vw->vx + vw->vw || y >= vw->vy + vw->vh) return;
	vw->pix[y * vw->w + x] = qp_rgb[colour & 255];
}

/* g3_draw_bitmap (3D/ROD.ASM): a screen-aligned sprite of half-size w x h (3D units) at p,
   unlit and transparent */
void sw_blob_view(sw_view *vw, vec3 p, double w, double h, const qbitmap *bm)
{
	sw_vert v[4];
	int i;
	qbitmap t;
	if (!bm || p.z <= vw->near_z) return;
	t = *bm; t.flags |= BM_FLAG_TRANSPARENT; bm = &t;	/* blobs are always drawn masked (gr_bitmapm) */
	v[0].p = v3(p.x - w, p.y + h, p.z); v[0].u = 0; v[0].v = 0;
	v[1].p = v3(p.x + w, p.y + h, p.z); v[1].u = 1; v[1].v = 0;
	v[2].p = v3(p.x + w, p.y - h, p.z); v[2].u = 1; v[2].v = 1;
	v[3].p = v3(p.x - w, p.y - h, p.z); v[3].u = 0; v[3].v = 1;
	for (i = 0; i < 4; i++) v[i].l = 1;
	draw_view(vw, v, 4, bm, 0, 0);
}

/* gr_ubitmapm at 0,0 scaled to the frame: 255 is transparent */
void sw_bitmap_2d(sw_view *vw, const qbitmap *bm)
{
	int x, y;
	if (!bm) return;
	for (y = 0; y < vw->h; y++) {
		const ubyte *row = bm->data + (y * bm->h / vw->h) * bm->w;
		for (x = 0; x < vw->w; x++) {
			int c = row[x * bm->w / vw->w];
			if (c != 255) vw->pix[y * vw->w + x] = qp_rgb[c];
		}
	}
}

int sw_write_bmp(const sw_view *vw, const char *path)
{
	FILE *f = fopen(path, "wb");
	unsigned char hdr[54];
	int rowbytes = vw->w * 3, pad = (4 - rowbytes % 4) % 4, size = (rowbytes + pad) * vw->h, x, y;
	if (!f) return 0;
	memset(hdr, 0, sizeof(hdr));
	hdr[0] = 'B'; hdr[1] = 'M';
	*(int *)(hdr + 2) = 54 + size; *(int *)(hdr + 10) = 54; *(int *)(hdr + 14) = 40;
	*(int *)(hdr + 18) = vw->w; *(int *)(hdr + 22) = vw->h;
	*(short *)(hdr + 26) = 1; *(short *)(hdr + 28) = 24; *(int *)(hdr + 34) = size;
	fwrite(hdr, 1, 54, f);
	for (y = vw->h - 1; y >= 0; y--) {
		for (x = 0; x < vw->w; x++) {
			unsigned c = vw->pix[y * vw->w + x];
			unsigned char bgr[3];
			bgr[0] = (unsigned char)c; bgr[1] = (unsigned char)(c >> 8); bgr[2] = (unsigned char)(c >> 16);
			fwrite(bgr, 1, 3, f);
		}
		for (x = 0; x < pad; x++) fputc(0, f);
	}
	fclose(f);
	return 1;
}
