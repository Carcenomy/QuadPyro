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
#ifndef QP_OBJECT_H
#define QP_OBJECT_H
#include "sw.h"
/* Objects: just what the end-level sequence needs (MAIN/OBJECT.H, MAIN/FIREBALL.C). */
enum { OBJ_NONE = 0, OBJ_PLAYER, OBJ_CAMERA, OBJ_FIREBALL, OBJ_LEVEL };	/* OBJ_LEVEL: a level object drawn as its model or vclip */
typedef struct {
	int type;
	vec3 pos, last_pos;
	mat3 orient;
	int segnum;
	double size;
	double lifeleft;	/* fireballs */
	int vclip;
	int model;		/* players and level objects with a model, else -1 */
	int level_type;		/* OBJ_ROBOT, OBJ_POWERUP, ... for OBJ_LEVEL */
} qobj;
#define MAX_OBJECTS 256
extern qobj Objects[MAX_OBJECTS];
int obj_create(int type, int segnum, vec3 pos, const mat3 *orient, double size);	/* index or -1 */
int object_create_explosion(int segnum, vec3 pos, double size, int vclip);
void objects_age(double dt);			/* fireballs burn down and die */
double object_light_value(const qobj *o);	/* LIGHTING.C set_dynamic_light intensity */
void render_object(sw_view *vw, const qobj *o, double light);
void objects_set_time(double t);		/* clock for looping vclips (powerups, hostages) */
int objects_from_level(void);		/* level objects -> Objects; returns the player start object or -1 */
#endif
