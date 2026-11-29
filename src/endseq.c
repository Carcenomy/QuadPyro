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
/* QuadPyro: the end-of-level sequence, ported from MAIN/ENDLEVEL.C (Parallax, non-commercial
   licence). Angles are turns (fixang / 65536) and wrap like the original's 16-bit fixangs. */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "endseq.h"
#include "segs.h"
#include "model.h"

#define FLY_SPEED 50.0
#define FLY_ACCEL 5.0
#define CHASE_TURN_RATE 0.0625		/* 0x4000/4 per second */
#define MAX_ANGSTEP 0.25		/* 0x4000 per second */
#define MAX_SLIDE_PER_SEGMENT 1.0
#define DEFAULT_SPEED 16.0
#define VCLIP_SMALL_EXPLOSION 2
#define VCLIP_BIG_PLAYER_EXPLOSION 58
#define RAND_MAX_D 32767.0
#define TAU 6.283185307179586

typedef struct { double p, b, h; } angvec;
typedef struct {
	int obj;
	angvec angles;
	vec3 step, angstep;	/* angstep: x = pitch, y = heading, z = bank, per second */
	double speed;
	vec3 headvec;
	int first_time;
	double offset_frac, offset_dist;
} flythrough_data;

static struct {
	int state;
	double time, timer, explosion_wait1, explosion_wait2, bank_rate, ext_expl_halflife;
	double cur_fly_speed, desired_fly_speed, flash_scale;
	int outside_mine, ext_expl_playing, sound_count;
	qobj external_explosion;
	int player, camera, transition_segnum, viewer;
	angvec player_angles, player_dest_angles, camera_cur_angles, camera_desired_angles;
	flythrough_data fly[2];
} E;

static double wrap(double a) { return a - floor(a + 0.5); }	/* to [-0.5, 0.5) like a 16-bit fixang */
static double frand(void) { return (double)qp_rand(); }

/* vm_extract_angles_matrix */
static angvec extract_angles_matrix(const mat3 *m)
{
	angvec a;
	double sinh_, cosh_, cosp;
	a.h = (m->fvec.x == 0 && m->fvec.z == 0) ? 0 : atan2(m->fvec.x, m->fvec.z) / TAU;
	sinh_ = sin(a.h * TAU); cosh_ = cos(a.h * TAU);
	cosp = fabs(sinh_) > fabs(cosh_) ? m->fvec.x / sinh_ : m->fvec.z / cosh_;
	a.p = (cosp == 0 && m->fvec.y == 0) ? 0 : atan2(-m->fvec.y, cosp) / TAU;
	if (cosp == 0) a.b = 0;
	else {
		double sinb = m->rvec.y / cosp, cosb = m->uvec.y / cosp;
		a.b = (sinb == 0 && cosb == 0) ? 0 : atan2(sinb, cosb) / TAU;
	}
	return a;
}

/* get_angs_to_object -> vm_extract_angles_vector */
static angvec angs_to(vec3 targ, vec3 cur)
{
	angvec a;
	vec3 t = vnorm(vsub(targ, cur));
	a.b = 0;
	a.p = asin(-t.y) / TAU;
	a.h = (t.x == 0 && t.z == 0) ? 0 : atan2(t.x, t.z) / TAU;
	return a;
}

static mat3 angles_matrix(angvec a) { return angles_2_matrix(a.p, a.b, a.h); }

/* chase_angles: turn cur toward desired at CHASE_TURN_RATE, trying the "flipped" equivalent too */
static int chase_angles(angvec *cur, const angvec *des, double dt)
{
	angvec d, alt, ad;
	double frame_turn = dt * CHASE_TURN_RATE;
	int mask = 0;
	d.p = wrap(des->p - cur->p); d.h = wrap(des->h - cur->h); d.b = wrap(des->b - cur->b);
	alt.p = wrap(0.5 - cur->p); alt.b = wrap(cur->b + 0.5); alt.h = wrap(cur->h + 0.5);
	ad.p = wrap(des->p - alt.p); ad.h = wrap(des->h - alt.h); ad.b = wrap(des->b - alt.b);
	if (fabs(ad.p) + fabs(ad.b) + fabs(ad.h) < fabs(d.p) + fabs(d.b) + fabs(d.h)) { *cur = alt; d = ad; }
	if (fabs(d.p) < frame_turn) { cur->p = des->p; mask |= 1; } else cur->p = wrap(cur->p + (d.p > 0 ? frame_turn : -frame_turn));
	if (fabs(d.b) < frame_turn) { cur->b = des->b; mask |= 2; } else cur->b = wrap(cur->b + (d.b > 0 ? frame_turn : -frame_turn));
	if (fabs(d.h) < frame_turn) { cur->h = des->h; mask |= 4; } else cur->h = wrap(cur->h + (d.h > 0 ? frame_turn : -frame_turn));
	return mask;
}

static void update_object_seg(qobj *o)
{
	int s = find_point_seg(o->pos, o->segnum);
	if (s >= 0) o->segnum = s;
}

/* find_exit_side: the open side best matching the direction of travel */
static int find_exit_side(const qobj *o)
{
	vec3 pref = vnorm(vsub(o->pos, o->last_pos)), c = segment_center(o->segnum);
	double best_val = -2;
	int i, best = -1;
	for (i = 6; --i >= 0; )
		if (Mine.segments[o->segnum].children[i] != -1) {
			double d = vdot(vnorm(vsub(side_center(o->segnum, i), c)), pref);
			if (fabs(d) < 0x100 / 65536.0) d = 0;
			if (d > best_val) { best_val = d; best = i; }
		}
	return best;
}

static void start_endlevel_flythrough(int n, int obj, double speed)
{
	flythrough_data *f = &E.fly[n];
	f->obj = obj; f->first_time = 1; f->speed = speed ? speed : DEFAULT_SPEED; f->offset_frac = 0;
}

static void do_endlevel_flythrough(int n, double dt)
{
	flythrough_data *f = &E.fly[n];
	qobj *o = &Objects[f->obj];
	int old_seg = o->segnum;
	if (!f->first_time) {
		o->last_pos = o->pos;
		o->pos = vscale_add(o->pos, f->step, dt);
		f->angles.p = wrap(f->angles.p + f->angstep.x * dt);
		f->angles.b = wrap(f->angles.b + f->angstep.z * dt);
		f->angles.h = wrap(f->angles.h + f->angstep.y * dt);
		o->orient = angles_matrix(f->angles);
	}
	update_object_seg(o);
	if (f->first_time || o->segnum != old_seg) {
		const qsegment *sg = &Mine.segments[o->segnum];
		int entry_side = -1, exit_side = -1, up_side = 0, i;
		double largest = -1, step_size, seg_time;
		vec3 dest, cur, next, upn;
		angvec dest_angles;
		mat3 dest_orient;
		if (!f->first_time) {
			entry_side = find_connect_side(o->segnum, old_seg);
			if (entry_side >= 0) exit_side = Side_opposite[entry_side];
		}
		if (f->first_time || entry_side == -1 || exit_side < 0 || sg->children[exit_side] == -1) exit_side = find_exit_side(o);
		if (exit_side < 0) { f->first_time = 0; return; }
		for (i = 0; i < 6; i++) {	/* align to the side most "below" us */
			double d = vdot(side_normal(o->segnum, i), o->orient.uvec);
			if (d > largest) { largest = d; up_side = i; }
		}
		dest = side_center(o->segnum, exit_side);
		if (f->offset_frac) {
			int s0 = -1, s1 = -1;
			double dist;
			for (i = 0; i < 6; i++)
				if (i != entry_side && i != exit_side && i != up_side && i != Side_opposite[up_side]) { if (s0 == -1) s0 = i; else s1 = i; }
			if (s0 >= 0 && s1 >= 0) {
				dist = vmag(vsub(side_center(o->segnum, s0), side_center(o->segnum, s1))) * f->offset_frac;
				if (dist - f->offset_dist > MAX_SLIDE_PER_SEGMENT) dist = f->offset_dist + MAX_SLIDE_PER_SEGMENT;
				f->offset_dist = dist;
				dest = vscale_add(dest, o->orient.rvec, dist);
			}
		}
		f->step = vsub(dest, o->pos);
		step_size = vmag(f->step);
		f->step = vscale(vnorm(f->step), f->speed);
		cur = segment_center(o->segnum);
		/* the original reads Segments[-2] here once the exit is reached; aim at the exit side instead */
		next = sg->children[exit_side] >= 0 ? segment_center(sg->children[exit_side]) : vscale_add(dest, vsub(dest, cur), 1.0);
		f->headvec = vsub(next, cur);
		upn = side_normal(o->segnum, up_side);
		dest_orient = vector_2_matrix(f->headvec, &upn, NULL);
		dest_angles = extract_angles_matrix(&dest_orient);
		if (f->first_time) f->angles = extract_angles_matrix(&o->orient);
		seg_time = step_size / f->speed;
		if (seg_time > 0) {
#define CLAMP_A(x) ((x) > MAX_ANGSTEP ? MAX_ANGSTEP : (x) < -MAX_ANGSTEP ? -MAX_ANGSTEP : (x))
			f->angstep.x = CLAMP_A(wrap(dest_angles.p - f->angles.p) / seg_time);	/* delta_ang(a, b) = b - a */
			f->angstep.z = CLAMP_A(wrap(dest_angles.b - f->angles.b) / seg_time);
			f->angstep.y = CLAMP_A(wrap(dest_angles.h - f->angles.h) / seg_time);
#undef CLAMP_A
		} else {
			f->angles = dest_angles;
			f->angstep = v3(0, 0, 0);
		}
	}
	f->first_time = 0;
}

/* The player starts in the first tunnel segment past the exit door (where the exit trigger fires):
   walk back from the exit side through straight-through segments until a side has a wall. */
static int find_tunnel_start(const qscene *sc)
{
	int s = sc->exit_seg, next_side = sc->exit_side, n;
	for (n = 0; n < 64; n++) {
		int entry = Side_opposite[next_side], prev = Mine.segments[s].children[entry];
		if (prev < 0 || Mine.segments[s].sides[entry].wall_num != -1) return s;
		next_side = find_connect_side(prev, s);
		if (next_side < 0) return s;
		s = prev;
	}
	return s;
}

int endseq_start(qscene *sc)
{
	int seg, old, exit_side, tunnel_length = 0, i, start;
	vec3 fwd, up;
	mat3 m;
	memset(&E, 0, sizeof(E));
	memset(Objects, 0, sizeof(Objects));
	start = find_tunnel_start(sc);
	{	/* face down the tunnel: towards the open side that leads on to the exit */
		int s, best = -1;
		double bd = -1e30;
		vec3 c = segment_center(start), toexit = vsub(sc->mine_exit_point, c);
		for (s = 0; s < 6; s++)
			if (Mine.segments[start].children[s] != -1) {
				double d = vdot(vnorm(vsub(side_center(start, s), c)), vnorm(toexit));
				if (d > bd) { bd = d; best = s; }
			}
		fwd = vsub(side_center(start, best), c);
	}
	up = segment_orient(start).uvec;
	m = vector_2_matrix(fwd, &up, NULL);
	E.player = obj_create(OBJ_PLAYER, start, segment_center(start), &m, Pig.models[Pig.player_ship_model].rad);
	Objects[E.player].model = Pig.player_ship_model;
	Objects[E.player].last_pos = vscale_add(Objects[E.player].pos, m.fvec, -1.0);
	/* start_endlevel_sequence: measure the tunnel; the transition segment is a third of the way */
	old = start;
	exit_side = find_exit_side(&Objects[E.player]);
	seg = Mine.segments[old].children[exit_side];
	do {
		int entry = find_connect_side(seg, old);
		if (entry < 0) break;
		exit_side = Side_opposite[entry];
		old = seg;
		seg = Mine.segments[seg].children[exit_side];
		tunnel_length++;
	} while (seg >= 0);
	if (seg != -2) { qp_log("endseq: no straight tunnel from segment %d to the exit\n", start); return 0; }
	old = start;
	exit_side = find_exit_side(&Objects[E.player]);
	seg = Mine.segments[old].children[exit_side];
	for (i = tunnel_length / 3; i--; ) {
		int entry = find_connect_side(seg, old);
		exit_side = Side_opposite[entry];
		old = seg;
		seg = Mine.segments[seg].children[exit_side];
	}
	E.transition_segnum = seg;
	E.state = EL_FLYTHROUGH;
	E.cur_fly_speed = E.desired_fly_speed = FLY_SPEED;
	start_endlevel_flythrough(0, E.player, E.cur_fly_speed);
	E.flash_scale = 1.0;
	E.viewer = E.player;
	E.camera = -1;
	sc->mine_destroyed = 0;
	qp_srand(1);
	qp_log("endseq: start segment %d, tunnel %d segments, transition segment %d, exit segment %d\n",
		start, tunnel_length, E.transition_segnum, sc->exit_seg);
	return 1;
}

int endseq_frame(qscene *sc, double dt)
{
	qobj *pl = &Objects[E.player];
	E.time += dt;
	objects_age(dt);
	if (E.ext_expl_playing) {
		E.external_explosion.lifeleft -= dt;
		if (E.external_explosion.lifeleft < E.ext_expl_halflife) sc->mine_destroyed = 1;
		if (E.external_explosion.lifeleft < 0) E.ext_expl_playing = 0;
	}
	if (E.cur_fly_speed != E.desired_fly_speed) {
		double delta = E.desired_fly_speed - E.cur_fly_speed, acc = dt * FLY_ACCEL;
		if (fabs(delta) < acc) E.cur_fly_speed = E.desired_fly_speed;
		else E.cur_fly_speed += delta > 0 ? acc : -acc;
	}
	if (!E.outside_mine) {
		if (E.state == EL_OUTSIDE && vdot(vsub(pl->pos, sc->mine_side_exit_point), sc->mine_exit_orient.fvec) > 0) {
			int t;
			E.outside_mine = 1;
			t = object_create_explosion(sc->exit_seg, sc->mine_side_exit_point, 50.0, VCLIP_BIG_PLAYER_EXPLOSION);
			if (t >= 0) {
				E.external_explosion = Objects[t];
				Objects[t].type = OBJ_NONE;
				E.flash_scale = 0;	/* kill lights in mine */
				E.ext_expl_halflife = E.external_explosion.lifeleft;
				E.ext_expl_playing = 1;
			}
		}
		if ((E.explosion_wait1 -= dt) < 0) {	/* big explosions chasing the ship down the tunnel */
			vec3 t = vscale_add(pl->pos, pl->orient.fvec, -pl->size * 5);
			int seg;
			t = vscale_add(t, pl->orient.rvec, (frand() - RAND_MAX_D / 2) * 15 / 65536.0);
			t = vscale_add(t, pl->orient.uvec, (frand() - RAND_MAX_D / 2) * 15 / 65536.0);
			seg = find_point_seg(t, pl->segnum);
			if (seg != -1) {
				object_create_explosion(seg, t, 20.0, VCLIP_BIG_PLAYER_EXPLOSION);
				if (frand() < 10000 || ++E.sound_count == 7) E.sound_count = 0;	/* tunnel explosion sound (no audio yet) */
			}
			E.explosion_wait1 = (0x2000 + frand() / 4) / 65536.0;
		}
	}
	if (E.state >= EL_FLYTHROUGH && E.state < EL_OUTSIDE && (E.explosion_wait2 -= dt) < 0) {	/* small ones on the walls ahead */
		vec3 t = vscale(pl->orient.rvec, (frand() - RAND_MAX_D / 2) * 100 / 65536.0), hit;
		int hitseg;
		t = vscale_add(t, pl->orient.uvec, (frand() - RAND_MAX_D / 2) * 100 / 65536.0);
		t = vadd(t, pl->pos);
		t = vscale_add(t, pl->orient.fvec, frand() * (E.state == EL_FLYTHROUGH ? 200 : 60) / 65536.0);
		if (ray_hit_wall(pl->pos, t, pl->segnum, &hit, &hitseg))
			object_create_explosion(hitseg, hit, 3.0 + frand() * 6 / 65536.0, VCLIP_SMALL_EXPLOSION);
		E.explosion_wait2 = (0xa00 + frand() / 8) / 2 / 65536.0;
	}
	switch (E.state) {
	case EL_FLYTHROUGH:
		do_endlevel_flythrough(0, dt);
		if (pl->segnum == E.transition_segnum) {
			qobj *cam;
			E.state = EL_LOOKBACK;
			E.camera = obj_create(OBJ_CAMERA, pl->segnum, pl->pos, &pl->orient, 0);
			if (E.camera < 0) return 0;
			pl = &Objects[E.player];
			cam = &Objects[E.camera];
			E.viewer = E.camera;
			E.fly[1] = E.fly[0];
			E.fly[1].obj = E.camera;
			E.fly[1].speed = 5 * E.cur_fly_speed / 4;
			E.fly[1].offset_frac = 0.25;	/* 0x4000 */
			cam->pos = vscale_add(cam->pos, cam->orient.fvec, 7.0);
			E.timer = 2.0;
		}
		break;
	case EL_LOOKBACK: {
		qobj *cam = &Objects[E.camera];
		do_endlevel_flythrough(0, dt);
		do_endlevel_flythrough(1, dt);
		if (E.timer > 0) {
			E.timer -= dt;
			if (E.timer < 0) E.fly[1].speed = E.fly[0].speed;
		}
		if (cam->segnum == sc->exit_seg) {
			angvec ca, ea;
			E.state = EL_OUTSIDE;
			E.timer = 2.0;
			cam->orient.fvec = vscale(cam->orient.fvec, -1);
			cam->orient.rvec = vscale(cam->orient.rvec, -1);
			ca = extract_angles_matrix(&cam->orient);
			ea = extract_angles_matrix(&sc->mine_exit_orient);
			E.bank_rate = wrap(-ea.b - ca.b) / 2;
		}
		break;
	}
	case EL_OUTSIDE: {
		qobj *cam = &Objects[E.camera];
		angvec ca;
		pl->pos = vscale_add(pl->pos, pl->orient.fvec, dt * E.cur_fly_speed);
		cam->pos = vscale_add(cam->pos, cam->orient.fvec, dt * -2 * E.cur_fly_speed);
		cam->pos = vscale_add(cam->pos, cam->orient.uvec, dt * -E.cur_fly_speed / 10);
		ca = extract_angles_matrix(&cam->orient);
		ca.b = wrap(ca.b + E.bank_rate * dt);
		cam->orient = angles_matrix(ca);
		E.timer -= dt;
		if (E.timer < 0) {
			E.state = EL_STOPPED;
			E.player_angles = extract_angles_matrix(&pl->orient);
			E.timer = 3.0;
		}
		break;
	}
	case EL_STOPPED:
		E.player_dest_angles = angs_to(sc->station_pos, pl->pos);
		chase_angles(&E.player_angles, &E.player_dest_angles, dt);
		pl->orient = angles_matrix(E.player_angles);
		pl->pos = vscale_add(pl->pos, pl->orient.fvec, dt * E.cur_fly_speed);
		E.timer -= dt;
		if (E.timer < 0) {
			E.state = EL_PANNING;
			E.camera_cur_angles = extract_angles_matrix(&Objects[E.camera].orient);
			E.timer = 3.0;
		}
		break;
	case EL_PANNING: {
		qobj *cam = &Objects[E.camera];
		int mask;
		E.player_dest_angles = angs_to(sc->station_pos, pl->pos);
		chase_angles(&E.player_angles, &E.player_dest_angles, dt);
		pl->orient = angles_matrix(E.player_angles);
		pl->pos = vscale_add(pl->pos, pl->orient.fvec, dt * E.cur_fly_speed);
		E.camera_desired_angles = angs_to(pl->pos, cam->pos);
		mask = chase_angles(&E.camera_cur_angles, &E.camera_desired_angles, dt);
		cam->orient = angles_matrix(E.camera_cur_angles);
		if ((mask & 5) == 5) {
			vec3 t = vnorm(vsub(sc->station_pos, pl->pos));
			E.state = EL_CHASING;
			pl->orient = vector_2_matrix(t, &sc->surface_orient.uvec, NULL);
			E.desired_fly_speed *= 2;
		}
		break;
	}
	case EL_CHASING: {
		qobj *cam = &Objects[E.camera];
		double d, speed_scale;
		E.camera_desired_angles = angs_to(pl->pos, cam->pos);
		chase_angles(&E.camera_cur_angles, &E.camera_desired_angles, dt);
		cam->orient = angles_matrix(E.camera_cur_angles);
		d = vmag(vsub(pl->pos, cam->pos));
		speed_scale = d / 32.0;
		E.player_dest_angles = angs_to(sc->station_pos, pl->pos);
		chase_angles(&E.player_angles, &E.player_dest_angles, dt);
		pl->orient = angles_matrix(E.player_angles);
		pl->pos = vscale_add(pl->pos, pl->orient.fvec, dt * E.cur_fly_speed);
		cam->pos = vscale_add(cam->pos, cam->orient.fvec, dt * speed_scale * E.cur_fly_speed);
		if (vmag(vsub(pl->pos, sc->station_pos)) < 10.0) { E.state = EL_OFF; return 0; }
		break;
	}
	default:
		return 0;
	}
	return 1;
}

/* ---- drawing (ENDLEVEL.C render_endlevel_frame, GAME.C init_cockpit) ---- */
static int hole_x0, hole_y0, hole_x1, hole_y1, hole_found = -1;
static void find_cockpit_hole(const qbitmap *bm)	/* gr_ibitblt_find_hole_size: the transparent window */
{
	int x, y;
	hole_x0 = bm->w; hole_y0 = bm->h; hole_x1 = -1; hole_y1 = -1;
	for (y = 0; y < bm->h; y++)
		for (x = 0; x < bm->w; x++)
			if (bm->data[y * bm->w + x] == 255) {
				if (x < hole_x0) hole_x0 = x;
				if (x > hole_x1) hole_x1 = x;
				if (y < hole_y0) hole_y0 = y;
				if (y > hole_y1) hole_y1 = y;
			}
	hole_found = hole_x1 >= 0;
}

void endseq_render(sw_view *vw, qscene *sc, const qscene_opts *so, const qendseq_opts *eo)
{
	const qobj *v = &Objects[E.viewer];
	int mode = E.state >= EL_LOOKBACK ? CM_LETTERBOX : eo->cockpit_mode;
	const qbitmap *cockpit = NULL;
	vec3 eye = v->pos;
	mat3 view = v->orient;
	sw_clear(vw, pal_closest(0, 0, 0));
	if (mode == CM_FULL_COCKPIT && Pig.num_cockpits > 0) {
		cockpit = pig_bitmap(Pig.cockpit_bitmaps[CM_FULL_COCKPIT]);
		if (cockpit && hole_found < 0) find_cockpit_hole(cockpit);
		if (!cockpit || !hole_found) cockpit = NULL;
	}
	if (cockpit)
		sw_set_window(vw, hole_x0 * vw->w / cockpit->w, hole_y0 * vw->h / cockpit->h,
			(hole_x1 - hole_x0 + 1) * vw->w / cockpit->w, (hole_y1 - hole_y0 + 1) * vw->h / cockpit->h);
	else if (mode == CM_LETTERBOX) {
		int h = 140 * vw->h / 200;	/* LETTERBOX_HEIGHT */
		sw_set_window(vw, 0, (vw->h - h) / 2, vw->w, h);
	} else
		sw_set_window(vw, 0, 0, vw->w, vw->h);
	if (v->type == OBJ_PLAYER) eye = vscale_add(eye, v->orient.fvec, v->size * 3 / 4);
	if (E.state == EL_LOOKBACK) {	/* looking back over the ship: the view turned half a circle */
		mat3 head = angles_2_matrix(0, 0, 0x7fff / 65536.0);
		view = mmul(&v->orient, &head);
	}
	sw_set_camera(vw, eye, &view, 1.0);
	if (E.state < EL_OUTSIDE) {
		qrender_opts ro;
		int start = find_point_seg(eye, v->segnum);
		ro.flash_scale = E.flash_scale; ro.headlight = eo->headlight; ro.light_quirk = eo->light_quirk; ro.max_segs = 0;
		render_mine(vw, start >= 0 ? start : v->segnum, &ro);
	} else {
		qrender_opts ro;	/* the tunnel inside the hill (TERRAIN.C draw_cell -> render_mine(exit_segnum)) */
		ro.flash_scale = E.flash_scale; ro.headlight = 0; ro.light_quirk = eo->light_quirk;
		ro.max_segs = QP_EXT_MINE_SEGS;
		render_external_scene(vw, sc, so, &ro);
		if (E.ext_expl_playing) render_object(vw, &E.external_explosion, 1.0);
		render_object(vw, &Objects[E.player], 1.0);	/* Lighting_on = 0 */
	}
	sw_set_window(vw, 0, 0, vw->w, vw->h);
	if (cockpit) sw_bitmap_2d(vw, cockpit);
}

void endseq_view(qendview *ev, const qendseq_opts *eo)
{
	const qobj *v = &Objects[E.viewer];
	ev->state = E.state;
	ev->mode = E.state >= EL_LOOKBACK ? CM_LETTERBOX : eo->cockpit_mode;
	ev->eye = v->pos;
	ev->view = v->orient;
	if (v->type == OBJ_PLAYER) ev->eye = vscale_add(ev->eye, v->orient.fvec, v->size * 3 / 4);
	if (E.state == EL_LOOKBACK) {
		mat3 head = angles_2_matrix(0, 0, 0x7fff / 65536.0);
		ev->view = mmul(&v->orient, &head);
	}
	ev->viewer_seg = v->segnum;
	ev->viewer = v;
	ev->player = &Objects[E.player];
	ev->ext_expl = E.ext_expl_playing ? &E.external_explosion : NULL;
}

int endseq_state(void) { return E.state; }
double endseq_time(void) { return E.time; }
const char *endseq_state_name(void)
{
	static const char *n[] = { "off", "flythrough", "lookback", "outside", "stopped", "panning", "chasing" };
	return E.state >= 0 && E.state <= 6 ? n[E.state] : "?";
}
