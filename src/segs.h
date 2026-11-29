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
