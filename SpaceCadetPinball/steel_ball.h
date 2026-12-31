#pragma once
// Balls the engine draws itself (Options > Ball): steel, gold, an eight ball, the moon ... They are drawn at the sizes of the
// table's own ball pictures, so depth, physics and size stay the table's. Polished steel is the standard ball of converted
// Visual Pinball tables; Full Tilt's and Space Cadet's tables keep their own as the standard one.

#include <string>
#include <vector>

struct gdrv_bitmap8;

namespace steel_ball
{
	const std::vector<std::string>& Styles();
	const char* Label(const std::string& style); // for the menu; null: not one of these
	// One picture for each of the table's ball frames, same sizes; an unknown style: steel. False if they can't be made.
	bool Build(const std::string& style, const std::vector<gdrv_bitmap8*>& frames, std::vector<gdrv_bitmap8*>& out);
}
