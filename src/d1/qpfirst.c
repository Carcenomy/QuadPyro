/* qpfirst.c: the game's first steps, before Parallax's start-up (INFERNO.C main, right after InitArgs;
   tools/d1patches.py).

   1. The game files: DESCENT.HOG and DESCENT.PIG must be in the game's folder. If either is missing, a
      plain Win32 message box says which, and the game ends (nothing is up yet: no NV1, no sound).
   2. DESCENT.SOW (QuadPyro's render-only model changes, derived from the PIG, never distributed): if
      it is missing, or from an older format, it is baked here from DESCENT.PIG (src/sowbake.c, the
      same code as makesow.exe). A failed bake is noted in d1err.log; the game then draws the models
      as Parallax did. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../sowbake.h"

static int file_there(const char *name) { return GetFileAttributes(name) != 0xFFFFFFFF; }

static void bake_log(const char *s) { fprintf(stderr, "qpfirst: %s\n", s); }

void qp_first_start(void)
{
	int hog = file_there("DESCENT.HOG"), pig = file_there("DESCENT.PIG");
	if (!hog || !pig) {
		char msg[600], dir[MAX_PATH];
		if (!GetCurrentDirectory(sizeof(dir), dir)) strcpy(dir, "(this folder)");
		_snprintf(msg, sizeof(msg),
			"QuadPyro needs Descent's game files in its folder, and they are not all there:\n\n"
			"    DESCENT.HOG    %s\n"
			"    DESCENT.PIG    %s\n\n"
			"Copy them from your own Descent 1.4 or 1.5 (registered) installation into\n%s\n"
			"and start the game again.",
			hog ? "found" : "MISSING", pig ? "found" : "MISSING", dir);
		fprintf(stderr, "qpfirst: game files missing (DESCENT.HOG %s, DESCENT.PIG %s): stopping\n", hog ? "found" : "missing", pig ? "found" : "missing");
		fflush(stderr);
		MessageBox(NULL, msg, "QuadPyro", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
		exit(1);
	}
	{
		FILE *f = fopen("DESCENT.SOW", "rb");
		char sig[4] = { 0 };
		int current = 0;
		if (f) { current = fread(sig, 1, 4, f) == 4 && !memcmp(sig, "SOW3", 4); fclose(f); }
		if (!current) {
			char err[300];
			DWORD t0 = GetTickCount();
			int n;
			fprintf(stderr, "qpfirst: %s: baking DESCENT.SOW from DESCENT.PIG\n", f ? "DESCENT.SOW is from an older build" : "no DESCENT.SOW");
			n = sow_bake("DESCENT.PIG", "DESCENT.SOW", NULL, err, sizeof(err));
			if (n < 0) {
				fprintf(stderr, "qpfirst: DESCENT.SOW not made (%s): models drawn as Parallax drew them\n", err);
				DeleteFile("DESCENT.SOW");
			} else fprintf(stderr, "qpfirst: DESCENT.SOW made: %d polygon records in %lu ms\n", n, (unsigned long)(GetTickCount() - t0));
		}
	}
}
