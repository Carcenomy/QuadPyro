/* QuadPyro: Parallax's polygon-model interpreter (3D/INTERP.ASM, g3_draw_polygon_model) in C.

   Opcode for opcode as the asm: the same 3D-library calls in the same order with the same arguments,
   so the picture is the same (checked with -nvinterpasm, which runs Parallax's asm instead). In C so
   that the NV1 renderer knows which polygon of which model it is drawing (qp_interp_poly), the hook
   DESCENT.SOW's per-polygon changes need (rounded prisms, merged faces, culling).

   Notes against the asm:
   - g3_set_interp_points is also here: it keeps the pointer and passes it on to the asm (which
     g3_draw_morphing_model still uses).
   - a glow value (op_glow, only when glow values were given) is used by the next textured polygon
     that faces the viewer, then cleared; a polygon facing away leaves it set, as in the asm.
   - textured polygon light: model_light * (1/4 + 3/4 * -(normal . View_matrix.fvec)), with the asm's
     32-bit integer steps (x3, arithmetic shift right 2, + f1_0/4, fixmul); written into the model's
     own uvl list before g3_draw_tmap, as the asm does.
   - op_rodbm: the asm passes ECX, whatever the previous opcode left there, as the rod's light; here
     model_light. Counted (qp_interp_rods): no Descent 1 model is expected to use it.
   - the asm returns AL from the caller's EAX (nothing meaningful); callers ignore it. */
#include <stdio.h>
#include "gr.h"
#include "3d.h"
#include "vecmat.h"

extern vms_matrix qp_View_matrix;	/* GLOBVARS.ASM View_matrix (tools/d1math.py adds the label) */
bool qp_asm_draw_polygon_model(void *model_ptr, grs_bitmap **model_bitmaps, vms_angvec *anim_angles, fix light, fix *glow_values);
void qp_asm_set_interp_points(g3s_point *pointlist);

int qp_interp_c = 1;	/* -nvinterpasm: 0 (Parallax's asm draws models) */
long qp_interp_models, qp_interp_polys, qp_interp_rods, qp_interp_bad;
const unsigned char *qp_interp_poly;	/* the polygon opcode being drawn (NULL outside the interpreter) */
const unsigned char *qp_interp_model;	/* the model data it belongs to */

#define MAX_POINTS_PER_POLY 25
#define W(p, o) (*(const unsigned short *)((const unsigned char *)(p) + (o)))
#define VP(p, o) ((vms_vector *)((unsigned char *)(p) + (o)))

static g3s_point *Interp_point_list;
static grs_bitmap **bitmap_ptr;
static vms_angvec *anim_angles;
static fix model_light, *glow_values;
static int glow_num = -1;
static g3s_point *point_list[MAX_POINTS_PER_POLY];
static vms_angvec zero_angles;
static g3s_point rod_top_p, rod_bot_p;

void g3_set_interp_points(g3s_point *pointlist)
{
	Interp_point_list = pointlist;
	qp_asm_set_interp_points(pointlist);
}

static void run(unsigned char *p, int depth)
{
	if (depth > 64) { qp_interp_bad++; return; }
	for (;;) {
		switch (W(p, 0)) {
		case 0:	/* eof */
			return;
		case 1: {	/* defpoints */
			int n = W(p, 2), i;
			vms_vector *v = VP(p, 4);
			for (i = 0; i < n; i++) g3_rotate_point(&Interp_point_list[i], &v[i]);
			p += 4 + n * 12;
			break;
		}
		case 7: {	/* defpoints with a starting point number */
			int n = W(p, 2), s = W(p, 4), i;
			vms_vector *v = VP(p, 8);
			for (i = 0; i < n; i++) g3_rotate_point(&Interp_point_list[s + i], &v[i]);
			p += 8 + n * 12;
			break;
		}
		case 2: {	/* flat-shaded polygon */
			int n = W(p, 2), i;
			if (g3_check_normal_facing(VP(p, 4), VP(p, 16))) {
				gr_setcolor(W(p, 28));
				if (n > MAX_POINTS_PER_POLY) n = MAX_POINTS_PER_POLY;
				for (i = 0; i < n; i++) point_list[i] = &Interp_point_list[W(p, 30 + i * 2)];
				qp_interp_poly = p;
				g3_draw_poly(n, point_list);
				qp_interp_polys++;
				n = W(p, 2);
			}
			p += 30 + ((n & ~1) + 1) * 2;
			break;
		}
		case 8:	/* glow value for the next textured polygon */
			if (glow_values) glow_num = W(p, 2);
			p += 4;
			break;
		case 3: {	/* texture-mapped polygon */
			int n = W(p, 2), i;
			g3s_uvl *uvl = (g3s_uvl *)(p + 30 + ((n & ~1) + 1) * 2);
			if (g3_check_normal_facing(VP(p, 4), VP(p, 16))) {
				grs_bitmap *bm = bitmap_ptr[W(p, 28)];
				fix l;
				if (glow_num >= 0) {
					l = glow_values[glow_num];
					glow_num = -1;
				} else {
					long d = -vm_vec_dotprod(&qp_View_matrix.fvec, VP(p, 16));
					d = (long)((unsigned long)d * 3u);	/* add eax,eax / add eax,edx (32-bit wrap) */
					d >>= 2;	/* sar eax,2 */
					d += F1_0 / 4;
					l = fixmul(d, model_light);
				}
				for (i = 0; i < n; i++) uvl[i].l = l;
				if (n > MAX_POINTS_PER_POLY) n = MAX_POINTS_PER_POLY;
				for (i = 0; i < n; i++) point_list[i] = &Interp_point_list[W(p, 30 + i * 2)];
				qp_interp_poly = p;
				g3_draw_tmap(n, point_list, uvl, bm);
				qp_interp_polys++;
				n = W(p, 2);
			}
			p += 30 + ((n & ~1) + 1) * 2 + n * 12;
			break;
		}
		case 4:	/* sort by normal: the far side first */
			if (g3_check_normal_facing(VP(p, 16), VP(p, 4))) {
				run(p + W(p, 30), depth + 1);
				run(p + W(p, 28), depth + 1);
			} else {
				run(p + W(p, 28), depth + 1);
				run(p + W(p, 30), depth + 1);
			}
			p += 32;
			break;
		case 5:	/* rod bitmap */
			g3_rotate_point(&rod_bot_p, VP(p, 20));
			g3_rotate_point(&rod_top_p, VP(p, 4));
			qp_interp_poly = p;
			g3_draw_rod_tmap(bitmap_ptr[W(p, 2)], &rod_bot_p, *(fix *)(p + 16), &rod_top_p, *(fix *)(p + 32), model_light);
			qp_interp_rods++;
			p += 36;
			break;
		case 6: {	/* sub-object */
			vms_angvec *a = anim_angles ? &anim_angles[W(p, 2)] : &zero_angles;
			g3_start_instance_angles(VP(p, 4), a);
			run(p + W(p, 16), depth + 1);
			g3_done_instance();
			p += 20;
			break;
		}
		default:
			qp_interp_bad++;
			return;
		}
	}
}

bool g3_draw_polygon_model(void *model_ptr, grs_bitmap **model_bitmaps, vms_angvec *angles, fix light, fix *glow)
{
	if (!qp_interp_c) return qp_asm_draw_polygon_model(model_ptr, model_bitmaps, angles, light, glow);
	bitmap_ptr = model_bitmaps;
	anim_angles = angles;
	model_light = light;
	glow_values = glow;
	glow_num = -1;
	qp_interp_model = (const unsigned char *)model_ptr;
	run((unsigned char *)model_ptr, 0);
	qp_interp_poly = NULL;
	qp_interp_models++;
	return 1;
}
