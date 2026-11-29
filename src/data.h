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
/* QuadPyro: Descent 1 data loaders. Formats and their sources in the original Parallax code:
   docs/formats.md. Everything is little-endian and read byte by byte (no struct overlays). */
#ifndef QP_DATA_H
#define QP_DATA_H

#include "qp.h"

/* ---- HOG (CFILE/CFILE.C) ---- */
int hog_open(const char *path);				/* 0 on failure */
ubyte *hog_load(const char *name, int *size);		/* malloc'd copy, case-insensitive name; NULL if absent */
void hog_list(void);					/* to the log */

/* ---- .txb text (MAIN/TEXT.C): decoded copy, NUL-terminated ---- */
char *txb_decode(const ubyte *data, int size);

/* ---- palette.256 (2D/PALETTE.C): 768 bytes 0..63, then the fade table ---- */
#define GR_FADE_LEVELS 34
extern ubyte qp_palette[768];				/* 0..63 */
extern ubyte qp_fade[GR_FADE_LEVELS * 256];
extern unsigned qp_rgb[256];				/* 0x00RRGGBB, scaled to 0..255 */
int pal_load(void);
int pal_closest(int r, int g, int b);			/* 0..63 components; gr_find_closest_color */

/* ---- bitmaps ---- */
typedef struct {
	int w, h;
	ubyte *data;	/* w*h palette indices, row-major */
	int flags;	/* BM_FLAG_* */
	int avg;
} qbitmap;
#define BM_FLAG_TRANSPARENT		1
#define BM_FLAG_SUPER_TRANSPARENT	2
#define BM_FLAG_NO_LIGHTING		4
#define BM_FLAG_RLE			8

/* IFF PBM (IFF/IFF.C). Remapped to the game palette like gr_remap_bitmap_good; the file's own
   transparent colour becomes 255. */
int iff_load(const char *hogname, qbitmap *bm, int remap);	/* remap 0: raw indices (height maps) */

/* ---- PIG (MAIN/PIGGY.C, MAIN/BM.C) ---- */
#define MAX_TEXTURES 800
#define MAX_POLYGON_MODELS 85
#define MAX_SUBMODELS 10
#define MAX_OBJ_BITMAPS 210
typedef struct {
	int n_models, data_size;
	int submodel_ptrs[MAX_SUBMODELS];
	vec3 submodel_offsets[MAX_SUBMODELS];
	int submodel_parents[MAX_SUBMODELS];
	vec3 mins, maxs;
	double rad;
	int n_textures, first_texture;
	ubyte *data;
} qpolymodel;
#define VCLIP_MAXNUM 70
#define VCLIP_MAX_FRAMES 30
#define VF_ROD 1
typedef struct {	/* MAIN/VCLIP.H */
	double play_time, frame_time, light_value;
	int num_frames, flags, sound_num;
	unsigned short frames[VCLIP_MAX_FRAMES];
} qvclip;
typedef struct {
	qvclip vclips[VCLIP_MAXNUM];
	int num_textures;
	unsigned short textures[MAX_TEXTURES];		/* bitmap index per texture (tmap_num) */
	int n_polymodels;
	qpolymodel models[MAX_POLYGON_MODELS];
	unsigned short obj_bitmaps[MAX_OBJ_BITMAPS];
	unsigned short obj_bitmap_ptrs[MAX_OBJ_BITMAPS];
	int player_ship_model;
	int num_cockpits;
	unsigned short cockpit_bitmaps[4];	/* CM_FULL_COCKPIT, CM_REAR_VIEW, CM_STATUS_BAR, (unused) */
	int exit_model, destroyed_exit_model;
	int n_bitmaps, n_sounds;
} qpig;
extern qpig Pig;
int pig_open(const char *path);
const qbitmap *pig_bitmap(int index);		/* 1-based like GameBitmaps; decoded and cached */
const char *pig_bitmap_name(int index);
const qbitmap *model_texture(const qpolymodel *pm, int i);

/* ---- compiled mine (MAIN/GAMESAVE.C load_level, MAIN/GAMEMINE.C load_mine_data_compiled_new) ---- */
typedef struct { double u, v, l; } quvl;
typedef struct {
	int wall_num;
	int tmap_num, tmap_num2;
	quvl uvls[4];
} qside;
typedef struct {
	short children[6];		/* -1 none, -2 exit */
	short verts[8];
	int special;
	double static_light;
	qside sides[6];
} qsegment;
typedef struct {
	int num_vertices, num_segments;
	vec3 *vertices;
	qsegment *segments;
} qmine;
extern qmine Mine;
extern const ubyte Side_to_verts[6][4];	/* MAIN/MGLOBAL.C (plain, unencrypted values) */
#define WLEFT 0
#define WTOP 1
#define WRIGHT 2
#define WBOTTOM 3
#define WBACK 4
#define WFRONT 5
int mine_load(const char *rdlname);

/* ---- game data (MAIN/GAMESAVE.C load_game_data, read_object) ---- */
#define OBJ_FIREBALL_T 1
#define OBJ_ROBOT 2
#define OBJ_HOSTAGE 3
#define OBJ_PLAYER_T 4
#define OBJ_POWERUP 7
#define OBJ_CNTRLCEN 9
#define RT_NONE 0
#define RT_POLYOBJ 1
#define RT_HOSTAGE 4
#define RT_POWERUP 5
#define WALL_NORMAL 0
#define WALL_BLASTABLE 1
#define WALL_DOOR 2
#define WALL_ILLUSION 3
#define WALL_OPEN 4
#define WALL_CLOSED 5
typedef struct {
	int type, id, control_type, movement_type, render_type, flags, segnum;
	vec3 pos;
	mat3 orient;
	double size;
	int model;		/* RT_POLYOBJ */
	int vclip;		/* RT_POWERUP, RT_HOSTAGE, ... */
} qlevobj;
typedef struct { int segnum, sidenum, linked_wall, type, flags, state, trigger, clip_num, keys; double hps; } qwall;
typedef struct {
	int num_objects, num_walls, num_triggers;
	qlevobj *objects;
	qwall *walls;
} qgamedata;
extern qgamedata Game;
int game_load(const char *rdlname);
vec3 segment_center(int seg);
vec3 side_center(int seg, int side);
mat3 segment_orient(int seg);		/* extract_orient_from_segment */

#endif
