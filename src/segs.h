#ifndef QP_SEGS_H
#define QP_SEGS_H
#include "data.h"
/* Segment geometry queries (MAIN/GAMESEG.C, MAIN/ENDLEVEL.C, MAIN/FVI.C; Parallax). */
extern const int Side_opposite[6];
vec3 side_normal(int seg, int side);			/* points into the segment */
int find_connect_side(int seg0, int seg1);		/* matt_find_connect_side: side of seg0 leading to seg1, -1 */
int point_in_seg(vec3 p, int seg);
int find_point_seg(vec3 p, int start);			/* start, then neighbours, then everything; -1 if outside */
/* FVI for a zero-radius ray: walks segments from startseg; returns 1 and the hit point/segment
   on a solid side, 0 if p1 is reached */
int ray_hit_wall(vec3 p0, vec3 p1, int startseg, vec3 *hit, int *hitseg);
#endif
