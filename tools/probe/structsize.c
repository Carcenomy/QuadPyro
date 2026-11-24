#pragma pack(1)
#include <stdio.h>
#include "types.h"
#include "fix.h"
#include "vecmat.h"
#include "gr.h"
#include "piggy.h"
#include "bm.h"
#include "vclip.h"
#include "effects.h"
#include "wall.h"
#include "robot.h"
#include "weapon.h"
#include "powerup.h"
#include "polyobj.h"
#include "player.h"
int main(void) {
	printf("bitmap_index %d\ntmap_info %d\nvclip %d\neclip %d\nwclip %d\nrobot_info %d\njointpos %d\nweapon_info %d\npowerup_type_info %d\npolymodel %d\nplayer_ship %d\n",
		(int)sizeof(bitmap_index), (int)sizeof(tmap_info), (int)sizeof(vclip), (int)sizeof(eclip), (int)sizeof(wclip), (int)sizeof(robot_info),
		(int)sizeof(jointpos), (int)sizeof(weapon_info), (int)sizeof(powerup_type_info), (int)sizeof(polymodel), (int)sizeof(player_ship));
	printf("MAX_POLYGON_MODELS %d MAX_BITMAP_FILES %d\n", MAX_POLYGON_MODELS, MAX_BITMAP_FILES);
	return 0;
}
