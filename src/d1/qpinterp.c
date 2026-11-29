/*
THE COMPUTER CODE CONTAINED HEREIN IS THE SOLE PROPERTY OF PARALLAX
SOFTWARE CORPORATION ("PARALLAX").  PARALLAX, IN DISTRIBUTING THE CODE TO
END-USERS, AND SUBJECT TO ALL OF THE TERMS AND CONDITIONS HEREIN, GRANTS A
ROYALTY-FREE, PERPETUAL LICENSE TO SUCH END-USERS FOR USE BY SUCH END-USERS
IN USING, DISPLAYING,  AND CREATING DERIVATIVE WORKS THEREOF, SO LONG AS
SUCH USE, DISPLAY OR CREATION IS FOR NON-COMMERCIAL, ROYALTY OR REVENUE
FREE PURPOSES.  IN NO EVENT SHALL THE END-USER USE THE COMPUTER CODE
CONTAINED HEREIN FOR REVENUE-BEARING PURPOSES.  THE END-USER UNDERSTANDS
AND AGREES TO THE TERMS HEREIN AND ACCEPTS THE SAME BY USE OF THIS FILE.
COPYRIGHT 1993-1998 PARALLAX SOFTWARE CORPORATION.  ALL RIGHTS RESERVED.
QuadPyro: derived from Parallax's Descent 1.5 source; see LICENSE.
*/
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
#include <stdlib.h>
#include <string.h>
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

/* ---- DESCENT.SOW (tools/py/sowbake.py): per-polygon render changes, looked up by model and the
   polygon's offset in its data. Version 3: a polygon is drawn as 1 to 4 curved patches, each on 4 of
   the polygon's points (a repeated one: a triangle) or on its own 4 corners (with uvs, or a flat
   colour: a muzzle disc), with its other 5 surface points and, for rounded faces, a normal per corner
   (smooth light round a ring). ---- */
#include "polyobj.h"
#pragma pack(push, 1)
typedef struct { unsigned char kind, c[4], pad[3]; vms_vector pt[4]; fix uv[4][2]; vms_vector grid[5], normal[4]; } sowpatch;	/* kind 0: c = the polygon's points; 1: pt, uv; 2: pt, flat colour c[0..2] = r g b 0..63 */
typedef struct { unsigned long off; unsigned short flags, np; sowpatch *p; } sowrec;
#pragma pack(pop)
int qp_sow_on = 1;	/* -nvnosow: 0 */
long qp_sow_records, qp_sow_drawn;
static sowrec *SowRec[MAX_POLYGON_MODELS];
static int SowN[MAX_POLYGON_MODELS], sow_loaded;
int qp_nv_is_up(void);
int qp_obj_curved(grs_bitmap *bm, g3s_point **pl, const g3s_uvl *uvl, const g3s_point *gp, const fix *light);
int qp_obj_curved_flat(int color, g3s_point **pl, const g3s_point *gp);
static void sow_load(void)
{
	FILE *f = fopen("DESCENT.SOW", "rb");
	char sig[4];
	unsigned long nm, i, size, n, k;
	sow_loaded = 1;
	if (!f) { fprintf(stderr, "qpinterp: no DESCENT.SOW: models as Parallax drew them\n"); return; }
	if (fread(sig, 1, 4, f) != 4 || memcmp(sig, "SOW3", 4) || fread(&nm, 4, 1, f) != 1) { fprintf(stderr, "qpinterp: DESCENT.SOW: not a SOW3 file (rebake it with this build's stage.bat)\n"); fclose(f); return; }
	for (i = 0; i < nm; i++) {
		int skip;
		if (fread(&size, 4, 1, f) != 1 || fread(&n, 4, 1, f) != 1) break;
		if (!n) continue;
		skip = i >= (unsigned long)N_polygon_models || i >= MAX_POLYGON_MODELS || (unsigned long)Polygon_models[i].model_data_size != size;
		if (skip) fprintf(stderr, "qpinterp: DESCENT.SOW model %lu does not match this PIG: skipped\n", i);
		else SowRec[i] = (sowrec *)calloc(n, sizeof(sowrec));
		for (k = 0; k < n; k++) {
			unsigned long off;
			unsigned short fl, np;
			sowpatch *pp;
			if (fread(&off, 4, 1, f) != 1 || fread(&fl, 2, 1, f) != 1 || fread(&np, 2, 1, f) != 1 || np > 4) { fclose(f); fprintf(stderr, "qpinterp: DESCENT.SOW: bad record\n"); return; }
			pp = (sowpatch *)malloc(np ? np * sizeof(sowpatch) : 1);	/* 0 patches: a joined face's other piece, drawn as nothing */
			if (!pp || (np && fread(pp, sizeof(sowpatch), np, f) != np)) { free(pp); fclose(f); return; }
			if (skip || !SowRec[i]) { free(pp); continue; }
			SowRec[i][k].off = off; SowRec[i][k].flags = fl; SowRec[i][k].np = np; SowRec[i][k].p = pp;
		}
		if (!skip && SowRec[i]) { SowN[i] = (int)n; qp_sow_records += (long)n; }
	}
	fclose(f);
	fprintf(stderr, "qpinterp: DESCENT.SOW: %ld polygon records\n", qp_sow_records);
}
static const sowrec *sow_find(const unsigned char *p)
{
	static int last = -1;
	int m, k;
	if (!sow_loaded) sow_load();
	if (!qp_sow_records) return NULL;
	if (last < 0 || !(p >= Polygon_models[last].model_data && p < Polygon_models[last].model_data + Polygon_models[last].model_data_size))
		for (last = -1, m = 0; m < N_polygon_models && m < MAX_POLYGON_MODELS; m++)
			if (p >= Polygon_models[m].model_data && p < Polygon_models[m].model_data + Polygon_models[m].model_data_size) { last = m; break; }
	if (last < 0 || !SowN[last]) return NULL;
	{
		unsigned long off = (unsigned long)(p - Polygon_models[last].model_data);
		for (k = 0; k < SowN[last]; k++) if (SowRec[last][k].off == off) return &SowRec[last][k];
	}
	return NULL;
}
/* the light of a polygon facing n (model space), as the asm computes it */
static fix poly_light(vms_vector *n, fix model_light_)
{
	long d = -vm_vec_dotprod(&qp_View_matrix.fvec, n);
	d = (long)((unsigned long)d * 3u);
	d >>= 2;
	d += F1_0 / 4;
	return fixmul(d, model_light_);
}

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

/* ---- model texture switches (render only, NV1 up only; A/B tests of texel cost against looks) ----
   -nvmodelflat N    a model whose on-screen radius is under N px (default 24; "all": every model)
                     has its panels in its texture's average colour, lit as Parallax lights them
   -nvmodelsmall N   model textures cut to N x N (default 16; box-averaged colours)
   Glowing panels (robot eyes, thrusters) and see-through textures keep their own texture. */
int qp_model_flat_px = -1, qp_model_small;
double qp_model_cyc, qp_model_rot_cyc;	/* qpprof4: whole C-interpreter model draws, their point rotations */
double nvd_rdtsc(void);
long qp_model_flat_polys, qp_model_small_polys;
static int model_flat_now;	/* this model is drawn flat */
grs_bitmap *rle_expand_texture(grs_bitmap *bm);
int gr_find_closest_color(int r, int g, int b);
#define SUBN 256
static struct { grs_bitmap *src; grs_bitmap *bm; int size; } Sub[SUBN];
/* bm cut to size x size (size 4: one flat colour), cached; NULL = keep bm */
static grs_bitmap *model_sub(grs_bitmap *bm, int size)
{
	unsigned h = (((unsigned)bm >> 4) * 2654435761u ^ (unsigned)size) >> 24;
	int k, x, y, bx, by, w, hh;
	grs_bitmap *src = bm, *nb;
	for (k = 0; k < 16; k++) {
		int j = (h + k) & (SUBN - 1);
		if (Sub[j].src == bm && Sub[j].size == size) return Sub[j].bm;
		if (!Sub[j].src) { h = j; break; }
	}
	if (k == 16) return NULL;	/* table full: keep the texture */
	Sub[h].src = bm; Sub[h].size = size; Sub[h].bm = NULL;
	if (bm->bm_flags & BM_FLAG_TRANSPARENT) return NULL;
	if (bm->bm_flags & BM_FLAG_RLE) src = rle_expand_texture(bm);
	w = src->bm_w; hh = src->bm_h;
	if (!src->bm_data || w < 4 || hh < 4 || (w <= size && hh <= size && size != 4)) return NULL;
	nb = (grs_bitmap *)calloc(1, sizeof(grs_bitmap));
	if (!nb) return NULL;
	*nb = *src;
	nb->bm_w = nb->bm_h = (short)size; nb->bm_rowsize = (short)size;
	nb->bm_flags = (unsigned char)(src->bm_flags & ~BM_FLAG_RLE);
	nb->bm_data = (unsigned char *)malloc(size * size);
	if (!nb->bm_data) { free(nb); return NULL; }
	for (by = 0; by < size; by++)
		for (bx = 0; bx < size; bx++) {	/* size 4 (flat): every block is the whole texture */
			int x0 = size == 4 ? 0 : bx * w / size, x1 = size == 4 ? w : (bx + 1) * w / size;
			int y0 = size == 4 ? 0 : by * hh / size, y1 = size == 4 ? hh : (by + 1) * hh / size;
			long r = 0, g = 0, b = 0, n = 0;
			for (y = y0; y < y1; y++)
				for (x = x0; x < x1; x++) {
					int c = src->bm_data[y * src->bm_rowsize + x];
					r += gr_palette[c * 3]; g += gr_palette[c * 3 + 1]; b += gr_palette[c * 3 + 2]; n++;
				}
			nb->bm_data[by * size + bx] = (unsigned char)(n ? gr_find_closest_color((int)(r / n), (int)(g / n), (int)(b / n)) : 0);
		}
	Sub[h].bm = nb;
	return nb;
}
/* the model's radius on screen in pixels (its origin in view space; 0 = at or behind the eye) */
static int model_screen_px(const unsigned char *model)
{
	int m;
	g3s_point o, e;
	vms_vector zero = { 0, 0, 0 };
	for (m = 0; m < N_polygon_models && m < MAX_POLYGON_MODELS; m++)
		if (Polygon_models[m].model_data == model) break;
	if (m >= N_polygon_models || m >= MAX_POLYGON_MODELS) return 1 << 20;
	g3_rotate_point(&o, &zero);
	if (o.z <= F1_0 / 4) return 1 << 20;
	e = o; e.x += Polygon_models[m].rad; e.p3_flags = 0; o.p3_flags = 0;
	g3_project_point(&o); g3_project_point(&e);
	if ((o.p3_flags | e.p3_flags) & PF_OVERFLOW) return 1 << 20;
	return (int)(labs((long)(e.p3_sx - o.p3_sx)) >> 16);
}

/* a DESCENT.SOW record's patches: bm (textured, uvl and light l per point; corner normals give each
   corner its own light) or the flat colour. 1 = drawn (all patches; the first refusal means none were). */
static fix poly_light(vms_vector *n, fix model_light_);
int gr_find_closest_color(int r, int g, int b);
/* a SOW flat colour (r g b 0..63 packed 6:6:6) as a palette index, looked up once per colour */
static int sow_colour(int key)
{
	static int k_[8], c_[8], n_;
	int i;
	for (i = 0; i < n_; i++) if (k_[i] == key) return c_[i];
	i = n_ < 8 ? n_++ : 7;
	k_[i] = key; c_[i] = gr_find_closest_color(key >> 12 & 63, key >> 6 & 63, key & 63);
	return c_[i];
}
static int sow_draw(const sowrec *r, int n, grs_bitmap *bm, int color, const g3s_uvl *uvl, fix l, int used_glow)
{
	int k, i;
	for (k = 0; k < r->np; k++) {
		const sowpatch *sp = &r->p[k];
		g3s_point gp[5], cp[4], *pl[4];
		g3s_uvl uv[4];
		fix lk[4];
		int ok;
		for (i = 0; i < 4; i++) {
			if (sp->kind == 0) {
				int c = sp->c[i] < n ? sp->c[i] : n - 1;
				pl[i] = point_list[c];
				if (bm) uv[i] = uvl[c];
			} else {
				g3_rotate_point(&cp[i], (vms_vector *)&sp->pt[i]);
				pl[i] = &cp[i];
				uv[i].u = sp->uv[i][0]; uv[i].v = sp->uv[i][1]; uv[i].l = l;
			}
			if (bm) lk[i] = (r->flags & 2) && !used_glow ? poly_light((vms_vector *)&sp->normal[i], model_light) : l;
		}
		for (i = 0; i < 5; i++) g3_rotate_point(&gp[i], (vms_vector *)&sp->grid[i]);
		if (sp->kind == 2) {	/* a flat disc of its own colour (a muzzle) */
			int key = (sp->c[0] & 63) << 12 | (sp->c[1] & 63) << 6 | (sp->c[2] & 63);
			ok = qp_obj_curved_flat(sow_colour(key), pl, gp);
		} else ok = bm ? qp_obj_curved(bm, pl, uv, gp, lk) : qp_obj_curved_flat(color, pl, gp);
		if (!ok) { if (k == 0) return 0; break; }
	}
	qp_sow_drawn++;
	return 1;
}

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
			double t = nvd_rdtsc();
			for (i = 0; i < n; i++) g3_rotate_point(&Interp_point_list[i], &v[i]);
			qp_model_rot_cyc += nvd_rdtsc() - t;
			p += 4 + n * 12;
			break;
		}
		case 7: {	/* defpoints with a starting point number */
			int n = W(p, 2), s = W(p, 4), i;
			vms_vector *v = VP(p, 8);
			double t = nvd_rdtsc();
			for (i = 0; i < n; i++) g3_rotate_point(&Interp_point_list[s + i], &v[i]);
			qp_model_rot_cyc += nvd_rdtsc() - t;
			p += 8 + n * 12;
			break;
		}
		case 2: {	/* flat-shaded polygon */
			int n = W(p, 2), i;
			if (g3_check_normal_facing(VP(p, 4), VP(p, 16))) {
				const sowrec *r;
				gr_setcolor(W(p, 28));
				if (n > MAX_POINTS_PER_POLY) n = MAX_POINTS_PER_POLY;
				for (i = 0; i < n; i++) point_list[i] = &Interp_point_list[W(p, 30 + i * 2)];
				qp_interp_poly = p;
				r = qp_sow_on && qp_nv_is_up() && Gr_scanline_darkening_level >= GR_FADE_LEVELS ? sow_find(p) : NULL;	/* a muzzle drawn round */
				if (!r || !sow_draw(r, n, NULL, W(p, 28), NULL, 0, 0)) g3_draw_poly(n, point_list);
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
				int used_glow = glow_num >= 0;
				if (!used_glow && (model_flat_now || qp_model_small) && qp_nv_is_up()) {	/* -nvmodelflat / -nvmodelsmall */
					grs_bitmap *sb = model_sub(bm, model_flat_now ? 4 : qp_model_small);
					if (sb) { bm = sb; if (model_flat_now) qp_model_flat_polys++; else qp_model_small_polys++; }
				}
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
				{
					const sowrec *r = qp_sow_on && qp_nv_is_up() && Gr_scanline_darkening_level >= GR_FADE_LEVELS ? sow_find(p) : NULL;	/* cloaked: Parallax's special drawer (OBJECT.C), so the normal path */
					if (!r || !sow_draw(r, n, bm, 0, uvl, l, used_glow)) g3_draw_tmap(n, point_list, uvl, bm);
				}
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
	model_flat_now = qp_model_flat_px >= 0 && qp_nv_is_up() && model_screen_px((const unsigned char *)model_ptr) < qp_model_flat_px;
	{
		double t = nvd_rdtsc();
		run((unsigned char *)model_ptr, 0);
		qp_model_cyc += nvd_rdtsc() - t;
	}
	qp_interp_poly = NULL;
	qp_interp_models++;
	return 1;
}
