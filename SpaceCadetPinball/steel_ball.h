#pragma once
// The standard ball of converted Visual Pinball tables: polished steel, drawn here at the sizes of the table's own ball
// pictures. (Full Tilt's and Space Cadet's tables keep the ball in their data.)

#include <vector>

struct gdrv_bitmap8;

namespace steel_ball
{
	// One picture for each of the table's ball frames, same sizes. False if they can't be made.
	bool Build(const std::vector<gdrv_bitmap8*>& frames, std::vector<gdrv_bitmap8*>& out);
}
