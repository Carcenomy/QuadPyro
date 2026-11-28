/* qpplat.c: the platform under Parallax's game code on Win95 (replaces BIOS/ apart from KEY.C, the
   DOS-only parts of 2D/, and TEXMAP's interface). Ours, not Parallax's: sees real names. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <stdlib.h>

typedef long fix;

/* ---- time: Parallax's PIT-based timer_get_fixed_seconds() as QueryPerformanceCounter seconds in
   16.16 fixed point since timer_init. GAME.C computes frame time from it, unchanged. ---- */
static LARGE_INTEGER t_freq, t_base;
static int t_ok;
static void t_init(void)
{
	if (t_ok) return;
	QueryPerformanceFrequency(&t_freq);
	QueryPerformanceCounter(&t_base);
	t_ok = 1;
}
void timer_init(void) { t_init(); }
void timer_close(void) { }
void timer_set_rate(int count_val) { (void)count_val; }
void timer_set_function(void *function) { (void)function; }
fix timer_get_fixed_secondsX(void)
{
	LARGE_INTEGER n;
	t_init();
	QueryPerformanceCounter(&n);
	/* (ticks * 65536) / freq without overflow: whole seconds and remainder separately */
	{
		__int64 d = n.QuadPart - t_base.QuadPart;
		__int64 s = d / t_freq.QuadPart, r = d % t_freq.QuadPart;
		return (fix)((s << 16) + (r << 16) / t_freq.QuadPart);
	}
}
fix timer_get_fixed_seconds(void) { return timer_get_fixed_secondsX(); }
fix timer_get_approx_seconds(void) { return timer_get_fixed_secondsX(); }
void delay(int ms) { Sleep(ms); }

/* ---- ports / interrupt masking (qpcompat.h routes inp, outp, _disable, _enable here) ---- */
/* The VGA DAC (0x3c7 / 0x3c8 index, 0x3c9 data, 6-bit r, g, b): 2D/PALETTE.C loads, fades and
   flashes (gr_palette_step_up) the palette here, so it holds what a VGA would show; the NV1 renderer
   colours everything from it (qp_dac, qp_dac_gen). 0x3da: vertical retrace at 70 Hz by the clock. */
static unsigned char dac[768];
static int dac_w, dac_r;
int qp_dac_gen;
const unsigned char *qp_dac(void) { return dac; }
void qp_pump(void);	/* qpnv.c */
int qp_inp(unsigned port)
{
	switch (port) {
	case 0x3c9: { int v = dac[dac_r]; dac_r = (dac_r + 1) % 768; return v; }
	case 0x3da: {
		LARGE_INTEGER n;
		t_init();
		QueryPerformanceCounter(&n);
		qp_pump();
		return (((n.QuadPart - t_base.QuadPart) * 70 % t_freq.QuadPart) < t_freq.QuadPart / 14) ? 8 : 0;	/* in retrace ~1 ms of each 14.3 ms */
	}
	}
	return 0;
}
int qp_outp(unsigned port, int value)
{
	switch (port) {
	case 0x3c8: dac_w = (value & 255) * 3; break;
	case 0x3c7: dac_r = (value & 255) * 3; break;
	case 0x3c9:
		if (dac[dac_w] != (value & 63)) { dac[dac_w] = (unsigned char)(value & 63); qp_dac_gen++; }
		dac_w = (dac_w + 1) % 768;
		break;
	}
	return value;
}
void qp_disable(void) { }
void qp_enable(void) { }

/* ---- mouse and joystick: not present yet (DirectInput comes next); the game handles absence ---- */
int mouse_init(int enable_cyberman) { (void)enable_cyberman; return 0; }
void mouse_close(void) { }
void mouse_flush(void) { }
int mouse_get_btns(void) { return 0; }
void mouse_get_pos(int *x, int *y) { *x = *y = 0; }
void mouse_get_delta(int *dx, int *dy) { *dx = *dy = 0; }
void mouse_get_cyberman_pos(int *x, int *y) { *x = *y = 0; }
void mouse_set_pos(int x, int y) { (void)x; (void)y; }
void mouse_set_limits(int x1, int y1, int x2, int y2) { (void)x1; (void)y1; (void)x2; (void)y2; }
fix mouse_button_down_time(int b) { (void)b; return 0; }
int mouse_button_down_count(int b) { (void)b; return 0; }
int mouse_button_state(int b) { (void)b; return 0; }

int joy_init(void) { return 0; }
void joy_close(void) { }
void joy_flush(void) { }
int joy_present;
unsigned char joy_get_present_mask(void) { return 0; }
int joy_get_btns(void) { return 0; }
void joy_get_pos(int *x, int *y) { *x = *y = 0; }
int joy_get_scaled_reading(int raw, int axn) { (void)raw; (void)axn; return 0; }
void joy_get_cal_vals(int *mn, int *ce, int *mx) { int i; for (i = 0; i < 4; i++) mn[i] = ce[i] = mx[i] = 0; }
void joy_set_cal_vals(int *mn, int *ce, int *mx) { (void)mn; (void)ce; (void)mx; }
void joy_set_cen(void) { }
void joy_set_slow_reading(int flag) { (void)flag; }
void joy_set_timer_rate(int max_value) { (void)max_value; }
void joy_set_btn_values(int btn, int state, fix td, int dc, int uc) { (void)btn; (void)state; (void)td; (void)dc; (void)uc; }
int joy_get_button_state(int btn) { (void)btn; return 0; }
int joy_get_button_down_cnt(int btn) { (void)btn; return 0; }
fix joy_get_button_down_time(int btn) { (void)btn; return 0; }
unsigned char joystick_read_raw_axis(unsigned char mask, int *axis) { int i; (void)mask; for (i = 0; i < 4; i++) axis[i] = 0; return 0; }

/* ---- DPMI: flat Win32 memory; locking succeeds, real-mode services are absent ---- */
int dpmi_init(int verbose) { (void)verbose; return 1; }
int dpmi_lock_region(void *a, unsigned n) { (void)a; (void)n; return 1; }
int dpmi_unlock_region(void *a, unsigned n) { (void)a; (void)n; return 1; }
unsigned dpmi_physical_memory, dpmi_available_memory, dpmi_virtual_memory, dpmi_dos_memory;
/* INFERNO.C's check_memory() reads these before anything calls dpmi_init (DPMI.C filled them in
   its startup), so fill them at CRT start: physical RAM, available address space, and the 640K
   conventional area DOS would have offered (the game only checks it is at least 300K). */
static int __cdecl dpmi_fill(void)
{
	MEMORYSTATUS ms;
	ms.dwLength = sizeof ms;
	GlobalMemoryStatus(&ms);
	dpmi_physical_memory = (unsigned)ms.dwTotalPhys;
	dpmi_available_memory = (unsigned)ms.dwAvailVirtual;
	dpmi_virtual_memory = (unsigned)ms.dwTotalPageFile;
	dpmi_dos_memory = 600 * 1024;
	return 0;
}
#pragma data_seg(".CRT$XCU")
static int (__cdecl *dpmi_fill_ptr)(void) = dpmi_fill;
#pragma data_seg()
int dpmi_allocate_selector(void *a, int size, unsigned short *sel) { (void)a; (void)size; *sel = 0; return 1; }	/* flat: only TEXMAP asm used selectors */
int dpmi_modify_selector_limit(unsigned short sel, int size) { (void)sel; (void)size; return 1; }
int dpmi_modify_selector_base(unsigned short sel, void *a) { (void)sel; (void)a; return 1; }
void dpmi_real_int386x(unsigned char intno, void *rregs) { fprintf(stderr, "qpplat: dpmi_real_int386x(0x%02x) ignored\n", intno); (void)rregs; }

/* ---- IPX: not installed (INFERNO.C: 3 = "no network", network disabled) ---- */
int ipx_init(int socket_number, int show_address) { (void)socket_number; (void)show_address; return 3; }
int ipx_change_default_socket(unsigned short s) { (void)s; return -1; }
int ipx_get_packet_data(unsigned char *d) { (void)d; return 0; }
static unsigned char ipx_zero[10];
unsigned char *ipx_get_my_local_address(void) { return ipx_zero; }
unsigned char *ipx_get_my_server_address(void) { return ipx_zero; }
void ipx_get_local_target(unsigned char *s, unsigned char *n, unsigned char *t) { (void)s; (void)n; memset(t, 0, 6); }
void ipx_send_broadcast_packet_data(unsigned char *d, int n) { (void)d; (void)n; }
void ipx_send_packet_data(unsigned char *d, int n, unsigned char *a, unsigned char *b, unsigned char *c) { (void)d; (void)n; (void)a; (void)b; (void)c; }
void ipx_send_internetwork_packet_data(unsigned char *d, int n, unsigned char *s, unsigned char *a) { (void)d; (void)n; (void)s; (void)a; }
void ipx_read_user_file(char *f) { (void)f; }
void ipx_read_network_file(char *f) { (void)f; }

/* ---- DOS drive services ---- */
struct qp_diskfree { unsigned total_clusters, avail_clusters, sectors_per_cluster, bytes_per_sector; };
void _dos_getdrive(unsigned *drive) { char d[MAX_PATH]; GetCurrentDirectoryA(sizeof d, d); *drive = (unsigned)(d[0] & 0x1f); }
void _dos_setdrive(unsigned drive, unsigned *total) { (void)drive; *total = 26; }	/* CD-ROM probing only */
unsigned _dos_getdiskfree(unsigned drive, struct qp_diskfree *f)
{
	/* NEWDEMO.C sizes the demo it may record from this. Win95's GetDiskFreeSpace caps at 2 GB,
	   which is ample. */
	char root[4] = "A:\\";
	DWORD spc, bps, fc, tc;
	root[0] = (char)('A' + drive - 1);
	if (!GetDiskFreeSpaceA(drive ? root : NULL, &spc, &bps, &fc, &tc)) return 1;
	f->total_clusters = tc; f->avail_clusters = fc; f->sectors_per_cluster = spc; f->bytes_per_sector = bps;
	return 0;
}
/* FVI.C asks for 1K of stack before recursing (Int3 is a no-op in release); Win32 stacks are 1 MB */
unsigned stackavail(void) { return 0x10000; }

/* ---- VGA / VESA / mode X hardware (2D/VESA.ASM, MODEX.ASM): our canvases are memory; the NV1
   presents them. None of these is reached with linear canvases; log if one is. ---- */
static void hw(const char *n) { static int k; if (k++ < 32) fprintf(stderr, "qpplat: %s ignored\n", n); }
unsigned char *_A0000;
int gr_init_A0000(void) { return 0; }
/* VESA 640x400, 640x480, 800x600 (256 colours) are offered; GR.C maps them onto memory buffers */
int gr_vesa_checkmode(int m) { return (m == 0x100 || m == 0x101 || m == 0x103) ? 0 : 1; }
int gr_vesa_setmodea(int m) { return gr_vesa_checkmode(m); }
void gr_vesa_setpage(int p) { (void)p; hw("gr_vesa_setpage"); }
void gr_vesa_incpage(void) { hw("gr_vesa_incpage"); }
void gr_vesa_setstart(int x, int y) { (void)x; (void)y; hw("gr_vesa_setstart"); }
void gr_vesa_setlogical(int w) { (void)w; hw("gr_vesa_setlogical"); }
void gr_vesa_scanline(int x1, int x2, int y, int c) { (void)x1; (void)x2; (void)y; (void)c; hw("gr_vesa_scanline"); }
void gr_vesa_pixel(int c, unsigned a) { (void)c; (void)a; hw("gr_vesa_pixel"); }
void gr_vesa_bitmap(void *s, void *d, int x, int y) { (void)s; (void)d; (void)x; (void)y; hw("gr_vesa_bitmap"); }
/* mode X modes (SM_320x200U..SM_376x564U): returns w << 16 | h as MODEX.ASM did */
int gr_modex_setmode(int m)
{
	static const short wh[13][2] = { {320,200}, {320,200}, {320,240}, {360,200}, {360,240}, {376,282}, {320,400},
		{320,480}, {360,400}, {360,480}, {360,360}, {376,308}, {376,564} };
	if (m < 1 || m > 12) return 0;
	return (wh[m][0] << 16) | wh[m][1];
}
void gr_modex_setplane(int p) { (void)p; hw("gr_modex_setplane"); }
void gr_modex_setstart(int x, int y, int w) { (void)x; (void)y; (void)w; hw("gr_modex_setstart"); }
void gr_modex_uscanline(int x1, int x2, int y, int c) { (void)x1; (void)x2; (void)y; (void)c; hw("gr_modex_uscanline"); }
int gr_modex_line(void) { hw("gr_modex_line"); return 0; }
void gr_sync_display(void)	/* wait for the next 70 Hz retrace (fades take their real time), taking messages */
{
	LARGE_INTEGER n;
	__int64 tick, now;
	t_init();
	QueryPerformanceCounter(&n);
	tick = (n.QuadPart - t_base.QuadPart) * 70 / t_freq.QuadPart;
	do {
		qp_pump();
		QueryPerformanceCounter(&n);
		now = (n.QuadPart - t_base.QuadPart) * 70 / t_freq.QuadPart;
		if (now == tick) Sleep(1);
	} while (now == tick);
}

/* ---- the screen: one memory buffer, the size of the current mode. The presenter (NV1) reads it
   with the palette PALETTE.C loaded (gr_current_pal / qp_palette_hook). ---- */
static unsigned char qp_screen[1024 * 768];
int qp_screen_w, qp_screen_h;
unsigned char *qp_screen_base(void) { return qp_screen; }
unsigned char *qp_screen_buffer(int w, int h)
{
	qp_screen_w = w; qp_screen_h = h;
	memset(qp_screen, 0, (size_t)w * h);
	return qp_screen;
}

/* ---- defined nowhere in the released source; RENDER.C fills it, LASER.C (homing) reads it ---- */
short Ordered_rendered_object_list[50];	/* MAX_RENDERED_OBJECTS */

/* ---- TEXMAP interface (TEXMAP.H): the NV1 renderer's seam. Globals as NTMAP.C defined them;
   the drawers are filled in by the NV1 bridge. ---- */
int Interpolation_method = 0;
int Lighting_on;
int Current_seg_depth;
int Max_perspective_depth;
int Max_linear_depth;
void init_interface_vars_to_assembler(void) { }

/* ---- crash report: exception code and address on stderr (look the address up in d1game.map).
   The NV1 build's handler also closes the NV1 (NvClose on every exit path). ---- */
void qp_nv_crash_close(void);
static LONG WINAPI qp_crash(EXCEPTION_POINTERS *e)
{
	CONTEXT *c = e->ContextRecord;
	fprintf(stderr, "qpplat: CRASH code=%08lx eip=%08lx eax=%08lx ebx=%08lx ecx=%08lx edx=%08lx esi=%08lx edi=%08lx esp=%08lx\n",
		e->ExceptionRecord->ExceptionCode, c->Eip, c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Esp);
	{
		DWORD *sp = (DWORD *)c->Esp;
		int i;
		fprintf(stderr, "qpplat: stack");
		for (i = 0; i < 24 && !IsBadReadPtr(sp + i, 4); i++) fprintf(stderr, " %08lx", sp[i]);
		fprintf(stderr, "\n");
	}
	fflush(stderr);
	qp_nv_crash_close();	/* NvClose on every exit path */
	return EXCEPTION_EXECUTE_HANDLER;
}
static int __cdecl crash_install(void)
{
	/* no console (the NV1 exe is a GUI-subsystem program): notes always go to d1err.log */
	int console = GetStdHandle(STD_ERROR_HANDLE) != NULL && GetStdHandle(STD_ERROR_HANDLE) != INVALID_HANDLE_VALUE;
	if ((!console || strstr(GetCommandLineA(), "-errlog")) && freopen("d1err.log", "w", stderr))
		setvbuf(stderr, NULL, _IONBF, 0);
	SetUnhandledExceptionFilter(qp_crash);
	return 0;
}
#pragma data_seg(".CRT$XCU")
static int (__cdecl *crash_install_ptr)(void) = crash_install;
#pragma data_seg()

/* ---- watchdog: with QP_WATCH=n in the environment, every n seconds suspend the main thread and
   print its EIP and top of stack (where is it spinning?). Diagnostics only. ---- */
static HANDLE watch_main;
static DWORD WINAPI watch_thread(void *arg)
{
	int n = (int)(INT_PTR)arg;
	for (;;) {
		CONTEXT c;
		Sleep(n * 1000);
		SuspendThread(watch_main);
		c.ContextFlags = CONTEXT_FULL;
		if (GetThreadContext(watch_main, &c)) {
			DWORD *sp = (DWORD *)c.Esp;
			int i;
			fprintf(stderr, "qpwatch eip=%08lx stack", c.Eip);
			for (i = 0; i < 32 && !IsBadReadPtr(sp + i, 4); i++) fprintf(stderr, " %08lx", sp[i]);
			fprintf(stderr, "\n");
			fflush(stderr);
		}
		ResumeThread(watch_main);
	}
}
static int __cdecl watch_install(void)
{
	char *e = getenv("QP_WATCH");
	if (e && atoi(e) > 0) {
		DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &watch_main, 0, FALSE, DUPLICATE_SAME_ACCESS);
		CreateThread(NULL, 0, watch_thread, (void *)(INT_PTR)atoi(e), 0, NULL);
	}
	return 0;
}
#pragma data_seg(".CRT$XCU")
static int (__cdecl *watch_install_ptr)(void) = watch_install;
#pragma data_seg()
