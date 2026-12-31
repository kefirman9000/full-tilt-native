#pragma once
// The balls of converted Visual Pinball tables, drawn here at the sizes of the table's own ball pictures: polished steel
// (the standard one) and one in the manner of Full Tilt's own ball (style "classic"). (Full Tilt's and Space Cadet's tables keep the ball in their data.)

#include <vector>

struct gdrv_bitmap8;

namespace steel_ball
{
	// One picture for each of the table's ball frames, same sizes. False if they can't be made.
	bool Build(bool classic, const std::vector<gdrv_bitmap8*>& frames, std::vector<gdrv_bitmap8*>& out);
}
