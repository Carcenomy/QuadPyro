/*
THE COMPUTER CODE CONTAINED HEREIN IS THE SOLE PROPERTY OF PARALLAX
SOFTWARE CORPORATION ("PARALLAX").  PARALLAX, IN DISTRIBUTING THE CODE TO
END-USERS, AND SUBJECT TO ALL OF THE TERMS AND CONDITIONS HEREIN, GRANTS A
ROYALTY-FREE, PERPETUAL LICENSE TO SUCH END-USERS FOR USE BY SUCH END-USERS
IN USING, DISPLAYING,  AND CREATING DERIVATIVE WORKS THEREOF, SO LONG AS
SUCH USE, DISPLAY OR CREATION IS FOR NON-COMMERCIAL, ROYALTY OR REVENUE
FREE PURPOSES.  IN NO EVENT SHALL THE END-USER USE THE COMPUTER CODE
CONTAINED HEREIN FOR REVENUE-BEARING PURPOSES.  THE END-USER UNDERSTANDS
AND AGREES TO THE TERMS HEREIN AND ACCEPTS THE SAME BY USE OF THIS FILE.
COPYRIGHT 1993-1998 PARALLAX SOFTWARE CORPORATION.  ALL RIGHTS RESERVED.
QuadPyro: derived from Parallax's Descent 1.5 source; see LICENSE.
*/
/* mathtest.c: Parallax's fixed-point / vector maths, bit-exactness check.
   Built twice from the same source: with Open Watcom against Parallax's untouched headers and asm
   (the #pragma aux register calls the shipped game used: the reference), and with VC6 against the
   port (d1inline.c, generated wrappers, renamed asm). Prints every result as hex; the two outputs
   must be identical.  usage: mathtest OUTFILE [ITERATIONS]
   Inputs come from our own generator (not rand()). Cases the original faults on (divide overflow /
   by zero, atan2(0,0), vm_vec_scale2 with d == 0) are skipped: the shipped game crashed on those. */
#include <stdio.h>
#include <stdlib.h>
#include "fix.h"
#include "vecmat.h"

static unsigned long st = 12345;
static unsigned long rnd32(void)
{
	st = st * 1664525UL + 1013904223UL;
	return st;
}
/* a fix of random magnitude: 2^0 .. 2^30, either sign */
static fix rfix(void)
{
	unsigned long r = rnd32();
	int sh = (int)(rnd32() % 31);
	long v = (long)(r >> (1 + sh));
	return (rnd32() & 1) ? -v : v;
}
/* moderate: |v| < 2^22 (about 64 units), the game's usual range */
static fix rmod(void)
{
	long v = (long)(rnd32() >> 10);
	return (rnd32() & 1) ? -v : v;
}
static void rvec(vms_vector *v, int big)
{
	v->x = big ? rfix() : rmod(); v->y = big ? rfix() : rmod(); v->z = big ? rfix() : rmod();
}
static int nonzero(vms_vector *v) { return v->x || v->y || v->z; }

static FILE *o;
static void pv(const char *n, int i, vms_vector *v) { fprintf(o, "%s %d %08lx %08lx %08lx\n", n, i, v->x, v->y, v->z); }
static void pm(const char *n, int i, vms_matrix *m)
{
	fprintf(o, "%s %d %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx\n", n, i, m->rvec.x, m->rvec.y, m->rvec.z,
		m->uvec.x, m->uvec.y, m->uvec.z, m->fvec.x, m->fvec.y, m->fvec.z);
}
static void pa(const char *n, int i, vms_angvec *a) { fprintf(o, "%s %d %04x %04x %04x\n", n, i, a->p & 0xffff, a->b & 0xffff, a->h & 0xffff); }
static void pf(const char *n, int i, long f) { fprintf(o, "%s %d %08lx\n", n, i, f); }

/* would (a << 16) / b, or a * b / c, fit in 32 bits? (else the original faulted) */
static int div_ok(long a, long b)
{
	double q;
	if (!b) return 0;
	q = (double)a * 65536.0 / (double)b;
	return q < 2147483000.0 && q > -2147483000.0;
}
static int muldiv_ok(long a, long b, long c)
{
	double q;
	if (!c) return 0;
	q = (double)a * (double)b / (double)c;
	return q < 2147483000.0 && q > -2147483000.0;
}

int main(int argc, char **argv)
{
	int n = argc > 2 ? atoi(argv[2]) : 20000, i;
	o = fopen(argc > 1 ? argv[1] : "mathtest.txt", "w");
	if (!o) return 1;
	for (i = 0; i < n; i++) {
		int big = (i & 3) == 0;
		vms_vector a, b, c, d, r;
		vms_matrix m, m2, m3;
		vms_angvec an;
		fix f0 = rfix(), f1 = rfix(), f2 = rfix(), s, co;

		/* fixed point */
		pf("fixmul", i, fixmul(f0, f1));
		{ fix x = rmod(), y = rmod(); pf("fixmul_m", i, fixmul(x, y)); }	/* locals: argument order is unspecified */
		if (div_ok(f0, f1)) pf("fixdiv", i, fixdiv(f0, f1));
		{ fix x = rmod(), y = rmod(); if (div_ok(x, y)) pf("fixdiv_m", i, fixdiv(x, y)); }
		if (muldiv_ok(f0, f1, f2)) pf("fixmuldiv", i, fixmuldiv(f0, f1, f2));
		pf("long_sqrt", i, (long)long_sqrt(f0 < 0 ? -f0 : f0));
		pf("fix_sqrt", i, fix_sqrt(f1 < 0 ? -f1 : f1));
		{
			long lo = (long)rnd32(), hi = (long)rnd32();
			hi = (long)((unsigned long)hi >> (1 + rnd32() % 31));
			pf("quad_sqrt", i, (long)quad_sqrt(lo, hi));
		}
		fix_sincos(f0, &s, &co); pf("sincos_s", i, s); pf("sincos_c", i, co);
		fix_fastsincos(f1, &s, &co); pf("fsincos_s", i, s); pf("fsincos_c", i, co);
		pf("fix_acos", i, (long)fix_acos(f2 % 0x14000));
		if (f0 || f1) pf("fix_atan2", i, (long)fix_atan2(f0, f1));

		/* vectors */
		rvec(&a, big); rvec(&b, big); rvec(&c, big);
		vm_vec_add(&r, &a, &b); pv("add", i, &r);
		vm_vec_sub(&r, &a, &b); pv("sub", i, &r);
		r = a; vm_vec_add2(&r, &b); pv("add2", i, &r);
		r = a; vm_vec_sub2(&r, &b); pv("sub2", i, &r);
		vm_vec_avg(&r, &a, &b); pv("avg", i, &r);
		r = a; vm_vec_scale(&r, rmod()); pv("scale", i, &r);
		vm_vec_copy_scale(&r, &a, rmod()); pv("copy_scale", i, &r);
		vm_vec_scale_add(&r, &a, &b, rmod()); pv("scale_add", i, &r);
		r = a; vm_vec_scale_add2(&r, &b, rmod()); pv("scale_add2", i, &r);
		{ fix nn = rmod(), dd = rmod(); if (dd && muldiv_ok(a.x, nn, dd) && muldiv_ok(a.y, nn, dd) && muldiv_ok(a.z, nn, dd)) { r = a; vm_vec_scale2(&r, nn, dd); pv("scale2", i, &r); } }
		pf("mag", i, vm_vec_mag(&a));
		pf("dist", i, vm_vec_dist(&a, &b));
		pf("mag_quick", i, vm_vec_mag_quick(&a));
		pf("dist_quick", i, vm_vec_dist_quick(&a, &b));
		r = a; pf("normalize", i, vm_vec_normalize(&r)); pv("normalize_v", i, &r);
		r = a; pf("normalize_q", i, vm_vec_normalize_quick(&r)); pv("normalize_qv", i, &r);
		pf("copy_norm", i, vm_vec_copy_normalize(&r, &b)); pv("copy_norm_v", i, &r);
		pf("copy_norm_q", i, vm_vec_copy_normalize_quick(&r, &b)); pv("copy_norm_qv", i, &r);
		pf("ndir", i, vm_vec_normalized_dir(&r, &a, &b)); pv("ndir_v", i, &r);
		pf("ndir_q", i, vm_vec_normalized_dir_quick(&r, &a, &b)); pv("ndir_qv", i, &r);
		pf("dot", i, vm_vec_dotprod(&a, &b));
		pf("dot2", i, vm_vec_dot(&a, &c));
		vm_vec_crossprod(&r, &a, &b); pv("cross", i, &r);
		vm_vec_cross(&r, &b, &c); pv("cross2", i, &r);
		if (nonzero(&a) && nonzero(&b) && nonzero(&c)) {
			vm_vec_normal(&r, &a, &b, &c); pv("normal", i, &r);
			vm_vec_perp(&r, &a, &b, &c); pv("perp", i, &r);
		}
		pf("dist_plane", i, vm_dist_to_plane(&a, &b, &c));

		/* angles and matrices: moderate vectors, normalised where the game passes unit vectors */
		rvec(&a, 0); rvec(&b, 0); rvec(&c, 0);
		an.p = (fixang)rnd32(); an.b = (fixang)rnd32(); an.h = (fixang)rnd32();
		vm_angles_2_matrix(&m, &an); pm("ang2mat", i, &m);
		r = a; if (nonzero(&r)) { vm_vec_normalize(&r); vm_vec_ang_2_matrix(&m2, &r, (fixang)rnd32()); pm("vecang2mat", i, &m2); }
		if (nonzero(&a)) {
			/* (vm_vector_2_matrix_norm and vm_vec_avg4 are assembled out: V2MN_ENABLED = AVG4_ENABLED = 0) */
			vm_vector_2_matrix(&m2, &a, (i & 1) ? &b : NULL, (i & 2) ? &c : NULL); pm("vec2mat", i, &m2);
		}
		vm_vec_rotate(&r, &b, &m); pv("rotate", i, &r);
		m2 = m; vm_transpose_matrix(&m2); pm("transpose", i, &m2);
		m2 = m; vm_transpose(&m2); pm("transpose2", i, &m2);
		vm_copy_transpose_matrix(&m3, &m); pm("copy_transpose", i, &m3);
		vm_copy_transpose(&m3, &m2); pm("copy_transpose2", i, &m3);
		vm_angles_2_matrix(&m2, &an);
		an.p = (fixang)rnd32(); an.b = (fixang)rnd32(); an.h = (fixang)rnd32();
		vm_angles_2_matrix(&m3, &an);
		vm_matrix_x_matrix(&m, &m2, &m3); pm("mat_x_mat", i, &m);
		vm_extract_angles_matrix(&an, &m); pa("extract_m", i, &an);
		if (nonzero(&a)) { vm_extract_angles_vector(&an, &a); pa("extract_v", i, &an); }
		r = a; d = b;
		if (nonzero(&r) && nonzero(&d)) {
			vm_vec_normalize(&r); vm_vec_normalize(&d);
			pf("delta_ang", i, (long)vm_vec_delta_ang(&r, &d, (i & 1) ? &c : NULL));
			pf("delta_ang_n", i, (long)vm_vec_delta_ang_norm(&r, &d, (i & 1) ? &c : NULL));
		}
		vm_vec_make(&r, f0, f1, f2); pv("make", i, &r);
		vm_angvec_make(&an, (fixang)f0, (fixang)f1, (fixang)f2); pa("angmake", i, &an);
	}
	pv("zero", 0, &vmd_zero_vector);
	pm("identity", 0, &vmd_identity_matrix);
	fclose(o);
	return 0;
}
