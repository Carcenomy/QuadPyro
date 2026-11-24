#ifndef QP_OBJECT_H
#define QP_OBJECT_H
#include "sw.h"
/* Objects: just what the end-level sequence needs (MAIN/OBJECT.H, MAIN/FIREBALL.C). */
enum { OBJ_NONE = 0, OBJ_PLAYER, OBJ_CAMERA, OBJ_FIREBALL };
typedef struct {
	int type;
	vec3 pos, last_pos;
	mat3 orient;
	int segnum;
	double size;
	double lifeleft;	/* fireballs */
	int vclip;
	int model;		/* players */
} qobj;
#define MAX_OBJECTS 256
extern qobj Objects[MAX_OBJECTS];
int obj_create(int type, int segnum, vec3 pos, const mat3 *orient, double size);	/* index or -1 */
int object_create_explosion(int segnum, vec3 pos, double size, int vclip);
void objects_age(double dt);			/* fireballs burn down and die */
double object_light_value(const qobj *o);	/* LIGHTING.C set_dynamic_light intensity */
void render_object(sw_view *vw, const qobj *o, double light);
#endif
