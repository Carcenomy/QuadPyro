/* QuadPyro stand-in viewer (GDI, any PC).
   quadpyro [-hog path] [-pig path] [-level N] [-size WxH] [-view NAME] [-dump file.bmp]
            [-play DIR [-every N]] [-dt SECONDS] [-cockpit full|none] [-quirk] [-nocull]
   -view: out, lookback, planet, high, tunnel, level (fixed cameras; -dump renders one and exits).
   -play DIR: runs the end-level sequence on the fixed time step (-dt, default 1/30 s) and writes
   every Nth frame to DIR\seq_NNNNN.bmp, then exits; seq.log there lists time and state per frame.
   -bench: timedemo of the end-level sequence for a software baseline (Wub): every frame on the fixed
   time step is rendered and shown as fast as possible: DirectDraw fullscreen (8-bit palettised at
   the render size, else 640x480x8 or x16 scaled; present.c, ddraw.log), or with -gdi (or if
   DirectDraw fails) a 640x480 GDI popup. Render (software) and present are timed per state with QueryPerformanceCounter and written to
   results\<computer>\quadpyro_bench_<W>x<H>_<stamp>.log next to the exe. Esc aborts.
   Native NV1 renderer (nr.c): -nv1 (qpnv1.exe on the card) or -nvsim (software simulation of the NV1's
   patches), with -bench (timedemo, results\<computer>\quadpyro_nv1_*.log), -play DIR (sim frames),
   or a fixed -view (sim, -dump file.bmp). Tuning: -dens texels/px (0.5), -ratio depth (1.5), -grow px
   (0.5), -flat px (0.4), -curvedeg deg (20), -nocurves, -noskyclear, -nostreamlight (stored lit copies instead of lighting while streaming), -single (NV1 single-buffered).
   -quirk: copy the original's software-renderer quirks (terrain light averaging, every-other-vertex
   dynamic light). Keys: P plays the sequence in real time, arrows turn, W/S/A/D/R/F move, Q/E roll,
   1-6 fixed views, X toggles the destroyed exit, C toggles the cockpit, F12 dumps, Esc quits. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "endseq.h"
#include "segs.h"
#include "present.h"
#include "nmain.h"
#include "nvdev.h"

#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)	/* not in the VC6 headers */
#endif

static sw_view vw;
static qscene sc;
static qscene_opts opts = { 0, 1 };
static qendseq_opts eopts = { CM_FULL_COCKPIT, 0, 1 };
static vec3 cam_pos;
static mat3 cam_orient;
static int view_mode;	/* 0 exterior, 1 mine, 2 sequence */
static int playing;
static const char *view_names[] = { "out", "lookback", "planet", "high", "tunnel", "level" };
static char status[256];

static void set_view(int v)
{
	vec3 out = vnorm(vsub(sc.mine_side_exit_point, sc.mine_exit_point)), up = sc.surface_orient.uvec, f;
	switch (v) {
	default:
	case 0: cam_pos = sc.mine_exit_point; f = out; view_mode = 0; break;
	case 1: cam_pos = vscale_add(vscale_add(sc.mine_side_exit_point, out, 160.0), up, 50.0); f = vsub(sc.mine_exit_point, cam_pos); view_mode = 0; break;
	case 2: cam_pos = vscale_add(sc.mine_side_exit_point, up, 30.0); f = vsub(sc.satellite_pos, cam_pos); view_mode = 0; break;
	case 3: cam_pos = vscale_add(vscale_add(sc.mine_side_exit_point, out, -100.0), up, 400.0); f = vsub(vscale_add(sc.mine_side_exit_point, out, 250.0), cam_pos); view_mode = 0; break;
	case 4: cam_pos = vscale_add(sc.mine_exit_point, out, -60.0); f = out; up = sc.mine_exit_orient.uvec; view_mode = 1; break;
	case 5: {	/* the level from the player start, with its robots, powerups and reactor */
		int st = objects_from_level();
		if (st >= 0) { cam_pos = Objects[st].pos; f = Objects[st].orient.fvec; up = Objects[st].orient.uvec; Objects[st].type = OBJ_NONE; }
		else { cam_pos = sc.mine_exit_point; f = out; }
		view_mode = 1;
		break;
	}
	}
	if (v == 4) objects_from_level();
	cam_orient = vector_2_matrix(f, &up, NULL);
}

static void render(void)
{
	if (view_mode == 2) {
		endseq_render(&vw, &sc, &opts, &eopts);
		sprintf(status, "QuadPyro  t=%.2f %-10s polys %3d drawn %3d segs %2d pixels %6d | tex polys %3d verts %4d texels %6.0f lit-varied %3d",
			endseq_time(), endseq_state_name(), vw.polys, vw.polys_drawn, N_render_segs, vw.pixels, vw.tpolys, vw.tverts, vw.tex_needed, vw.tvaried);
		return;
	}
	sw_set_window(&vw, 0, 0, vw.w, vw.h);
	sw_set_camera(&vw, cam_pos, &cam_orient, 1.0);
	if (view_mode == 0) {
		qrender_opts ro;
		ro.flash_scale = 1; ro.headlight = 0; ro.light_quirk = eopts.light_quirk; ro.max_segs = QP_EXT_MINE_SEGS;
		render_external_scene(&vw, &sc, &opts, &ro);
	}
	else {
		qrender_opts ro;
		int s = find_point_seg(cam_pos, sc.exit_seg);
		objects_set_time(GetTickCount() / 1000.0);
		ro.flash_scale = 1; ro.headlight = eopts.headlight; ro.light_quirk = eopts.light_quirk; ro.max_segs = 0;
		sw_clear(&vw, pal_closest(0, 0, 0));
		if (s >= 0) render_mine(&vw, s, &ro);
	}
	sprintf(status, "QuadPyro stand-in  %dx%d  polys %d drawn %d  pixels %d  pos %.0f %.0f %.0f",
		vw.w, vw.h, vw.polys, vw.polys_drawn, vw.pixels, cam_pos.x, cam_pos.y, cam_pos.z);
}

static void turn(double pitch, double head, double bank)	/* small rotations about the view axes */
{
	vec3 f = cam_orient.fvec, u = cam_orient.uvec, r = cam_orient.rvec;
	f = vnorm(vadd(f, vadd(vscale(u, -pitch), vscale(r, head))));
	u = vnorm(vadd(u, vscale(r, -bank)));
	cam_orient = vector_2_matrix(f, &u, NULL);
}

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	switch (msg) {
	case WM_KEYDOWN: {
		double step = 10.0, ang = 0.03;
		if (view_mode == 2 && wp != 'P' && wp != 'C' && wp != VK_ESCAPE && wp != VK_F12) { view_mode = 1; playing = 0; }
		switch (wp) {
		case VK_ESCAPE: PostQuitMessage(0); return 0;
		case VK_LEFT: turn(0, -ang, 0); break;
		case VK_RIGHT: turn(0, ang, 0); break;
		case VK_UP: turn(-ang, 0, 0); break;
		case VK_DOWN: turn(ang, 0, 0); break;
		case 'W': cam_pos = vscale_add(cam_pos, cam_orient.fvec, step); break;
		case 'S': cam_pos = vscale_add(cam_pos, cam_orient.fvec, -step); break;
		case 'A': cam_pos = vscale_add(cam_pos, cam_orient.rvec, -step); break;
		case 'D': cam_pos = vscale_add(cam_pos, cam_orient.rvec, step); break;
		case 'R': cam_pos = vscale_add(cam_pos, cam_orient.uvec, step); break;
		case 'F': cam_pos = vscale_add(cam_pos, cam_orient.uvec, -step); break;
		case 'Q': turn(0, 0, -ang); break;
		case 'E': turn(0, 0, ang); break;
		case 'X': sc.mine_destroyed ^= 1; break;
		case 'C': eopts.cockpit_mode = eopts.cockpit_mode == CM_FULL_COCKPIT ? CM_FULL_SCREEN : CM_FULL_COCKPIT; break;
		case 'P': if (endseq_start(&sc)) { view_mode = 2; playing = 1; } break;
		case VK_F12: sw_write_bmp(&vw, "quadpyro.bmp"); break;
		default: if (wp >= '1' && wp <= '6') set_view((int)(wp - '1')); else return 0;
		}
		render();
		SetWindowTextA(h, status);
		InvalidateRect(h, NULL, FALSE);
		return 0;
	}
	case WM_PAINT: {
		PAINTSTRUCT ps;
		RECT rc;
		HDC dc = BeginPaint(h, &ps);
		GetClientRect(h, &rc);
		qp_gdi_blit(dc, 0, 0, rc.right, rc.bottom, &vw);
		EndPaint(h, &ps);
		return 0;
	}
	case WM_DESTROY: PostQuitMessage(0); return 0;
	}
	return DefWindowProcA(h, msg, wp, lp);
}

static int open_data(const char *hog, const char *pig)
{
	static const char *dirs[] = { "", "..\\..\\refs\\descent-data\\", "..\\refs\\descent-data\\", "..\\..\\..\\refs\\descent-data\\" };
	char a[MAX_PATH], b[MAX_PATH];
	int i;
	if (hog && pig) return hog_open(hog) && pig_open(pig);
	for (i = 0; i < 4; i++) {
		sprintf(a, "%sDESCENT.HOG", dirs[i]); sprintf(b, "%sDESCENT.PIG", dirs[i]);
		if (GetFileAttributesA(a) != INVALID_FILE_ATTRIBUTES && GetFileAttributesA(b) != INVALID_FILE_ATTRIBUTES)
			return hog_open(a) && pig_open(b);
	}
	return 0;
}

static int play_to_dir(const char *dir, int every, double dt)
{
	char path[MAX_PATH];
	FILE *log;
	int frame = 0, written = 0, last_state = -1;
	sprintf(path, "%s\\seq.log", dir);
	log = fopen(path, "w");
	if (!endseq_start(&sc)) { fprintf(stderr, "no exit sequence for this level (see quadpyro.log)\n"); return 1; }
	view_mode = 2;
	for (;;) {
		int more;
		if (frame % every == 0 || endseq_state() != last_state) {
			render();
			sprintf(path, "%s\\seq_%05d.bmp", dir, frame);
			sw_write_bmp(&vw, path);
			written++;
			if (log) fprintf(log, "%05d %s\n", frame, status);
		}
		last_state = endseq_state();
		more = endseq_frame(&sc, dt);
		frame++;
		if (!more || frame > 60 * 60 * 5) break;
	}
	if (log) { fprintf(log, "end after %d frames (%.2f s), %d written\n", frame, frame * dt, written); fclose(log); }
	printf("sequence: %d frames (%.2f s at dt %.4f), %d written to %s\n", frame, frame * dt, dt, written, dir);
	return 0;
}

static double qpc_ms(void)
{
	static LARGE_INTEGER f;
	LARGE_INTEGER c;
	if (!f.QuadPart) QueryPerformanceFrequency(&f);
	QueryPerformanceCounter(&c);
	return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}

static LRESULT CALLBACK bench_wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	if (msg == WM_KEYDOWN && wp == VK_ESCAPE) { PostQuitMessage(0); return 0; }
	if (msg == WM_PAINT) { PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps); return 0; }
	return DefWindowProcA(h, msg, wp, lp);
}

/* -bench: see the header. Software baseline for the NV1 backend to beat. */
static int bench(double dt, int want_dd)
{
	enum { NS = 8 };
	double rms[NS], pms[NS], mx[NS], texels[NS], polys[NS], t0, t1, t2, tstart, tend, ttot = 0, rtot = 0, ptot = 0;
	int nfr[NS], frame = 0, aborted = 0, k;
	char host[64], dir[MAX_PATH], path[MAX_PATH];
	DWORD hl = sizeof(host);
	SYSTEMTIME st;
	WNDCLASSA wc;
	HWND hw;
	FILE *f;
	MSG msg;
	for (k = 0; k < NS; k++) { rms[k] = pms[k] = mx[k] = texels[k] = polys[k] = 0; nfr[k] = 0; }
	if (!GetComputerNameA(host, &hl)) strcpy(host, "UNKNOWN");
	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = bench_wndproc; wc.hInstance = GetModuleHandle(NULL); wc.lpszClassName = "QuadPyroBench";
	wc.hCursor = NULL; wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
	RegisterClassA(&wc);
	hw = CreateWindowA("QuadPyroBench", "QuadPyro bench", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, NULL, NULL, wc.hInstance, NULL);
	if (!hw) { fprintf(stderr, "bench: no window\n"); return 1; }
	ShowCursor(FALSE);
	SetFocus(hw);
	qp_present_init(hw, vw.w, vw.h, want_dd);
	if (!endseq_start(&sc)) { qp_present_shutdown(); fprintf(stderr, "no exit sequence for this level (see quadpyro.log)\n"); return 1; }
	view_mode = 2;
	tstart = qpc_ms();
	for (;;) {
		int more, s = endseq_state();
		while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
			if (msg.message == WM_QUIT) aborted = 1;
			TranslateMessage(&msg); DispatchMessageA(&msg);
		}
		if (aborted) break;
		if (s < 0 || s >= NS) s = 0;
		t0 = qpc_ms();
		render();
		t1 = qpc_ms();
		qp_present(hw, &vw);
		t2 = qpc_ms();
		nfr[s]++; rms[s] += t1 - t0; pms[s] += t2 - t1;
		if (t2 - t0 > mx[s]) mx[s] = t2 - t0;
		texels[s] += vw.tex_needed; polys[s] += vw.tpolys;
		more = endseq_frame(&sc, dt);
		frame++;
		if (!more || frame > 60 * 60 * 5) break;
	}
	tend = qpc_ms();
	qp_present_shutdown();
	ShowCursor(TRUE);
	DestroyWindow(hw);
	CreateDirectoryA("results", NULL);
	sprintf(dir, "results\\%s", host);
	CreateDirectoryA(dir, NULL);
	GetLocalTime(&st);
	sprintf(path, "%s\\quadpyro_bench_%dx%d_%04d%02d%02d-%02d%02d%02d.log", dir, vw.w, vw.h,
		st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
	f = fopen(path, "w");
	if (!f) f = stdout;
	fprintf(f, "quadpyro -bench host=%s render=%dx%d present=\"%s\" dt=%.4f cockpit=%s quirk=%d build=%s %s%s\n",
		host, vw.w, vw.h, qp_present_desc(), dt, eopts.cockpit_mode == CM_FULL_COCKPIT ? "full" : "none", opts.light_quirk, __DATE__, __TIME__,
		aborted ? " ABORTED" : "");
	fprintf(f, "state        frames  fps     frame_ms render_ms present_ms max_ms  texpolys texels\n");
	for (k = 0; k < NS; k++) {
		double n = nfr[k], fr;
		if (!nfr[k]) continue;
		fr = (rms[k] + pms[k]) / n;
		fprintf(f, "%-12s %6d  %6.2f  %8.2f %9.2f %10.2f %7.1f %8.1f %7.0f\n", k == 0 ? "off" :
			k == EL_FLYTHROUGH ? "flythrough" : k == EL_LOOKBACK ? "lookback" : k == EL_OUTSIDE ? "outside" :
			k == EL_STOPPED ? "stopped" : k == EL_PANNING ? "panning" : k == EL_CHASING ? "chasing" : "?",
			nfr[k], fr > 0 ? 1000.0 / fr : 0.0, fr, rms[k] / n, pms[k] / n, mx[k], polys[k] / n, texels[k] / n);
		rtot += rms[k]; ptot += pms[k];
	}
	ttot = tend - tstart;
	fprintf(f, "total        %6d  %6.2f  (wall %.2f s; render %.2f ms/frame, present %.2f ms/frame; sequence %.2f s of game time)\n",
		frame, ttot > 0 ? frame * 1000.0 / ttot : 0.0, ttot / 1000.0, frame ? rtot / frame : 0.0, frame ? ptot / frame : 0.0, frame * dt);
	if (f != stdout) { fclose(f); printf("bench: %s\n", path); }
	return aborted ? 2 : 0;
}

int main(int argc, char **argv)
{
	const char *hog = NULL, *pig = NULL, *dump = NULL, *playdir = NULL;
	int dobench = 0, want_dd = 1, native = 0, single = 0;
	nr_opts no;
	int level = 1, w = 320, h = 200, v = 1, i, every = 15;
	double dt = 1.0 / 30;
	char rdl[16];
	nr_defaults(&no);
	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-nvsim")) native = 1;
		else if (!strcmp(argv[i], "-nv1")) native = 2;
		else if (!strcmp(argv[i], "-single")) single = 1;
		else if (!strcmp(argv[i], "-dens") && i + 1 < argc) no.density = atof(argv[++i]);
		else if (!strcmp(argv[i], "-ratio") && i + 1 < argc) no.depth_ratio = atof(argv[++i]);
		else if (!strcmp(argv[i], "-grow") && i + 1 < argc) no.grow = atof(argv[++i]);
		else if (!strcmp(argv[i], "-flat") && i + 1 < argc) no.flat_px = atof(argv[++i]);
		else if (!strcmp(argv[i], "-curvedeg") && i + 1 < argc) no.curve_deg = atof(argv[++i]);
		else if (!strcmp(argv[i], "-nocurves")) no.curves = 0;
		else if (!strcmp(argv[i], "-noskyclear")) no.sky_clear = 0;
		else if (!strcmp(argv[i], "-nostreamlight")) no.streamlight = 0;
		else if (!strcmp(argv[i], "-noqueue")) nvd_set_queue(0);
		else if (!strcmp(argv[i], "-triple")) nvd_set_triple(1);
		else if (!strcmp(argv[i], "-simqueue")) nvd_set_queue(2);
		else if (!strcmp(argv[i], "-hog") && i + 1 < argc) hog = argv[++i];
		else if (!strcmp(argv[i], "-pig") && i + 1 < argc) pig = argv[++i];
		else if (!strcmp(argv[i], "-level") && i + 1 < argc) level = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-size") && i + 1 < argc) sscanf(argv[++i], "%dx%d", &w, &h);
		else if (!strcmp(argv[i], "-dump") && i + 1 < argc) dump = argv[++i];
		else if (!strcmp(argv[i], "-play") && i + 1 < argc) playdir = argv[++i];
		else if (!strcmp(argv[i], "-every") && i + 1 < argc) every = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-dt") && i + 1 < argc) dt = atof(argv[++i]);
		else if (!strcmp(argv[i], "-cockpit") && i + 1 < argc) eopts.cockpit_mode = !_stricmp(argv[++i], "none") ? CM_FULL_SCREEN : CM_FULL_COCKPIT;
		else if (!strcmp(argv[i], "-bench")) dobench = 1;
		else if (!strcmp(argv[i], "-gdi")) want_dd = 0;
		else if (!strcmp(argv[i], "-quirk")) opts.light_quirk = eopts.light_quirk = 1;
		else if (!strcmp(argv[i], "-nocull")) opts.cull_terrain = 0;
		else if (!strcmp(argv[i], "-view") && i + 1 < argc) {
			int k;
			++i;
			for (k = 0; k < 6; k++) if (!_stricmp(argv[i], view_names[k])) v = k;
		}
	}
	if (every < 1) every = 1;
	if (dt <= 0) dt = 1.0 / 30;
	if (!open_data(hog, pig)) { fprintf(stderr, "cannot open DESCENT.HOG / DESCENT.PIG (see quadpyro.log)\n"); return 1; }
	if (!pal_load()) return 1;
	sprintf(rdl, "level%02d.rdl", level);
	if (!mine_load(rdl)) { fprintf(stderr, "cannot load %s\n", rdl); return 1; }
	if (!game_load(rdl)) fprintf(stderr, "warning: %s game data did not load cleanly (see quadpyro.log)\n", rdl);
	if (!scene_load(&sc, level, &opts)) { fprintf(stderr, "cannot load the exit scene (see quadpyro.log)\n"); return 1; }
	sw_init(&vw, w, h);
	if (native) {	/* the NV1 renderer (nr.c): -nv1 on the card, -nvsim in software */
		if (dobench) return native_bench(&sc, &eopts, &no, native == 2, single, dt);
		if (playdir) return native_play(&sc, &eopts, &no, playdir, every, dt);
		set_view(v);
		return native_dump(&sc, cam_pos, &cam_orient, view_mode == 0, &no, dump ? dump : "nv_view.bmp");
	}
	if (playdir) return play_to_dir(playdir, every, dt);
	if (dobench) return bench(dt, want_dd);
	set_view(v);
	render();
	if (dump) {
		int ok = sw_write_bmp(&vw, dump);
		printf("%s -> %s\n", status, ok ? dump : "WRITE FAILED");
		qp_log("%s\n", status);
		return ok ? 0 : 1;
	}
	{
		WNDCLASSA wc;
		HWND hw;
		MSG msg;
		RECT r;
		DWORD last = GetTickCount();
		double acc = 0;
		memset(&wc, 0, sizeof(wc));
		wc.lpfnWndProc = wndproc; wc.hInstance = GetModuleHandle(NULL); wc.lpszClassName = "QuadPyro";
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		RegisterClassA(&wc);
		r.left = 0; r.top = 0; r.right = 640; r.bottom = 480;
		AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
		hw = CreateWindowA("QuadPyro", status, WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
			r.right - r.left, r.bottom - r.top, NULL, NULL, wc.hInstance, NULL);
		for (;;) {
			if (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
				if (msg.message == WM_QUIT) break;
				TranslateMessage(&msg); DispatchMessageA(&msg);
				continue;
			}
			if (playing) {	/* real time, fixed steps */
				DWORD now = GetTickCount();
				acc += (now - last) / 1000.0;
				last = now;
				while (acc >= dt && playing) { acc -= dt; if (!endseq_frame(&sc, dt)) playing = 0; }
				render();
				SetWindowTextA(hw, status);
				InvalidateRect(hw, NULL, FALSE);
				UpdateWindow(hw);
			} else {
				last = GetTickCount(); acc = 0;
				WaitMessage();
			}
		}
	}
	return 0;
}
