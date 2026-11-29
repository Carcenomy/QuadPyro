/* makesow.exe: DESCENT.SOW from your own Descent 1 files (Win32 console tool, VC6).

     makesow                    the folder makesow.exe is in (then waits for Enter)
     makesow GAME_FOLDER        that folder's DESCENT.PIG -> GAME_FOLDER\DESCENT.SOW
     makesow path\DESCENT.HOG   (or DESCENT.PIG) the same, from that file's folder
     makesow ... -o FILE        write FILE instead

   The game makes DESCENT.SOW by itself on its first start (src/d1/qpfirst.c); this is the same code
   (src/sowbake.c) for doing it by hand. Descent 1 keeps its polygon models in DESCENT.PIG (the HOG
   holds levels, palettes and sounds), so the PIG is what is read. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "sowbake.h"

static int quiet;
static void log_line(const char *s) { if (!quiet) printf("  %s\n", s); }
static int there(const char *p) { return GetFileAttributes(p) != 0xFFFFFFFF; }
static int is_dir(const char *p) { DWORD a = GetFileAttributes(p); return a != 0xFFFFFFFF && (a & FILE_ATTRIBUTE_DIRECTORY); }

int main(int argc, char **argv)
{
	char folder[MAX_PATH], pig[MAX_PATH], hog[MAX_PATH], out[MAX_PATH], err[300];
	const char *arg = NULL, *o = NULL;
	int i, n, wait = 0;
	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-o") && i + 1 < argc) o = argv[++i];
		else if (!strcmp(argv[i], "-q")) quiet = 1;
		else if (argv[i][0] == '-' || argv[i][0] == '/') { printf("makesow [GAME_FOLDER | DESCENT.HOG | DESCENT.PIG] [-o FILE] [-q]\n"); return 2; }
		else arg = argv[i];
	}
	if (!arg) {	/* double-clicked: the exe's own folder */
		char *s;
		GetModuleFileName(NULL, folder, sizeof(folder));
		if ((s = strrchr(folder, '\\')) != NULL) *s = 0;
		wait = 1;
	} else if (is_dir(arg)) {
		strncpy(folder, arg, sizeof(folder) - 1); folder[sizeof(folder) - 1] = 0;
	} else if (there(arg)) {
		char *s;
		strncpy(folder, arg, sizeof(folder) - 1); folder[sizeof(folder) - 1] = 0;
		if ((s = strrchr(folder, '\\')) != NULL || (s = strrchr(folder, '/')) != NULL) *s = 0; else strcpy(folder, ".");
	} else { printf("makesow: %s: no such file or folder\n", arg); return 1; }
	_snprintf(pig, sizeof(pig), "%s\\DESCENT.PIG", folder);
	_snprintf(hog, sizeof(hog), "%s\\DESCENT.HOG", folder);
	if (o) { strncpy(out, o, sizeof(out) - 1); out[sizeof(out) - 1] = 0; }
	else _snprintf(out, sizeof(out), "%s\\DESCENT.SOW", folder);
	if (!there(pig)) {
		printf("makesow: no DESCENT.PIG in %s (Descent 1 keeps its models there, beside DESCENT.HOG)\n", folder);
		if (wait) { printf("Press Enter.\n"); getchar(); }
		return 1;
	}
	if (!there(hog)) printf("makesow: note: no DESCENT.HOG beside the PIG (not needed for this, but is this the game folder?)\n");
	if (!quiet) printf("makesow: baking %s from %s\n", out, pig);
	n = sow_bake(pig, out, log_line, err, sizeof(err));
	if (n < 0) printf("makesow: failed: %s\n", err);
	else printf("makesow: wrote %s (%d polygon records)\n", out, n);
	if (wait) { printf("Press Enter.\n"); getchar(); }
	return n < 0;
}
