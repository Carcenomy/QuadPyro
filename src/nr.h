/* QuadPyro native renderer (NV1): the level 1 end sequence drawn as NV1 quadratic patches.
   Built from scratch for the NV1; the Parallax code decides WHAT is on screen and in which order
   (render list, painter's order, the sequence), not how it is drawn. See nr.c for the design. */
#ifndef QP_NR_H
#define QP_NR_H
#include "endseq.h"

typedef struct {
	double density;		/* texels per screen pixel along each axis (0.5 = Descent's 320x200 detail at 640x480) */
	double depth_ratio;	/* max far/near depth along a patch axis before that axis is split */
	double grow;		/* px each patch's edge is pushed out (covers sub-pixel cracks between neighbours) */
	double flat_px;		/* patches whose 5 midpoints lie within this of a bilinear quad go as BTex */
	int curves;		/* smooth mine panels that meet at less than curve_deg */
	double curve_deg;
	int cull_terrain;
	int streamlight;	/* 1: walls and model faces lit while their texels stream (no stored lit copies) */
	int sky_clear;		/* clear the sky each outside frame (else only where nothing else draws: never) */
} nr_opts;

typedef struct {
	int sides, side_patches, terrain_patches, model_pieces, sprites, stars;
	int splits, culled, bakes;
	int forced, dropped;	/* splits forced by the near plane / coordinate range; pieces dropped at the depth limit */
	double bake_ms;		/* texture baking done this frame (first sight of a side / model face) */
	double prof[16];	/* CPU cycles per section (NR_P_*), exclusive, not counting time inside draw calls */
} nr_stats;
extern nr_stats Nrs;
enum { NR_P_FRAME, NR_P_LIST, NR_P_LIGHT, NR_P_SIDE, NR_P_RELIGHT, NR_P_LEVEL, NR_P_MODEL, NR_P_MBAKE,
	NR_P_SPRITE, NR_P_TERRAIN, NR_P_SKY, NR_P_COCKPIT, NR_P_MPIECE, NR_P_SPLIT, NR_P_LEAF, NR_P_CULL, NR_P_N };
extern const char *const Nr_prof_names[NR_P_N];

void nr_defaults(nr_opts *o);
int nr_init(qscene *sc, const nr_opts *o);	/* after nvd_init: geometry, terrain textures, cockpit tiles */
void nr_prepare_sequence(qscene *sc, const qendseq_opts *eo, double dt);	/* after endseq_start: dry run, walls shown + models prepared */
void nr_prepare_objects(void);	/* after endseq_start: the sequence's models prepared at load */
void nr_frame(qscene *sc, const qendseq_opts *eo, const nr_opts *o);	/* draws and flips */
/* the static mine from a free camera (tools / checks): whole window, no cockpit */
void nr_frame_free(qscene *sc, vec3 eye, const mat3 *view, int outside, const nr_opts *o);

#endif
