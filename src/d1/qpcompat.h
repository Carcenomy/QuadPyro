/* qpcompat.h: force-included (/FI) into every Parallax source file in the VC6 build.
   Watcom/DOS names the game code uses that VC6 lacks. Platform only: nothing here changes what the
   game computes. Implementations are in qpcompat.c. */
#ifndef QPCOMPAT_H
#define QPCOMPAT_H

/* 16-bit / DOS extender keywords (BIOS headers timer.h, dpmi.h, INFERNO.C): flat model, no meaning */
#define far
#define _far
#define __far
#define near
#define _near
#define __near
#define huge
#define interrupt
#define __interrupt
#define _interrupt
#define __loadds
#define _loadds

/* Watcom errno.h */
#define EZERO 0

/* DOS register calls (video BIOS, DOS version, controller sense vectors, CD-ROM, DPMI): no DOS here.
   int386/int386x do nothing but log the call, so each probe that fires shows up and gets a decision. */
struct DWORDREGS { unsigned int eax, ebx, ecx, edx, esi, edi, cflag; };
struct WORDREGS { unsigned short ax, _1, bx, _2, cx, _3, dx, _4, si, _5, di, _6; unsigned int cflag; };
struct BYTEREGS { unsigned char al, ah, _1, _2, bl, bh, _3, _4, cl, ch, _5, _6, dl, dh, _7, _8; };
union REGS { struct DWORDREGS x; struct WORDREGS w; struct BYTEREGS h; };
struct SREGS { unsigned short es, cs, ss, ds, fs, gs; };
int int386(int intno, union REGS *in, union REGS *out);
int int386x(int intno, union REGS *in, union REGS *out, struct SREGS *seg);

/* DOS critical-error handler (INFERNO.C) */
#define _HARDERR_IGNORE 0
#define _HARDERR_RETRY 1
#define _HARDERR_ABORT 2
#define _HARDERR_FAIL 3
void _harderr(void *handler);

/* DOS directory search (missions, demos, pilot files), on FindFirstFile */
#define _A_NORMAL 0x00
#define _A_RDONLY 0x01
#define _A_HIDDEN 0x02
#define _A_SYSTEM 0x04
#define _A_VOLID 0x08
#define _A_SUBDIR 0x10
#define _A_ARCH 0x20
struct find_t {
	char reserved[21];
	char attrib;
	unsigned short wr_time, wr_date;
	unsigned long size;
	char name[13];
	void *qp_handle;	/* ours: the FindFirstFile handle */
};
unsigned _dos_findfirst(const char *path, unsigned attr, struct find_t *f);
unsigned _dos_findnext(struct find_t *f);
unsigned _dos_findclose(struct find_t *f);

/* Watcom's rand(): the ANSI C example generator (verified against Open Watcom's clib, see
   docs/port-plan.md). MSVC's differs and gameplay depends on the sequence. */
int qp_rand(void);
void qp_srand(unsigned seed);
#define rand qp_rand
#define srand qp_srand

/* Port I/O and interrupt masking (VGA palette/registers, keyboard controller, PIT, PIC). A Win32
   process may not do these; they are no-ops here (inp reads 0). Video and input go through our own
   layers; nothing gameplay reads comes from a port. */
int qp_inp(unsigned port);
int qp_outp(unsigned port, int value);
void qp_disable(void);
void qp_enable(void);
#define inp qp_inp
#define outp qp_outp
#define _disable qp_disable
#define _enable qp_enable

/* BIOS/KEY.C's keyboard interrupt handler, as a function fed one raw set-1 scancode byte at a time
   (0xE0 / 0xE1 prefixes included) by our input layer */
void key_handler_qp(unsigned char qp_sc);
void qp_pump(void);	/* qpnv.c */

/* timedemo (qptdemo.c) */
extern int qp_timedemo_on;
char *qp_timedemo_name(void);
void qp_timedemo_end(void);
void qp_render_canvas_key(void);
void qp_nv_frame(void);	/* qpnv.c */
extern int qp_dac_flashing;	/* qpplat.c */
int qp_view_main(void);	/* qpview.c: -qpview, the model viewer */
int qp_endlevel_test(void);	/* qpexit.c: -qpendlevel */
void qp_endlevel_tick(void);
void qp_title_nv1(void);
void qp_first_start(void);
int qp_ticker(void);
int qp_credit_line(char *buf);	/* qpcredit.c: QuadPyro's credits after Parallax's */	/* qpplat.c: TICKER, the BIOS's 18.2 Hz count, from the Win32 clock */	/* qpfirst.c: game files check, DESCENT.SOW baked if missing */
void qp_mark(int b);	/* qpnv.c: frame split (GameLoop) */	/* qptitle.c: our title card (NV1 sphere) */
void qp_clear_3d_canvas(void);	/* qpover.c */
struct _grs_canvas;
void qp_model_picture(struct _grs_canvas *temp, struct _grs_canvas *dest);	/* qpover.c */
void qp_page_in(int bitmap);	/* qptdemo.c: a bitmap read from DESCENT.PIG */
struct g3s_point; struct g3s_uvl; struct _grs_bitmap;
int qp_face(int seg, int side, int slot, int nv, struct g3s_point **pl, const struct g3s_uvl *uvl_static, const struct g3s_uvl *uvl_lit,
	int tmap1, int tmap2, struct _grs_bitmap *bm);	/* qpface.c */
long qp_timedemo_frametime(void);

/* 2D/GR.C: the memory buffer that stands in for the screen of a w x h mode (qpplat.c) */
unsigned char *qp_screen_buffer(int w, int h);
void qp_show_screen(unsigned char *data);	/* (qpplat.c) */
void qp_cockpit_hole(int x, int y);	/* GAME.C init_cockpit: where gr_ibitblt puts the 3D (qpface.c) */
void qp_show_now(void);	/* GAME.C show_boxed_message: on screen at once (qpnv.c) */
void qp_thumb_grab(void);	/* STATE.C: the save thumbnail, from the screen (qpnv.c) */
void qp_thumb_put(unsigned char *dst);	/* STATE.C: into the thumbnail canvas (qpnv.c) */	/* 2D/CANVAS.C gr_show_canvas: the page on show (qpplat.c) */

#endif
