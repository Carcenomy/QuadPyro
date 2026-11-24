/* QuadPyro: vector/matrix maths in double, with the conventions of Descent's VECMAT
   (refs/descent/VECMAT, assembly; semantics cross-checked with D1X's C translation). */
#include <math.h>
#include "qp.h"

vec3 v3(double x, double y, double z) { vec3 r; r.x = x; r.y = y; r.z = z; return r; }
vec3 vadd(vec3 a, vec3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
vec3 vsub(vec3 a, vec3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
vec3 vscale(vec3 a, double s) { return v3(a.x * s, a.y * s, a.z * s); }
vec3 vscale_add(vec3 a, vec3 b, double s) { return v3(a.x + b.x * s, a.y + b.y * s, a.z + b.z * s); }
double vdot(vec3 a, vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
vec3 vcross(vec3 a, vec3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
double vmag(vec3 a) { return sqrt(vdot(a, a)); }
vec3 vnorm(vec3 a) { double m = vmag(a); return m > 0.0 ? vscale(a, 1.0 / m) : a; }
vec3 vnormal(vec3 p0, vec3 p1, vec3 p2) { return vnorm(vcross(vsub(p1, p0), vsub(p2, p1))); }
vec3 vrotate(vec3 v, const mat3 *m) { return v3(vdot(v, m->rvec), vdot(v, m->uvec), vdot(v, m->fvec)); }
vec3 vunrotate(vec3 v, const mat3 *m)
{
	return vadd(vadd(vscale(m->rvec, v.x), vscale(m->uvec, v.y)), vscale(m->fvec, v.z));
}

mat3 mtranspose(const mat3 *m)
{
	mat3 t;
	t.rvec = v3(m->rvec.x, m->uvec.x, m->fvec.x);
	t.uvec = v3(m->rvec.y, m->uvec.y, m->fvec.y);
	t.fvec = v3(m->rvec.z, m->uvec.z, m->fvec.z);
	return t;
}

/* vm_matrix_x_matrix: dest.Xvec.c = (src0.rvec.c, src0.uvec.c, src0.fvec.c) . src1.Xvec */
mat3 mmul(const mat3 *a, const mat3 *b)
{
	mat3 d;
	vec3 cx = v3(a->rvec.x, a->uvec.x, a->fvec.x);
	vec3 cy = v3(a->rvec.y, a->uvec.y, a->fvec.y);
	vec3 cz = v3(a->rvec.z, a->uvec.z, a->fvec.z);
	d.rvec = v3(vdot(cx, b->rvec), vdot(cy, b->rvec), vdot(cz, b->rvec));
	d.uvec = v3(vdot(cx, b->uvec), vdot(cy, b->uvec), vdot(cz, b->uvec));
	d.fvec = v3(vdot(cx, b->fvec), vdot(cy, b->fvec), vdot(cz, b->fvec));
	return d;
}

/* vm_angles_2_matrix; angles in turns (Descent fixang / 65536) */
mat3 angles_2_matrix(double p, double b, double h)
{
	const double tau = 6.283185307179586;
	double sinp = sin(p * tau), cosp = cos(p * tau), sinb = sin(b * tau), cosb = cos(b * tau);
	double sinh_ = sin(h * tau), cosh_ = cos(h * tau);
	double sbsh = sinb * sinh_, cbch = cosb * cosh_, cbsh = cosb * sinh_, sbch = sinb * cosh_;
	mat3 m;
	m.rvec.x = cbch + sinp * sbsh;
	m.uvec.z = sbsh + sinp * cbch;
	m.uvec.x = sinp * cbsh - sbch;
	m.rvec.z = sinp * sbch - cbsh;
	m.fvec.x = sinh_ * cosp;
	m.rvec.y = sinb * cosp;
	m.uvec.y = cosb * cosp;
	m.fvec.z = cosh_ * cosp;
	m.fvec.y = -sinp;
	return m;
}

/* vm_vector_2_matrix */
mat3 vector_2_matrix(vec3 fvec, const vec3 *uvec, const vec3 *rvec)
{
	mat3 m;
	m.fvec = vnorm(fvec);
	if (uvec && vmag(*uvec) > 0.0) {
		m.uvec = vnorm(*uvec);
		m.rvec = vnorm(vcross(m.uvec, m.fvec));
		m.uvec = vcross(m.fvec, m.rvec);
	} else if (rvec && vmag(*rvec) > 0.0) {
		m.rvec = vnorm(*rvec);
		m.uvec = vnorm(vcross(m.fvec, m.rvec));
		m.rvec = vcross(m.uvec, m.fvec);
	} else if (m.fvec.x == 0.0 && m.fvec.z == 0.0) {
		m.rvec = v3(1, 0, 0);
		m.uvec = v3(0, 0, m.fvec.y < 0 ? 1 : -1);
	} else {
		m.rvec = vnorm(v3(m.fvec.z, 0, -m.fvec.x));
		m.uvec = vcross(m.fvec, m.rvec);
	}
	return m;
}
