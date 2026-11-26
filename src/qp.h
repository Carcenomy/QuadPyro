/* QuadPyro: shared types. Geometry follows Descent's conventions (refs/descent: LIB/VECMAT.H,
   3D/*.ASM): a matrix is three row vectors rvec, uvec, fvec; view space is x right, y up,
   z forward. Descent works in 16.16 fixed point; QuadPyro converts to double on load. */
#ifndef QP_H
#define QP_H

#include <stddef.h>

typedef unsigned char ubyte;
typedef struct { double x, y, z; } vec3;
typedef struct { vec3 rvec, uvec, fvec; } mat3;

#define F1_0 65536.0
#define FIX2D(f) ((double)(f) * (1.0 / F1_0))	/* exact: F1_0 is a power of two; a multiply, not an FPU divide */

/* vecmat.c */
vec3 v3(double x, double y, double z);
vec3 vadd(vec3 a, vec3 b);
vec3 vsub(vec3 a, vec3 b);
vec3 vscale(vec3 a, double s);
vec3 vscale_add(vec3 a, vec3 b, double s);	/* a + b * s */
double vdot(vec3 a, vec3 b);
vec3 vcross(vec3 a, vec3 b);
double vmag(vec3 a);
vec3 vnorm(vec3 a);
vec3 vnormal(vec3 p0, vec3 p1, vec3 p2);	/* vm_vec_normal: normalize((p1-p0) x (p2-p1)) */
vec3 vrotate(vec3 v, const mat3 *m);		/* vm_vec_rotate: (v.r, v.u, v.f) */
vec3 vunrotate(vec3 v, const mat3 *m);	/* inverse: r*x + u*y + f*z */
mat3 mtranspose(const mat3 *m);
mat3 mmul(const mat3 *a, const mat3 *b);	/* vm_matrix_x_matrix */
mat3 angles_2_matrix(double p, double b, double h);	/* fixang units / 65536 = turns */
mat3 vector_2_matrix(vec3 fvec, const vec3 *uvec, const vec3 *rvec);

/* util.c */
void qp_log(const char *fmt, ...);
void qp_fatal(const char *fmt, ...);
void *qp_alloc(size_t n);
unsigned qp_rand(void);			/* Watcom-style rand() (assumed LCG), 0..32767 */
void qp_srand(unsigned s);

#endif
