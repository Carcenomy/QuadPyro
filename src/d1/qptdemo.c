/* qptdemo.c: timedemo. `-timedemo FILE` (with -notitles) plays a Descent demo straight from
   start-up through Parallax's NEWDEMO, rendering each recorded frame once, then prints raw numbers
   and exits: frames, wall seconds, frames per second, and the frame-time spread. Also appended to
   timedemo.log in the working directory. Nothing is averaged across runs or combined. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef long fix;
int FindArg(char *s);
extern char *Args[];
extern fix nd_recorded_time;	/* NEWDEMO.C: the last frame's recorded time */
extern fix nd_recorded_total;	/* NEWDEMO.C: recorded time so far */
extern long qp_total_tmap, qp_total_flat, qp_total_poly;	/* qptmap.c */
extern double qp_nv_wait_total, qp_nv_texels;	/* qpnv.c: ms waiting on the card (vblank flips), texels streamed */
extern long qp_nv_qp, qp_nv_bp, qp_nv_oor, qp_face_total, qp_face_built, qp_face_dropped, qp_face_trims, qp_face_copied, qp_face_emits, qp_face_splits;	/* qpnv.c, qpface.c */
extern int qp_face_on;
extern double qp_face_want, qp_face_cyc, qp_face_bbox, qp_nv_submit_cyc, qp_nv_fill;
extern long qp_face_tiny, qp_face_hidden, qp_face_hidden_faces, qp_face_boxsplits;
extern long qp_spr_total, qp_spr_refused, qp_ov_patches;
extern double qp_spr_texels, qp_ov_texels, qp_ov_cyc;
extern int qp_over_on, qp_over_nosend, qp_over_opaque, qp_spr_off, qp_obj_on;
extern long qp_obj_polys, qp_obj_patches, qp_obj_refused;
extern double qp_obj_texels, qp_obj_cyc, qp_obj_sub_cyc, qp_obj_tx, qp_obj_fill;
extern long qp_obj_q, qp_obj_b, qp_obj_fast_n, qp_face_evicted;
extern int qp_obj_fast, qp_face_fastgrid;
extern long qp_face_fast_leaves, qp_face_trims_skipped;
extern int qp_face_prof;
extern double qp_fp[6];
extern int qp_interp_c;
extern long qp_interp_models, qp_interp_polys, qp_interp_rods, qp_interp_bad, qp_sow_records, qp_sow_drawn, qp_model_flat_polys, qp_model_small_polys;
extern int qp_model_flat_px, qp_model_small, nvd_old_loops;
extern int qp_sow_on;
extern long qp_snd_starts, qp_snd_refused, qp_obj_cloaked, qp_face_curved, qp_face_curve_mismatch, qp_face_curve_flat;
extern int qp_face_curves;
extern double qp_face_clipped_px, nvd_sim_px;
extern int qp_face_occ;
extern int qp_face_nosubmit;
double nvd_rdtsc(void);
static double td_cyc0, td_cyc1;

void qp_nv_frame(void);
extern int nv_frame;	/* qpnv.c */
extern int piggy_page_flushed;	/* PIGGY.C: times the 2 MB bitmap cache was emptied */
static long td_page_ins;
extern int qp_timedemo_on;
static long td_frames;	/* bitmaps read from DESCENT.PIG while timing */

void qp_page_in(int bitmap)
{
	if (!qp_timedemo_on || !td_frames) return;
	td_page_ins++;
	if (td_page_ins <= 400) fprintf(stderr, "page-in frame %d bitmap %d (cache emptied %d times so far)\n", nv_frame, bitmap, piggy_page_flushed);
}
int qp_timedemo_on;
static char *td_name;
static int td_checked;
static LARGE_INTEGER td_freq, td_start, td_last;
static long td_frames;
static double td_min = 1e9, td_max, td_hist[8];	/* ms buckets: <10 <20 <33 <50 <67 <100 <200 >= */

extern int qp_density_adaptive;	/* qpnv.c */
extern long qp_frame_hist[800];
extern double qp_face_density_sum;	/* qpface.c */
extern long qp_face_density_n;
double qp_face_density(void);
static double frame_pct(double q)	/* the frame time q of all frames are within (0.99: the 1% low's frame time) */
{
	long n = 0, c = 0;
	int i;
	for (i = 0; i < 800; i++) n += qp_frame_hist[i];
	if (!n) return 0;
	for (i = 0; i < 800; i++) { c += qp_frame_hist[i]; if (c >= q * n) return (i + 1) * 0.5; }
	return 400;
}

extern int nvd_loop_test;	/* nvdev.c */
extern long nvd_rows_fixed_light, nvd_rows_light_varies, nvd_rows_along, nvd_rows_down, nvd_loop_mismatch;
char *qp_timedemo_name(void)
{
	if (!td_checked) {
		int t = FindArg("-timedemo");
		td_checked = 1;
		if (t && Args[t + 1]) {
			td_name = Args[t + 1];
			qp_timedemo_on = 1;
		}
	}
	return td_name;
}

/* called from calc_frame_time once per frame while timing */
long qp_timedemo_frametime(void)
{
	LARGE_INTEGER n;
	QueryPerformanceCounter(&n);
	if (!td_frames) {
		QueryPerformanceFrequency(&td_freq);
		td_start = n;
		td_cyc0 = nvd_rdtsc();
	} else {
		double ms = (double)(n.QuadPart - td_last.QuadPart) * 1000.0 / (double)td_freq.QuadPart;
		static const double edge[7] = { 10, 20, 33.4, 50, 66.7, 100, 200 };
		int b = 0;
		while (b < 7 && ms >= edge[b]) b++;
		td_hist[b]++;
		if (ms < td_min) td_min = ms;
		if (ms > td_max) td_max = ms;
	}
	td_last = n;
	td_cyc1 = nvd_rdtsc();
	td_frames++;
	return nd_recorded_time > 0 ? nd_recorded_time : 65536 / 30;
}

void qp_timedemo_end(void)
{
	char line[2048], host[64];
	double mhz;
	DWORD hl = sizeof(host);
	double secs;
	FILE *f;
	if (!qp_timedemo_on) return;
	secs = td_frames > 1 ? (double)(td_last.QuadPart - td_start.QuadPart) / (double)td_freq.QuadPart : 0;
	if (!GetComputerNameA(host, &hl)) strcpy(host, "UNKNOWN");
	mhz = secs > 0 ? (td_cyc1 - td_cyc0) / secs / 1e6 : 0;	/* RDTSC against QPC over the run */
	sprintf(line, "timedemo host=%s build=%s_%s %s frames=%ld seconds=%.3f fps=%.2f recorded_seconds=%.3f wait_seconds=%.3f tmap=%ld flat=%ld upoly=%ld "
		"renderer=%s faces=%ld face_builds=%ld qtex=%ld btex=%ld texels=%.0f texels_wanted=%.0f refused=%ld dropped=%ld trims=%ld tiny=%ld bitmap_copies=%ld emits=%ld splits=%ld nosubmit=%d occlusion=%d hidden_pieces=%ld hidden_faces=%ld clipped_px=%.0f box_splits=%ld curves=%d curved_sides=%ld curve_mismatches=%ld curved_drawn_flat=%ld objects_textured=%d object_polys=%ld object_patches=%ld object_texels=%.0f object_cpu_seconds=%.3f object_draw_seconds=%.3f object_tex=%.0f object_fill=%.0f object_qtex=%ld object_btex=%ld object_fast=%d object_fast_pieces=%ld tex_evicted=%ld fast_grid=%d fast_grid_leaves=%ld trims_skipped=%ld interp_c=%d interp_models=%ld interp_polys=%ld interp_rods=%ld interp_bad=%ld sow=%d sow_records=%ld sow_faces_drawn=%ld model_flat_px=%d model_flat_polys=%ld model_small=%d model_small_polys=%ld old_loops=%d density_adaptive=%d density_mean=%.3f frame_ms_p95=%.1f frame_ms_p99=%.1f faceprof=%d fp_setup_s=%.3f fp_grid_s=%.3f fp_box_s=%.3f fp_split_s=%.3f fp_ref_s=%.3f fp_draw_s=%.3f objects_refused=%ld cloaked_polys=%ld sound_starts=%ld sounds_refused=%ld sprites_off=%d sprites=%ld sprite_texels=%.0f sprites_refused=%ld overlay=%d overlay_nosend=%d overlay_opaque=%d overlay_patches=%ld overlay_texels=%.0f overlay_seconds=%.3f sim_px=%.0f page_ins=%ld cache_flushes=%d "
		"cpu_mhz=%.1f face_seconds=%.3f submit_seconds=%.3f fill_px=%.0f bbox_px=%.0f "
		"min_ms=%.2f max_ms=%.2f "
		"hist_ms[<10,<20,<33,<50,<67,<100,<200,>=200]=%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f\n",
		host, __DATE__, __TIME__, td_name, td_frames, secs, secs > 0 ? (td_frames - 1) / secs : 0.0, nd_recorded_total / 65536.0,
		qp_nv_wait_total / 1000.0, qp_total_tmap, qp_total_flat, qp_total_poly,
		qp_face_on ? "patches" : "flat", qp_face_total, qp_face_built, qp_nv_qp, qp_nv_bp, qp_nv_texels, qp_face_want, qp_nv_oor, qp_face_dropped, qp_face_trims, qp_face_tiny, qp_face_copied, qp_face_emits, qp_face_splits, qp_face_nosubmit, qp_face_occ, qp_face_hidden, qp_face_hidden_faces, qp_face_clipped_px, qp_face_boxsplits, qp_face_curves, qp_face_curved, qp_face_curve_mismatch, qp_face_curve_flat, qp_obj_on, qp_obj_polys, qp_obj_patches, qp_obj_texels, mhz > 0 ? qp_obj_cyc / (mhz * 1e6) : 0.0, mhz > 0 ? qp_obj_sub_cyc / (mhz * 1e6) : 0.0, qp_obj_tx, qp_obj_fill, qp_obj_q, qp_obj_b, qp_obj_fast, qp_obj_fast_n, qp_face_evicted, qp_face_fastgrid, qp_face_fast_leaves, qp_face_trims_skipped, qp_interp_c, qp_interp_models, qp_interp_polys, qp_interp_rods, qp_interp_bad, qp_sow_on, qp_sow_records, qp_sow_drawn, qp_model_flat_px, qp_model_flat_polys, qp_model_small, qp_model_small_polys, nvd_old_loops, qp_density_adaptive > 0, qp_face_density_n ? qp_face_density_sum / qp_face_density_n : qp_face_density(), frame_pct(0.95), frame_pct(0.99), qp_face_prof, mhz > 0 ? qp_fp[0] / (mhz * 1e6) : 0.0, mhz > 0 ? qp_fp[1] / (mhz * 1e6) : 0.0, mhz > 0 ? qp_fp[2] / (mhz * 1e6) : 0.0, mhz > 0 ? qp_fp[3] / (mhz * 1e6) : 0.0, mhz > 0 ? qp_fp[4] / (mhz * 1e6) : 0.0, mhz > 0 ? qp_fp[5] / (mhz * 1e6) : 0.0, qp_obj_refused, qp_obj_cloaked, qp_snd_starts, qp_snd_refused, qp_spr_off, qp_spr_total, qp_spr_texels, qp_spr_refused, qp_over_on, qp_over_nosend, qp_over_opaque, qp_ov_patches, qp_ov_texels, mhz > 0 ? qp_ov_cyc / (mhz * 1e6) : 0.0, nvd_sim_px, td_page_ins, piggy_page_flushed,
		mhz, mhz > 0 ? qp_face_cyc / (mhz * 1e6) : 0.0, mhz > 0 ? qp_nv_submit_cyc / (mhz * 1e6) : 0.0, qp_nv_fill, qp_face_bbox, td_frames > 1 ? td_min : 0.0, td_max,
		td_hist[0], td_hist[1], td_hist[2], td_hist[3], td_hist[4], td_hist[5], td_hist[6], td_hist[7]);
	fputs(line, stdout);
	fflush(stdout);
	if ((f = fopen("timedemo.log", "a")) != NULL) { fputs(line, f); fclose(f); }
	{ extern long qp_face_curved, qp_face_tri_curved; fprintf(stderr, "qptdemo: curved sides drawn %ld, of them triangulated sides as one curved quad %ld\n", qp_face_curved, qp_face_tri_curved); }
	fprintf(stderr, "qptdemo: texel rows: fixed light %ld (along %ld, down %ld), light varies %ld; loop test mismatches %ld (test %s)\n", nvd_rows_fixed_light, nvd_rows_along, nvd_rows_down, nvd_rows_light_varies, nvd_loop_mismatch, nvd_loop_test ? "on" : "off");
	exit(0);	/* atexit handlers run: gr_close, key_close, and the NV1 close */
}
