/* QuadPyro test switch -qpendlevel: straight into level 1 (no menu, no pilot prompt), and after a
   second of play the ship is put at the level's exit trigger and Parallax's end-level sequence starts,
   as SWITCH.C does when the player flies into it. For timing and screenshots of the exit scene (a demo
   can't hold it: recording stops when the sequence starts). Gameplay code is Parallax's; this only
   moves the player once, in a test run. */
#include <stdio.h>
#include "inferno.h"
#include "game.h"
#include "object.h"
#include "gameseg.h"
#include "wall.h"
#include "switch.h"
#include "endlevel.h"
#include "args.h"
#include "player.h"



int qp_endlevel_test(void) { return FindArg("-qpendlevel") != 0; }

void qp_endlevel_tick(void)	/* GameLoop, each frame */
{
	static int frames, done;
	int w;
	if (done || !qp_endlevel_test() || ++frames < 20) return;
	done = 1;
	for (w = 0; w < Num_walls; w++) {
		int t = Walls[w].trigger;
		if (t >= 0 && (Triggers[t].flags & TRIGGER_EXIT)) {
			vms_vector c, s, d;
			segment *sp = &Segments[Walls[w].segnum];
			compute_segment_center(&c, sp);
			compute_center_point_on_side(&s, sp, Walls[w].sidenum);
			vm_vec_sub(&d, &s, &c);
			ConsoleObject->pos = c;
			vm_vec_sub(&ConsoleObject->last_pos, &c, &d);	/* find_exit_side goes by the direction of travel */
			vm_vector_2_matrix(&ConsoleObject->orient, &d, NULL, NULL);
			obj_relink(ConsoleObject - Objects, Walls[w].segnum);
			fprintf(stderr, "qpexit: exit trigger on segment %d side %d: end-level sequence\n", Walls[w].segnum, Walls[w].sidenum);
			start_endlevel_sequence();
			return;
		}
	}
	fprintf(stderr, "qpexit: no exit trigger in this level\n");
}
