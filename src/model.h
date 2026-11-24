#ifndef QP_MODEL_H
#define QP_MODEL_H
#include "sw.h"
/* draw_polygon_model (MAIN/POLYOBJ.C + 3D/INTERP.ASM); returns faces drawn */
int draw_polygon_model(sw_view *vw, int modelnum, vec3 pos, const mat3 *orient, double light);
#endif
