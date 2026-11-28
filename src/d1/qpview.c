/* QuadPyro model viewer: Descent's polygon models on the NV1, drawn by the game's own path
   (draw_polygon_model -> the C interpreter -> our patches), so what it shows is what the game draws.

   d1nv1.exe -qpview [model]        interactive; the game starts after the title screens are skipped
   d1game.exe -qpview N -qpviewspin  SIM: 8 frames turning 45 degrees each, then exit (with -nvshot 1-8
                                    for screenshots)

   Keys: arrows turn (heading / pitch), Q / E bank, + / - nearer / further, PgUp / PgDn previous /
   next model, Home: the player ship, R reset the view, Space spin on / off, I C / asm interpreter,
   F robots' fast path on / off, Esc quit. The top lines: model, who uses it, the patches and texels
   the last frame sent. Descent's distance-based simpler models still switch in when far away. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include "gr.h"
#include "3d.h"
#include "key.h"
#include "polyobj.h"
#include "gamefont.h"
#include "robot.h"
#include "player.h"
#include "args.h"
#include "palette.h"
#include "../nvdev.h"

void qp_nv_frame(void);	/* qpnv.c: flush, 2D layer, flip, -nvshot */
void qp_clear_3d_canvas(void);	/* qpover.c */
int qp_nv_is_up(void);
extern int qp_interp_c, qp_obj_fast, nv_frame, qp_sow_on;

static const char *who(int m, char *buf)
{
	int r;
	buf[0] = 0;
	if (Player_ship && m == Player_ship->model_num) strcpy(buf, "player ship ");
	for (r = 0; r < N_robot_types; r++)
		if (Robot_info[r].model_num == m && strlen(buf) < 40) sprintf(buf + strlen(buf), "robot %d ", r);
	return buf;
}

int qp_view_main(void)
{
	int t = FindArg("-qpview"), model = 0, spin = FindArg("-qpviewspin") != 0, spinning = 0, frames = 0;
	vms_angvec ang;
	fix dist_scale = F1_0;
	DWORD last = GetTickCount();
	char wbuf[64];
	fixang spin_h0;
	if (!t) return 0;
	if (Args[t + 1] && Args[t + 1][0] != '-') model = atoi(Args[t + 1]);
	if (model < 0 || model >= N_polygon_models) model = 0;
	ang.p = ang.b = 0; ang.h = 0x6000;	/* three-quarter view */
	if ((t = FindArg("-qpviewdist")) != 0 && Args[t + 1]) dist_scale = (fix)(atof(Args[t + 1]) * 65536.0);	/* x the default distance */
	if ((t = FindArg("-qpviewpitch")) != 0 && Args[t + 1]) ang.p = (fixang)(atof(Args[t + 1]) * 65536.0 / 360.0);	/* degrees */
	if ((t = FindArg("-qpviewheading")) != 0 && Args[t + 1]) ang.h = (fixang)(atof(Args[t + 1]) * 65536.0 / 360.0);
	spin_h0 = ang.h;
	gr_set_current_canvas(NULL);
	gr_palette_load(gr_palette);
	key_flush();
	for (;;) {
		vms_vector vpos = ZERO_VECTOR, pos = ZERO_VECTOR;
		vms_matrix vorient = IDENTITY_MATRIX, orient;
		polymodel *po = &Polygon_models[model];
		DWORD now = GetTickCount();
		fix ft = (fix)((now - last) * 65536 / 1000);
		int k, q0, b0;
		double tx0;
		last = now;
		if (ft > F1_0 / 4) ft = F1_0 / 4;
		/* input */
		while ((k = key_inkey()) != 0) {
			switch (k) {
			case KEY_ESC: return 1;
			case KEY_PAGEUP: model = (model + N_polygon_models - 1) % N_polygon_models; break;
			case KEY_PAGEDOWN: model = (model + 1) % N_polygon_models; break;
			case KEY_HOME: if (Player_ship) model = Player_ship->model_num; break;
			case KEY_R: ang.p = ang.b = 0; ang.h = 0x6000; dist_scale = F1_0; break;
			case KEY_SPACEBAR: spinning = !spinning; break;
			case KEY_I: qp_interp_c = !qp_interp_c; break;
			case KEY_F: qp_obj_fast = !qp_obj_fast; break;
			case KEY_S: qp_sow_on = !qp_sow_on; break;
			}
		}
		if (keyd_pressed[KEY_LEFT]) ang.h -= (fixang)fixmul(ft, 0x4000);
		if (keyd_pressed[KEY_RIGHT]) ang.h += (fixang)fixmul(ft, 0x4000);
		if (keyd_pressed[KEY_UP]) ang.p -= (fixang)fixmul(ft, 0x4000);
		if (keyd_pressed[KEY_DOWN]) ang.p += (fixang)fixmul(ft, 0x4000);
		if (keyd_pressed[KEY_Q]) ang.b -= (fixang)fixmul(ft, 0x4000);
		if (keyd_pressed[KEY_E]) ang.b += (fixang)fixmul(ft, 0x4000);
		if (keyd_pressed[KEY_EQUAL] || keyd_pressed[KEY_PADPLUS]) { dist_scale -= fixmul(ft, dist_scale); if (dist_scale < F1_0 / 8) dist_scale = F1_0 / 8; }
		if (keyd_pressed[KEY_MINUS] || keyd_pressed[KEY_PADMINUS]) { dist_scale += fixmul(ft, dist_scale); if (dist_scale > F1_0 * 16) dist_scale = F1_0 * 16; }
		if (spinning) ang.h += (fixang)fixmul(ft, 0x2000);
		if (spin) { ang.h = (fixang)(spin_h0 + frames * 0x2000); if (frames >= 9) return 1; }
		/* the model, as the briefing draws it (POLYOBJ.C draw_model_picture) */
		gr_set_current_canvas(NULL);
		qp_clear_3d_canvas();
		g3_start_frame();
		g3_set_view_matrix(&vpos, &vorient, 0x9000);
		pos.z = fixmul(	/* DEFAULT_VIEW_DIST 0x60000 at BASE_MODEL_SIZE 0x28000 (POLYOBJ.C) */
			po->rad ? fixmuldiv(0x60000, po->rad, 0x28000) : 0x60000, dist_scale);
		vm_angles_2_matrix(&orient, &ang);
		q0 = Nvd.qpatches; b0 = Nvd.bpatches; tx0 = Nvd.texels;
		draw_polygon_model(&pos, &orient, NULL, model, 0, F1_0, NULL, NULL);
		g3_end_frame();
		/* the info lines (2D layer) */
		gr_set_curfont(GAME_FONT);
		gr_set_fontcolor(BM_XRGB(0, 31, 0), -1);
		gr_printf(2, 2, "model %d/%d %s", model, N_polygon_models, who(model, wbuf));
		gr_printf(2, 10, "%d submodels  qtex %d  btex %d  texels %.0f", po->n_models, Nvd.qpatches - q0, Nvd.bpatches - b0, Nvd.texels - tx0);
		gr_printf(2, 18, "interp %s  robot fast path %s  SOW %s (S)", qp_interp_c ? "C" : "asm", qp_obj_fast ? "on" : "off", qp_sow_on ? "on" : "off");
		gr_printf(2, 190, "arrows QE turn +- zoom PgUp/Dn model Home ship S sow Esc quit");
		qp_nv_frame();
		frames++;
	}
}
