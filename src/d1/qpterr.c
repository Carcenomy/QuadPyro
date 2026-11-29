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
/* QuadPyro: the end-level moon surface (TERRAIN.C) on the NV1 as curved patches.

   Parallax draws each height-grid cell as two textured triangles (~500 a frame outside the mine, the
   slowest frames of a level-1 run on Wub). Here each 2x2 block of cells is one 9-point patch: the
   block's 3x3 height samples are exactly the patch's control grid, so 8 triangles become 1 patch and
   the hills come out smooth instead of faceted. Render only (the terrain is scenery in the end-level
   sequence; nothing in gameplay reads it). Same points as Parallax's (start point, grid steps, height
   steps), same texture coordinates (a quarter of the texture a cell), corner lights from Parallax's
   light table; same far-to-near order at block level, and the mine drawn once its four ground cells
   are, as draw_cell does. Blocks with a point behind the eye, edge cells left over from an odd grid,
   and anything the patch path declines go to Parallax's draw_cell. -nvflatterrain: Parallax's way. */
#include "inferno.h"
#include "3d.h"
#include "gr.h"
#include "args.h"
#include "object.h"
#include "game.h"
#include <string.h>

#define GRID_SCALE i2f(2 * 20)

extern ubyte *height_array, *light_array;
extern int grid_w, grid_h;
extern grs_bitmap *terrain_bm;
extern vms_matrix surface_orient;
extern int org_i, org_j, mine_tiles_drawn, exit_segnum;
extern vms_vector start_point;
extern ubyte yc_flags[256];	/* get_dy_vec's cache of rotated height steps: per frame */
vms_vector *get_dy_vec(int h);	/* TERRAIN.C */
int draw_cell(int i, int j, g3s_point *p0, g3s_point *p1, g3s_point *p2, g3s_point *p3);
void render_mine(int start_seg_num, fix eye_offset);
int qp_obj_curved(grs_bitmap *bm, g3s_point **pl, const g3s_uvl *uvl, const g3s_point *gp, const fix *light);	/* qpface.c */
int qp_nv_is_up(void);

#define HEIGHT(_i, _j) (height_array[(_i) * grid_w + (_j)])
#define LIGHTVAL(_i, _j) (((fix)light_array[(_i) * grid_w + (_j)]) << 8)

long qp_terr_blocks, qp_terr_cells_parallax, qp_terr_behind, qp_terr_declined, qp_terr_offside, qp_terr_away, qp_terr_odd;	/* whole run: patches drawn, cells left to Parallax */
static int flat_terrain = -1;

static g3s_point R0;	/* the start point, rotated */
static vms_vector Di, Dj;	/* one cell along i and j, rotated */

static void pnt(g3s_point *o, int i, int j)	/* grid point (i, j), as Parallax's incremental sums give it */
{
	g3s_point b;
	b = R0;
	b.x += i * Di.x + j * Dj.x; b.y += i * Di.y + j * Dj.y; b.z += i * Di.z + j * Dj.z;
	g3_add_delta_vec(o, &b, get_dy_vec(HEIGHT(i, j)));	/* adds the height and codes the point */
}

static void mine_mark(int i, int j)	/* draw_cell's bookkeeping: the mine goes after its four ground cells */
{
	if (i == org_i && j == org_j) mine_tiles_drawn |= 1;
	if (i == org_i - 1 && j == org_j) mine_tiles_drawn |= 2;
	if (i == org_i && j == org_j - 1) mine_tiles_drawn |= 4;
	if (i == org_i - 1 && j == org_j - 1) mine_tiles_drawn |= 8;
	if (mine_tiles_drawn == 0xf) {
		render_mine(exit_segnum, 0);
		mine_tiles_drawn = -1;
	}
}

/* one cell as a patch: its 9-point grid is the bilinear one (edge midpoints and centre of the rotated
   corners; rotation is linear, so these are the cell's own), corners as draw_cell's p0 p1 p2 p3 */
long qp_terr_cells;
static int cell_patch(int i, int j, g3s_point **c)
{
	g3s_point gp[5];
	g3s_uvl uv[4];
	fix l[4];
	int k;
	static const int A[5][2] = { { 0, 3 }, { 0, 1 }, { -1, -1 }, { 3, 2 }, { 1, 2 } };	/* grid 1 3 4 5 7: v0-v3, v0-v1, centre, v3-v2, v1-v2 */
	for (k = 0; k < 5; k++) {
		if (A[k][0] < 0) {
			gp[k].x = (c[0]->x / 4 + c[1]->x / 4 + c[2]->x / 4 + c[3]->x / 4);
			gp[k].y = (c[0]->y / 4 + c[1]->y / 4 + c[2]->y / 4 + c[3]->y / 4);
			gp[k].z = (c[0]->z / 4 + c[1]->z / 4 + c[2]->z / 4 + c[3]->z / 4);
		} else {
			gp[k].x = c[A[k][0]]->x / 2 + c[A[k][1]]->x / 2;
			gp[k].y = c[A[k][0]]->y / 2 + c[A[k][1]]->y / 2;
			gp[k].z = c[A[k][0]]->z / 2 + c[A[k][1]]->z / 2;
		}
	}
	uv[0].u = i * F1_0 / 4; uv[0].v = j * F1_0 / 4;
	uv[1].u = i * F1_0 / 4; uv[1].v = (j + 1) * F1_0 / 4;
	uv[2].u = (i + 1) * F1_0 / 4; uv[2].v = (j + 1) * F1_0 / 4;
	uv[3].u = (i + 1) * F1_0 / 4; uv[3].v = j * F1_0 / 4;
	l[0] = LIGHTVAL(i, j); l[1] = LIGHTVAL(i, j + 1); l[2] = LIGHTVAL(i + 1, j + 1); l[3] = LIGHTVAL(i + 1, j);
	if (!qp_obj_curved(terrain_bm, c, uv, gp, l)) return 0;
	qp_terr_cells++;
	return 1;
}

/* the cells [i0, i0 + ni) x [j0, j0 + nj) (ni, nj 1 or 2): one patch when 2x2 and in front, else Parallax */
static void block(int i0, int j0, int ni, int nj)
{
	g3s_point P[3][3];
	int a, b, and_c = 0xff, any_behind = 0;
	for (a = 0; a <= ni; a++)
		for (b = 0; b <= nj; b++) {
			pnt(&P[a][b], i0 + a, j0 + b);
			and_c &= P[a][b].p3_codes;
			if (P[a][b].p3_codes & CC_BEHIND) any_behind = 1;
		}
	if (ni < 2 || nj < 2) qp_terr_odd++;
	else if (any_behind) qp_terr_behind++;
	if (and_c) {	/* wholly off one side: nothing to draw (draw_cell would cull each triangle) */
		qp_terr_offside++;
		for (a = 0; a < ni; a++) for (b = 0; b < nj; b++) mine_mark(i0 + a, j0 + b);
		return;
	}
	if (ni == 2 && nj == 2 && !any_behind && !flat_terrain) {
		/* corners v0 (i0,j0) v1 (i0,j0+2) v2 (i0+2,j0+2) v3 (i0+2,j0), as draw_cell's p0 p1 p2 p3; grid
		   index col * 3 + row with col along v0->v1 (j) and row along v0->v3 (i): 1 3 4 5 7 */
		g3s_point *pl[4], gp[5];
		g3s_uvl uv[4];
		fix l[4];
		pl[0] = &P[0][0]; pl[1] = &P[0][2]; pl[2] = &P[2][2]; pl[3] = &P[2][0];
		gp[0] = P[1][0]; gp[1] = P[0][1]; gp[2] = P[1][1]; gp[3] = P[2][1]; gp[4] = P[1][2];
		uv[0].u = i0 * F1_0 / 4; uv[0].v = j0 * F1_0 / 4;
		uv[1].u = i0 * F1_0 / 4; uv[1].v = (j0 + 2) * F1_0 / 4;
		uv[2].u = (i0 + 2) * F1_0 / 4; uv[2].v = (j0 + 2) * F1_0 / 4;
		uv[3].u = (i0 + 2) * F1_0 / 4; uv[3].v = j0 * F1_0 / 4;
		l[0] = LIGHTVAL(i0, j0); l[1] = LIGHTVAL(i0, j0 + 2); l[2] = LIGHTVAL(i0 + 2, j0 + 2); l[3] = LIGHTVAL(i0 + 2, j0);
		/* facing: Parallax culls each triangle; a block wholly facing away (all four cells) is skipped */
		{
			int faces = 0;
			for (a = 0; a < 2 && !faces; a++)
				for (b = 0; b < 2 && !faces; b++) {
					/* the cell's normal (p1 - p0) x (p3 - p0) against the eye direction (the eye is the origin) */
					g3s_point *p0 = &P[a][b], *p1 = &P[a][b + 1], *p3 = &P[a + 1][b];
					double ux = p1->x - (double)p0->x, uy = p1->y - (double)p0->y, uz = p1->z - (double)p0->z;
					double vx = p3->x - (double)p0->x, vy = p3->y - (double)p0->y, vz = p3->z - (double)p0->z;
					double nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
					if (nx * p0->x + ny * p0->y + nz * p0->z < 0) faces = 1;
				}
			if (!faces) {
				qp_terr_away++;
				for (a = 0; a < 2; a++) for (b = 0; b < 2; b++) mine_mark(i0 + a, j0 + b);
				return;
			}
		}
		if (qp_obj_curved(terrain_bm, pl, uv, gp, l)) {
			qp_terr_blocks++;
			for (a = 0; a < 2; a++) for (b = 0; b < 2; b++) mine_mark(i0 + a, j0 + b);
			return;
		}
		qp_terr_declined++;
	}
	for (a = 0; a < ni; a++)	/* cell by cell: a 4-point patch when wholly in front, else Parallax's triangles */
		for (b = 0; b < nj; b++) {
			g3s_point *c[4];
			c[0] = &P[a][b]; c[1] = &P[a][b + 1]; c[2] = &P[a + 1][b + 1]; c[3] = &P[a + 1][b];
			if (!flat_terrain && !((c[0]->p3_codes | c[1]->p3_codes | c[2]->p3_codes | c[3]->p3_codes) & CC_BEHIND)
				&& !(c[0]->p3_codes & c[1]->p3_codes & c[2]->p3_codes & c[3]->p3_codes) && cell_patch(i0 + a, j0 + b, c)) {
				mine_mark(i0 + a, j0 + b);
				continue;
			}
			draw_cell(i0 + a, j0 + b, c[0], c[1], c[2], c[3]);	/* marks the mine cells itself */
			qp_terr_cells_parallax++;
		}
}

/* TERRAIN.C's render_terrain, first thing: 1 = drawn here */
int qp_terrain(vms_vector *org_point, int org_2dx, int org_2dy)
{
	vms_vector tv, sp;
	int nci = grid_w - 1, ncj = grid_h - 1;	/* cells */
	int nbi = (nci + 1) / 2, nbj = (ncj + 1) / 2;	/* blocks (the last may be one cell wide) */
	int vi, vj, bi, bj, pass_i, pass_j;
	if (flat_terrain < 0) flat_terrain = FindArg("-nvflatterrain") != 0;
	if (!qp_nv_is_up() || flat_terrain) return 0;
	mine_tiles_drawn = 0;
	memset(yc_flags, 0, 256);
	org_i = org_2dy; org_j = org_2dx;
	memset(&R0, 0, sizeof(R0));
	vm_vec_copy_scale(&tv, &surface_orient.rvec, GRID_SCALE); g3_rotate_delta_vec(&Di, &tv);
	vm_vec_copy_scale(&tv, &surface_orient.fvec, GRID_SCALE); g3_rotate_delta_vec(&Dj, &tv);
	vm_vec_scale_add(&sp, org_point, &surface_orient.rvec, -org_i * GRID_SCALE);
	vm_vec_scale_add2(&sp, &surface_orient.fvec, -org_j * GRID_SCALE);
	start_point = sp;
	vm_vec_sub(&tv, &Viewer->pos, &sp);
	vi = vm_vec_dot(&tv, &surface_orient.rvec) / GRID_SCALE;	/* the viewer's cell, as Parallax finds it */
	vj = vm_vec_dot(&tv, &surface_orient.fvec) / GRID_SCALE;
	g3_rotate_point(&R0, &sp);
	vi = vi < 0 ? 0 : vi / 2; vj = vj < 0 ? 0 : vj / 2;	/* the viewer's block */
	if (vi > nbi) vi = nbi;
	if (vj > nbj) vj = nbj;
	/* far to near, as Parallax: rows before the viewer's (low up), then after it (high down); in each
	   row, columns from both ends towards the viewer's */
	for (pass_i = 0; pass_i < 2; pass_i++)
		for (bi = pass_i ? nbi - 1 : 0; pass_i ? bi >= vi : bi < vi; bi += pass_i ? -1 : 1)
			for (pass_j = 0; pass_j < 2; pass_j++)
				for (bj = pass_j ? nbj - 1 : 0; pass_j ? bj >= vj : bj < vj; bj += pass_j ? -1 : 1) {
					int i0 = bi * 2, j0 = bj * 2;
					block(i0, j0, i0 + 2 <= nci ? 2 : 1, j0 + 2 <= ncj ? 2 : 1);
				}
	return 1;
}
