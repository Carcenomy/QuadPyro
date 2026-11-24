/* QuadPyro stand-in viewer (GDI, any PC).
   quadpyro [-hog path] [-pig path] [-level N] [-size WxH] [-view NAME] [-dump file.bmp]
            [-play DIR [-every N]] [-dt SECONDS] [-cockpit full|none] [-quirk] [-nocull]
   -view: out, lookback, planet, high, tunnel, level (fixed cameras; -dump renders one and exits).
   -play DIR: runs the end-level sequence on the fixed time step (-dt, default 1/30 s) and writes
   every Nth frame to DIR\seq_NNNNN.bmp, then exits; seq.log there lists time and state per frame.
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
	if (view_mode == 0) render_external_scene(&vw, &sc, &opts);
	else {
		qrender_opts ro;
		int s = find_point_seg(cam_pos, sc.exit_seg);
		objects_set_time(GetTickCount() / 1000.0);
		ro.flash_scale = 1; ro.headlight = eopts.headlight; ro.light_quirk = eopts.light_quirk; ro.max_segs = 0;
		sw_clear(&vw, 0);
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
		BITMAPINFO bi;
		RECT rc;
		HDC dc = BeginPaint(h, &ps);
		GetClientRect(h, &rc);
		memset(&bi, 0, sizeof(bi));
		bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
		bi.bmiHeader.biWidth = vw.w; bi.bmiHeader.biHeight = -vw.h;
		bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
		StretchDIBits(dc, 0, 0, rc.right, rc.bottom, 0, 0, vw.w, vw.h, vw.pix, &bi, DIB_RGB_COLORS, SRCCOPY);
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

int main(int argc, char **argv)
{
	const char *hog = NULL, *pig = NULL, *dump = NULL, *playdir = NULL;
	int level = 1, w = 320, h = 200, v = 1, i, every = 15;
	double dt = 1.0 / 30;
	char rdl[16];
	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-hog") && i + 1 < argc) hog = argv[++i];
		else if (!strcmp(argv[i], "-pig") && i + 1 < argc) pig = argv[++i];
		else if (!strcmp(argv[i], "-level") && i + 1 < argc) level = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-size") && i + 1 < argc) sscanf(argv[++i], "%dx%d", &w, &h);
		else if (!strcmp(argv[i], "-dump") && i + 1 < argc) dump = argv[++i];
		else if (!strcmp(argv[i], "-play") && i + 1 < argc) playdir = argv[++i];
		else if (!strcmp(argv[i], "-every") && i + 1 < argc) every = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-dt") && i + 1 < argc) dt = atof(argv[++i]);
		else if (!strcmp(argv[i], "-cockpit") && i + 1 < argc) eopts.cockpit_mode = !_stricmp(argv[++i], "none") ? CM_FULL_SCREEN : CM_FULL_COCKPIT;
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
	if (playdir) return play_to_dir(playdir, every, dt);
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
