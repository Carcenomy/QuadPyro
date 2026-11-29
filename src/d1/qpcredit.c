/* qpcredit.c: QuadPyro's lines in the credits, after Parallax's own (CREDITS.C reads credits.txb from
   the HOG unchanged; when it runs out, these follow; tools/d1patches.py). Same markup as Parallax's
   file: '$' heading font, '*' title font, '!' half a line, otherwise the names font. Lines are kept
   short (the screen is 320 wide). */
#include <string.h>

static const char *Lines[] = {
	"", "", "", "",
	"$QUADPYRO",
	"",
	"Descent on the NVIDIA NV1",
	"", "", "",
	"*Port and NV1 Renderer",
	"Carcenomy",
	"Claude by Anthropic",
	"",
	"*Testing",
	"Carcenomy",
	"",
	"*Thanks To",
	"Parallax Software",
	"for Descent and its source",
	"!",
	"Interplay Productions",
	"!",
	"NVIDIA",
	"for the NV1 and its SDK",
	"!",
	"Diamond Multimedia",
	"for the Edge 3D",
	"!",
	"Microsoft",
	"for Windows 95 and DirectX",
	"!",
	"The D1X-Rebirth team",
	"for a second pair of eyes",
	"!",
	"Toastee0",
	"for Ascent and its NV1 notes",
	"", "",
	"*Special Thanks",
	"Wub",
	"our best little buddy",
	"P200 MMX and one NV1",
	"who made this even",
	"remotely possible",
	"",
	"TAPE_WORM",
	"without you, brother,",
	"this odyssey wouldn't",
	"have happened either",
	"", "", "",
};

/* the next line into buf (80 bytes, as CREDITS.C's); 0 when ours have run out too */
int qp_credit_line(char *buf)
{
	static int n;
	if (n >= (int)(sizeof(Lines) / sizeof(Lines[0]))) return 0;
	strncpy(buf, Lines[n++], 79);
	buf[79] = 0;
	return 1;
}
