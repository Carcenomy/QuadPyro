#ifndef QP_NMAIN_H
#define QP_NMAIN_H
#include "nr.h"
int native_play(qscene *sc, const qendseq_opts *eo, const nr_opts *o, const char *dir, int every, double dt);
int native_dump(qscene *sc, vec3 eye, const mat3 *view, int outside, const nr_opts *o, const char *path);
int native_bench(qscene *sc, const qendseq_opts *eo, const nr_opts *o, int hw, int single, double dt);
#endif
