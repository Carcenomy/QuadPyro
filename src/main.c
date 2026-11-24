/* QuadPyro stand-in viewer (GDI, any PC).
   quadpyro [-hog path] [-pig path] [-level N] [-view NAME] [-size WxH] [-dump file.bmp] [-quirk] [-nocull]
   Views: out (from the exit, looking out), lookback (outside, looking back at the exit), planet,
   high (above the terrain), tunnel (inside the mine, facing the exit).
   Keys: arrows turn, W/S forward/back, A/D strafe, R/F up/down, Q/E roll, 1-5 views, F12 dump, Esc quit. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "scene.h"

#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)	/* not in the VC6 headers */
#endif

static sw_view vw;
static qscene sc;
static qscene_opts opts = { 0, 1 };
static vec3 cam_pos;
static mat3 cam_orient;
static int view_mode;	/* 0 exterior, 1 mine */
static const char *view_names[] = { "out", "lookback", "planet", "high", "tunnel" };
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
	}
	cam_orient = vector_2_matrix(f, &up, NULL);
}

static void render(void)
{
	sw_set_camera(&vw, cam_pos, &cam_orient, 1.0);
	if (view_mode == 0) render_external_scene(&vw, &sc, &opts);
	else { sw_clear(&vw, 0); render_mine_brute(&vw, 400.0); }
	sprintf(status, "QuadPyro stand-in  %dx%d  polys %d drawn %d  pixels %d  pos %.0f %.0f %.0f",
		vw.w, vw.h, vw.polys, vw.polys_drawn, vw.pixels, cam_pos.x, cam_pos.y, cam_pos.z);
}

static void turn(double pitch, double head, double bank)	/* small rotations about the view axes */
{
	mat3 m = cam_orient;
	vec3 f = m.fvec, u = m.uvec, r = m.rvec;
	f = vnorm(vadd(f, vadd(vscale(u, -pitch), vscale(r, head))));
	u = vnorm(vadd(u, vscale(r, -bank)));
	cam_orient = vector_2_matrix(f, &u, NULL);
}

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	switch (msg) {
	case WM_KEYDOWN: {
		double step = 10.0, ang = 0.03;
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
		case VK_F12: sw_write_bmp(&vw, "quadpyro.bmp"); break;
		default: if (wp >= '1' && wp <= '5') set_view((int)(wp - '1')); else return 0;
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

int main(int argc, char **argv)
{
	const char *hog = NULL, *pig = NULL, *dump = NULL;
	int level = 1, w = 320, h = 200, v = 1, i;
	char rdl[16];
	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-hog") && i + 1 < argc) hog = argv[++i];
		else if (!strcmp(argv[i], "-pig") && i + 1 < argc) pig = argv[++i];
		else if (!strcmp(argv[i], "-level") && i + 1 < argc) level = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-size") && i + 1 < argc) sscanf(argv[++i], "%dx%d", &w, &h);
		else if (!strcmp(argv[i], "-dump") && i + 1 < argc) dump = argv[++i];
		else if (!strcmp(argv[i], "-quirk")) opts.light_quirk = 1;
		else if (!strcmp(argv[i], "-nocull")) opts.cull_terrain = 0;
		else if (!strcmp(argv[i], "-view") && i + 1 < argc) {
			int k;
			++i;
			for (k = 0; k < 5; k++) if (!_stricmp(argv[i], view_names[k])) v = k;
		}
	}
	if (!open_data(hog, pig)) { fprintf(stderr, "cannot open DESCENT.HOG / DESCENT.PIG (see quadpyro.log)\n"); return 1; }
	if (!pal_load()) return 1;
	sprintf(rdl, "level%02d.rdl", level);
	if (!mine_load(rdl)) { fprintf(stderr, "cannot load %s\n", rdl); return 1; }
	if (!scene_load(&sc, level, &opts)) { fprintf(stderr, "cannot load the exit scene (see quadpyro.log)\n"); return 1; }
	sw_init(&vw, w, h);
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
		memset(&wc, 0, sizeof(wc));
		wc.lpfnWndProc = wndproc; wc.hInstance = GetModuleHandle(NULL); wc.lpszClassName = "QuadPyro";
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		RegisterClassA(&wc);
		r.left = 0; r.top = 0; r.right = 640; r.bottom = 480;
		AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
		hw = CreateWindowA("QuadPyro", status, WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
			r.right - r.left, r.bottom - r.top, NULL, NULL, wc.hInstance, NULL);
		while (GetMessageA(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageA(&msg); }
		(void)hw;
	}
	return 0;
}
