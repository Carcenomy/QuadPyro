#ifndef QP_ENDSEQ_H
#define QP_ENDSEQ_H
#include "scene.h"
#include "render.h"
/* The end-of-level sequence (MAIN/ENDLEVEL.C): fly through the exit tunnel, look back, burst out,
   watch the mine blow, chase the ship to the station. Runs on a fixed time step. */
enum { EL_OFF = 0, EL_FLYTHROUGH, EL_LOOKBACK, EL_OUTSIDE, EL_STOPPED, EL_PANNING, EL_CHASING };
enum { CM_FULL_COCKPIT = 0, CM_REAR_VIEW, CM_STATUS_BAR, CM_FULL_SCREEN, CM_LETTERBOX };
typedef struct {
	int cockpit_mode;	/* the player's mode during the tunnel; the original switches to letterbox at the look-back */
	int light_quirk;
	int headlight;
} qendseq_opts;
int endseq_start(qscene *sc);			/* 0 if the level has no usable exit tunnel */
int endseq_frame(qscene *sc, double dt);	/* 0 when the sequence has finished */
void endseq_render(sw_view *vw, qscene *sc, const qscene_opts *so, const qendseq_opts *eo);
/* what the current frame shows (endseq_render's camera and mode), for other renderers */
typedef struct {
	int state, mode;		/* EL_*, CM_* */
	vec3 eye;
	mat3 view;
	int viewer_seg;
	const qobj *player;
	const qobj *ext_expl;		/* the mine blast, or NULL */
	const qobj *viewer;	/* the object the camera rides (the player in the tunnel) */
} qendview;
void endseq_view(qendview *ev, const qendseq_opts *eo);
int endseq_state(void);
const char *endseq_state_name(void);
double endseq_time(void);
#endif
