/* QuadPyro native renderer: textures in RAM, ready to stream.
   The NV1 keeps no textures: every patch streams its texels through the FIFO, every frame, at
   ~0.108 us per RGB555 texel on Wub. So the store holds final colours (light baked in once, at the
   texel's light level through Descent's fade table), and for each texture every reduced size
   (W >> i) x (H >> j) built on first use ("rip-maps": walls seen edge-on need few texels along one
   axis and many along the other; square mips would stream up to twice the texels). Cutout textures
   are ARGB1555 with bit 15 set where opaque. */
#ifndef QP_NTEX_H
#define QP_NTEX_H
#include "nvdev.h"
#include "data.h"

#define NTEX_MAXL 9	/* 256 = 2^8 */
typedef struct {
	int w, h, lw, lh;	/* base size (powers of two, 4..256) and their log2 */
	int alpha;
	u16 *rip[NTEX_MAXL][NTEX_MAXL];	/* [i][j]: (w >> i) x (h >> j), row-major */
	/* optional: makes level (i, j) itself (owner-lit textures); else levels are box-filtered from [0][0] */
	const u16 *(*level)(void *user, int i, int j);
	void *user;
	/* optional: palette-index image (base size, row pitch idx_w) and corner light keys (quarter fade
	   rows; TL, TR, BR, BL) for lighting while streaming; nolight = full bright */
	const unsigned char *idx;
	int idx_w, nolight;
	const int *lkey;
} ntex;

extern u16 Fade555[32][256];	/* palette index at light row (0 dark .. 31 full) -> RGB555 */
extern u16 Raw555[256];		/* unlit (full bright, no fade) */
extern double Ntex_bytes;	/* memory held by all textures */
void ntex_init_palette(void);
ntex *ntex_new(int w, int h, int alpha);	/* base level allocated, uninitialised */
ntex *ntex_new_lazy(int w, int h, int alpha);	/* no level allocated: for textures with a level callback */
void ntex_free(ntex *t);
void ntex_dirty(ntex *t);	/* level 0 was rewritten: drop the reduced levels (rebuilt on demand) */
const u16 *ntex_level(ntex *t, int i, int j);	/* builds it on first use (box filter from the base) */
int pow2_at_least(double n, int lo, int hi);
int ilog2(int n);
/* a whole bitmap (sprites, the planet, model textures): resampled to powers of two (nearest),
   full bright; cached by bitmap. Transparent bitmaps come back as cutouts. */
extern int Ntex_bm_made;
ntex *ntex_of_bitmap(const qbitmap *bm);

#endif
