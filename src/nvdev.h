/* QuadPyro native renderer: the device. Everything the NV1 draws for us, and nothing else:
     - textured patches: QTex (9 points, quadratic) or BTex (4 corners), opaque RGB555 or cutout
       ARGB1555 (bit 15 set = opaque), texture = a power-of-two region of a texture in RAM
     - solid rectangles, solid triangles
     - the clip rectangle (the stencil every texture patch already passes through: changing it
       costs two methods, and fill outside it is free)
     - flip
   Two backends behind one interface:
     NV1  (built with /DQP_NV1, Win95 + NVLIB, 640x480x16 desktop): our own submit loops in the
          style of NVLIB's (same objects), with 16-bit FIFO free reads, 12.4 sub-pixel control
          points (free on Wub, notes 2026-11-23) and texels streamed straight from the texture
          store (no per-draw copies).
     SIM  (any PC): draws the same calls in software into an RGB555 frame, so frames can be checked
          and the NV1 workload counted without the card.
   Conventions (verified on Wub, notes/nv1-notes.md): QTex point index = col * 3 + row, col along
   texture x, row along texture y, the points lie ON the patch (Lagrange basis at 0, 1/2, 1). BTex
   corners 0 TL, 1 BL, 2 TR, 3 BR (texture space). Texels row-major, two per DWORD, first in the low
   half. */
#ifndef QP_NVDEV_H
#define QP_NVDEV_H

typedef unsigned short u16;
typedef unsigned int u32;

typedef struct {
	const u16 *p;	/* first texel of the region */
	int pitch;	/* texels per row of the image the region is in */
	int w, h;	/* powers of two, 4..256 */
	/* Indexed + lit form (ix != NULL; p unused): texel (x, y) is palette index ix[y * ixpitch + x * sx],
	   coloured pal[((l >> 16) << 8) + index] with light l = la + lb x + lc y + ld x y (16.16 fade rows),
	   computed while streaming (the CPU waits on each FIFO write anyway). cut: index 255 = transparent. */
	const unsigned char *ix;
	int ixpitch, sx;
	const u16 *pal;
	int la, lb, lc, ld, cut;
	int copy;	/* p points at a buffer the caller reuses: copied if the draw is deferred */
	/* Mapped form (map != NULL, with ix): the region is an image of indices into ix, so texel (x, y)
	   is palette index ix[map[y * ixpitch + x * sx]] (one more load while streaming). A face keeps
	   its texel map (from its uv) and a copy of its 64x64 bitmap; an animation frame only replaces
	   the bitmap copy. */
	const unsigned short *map;
	/* Stepped form (uvtex != NULL; ix/map unused): texel (x, y) is palette index
	   uvtex[((V >> 16) & vm) << sh | ((U >> 16) & um)] with U = u0 + uy y + (ux + uxy y) x (16.16 source
	   texels; V likewise): the affine walk of a bilinear uv mapping, wrapping in a small power-of-two
	   source bitmap. No per-face image at all. Light and cut as above. */
	const unsigned char *uvtex;
	int sh, um, vm, u0, v0, ux, vx, uy, vy, uxy, vxy;
} nvtexref;

typedef struct {
	/* per frame, raw counts */
	int qpatches, bpatches, apatches;	/* QTex, BTex, cutout (either shape) */
	int rects, tris, clips;
	int queued;		/* draw calls recorded while the previous flip was pending, then replayed */
	int oor;			/* patches refused: a point outside +-2040 px (the NV1 wraps them into shards) */
	double texels;			/* streamed */
	double fillpx;			/* on-screen bounding area of everything drawn, clipped (fill tracks bounding extent) */
	double submit_cyc;		/* NV1: CPU cycles inside draw calls (texel streaming, FIFO waits), RDTSC */
} nvd_stats;
double nvd_rdtsc(void);		/* CPU cycle counter (Pentium RDTSC), as a double */
extern nvd_stats Nvd;
extern unsigned long nvd_fifo_reads, nvd_fifo_full, nvd_fifo_spins, nvd_texdw;	/* NV1 texel loops, whole run (nvdev.c) */
extern double nvd_fifo_bytes, nvd_expand_cyc;
extern int nvd_expand_time;	/* -nvexpandtime */
extern long nvd_flip_seq, nvd_flip_done_seq;	/* flips issued / seen on screen (nvdev.c) */
extern double nvd_flip_done_at[16];	/* cycles when flip seq (& 15) was seen on screen */
void nvd_poll_flip(void);
extern int nvd_old_loops, nvd_loop_test;	/* -nvoldloops, -nvlooptest (nvdev.c stream_uv) */
extern long nvd_rows_fixed_light, nvd_rows_light_varies, nvd_rows_along, nvd_rows_down, nvd_loop_mismatch;

/* hw: 1 = NV1 (needs QP_NV1 build and a window), 0 = SIM. single: NV1 single-buffered (no vsync
   cap, tears; for measuring). Returns 0 on failure (and says why in quadpyro.log). */
int nvd_init(void *hwnd, int w, int h, int hw, int single);
void nvd_shutdown(void);	/* safe to call twice; also registered at exit and on crashes */
int nvd_is_hw(void);
int nvd_width(void);
int nvd_height(void);
void nvd_begin_frame(void);	/* resets Nvd */
void nvd_clip(int x0, int y0, int x1, int y1);	/* exclusive x1, y1; clamped to the screen */
void nvd_noclip(void);
void nvd_rect(int x0, int y0, int x1, int y1, unsigned rgb555);
void nvd_tri(const float p[3][2], unsigned rgb555);
/* npts 9 (QTex) or 4 (BTex); alpha 1 = cutout. Points in screen pixels. */
void nvd_patch(const nvtexref *t, const float (*pts)[2], int npts, int alpha);
void nvd_flip(void);
/* deferred submission: 0 off, 1 record while the previous flip is pending (default), 2 sim: record
   every frame and replay it at the flip (a check that replay draws the same) */
void nvd_set_queue(int mode);
/* NV1: ask for a third buffer (before nvd_init); nvd_buffers() says what was granted (2 or 3) */
void nvd_set_triple(int on);
int nvd_buffers(void);
double nvd_wait_ms(void);	/* NV1: time the last frame spent waiting for the card (flip/queue) */
/* SIM only: the current frame (RGB555), and a BMP of it */
const u16 *nvd_sim_frame(void);
int nvd_write_bmp(const char *path);

#endif
