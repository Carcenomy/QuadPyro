/* QuadPyro: our title card, between Parallax's logo and the Descent title (INFERNO.C, patched).

   A sphere drawn by the NV1 itself as 54 curved 9-point patches (a cube's faces, each in nine, pushed
   onto the sphere: the card's native primitive), shaded per texel on the CPU (ambient, diffuse and a
   highlight; ~25 visible patches of 24x24), turning, with "NV1 ENHANCED" in Descent's title font under
   it. About 4 seconds; any key skips it. Not shown for timedemos (their timing) or the model viewer.
   An original design: no NVIDIA artwork. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <string.h>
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

#define TS 24	/* texels a patch side */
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

/* the texel colours of the patch over [a0,a1] x [b0,b1] of face f: a grid every eighth of a face edge
   over a deep teal, lit from the upper left, times the fade k */
static void shade(int f, double a0, double a1, double b0, double b1, double k)
{
	static const double L[3] = { -0.45, 0.55, -0.70 };	/* towards the light (view space; -z is the eye) */
	int i, j;
	for (j = 0; j < TS; j++)
		for (i = 0; i < TS; i++) {
			double a = a0 + (a1 - a0) * (i + 0.5) / TS, b = b0 + (b1 - b0) * (j + 0.5) / TS;
			tv n = sphere_pt(f, a, b);
			double d = n.x * L[0] + n.y * L[1] + n.z * L[2], s, r, g, bl, ga, gb;
			double hx = L[0], hy = L[1], hz = L[2] - 1.0, hm = sqrt(hx * hx + hy * hy + hz * hz), h;	/* half vector (eye at -z) */
			int line;
			if (d < 0) d = 0;
			h = (n.x * hx + n.y * hy + n.z * hz) / hm;
			s = h > 0 ? pow(h, 28.0) : 0;
			ga = fabs(a * 4.0 - floor(a * 4.0 + 0.5)); gb = fabs(b * 4.0 - floor(b * 4.0 + 0.5));
			line = ga < 0.10 || gb < 0.10;
			r = line ? 0.30 : 0.04; g = line ? 0.95 : 0.36; bl = line ? 0.75 : 0.34;
			r = (r * (0.18 + 0.82 * d) + 0.7 * s) * k; g = (g * (0.18 + 0.82 * d) + 0.7 * s) * k; bl = (bl * (0.18 + 0.82 * d) + 0.7 * s) * k;
			if (r > 1) r = 1;
			if (g > 1) g = 1;
			if (bl > 1) bl = 1;
			Tex[j * TS + i] = (u16)(((int)(r * 31 + 0.5) << 10) | ((int)(g * 31 + 0.5) << 5) | (int)(bl * 31 + 0.5));
		}
}

void qp_title_nv1(void)
{
	DWORD t0;
	double T = 4.0;
	int f, frames = 0;
	if (qp_timedemo_name() || FindArg("-qpview") || FindArg("-qpnotitle") || !qp_nv_is_up()) return;
	gr_set_current_canvas(NULL);
	gr_palette_load(gr_palette);
	cx = nvd_width() * 0.5; cy = nvd_height() * 0.42;
	foc = nvd_height() * 0.27 * sqrt(DIST * DIST - 1.0);
	key_flush();
	t0 = GetTickCount();
	for (;;) {
		double t = (GetTickCount() - t0) / 1000.0, k, yaw = 0.55 * t + 0.4, tilt = 0.35, cyw, syw, ct = cos(tilt), st = sin(tilt);
		struct { int f; double a0, a1, b0, b1, z; } pc[6 * SUB * SUB];
		int np = 0, i, j;
		if (t >= T || key_inkey()) break;
		k = t < 0.6 ? t / 0.6 : t > T - 0.6 ? (T - t) / 0.6 : 1.0;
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
					pc[np].f = f; pc[np].a0 = a0; pc[np].a1 = a0 + w; pc[np].b0 = b0; pc[np].b1 = b0 + w; pc[np].z = c.z; np++;
				}
		for (i = 0; i < np; i++)	/* far first */
			for (j = i + 1; j < np; j++)
				if (pc[j].z > pc[i].z) { char tmp[sizeof(pc[0])]; memcpy(tmp, &pc[i], sizeof(tmp)); memcpy(&pc[i], &pc[j], sizeof(tmp)); memcpy(&pc[j], tmp, sizeof(tmp)); }
		qp_face_clip_none();
		for (i = 0; i < np; i++) {
			nvtexref r;
			float p[9][2];
			int col, row;
			shade(pc[i].f, pc[i].a0, pc[i].a1, pc[i].b0, pc[i].b1, k);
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
			gr_printf(0x8000, 176, "curved surfaces by the NVIDIA NV1");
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
