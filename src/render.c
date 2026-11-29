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
/* QuadPyro: mine renderer (MAIN/RENDER.C, MAIN/LIGHTING.C, MAIN/TEXMERGE.C; Parallax,
   non-commercial licence). */
#include <stdlib.h>
#include <string.h>
#include "render.h"
#include "segs.h"

#define MAX_RENDER_SEGS 500
static int Render_list[MAX_RENDER_SEGS];
int N_render_segs;
static double *Dynamic_light;
static int dl_size;
static unsigned char *visited;
static int *vstamp, vstamp_now;	/* each rendered vertex once per light, like the original's render_vertices list */

/* ---- TEXMERGE.C: base texture with the overlay (tmap_num2) pasted on, cached ---- */
typedef struct { ubyte *data; int key; } mergecache;
static mergecache mcache[256];
const qbitmap *side_bitmap(int t1, int t2, qbitmap *tmp)
{
	const qbitmap *bot = pig_bitmap(Pig.textures[t1 & 0x3fff]), *top;
	int orient, x, y, key, slot;
	if (!t2 || !bot) return bot;
	top = pig_bitmap(Pig.textures[t2 & 0x3fff]);
	if (!top || bot->w != 64 || bot->h != 64 || top->w != 64 || top->h != 64) return bot;
	key = (t1 << 16) | (t2 & 0xffff); slot = (unsigned)(key * 2654435761u) >> 24;
	*tmp = *bot; tmp->flags = (top->flags & BM_FLAG_SUPER_TRANSPARENT) ? BM_FLAG_TRANSPARENT : bot->flags;
	if (mcache[slot].data && mcache[slot].key == key) { tmp->data = mcache[slot].data; return tmp; }
	if (!mcache[slot].data) mcache[slot].data = (ubyte *)qp_alloc(64 * 64);
	mcache[slot].key = key;
	orient = (t2 >> 14) & 3;
	for (y = 0; y < 64; y++)
		for (x = 0; x < 64; x++) {
			int c;
			switch (orient) {
			case 0: c = top->data[64 * y + x]; break;
			case 1: c = top->data[64 * x + (63 - y)]; break;
			case 2: c = top->data[64 * (63 - y) + (63 - x)]; break;
			default: c = top->data[64 * (63 - x) + y]; break;
			}
			if (c == 255) c = bot->data[64 * y + x];
			else if (c == 254 && (top->flags & BM_FLAG_SUPER_TRANSPARENT)) c = 255;
			mcache[slot].data[64 * y + x] = (ubyte)c;
		}
	tmp->data = mcache[slot].data;
	return tmp;
}

/* WALL.C wall_is_doorway, simplified: is the side drawn, and can the render list look past it?
   Without game data (Game.num_walls == 0) every wall is treated as solid. */
static int wall_type(const qsegment *sg, int s)
{
	int w = sg->sides[s].wall_num;
	return (w >= 0 && w < Game.num_walls) ? Game.walls[w].type : (w >= 0 ? WALL_CLOSED : -1);
}
static int side_is_solid(const qsegment *sg, int s)	/* drawn */
{
	int t;
	if (sg->children[s] == -1) return 1;
	t = wall_type(sg, s);
	return t >= 0 && t != WALL_OPEN;
}
static int side_passable(const qsegment *sg, int s)	/* render past */
{
	int t = wall_type(sg, s);
	qbitmap tmp;
	const qbitmap *bm;
	if (sg->children[s] < 0) return 0;
	if (t < 0 || t == WALL_OPEN || t == WALL_ILLUSION) return 1;
	bm = side_bitmap(sg->sides[s].tmap_num, sg->sides[s].tmap_num2, &tmp);	/* grates and windows */
	return bm && (bm->flags & (BM_FLAG_TRANSPARENT | BM_FLAG_SUPER_TRANSPARENT));
}

/* can the viewer see through this side? It must face the eye and not lie wholly outside the window */
static int portal_visible(const sw_view *vw, int seg, int s)
{
	int k, behind = 0, l = 0, r = 0, t = 0, b = 0;
	vec3 p0 = Mine.vertices[Mine.segments[seg].verts[Side_to_verts[s][0]]];
	if (vdot(vsub(vw->pos, p0), side_normal(seg, s)) < -0.5) return 0;	/* faces away (the portal's far side) */
	for (k = 0; k < 4; k++) {
		vec3 v = sw_to_view(vw, Mine.vertices[Mine.segments[seg].verts[Side_to_verts[s][k]]]);
		if (v.z <= vw->near_z) { behind++; continue; }
		{
			double x = vw->cx + v.x * vw->sx / v.z, y = vw->cy - v.y * vw->sy / v.z;
			if (x < vw->vx) l++;
			if (x >= vw->vx + vw->vw) r++;
			if (y < vw->vy) t++;
			if (y >= vw->vy + vw->vh) b++;
		}
	}
	if (behind == 4) return 0;
	if (behind == 0 && (l == 4 || r == 4 || t == 4 || b == 4)) return 0;
	return 1;
}

static void build_segment_list(const sw_view *vw, int start, int max)
{
	int head;
	memset(visited, 0, Mine.num_segments);
	N_render_segs = 0;
	Render_list[N_render_segs++] = start; visited[start] = 1;
	for (head = 0; head < N_render_segs && N_render_segs < max; head++) {
		int seg = Render_list[head], s;
		const qsegment *sg = &Mine.segments[seg];
		for (s = 0; s < 6 && N_render_segs < max; s++) {
			int c = sg->children[s];
			if (c < 0 || visited[c] || !side_passable(sg, s)) continue;
			if (!portal_visible(vw, seg, s)) continue;
			visited[c] = 1;
			Render_list[N_render_segs++] = c;
		}
	}
}

int render_list(const sw_view *vw, int start_seg, int max, const int **list)
{
	if (dl_size < Mine.num_vertices) {
		free(Dynamic_light); free(visited); free(vstamp);
		vstamp = (int *)qp_alloc(Mine.num_vertices * sizeof(int));
		Dynamic_light = (double *)qp_alloc(Mine.num_vertices * sizeof(double));
		visited = (unsigned char *)qp_alloc(Mine.num_segments + 1);
		dl_size = Mine.num_vertices;
	}
	*list = Render_list;
	if (start_seg < 0 || start_seg >= Mine.num_segments) return 0;
	build_segment_list(vw, start_seg, max > 0 && max < MAX_RENDER_SEGS ? max : MAX_RENDER_SEGS);
	return N_render_segs;
}
int render_side_drawn(int seg, int side) { return side_is_solid(&Mine.segments[seg], side); }

/* LIGHTING.C set_dynamic_light / apply_light */
static void set_dynamic_light(const qrender_opts *o, int frame)
{
	int i, k, v;
	for (i = 0; i < N_render_segs; i++)
		for (v = 0; v < 8; v++) Dynamic_light[Mine.segments[Render_list[i]].verts[v]] = 0;
	for (k = 0; k < MAX_OBJECTS; k++) {
		const qobj *ob = &Objects[k];
		double inten;
		if (ob->type == OBJ_NONE || ob->segnum < 0 || !visited[ob->segnum]) continue;
		inten = object_light_value(ob);
		if (inten <= 0) continue;
		if (inten * 64 <= 8.0) {	/* weak: own segment's vertices, falling off with (d/4)^2 */
			for (v = 0; v < 8; v++) {
				int vn = Mine.segments[ob->segnum].verts[v];
				double d = vmag(vsub(ob->pos, Mine.vertices[vn])) / 4;
				d *= d;
				if (d < inten * 64) Dynamic_light[vn] += inten / (d < 4.0 ? 4.0 : d);
			}
		} else {	/* strong: every rendered vertex within reach, falling off with d */
			vstamp_now++;
			for (i = 0; i < N_render_segs; i++)
				for (v = 0; v < 8; v++) {
					int vn = Mine.segments[Render_list[i]].verts[v];
					double d;
					if (vstamp[vn] == vstamp_now) continue;
					vstamp[vn] = vstamp_now;
					if (o->light_quirk && ((vn + frame) & 1)) continue;	/* the original's every-other-vertex shortcut */
					d = vmag(vsub(ob->pos, Mine.vertices[vn]));
					if (d < inten * 64) Dynamic_light[vn] += inten / (d < 4.0 ? 4.0 : d);
				}
		}
	}
}

void render_list_light(void)
{
	qrender_opts o;
	static int frame;
	memset(&o, 0, sizeof(o));
	set_dynamic_light(&o, frame++);
}
double render_vertex_light(int vn) { return Dynamic_light && vn >= 0 && vn < dl_size ? Dynamic_light[vn] : 0; }

static void render_side(sw_view *vw, int seg, int s, const qrender_opts *o)
{
	const qsegment *sg = &Mine.segments[seg];
	const qside *sd = &sg->sides[s];
	sw_vert v[4];
	qbitmap tmp;
	vec3 n = side_normal(seg, s);
	double face_light;
	int i;
	if (vdot(vsub(vw->pos, Mine.vertices[sg->verts[Side_to_verts[s][0]]]), n) <= 0) return;	/* back face */
	face_light = -vdot(vw->orient.fvec, n) * 0.5;	/* * Face_reflectivity */
	if (face_light < 0) face_light = 0;
	for (i = 0; i < 4; i++) {
		int vn = sg->verts[Side_to_verts[s][i]];
		double l = sd->uvls[i].l * o->flash_scale + Dynamic_light[vn];
		v[i].p = Mine.vertices[vn];
		v[i].u = sd->uvls[i].u; v[i].v = sd->uvls[i].v;
		if (o->headlight) {	/* compute_headlight_light: Beam_brightness 1/2, MAX_DIST 64, no beam */
			double dist = vmag(vsub(v[i].p, vw->pos));
			if (dist < 64.0) l += 0.5 * ((64.0 - dist) / 32.0) * (0.25 + face_light / 2);
		}
		v[i].l = l > 1.0 ? 1.0 : l;	/* MAX_LIGHT */
	}
	sw_tmap(vw, v, 4, side_bitmap(sd->tmap_num, sd->tmap_num2, &tmp), 1);
}

typedef struct { double d; int i; } objord;
static int cmp_obj(const void *a, const void *b)
{
	double x = ((const objord *)a)->d, y = ((const objord *)b)->d;
	return x < y ? 1 : x > y ? -1 : 0;
}

void render_mine(sw_view *vw, int start_seg, const qrender_opts *o)
{
	static int frame;
	int i, k, s;
	if (dl_size < Mine.num_vertices) {
		free(Dynamic_light); free(visited); free(vstamp);
		vstamp = (int *)qp_alloc(Mine.num_vertices * sizeof(int));
		Dynamic_light = (double *)qp_alloc(Mine.num_vertices * sizeof(double));
		visited = (unsigned char *)qp_alloc(Mine.num_segments + 1);
		dl_size = Mine.num_vertices;
	}
	if (start_seg < 0 || start_seg >= Mine.num_segments) return;
	build_segment_list(vw, start_seg, o->max_segs > 0 && o->max_segs < MAX_RENDER_SEGS ? o->max_segs : MAX_RENDER_SEGS);
	set_dynamic_light(o, frame++);
	for (i = N_render_segs - 1; i >= 0; i--) {	/* back to front */
		int seg = Render_list[i], n = 0;
		objord ord[MAX_OBJECTS];
		for (s = 0; s < 6; s++)
			if (side_is_solid(&Mine.segments[seg], s)) render_side(vw, seg, s, o);
		for (k = 0; k < MAX_OBJECTS; k++)
			if (Objects[k].type != OBJ_NONE && Objects[k].type != OBJ_CAMERA && Objects[k].segnum == seg) {
				ord[n].d = vmag(vsub(Objects[k].pos, vw->pos)); ord[n].i = k; n++;
			}
		qsort(ord, n, sizeof(objord), cmp_obj);
		for (k = 0; k < n; k++) {
			const qobj *ob = &Objects[ord[k].i];
			double l = 0.5;
			if (ob->type == OBJ_PLAYER && vmag(vsub(ob->pos, vw->pos)) < 1.0) continue;	/* the viewer's own ship */
			{	/* compute_object_light, roughly: the segment's static light plus dynamic light */
				int v;
				double sum = 0;
				for (v = 0; v < 8; v++) sum += Dynamic_light[Mine.segments[seg].verts[v]];
				l = Mine.segments[seg].static_light * o->flash_scale + sum / 8;
				if (l > 1) l = 1;
			}
			render_object(vw, ob, l);
		}
	}
}
