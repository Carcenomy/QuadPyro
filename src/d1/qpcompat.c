/* qpcompat.c: the Watcom/DOS runtime pieces Parallax's code calls (see qpcompat.h). Platform only. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

/* this file is ours, not Parallax's: it must see the real names, not the compat macros */
#undef rand
#undef srand
struct DWORDREGS { unsigned int eax, ebx, ecx, edx, esi, edi, cflag; };
struct WORDREGS { unsigned short ax, _1, bx, _2, cx, _3, dx, _4, si, _5, di, _6; unsigned int cflag; };
struct BYTEREGS { unsigned char al, ah, _1, _2, bl, bh, _3, _4, cl, ch, _5, _6, dl, dh, _7, _8; };
union REGS { struct DWORDREGS x; struct WORDREGS w; struct BYTEREGS h; };
struct SREGS { unsigned short es, cs, ss, ds, fs, gs; };
struct find_t {
	char reserved[21];
	char attrib;
	unsigned short wr_time, wr_date;
	unsigned long size;
	char name[13];
	void *qp_handle;
};

/* ---- Watcom rand(): seed = seed * 1103515245 + 12345; (seed >> 16) & 0x7fff; seed starts at 1 ---- */
static unsigned long qp_seed = 1;
int qp_rand(void)
{
	qp_seed = qp_seed * 1103515245UL + 12345UL;
	return (int)((qp_seed >> 16) & 0x7fff);
}
void qp_srand(unsigned seed) { qp_seed = seed; }

/* ---- DOS interrupts: none here; log each one the game tries ---- */
static void log_int(const char *what, int intno, const union REGS *in)
{
	static int n;
	if (n++ < 64)
		fprintf(stderr, "qpcompat: %s(0x%02x) eax=%08x ignored\n", what, intno, in ? in->x.eax : 0);
}
int int386(int intno, union REGS *in, union REGS *out)
{
	if (intno == 0x21 && in && (in->x.eax & 0xff00) == 0x3000) {	/* DOS version: Win95's DOS is 7.0 */
		if (out != in) memset(out, 0, sizeof(*out));
		out->x.eax = 0x0007;	/* al = major 7, ah = minor 0 */
		return 0;
	}
	log_int("int386", intno, in);
	if (out && out != in) memset(out, 0, sizeof(*out));
	if (out) out->x.cflag = 1;	/* carry set: "failed", the safe answer for a probe */
	return 0;
}
int int386x(int intno, union REGS *in, union REGS *out, struct SREGS *seg)
{
	(void)seg;
	return int386(intno, in, out);
}
void _harderr(void *handler) { (void)handler; }

/* ---- DOS directory search on FindFirstFile; 8.3 names as DOS gave them ---- */
static int fill(struct find_t *f, const WIN32_FIND_DATAA *d)
{
	const char *n = d->cAlternateFileName[0] ? d->cAlternateFileName : d->cFileName;
	f->attrib = (char)(d->dwFileAttributes & 0x3f);
	f->size = d->nFileSizeLow;
	{
		FILETIME lt;
		WORD dd = 0, dt = 0;
		FileTimeToLocalFileTime(&d->ftLastWriteTime, &lt);
		FileTimeToDosDateTime(&lt, &dd, &dt);
		f->wr_date = dd; f->wr_time = dt;
	}
	strncpy(f->name, n, 12);
	f->name[12] = 0;
	return 0;
}
static int wanted(const WIN32_FIND_DATAA *d, unsigned attr)
{
	DWORD a = d->dwFileAttributes;
	if ((a & FILE_ATTRIBUTE_DIRECTORY) && !(attr & 0x10)) return 0;
	if ((a & FILE_ATTRIBUTE_HIDDEN) && !(attr & 0x02)) return 0;
	if ((a & FILE_ATTRIBUTE_SYSTEM) && !(attr & 0x04)) return 0;
	return 1;
}
unsigned _dos_findnext(struct find_t *f)
{
	WIN32_FIND_DATAA d;
	if (!f->qp_handle) return 18;	/* no more files */
	while (FindNextFileA((HANDLE)f->qp_handle, &d))
		if (wanted(&d, (unsigned char)f->reserved[0])) return (unsigned)fill(f, &d);
	FindClose((HANDLE)f->qp_handle);	/* DOS needed no close: Parallax's code never calls one */
	f->qp_handle = NULL;
	return 18;
}
unsigned _dos_findfirst(const char *path, unsigned attr, struct find_t *f)
{
	WIN32_FIND_DATAA d;
	HANDLE h = FindFirstFileA(path, &d);
	f->qp_handle = NULL;
	if (h == INVALID_HANDLE_VALUE) return 2;	/* file not found */
	f->qp_handle = h;
	if (wanted(&d, attr)) { fill(f, &d); f->reserved[0] = (char)attr; return 0; }
	f->reserved[0] = (char)attr;
	return _dos_findnext(f);
}
unsigned _dos_findclose(struct find_t *f)
{
	if (f->qp_handle) FindClose((HANDLE)f->qp_handle);
	f->qp_handle = NULL;
	return 0;
}

/* ---- DIV0 (DIV0.ASM): Descent calls div0_init(DM_ERROR) and registers no callback or saturation
   entries, so in the shipped game a divide fault uninstalled the handler and re-ran the divide, which
   then crashed. A divide fault under Windows crashes the same way (our crash handler still closes the
   NV1). No saturation is emulated because none ever happened. ---- */
int div0_num_handled_by_cblist, div0_num_handled_by_satlist, div0_num_saturated;
int div0_init(int mode) { (void)mode; return 1; }
void div0_close(void) { }
void div0_set_mode(int mode) { (void)mode; }
int div0_set_handler(void *div_addr, void *handler_addr) { (void)div_addr; (void)handler_addr; return 1; }
int div0_set_saturate(void *div_addr) { (void)div_addr; return 1; }

/* SETUP.ASM's g3_init registers g3_close (a Watcom register routine) with atexit. g3_close only
   frees the 3D lib's own state at exit, nothing the game reads; not registered here. */
int qp_wc_atexit(void *fn) { (void)fn; return 0; }
