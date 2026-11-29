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
/* QuadPyro: Descent 1 data loaders. Derived from the Parallax source (non-commercial licence):
   COPYRIGHT 1993-1998 PARALLAX SOFTWARE CORPORATION. Formats: docs/formats.md. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "data.h"

static int rd_i32(const ubyte *p) { return (int)(p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24)); }
static int rd_u16(const ubyte *p) { return p[0] | (p[1] << 8); }
static int rd_s16(const ubyte *p) { return (short)(p[0] | (p[1] << 8)); }
static vec3 rd_vec(const ubyte *p) { return v3(FIX2D(rd_i32(p)), FIX2D(rd_i32(p + 4)), FIX2D(rd_i32(p + 8))); }

static ubyte *load_file(const char *path, int *size)
{
	FILE *f = fopen(path, "rb");
	ubyte *d;
	long n;
	if (!f) return NULL;
	fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
	d = (ubyte *)qp_alloc(n + 1);
	if (fread(d, 1, n, f) != (size_t)n) { fclose(f); free(d); return NULL; }
	fclose(f);
	*size = (int)n;
	return d;
}

/* ---------------- HOG ---------------- */
#define MAX_HOGFILES 250
static struct { char name[13]; int size, offset; } hogdir[MAX_HOGFILES];
static int hog_n;
static ubyte *hog_data;
static int hog_size;

int hog_open(const char *path)
{
	int p;
	hog_data = load_file(path, &hog_size);
	if (!hog_data || hog_size < 3 || memcmp(hog_data, "DHF", 3)) { qp_log("hog: cannot read %s\n", path); return 0; }
	for (p = 3, hog_n = 0; p + 17 <= hog_size && hog_n < MAX_HOGFILES; hog_n++) {
		memcpy(hogdir[hog_n].name, hog_data + p, 13);
		hogdir[hog_n].name[12] = 0;
		hogdir[hog_n].size = rd_i32(hog_data + p + 13);
		hogdir[hog_n].offset = p + 17;
		p += 17 + hogdir[hog_n].size;
	}
	qp_log("hog: %s, %d bytes, %d files\n", path, hog_size, hog_n);
	return 1;
}

ubyte *hog_load(const char *name, int *size)
{
	int i;
	for (i = 0; i < hog_n; i++)
		if (!_stricmp(hogdir[i].name, name)) {
			ubyte *d = (ubyte *)qp_alloc(hogdir[i].size + 1);
			memcpy(d, hog_data + hogdir[i].offset, hogdir[i].size);
			if (size) *size = hogdir[i].size;
			return d;
		}
	qp_log("hog: %s not found\n", name);
	return NULL;
}

void hog_list(void)
{
	int i;
	for (i = 0; i < hog_n; i++) qp_log("  %-13s %8d\n", hogdir[i].name, hogdir[i].size);
}

/* ---------------- .txb ---------------- */
static ubyte rol1(ubyte c) { return (ubyte)((c << 1) | (c >> 7)); }
char *txb_decode(const ubyte *data, int size)
{
	char *t = (char *)qp_alloc(size + 1);
	int i;
	for (i = 0; i < size; i++)	/* newlines are stored as-is */
		t[i] = data[i] == '\n' ? '\n' : (char)rol1((ubyte)(rol1(data[i]) ^ 0xD3));
	t[size] = 0;
	return t;
}

/* ---------------- palette ---------------- */
ubyte qp_palette[768];
ubyte qp_fade[GR_FADE_LEVELS * 256];
unsigned qp_rgb[256];

int pal_load(void)
{
	int n, i;
	ubyte *d = hog_load("palette.256", &n);
	if (!d || n < 768 + GR_FADE_LEVELS * 256) { qp_log("palette.256 missing or short\n"); return 0; }
	memcpy(qp_palette, d, 768);
	memcpy(qp_fade, d + 768, GR_FADE_LEVELS * 256);
	free(d);
	for (i = 0; i < 256; i++) {	/* 6-bit to 8-bit: c * 255 / 63 */
		int r = qp_palette[i * 3] * 255 / 63, g = qp_palette[i * 3 + 1] * 255 / 63, b = qp_palette[i * 3 + 2] * 255 / 63;
		qp_rgb[i] = (r << 16) | (g << 8) | b;
	}
	return 1;
}

/* gr_find_closest_color: least squared distance over the palette (the original also caches
   results and skips nothing else; colours 254/255 are included as in the original) */
/* 2D/PALETTE.C gr_find_closest_color: searches 0..253 only ("we dont want to check the transparent
   color"). Searching 254/255 too made bright texels transparent (Earth's northern hemisphere). */
int pal_closest(int r, int g, int b)
{
	int i, best = 0, bestv = 0x7fffffff;
	for (i = 0; i < 254; i++) {
		int dr = qp_palette[i * 3] - r, dg = qp_palette[i * 3 + 1] - g, db = qp_palette[i * 3 + 2] - b;
		int v = dr * dr + dg * dg + db * db;
		if (v < bestv) { bestv = v; best = i; if (!v) break; }
	}
	return best;
}

/* ---------------- IFF PBM ---------------- */
int iff_load(const char *hogname, qbitmap *bm, int remap)
{
	int size, p, w = 0, h = 0, comp = 0, mask = 0, trans = -1, have_cmap = 0, i;
	ubyte *d = hog_load(hogname, &size), cmap[768], xlat[256];
	memset(bm, 0, sizeof(*bm));
	if (!d) return 0;
	if (size < 12 || memcmp(d, "FORM", 4)) { qp_log("iff %s: not FORM\n", hogname); free(d); return 0; }
	if (memcmp(d + 8, "PBM ", 4)) { qp_log("iff %s: %.4s unsupported (PBM only)\n", hogname, d + 8); free(d); return 0; }
	for (p = 12; p + 8 <= size; ) {
		int len = (d[p + 4] << 24) | (d[p + 5] << 16) | (d[p + 6] << 8) | d[p + 7];
		const ubyte *c = d + p + 8;
		if (!memcmp(d + p, "BMHD", 4)) {
			w = (c[0] << 8) | c[1]; h = (c[2] << 8) | c[3];
			mask = c[9]; comp = c[10]; trans = (c[12] << 8) | c[13];
			bm->w = w; bm->h = h;
			bm->data = (ubyte *)qp_alloc(w * h);
		} else if (!memcmp(d + p, "CMAP", 4)) {
			for (i = 0; i < len && i < 768; i++) cmap[i] = (ubyte)(c[i] >> 2);	/* to 0..63 */
			have_cmap = 1;
		} else if (!memcmp(d + p, "BODY", 4) && bm->data) {
			int rowbytes = (w + 1) & ~1, x, y, q = 0;
			ubyte *row = (ubyte *)qp_alloc(rowbytes);
			if (mask == 1) qp_log("iff %s: masked PBM unsupported\n", hogname);
			for (y = 0; y < h; y++) {
				if (comp == 0) { memcpy(row, c + q, rowbytes); q += rowbytes; }
				else for (x = 0; x < rowbytes && q < len; ) {	/* ByteRun1 */
					signed char n = (signed char)c[q++];
					if (n >= 0) { int k = n + 1; while (k-- && x < rowbytes) row[x++] = c[q++]; }
					else if (n >= -127) { int k = -n + 1; ubyte v = c[q++]; while (k-- && x < rowbytes) row[x++] = v; }
				}
				memcpy(bm->data + y * w, row, w);
			}
			free(row);
		}
		p += 8 + ((len + 1) & ~1);
	}
	free(d);
	if (!bm->data) { qp_log("iff %s: no BMHD/BODY\n", hogname); return 0; }
	if (!remap) { qp_log("iff %s: PBM %dx%d raw\n", hogname, w, h); return 1; }
	/* gr_remap_bitmap_good: each colour to the closest game palette entry; transparent -> 255 */
	for (i = 0; i < 256; i++) xlat[i] = have_cmap ? (ubyte)pal_closest(cmap[i * 3], cmap[i * 3 + 1], cmap[i * 3 + 2]) : (ubyte)i;
	if (trans >= 0 && trans < 256) xlat[trans] = 255;
	for (i = 0; i < w * h; i++) bm->data[i] = xlat[bm->data[i]];
	if (trans >= 0 && trans < 256) bm->flags |= BM_FLAG_TRANSPARENT;
	qp_log("iff %s: PBM %dx%d comp %d transparent %d\n", hogname, w, h, comp, trans);
	return 1;
}

/* ---------------- PIG ---------------- */
qpig Pig;
static ubyte *pig_data;
static int pig_size, pig_bmstart;
typedef struct { char name[9]; int w, h, flags, avg, dflags; int offset; qbitmap bm; int loaded; } pigbm;
static pigbm *pig_bms;

/* on-disk sizes (1-byte packing; tools/probe/structsize.bat) */
#define SZ_TMAP_INFO 26
#define SZ_VCLIP 82
#define SZ_ECLIP 130
#define SZ_WCLIP 66
#define SZ_ROBOT_INFO 486
#define SZ_JOINTPOS 8
#define SZ_WEAPON_INFO 115
#define SZ_POWERUP_INFO 16
#define SZ_POLYMODEL 734
#define SZ_PLAYER_SHIP 132

int pig_open(const char *path)
{
	int p, i, k, pigdata_start, hdr, nb, ns;
	const ubyte *m;
	pig_data = load_file(path, &pig_size);
	if (!pig_data) { qp_log("pig: cannot read %s\n", path); return 0; }
	pigdata_start = rd_i32(pig_data);
	p = 4;
	/* bm_read_all */
	Pig.num_textures = rd_i32(pig_data + p); p += 4;
	for (i = 0; i < MAX_TEXTURES; i++) Pig.textures[i] = (unsigned short)rd_u16(pig_data + p + i * 2);
	p += MAX_TEXTURES * 2 + MAX_TEXTURES * SZ_TMAP_INFO;
	p += 250 + 250;							/* Sounds, AltSounds */
	p += 4;								/* Num_vclips (reads 0 in this PIG) */
	for (i = 0; i < VCLIP_MAXNUM; i++) {				/* Vclip[] */
		const ubyte *v = pig_data + p + i * SZ_VCLIP;
		qvclip *c = &Pig.vclips[i];
		c->play_time = FIX2D(rd_i32(v)); c->num_frames = rd_i32(v + 4); c->frame_time = FIX2D(rd_i32(v + 8));
		c->flags = rd_i32(v + 12); c->sound_num = rd_s16(v + 16);
		for (k = 0; k < VCLIP_MAX_FRAMES; k++) c->frames[k] = (unsigned short)rd_u16(v + 18 + k * 2);
		c->light_value = FIX2D(rd_i32(v + 78));
	}
	p += VCLIP_MAXNUM * SZ_VCLIP;
	p += 4 + 60 * SZ_ECLIP;						/* Num_effects, Effects */
	p += 4 + 30 * SZ_WCLIP;						/* Num_wall_anims, WallAnims */
	p += 4 + 30 * SZ_ROBOT_INFO;					/* N_robot_types, Robot_info */
	p += 4 + 600 * SZ_JOINTPOS;					/* N_robot_joints, Robot_joints */
	p += 4 + 30 * SZ_WEAPON_INFO;					/* N_weapon_types, Weapon_info */
	p += 4 + 29 * SZ_POWERUP_INFO;					/* N_powerup_types, Powerup_info */
	Pig.n_polymodels = rd_i32(pig_data + p); p += 4;
	if (Pig.n_polymodels < 0 || Pig.n_polymodels > MAX_POLYGON_MODELS) { qp_log("pig: bad polymodel count %d\n", Pig.n_polymodels); return 0; }
	for (i = 0; i < Pig.n_polymodels; i++, p += SZ_POLYMODEL) {	/* polymodel, LIB/POLYOBJ.H field order */
		qpolymodel *pm = &Pig.models[i];
		m = pig_data + p;
		pm->n_models = rd_i32(m); pm->data_size = rd_i32(m + 4);	/* +8: model_data pointer */
		for (k = 0; k < MAX_SUBMODELS; k++) {
			pm->submodel_ptrs[k] = rd_i32(m + 12 + k * 4);
			pm->submodel_offsets[k] = rd_vec(m + 52 + k * 12);
			pm->submodel_parents[k] = m[452 + k];		/* after offsets, norms, pnts (12 each), rads (4) */
		}
		pm->mins = rd_vec(m + 702); pm->maxs = rd_vec(m + 714);	/* after submodel mins/maxs */
		pm->rad = FIX2D(rd_i32(m + 726));
		pm->n_textures = m[730]; pm->first_texture = rd_u16(m + 731);
	}
	for (i = 0; i < Pig.n_polymodels; i++) {
		qpolymodel *pm = &Pig.models[i];
		pm->data = (ubyte *)qp_alloc(pm->data_size);
		memcpy(pm->data, pig_data + p, pm->data_size);
		p += pm->data_size;
	}
	p += 80 * 2;							/* Gauges */
	p += MAX_POLYGON_MODELS * 4 * 2;				/* Dying_modelnums, Dead_modelnums */
	for (i = 0; i < MAX_OBJ_BITMAPS; i++) Pig.obj_bitmaps[i] = (unsigned short)rd_u16(pig_data + p + i * 2);
	p += MAX_OBJ_BITMAPS * 2;
	for (i = 0; i < MAX_OBJ_BITMAPS; i++) Pig.obj_bitmap_ptrs[i] = (unsigned short)rd_u16(pig_data + p + i * 2);
	p += MAX_OBJ_BITMAPS * 2;
	Pig.player_ship_model = rd_i32(pig_data + p); p += SZ_PLAYER_SHIP;
	Pig.num_cockpits = rd_i32(pig_data + p); p += 4;
	for (i = 0; i < 4; i++) Pig.cockpit_bitmaps[i] = (unsigned short)rd_u16(pig_data + p + i * 2);	/* cockpit_bitmap[N_COCKPIT_BITMAPS] */
	p += 4 * 2;
	p += 250 + 250;							/* Sounds, AltSounds again */
	p += 4 + 100 + 100 + 100 * 4;					/* Num_total_object_types, ObjType, ObjId, ObjStrength */
	p += 4;								/* First_multi_bitmap_num */
	p += 4 + 4 * 12 * 2;						/* N_controlcen_guns, gun points, gun dirs */
	Pig.exit_model = rd_i32(pig_data + p); p += 4;
	Pig.destroyed_exit_model = rd_i32(pig_data + p); p += 4;
	if (p + 1800 * 2 != pigdata_start) {
		qp_log("pig: tables end at %d, expected %d (format mismatch)\n", p + 1800 * 2, pigdata_start);
		return 0;
	}
	/* bitmap and sound headers */
	nb = rd_i32(pig_data + pigdata_start); ns = rd_i32(pig_data + pigdata_start + 4);
	Pig.n_bitmaps = nb; Pig.n_sounds = ns;
	hdr = nb * 17 + ns * 20;
	pig_bmstart = pigdata_start + 8 + hdr;
	pig_bms = (pigbm *)qp_alloc((nb + 1) * sizeof(pigbm));
	for (i = 0; i < nb; i++) {
		const ubyte *b = pig_data + pigdata_start + 8 + i * 17;
		pigbm *e = &pig_bms[i + 1];
		memcpy(e->name, b, 8); e->name[8] = 0;
		e->dflags = b[8];
		e->w = b[9] + ((b[8] & 0x80) ? 256 : 0);	/* DBM_FLAG_LARGE = 128 */
		e->h = b[10]; e->flags = b[11]; e->avg = b[12];
		e->offset = rd_i32(b + 13);
	}
	qp_log("pig: %s, %d textures, %d polymodels (ship %d, exit %d/%d), %d bitmaps, %d sounds\n", path,
		Pig.num_textures, Pig.n_polymodels, Pig.player_ship_model, Pig.exit_model, Pig.destroyed_exit_model, nb, ns);
	return 1;
}

const char *pig_bitmap_name(int index)
{
	return (index >= 1 && index <= Pig.n_bitmaps) ? pig_bms[index].name : "?";
}

const qbitmap *pig_bitmap(int index)
{
	pigbm *e;
	const ubyte *src;
	if (index < 1 || index > Pig.n_bitmaps) return NULL;
	e = &pig_bms[index];
	if (e->loaded) return &e->bm;
	e->loaded = 1;
	e->bm.w = e->w; e->bm.h = e->h; e->bm.flags = e->flags; e->bm.avg = e->avg;
	e->bm.data = (ubyte *)qp_alloc(e->w * e->h);
	src = pig_data + pig_bmstart + e->offset;
	if (e->flags & BM_FLAG_RLE) {	/* int size, ubyte row lengths[h], rows (2D/RLE.C: 0xE0 ends a row, 0xE1..0xFF = run) */
		const ubyte *row = src + 4 + e->h;
		int y;
		for (y = 0; y < e->h; y++) {
			const ubyte *s = row;
			ubyte *dst = e->bm.data + y * e->w;
			int x = 0;
			while (x < e->w) {
				ubyte c = *s++;
				if (c == 0xE0) break;
				if ((c & 0xE0) == 0xE0) { int n = c & 0x1F; ubyte v = *s++; while (n-- && x < e->w) dst[x++] = v; }
				else dst[x++] = c;
			}
			row += src[4 + y];
		}
	} else
		memcpy(e->bm.data, src, e->w * e->h);
	return &e->bm;
}

const qbitmap *model_texture(const qpolymodel *pm, int i)
{
	int k = pm->first_texture + i;
	if (k < 0 || k >= MAX_OBJ_BITMAPS) return NULL;
	return pig_bitmap(Pig.obj_bitmaps[Pig.obj_bitmap_ptrs[k]]);
}

/* ---------------- mine ---------------- */
qmine Mine;
const ubyte Side_to_verts[6][4] = {
	{ 7, 6, 2, 3 },	/* left */
	{ 0, 4, 7, 3 },	/* top */
	{ 0, 1, 5, 4 },	/* right */
	{ 2, 6, 5, 1 },	/* bottom */
	{ 4, 5, 6, 7 },	/* back */
	{ 3, 2, 1, 0 },	/* front */
};

int mine_load(const char *rdlname)
{
	int size, p, i, s, k, mineofs;
	ubyte *d = hog_load(rdlname, &size), bit_mask;
	if (!d) return 0;
	if (memcmp(d, "LVLP", 4)) { qp_log("mine %s: bad signature\n", rdlname); free(d); return 0; }	/* 'PLVL' as an int */
	mineofs = rd_i32(d + 8);
	p = mineofs;
	if (d[p] != 0) qp_log("mine %s: compiled version %d (expected 0)\n", rdlname, d[p]);
	p += 1;
	Mine.num_vertices = rd_u16(d + p); Mine.num_segments = rd_u16(d + p + 2); p += 4;
	Mine.vertices = (vec3 *)qp_alloc(Mine.num_vertices * sizeof(vec3));
	Mine.segments = (qsegment *)qp_alloc(Mine.num_segments * sizeof(qsegment));
	for (i = 0; i < Mine.num_vertices; i++, p += 12) Mine.vertices[i] = rd_vec(d + p);
	for (i = 0; i < Mine.num_segments; i++) {
		qsegment *sg = &Mine.segments[i];
		bit_mask = d[p++];
		for (s = 0; s < 6; s++)
			if (bit_mask & (1 << s)) { sg->children[s] = (short)rd_s16(d + p); p += 2; }
			else sg->children[s] = -1;
		for (k = 0; k < 8; k++, p += 2) sg->verts[k] = (short)rd_s16(d + p);
		if (bit_mask & (1 << 6)) { sg->special = d[p]; p += 4; }	/* special, matcen_num, value */
		sg->static_light = FIX2D(rd_u16(d + p) << 4); p += 2;
		bit_mask = d[p++];
		for (s = 0; s < 6; s++) {
			if (bit_mask & (1 << s)) { sg->sides[s].wall_num = d[p] == 255 ? -1 : d[p]; p++; }
			else sg->sides[s].wall_num = -1;
		}
		for (s = 0; s < 6; s++) {
			qside *sd = &sg->sides[s];
			if (sg->children[s] == -1 || sd->wall_num != -1) {
				int t = rd_u16(d + p); p += 2;
				sd->tmap_num = t & 0x7fff;
				if (t & 0x8000) { sd->tmap_num2 = rd_s16(d + p); p += 2; } else sd->tmap_num2 = 0;
				for (k = 0; k < 4; k++, p += 6) {
					sd->uvls[k].u = FIX2D(rd_s16(d + p) << 5);
					sd->uvls[k].v = FIX2D(rd_s16(d + p + 2) << 5);
					sd->uvls[k].l = FIX2D(rd_u16(d + p + 4) << 1);
				}
			}
		}
	}
	qp_log("mine %s: %d vertices, %d segments, mine data %d..%d of %d (game data at %d)\n", rdlname,
		Mine.num_vertices, Mine.num_segments, mineofs, p, size, rd_i32(d + 12));
	k = rd_i32(d + 12) == p;
	free(d);
	if (!k) qp_log("mine %s: WARNING mine data did not end where the game data starts\n", rdlname);
	return 1;
}

/* ---- game data ---- */
qgamedata Game;

int game_load(const char *rdlname)
{
	int size, g, p, i, ver, obj_off, obj_n, walls_off, walls_n, walls_sz, trig_n;
	ubyte *d = hog_load(rdlname, &size);
	if (!d) return 0;
	g = rd_i32(d + 12);
	if (rd_u16(d + g) != 0x6705) { qp_log("game %s: bad signature\n", rdlname); free(d); return 0; }
	ver = rd_u16(d + g + 2);
	p = g + 8 + 15;	/* signature, version, sizeof, mine_filename[15] */
	/* level, player off/sizeof, objects off/n/sizeof, walls off/n/sizeof, doors, triggers, links, control, matcen */
	obj_off = rd_i32(d + p + 12); obj_n = rd_i32(d + p + 16);
	walls_off = rd_i32(d + p + 24); walls_n = rd_i32(d + p + 28); walls_sz = rd_i32(d + p + 32);
	trig_n = rd_i32(d + p + 52);
	Game.num_objects = obj_n; Game.num_walls = walls_n; Game.num_triggers = trig_n;
	Game.objects = (qlevobj *)qp_alloc((obj_n + 1) * sizeof(qlevobj));
	Game.walls = (qwall *)qp_alloc((walls_n + 1) * sizeof(qwall));
	for (p = obj_off, i = 0; i < obj_n; i++) {	/* read_object */
		qlevobj *o = &Game.objects[i];
		o->type = d[p]; o->id = d[p + 1]; o->control_type = d[p + 2]; o->movement_type = d[p + 3];
		o->render_type = d[p + 4]; o->flags = d[p + 5]; o->segnum = rd_s16(d + p + 6);
		o->pos = rd_vec(d + p + 8);
		o->orient.rvec = rd_vec(d + p + 20); o->orient.uvec = rd_vec(d + p + 32); o->orient.fvec = rd_vec(d + p + 44);
		o->size = FIX2D(rd_i32(d + p + 56));
		p += 56 + 4 + 4 + 12 + 3;	/* size, shields, last_pos, contains type/id/count */
		o->model = o->vclip = -1;
		switch (o->movement_type) {
		case 1: p += 12 * 2 + 4 * 3 + 12 * 2 + 2 + 2; break;	/* MT_PHYSICS */
		case 3: p += 12; break;					/* MT_SPINNING */
		case 0: break;
		default: qp_log("game %s: object %d movement type %d unknown\n", rdlname, i, o->movement_type); free(d); return 0;
		}
		switch (o->control_type) {
		case 1: p += 1 + 11 + 2 * 6; break;			/* CT_AI: behavior, flags[MAX_AI_FLAGS 11], 6 shorts */
		case 2: p += 4 + 4 + 2; break;				/* CT_EXPLOSION */
		case 9: p += 2 + 2 + 4; break;				/* CT_WEAPON */
		case 14: p += 4; break;					/* CT_LIGHT */
		case 13: if (ver >= 25) p += 4; break;			/* CT_POWERUP count */
		case 0: case 4: case 5: case 12: case 16: break;	/* CT_NONE, FLYING, SLEW, DEBRIS, CNTRLCEN */
		default: qp_log("game %s: object %d control type %d unknown\n", rdlname, i, o->control_type); free(d); return 0;
		}
		switch (o->render_type) {
		case 0: case 3: break;					/* RT_NONE, RT_LASER */
		case 1: case 6:						/* RT_POLYOBJ, RT_MORPH */
			o->model = rd_i32(d + p);
			p += 4 + 10 * 6 + 4 + 4;			/* model, anim_angles[10], subobj_flags, tmap_override */
			break;
		case 2: case 4: case 5: case 7:			/* vclip types */
			o->vclip = rd_i32(d + p);
			p += 4 + 4 + 1;
			break;
		default: qp_log("game %s: object %d render type %d unknown\n", rdlname, i, o->render_type); free(d); return 0;
		}
	}
	if (p != walls_off) qp_log("game %s: WARNING objects end at %d, walls start at %d\n", rdlname, p, walls_off);
	for (i = 0; i < walls_n; i++) {	/* struct wall, 24 bytes (version >= 20) */
		const ubyte *w = d + walls_off + i * walls_sz;
		qwall *x = &Game.walls[i];
		x->segnum = rd_i32(w); x->sidenum = rd_i32(w + 4); x->hps = FIX2D(rd_i32(w + 8)); x->linked_wall = rd_i32(w + 12);
		x->type = w[16]; x->flags = w[17]; x->state = w[18]; x->trigger = (signed char)w[19]; x->clip_num = (signed char)w[20]; x->keys = w[21];
	}
	qp_log("game %s: version %d, %d objects (end %s), %d walls, %d triggers\n", rdlname, ver, obj_n,
		p == walls_off ? "matches walls offset" : "MISMATCH", walls_n, trig_n);
	free(d);
	return p == walls_off;
}

vec3 side_center(int seg, int side)
{
	const qsegment *sg = &Mine.segments[seg];
	vec3 c = v3(0, 0, 0);
	int v;
	for (v = 0; v < 4; v++) c = vadd(c, Mine.vertices[sg->verts[Side_to_verts[side][v]]]);
	return vscale(c, 0.25);
}

vec3 segment_center(int seg)
{
	const qsegment *sg = &Mine.segments[seg];
	vec3 c = v3(0, 0, 0);
	int v;
	for (v = 0; v < 8; v++) c = vadd(c, Mine.vertices[sg->verts[v]]);
	return vscale(c, 0.125);
}

mat3 segment_orient(int seg)
{
	vec3 f = vsub(side_center(seg, WBACK), side_center(seg, WFRONT));
	vec3 u = vsub(side_center(seg, WTOP), side_center(seg, WBOTTOM));
	return vector_2_matrix(f, &u, NULL);
}
