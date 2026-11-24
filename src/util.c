/* QuadPyro: logging, allocation, rand */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include "qp.h"

static FILE *qp_logf;

void qp_log(const char *fmt, ...)
{
	va_list ap;
	if (!qp_logf) qp_logf = fopen("quadpyro.log", "w");
	va_start(ap, fmt);
	if (qp_logf) { vfprintf(qp_logf, fmt, ap); fflush(qp_logf); }
	va_end(ap);
}

void qp_fatal(const char *fmt, ...)
{
	va_list ap;
	char buf[512];
	va_start(ap, fmt);
	vsprintf(buf, fmt, ap);
	va_end(ap);
	qp_log("FATAL: %s\n", buf);
	fprintf(stderr, "FATAL: %s\n", buf);
	exit(1);
}

void *qp_alloc(size_t n)
{
	void *p = calloc(1, n ? n : 1);
	if (!p) qp_fatal("out of memory (%u bytes)", (unsigned)n);
	return p;
}

/* The starfield comes from the Watcom C library's rand(). Assumed to be the classic ANSI LCG
   (seed * 1103515245 + 12345, bits 16..30); unverified against a Watcom runtime. */
static unsigned long qp_seed = 1;
void qp_srand(unsigned s) { qp_seed = s; }
unsigned qp_rand(void)
{
	qp_seed = qp_seed * 1103515245UL + 12345UL;
	return (unsigned)((qp_seed >> 16) & 0x7fff);
}
