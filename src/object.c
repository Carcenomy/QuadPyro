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
/* QuadPyro: objects (Parallax, non-commercial licence). */
#include <string.h>
#include "object.h"
#include "model.h"

qobj Objects[MAX_OBJECTS];

int obj_create(int type, int segnum, vec3 pos, const mat3 *orient, double size)
{
	int i;
	for (i = 0; i < MAX_OBJECTS; i++)
		if (Objects[i].type == OBJ_NONE) {
			qobj *o = &Objects[i];
			memset(o, 0, sizeof(*o));
			o->type = type; o->segnum = segnum; o->pos = o->last_pos = pos; o->size = size;
			if (orient) o->orient = *orient;
			else { o->orient.rvec = v3(1, 0, 0); o->orient.uvec = v3(0, 1, 0); o->orient.fvec = v3(0, 0, 1); }
			return i;
		}
	return -1;
}

/* object_create_explosion: a fireball object living for the vclip's play time */
int object_create_explosion(int segnum, vec3 pos, double size, int vclip)
{
	int i;
	if (vclip < 0 || vclip >= VCLIP_MAXNUM || Pig.vclips[vclip].num_frames <= 0) return -1;
	i = obj_create(OBJ_FIREBALL, segnum, pos, NULL, size);
	if (i >= 0) { Objects[i].vclip = vclip; Objects[i].lifeleft = Pig.vclips[vclip].play_time; }
	return i;
}

void objects_age(double dt)
{
	int i;
	for (i = 0; i < MAX_OBJECTS; i++)
		if (Objects[i].type == OBJ_FIREBALL && (Objects[i].lifeleft -= dt) < 0) Objects[i].type = OBJ_NONE;
}

double object_light_value(const qobj *o)
{
	if (o->type == OBJ_FIREBALL) {
		const qvclip *vc = &Pig.vclips[o->vclip];
		return o->lifeleft < 4.0 && vc->play_time > 0 ? o->lifeleft / vc->play_time * vc->light_value : vc->light_value;
	}
	return 0;
}

static double anim_time;
void objects_set_time(double t) { anim_time = t; }

int objects_from_level(void)
{
	int i, start = -1;
	memset(Objects, 0, sizeof(Objects));
	for (i = 0; i < Game.num_objects; i++) {
		const qlevobj *lo = &Game.objects[i];
		int k;
		if (lo->type == OBJ_PLAYER_T) {	/* player starts: the first (id 0) is where a game begins */
			if (lo->id == 0 && start < 0) {
				k = obj_create(OBJ_CAMERA, lo->segnum, lo->pos, &lo->orient, lo->size);
				start = k;
			}
			continue;
		}
		if (lo->render_type == RT_NONE || (lo->model < 0 && lo->vclip < 0)) continue;
		k = obj_create(OBJ_LEVEL, lo->segnum, lo->pos, &lo->orient, lo->size);
		if (k < 0) break;
		Objects[k].model = lo->model; Objects[k].vclip = lo->vclip; Objects[k].level_type = lo->type;
	}
	return start;
}

void render_object(sw_view *vw, const qobj *o, double light)
{
	if (o->type == OBJ_LEVEL) {
		if (o->model >= 0) draw_polygon_model(vw, o->model, o->pos, &o->orient, light);
		else if (o->vclip >= 0 && o->vclip < VCLIP_MAXNUM && Pig.vclips[o->vclip].num_frames > 0) {	/* looping blob */
			const qvclip *vc = &Pig.vclips[o->vclip];
			int f = vc->frame_time > 0 ? (int)(anim_time / vc->frame_time) % vc->num_frames : 0;
			const qbitmap *bm = pig_bitmap(vc->frames[f]);
			if (bm) {
				if (bm->w > bm->h) sw_blob_view(vw, sw_to_view(vw, o->pos), o->size, o->size * bm->h / bm->w, bm);
				else sw_blob_view(vw, sw_to_view(vw, o->pos), o->size * bm->w / bm->h, o->size, bm);
			}
		}
		return;
	}
	if (o->type == OBJ_PLAYER) draw_polygon_model(vw, o->model, o->pos, &o->orient, light);
	else if (o->type == OBJ_FIREBALL) {	/* draw_vclip_object -> draw_object_blob */
		const qvclip *vc = &Pig.vclips[o->vclip];
		int nf = vc->num_frames, f = nf - (int)((nf - 1) * o->lifeleft / vc->play_time) - 1;
		const qbitmap *bm;
		if (f >= nf) f = nf - 1;
		if (f < 0) return;
		bm = pig_bitmap(vc->frames[f]);
		if (!bm) return;
		if (bm->w > bm->h) sw_blob_view(vw, sw_to_view(vw, o->pos), o->size, o->size * bm->h / bm->w, bm);
		else sw_blob_view(vw, sw_to_view(vw, o->pos), o->size * bm->w / bm->h, o->size, bm);
	}
}
