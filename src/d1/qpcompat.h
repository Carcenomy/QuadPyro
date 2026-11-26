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

#endif
