/* qptmap.c: the TEXMAP drawers Parallax's 3D lib calls (through DRAW.ASM's drawer pointers and the
   wcx_ thunks) and OBJECT.C names directly. This is where the NV1 renderer plugs in; until the
   bridge is written they draw nothing, which leaves every gameplay-visible result unchanged
   (RENDER.C's traversal, clip codes and Ordered_rendered_object_list come from Parallax's code).
   Meanwhile they count calls and report every two seconds on stderr (headless progress check). */
#include <stdio.h>
#include "qpcompat.h"
#include "gr.h"
#include "3d.h"

fix timer_get_fixed_seconds(void);
void qp_nv_tmap(grs_bitmap *bm, int n, g3s_point **v);
void qp_nv_flat(grs_bitmap *bm, int n, g3s_point **v);
void qp_nv_upoly(int n, int *vert);
static long n_tmap, n_flat, n_poly, n_verts;
long qp_total_tmap, qp_total_flat, qp_total_poly;	/* whole run: timedemo report */
static fix next_report;

static void report(void)
{
	fix t = timer_get_fixed_seconds();
	if (t < next_report) return;
	if (next_report)
		fprintf(stderr, "qptmap t=%ld.%02ld tmap=%ld flat=%ld upoly=%ld verts=%ld\n",
			t >> 16, ((t & 0xffff) * 100) >> 16, n_tmap, n_flat, n_poly, n_verts);
	n_tmap = n_flat = n_poly = n_verts = 0;
	next_report = t + 2 * 65536;
}

void draw_tmap(grs_bitmap *bp, int nverts, g3s_point **vertbuf) { (void)bp; (void)vertbuf; n_tmap++; qp_total_tmap++; n_verts += nverts; report(); qp_nv_tmap(bp, nverts, vertbuf); }
void draw_tmap_flat(grs_bitmap *bp, int nverts, g3s_point **vertbuf) { (void)bp; (void)vertbuf; n_flat++; qp_total_flat++; n_verts += nverts; report(); qp_nv_flat(bp, nverts, vertbuf); }
void gr_upoly_tmap(int nverts, int *vert) { (void)vert; n_poly++; qp_total_poly++; n_verts += nverts; report(); qp_nv_upoly(nverts, vert); }
