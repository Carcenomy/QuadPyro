/* QuadPyro: our title card, between Parallax's logo and the Descent title (INFERNO.C, patched).

   A sphere drawn by the NV1 itself as 54 curved 9-point patches (a cube's faces, each in nine, pushed
   onto the sphere: the card's native primitive), lit per texel on the CPU (ambient, diffuse and a
   highlight, through tables; ~25 visible patches of 32x32), turning, with "NV1 ENHANCED" in Descent's title font under
   it. About 7 seconds; any key skips it. Not shown for timedemos (their timing) or the model viewer.
   An original design: no NVIDIA artwork. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "gr.h"
#include "key.h"
#include "gamefont.h"
#include "palette.h"
#include "args.h"
#include "../nvdev.h"

void qp_nv_frame(void);
void qp_clear_3d_canvas(void);
void qp_face_canvas_clip(void);
void qp_face_clip_none(void);
int qp_nv_is_up(void);
char *qp_timedemo_name(void);	/* qptdemo.c */

#define TS 32	/* texels a patch side: a power of two (the NV1 takes no other size) */
#define SUB 3	/* patches along a cube face edge */
static u16 Tex[TS * TS];

typedef struct { double x, y, z; } tv;
static tv vnorm(tv a) { double m = sqrt(a.x * a.x + a.y * a.y + a.z * a.z); a.x /= m; a.y /= m; a.z /= m; return a; }
/* the six cube faces: centre, and the two axes across it */
static const double Fc[6][3][3] = {
	{ { 1, 0, 0 }, { 0, 0, -1 }, { 0, -1, 0 } }, { { -1, 0, 0 }, { 0, 0, 1 }, { 0, -1, 0 } },
	{ { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } }, { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, -1 } },
	{ { 0, 0, 1 }, { 1, 0, 0 }, { 0, -1, 0 } }, { { 0, 0, -1 }, { -1, 0, 0 }, { 0, -1, 0 } },
};
static double R[3][3];	/* model -> view rotation */
static tv sphere_pt(int f, double a, double b)	/* (a, b) in [-1, 1]^2 on face f, on the unit sphere, view space */
{
	tv p, q;
	p.x = Fc[f][0][0] + a * Fc[f][1][0] + b * Fc[f][2][0];
	p.y = Fc[f][0][1] + a * Fc[f][1][1] + b * Fc[f][2][1];
	p.z = Fc[f][0][2] + a * Fc[f][1][2] + b * Fc[f][2][2];
	p = vnorm(p);
	q.x = R[0][0] * p.x + R[0][1] * p.y + R[0][2] * p.z;
	q.y = R[1][0] * p.x + R[1][1] * p.y + R[1][2] * p.z;
	q.z = R[2][0] * p.x + R[2][1] * p.y + R[2][2] * p.z;
	return q;
}

#define DIST 3.2	/* sphere centre's distance from the eye (radius 1) */
static double cx, cy, foc;
static void proj(tv n, float *o) { double z = n.z + DIST; o[0] = (float)(cx + foc * n.x / z); o[1] = (float)(cy - foc * n.y / z); }

/* Lighting, cheap enough for the P200: each patch's texel normals are baked once (model space, signed
   bytes, with a bit for the grid lines); each frame the light and half vectors are turned into model
   space (the rotation's transpose) and a table maps (diffuse, highlight) to the faded 15-bit colour, so
   a texel costs two small dot products and a lookup (was ~25k pow/sqrt calls a frame: 7.6 fps on Wub). */
typedef struct { signed char x, y, z, line; } bnorm;
static bnorm *Nrm;	/* [6 * SUB * SUB][TS * TS] */
#define DQ 64	/* diffuse steps */
#define HQ 64	/* half-vector steps (h in 0.75..1; below that, no highlight) */
static u16 Col[2][DQ][HQ];
static double Rid[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
static int bake(void)
{
	int f, i, j, x, y;
	double save[3][3];
	if (Nrm) return 1;
	if ((Nrm = (bnorm *)malloc(sizeof(bnorm) * 6 * SUB * SUB * TS * TS)) == NULL) return 0;
	memcpy(save, R, sizeof(R)); memcpy(R, Rid, sizeof(R));	/* sphere_pt in model space */
	for (f = 0; f < 6; f++)
		for (j = 0; j < SUB; j++)
			for (i = 0; i < SUB; i++) {
				double w = 2.0 / SUB, a0 = -1.0 + i * w, b0 = -1.0 + j * w;
				bnorm *o = Nrm + ((f * SUB + j) * SUB + i) * TS * TS;
				for (y = 0; y < TS; y++)
					for (x = 0; x < TS; x++) {
						double a = a0 + w * (x + 0.5) / TS, b = b0 + w * (y + 0.5) / TS, ga, gb;
						tv n = sphere_pt(f, a, b);
						ga = fabs(a * 4.0 - floor(a * 4.0 + 0.5)); gb = fabs(b * 4.0 - floor(b * 4.0 + 0.5));
						o->x = (signed char)floor(n.x * 127 + 0.5); o->y = (signed char)floor(n.y * 127 + 0.5); o->z = (signed char)floor(n.z * 127 + 0.5);
						o->line = ga < 0.10 || gb < 0.10;
						o++;
					}
			}
	memcpy(R, save, sizeof(R));
	return 1;
}
static void colours(double k)	/* the table for fade k: rebuilt only while fading (64 pow calls once) */
{
	static double S[HQ], last_k = -1;
	int l, d, h;
	if (k == last_k) return;
	if (last_k < 0) for (h = 1; h < HQ; h++) S[h] = pow(0.75 + 0.25 * h / (HQ - 1), 28.0);
	last_k = k;
	for (l = 0; l < 2; l++)
		for (d = 0; d < DQ; d++)
			for (h = 0; h < HQ; h++) {
				double dd = (double)d / (DQ - 1), s = S[h], c[3];
				int q;
				c[0] = l ? 0.30 : 0.04; c[1] = l ? 0.95 : 0.36; c[2] = l ? 0.75 : 0.34;
				for (q = 0; q < 3; q++) { c[q] = (c[q] * (0.18 + 0.82 * dd) + 0.7 * s) * k; if (c[q] > 1) c[q] = 1; }
				Col[l][d][h] = (u16)(((int)(c[0] * 31 + 0.5) << 10) | ((int)(c[1] * 31 + 0.5) << 5) | (int)(c[2] * 31 + 0.5));
			}
}
static int Lm[3], Hm[3];	/* light and half vectors in model space, x 256 (dot with x127 normals: >> 15 gives 0..1 x 1) */
static void lights(void)
{
	static const double L[3] = { -0.45, 0.55, -0.70 };	/* towards the light (view space; -z is the eye) */
	double H[3], m, l[3], h[3];
	int q;
	m = sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]); for (q = 0; q < 3; q++) l[q] = L[q] / m;
	H[0] = l[0]; H[1] = l[1]; H[2] = l[2] - 1.0;
	m = sqrt(H[0] * H[0] + H[1] * H[1] + H[2] * H[2]); for (q = 0; q < 3; q++) h[q] = H[q] / m;
	for (q = 0; q < 3; q++) {	/* model = R^T view */
		Lm[q] = (int)floor((R[0][q] * l[0] + R[1][q] * l[1] + R[2][q] * l[2]) * 256 + 0.5);
		Hm[q] = (int)floor((R[0][q] * h[0] + R[1][q] * h[1] + R[2][q] * h[2]) * 256 + 0.5);
	}
}
static void shade(int pidx)
{
	const bnorm *n = Nrm + pidx * TS * TS;
	u16 *o = Tex;
	int t;
	for (t = 0; t < TS * TS; t++, n++) {
		int d = n->x * Lm[0] + n->y * Lm[1] + n->z * Lm[2];	/* x 127 x 256 */
		int h = n->x * Hm[0] + n->y * Hm[1] + n->z * Hm[2];
		d = d <= 0 ? 0 : d * (DQ - 1) / (127 * 256);
		if (d > DQ - 1) d = DQ - 1;
		h -= 24384;	/* 0.75 x 127 x 256 */
		h = h <= 0 ? 0 : h * (HQ - 1) / 8128 + 1;	/* the rest, 0.25 x 127 x 256, to 1..HQ */
		if (h > HQ - 1) h = HQ - 1;
		*o++ = Col[n->line][d][h];
	}
}

void qp_title_nv1(void)
{
	DWORD t0;
	double T = 7.0, F = 0.9;	/* seconds on screen; fade in and out */
	int f, frames = 0;
	if (qp_timedemo_name() || FindArg("-qpview") || FindArg("-qpnotitle") || !qp_nv_is_up() || !bake()) return;
	gr_set_current_canvas(NULL);
	gr_palette_load(gr_palette);
	cx = nvd_width() * 0.5; cy = nvd_height() * 0.42;
	foc = nvd_height() * 0.27 * sqrt(DIST * DIST - 1.0);
	key_flush();
	t0 = GetTickCount();
	for (;;) {
		double t = (GetTickCount() - t0) / 1000.0, k, yaw = 0.55 * t + 0.4, tilt = 0.35, cyw, syw, ct = cos(tilt), st = sin(tilt);
		struct { int f, idx; double a0, a1, b0, b1, z; } pc[6 * SUB * SUB];
		int np = 0, i, j;
		if (t >= T || key_inkey()) break;
		k = t < F ? t / F : t > T - F ? (T - t) / F : 1.0;
		cyw = cos(yaw); syw = sin(yaw);
		/* yaw about y, then tilt about x */
		R[0][0] = cyw; R[0][1] = 0; R[0][2] = syw;
		R[1][0] = st * syw; R[1][1] = ct; R[1][2] = -st * cyw;
		R[2][0] = -ct * syw; R[2][1] = st; R[2][2] = ct * cyw;
		gr_set_current_canvas(NULL);
		qp_clear_3d_canvas();
		qp_face_canvas_clip();	/* the whole screen is the 3D window: the text tiles go every frame */
		for (f = 0; f < 6; f++)
			for (j = 0; j < SUB; j++)
				for (i = 0; i < SUB; i++) {
					double w = 2.0 / SUB, a0 = -1.0 + i * w, b0 = -1.0 + j * w;
					tv c = sphere_pt(f, a0 + w * 0.5, b0 + w * 0.5), e[4];
					int vis, q;
					e[0] = sphere_pt(f, a0, b0); e[1] = sphere_pt(f, a0 + w, b0); e[2] = sphere_pt(f, a0, b0 + w); e[3] = sphere_pt(f, a0 + w, b0 + w);
					/* facing the eye (eye at z = -DIST; the normal is the point): at the centre or any corner */
					vis = c.x * c.x + c.y * c.y + c.z * (c.z + DIST) < 0;
					for (q = 0; q < 4 && !vis; q++) vis = e[q].x * e[q].x + e[q].y * e[q].y + e[q].z * (e[q].z + DIST) < 0;
					if (!vis) continue;
					pc[np].f = f; pc[np].idx = (f * SUB + j) * SUB + i; pc[np].a0 = a0; pc[np].a1 = a0 + w; pc[np].b0 = b0; pc[np].b1 = b0 + w; pc[np].z = c.z; np++;
				}
		for (i = 0; i < np; i++)	/* far first */
			for (j = i + 1; j < np; j++)
				if (pc[j].z > pc[i].z) { char tmp[sizeof(pc[0])]; memcpy(tmp, &pc[i], sizeof(tmp)); memcpy(&pc[i], &pc[j], sizeof(tmp)); memcpy(&pc[j], tmp, sizeof(tmp)); }
		qp_face_clip_none();
		colours(k);
		lights();
		for (i = 0; i < np; i++) {
			nvtexref r;
			float p[9][2];
			int col, row;
			shade(pc[i].idx);
			for (col = 0; col < 3; col++)	/* grid index col * 3 + row: col along texture x (a), row along y (b) */
				for (row = 0; row < 3; row++)
					proj(sphere_pt(pc[i].f, pc[i].a0 + (pc[i].a1 - pc[i].a0) * col * 0.5, pc[i].b0 + (pc[i].b1 - pc[i].b0) * row * 0.5), p[col * 3 + row]);
			memset(&r, 0, sizeof(r));
			r.p = Tex; r.pitch = TS; r.w = TS; r.h = TS; r.copy = 1;
			nvd_patch(&r, (const float (*)[2])p, 9, 0);
		}
		if (k > 0.35) {
			gr_set_curfont(Gamefonts[GFONT_BIG_1]);
			gr_printf(0x8000, 150, "NV1 ENHANCED");
			gr_set_curfont(Gamefonts[GFONT_SMALL]);
			gr_set_fontcolor(BM_XRGB(20, 28, 26), -1);
			gr_printf(0x8000, 176, "NVIDIA Quadratic Rendering Enabled");
		}
		qp_nv_frame();
		frames++;
	}
	/* both NV1 buffers back to black for Parallax's next title */
	for (f = 0; f < 2; f++) {
		gr_set_current_canvas(NULL);
		gr_clear_canvas(BM_XRGB(0, 0, 0));
		qp_nv_frame();
	}
	key_flush();
}
