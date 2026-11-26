/* QuadPyro native renderer: runs (bench, frame dumps) for the NV1 and the simulator.
   NV1 runs need qpnv1.exe (built with QP_NV1), Win95 with the NV1 and a 640x480x16 desktop. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nr.h"
#include "nvdev.h"
#include "ntex.h"
#include "nmain.h"

static double qpc_ms(void)
{
	static LARGE_INTEGER f;
	LARGE_INTEGER c;
	if (!f.QuadPart) QueryPerformanceFrequency(&f);
	QueryPerformanceCounter(&c);
	return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}

/* Wub cost model (notes/nv1-notes.md, 640x480x16 desktop): texels 0.1085 us each (0.217 us per
   DWORD), fixed cost per patch ~18 us QTex / ~6 us BTex, fill 13.8 ns per pixel of bounding area.
   An estimate for SIM runs only: it ignores overlap of fill with CPU work and all CPU-side cost. */
static double model_ms(void)
{
	return Nvd.texels * 0.1085e-3 + Nvd.qpatches * 0.018 + Nvd.bpatches * 0.006 + Nvd.rects * 0.002 + Nvd.tris * 0.003 + Nvd.fillpx * 13.8e-6;
}

static void opts_line(FILE *f, const nr_opts *o)
{
	fprintf(f, "opts: density %.3f depth_ratio %.2f grow %.2f flat_px %.2f curves %d (%.0f deg) cull_terrain %d sky_clear %d streamlight %d\n",
		o->density, o->depth_ratio, o->grow, o->flat_px, o->curves, o->curve_deg, o->cull_terrain, o->sky_clear, o->streamlight);
}

int native_play(qscene *sc, const qendseq_opts *eo, const nr_opts *o, const char *dir, int every, double dt)
{
	char path[MAX_PATH];
	FILE *log;
	int frame = 0, written = 0, last = -1;
	if (!nvd_init(NULL, 640, 480, 0, 0)) return 1;
	if (!nr_init(sc, o)) return 1;
	if (!endseq_start(sc)) { fprintf(stderr, "no exit sequence\n"); return 1; }
	nr_prepare_sequence(sc, eo, dt);
	sprintf(path, "%s\\seq.log", dir);
	log = fopen(path, "w");
	if (log) opts_line(log, o);
	for (;;) {
		int more, st = endseq_state();
		nr_frame(sc, eo, o);
		if (log) fprintf(log, "%05d t=%.2f %-10s q %3d b %3d a %3d texels %6.0f fill %6.0f rects %3d tris %3d | sides %3d terr %3d model %3d spr %2d splits %3d culled %3d bakes %2d (%.1f ms) forced %d dropped %d oor %d queued %d | model %.1f ms\n",
			frame, endseq_time(), endseq_state_name(), Nvd.qpatches, Nvd.bpatches, Nvd.apatches, Nvd.texels, Nvd.fillpx, Nvd.rects, Nvd.tris,
			Nrs.sides, Nrs.terrain_patches, Nrs.model_pieces, Nrs.sprites, Nrs.splits, Nrs.culled, Nrs.bakes, Nrs.bake_ms, Nrs.forced, Nrs.dropped, Nvd.oor, Nvd.queued, model_ms());
		if (frame % every == 0 || st != last) {
			sprintf(path, "%s\\nv_%05d.bmp", dir, frame);
			nvd_write_bmp(path);
			written++;
		}
		last = st;
		more = endseq_frame(sc, dt);
		frame++;
		if (!more || frame > 60 * 60 * 5) break;
	}
	if (log) { fprintf(log, "end after %d frames, %d written, textures %.0f KB\n", frame, written, Ntex_bytes / 1024); fclose(log); }
	printf("native sim: %d frames, %d written to %s\n", frame, written, dir);
	return 0;
}

int native_dump(qscene *sc, vec3 eye, const mat3 *view, int outside, const nr_opts *o, const char *path)
{
	if (!nvd_init(NULL, 640, 480, 0, 0) || !nr_init(sc, o)) return 1;
	nr_frame_free(sc, eye, view, outside, o);
	printf("native sim dump: q %d b %d texels %.0f fill %.0f model %.2f ms -> %s\n", Nvd.qpatches, Nvd.bpatches, Nvd.texels, Nvd.fillpx, model_ms(), path);
	return nvd_write_bmp(path) ? 0 : 1;
}

static LRESULT CALLBACK nb_wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	if (msg == WM_KEYDOWN && wp == VK_ESCAPE) { PostQuitMessage(0); return 0; }
	if (msg == WM_PAINT) { PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps); return 0; }
	return DefWindowProcA(h, msg, wp, lp);
}

/* Timedemo of the whole sequence on the fixed time step: every step drawn, as fast as the card goes.
   Per state: frame period (start to start), CPU inside draw calls (streaming), waiting for the card
   (flip / queue), the rest (CPU: sequence logic, geometry, texture bakes), and the raw workload. */
int native_bench(qscene *sc, const qendseq_opts *eo, const nr_opts *o, int hw, int single, double dt)
{
	enum { NS = 8 };
	double per[NS], sub[NS], wt[NS], bake[NS], mx[NS], tex[NS], qp[NS], bp[NS], fill[NS], est[NS];
	double prof[NS][NR_P_N + 1];	/* + the sequence step (endseq_frame) */
	int nfr[NS], bmm[NS], frame = 0, aborted = 0, k, j;
	double tstart, tprev, c_start, c_end, cyc_per_ms;
	char host[64], dir[MAX_PATH], path[MAX_PATH];
	DWORD hl = sizeof(host);
	SYSTEMTIME st;
	WNDCLASSA wc;
	HWND hw_wnd;
	FILE *f;
	MSG msg;
	for (k = 0; k < NS; k++) { per[k] = sub[k] = wt[k] = bake[k] = mx[k] = tex[k] = qp[k] = bp[k] = fill[k] = est[k] = 0; nfr[k] = 0; bmm[k] = 0; for (j = 0; j <= NR_P_N; j++) prof[k][j] = 0; }
	if (!GetComputerNameA(host, &hl)) strcpy(host, "UNKNOWN");
	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = nb_wndproc; wc.hInstance = GetModuleHandle(NULL); wc.lpszClassName = "QuadPyroNV1";
	wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
	RegisterClassA(&wc);
	hw_wnd = CreateWindowA("QuadPyroNV1", "QuadPyro NV1", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, NULL, NULL, wc.hInstance, NULL);
	if (!hw_wnd) { fprintf(stderr, "no window\n"); return 1; }
	ShowCursor(FALSE);
	SetFocus(hw_wnd);
	if (!nvd_init(hw_wnd, 640, 480, hw, single)) { ShowCursor(TRUE); DestroyWindow(hw_wnd); fprintf(stderr, "device init failed (see quadpyro.log)\n"); return 1; }
	if (!nr_init(sc, o) || !endseq_start(sc)) { nvd_shutdown(); ShowCursor(TRUE); DestroyWindow(hw_wnd); fprintf(stderr, "init failed\n"); return 1; }
	nr_prepare_sequence(sc, eo, dt);
	tstart = tprev = qpc_ms();
	c_start = nvd_rdtsc();
	for (;;) {
		int more, s = endseq_state();
		double now;
		while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
			if (msg.message == WM_QUIT) aborted = 1;
			TranslateMessage(&msg); DispatchMessageA(&msg);
		}
		if (aborted) break;
		if (s < 0 || s >= NS) s = 0;
		{ int b0 = Ntex_bm_made; nr_frame(sc, eo, o); bmm[s] += Ntex_bm_made - b0; }
		now = qpc_ms();
		{	/* this frame: period since the last one ended (incl. the sequence step), CPU in draw calls,
			   waiting for the card (the previous flip / a full queue), bakes, workload */
			double p = now - tprev;
			nfr[s]++; per[s] += p; if (p > mx[s]) mx[s] = p;
			sub[s] += Nvd.submit_cyc; wt[s] += nvd_wait_ms(); bake[s] += Nrs.bake_ms;
			for (j = 0; j < NR_P_N; j++) prof[s][j] += Nrs.prof[j];
			tex[s] += Nvd.texels; qp[s] += Nvd.qpatches; bp[s] += Nvd.bpatches; fill[s] += Nvd.fillpx; est[s] += model_ms();
		}
		tprev = now;
		{
			double c0 = nvd_rdtsc();
			more = endseq_frame(sc, dt);
			prof[s][NR_P_N] += nvd_rdtsc() - c0;
		}
		frame++;
		if (!more || frame > 60 * 60 * 5) break;
	}
	c_end = nvd_rdtsc();
	cyc_per_ms = (c_end - c_start) / (qpc_ms() - tstart);
	nvd_shutdown();
	ShowCursor(TRUE);
	DestroyWindow(hw_wnd);
	CreateDirectoryA("results", NULL);
	sprintf(dir, "results\\%s", host);
	CreateDirectoryA(dir, NULL);
	GetLocalTime(&st);
	sprintf(path, "%s\\quadpyro_%s_%04d%02d%02d-%02d%02d%02d.log", dir, hw ? (single ? "nv1single" : "nv1") : "nvsim",
		st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
	f = fopen(path, "w");
	if (!f) f = stdout;
	fprintf(f, "quadpyro native host=%s device=%s %s dt=%.4f cockpit=%s build=%s %s%s\n", host, hw ? "NV1" : "SIM",
		single ? "single-buffered" : "double-buffered", dt, eo->cockpit_mode == CM_FULL_COCKPIT ? "full" : "none", __DATE__, __TIME__, aborted ? " ABORTED" : "");
	opts_line(f, o);
	fprintf(f, "rdtsc %.1f MHz; textures held %.0f KB; buffers %d\n", cyc_per_ms / 1000.0, Ntex_bytes / 1024, nvd_buffers());
	fprintf(f, "state        frames    fps  period_ms  max_ms  submit_ms  wait_ms  other_ms  bake_ms  qtex  btex   texels    fill_px  model_ms\n");
	for (k = 0; k < NS; k++) {
		double n = nfr[k], pm, sm;
		if (!nfr[k]) continue;
		pm = per[k] / n; sm = cyc_per_ms > 0 ? sub[k] / n / cyc_per_ms : 0;
		fprintf(f, "%-12s %6d %6.2f %10.2f %7.1f %10.2f %8.2f %9.2f %8.2f %5.0f %5.0f %8.0f %10.0f %9.2f\n",
			k == 0 ? "off" : k == EL_FLYTHROUGH ? "flythrough" : k == EL_LOOKBACK ? "lookback" : k == EL_OUTSIDE ? "outside" :
			k == EL_STOPPED ? "stopped" : k == EL_PANNING ? "panning" : k == EL_CHASING ? "chasing" : "?",
			nfr[k], pm > 0 ? 1000.0 / pm : 0.0, pm, mx[k], sm, wt[k] / n, pm - sm - wt[k] / n, bake[k] / n,
			qp[k] / n, bp[k] / n, tex[k] / n, fill[k] / n, est[k] / n);
	}
	fprintf(f, "bitmaps converted (sprite cache misses) per state:");
	for (k = 0; k < NS; k++) if (nfr[k]) fprintf(f, " %d", bmm[k]);
	fprintf(f, "\n");
	fprintf(f, "CPU outside draw calls, ms per frame by section (seq = the sequence step):\n%-12s", "state");
	for (j = 0; j < NR_P_N; j++) fprintf(f, " %8s", Nr_prof_names[j]);
	fprintf(f, " %8s\n", "seq");
	for (k = 0; k < NS; k++) {
		if (!nfr[k]) continue;
		fprintf(f, "%-12s", k == EL_FLYTHROUGH ? "flythrough" : k == EL_LOOKBACK ? "lookback" : k == EL_OUTSIDE ? "outside" :
			k == EL_STOPPED ? "stopped" : k == EL_PANNING ? "panning" : k == EL_CHASING ? "chasing" : "off");
		for (j = 0; j <= NR_P_N; j++) fprintf(f, " %8.2f", cyc_per_ms > 0 ? prof[k][j] / nfr[k] / cyc_per_ms : 0.0);
		fprintf(f, "\n", "");
	}
	fprintf(f, "total        %6d frames in %.2f s (sequence %.2f s of game time)\n", frame, (tprev - tstart) / 1000.0, frame * dt);
	if (f != stdout) { fclose(f); printf("bench: %s\n", path); }
	return aborted ? 2 : 0;
}
